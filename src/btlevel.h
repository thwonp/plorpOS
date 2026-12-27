/* SPDX-License-Identifier: MIT */
/* Who turns a Bluetooth headset down: itself, or we (plorpos-lxzb.50).
 *
 * bluealsa says yes to every level, also to one that never reached the headset:
 * no AVRCP yet, a report BlueZ lost, or a headset with no absolute volume at
 * all. It then plays at its own level, up to full. So the launcher asks before
 * it lets anyone open one (main.c bt_volume_follow), and btplayer, which has
 * the D-Bus, answers here:
 *
 *   BTL_WANT, the launcher's: "<pcm> <level 0..127> <question>". The level
 *   follows the volume keys, a new connection is a new question.
 *   BTL_MODE, the answer: "<pcm> hard|soft <question>".
 *
 * hard: its transport has a Volume and it moved when it was set. BlueZ from
 * 5.66 on changes it only on the headset's own answer; 5.54 believes what it
 * is told, so there the proof is that a report once made the property.
 * soft: bluealsa's SoftVolume, on that one PCM: it scales the sound, sends
 * nothing to the headset and ignores its reports (3.1, 4.0 and 4.2 alike).
 *
 * One that reports late goes from soft to hard in the order that cannot be
 * loud: the headset down to the level while the sound is still scaled, seen to
 * have gone there, and only then the scaling off. 4.2 keeps SoftVolume on the
 * card, so hard switches it off each time.
 *
 * A transport made or gone: the answer and the permit (outgate.h) go at once,
 * as a new one starts unscaled, on the same link or not. That question is not
 * answered again: the launcher finds the answer gone and asks a new one.
 *
 * Logic only: the includer has the D-Bus, tools/outgate-check.c a made-up one. */
#ifndef BTLEVEL_H
#define BTLEVEL_H

#include "outgate.h"

#include <stdlib.h>
#include <unistd.h>

#ifndef BTL_WANT
#define BTL_WANT "/tmp/tortos_btwant"
#define BTL_MODE "/tmp/tortos_btmode"
#endif

#define BTL_LATE_MS 2000   /* no Volume by then: soft. BlueZ starts AVRCP itself at 2 s */
#define BTL_STEP    10     /* over one step of a headset that has only 15 */

static long now_ms(void);
static void btl_wait(int ms);
static void btl_quiet(int ms);                              /* reports are ours */
static int  btl_volume(const char *transport);              /* -1: it has none */
static bool btl_volume_set(const char *transport, int v);
static bool btl_soft_set(const char *transport, bool on);   /* false: no such PCM */
static bool btl_find(const char *pcm, char *transport, size_t n);

enum { BTL_NEW, BTL_HARD, BTL_SOFT };
#define TRANSPORTS 4
static struct btl_transport {
	char path[160];
	long seen;
	long due; int stage, tries;   /* btplayer's look() */
	int  mode;
	bool late;              /* soft, and now it did report */
} g_tr[TRANSPORTS];
static char g_mended[32];       /* the headset asked again last, and when that ended */
static long g_mended_at;
static long g_btl_void;         /* the question whose answer was taken back */

/* /org/bluez/hci0/dev_A8_F5_E1_4A_93_71/sep1/fd8 is bt_A8_F5_E1_4A_93_71, the
 * name radio.sh publishes (bt_pcm_name in bt-alsa.sh). */
static bool btl_pcm(const char *transport, char *out, size_t n)
{
	const char *dev = strstr(transport, "/dev_");

	if (!dev || strlen(dev) < 5 + 17) return false;
	snprintf(out, n, "bt_%.17s", dev + 5);
	return true;
}

static void btl_withdraw(const char *transport)
{
	static const char *const at[] = { BTL_MODE, OUTGATE_FILE };
	char pcm[32], line[64];

	if (!btl_pcm(transport, pcm, sizeof pcm)) return;
	for (int i = 0; i < 2; i++) {
		FILE *f = fopen(at[i], "r");
		bool its = f && fgets(line, sizeof line, f) && !strncmp(line, pcm, strlen(pcm));

		if (f) fclose(f);
		if (its && i == 0) sscanf(line, "%*s %*s %ld", &g_btl_void);
		if (its) unlink(at[i]);
	}
}

static struct btl_transport *btl_at(const char *path)
{
	for (int i = 0; i < TRANSPORTS; i++)
		if (g_tr[i].path[0] && !strcmp(g_tr[i].path, path)) return &g_tr[i];
	return NULL;
}

static void btl_gone(const char *path)
{
	struct btl_transport *t = btl_at(path);

	btl_withdraw(path);
	if (t) t->path[0] = '\0';
}

