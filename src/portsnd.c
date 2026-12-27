/* SPDX-License-Identifier: MIT */
#include "portsnd.h"

#include "outgate.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#ifndef PORTSND_DEV
#define PORTSND_DEV   "/dev/snd"
#define PORTSND_DIR   "/dev/plorpos-snd"   /* not /tmp: that is mounted nodev */
#define PORTSND_CARDS "/proc/asound/cards"
#define PORTSND_SYS   "/sys/class/sound"
#define portsnd_node(path, rdev) mknod(path, S_IFCHR | 0660, rdev)
#endif

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool        on;
static int         card = -1;        /* the DAC in PORTSND_DIR */
static struct stat was;              /* its control node, new for each connection */
static char        name[64];         /* what "default" is; "" the codec */
static int         ino = -1, stop[2] = { -1, -1 };
static pthread_t   th;

/* N of controlC<N>, pcmC<N>D0p, hwC<N>D0, midiC<N>D0; -1 for timer and seq. */
static int node_card(const char *n)
{
	const char *c = strchr(n, 'C');

	return c && c[1] >= '0' && c[1] <= '9' ? atoi(c + 1) : -1;
}

static bool is_usb(int n)
{
	char path[PATH_MAX], real[PATH_MAX], line[256];
	bool usb = false;
	int at;
	FILE *f;

	/* sysfs first: it has the card before the card has nodes. */
	snprintf(path, sizeof path, PORTSND_SYS "/card%d", n);
	if (!realpath(path, real) || strstr(real, "/usb")) return true;
	if (!(f = fopen(PORTSND_CARDS, "r"))) return true;
	while (!usb && fgets(line, sizeof line, f))
		usb = sscanf(line, " %d [", &at) == 1 && at == n && strstr(line, "]: USB-Audio");
	fclose(f);
	return usb;
}

/* The nodes of card `only`, or the codec's and the shared ones for -1. */
static bool nodes_put(int only)
{
	DIR *d = opendir(PORTSND_DEV);
	struct dirent *e;
	bool ok = false;

	if (!d) return false;
	while ((e = readdir(d))) {
		char from[PATH_MAX], to[PATH_MAX];
		struct stat st;
		int n = node_card(e->d_name);

		if (e->d_name[0] == '.' || (only >= 0 ? n != only : n >= 0 && is_usb(n))) continue;
		snprintf(from, sizeof from, PORTSND_DEV "/%s", e->d_name);
		snprintf(to, sizeof to, PORTSND_DIR "/%s", e->d_name);
		if (stat(from, &st) != 0 || S_ISDIR(st.st_mode)) continue;
		if (portsnd_node(to, st.st_rdev) == 0 && n >= 0) ok = true;   /* else: there already */
	}
	closedir(d);
	return ok;
}

/* -1: all of them. */
static void nodes_drop(int only)
{
	DIR *d = opendir(PORTSND_DIR);
	struct dirent *e;

	if (!d) return;
	while ((e = readdir(d))) {
		char path[PATH_MAX];

		if (e->d_name[0] == '.' || (only >= 0 && node_card(e->d_name) != only)) continue;
		snprintf(path, sizeof path, PORTSND_DIR "/%s", e->d_name);
		unlink(path);
	}
	closedir(d);
}

static bool file_put(const char *path, const char *text)
{
	char tmp[128];
	FILE *f;

	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if (!(f = fopen(tmp, "w"))) return false;
	fputs(text, f);
	return fclose(f) == 0 && rename(tmp, path) == 0;
}

/* The firmware's asound.conf has a "default" too and is read by a hook, after
 * every file of ALSA_CONFIG_PATH: so ours is read by the next hook (alsa.conf
 * has one). alsa-lib reads it all again when a file of ALSA_CONFIG_PATH is a
 * new one, but not for what a hook read: PORTSND_CONF is last, and new. */
static bool conf_put(const char *dac)
{
	char text[128] = "";

	if (dac[0]) snprintf(text, sizeof text, "pcm.!default \"%s\"\n", dac);
	return file_put(PORTSND_CONF ".default", text) &&
	       file_put(PORTSND_CONF, "@hooks.1 { func load files [ \"" PORTSND_CONF ".default\" ] errors false }\n");
}

