/* SPDX-License-Identifier: MIT */
/* A video on the RG DS's other screen, beside the shelf or a game
 * (plorpos-b94k.48). Part of vid_ui.h, which includes it once. The play itself
 * is vidplay.c's vpb_; this is its player and what the launcher asks of it.
 *
 * vid2_play starts one and returns at once; muse_poll ticks it from then on, in
 * a game too. vid2_stop ends it, its place told. vid2_on: what it is, asked for
 * or on, NULL none. vid2_heard: its sound is on, so the game's should not be. */

#define VID2_SESSION "/tmp/plorpos-video2.session"
#define VID2_STATUS  "/tmp/plorpos-video2.status"

static bool g_vid2_ran;              /* one has been on, this run */
static bool g_vid2_over;             /* one has ended, and Video's list has its old place */

static const vid_on *vid2_on(void);

/* Muse and the video are not heard together: the one that started last goes on.
 * Muse is paused as ever; the player pauses when its sound is said to have
 * nowhere to go (sound_tick, as in the full screen's vid_tick), and a finger on
 * it then plays it again. */
static bool g_vid2_yields;           /* to Muse */

static void vid2_sound(void)
{
	static bool muse_was, vid_was;
	bool muse = musec_playing(), vid = vid2_heard();
	aout_state s;
	const char *out;

	if (muse && !muse_was) { g_vid2_yields = true; vpb_hold(); }
	if (vid && !vid_was) {
		g_vid2_yields = false;
		if (muse) musec_pause();
	}
	muse_was = muse;
	vid_was = vid;
	if (!vid2_on()) return;
	s = aout_now();
	out = aout_device(&s);
	plat_child_audio(muse && g_vid2_yields ? NULL : out, out);   /* the second: a headset that went */
}

static bool vid2_player(vid_on *o)
{
	char elf[CFG_STR * 2];
	char *argv[] = { elf, (char *)VID2_SESSION, NULL };
	const vid_item *next = vpb_next();
	char after[300];
	vid_ses ses;

	snprintf(elf, sizeof elf, "%s/plorpos-video", P_ROOT);
	vid_ses_make(&ses, o, VID2_STATUS);
	ses.s.second = true;
	if (next) vm_episode(next, after, sizeof after);
	ses.s.next = next ? after : NULL;
	unlink(VID2_STATUS);
	if (!o->paused) {                /* paused: Muse may have begun since it was asked for */
		if (musec_playing()) musec_pause();
		g_vid2_yields = false;
	}
	plat_child_audio_reset();
	return vr_write(VID2_SESSION, &o->p, &ses.s) && plat_beside_start(argv, child_env, P_ROOT);
}

static bool vid2_player_over(int *rc)
{
	*rc = -1;
	return plat_beside_poll(rc) != BESIDE_ON;
}

static void vid2_player_stop(void) { plat_beside_stop(true); }
static void vid2_say(const char *msg) { muse_toast(msg); }
static bool vid2_autonext(void) { return V.autonext; }

static const vid_on *vid2_on(void) { return vpb_on(); }

static void vid2_gone(void)
{
	unlink(VID2_STATUS);
	unlink(VID2_SESSION);            /* a player that never started left it */
	g_vid2_over = true;
	ui_redraw_now();
}

static bool vid2_ended(void)
{
	bool was = g_vid2_over;

	g_vid2_over = false;
	return was;
}

static void vid2_stop(void)
{
	if (!vid2_on()) return;
	vpb_stop();
	vid2_gone();
}

static void vid2_tick(void)
{
	static int touches;
	static unsigned sources;
	const vid_on *o;

	/* Muse's dark ticks too: nothing starts there. */
	if (plat_beside_slept()) { vpb_hold(); return; }
	vid2_sound();
	/* What a server missed, in a game too, which ticks no source. */
	if (g_vid2_ran && plat_now_ms() - sources >= 1000) { sources = plat_now_ms(); vid_tick_all(); }
	if (!vid2_on()) return;
	vpb_tick(plat_now_ms());
	if (!(o = vid2_on())) { vid2_gone(); return; }
	if (o->st.touches != touches && (touches = o->st.touches) > 0) {
		plat_beside_refocus();
		if (g_rgds_app) g_rgds_app->idle.since_ms = plat_now_ms();   /* somebody is there */
	}
}

/* From Video's source as it is now, from its place, instead of any that is on. */
static void vid2_play(app *a, const vid_item *it)
{
	char elf[CFG_STR * 2];
	static const vpb_ops OPS = { VID2_STATUS, vid2_player, vid2_player_over, vid2_player_stop, vid2_say, vid2_autonext };

	snprintf(elf, sizeof elf, "%s/plorpos-video", P_ROOT);
	if (access(elf, X_OK) != 0) { vid_say(a, NO_PLAYER); return; }
	vid_settings_load();
	g_vid2_ran = true;
	vpb_play(&OPS, vid_cur(), V.src == VSRC_LOCAL, &VID_LANGS, it, it->at_ms, NULL, plat_now_ms());
	muse_toast("Starting on the second screen");      /* a server takes seconds */
}

static bool vid2_heard(void)
{
	return vpb_is() == VPB_ON && vpb_on()->st.state == VPL_PLAYING;
}

/* `it` is to play full screen. Where it is the one on there, it moves over: on
 * from its place, unless another was asked for. */
static const vid_item *vid2_take(const vid_item *it, long *start_ms)
{
	static vid_item moved;

	if (!vpb_has(vid_cur(), it) || *start_ms != it->at_ms) return it;
	moved = *it;
	vpb_take(&moved, start_ms);
	vid2_gone();
	return &moved;
}
