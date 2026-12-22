/* SPDX-License-Identifier: MIT */
/* The queue Muse goes on through by itself, on Android; muse.c includes it.
 *
 * The queue is the launcher's (src/musec.c), and Linux needs nothing else. An
 * Android launcher is frozen or killed behind another app while the music
 * plays on, and the notification's buttons work without it. So it writes the
 * order it would play to a file and says QUEUE:
 *
 *   in   QUEUE   file=               read it: a line of cur= loop=0|1|one
 *                                    book= gapless=, then per track
 *                                    path= title= artist= album= art=
 *        SKIP    by=1|-1|0           from the notification (muse_ctl)
 *        SLEEP   in= line= end=      the Sleep Timer: pause in that many seconds,
 *                                    0 never; or past this place in the file,
 *                                    0 none; or end=1, stop at the file's end
 *   out  MOVED                       Muse went to another track by itself: the
 *                                    META and STATE that follow say which
 *        SLEEP   in= line= end=      on connecting, when one is set: for a
 *                                    launcher that started again since
 *
 * And PLAT_TMP "/muse.place", where it is and in what, for a launcher that
 * was not there to hear it: the launcher deletes it whenever it hears Muse.
 *
 * The launcher still decides while it answers: at an END Muse waits AUTO_MS
 * for it, and any command cancels. */
#define AUTO_MS 1500

typedef struct { char *path, *title, *artist, *album, *art; } qent;
static struct {
	qent *e;
	int   n, cur;
	bool  loop, one, book, gapless;
} L;                                     /* under S.mu */
static long long g_auto_at;              /* under S.mu: when to go on alone, 0 no */
static bool      g_client;               /* under S.mu: a launcher is connected */
static struct { long long at; double line; bool end; } g_sleep;   /* under S.mu: mono ms, 0 off */

