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

static bool g_vid2_over;             /* one has ended, and Video's list has its old place */

static bool vid2_player(vid_on *o)
{
	char elf[CFG_STR * 2];
	char *argv[] = { elf, (char *)VID2_SESSION, NULL };
	vid_ses ses;

	snprintf(elf, sizeof elf, "%s/plorpos-video", P_ROOT);
	vid_ses_make(&ses, o, VID2_STATUS);
	ses.s.second = true;
	unlink(VID2_STATUS);
	if (musec_playing()) musec_pause();
	return vr_write(VID2_SESSION, &o->p, &ses.s) && plat_beside_start(argv, child_env, P_ROOT);
}

static bool vid2_player_over(int *rc)
{
	*rc = -1;
	return plat_beside_poll(rc) != BESIDE_ON;
}

static void vid2_player_stop(void) { plat_beside_stop(true); }
static void vid2_say(const char *msg) { muse_toast(msg); }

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
	const vid_on *o;

	if (!vid2_on()) return;
	vpb_tick(plat_now_ms());
	if (!(o = vid2_on())) { vid2_gone(); return; }
	if (o->st.touches != touches && (touches = o->st.touches) > 0) plat_beside_refocus();
}

/* From Video's source as it is now, instead of any that is on. */
__attribute__((unused)) static void vid2_play(const vid_item *it, long start_ms, const char *sub)
{
	static const vpb_ops OPS = { VID2_STATUS, vid2_player, vid2_player_over, vid2_player_stop, vid2_say };

	vid_settings_load();
	vpb_play(&OPS, vid_cur(), V.src == VSRC_LOCAL, &VID_LANGS, it, start_ms, sub, plat_now_ms());
}

__attribute__((unused)) static bool vid2_heard(void)
{
	return vpb_is() == VPB_ON && vpb_on()->st.state == VPL_PLAYING;
}

/* `it` is to play full screen. Where it is the one on there, it moves over: on
 * from its place, unless another was asked for. */
static const vid_item *vid2_take(const vid_item *it, long *start_ms)
{
	static vid_item moved;
	const vid_on *o = vid2_on();
	long at;

	if (!o || *start_ms != it->at_ms || strcmp(o->s->name, vid_cur()->name) || o->it.srv != it->srv || strcmp(o->it.id, it->id)) return it;
	moved = *it;
	at = vpb_stop();
	vid2_gone();
	if (at >= 0) moved.at_ms = *start_ms = at;
	return &moved;
}
