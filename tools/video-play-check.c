/* SPDX-License-Identifier: MIT */
/* The video player itself, both its threads as they are, with a stand-in for
 * mpv, the window and the clock (part of tools/video-check.c). Each play is a
 * process of its own, run and frozen as plat_run does it; what it is told by
 * the server, the pad and the clock is in memory shared with this one, and
 * what it makes of it is read from its status file. */
#include <stdbool.h>
#include <time.h>

static int play_clock(clockid_t id, struct timespec *t);
#define VIDEO_HOST                      /* the sound's files where $VIDEO_AUDIO says */
#include "../src/video/audio.c"
#undef VIDEO_HOST
#define clock_gettime play_clock
#define main player_main
#include "../src/video/player.c"
#undef main
#undef clock_gettime

#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include "../src/vidrun.h"

static int fails, runs;
#define OK(c, ...) do { runs++; if (!(c)) { fails++; printf("  !! play %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* What a play is told, and what it asked for. */
typedef struct {
	atomic_llong ahead;                /* the clock's, past the real one: ms */
	atomic_bool serve, seeks;          /* a load, a seek is answered */
	atomic_bool drop;                  /* the stream breaks, once */
	atomic_bool eof;                   /* or ends, once */
	atomic_bool dry;                   /* nothing comes: buffering */
	atomic_bool hang;                  /* the video engine's library does not come back */
	atomic_int pos;                    /* the place, s */
	atomic_int key;                    /* pressed next, + 1 */
	atomic_int touch;                  /* SDL's type of a finger's event, 0 none; where, in thousandths */
	atomic_int tx, ty;
	atomic_int pads;                   /* times the pad was opened or read */
	atomic_bool named, full;           /* the window: "plorpOS Video"; asked to be fullscreen */
	atomic_int ao;                     /* 0 no output yet, 1 "null", 2 "alsa" */
	atomic_int loads, sent, reloads, start;
	atomic_int bar, bars;              /* the level bar: 1 up, 2 taken off; times asked */
	atomic_int pid;
} world;

typedef struct { pid_t pid; world *w; char st[80], sound[80]; vr_status s; int rc; bool gone; } play;

static world *W;

static int play_clock(clockid_t id, struct timespec *t)
{
	int rc = clock_gettime(id, t);
	long long ms = t->tv_nsec / 1000000 + atomic_load(&W->ahead);

	t->tv_sec += ms / 1000;
	t->tv_nsec = ms % 1000 * 1000000 + t->tv_nsec % 1000000;
	return rc;
}

/* ---- mpv ---- */

static struct { mpv_event_id q[64]; int in, out; bool woken; pthread_mutex_t mu; pthread_cond_t cv; }
	F = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };

static void push(mpv_event_id id)
{
	pthread_mutex_lock(&F.mu);
	F.q[F.in++ % 64] = id;
	pthread_cond_signal(&F.cv);
	pthread_mutex_unlock(&F.mu);
}

mpv_event *mpv_wait_event(mpv_handle *h, double s)
{
	static mpv_event e;
	static mpv_event_end_file end = { MPV_END_FILE_REASON_ERROR, 0 };
	struct timespec t;

	(void)h;
	pthread_mutex_lock(&F.mu);
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_nsec += (long)(s * 1e9);
	if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
	while (F.in == F.out && !F.woken && !atomic_load(&W->drop) && !atomic_load(&W->eof))
		if (pthread_cond_timedwait(&F.cv, &F.mu, &t) == ETIMEDOUT) break;
	F.woken = false;
	e = (mpv_event){ .data = &end };
	end.reason = atomic_load(&W->eof) ? MPV_END_FILE_REASON_EOF : MPV_END_FILE_REASON_ERROR;
	if (atomic_exchange(&W->eof, false) || atomic_exchange(&W->drop, false)) e.event_id = MPV_EVENT_END_FILE;
	else if (F.in != F.out) e.event_id = F.q[F.out++ % 64];
	pthread_mutex_unlock(&F.mu);
	return &e;
}

void mpv_wakeup(mpv_handle *h)
{
	(void)h;
	pthread_mutex_lock(&F.mu);
	F.woken = true;
	pthread_cond_signal(&F.cv);
	pthread_mutex_unlock(&F.mu);
}