static void arg(const char *line, const char *key, char *out, size_t n);
static void send_line(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void list_free(qent *e, int n)
{
	int i;

	for (i = 0; i < n; i++) { free(e[i].path); free(e[i].title); free(e[i].artist); free(e[i].album); free(e[i].art); }
	free(e);
}

static char *arg_dup(const char *line, const char *key)
{
	char v[2048];

	arg(line, key, v, sizeof v);
	return strdup(v);
}

static void list_read(const char *file)
{
	char line[4096], v[16];
	qent *e = NULL, *old;
	int n = 0, cap = 0, cur, oldn;
	bool loop, one, book, gapless;
	FILE *f = fopen(file, "r");

	if (!f) { say("queue %s: %s", file, strerror(errno)); return; }
	if (!fgets(line, sizeof line, f)) line[0] = '\0';
	arg(line, "cur", v, sizeof v);     cur = atoi(v);
	arg(line, "loop", v, sizeof v);    loop = v[0] == '1'; one = v[0] == 'o';
	arg(line, "book", v, sizeof v);    book = v[0] == '1';
	arg(line, "gapless", v, sizeof v); gapless = v[0] == '1';
	while (fgets(line, sizeof line, f)) {
		if (n == cap) {
			qent *g = realloc(e, sizeof *e * (size_t)(cap = cap ? cap * 2 : 64));

			if (!g) break;
			e = g;
		}
		e[n].path = arg_dup(line, "path");
		e[n].title = arg_dup(line, "title");
		e[n].artist = arg_dup(line, "artist");
		e[n].album = arg_dup(line, "album");
		e[n].art = arg_dup(line, "art");
		n++;
	}
	fclose(f);
	pthread_mutex_lock(&S.mu);
	old = L.e; oldn = L.n;
	L.e = e; L.n = n; L.cur = cur;
	L.loop = loop; L.one = one; L.book = book; L.gapless = gapless;
	g_auto_at = 0;                       /* the launcher is there */
	pthread_mutex_unlock(&S.mu);
	list_free(old, oldn);
}

static bool list_has(int i) { return i >= 0 && i < L.n && L.e[i].path && L.e[i].path[0]; }

/* What follows, or -1. `ended`: by itself, where Repeat One plays it again. */
static int list_after(bool ended)
{
	int k = ended && L.one ? L.cur : L.cur + 1;

	if (k >= L.n && (L.loop || L.one)) k = 0;
	return list_has(k) && !(ended && g_sleep.end) ? k : -1;
}

static int list_before(void)
{
	int k = L.cur - 1;

	if (k < 0 && L.loop) k = L.n - 1;
	return list_has(k) ? k : -1;
}

/* Stopped at a file's end by the Sleep Timer: the next one waits at its start,
 * as the launcher's own End of Chapter leaves it. Called locked. */
static void list_wait_next(void)
{
	g_sleep.end = false;
	if (!L.book || !list_has(L.cur + 1)) return;
	L.cur++;
	snprintf(S.path, sizeof S.path, "%s", L.e[L.cur].path);
	S.title[0] = '\0';
	S.heard = S.len = 0;
	say("sleep timer: stopped at the file's end");
}

/* Play entry i, or the first after it that opens. */
static void list_play(int i)
{
	int tries;

	g_auto_at = 0;
	g_next[0] = g_rgf[0] = '\0';
	g_hold_until = 0;
	pcm_drop();
	for (tries = 0; tries < 8 && i >= 0; tries++) {
		L.cur = i;
		snprintf(S.path, sizeof S.path, "%s", L.e[i].path);
		if (!L.book) S.speed = 1.0;
		if (reopen(0)) {
			S.ev_err[0] = '\0';          /* one skipped on the way */
			snapshot();
			rg_set(S.rg_mode);
			S.state = ST_PLAYING;
			S.ev_moved = S.ev_meta = S.ev_state = 1;
			wake();
			return;
		}
		i = L.one ? -1 : list_after(false);
	}
}

/* At the file's end with no NEXT said: the list's next file, if it can follow
 * without a gap (muse.c's gapless branch opens g_next). Its place, or -1. */
static int list_gapless(void)
{
	int k = L.gapless && !L.book ? list_after(true) : -1;

	if (k < 0 || access(L.e[k].path, R_OK) != 0) return -1;      /* a stream has a gap */
	/* Round to the start is the launcher's while it answers: shuffle shuffles again. */
	if (g_client && k <= L.cur && !L.one) return -1;
	snprintf(g_next, sizeof g_next, "%s", L.e[k].path);
	g_next_rg = S.rg_mode;
	g_next_rgf[0] = '\0';
	return k;
}

/* Stopped at a file's end: go on alone when the launcher says nothing. True
 * when it did or is waiting to. Called locked, from the player's loop. */
static bool list_auto(void)
{
	struct timespec t;

	if (!g_auto_at || S.state != ST_STOPPED) return false;
	if (mono_ms() >= g_auto_at) {
		say("no word from the launcher, going on");
		list_play(list_after(true));
		return true;
	}
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_nsec += 50 * 1000000L;
	if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
	pthread_cond_timedwait(&S.cv, &S.mu, &t);
	return true;
}

/* The notification's and a headset's buttons, as the launcher's own do them:
 * a book moves by seconds, and "back" past three seconds is this track's start. */
static void list_skip(int by)
{
	int k = by > 0 ? list_after(false) : by < 0 ? list_before() : L.cur;

	if (!by && S.state != ST_STOPPED) return;
	if (by && L.book && S.state != ST_STOPPED) {
		double to = S.heard + (by > 0 ? 30 : -15);

		if (S.len > 0 && to > S.len - 1) to = S.len - 1;
		pcm_drop();
		if (reseek(to > 0 ? to : 0)) wake();
		return;
	}
	if (by < 0 && S.state != ST_STOPPED && (S.heard > 3.0 || k < 0)) {
		pcm_drop();
		if (reseek(0)) wake();
		return;
	}
	if (list_has(k)) list_play(k);
}

void (*muse_on_change)(const muse_info *);
static int g_ctl[2] = { -1, -1 };

void muse_ctl(const char *line)
{
	char b[256];
	int n = snprintf(b, sizeof b, "%s\n", line);

	if (g_ctl[1] >= 0 && n > 0 && n < (int)sizeof b && write(g_ctl[1], b, (size_t)n) < 0)
		say("ctl: %s", strerror(errno));
	wake();
}

/* The media session's news: a copy, so the call into Java is not under the
 * lock the player needs. */
static double    g_told_at;
static long long g_told_ms;

static void list_notify(void)
{
	static char path[PATH_MAX_], title[256], artist[256], album[256], art[PATH_MAX_];
	muse_info m;
	const qent *e;

	if (!muse_on_change) return;
	pthread_mutex_lock(&S.mu);
	e = list_has(L.cur) && !strcmp(L.e[L.cur].path, S.path) ? &L.e[L.cur] : NULL;
	snprintf(path, sizeof path, "%s", S.path);
	/* The launcher's word first: it knows a stream's and a podcast's names. */
	snprintf(title, sizeof title, "%s", e && e->title[0] ? e->title : S.title);
	snprintf(artist, sizeof artist, "%s", e && e->artist[0] ? e->artist : S.artist);
	snprintf(album, sizeof album, "%s", e && e->album[0] ? e->album : S.album);
	snprintf(art, sizeof art, "%s", e && e->art ? e->art : "");
	m = (muse_info){ S.state, path, title, artist, album, art, S.heard, S.len, S.speed, L.book,
	                 L.book || list_after(false) >= 0 };
	pthread_mutex_unlock(&S.mu);
	if (!title[0] && path[0]) {
		const char *b = strrchr(path, '/');
		char *dot;

		snprintf(title, sizeof title, "%s", b ? b + 1 : path);
		if ((dot = strrchr(title, '.'))) *dot = '\0';
	}
	g_told_at = m.at;
	g_told_ms = mono_ms();
	muse_on_change(&m);
}

/* Once a second while playing: the session runs its own clock from the last
 * news, so it hears again only when a stream's buffering put it out. */
static void list_drift(void)
{
	double off;

	pthread_mutex_lock(&S.mu);
	off = S.state != ST_PLAYING ? 0 : S.heard - g_told_at - (double)(mono_ms() - g_told_ms) / 1000 * S.speed;
	pthread_mutex_unlock(&S.mu);
	if (off > 1.5 || off < -1.5) list_notify();
}

static void line_write(FILE *f, const char *key, const char *v)
{
	fprintf(f, "\t%s=", key);
	for (; *v; v++) fputc(*v == '\n' ? ' ' : *v, f);
}

/* The place, when it is another one than last written: at a pause, an end or a
 * new track, and every 30 s of playing. */
static void place_write(void)
{
	static char path[PATH_MAX_], was[PATH_MAX_];
	static double was_at;
	static st was_st = ST_STOPPED;
	double at;
	st state;
	FILE *f;

	pthread_mutex_lock(&S.mu);
	snprintf(path, sizeof path, "%s", S.path);
	state = S.state;
	at = S.heard;
	/* Played out: a list starts over there; a book is at its end. */
	if (state == ST_STOPPED && !L.book) at = 0;
	pthread_mutex_unlock(&S.mu);
	if (!path[0] || (state == was_st && !strcmp(path, was) &&
	                 fabs(at - was_at) < (state == ST_PLAYING ? 30 : 0.1))) return;
	was_st = state;
	was_at = at;
	snprintf(was, sizeof was, "%s", path);
	if (!(f = fopen(PLAT_TMP "/muse.place.part", "w"))) return;
	fprintf(f, "PLACE\tat=%.1f", at);
	line_write(f, "path", path);
	fputc('\n', f);
	if (fclose(f) == 0 && rename(PLAT_TMP "/muse.place.part", PLAT_TMP "/muse.place") < 0)
		say("place: %s", strerror(errno));
}

/* The Sleep Timer without the launcher. With it, it has paused already. */
static void sleep_check(void)
{
	qcmd q;
	bool due, line;

	memset(&q, 0, sizeof q);
	pthread_mutex_lock(&S.mu);
	due = g_sleep.at && mono_ms() >= g_sleep.at;
	line = g_sleep.line > 0 && S.heard >= g_sleep.line + 3;
	if (due || line) {
		if (S.state == ST_PLAYING) {
			q.c = C_PAUSE;
			q_push(&q);
			if (line) { q.c = C_SEEK; q.at = g_sleep.line; q_push(&q); }
			pthread_cond_signal(&S.cv);
		}
		g_auto_at = 0;
		g_sleep.at = 0;
		g_sleep.line = 0;
	}
	pthread_mutex_unlock(&S.mu);
	if (due || line) say("sleep timer ran out");
}

static void sleep_say(int fd)
{
	pthread_mutex_lock(&S.mu);
	if (g_sleep.at || g_sleep.line > 0 || g_sleep.end)
		send_line(fd, "SLEEP\tin=%.1f\tline=%.1f\tend=%d",
		          g_sleep.at ? (double)(g_sleep.at - mono_ms()) / 1000 : 0.0, g_sleep.line, g_sleep.end);
	pthread_mutex_unlock(&S.mu);
}
