/* SPDX-License-Identifier: MIT */
/* Host check of a title picked in Video's lists on the RG DS's second screen
 * (src/vid2_ui.h's vid2_pick, with the real vidplay.c), on a clock of its own:
 * the lists closed or Back while it gets ready, and the question over 720p. The
 * launcher's side is made up here; vid_wait goes as vid_ui.h's does, a press
 * that ends it being spent with it. No SDL, no window. */
#include "../src/vidplay.h"
#include "../src/edge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CFG_STR 256
#define P_ROOT "."
#define STATUS "/tmp/plorpos-video2.status"

typedef struct { int d; } aout_state;
typedef struct { struct { unsigned since_ms; } idle; } app;
enum { BESIDE_ON = 1 };
enum { VSRC_LOCAL };

static app A, *g_rgds_app = &A;
static struct { bool autonext; int src; } V = { false, 1 };
static const char NO_PLAYER[] = "no player";
static const char *const child_env[] = { 0 };

/* The script of a case: when the server answers and the picture comes, when the
 * lists are closed and Back is pressed, in ms from the pick; 0 never. */
static struct { unsigned answer, picture, close, back; bool heavy, yes; } C;
static unsigned g_clk, g_t0;
static bool g_closed, g_playing, g_shown;
static int g_said, g_asked, g_begun;

static unsigned since(void) { return g_clk - g_t0; }
static unsigned plat_now_ms(void) { return g_clk; }
static bool musec_heard(void) { return false; }
static bool musec_playing(void) { return false; }
static bool musec_fetching(void) { return false; }
static void musec_pause(void) { }
static aout_state aout_now(void) { return (aout_state){ 0 }; }
static const char *aout_device(const aout_state *s) { (void)s; return ""; }
static void plat_child_audio(const char *a, const char *b) { (void)a; (void)b; }
static void plat_child_audio_reset(void) { }
static bool plat_beside_slept(void) { return false; }
static void plat_beside_refocus(void) { }
static void plat_beside_stop(bool wait) { (void)wait; g_playing = false; }
static int plat_beside_poll(int *rc) { (void)rc; return BESIDE_ON; }
static bool plat_beside_start(char *const argv[], const char *const *env, const char *cwd)
{
	(void)argv; (void)env; (void)cwd;
	return g_playing = true;
}
static void plat_bottom_edge_give(int e) { (void)e; }
static bool plat_bottom_ended(void) { return g_closed; }
static void muse_toast(const char *m) { (void)m; }
typedef struct SDL_Renderer SDL_Renderer;
#define VIDEO_ACCENT 0u
static float plat_scale(void) { return 1; }
static void SDL_RenderSetScale(SDL_Renderer *r, float x, float y) { (void)r; (void)x; (void)y; }
static void toast_draw_r(SDL_Renderer *r, const char *m, unsigned accent) { (void)r; (void)m; (void)accent; }
static void plat_bottom_note(void (*fn)(SDL_Renderer *r), unsigned ms) { (void)fn; (void)ms; }
static void ui_redraw_now(void) { }
static void vid_tick_all(void) { }
static void vid_settings_load(void) { }
static void vm_episode(const vid_item *it, char *out, size_t n) { (void)it; snprintf(out, n, "next"); }
static void vid_say(app *a, const char *m) { (void)a; (void)m; g_said++; }

static char g_alang[VPL_LANG], g_slang[VPL_LANG];
static void keep(bool subs) { (void)subs; }
static const vpl_langs VID_LANGS = { g_alang, g_slang, keep };

typedef struct { vr_session s; } vid_ses;
static void vid_ses_make(vid_ses *s, const vid_on *o, const char *status)
{
	(void)o;
	memset(s, 0, sizeof *s);
	s->s.title = s->s.subtitle = s->s.sink = s->s.ca = s->s.alang = s->s.slang = "";
	s->s.status = status;
}

static bool s_ready(void) { return true; }
static const char *s_why(void) { return ""; }
static void s_ask(const vid_item *it, long start_ms, const char *sub) { (void)it; (void)start_ms; (void)sub; g_begun++; }
static int s_poll(vid_play *p)
{
	if (since() < C.answer) return 0;
	memset(p, 0, sizeof *p);
	p->heavy = C.heavy;
	return 1;
}
static void s_cancel(void) { }
static void s_report(const vid_item *it, const vid_play *p, bool paused, long at, long len)
{
	(void)it; (void)p; (void)paused; (void)at; (void)len;
}
static void s_stopped(const vid_item *it, const vid_play *p, long at, long len, bool done)
{
	(void)it; (void)p; (void)at; (void)len; (void)done;
}
static const vid_src BESIDE = { .name = "S", .ready = s_ready, .why = s_why, .play_ask = s_ask, .play_poll = s_poll,
                                .play_cancel = s_cancel, .report = s_report, .stopped = s_stopped };