int mpv_command_async(mpv_handle *h, uint64_t id, const char **a)
{
	(void)h; (void)id;
	if (!strcmp(a[0], "loadfile")) {
		atomic_fetch_add(&W->loads, 1);
		if (!atomic_load(&W->serve)) return 0;
		atomic_store(&W->pos, atomic_load(&W->start));
		push(MPV_EVENT_FILE_LOADED);
		push(MPV_EVENT_PLAYBACK_RESTART);
	} else if (!strcmp(a[0], "seek")) {
		atomic_fetch_add(&W->sent, 1);
		if (!atomic_load(&W->seeks)) return 0;
		atomic_fetch_add(&W->pos, (int)lround(atof(a[1])));
		push(MPV_EVENT_PLAYBACK_RESTART);
	}
	return 0;
}

int mpv_command_string(mpv_handle *h, const char *s)
{
	(void)h;
	if (!strcmp(s, "ao-reload")) atomic_fetch_add(&W->reloads, 1);
	return 0;
}

int mpv_set_property_string(mpv_handle *h, const char *k, const char *v)
{
	(void)h;
	if (!strcmp(k, "start")) atomic_store(&W->start, atoi(v));
	return 0;
}

atomic_llong cedar_since;
int mpv_get_property(mpv_handle *h, const char *k, mpv_format f, void *out)
{
	(void)h;
	if (atomic_load(&W->hang)) {
		atomic_store(&cedar_since, ms_now());
		while (atomic_load(&W->hang)) usleep(2000);
		atomic_store(&cedar_since, 0);
	}
	if (!strcmp(k, "time-pos") && atomic_load(&W->pos) >= 0) { *(double *)out = atomic_load(&W->pos); return 0; }
	if (!strcmp(k, "paused-for-cache") && f == MPV_FORMAT_FLAG) { *(int *)out = atomic_load(&W->dry); return 0; }
	return -1;
}

/* No hook is ever called: what it sets (lighten) is for four A53 cores, not this PC. */
int mpv_hook_add(mpv_handle *h, uint64_t u, const char *n, int p) { (void)h; (void)u; (void)n; (void)p; return 0; }
int mpv_hook_continue(mpv_handle *h, uint64_t id) { (void)h; (void)id; return 0; }

char *mpv_get_property_string(mpv_handle *h, const char *k)
{
	int ao = atomic_load(&W->ao);

	(void)h;
	return strcmp(k, "current-ao") || !ao ? NULL : strdup(ao == 1 ? "null" : "alsa");
}

/* mpv has threads of its own, and a signal may be given to any of them. */
static void *idle(void *p) { for (;;) usleep(10000); return p; }
mpv_handle *mpv_create(void)
{
	pthread_t t;

	for (int i = 0; i < 12; i++) if (pthread_create(&t, NULL, idle, NULL) == 0) pthread_detach(t);
	return (mpv_handle *)&F;
}
int mpv_initialize(mpv_handle *h) { (void)h; return 0; }
void mpv_terminate_destroy(mpv_handle *h) { (void)h; }
const char *mpv_error_string(int e) { (void)e; return ""; }
void mpv_free(void *p) { free(p); }
int mpv_set_option_string(mpv_handle *h, const char *k, const char *v) { (void)h; (void)k; (void)v; return 0; }
int mpv_set_property_async(mpv_handle *h, uint64_t i, const char *k, mpv_format f, void *v)
{ (void)h; (void)i; (void)f; (void)v; if (!strcmp(k, "vid")) push(MPV_EVENT_SET_PROPERTY_REPLY); return 0; }
int mpv_command_node_async(mpv_handle *h, uint64_t i, mpv_node *n)
{
	(void)h; (void)i;
	/* osd-overlay, its id and format: the level bar's is 2. */
	if (n->u.list->values[1].u.int64 == 2) {
		atomic_store(&W->bar, strcmp(n->u.list->values[2].u.string, "none") ? 1 : 2);
		atomic_fetch_add(&W->bars, 1);
	}
	return 0;
}
int mpv_request_log_messages(mpv_handle *h, const char *l) { (void)h; (void)l; return 0; }
int mpv_render_context_create(mpv_render_context **r, mpv_handle *h, mpv_render_param *p)
{ (void)h; (void)p; *r = (mpv_render_context *)&F; return 0; }
void mpv_render_context_free(mpv_render_context *r) { (void)r; }
void mpv_render_context_set_update_callback(mpv_render_context *r, void (*f)(void *), void *p) { (void)r; (void)f; (void)p; }
uint64_t mpv_render_context_update(mpv_render_context *r) { (void)r; return 0; }
int mpv_render_context_render(mpv_render_context *r, mpv_render_param *p) { (void)r; (void)p; return 0; }
void mpv_render_context_report_swap(mpv_render_context *r) { (void)r; }