static void hide(void)
{
	if (card < 0) return;
	nodes_drop(card);
	card = -1;
	name[0] = '\0';
	conf_put("");
	fprintf(stderr, "audio: the port has the codec\n");
}

static bool same_card(void)
{
	char path[64];
	struct stat st;

	snprintf(path, sizeof path, PORTSND_DEV "/controlC%d", card);
	return stat(path, &st) == 0 && st.st_ino == was.st_ino && st.st_mtime == was.st_mtime;
}

/* The copies stay when the DAC is pulled, and the next one gets the same
 * numbers: they must be gone before it is there. The kernel waits at least
 * 0.1 s (HUB_DEBOUNCE_STABLE) between the two, a tick or an open menu can take
 * longer, so a thread is woken by the first node that goes. */
static void *watch(void *arg)
{
	struct pollfd p[2] = { { ino, POLLIN, 0 }, { stop[0], POLLIN, 0 } };
	char buf[4096];

	(void)arg;
	for (;;) {
		if (poll(p, 2, -1) < 0) continue;
		if (p[1].revents) break;
		if (read(ino, buf, sizeof buf) < 0) usleep(1000);
		pthread_mutex_lock(&mu);
		/* A DAC's nodes can come one by one: those still missing. */
		if (card >= 0 && same_card()) nodes_put(card);
		if (card >= 0 && !same_card()) hide();
		pthread_mutex_unlock(&mu);
	}
	return NULL;
}

bool portsnd_begin(void)
{
	portsnd_end();
	mkdir(PORTSND_DIR, 0755);
	nodes_drop(-1);
	if (!nodes_put(-1) || !conf_put("")) return false;
	if ((ino = inotify_init1(IN_CLOEXEC | IN_NONBLOCK)) < 0 || pipe2(stop, O_CLOEXEC) != 0 ||
	    inotify_add_watch(ino, PORTSND_DEV, IN_DELETE | IN_MOVED_FROM | IN_CREATE) < 0 ||
	    pthread_create(&th, NULL, watch, NULL) != 0) {
		if (ino >= 0) close(ino);
		if (stop[0] >= 0) { close(stop[0]); close(stop[1]); }
		ino = stop[0] = stop[1] = -1;
		return false;
	}
	on = true;
	return true;
}

void portsnd_follow(const char *dac)
{
	if (!on) return;
	pthread_mutex_lock(&mu);
	if (card >= 0 && (!dac || strcmp(dac, name) || !same_card())) hide();
	if (card < 0 && dac && outgate_ok(dac)) {
		char path[64];

		/* The permit names the control node: line 2. */
		FILE *f = fopen(OUTGATE_FILE, "r");
		int n = -1;

		if (f) {
			if (fscanf(f, "%*[^\n]\n%63s", path) == 1 && strrchr(path, '/'))
				n = node_card(strrchr(path, '/'));
			fclose(f);
		}
		snprintf(path, sizeof path, PORTSND_DEV "/controlC%d", n);
		if (n >= 0 && stat(path, &was) == 0) {
			card = n;
			snprintf(name, sizeof name, "%s", dac);
			/* Asked again with the nodes there: pulled before that, they go
			 * here; after it, the watch sees it. */
			if (!nodes_put(n) || !outgate_ok(dac) || !same_card() || !conf_put(dac)) hide();
			else fprintf(stderr, "audio: the port has %s\n", dac);
		}
	}
	pthread_mutex_unlock(&mu);
}

void portsnd_end(void)
{
	if (!on) return;
	if (write(stop[1], "", 1) == 1) pthread_join(th, NULL);
	close(ino); close(stop[0]); close(stop[1]);
	ino = stop[0] = stop[1] = -1;
	nodes_drop(-1);
	card = -1;
	on = false;
}

bool portsnd_enter(void)
{
	return !on || (unshare(CLONE_NEWNS) == 0 && mount("none", "/", NULL, MS_REC | MS_PRIVATE, NULL) == 0 &&
	               mount(PORTSND_DIR, PORTSND_DEV, NULL, MS_BIND, NULL) == 0);
}
