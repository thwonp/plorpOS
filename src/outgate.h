/* SPDX-License-Identifier: MIT */
/* Whether a USB DAC or a Bluetooth headset may be opened (plorpos-lxzb.48, .50).
 *
 * Both wake at a volume of their own, often full. The launcher sets the level
 * (main.c bt_volume_follow), but whoever holds one opens it again by himself
 * when it was pulled and put back - in a sleep, or faster than the launcher
 * looks - and was then heard before the level was. So the launcher writes here
 * which connection has taken its level, by the node the kernel makes anew for
 * each: the card's /dev/snd/controlC<N>, the link's /sys/class/bluetooth/
 * hci0:<handle>. Player, Muse, pico8sdl.so and Diatom ask before each open; no
 * is "it would not open", which they all handle.
 *
 * Line 1 the output, then "<node> <inode> <mtime s>" each. The codec is never
 * asked about. Diatom has the same file, port/outgate.h: change both. */
#ifndef OUTGATE_H
#define OUTGATE_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifndef OUTGATE_FILE
#define OUTGATE_FILE "/tmp/plorpos-out-ok"
#endif

static inline bool outgate_ok(const char *pcm)
{
	char line[192], path[128];
	bool ok = false;
	int nodes = 0;
	FILE *f;

	if (!pcm || (!strstr(pcm, "CARD=") && !strstr(pcm, "bt_"))) return true;
	if (!(f = fopen(OUTGATE_FILE, "r"))) return false;
	if (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = '\0';
		ok = line[0] && strstr(pcm, line);   /* "plug:bt_..." too */
	}
	while (ok && fgets(line, sizeof line, f)) {
		unsigned long long ino;
		long long s;
		struct stat st;

		ok = sscanf(line, "%127s %llu %lld", path, &ino, &s) == 3 && stat(path, &st) == 0 &&
		     (unsigned long long)st.st_ino == ino && (long long)st.st_mtime == s;
		nodes++;
	}
	fclose(f);
	return ok && nodes;
}

#endif