/* ---- the window and the pad ---- */

int SDL_Init(Uint32 f) { (void)f; return 0; }
void SDL_Quit(void) { }
const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *k, const char *v) { (void)k; (void)v; return SDL_TRUE; }
int SDL_GetDesktopDisplayMode(int i, SDL_DisplayMode *m) { (void)i; m->w = 640; m->h = 480; return 0; }
SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f)
{
	(void)x; (void)y; (void)w; (void)h;
	atomic_store(&W->named, !strcmp(t, "plorpOS Video"));
	atomic_store(&W->full, (f & SDL_WINDOW_FULLSCREEN) != 0);
	return (SDL_Window *)&F;
}
void SDL_DestroyWindow(SDL_Window *w) { (void)w; }
int SDL_ShowCursor(int on) { (void)on; return 0; }
int SDL_PollEvent(SDL_Event *e)
{
	int t = atomic_exchange(&W->touch, 0);

	if (!t) return 0;
	memset(e, 0, sizeof *e);
	e->type = (Uint32)t;
	e->tfinger.x = atomic_load(&W->tx) / 1000.0f;
	e->tfinger.y = atomic_load(&W->ty) / 1000.0f;
	return 1;
}
int SDL_GetNumTouchFingers(SDL_TouchID id) { (void)id; return 1; }
int SDL_GL_SetAttribute(SDL_GLattr a, int v) { (void)a; (void)v; return 0; }
SDL_GLContext SDL_GL_CreateContext(SDL_Window *w) { (void)w; return (SDL_GLContext)&F; }
void SDL_GL_DeleteContext(SDL_GLContext g) { (void)g; }
int SDL_GL_SetSwapInterval(int i) { (void)i; return 0; }
void SDL_GL_GetDrawableSize(SDL_Window *w, int *x, int *y) { (void)w; *x = 640; *y = 480; }
unsigned vp_turn_begin(int w, int h) { (void)w; (void)h; return 1; }
void vp_turn_end(int w, int h, vp_turn t) { (void)w; (void)h; (void)t; }
void SDL_GL_SwapWindow(SDL_Window *w) { (void)w; }
void *SDL_GL_GetProcAddress(const char *n) { (void)n; return NULL; }
SDL_bool SDL_GL_ExtensionSupported(const char *n) { (void)n; return SDL_TRUE; }

bool plat_pad_init(void) { atomic_fetch_add(&W->pads, 1); return true; }
void plat_input_flush(void) { }
void plat_pad_poll(in_state *st)
{
	int k = atomic_exchange(&W->key, 0);

	atomic_fetch_add(&W->pads, 1);
	memset(st, 0, sizeof *st);
	if (k) st->pressed[k - 1] = true;
}

/* ---- a play ---- */

static char where[] = "/tmp/video-play-XXXXXX";
static const char *g_more = "";           /* lines more for the session */