/* btplayer has just asked this one for its volume again. One that makes its
 * stream anew at that is not asked once more for the new stream: it would do so
 * each time, and never be used. */
#define BTL_MENDED_MS 10000

static void btl_mended(const char *transport)
{
	if (btl_pcm(transport, g_mended, sizeof g_mended)) g_mended_at = now_ms();
}

/* The oldest makes room. */
static struct btl_transport *btl_added(const char *path)
{
	struct btl_transport *t = btl_at(path);
	char pcm[32];

	btl_withdraw(path);
	for (int i = 0; !t && i < TRANSPORTS; i++) if (!g_tr[i].path[0]) t = &g_tr[i];
	if (!t) {
		t = &g_tr[0];
		for (int i = 1; i < TRANSPORTS; i++) if (g_tr[i].seen < t->seen) t = &g_tr[i];
	}
	memset(t, 0, sizeof *t);
	snprintf(t->path, sizeof t->path, "%s", path);
	t->seen = now_ms();
	if (btl_pcm(path, pcm, sizeof pcm) && !strcmp(pcm, g_mended) && t->seen - g_mended_at < BTL_MENDED_MS)
		t->stage = 1;
	return t;
}

/* Whether the headset goes where it is sent; it is at `level` then. Sent
 * somewhere it is not, by more than one of its steps, or an unchanged Volume
 * would say nothing. Never up, but for a few steps at the very bottom. */
static bool btl_takes(const char *path, int level)
{
	int was = btl_volume(path), to, v;

	if (was < 0) return false;
	to = abs(was - level) >= BTL_STEP && was > level ? level : was >= BTL_STEP ? was - BTL_STEP : was + BTL_STEP;
	btl_quiet(2000);
	if (!btl_volume_set(path, to)) return false;
	for (int i = 0; i < 20; i++) {
		v = btl_volume(path);
		if (v >= 0 && v != was && v < to + BTL_STEP) return to == level || btl_volume_set(path, level);
		btl_wait(50);
	}
	return false;
}

/* Every turn of btplayer's loop. */
static void btl_follow(void)
{
	static long told, next;
	static int  told_mode;
	struct btl_transport *t = NULL;
	char who[32], pcm[32];
	int level, was;
	long ask;
	FILE *f = fopen(BTL_WANT, "r");
	bool asked = f && fscanf(f, "%31s %d %ld", who, &level, &ask) == 3;

	if (f) fclose(f);
	if (!asked || level < 0 || level > 127 || ask == g_btl_void || now_ms() < next) return;
	for (int i = 0; i < TRANSPORTS; i++)      /* the newest, should there be two */
		if (g_tr[i].path[0] && btl_pcm(g_tr[i].path, pcm, sizeof pcm) && !strcmp(pcm, who) &&
		    (!t || g_tr[i].seen > t->seen))
			t = &g_tr[i];
	if (!t) {                                 /* from before btplayer was started */
		char path[160];

		if (btl_find(who, path, sizeof path)) t = btl_added(path);
		else next = now_ms() + 500;
		if (!t) return;
	}
	was = t->mode;
	/* A new question about one that is known: is it still there, and so? */
	if (was != BTL_NEW && ask != told && !btl_soft_set(t->path, was == BTL_SOFT)) {
		btl_gone(t->path);
		return;
	}
	if (t->mode == BTL_NEW || t->late) {
		t->late = false;
		if (btl_takes(t->path, level)) {
			if (btl_soft_set(t->path, false)) t->mode = BTL_HARD;
			else { t->late = true; next = now_ms() + 500; }
		} else if (t->mode == BTL_NEW) {
			/* Nor before btplayer has asked for it again: it reads no signals
			 * then, and a stream made anew would start unscaled. */
			if (btl_volume(t->path) < 0 &&
			    (now_ms() - t->seen < BTL_LATE_MS || (t->due && !t->stage))) return;
			if (btl_soft_set(t->path, true)) t->mode = BTL_SOFT;
			else next = now_ms() + 500;
		}
	}
	if (t->mode == BTL_NEW || (ask == told && t->mode == told_mode && t->mode == was)) return;
	if (t->mode != was)
		fprintf(stderr, "btplayer: %s %s\n", who, t->mode == BTL_HARD ? "takes its volume" :
		        "takes no volume; turned down here");
	if (!(f = fopen(BTL_MODE ".tmp", "w"))) return;
	fprintf(f, "%s %s %ld\n", who, t->mode == BTL_HARD ? "hard" : "soft", ask);
	if (fclose(f) == 0 && rename(BTL_MODE ".tmp", BTL_MODE) == 0) {
		told = ask;
		told_mode = t->mode;
	}
}

#endif