static const vid_src S = { .name = "S", .ready = s_ready, .why = s_why, .beside = &BESIDE };
static const vid_src *vid_cur(void) { return &S; }
const vid_src *vid_server_of(const char *path, vid_item *out) { (void)path; (void)out; return NULL; }

static void muse_poll(void);
static int vid_wait(app *a, const char *msg, int (*poll)(void *), void *ctx)
{
	int r = 0;

	(void)a; (void)msg;
	while ((r = poll(ctx)) == 0 && since() < 60000) {
		FILE *f;

		g_clk += 16;
		muse_poll();
		if (g_playing && !g_shown && since() >= C.picture && (f = fopen(STATUS, "w"))) {
			fputs("state=playing\nat_ms=1000\nlen_ms=100000\n", f);
			fclose(f);
			g_shown = true;
		}
		if (C.close && since() >= C.close) { C.close = 0; g_closed = true; break; }
		if (C.back && since() >= C.back) { C.back = 0; break; }
	}
	return r;
}

static bool vid_confirm(app *a, const char *head, const char *name, const char *msg, const char *yes)
{
	(void)a; (void)head; (void)name; (void)msg; (void)yes;
	g_asked++;
	return C.yes;
}

#include "../src/vid2_ui.h"

static void muse_poll(void) { vid2_tick(); }

static int g_n, g_bad;
#define OK(c, what) do { g_n++; if (!(c)) { g_bad++; fprintf(stdout, "FAIL: %s (%u ms)\n", what, since()); } } while (0)

static const vid_item FILM = { .kind = VK_MOVIE, .id = "film" };

static void fresh(void)
{
	vid2_stop();
	memset(&C, 0, sizeof C);
	g_closed = g_shown = g_vid_sec_over = false;
	g_said = g_asked = g_begun = 0;
	g_t0 = g_clk;
}

int main(void)
{
	char player[] = "/tmp/vid2-check-XXXXXX", elf[64];
	FILE *f;

	/* vid2_play looks for a player under P_ROOT, the current folder. */
	if (!mkdtemp(player) || chdir(player)) return 1;
	snprintf(elf, sizeof elf, "%s/plorpos-video", player);
	if (!(f = fopen(elf, "w"))) return 1;
	fclose(f);
	chmod(elf, 0755);
	(void)g_vid_sec; (void)vid2_ended; (void)vid2_heard; (void)vid2_take;

	fresh(); C.answer = 2000; C.picture = 4000;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(since() >= 4000 && since() < 4500 && g_vid_sec_over && vid2_heard(), "a pick: the lists make way for its picture");

	fresh(); C.answer = 20000; C.picture = 25000; C.close = 1000;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(since() < 1500 && vpb_is() == VPB_ASKED, "closed while the server is asked: at once, and it is still to come");
	OK(!g_said && !g_asked, "and nothing is said in lists that are closed");

	fresh(); C.answer = 1000; C.picture = 25000; C.close = 3000;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(since() < 3500 && vpb_is() == VPB_ON, "closed while the picture is awaited: at once, and it is still to come");

	fresh(); C.answer = 20000; C.back = 1000;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(since() < 1500 && vpb_is() == VPB_OFF, "Back while the server is asked: none of it");

	fresh(); C.answer = 1000; C.picture = 9000; C.back = 3000;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(since() < 3500 && vpb_is() == VPB_OFF, "Back while the picture is awaited: none of it");

	fresh(); C.answer = 1000; C.picture = 2000; C.heavy = C.yes = true;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(g_asked == 1 && vid2_heard(), "over 720p: asked, and played after a yes");

	fresh(); C.answer = 1000; C.picture = 2000; C.heavy = true;
	vid2_pick(&A, &FILM, 0, NULL);
	OK(g_asked == 1 && vpb_is() == VPB_OFF, "and not after a no");

	fresh(); C.answer = 5000; C.picture = 6000; C.close = 1000; C.heavy = C.yes = true;
	vid2_pick(&A, &FILM, 0, NULL);
	g_closed = false;                          /* the lists opened again */
	vid2_pick(&A, &FILM, 0, NULL);
	OK(g_asked == 1 && g_begun == 1 && vid2_heard(), "picked again while it is asked for: asked about, not asked for anew");

	vid2_stop();
	unlink(elf);
	(void)!chdir("/");
	rmdir(player);
	printf("vid2-check: %d cases%s\n", g_n, g_bad ? " - FAILED" : "");
	return g_bad != 0;
}