static void begin(play *p, int n, long start_ms, bool converted, bool serve)
{
	char ses_path[80], *argv[] = { "plorpos-video", ses_path, NULL };
	FILE *f;

	memset(p, 0, sizeof *p);
	p->w = mmap(NULL, sizeof *p->w, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (p->w == MAP_FAILED) { perror("mmap"); exit(1); }
	atomic_store(&p->w->serve, serve);
	atomic_store(&p->w->seeks, true);
	atomic_store(&p->w->pos, -1);
	atomic_store(&p->w->ao, 2);
	snprintf(ses_path, sizeof ses_path, "%s/%d", where, n);
	snprintf(p->st, sizeof p->st, "%s/%d.st", where, n);
	snprintf(p->sound, sizeof p->sound, "%s/%d.snd", where, n);
	if (!(f = fopen(ses_path, "w"))) { perror(ses_path); exit(1); }
	fprintf(f, "url=http://localhost/x\nstart_ms=%ld\ndur_ms=7200000\nconverted=%d\nstatus=%s\n%s", start_ms, converted, p->st, g_more);
	fclose(f);
	fflush(stdout);
	if ((p->pid = fork()) == 0) {
		setpgid(0, 0);
		W = p->w;
		char level[100];

		setenv("VIDEO_AUDIO", p->sound, 1);
		snprintf(level, sizeof level, "%s.lvl", p->sound);
		setenv("VIDEO_LEVEL", level, 1);
		if (!freopen("/dev/null", "w", stderr)) _exit(9);
		_exit(player_main(2, argv));
	}
	setpgid(p->pid, p->pid);
}

static bool over(play *p)
{
	int st;

	if (!p->gone && waitpid(p->pid, &st, WNOHANG) == p->pid) { p->gone = true; p->rc = st; }
	return p->gone;
}

static bool is(play *p, vr_state s) { return vr_read(p->st, &p->s) && p->s.state == s; }

/* Until it says `s`, 3 s at most. */
static bool until(play *p, vr_state s)
{
	for (int i = 0; i < 600 && !is(p, s); i++) usleep(5000);
	return p->s.state == s;
}

static bool until_over(play *p)
{
	for (int i = 0; i < 600 && !over(p); i++) usleep(5000);
	vr_read(p->st, &p->s);
	return p->gone;
}

static void pass(play *p, int ms) { atomic_fetch_add(&p->w->ahead, ms); usleep(130000); }
static void press_key(play *p, in_button b) { atomic_store(&p->w->key, b + 1); usleep(60000); }

/* As plat_run: stopped for a screen of the launcher's or a sleep. */
static void freeze(play *p)
{
	int st;

	kill(-p->pid, SIGSTOP);
	waitpid(p->pid, &st, WUNTRACED);
}
static void thaw(play *p, int ms) { atomic_fetch_add(&p->w->ahead, ms); kill(-p->pid, SIGCONT); }

static void end(play *p)
{
	char f[100];

	if (!p->gone) { kill(p->pid, SIGKILL); waitpid(p->pid, &p->rc, 0); p->gone = true; }
	unlink(p->st);
	unlink(p->sound);
	snprintf(f, sizeof f, "%s-now", p->sound);
	unlink(f);
	munmap(p->w, sizeof *p->w);
}

/* Time asleep is not time waited: whichever thread runs first after it. */
enum { LOADS, BUFFERS, DROPPED };
static void asleep(int kind, const char *name)
{
	enum { ROUNDS = 6, AT_ONCE = 8 };
	static play p[AT_ONCE];
	int bad = 0, unpaused = 0;

	for (int r = 0; r < ROUNDS; r++) {
		for (int i = 0; i < AT_ONCE; i++) begin(&p[i], i, 500000, false, kind != LOADS);
		for (int i = 0; i < AT_ONCE; i++) {
			if (!until(&p[i], kind == LOADS ? VPL_LOADING : VPL_PLAYING)) bad++;
			if (kind == BUFFERS) atomic_store(&p[i].w->dry, true);
			if (kind == DROPPED) { atomic_store(&p[i].w->serve, false); atomic_store(&p[i].w->drop, true); }
		}
		usleep(250000);                  /* the wait is under way */
		for (int i = 0; i < AT_ONCE; i++) freeze(&p[i]);
		for (int i = 0; i < AT_ONCE; i++) {
			if (kind == DROPPED) atomic_store(&p[i].w->drop, true);   /* and what broke meanwhile */
			thaw(&p[i], 36000);
		}
		usleep(300000);
		for (int i = 0; i < AT_ONCE; i++) {
			if (over(&p[i])) bad++;
			else if (kind == BUFFERS && !until(&p[i], VPL_PAUSED)) unpaused++;
			end(&p[i]);
		}
	}
	OK(!bad, "%s: %d of %d plays ended by a sleep", name, bad, ROUNDS * AT_ONCE);
	OK(!unpaused, "%s: %d not paused after it", name, unpaused);
}

/* 30 s to come back are counted from the drop at hand, not from one long
 * past; but a server that cuts off at one place is not asked for ever. */
static void drops(void)
{
	play p;
	int i;

	begin(&p, 0, 100000, false, true);
	OK(until(&p, VPL_PLAYING), "plays");
	atomic_store(&p.w->drop, true);
	OK(until(&p, VPL_LOADING) && p.s.at_ms == 100000, "dropped: loading at %ld", p.s.at_ms);
	pass(&p, 2100);
	OK(until(&p, VPL_PLAYING), "back");
	atomic_store(&p.w->pos, 60);                /* gone back in it */
	pass(&p, 60000);
	atomic_store(&p.w->drop, true);
	usleep(100000);
	OK(!over(&p), "a drop after a rewind ends the play");
	pass(&p, 2100);
	OK(until(&p, VPL_PLAYING) && p.s.at_ms == 60000, "back after a rewind, at %ld", p.s.at_ms);
	for (i = 0; i < 12 && !over(&p); i++) {
		atomic_store(&p.w->pos, 64);
		pass(&p, 4000);
		atomic_store(&p.w->drop, true);
		usleep(100000);
		pass(&p, 2100);
	}
	OK(until_over(&p) && p.s.state == VPL_FAILED && i > 2 && i < 10, "cut off at one place: over after %d", i);
	end(&p);
}

/* The sound's device is told as soon as it is open, however long the load
 * took; one that will not open is not asked for all the time. */
static void sounds(void)
{
	play p;
	char now[100];
	int i;
	FILE *f;

	begin(&p, 0, 0, false, false);
	snprintf(now, sizeof now, "%s-now", p.sound);
	atomic_store(&p.w->ao, 0);
	if ((f = fopen(p.sound, "w"))) { fputs("\t\n", f); fclose(f); }
	until(&p, VPL_LOADING);
	for (i = 0; i < 14; i++) { atomic_fetch_add(&p.w->ahead, 500); usleep(60000); }
	OK(access(now, F_OK) != 0, "a device said to be open that is not");
	atomic_store(&p.w->ao, 2);
	for (i = 0; i < 60 && access(now, F_OK) != 0; i++) usleep(5000);
	OK(i < 60, "the open device was not told");
	end(&p);

	begin(&p, 0, 0, false, false);
	atomic_store(&p.w->ao, 1);
	if ((f = fopen(p.sound, "w"))) { fputs("hp\tx\n", f); fclose(f); }
	until(&p, VPL_LOADING);
	for (i = 0; i < 28; i++) { atomic_fetch_add(&p.w->ahead, 1000); usleep(60000); }
	i = atomic_load(&p.w->reloads);
	OK(i >= 10 && i <= 13, "asked for %d times in 28 s", i);
	end(&p);
}

/* Slept while a seek was on its way: on to where it was going, or to the
 * start when that is asked for. */
static void seek_and_sleep(bool converted, bool start_over)
{
	static const in_button over_keys[] = { IN_MENU, IN_UP, IN_UP, IN_ACCEPT };
	play p;
	long want = start_over ? 0 : 510000;

	begin(&p, 0, 500000, converted, true);
	OK(until(&p, VPL_PLAYING), "plays");
	atomic_store(&p.w->seeks, false);
	press_key(&p, IN_RIGHT);
	OK(atomic_load(&p.w->sent) == 1, "a seek");
	freeze(&p);
	thaw(&p, 25000);
	OK(until(&p, VPL_PAUSED) && p.s.at_ms == 510000, "paused at %ld", p.s.at_ms);
	if (start_over) for (size_t i = 0; i < sizeof over_keys / sizeof *over_keys; i++) press_key(&p, over_keys[i]);
	else press_key(&p, IN_ACCEPT);
	if (converted)
		OK(until_over(&p) && p.s.gone && p.s.at_ms == want, "asks for another from %ld, not %ld", p.s.at_ms, want);
	else
		OK(until(&p, VPL_PLAYING) && atomic_load(&p.w->loads) == 2 && atomic_load(&p.w->start) * 1000L == want,
		   "%d loads, from %d s, not %ld", atomic_load(&p.w->loads), atomic_load(&p.w->start), want);
	end(&p);
}

/* The place in the status is one to keep in every state: vid_ui.h does. */
static void place(void)
{
	play p;

	begin(&p, 0, 500000, false, false);
	OK(until(&p, VPL_LOADING) && p.s.at_ms == 500000, "first load at %ld", p.s.at_ms);
	end(&p);
	begin(&p, 0, 500000, false, true);
	OK(until(&p, VPL_PLAYING), "plays");
	atomic_store(&p.w->pos, 700);
	usleep(250000);
	atomic_store(&p.w->serve, false);
	atomic_store(&p.w->drop, true);
	OK(until(&p, VPL_LOADING) && p.s.at_ms == 700000, "loading again at %ld", p.s.at_ms);
	pass(&p, 2100);
	kill(p.pid, SIGKILL);
	OK(until_over(&p) && p.s.state == VPL_LOADING && p.s.at_ms == 700000, "killed in it: %ld", p.s.at_ms);
	end(&p);
	begin(&p, 0, 500000, false, false);
	until(&p, VPL_LOADING);
	pass(&p, 31000);
	OK(until_over(&p) && p.s.state == VPL_FAILED && p.s.at_ms == 500000, "never opened: %ld", p.s.at_ms);
	end(&p);
}

/* A launcher that crashed takes the player with it, frozen or not. */
static void orphan(bool frozen)
{
	atomic_int *child = mmap(NULL, sizeof *child, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	play p;
	pid_t mid;
	int st, i;

	prctl(PR_SET_CHILD_SUBREAPER, 1);     /* so its end is seen from here */
	fflush(stdout);
	if ((mid = fork()) == 0) {
		/* As init is on a device, whoever inherits the player is of another
		 * session: the kernel then wakes a stopped one. */
		setsid();
		begin(&p, 0, 500000, false, true);
		until(&p, VPL_PLAYING);
		if (frozen) freeze(&p);
		atomic_store(child, p.pid);
		for (;;) pause();
	}
	/* Long limits: it ends at once, but other checks may run beside this one. */
	for (i = 0; i < 4000 && !atomic_load(child); i++) usleep(5000);
	kill(mid, SIGKILL);
	waitpid(mid, &st, 0);
	if (!atomic_load(child)) {            /* and no kill(0) below */
		OK(false, "the player of the launcher that crashes did not start");
		munmap(child, sizeof *child);
		return;
	}
	for (i = 0; i < 4000 && waitpid(atomic_load(child), &st, WNOHANG) == 0; i++) usleep(5000);
	OK(i < 4000, "%s player left behind by a launcher that crashed", frozen ? "a frozen" : "a");
	if (i == 4000) { kill(atomic_load(child), SIGKILL); waitpid(atomic_load(child), &st, 0); }
	munmap(child, sizeof *child);
}

/* A conversion's tracks (plorpos-b94k.35): chosen in the menu or with X and Y,
 * and taken once, when the menu closes or the presses stop. */
static void tracks_chosen(void)
{
	static const char list[] = "atrack=1 eng English\natrack=0 spa Spanish\natrack=0 jpn Japanese\n"
	                           "strack=1 off Off\nstrack=0 eng English\nstrack=0 spa Spanish\n";
	static const in_button menu[] = { IN_MENU, IN_DOWN, IN_RIGHT, IN_RIGHT, IN_DOWN, IN_LEFT };   /* Japanese; Spanish */
	static const in_button none[] = { IN_MENU, IN_DOWN, IN_RIGHT, IN_LEFT, IN_BACK };
	play p;

	g_more = list;
	begin(&p, 0, 500000, true, true);
	OK(until(&p, VPL_PLAYING) && !p.s.aud && !p.s.sub, "as asked for");
	for (size_t i = 0; i < sizeof menu / sizeof *menu; i++) press_key(&p, menu[i]);
	pass(&p, 5000);
	OK(!over(&p), "not while the menu is open");
	press_key(&p, IN_BACK);
	OK(until_over(&p) && p.s.swap && p.s.aud == 3 && p.s.sub == 3 && p.s.state == VPL_PLAYING && p.s.at_ms == 500000,
	   "menu closed: %d %d %d at %ld", p.s.swap, p.s.aud, p.s.sub, p.s.at_ms);
	end(&p);

	begin(&p, 0, 500000, true, true);
	until(&p, VPL_PLAYING);
	for (size_t i = 0; i < sizeof none / sizeof *none; i++) press_key(&p, none[i]);
	pass(&p, 5000);
	OK(!over(&p) && until(&p, VPL_PLAYING), "back to the one it had: nothing to ask for");
	press_key(&p, IN_X);
	pass(&p, 1000);
	press_key(&p, IN_X);
	pass(&p, 1000);
	OK(!over(&p), "X again: still choosing");
	pass(&p, 1000);
	OK(until_over(&p) && p.s.swap && !p.s.aud && p.s.sub == 3, "X, and a rest: %d %d", p.s.swap, p.s.sub);
	end(&p);

	g_more = "atrack=1 eng English\natrack=0 spa Spanish\npaused=1\nnotice=x\n";
	begin(&p, 0, 500000, true, true);
	OK(until(&p, VPL_PAUSED), "shown paused");
	press_key(&p, IN_Y);
	freeze(&p);
	thaw(&p, 25000);
	usleep(200000);
	OK(!over(&p), "chosen, then slept: not yet");
	press_key(&p, IN_ACCEPT);
	OK(until_over(&p) && p.s.swap && p.s.aud == 2 && p.s.state == VPL_PLAYING, "played on: taken");
	end(&p);

	begin(&p, 0, 500000, false, true);        /* an original's are its own */
	until(&p, VPL_PAUSED);
	press_key(&p, IN_Y);
	pass(&p, 5000);
	OK(!over(&p), "an original is not asked for again");
	end(&p);
	g_more = "";
}

static void finger_at(play *p, int type, int x, int y)
{
	atomic_store(&p->w->tx, x);
	atomic_store(&p->w->ty, y);
	atomic_store(&p->w->touch, type);
	usleep(60000);
}

static void swipe(play *p, int x, int y, int x2, int y2)
{
	finger_at(p, SDL_FINGERDOWN, x, y);
	finger_at(p, SDL_FINGERMOTION, x2, y2);
	finger_at(p, SDL_FINGERUP, x2, y2);
	usleep(60000);
	vr_read(p->st, &p->s);
}

/* On the RG DS's second screen (plorpos-b94k.47): touch, and never the pad. */
static void second(void)
{
	play p;

	g_more = "second=1\n";
	begin(&p, 0, 500000, false, true);
	OK(until(&p, VPL_PLAYING) && atomic_load(&p.w->named) && !p.s.touches && !p.s.edges, "plays, in a window sway knows");
	press_key(&p, IN_ACCEPT);
	OK(is(&p, VPL_PLAYING) && !atomic_load(&p.w->pads), "the pad is the game's");
	swipe(&p, 500, 500, 500, 500);
	OK(p.s.state == VPL_PAUSED && p.s.touches == 1, "a tap pauses: %d, %d touches", p.s.state, p.s.touches);
	freeze(&p);
	thaw(&p, 25000);
	usleep(200000);
	OK(!over(&p) && is(&p, VPL_PAUSED), "still paused after a sleep");
	swipe(&p, 500, 500, 500, 500);
	OK(until(&p, VPL_PLAYING), "a tap plays");
	swipe(&p, 200, 500, 700, 500);
	OK(until(&p, VPL_PLAYING) && atomic_load(&p.w->sent) == 1 && atomic_load(&p.w->pos) == 510, "10 s on: %d", atomic_load(&p.w->pos));
	swipe(&p, 990, 500, 700, 500);
	OK(p.s.edges == 1 && p.s.edge == VRE_RIGHT && p.s.state == VPL_PLAYING, "from the right edge: %d, %d", p.s.edges, p.s.edge);
	swipe(&p, 500, 990, 500, 700);
	OK(p.s.edges == 2 && p.s.edge == VRE_BOTTOM, "from the bottom");
	swipe(&p, 500, 10, 500, 900);
	OK(p.s.edges == 3 && p.s.edge == VRE_TOP && p.s.touches == 6 && !over(&p) && atomic_load(&p.w->sent) == 1, "from the top, and it goes on");
	swipe(&p, 500, 500, 500, 500);
	swipe(&p, 500, 300, 500, 800);
	OK(until_over(&p) && p.s.state == VPL_PAUSED && p.s.at_ms == 510000 && WIFEXITED(p.rc) && !WEXITSTATUS(p.rc), "down leaves, paused too, at %ld", p.s.at_ms);
	OK(p.s.edges == 3 && p.s.touches == 8, "the last status has them too");
	end(&p);
	g_more = "";

	begin(&p, 0, 500000, false, true);
	OK(until(&p, VPL_PLAYING) && !atomic_load(&p.w->named) && atomic_load(&p.w->full) && atomic_load(&p.w->pads), "anywhere else as before");
	swipe(&p, 500, 500, 500, 500);
	OK(p.s.state == VPL_PLAYING && !p.s.touches, "and no touch");
	end(&p);
}

/* Played to its end there, with an episode after it (plorpos-b94k.49). */
static void offer(void)
{
	static const char *const how[] = { "a tap", "a swipe down", "Muse", "a sleep", "a stop", "time" };
	play p;
	FILE *f;

	for (int k = 0; k < 6; k++) {
		g_more = "second=1\nnext=S1 E2 - B\n";
		begin(&p, 0, 7190000, false, true);
		OK(until(&p, VPL_PLAYING), "plays");
		atomic_store(&p.w->eof, true);
		OK(until(&p, VPL_ENDED) && !over(&p) && !p.s.next && p.s.at_ms == 7200000, "offers it: %d at %ld", p.s.state, p.s.at_ms);
		swipe(&p, 200, 500, 700, 500);
		atomic_fetch_add(&p.w->ahead, 8000);
		usleep(200000);
		OK(!over(&p) && is(&p, VPL_ENDED), "for a while");
		switch (k) {
		case 0: swipe(&p, 500, 500, 500, 500); break;
		case 1: swipe(&p, 500, 300, 500, 800); break;
		case 2: if ((f = fopen(p.sound, "w"))) { fputs("-\t\n", f); fclose(f); } break;
		case 3: freeze(&p); thaw(&p, 60000); break;
		case 4: kill(p.pid, SIGTERM); break;
		case 5: atomic_fetch_add(&p.w->ahead, 3000); break;
		}
		OK(until_over(&p) && p.s.state == VPL_ENDED && p.s.next == (k == 5) && WIFEXITED(p.rc) && !WEXITSTATUS(p.rc), "%s: next %d", how[k], p.s.next);
		end(&p);
	}
	g_more = "second=1\n";
	begin(&p, 0, 7190000, false, true);
	OK(until(&p, VPL_PLAYING), "plays");
	atomic_store(&p.w->eof, true);
	OK(until_over(&p) && p.s.state == VPL_ENDED && !p.s.next, "none after it: over at once");
	end(&p);
	g_more = "";
}

/* The video engine hangs, and mpv's calls with it: over by itself, or with B,
 * and not for the time asleep. */
static void hangs(void)
{
	enum { BY_ITSELF, WITH_B, TOLD, ASLEEP, KINDS };
	static play p[KINDS];

	g_more = "hw=1\n";
	for (int i = 0; i < KINDS; i++) begin(&p[i], i, 500000, false, true);
	for (int i = 0; i < KINDS; i++) OK(until(&p[i], VPL_PLAYING), "plays");
	for (int i = 0; i < KINDS; i++) atomic_store(&p[i].w->hang, true);
	usleep(300000);
	press_key(&p[WITH_B], IN_BACK);
	kill(p[TOLD].pid, SIGTERM);
	freeze(&p[ASLEEP]);
	usleep(100000);
	OK(!over(&p[WITH_B]), "B alone is no sign of it");
	thaw(&p[ASLEEP], 36000);
	OK(until_over(&p[WITH_B]) && WEXITSTATUS(p[WITH_B].rc) == VP_X_HUNG_LEFT, "with B: %x", p[WITH_B].rc);
	OK(until_over(&p[TOLD]) && WEXITSTATUS(p[TOLD].rc) == VP_X_HUNG_LEFT, "told to end: %x", p[TOLD].rc);
	OK(!over(&p[ASLEEP]), "the time asleep counted");
	atomic_store(&p[ASLEEP].w->hang, false);
	OK(!over(&p[BY_ITSELF]), "given up too soon");
	OK((until_over(&p[BY_ITSELF]) || until_over(&p[BY_ITSELF])) && WEXITSTATUS(p[BY_ITSELF].rc) == VP_X_HUNG &&
	   p[BY_ITSELF].s.state == VPL_PLAYING && p[BY_ITSELF].s.at_ms == 500000, "by itself: %x at %ld", p[BY_ITSELF].rc, p[BY_ITSELF].s.at_ms);
	OK(until(&p[ASLEEP], VPL_PAUSED), "slept in a picture: paused after it");
	for (int i = 0; i < KINDS; i++) end(&p[i]);
	g_more = "";
}

/* A level key the launcher took: the bar comes up, and goes by itself. */
static void levels(void)
{
	static play p;
	char path[100];
	FILE *f;

	begin(&p, 0, 500000, false, true);
	OK(until(&p, VPL_PLAYING), "plays");
	pass(&p, 100);
	OK(!atomic_load(&p.w->bars), "a bar with no key pressed");
	snprintf(path, sizeof path, "%s.lvl", p.sound);
	if ((f = fopen(path, "w"))) { fputs("1 2 5 20\n", f); fclose(f); }
	pass(&p, 100);
	OK(atomic_load(&p.w->bar) == 1 && atomic_load(&p.w->bars) == 1, "not up, or drawn again and again: %d", atomic_load(&p.w->bars));
	pass(&p, 1600);
	OK(atomic_load(&p.w->bar) == 2 && atomic_load(&p.w->bars) == 2, "still up: %d", atomic_load(&p.w->bars));
	unlink(path);
	end(&p);
}

/* The number that failed; *n more were run. */
int play_check(int *n)
{
	char cmd[200];

	if (!mkdtemp(where)) { perror(where); return 1; }
	asleep(LOADS, "loading");
	asleep(BUFFERS, "buffering");
	asleep(DROPPED, "reconnecting");
	drops();
	sounds();
	seek_and_sleep(true, false);
	seek_and_sleep(true, true);
	seek_and_sleep(false, false);
	seek_and_sleep(false, true);
	place();
	tracks_chosen();
	second();
	offer();
	orphan(false);
	orphan(true);
	hangs();
	levels();
	snprintf(cmd, sizeof cmd, "rm -rf %s", where);
	if (system(cmd) != 0) { }
	*n += runs;
	return fails;
}
