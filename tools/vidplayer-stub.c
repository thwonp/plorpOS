/* SPDX-License-Identifier: MIT */
/* NOT SHIPPED: a stand-in for plorpos-video on the host, for the launcher's
 * side of src/video/session.h. It reads and unlinks the session as the player
 * does, draws nothing, and plays a third of the length in two seconds.
 *
 * TORTOS_VID_PLAY says how it goes: "quit" (left part way, the default),
 * "end", "next" (Next Episode), "fail", "die" (killed in the middle),
 * "stay" (until it is told to end). It says on stderr what it was given, the
 * address only as its length. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char status[256];
static volatile sig_atomic_t term;
static void on_term(int s) { (void)s; term = 1; }

static void say(const char *state, long at, long len, const char *why, int next)
{
	char t[300];
	FILE *f;

	snprintf(t, sizeof t, "%s.tmp", status);
	if (!(f = fopen(t, "w"))) return;
	fprintf(f, "state=%s\nat_ms=%ld\nlen_ms=%ld\nwhy=%s\nnext=%d\nalang=\nslang=eng\n", state, at, len, why, next);
	fclose(f);
	rename(t, status);
}

int main(int argc, char **argv)
{
	const char *how = getenv("TORTOS_VID_PLAY");
	char l[4096];
	long at = 0, len = 0;
	struct stat st;
	FILE *f;

	if (!how) how = "quit";
	if (argc != 2 || stat(argv[1], &st) != 0 || !(f = fopen(argv[1], "r"))) { fprintf(stderr, "stub: no session\n"); return 1; }
	fprintf(stderr, "stub: session mode %o\n", st.st_mode & 0777);
	unlink(argv[1]);
	while (fgets(l, sizeof l, f)) {
		l[strcspn(l, "\n")] = 0;
		if (!strncmp(l, "url=", 4)) fprintf(stderr, "stub: url of %zu bytes\n", strlen(l + 4));
		else fprintf(stderr, "stub: %s\n", l);
		if (!strncmp(l, "status=", 7)) snprintf(status, sizeof status, "%s", l + 7);
		if (!strncmp(l, "start_ms=", 9)) at = atol(l + 9);
		if (!strncmp(l, "dur_ms=", 7)) len = atol(l + 7);
	}
	fclose(f);
	if (len <= 0) len = 20 * 60000L;
	signal(SIGTERM, on_term);
	say("loading", at, len, "", 0);
	usleep(300000);
	if (!strcmp(how, "fail")) { say("failed", at, len, "The video could not be opened.", 0); return 1; }
	if (!strcmp(how, "end")) at = len - len / 20;
	for (int i = 0; !term && (i < 20 || !strcmp(how, "stay")); i++) {
		at += len / (strcmp(how, "stay") ? 60 : 200);
		if (at > len) at = len;
		say(i > 14 ? "paused" : "playing", at, len, "", 0);
		if (i == 10 && !strcmp(how, "die")) raise(SIGKILL);
		usleep(100000);
	}
	say(!strcmp(how, "end") ? "ended" : "paused", at, len, "", !strcmp(how, "next"));
	return 0;
}
