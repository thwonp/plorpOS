/* SPDX-License-Identifier: MIT */
/* A USB DAC's or USB headset's own keys (plorpos-j0b5.1).
 *
 * Such a device is two things to the kernel: a sound card and a small HID
 * keyboard on the same USB device. The FiiO KA13's keyboard has two keys,
 * measured 2026-11-30: a hold of + is KEY_PREVIOUSSONG, a hold of - is
 * KEY_NEXTSONG; its short presses move a volume inside the DAC that no host
 * is told of. USB-C earbuds with a remote send VOLUMEUP/VOLUMEDOWN and
 * PLAYPAUSE. Nothing read any of them.
 *
 * Every two seconds /proc/bus/input/devices is looked at for a USB keyboard
 * whose USB device also has a sound card - so a USB keyboard or pad is left
 * alone. Track keys become the note btplayer leaves for a Bluetooth headset's
 * (/tmp/tortos_btkey, tmpfs), which musec_poll hands to Muse; volume keys
 * step the level as the device's own keys do. Presses only, not the
 * kernel's auto-repeat. */
#include "plat_tmp.h"
#include "usbkeys.h"
#include "platform.h"

#if defined(__linux__) && !defined(PLATFORM_ANDROID)
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define USBKEYS_MAX 2

static struct { int fd; char node[24]; } g_kbd[USBKEYS_MAX] = { { -1, "" }, { -1, "" } };

/* The USB device an input's sysfs path is under has a sound card. The path
 * runs .../usb7/7-1/7-1:1.0/0003:2972:0062.0001/input/input3: the interface
 * is the first component that starts with a digit and has a '-' and a ':',
 * and the USB device is the directory it is in. */
static bool on_sound_card(const char *sysfs)
{
	const char *c = sysfs;
	char pat[300];
	glob_t g;
	bool yes;

	while ((c = strchr(c, '/'))) {
		size_t len = strcspn(++c, "/");

		if (*c >= '0' && *c <= '9' && memchr(c, '-', len) && memchr(c, ':', len)) break;
	}
	if (!c) return false;
	snprintf(pat, sizeof pat, "/sys%.*s*/sound", (int)(c - sysfs), sysfs);
	yes = glob(pat, 0, NULL, &g) == 0;
	globfree(&g);
	return yes;
}

static void find(void)
{
	FILE *f = fopen("/proc/bus/input/devices", "r");
	char line[320], name[96] = "", sysfs[320] = "";
	bool usb = false;

	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		char node[24], *ev;
		int i, slot = -1, have = 0;

		if (!strncmp(line, "I: ", 3)) { usb = strstr(line, "Bus=0003") != NULL; sysfs[0] = '\0'; continue; }
		if (!strncmp(line, "N: Name=", 8)) { snprintf(name, sizeof name, "%.90s", line + 8); name[strcspn(name, "\n")] = '\0'; continue; }
		if (!strncmp(line, "S: Sysfs=", 9)) { snprintf(sysfs, sizeof sysfs, "%s", line + 9); sysfs[strcspn(sysfs, "\n")] = '\0'; continue; }
		if (!usb || strncmp(line, "H: Handlers=", 12) || !(ev = strstr(line, "event"))) continue;
		usb = false;
		snprintf(node, sizeof node, "/dev/input/%.*s", (int)strspn(ev, "event0123456789"), ev);
		for (i = 0; i < USBKEYS_MAX; i++) {
			if (g_kbd[i].fd >= 0 && !strcmp(g_kbd[i].node, node)) have = 1;
			if (g_kbd[i].fd < 0 && slot < 0) slot = i;
		}
		if (have || slot < 0 || !on_sound_card(sysfs)) continue;
		if ((g_kbd[slot].fd = open(node, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0) {
			snprintf(g_kbd[slot].node, sizeof g_kbd[slot].node, "%s", node);
			fprintf(stderr, "usbkeys: watching %s, %s\n", node, name);
		}
	}
	fclose(f);
}

static void btkey_write(const char *act)
{
	struct timespec t;
	FILE *f = fopen(PLAT_TMP "/tortos_btkey.new", "w");

	if (!f) return;
	clock_gettime(CLOCK_MONOTONIC, &t);
	fprintf(f, "%s %ld\n", act, (long)t.tv_sec * 1000 + t.tv_nsec / 1000000);
	if (fclose(f) == 0) rename(PLAT_TMP "/tortos_btkey.new", PLAT_TMP "/tortos_btkey");
}

void usbkeys_poll(bool volume)
{
	static unsigned next_find;
	unsigned now = plat_now_ms();
	int i;

	if ((int)(now - next_find) >= 0) {
		find();
		next_find = now + 2000;
	}
	for (i = 0; i < USBKEYS_MAX; i++) {
		struct input_event ev;
		ssize_t n;

		if (g_kbd[i].fd < 0) continue;
		while ((n = read(g_kbd[i].fd, &ev, sizeof ev)) == (ssize_t)sizeof ev) {
			if (ev.type != EV_KEY || ev.value != 1) continue;
			switch (ev.code) {
			case KEY_PLAYPAUSE: case KEY_PLAYCD: case KEY_PLAY: btkey_write("toggle"); break;
			case KEY_PAUSE: case KEY_PAUSECD: case KEY_STOPCD:  btkey_write("pause");  break;
			case KEY_NEXTSONG:     btkey_write("next"); break;
			case KEY_PREVIOUSSONG: btkey_write("prev"); break;
			case KEY_VOLUMEUP:   if (volume) plat_volume_nudge(+1); break;
			case KEY_VOLUMEDOWN: if (volume) plat_volume_nudge(-1); break;
			}
		}
		if (n < 0 && errno != EAGAIN) {          /* unplugged */
			close(g_kbd[i].fd);
			g_kbd[i].fd = -1;
			g_kbd[i].node[0] = '\0';
		}
	}
}
#else
void usbkeys_poll(bool volume) { (void)volume; }
#endif
