/* SPDX-License-Identifier: MIT */
/* Video's screens and its plays (plorpos-b94k.3 to .6). Part of main.c, which
 * includes it once: it draws with the launcher's own lists, menus and panels
 * (gl_draw, menu_run, pick_panel), and those are main.c's. What the rows say
 * is vidmenu.c, the files passed to the player vidrun.c.
 *
 * One list at a time: a tab's, or a show's seasons, or a season's episodes.
 * The rows are the source's and move when it is polled, so anything kept past
 * a frame is copied, and the cursor is kept by the item's id. */

#define VID_SESSION "/tmp/plorpos-video.session"
#define VID_STATUS  "/tmp/plorpos-video.status"
#define VID_UPNEXT_MS 8000u
#define GL_KEY_VIDEO (-8)

enum { VT_CONTINUE, VT_WATCHLIST, VT_MOVIES, VT_SHOWS, VT_DOWNLOADS, VT_COUNT };
static const char *const VT_NAME[VT_COUNT] = { "Continue Watching", "Watchlist", "Movies", "TV Shows", "Downloads" };
/* The footer's, and what fits a 480 px one. */
static const char *const VT_SHORT[VT_COUNT] = { "Continue", "Watchlist", "Movies", "TV", "Downloads" };
static const vid_list_kind VT_KIND[VT_COUNT] = { VL_CONTINUE, VL_WATCHLIST, VL_MOVIES, VL_SHOWS, VL_DOWNLOADS };

/* A list on the way down: 0 the tab's, 1 a show's, 2 a season's. */
typedef struct {
	vid_list_kind kind;
	char parent[sizeof ((vid_item *)0)->id];
	char head[420], brief[sizeof ((vid_item *)0)->title];   /* brief: where head does not fit */
} vid_level;

static struct {
	bool loaded, moved;                  /* settings read; a key was pressed on it */
	vm_src src;
	int tab, depth, cur;
	vid_level lv[3];
	char want[3][sizeof ((vid_item *)0)->id];   /* the row each level stands on */
	char tabwant[VT_COUNT][sizeof ((vid_item *)0)->id];
	const vid_item *rows;
	int n;
	unsigned gen, asked;                 /* the rows followed; when the list was asked for */
	bool synced;
	vid_state st;
	int sort;                            /* the source's */
	bool favs;                           /* Movies and TV Shows show only the favorites */
	int convert, quality;
	char slang[32], alang[32];
	bool autonext, sleep;
	int turn;                        /* vr_session's */
} V;

static const vid_src *vid_src_of(vm_src s)
{
#ifdef VID_STUB
	const vid_src *vid_fake(bool jellyfin);

	if (getenv("TORTOS_VID_FAKE") && s != VSRC_LOCAL) return vid_fake(s == VSRC_JELLYFIN);
#endif
	return s == VSRC_PLEX ? vid_plex() : s == VSRC_JELLYFIN ? vid_jellyfin() : vid_local();
}

static const vid_src *vid_cur(void) { return vid_src_of(V.src); }

/* The sources' own work - downloads, a play still to be told - from the main
 * loop, Video's and a play's tick. */
static void vid_tick_all(void)
{
	for (int s = 0; s < VSRC_COUNT; s++) {
		const vid_src *v = vid_src_of((vm_src)s);

		if (v && v->tick) v->tick();
	}
}

static void vid_settings_load(void);

/* The line under Video's card: what its source has, as far as is known. */
static const char *vid_shelf_line(void)
{
	static char line[64];
	static unsigned at;
	unsigned now = SDL_GetTicks();
	const vid_src *v;
	int films = -1, shows = -1, card;

	if (line[0] && now - at < 300) return line;
	at = now;
	vid_settings_load();
	v = vid_cur();
	if (v->count && (V.src == VSRC_LOCAL || v->ready())) v->count(&films, &shows, &card);
	vm_shelf(films, shows, line, sizeof line);
	return line;
}

/* The files a server's downloads brought or took are Local's too. */
static void vid_local_follow(void)
{
	static int had = -1;
	int all = 0;

	for (int s = VSRC_LOCAL + 1; s < VSRC_COUNT; s++) {
		const vid_src *v = vid_src_of((vm_src)s);
		int f, w, card = 0;

		if (v && v->count) v->count(&f, &w, &card);
		all += card;
	}
	if (had >= 0 && all != had) vid_local_rescan();
	had = all;
}

/* On the shelf: drawn again when the line changes. */
static void vid_shelf_poll(void)
{
	static char was[64];
	static unsigned at;
	unsigned now = SDL_GetTicks();
	const char *line;

	if (at && now - at < 500) return;
	at = now ? now : 1;
	vid_local_follow();
	line = vid_shelf_line();
	if (!strcmp(line, was)) return;
	snprintf(was, sizeof was, "%s", line);
	ui_redraw_now();
}

static void vid_end(void)
{
	for (int s = 0; s < VSRC_COUNT; s++) {
		const vid_src *v = vid_src_of((vm_src)s);

		if (v && v->end) v->end();
	}
}

static void vid_sort_load(void)
{
	char key[24];

	snprintf(key, sizeof key, "vid.sort.%d", (int)V.src);
	V.sort = db_get_int(db_dev(), key, VSO_NAME);
	if (V.sort < 0 || V.sort >= VSO_COUNT) V.sort = VSO_NAME;
}

static void vid_settings_load(void)
{
	int s;

	if (V.loaded) return;
	V.loaded = true;
	s = db_get_int(db_dev(), "vid.src", VSRC_LOCAL);
	V.src = s > VSRC_LOCAL && s < VSRC_COUNT && vid_src_of((vm_src)s) ? (vm_src)s : VSRC_LOCAL;
	vid_sort_load();
	V.convert = db_get_int(db_dev(), "vid.convert", VCV_NEEDED);
	if (V.convert < 0 || V.convert >= VCV_COUNT) V.convert = VCV_NEEDED;
	V.quality = db_get_int(db_dev(), "vid.convq", VCQ_SCREEN);
	if (!vid_quality_ok(V.quality)) V.quality = VCQ_SCREEN;
	vid_caps_choose(V.convert, V.quality);
	V.autonext = db_get_int(db_dev(), "vid.autonext", 1) != 0;
	V.sleep = db_get_int(db_dev(), "vid.pausesleep", 0) != 0;
	V.turn = db_get_int(db_dev(), "vid.turn", 0);
	vid_caps_turned(V.turn != 0);
	db_get_str(db_dev(), "vid.slang", V.slang, sizeof V.slang, "");
	db_get_str(db_dev(), "vid.alang", V.alang, sizeof V.alang, "");
}

/* ---- posters ------------------------------------------------------------- */

/* The focused one and its neighbours, decoded and shrunk on the loader thread.
 * A slot is known there by a number no other request ever has. */
#define VP_KEEP 7
#define VP_LATE_MS 2500u             /* no poster by then: the titled card stands in */
#define VP_LOST_MS 3000u             /* a decode not back by then was dropped */
typedef struct {
	char id[sizeof ((vid_item *)0)->id], title[sizeof ((vid_item *)0)->title];
	int serial;                      /* 0: a free slot */
	bool decoding, standin, done;
	unsigned since, asked, used;
	SDL_Texture *tex;
	int w, h;
} vid_poster;
static vid_poster g_vp[VP_KEEP];
static int g_vp_serial;

static void vid_textures_forget(void)
{
	for (int i = 0; i < VP_KEEP; i++) {
		if (g_vp[i].tex) SDL_DestroyTexture(g_vp[i].tex);
		memset(&g_vp[i], 0, sizeof g_vp[i]);
	}
}

static void vid_poster_card(app *a, vid_poster *p)
{
	if (p->tex) return;
	p->tex = ui_make_card(a->r, p->title, VIDEO_ACCENT, &p->w, &p->h);
	p->standin = true;
}

static void vid_poster_done(app *a, int serial, SDL_Surface *surf)
{
	for (int i = 0; i < VP_KEEP; i++) {
		vid_poster *p = &g_vp[i];

		if (p->serial != serial) continue;
		p->decoding = false;
		p->done = true;
		if (surf) {
			SDL_Texture *t = SDL_CreateTextureFromSurface(a->r, surf);

			if (t) {
				if (p->tex) SDL_DestroyTexture(p->tex);
				p->tex = t;
				p->w = surf->w;
				p->h = surf->h;
				p->standin = false;
			}
		}
		vid_poster_card(a, p);
		ui_redraw_now();
	}
	if (surf) SDL_FreeSurface(surf);
}

static vid_poster *vid_poster_of(app *a, const vid_item *it)
{
	unsigned now = plat_now_ms();
	vid_poster *p = NULL, *old = &g_vp[0];
	const vid_src *s = vid_cur();
	char path[1024];

	for (int i = 0; i < VP_KEEP && !p; i++) {
		if (g_vp[i].serial && !strcmp(g_vp[i].id, it->id)) p = &g_vp[i];
		if (!g_vp[i].serial || (old->serial && (int)(g_vp[i].used - old->used) < 0)) old = &g_vp[i];
	}
	if (!p) {
		p = old;
		if (p->tex) SDL_DestroyTexture(p->tex);
		memset(p, 0, sizeof *p);
		snprintf(p->id, sizeof p->id, "%s", it->id);
		snprintf(p->title, sizeof p->title, "%s", it->show[0] ? it->show : it->title);
		p->serial = ++g_vp_serial;
		p->since = now;
		p->asked = now - 10000;
		if (!it->thumb[0]) { p->done = true; vid_poster_card(a, p); }
	}
	p->used = now;
	/* A decode can be dropped unsaid: another tab or Muse+ clears the queue,
	 * a full one loses its oldest. Asked for again then. */
	if (p->decoding && now - p->asked >= VP_LOST_MS) p->decoding = false;
	if (p->decoding) ui_redraw_at(p->asked + VP_LOST_MS);
	if (p->done || p->decoding) return p;
	/* Fetched by the source meanwhile: looked for again now and then, and
	 * less often once the card stands in. */
	if (now - p->asked >= (p->standin ? 2000u : 250u)) {
		p->asked = now;
		if (s->poster(it, path, sizeof path))
			p->decoding = texload_want(TEXLOAD_VIDEO, p->serial, path, NULL);
		if (p->decoding) ui_redraw_at(now + VP_LOST_MS);
	}
	if (!p->decoding && now - p->since >= VP_LATE_MS) vid_poster_card(a, p);
	if (!p->decoding) ui_redraw_at(now + (p->standin ? 2000u : 250u));
	return p;
}

/* ---- the list ------------------------------------------------------------ */

static const char *vid_row_title(void *ctx, int i)
{
	static char t[320];
	char v[64];

	(void)ctx;
	vm_row(&V.rows[i], V.lv[V.depth].kind, t, sizeof t, v, sizeof v);
	return t;
}

static const char *vid_row_value(void *ctx, int i)
{
	static char v[64];
	char t[320];

	(void)ctx;
	vm_row(&V.rows[i], V.lv[V.depth].kind, t, sizeof t, v, sizeof v);
	return v;
}

static int vid_row_mark(void *ctx, int i)
{
	(void)ctx;
	return V.rows[i].at_ms > 0 ? 1 : V.rows[i].watched ? 2 : 0;
}

static bool vid_row_dl(void *ctx, int i)
{
	(void)ctx;
	return V.src != VSRC_LOCAL && V.tab != VT_DOWNLOADS && V.rows[i].dl == 1;
}

static bool vid_row_fav(void *ctx, int i) { (void)ctx; return vmk_is(vid_cur()->name, &V.rows[i], VMK_FAV); }

static SDL_Texture *vid_row_art(void *ctx, int i, int *w, int *h)
{
	vid_poster *p = vid_poster_of(ctx, &V.rows[i]);

	*w = p->w;
	*h = p->h;
	return p->tex;
}

/* Local has no Downloads: what is on the card is its Movies and TV Shows. */
static int vid_tabs(void) { return V.src == VSRC_LOCAL ? VT_DOWNLOADS : VT_COUNT; }

static void vid_poll(void);

static void vid_ask(bool refresh)
{
	const vid_level *l = &V.lv[V.depth];

	V.rows = NULL;
	V.n = 0;
	V.st = VS_WAIT;
	V.synced = false;
	V.asked = plat_now_ms();
	vid_cur()->sort((vid_sort)V.sort);
	vid_cur()->ask(l->kind, l->parent, refresh);
	vid_poll();                          /* what it has already is drawn at once */
	ui_redraw_now();
}

static void vid_tab_set(int t)
{
	bool favs = V.favs && (t == VT_MOVIES || t == VT_SHOWS);
	const char *name = !favs ? VT_NAME[t] : t == VT_MOVIES ? "Favorite Movies" : "Favorite TV Shows";

	if (V.depth == 0) memcpy(V.tabwant[V.tab], V.want[0], sizeof V.want[0]);
	else snprintf(V.tabwant[V.tab], sizeof V.tabwant[0], "%s", V.want[0]);
	V.tab = t;
	V.depth = 0;
	V.cur = 0;
	V.lv[0].kind = !favs ? VT_KIND[t] : t == VT_MOVIES ? VL_FAV_MOVIES : VL_FAV_SHOWS;
	V.lv[0].parent[0] = '\0';
	snprintf(V.lv[0].head, sizeof V.lv[0].head, "%s", name);
	snprintf(V.lv[0].brief, sizeof V.lv[0].brief, "%s", name);
	snprintf(V.want[0], sizeof V.want[0], "%s", V.tabwant[t]);
	texload_forget();
	vid_ask(false);
}

static void vid_src_set(vm_src s)
{
	if (s == VSRC_LOCAL) vid_local_follow();
	V.src = s;
	db_set_int(db_dev(), "vid.src", s);
	vid_sort_load();
	V.favs = false;
	memset(V.tabwant, 0, sizeof V.tabwant);
	memset(V.want, 0, sizeof V.want);
	V.depth = 0;
	V.moved = false;
	vid_textures_forget();
	vid_tab_set(VT_CONTINUE);
}

static void vid_down(const vid_item *it)
{
	vid_level *l;

	if (V.depth >= 2) return;
	l = &V.lv[V.depth + 1];
	l->kind = it->kind == VK_SHOW ? VL_SEASONS : VL_EPISODES;
	snprintf(l->parent, sizeof l->parent, "%s", it->id);
	if (it->kind == VK_SEASON && it->show[0]) snprintf(l->head, sizeof l->head, "%s, %s", it->show, it->title);
	else snprintf(l->head, sizeof l->head, "%s", it->title);
	snprintf(l->brief, sizeof l->brief, "%s", it->title);
	V.depth++;
	V.want[V.depth][0] = '\0';
	V.cur = 0;
	vid_ask(false);
}

/* The source's rows as they are now, the cursor on the item it was on. */
static void vid_poll(void)
{
	unsigned gen = V.gen;
	vid_state was = V.st;

	V.st = vid_cur()->poll(&V.rows, &V.n, &gen);
	if (V.synced && gen == V.gen && V.st == was) return;
	V.synced = true;
	V.gen = gen;
	ui_redraw_now();
	if (V.n <= 0) { V.cur = 0; return; }
	if (V.want[V.depth][0])
		for (int i = 0; i < V.n; i++)
			if (!strcmp(V.rows[i].id, V.want[V.depth])) { V.cur = i; return; }
	if (V.cur >= V.n) V.cur = V.n - 1;
	/* Gone for good, not only in a page still to come. */
	if (V.st == VS_DONE) snprintf(V.want[V.depth], sizeof V.want[0], "%s", V.rows[V.cur].id);
}

static void vid_describe(app *a, gl_list *L)
{
	static char note[96];
	const vid_src *s = vid_cur();
	bool waiting = V.st == VS_WAIT || V.st == VS_MORE;

	memset(L, 0, sizeof *L);
	L->key = GL_KEY_VIDEO;
	L->accent = VIDEO_ACCENT;
	L->ctx = a;
	/* A long show's season would be the part cut off: then it stands alone. */
	L->header = V.lv[V.depth].head;
	if (ui_text_width(ui_font(UI_F_TITLE), L->header) > gl_header_right() - GL_PAD) L->header = V.lv[V.depth].brief;
	L->n = V.n;
	L->cur = V.cur;
	L->title = vid_row_title;
	L->value = vid_row_value;
	L->mark = vid_row_mark;
	L->dl = vid_row_dl;
	L->fav = vid_row_fav;
	L->tabs = VT_SHORT;
	L->ntabs = vid_tabs();
	L->tab = V.tab;
	L->toast = muse_toast_now();
	L->wide_header = true;
	L->phase = mq_phase(MQ_SHELF, GL_KEY_VIDEO, V.cur + V.depth * 100000 + V.tab * 1000000);
	note[0] = '\0';
	if (s->dl_status && s->dl_status(note, sizeof note)) ui_redraw_at(SDL_GetTicks() + 500);
	else if (V.n > 1) snprintf(note, sizeof note, "%d / %d", V.cur + 1, V.n);
	L->note = note;
	if (V.n <= 0) {
		/* Nothing said for the moment a list usually takes. */
		if (waiting && plat_now_ms() - V.asked < 200) { L->empty = ""; ui_redraw_at(V.asked + 200); }
		else L->empty = vm_empty(V.src, V.lv[V.depth].kind, s->ready(), waiting, waiting ? "" : s->why());
		return;
	}
	{
		const vid_item *it = &V.rows[V.cur];
		char u[GL_UNDER_MAX][160];
		gl_geom g;

		L->art = vid_row_art;
		L->nunder = vm_under(it, V.lv[V.depth].kind, u, GL_UNDER_MAX);
		gl_geometry(&g, L);
		for (int i = 0; i < L->nunder; i++)
			ui_fit_text(ui_font(UI_F_META), u[i], L->under[i], sizeof L->under[i], g.pane_w);
		if (it->at_ms > 0 && it->dur_ms > 0) {
			L->bar = (int)(it->at_ms * 1000 / it->dur_ms);
			if (L->bar < 1) L->bar = 1;
		}
	}
}

/* Video's list: its own frame, and what its menus and panels stand over. */
static void vid_draw(app *a, void *ctx)
{
	gl_list L;

	(void)ctx;
	texload_drain(a);
	vid_describe(a, &L);
	draw_background(a);
	if (L.art) {
		SDL_Rect r;

		for (int d = 1; d <= 2; d++) {
			if (V.cur + d < V.n) vid_poster_of(a, &V.rows[V.cur + d]);
			if (V.cur - d >= 0) vid_poster_of(a, &V.rows[V.cur - d]);
		}
		gl_art_rect(&L, &r, NULL);
		ui_glow(a->r, &r, VIDEO_ACCENT, 100, 2.3f);
	}
	gl_draw(a, &L);
}

/* ---- menus --------------------------------------------------------------- */

static int vid_pick(app *a, const char *heading, const char *const *labels, int n, int start)
{
	return pick_run(a, heading, labels, n, start, VIDEO_ACCENT);
}

/* Three lines for a panel: `name`, cut to one, when there is one; then msg,
 * wrapped. */
#define VID_MSG (3 * TEXTWRAP_LINE + 8)
static const char *vid_wrap(app *a, const char *name, const char *msg, char *out)
{
	char l[3][TEXTWRAP_LINE];
	int w = menu_std_width(a), at = name ? 1 : 0, n;

	if (name) ui_fit_text(ui_font(UI_F_MENU), name, l[0], sizeof l[0], w);
	n = at + text_wrap(msg, w, gl_text_w, ui_font(UI_F_MENU), l + at, 3 - at);
	out[0] = '\0';
	for (int i = 0; i < n; i++) {
		size_t k = strlen(out);

		snprintf(out + k, VID_MSG - k, "%s%s", i ? "\n" : "", l[i]);
	}
	return out;
}

static bool vid_confirm(app *a, const char *heading, const char *name, const char *msg, const char *yes)
{
	char m[VID_MSG];

	return confirm_panel(a, heading, vid_wrap(a, name, msg, m), yes);
}

/* Something to read, until A or B. */
static void vid_say(app *a, const char *msg)
{
	char m[VID_MSG];

	pick_panel_ex(a, "Video", vid_wrap(a, NULL, msg, m), NULL, 0, "OK");
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
}

/* Signed in to s with a server chosen, asking for what is missing. Muse's
 * screens and Muse's account; no music library is needed here. */
static bool vid_sign_in(app *a, vm_src s)
{
	if (s == VSRC_LOCAL || vid_src_of(s)->ready()) return true;
	if (s == VSRC_PLEX) return plex_account(a);
	return s == VSRC_JELLYFIN && jellyfin_account_setup(a);
}

static void vid_source_pick(app *a)
{
	const char *labels[VSRC_COUNT];
	vm_src ids[VSRC_COUNT];
	int n = 0, at = 0, k;

	for (int s = 0; s < VSRC_COUNT; s++) {
		if (!vid_src_of((vm_src)s)) continue;
		if ((vm_src)s == V.src) at = n;
		ids[n] = (vm_src)s;
		labels[n++] = vm_src_name((vm_src)s);
	}
	k = vid_pick(a, "Source", labels, n, at);
	if (k < 0 || ids[k] == V.src || !vid_sign_in(a, ids[k])) return;
	vid_src_set(ids[k]);
}

/* A language, "Automatic" and, for subtitles, "Off" before them. */
static void vid_lang_pick(app *a, bool subs)
{
	char *val = subs ? V.slang : V.alang;
	const char *labels[40];
	int base = subs ? 2 : 1, n = 0, at = 0, k;

	labels[n++] = "Automatic";
	if (subs) labels[n++] = "Off";
	for (int i = 0; i < vm_langs() && n < 40; i++) labels[n++] = vm_lang_name(vm_lang_code(i));
	if (subs && !strcmp(val, "off")) at = 1;
	else if (vm_lang_at(val) >= 0) at = base + vm_lang_at(val);
	if ((k = vid_pick(a, subs ? "Subtitles" : "Audio", labels, n, at)) < 0) return;
	snprintf(val, sizeof V.slang, "%s", k == 0 ? "" : k < base ? "off" : vm_lang_code(k - base));
	db_set_str(db_dev(), subs ? "vid.slang" : "vid.alang", val);
}

typedef struct { vm_set_ui u; vm_set_row ids[VMS_COUNT]; } vid_set_ctx;

static void vid_queue_screen(app *a);           /* viddl_ui.h */

static int vid_set_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vid_set_ctx *c = ctx;
	const vid_src *s = vid_cur();
	int cap = VMS_COUNT < max ? VMS_COUNT : max, pct;

	c->u.src = V.src;
	c->u.servers = vid_src_of(VSRC_PLEX) || vid_src_of(VSRC_JELLYFIN);
	c->u.signed_in = s->ready();
	c->u.narrow = UI_PORTRAIT;
	c->u.sorts = V.depth == 0 && (V.tab == VT_MOVIES || V.tab == VT_SHOWS);
	c->u.sort = V.sort;
	c->u.convert = V.convert;
	c->u.quality = V.quality;
	c->u.slang = V.slang;
	c->u.alang = V.alang;
	c->u.autonext = V.autonext;
	c->u.sleep = V.sleep;
	c->u.queue = s->dl_queue ? s->dl_queue(NULL, 0, &pct) : 0;
	return vm_set_build(&c->u, rows, c->ids, cap, heading);
}

static menu_result vid_set_key(app *a, void *ctx, in_button key, int sel)
{
	vid_set_ctx *c = ctx;
	int d = key == IN_LEFT ? -1 : key == IN_RIGHT || key == IN_ACCEPT ? 1 : 0;

	if (!d) return MENU_STAY;
	switch (c->ids[sel]) {
	case VMS_SORT: {
		char key[24];

		V.sort = (V.sort + d + VSO_COUNT) % VSO_COUNT;
		snprintf(key, sizeof key, "vid.sort.%d", (int)V.src);
		db_set_int(db_dev(), key, V.sort);
		return MENU_STAY;
	}
	case VMS_CONVERT:
		V.convert = (V.convert + d + VCV_COUNT) % VCV_COUNT;
		vid_caps_choose(V.convert, V.quality);
		db_set_int(db_dev(), "vid.convert", V.convert);
		return MENU_STAY;
	case VMS_QUALITY:
		do V.quality = (V.quality + d + VCQ_COUNT) % VCQ_COUNT; while (!vid_quality_ok(V.quality));
		vid_caps_choose(V.convert, V.quality);
		db_set_int(db_dev(), "vid.convq", V.quality);
		return MENU_STAY;
	case VMS_AUTONEXT:
		V.autonext = !V.autonext;
		db_set_int(db_dev(), "vid.autonext", V.autonext);
		return MENU_STAY;
	case VMS_SLEEP:
		V.sleep = !V.sleep;
		db_set_int(db_dev(), "vid.pausesleep", V.sleep);
		return MENU_STAY;
	default: break;
	}
	if (key != IN_ACCEPT) return MENU_STAY;
	switch (c->ids[sel]) {
	case VMS_SOURCE:  vid_source_pick(a); return MENU_DONE;
	case VMS_REFRESH: vid_ask(true); return MENU_DONE;
	case VMS_QUEUE:   if (c->u.queue > 0) vid_queue_screen(a); return MENU_STAY;
	case VMS_SUBS:    vid_lang_pick(a, true); return MENU_STAY;
	case VMS_AUDIO:   vid_lang_pick(a, false); return MENU_STAY;
	case VMS_ACCOUNT:
		if (!vid_cur()->ready()) { if (vid_sign_in(a, V.src)) vid_src_set(V.src); return MENU_DONE; }
		/* The one account is Muse's too. */
		if (!vid_confirm(a, "Sign Out", NULL, V.src == VSRC_PLEX ? "Signs Muse+ out of Plex too."
		                                                     : "Signs Muse+ out of Jellyfin too.", "Sign Out"))
			return MENU_STAY;
		srv_sign_out(V.src == VSRC_PLEX ? MSRC_PLEX : MSRC_JELLYFIN);
		vid_src_set(V.src);
		return MENU_DONE;
	default: return MENU_STAY;
	}
}

/* Wide enough for either conversion row at any of its values, which are longer
 * than the usual menu's: the same width whatever is chosen. */
static int vid_menu_width(app *a)
{
	TTF_Font *f = ui_font(UI_F_MENU);
	int w = 0;

	if (UI_PORTRAIT || V.src == VSRC_LOCAL) return menu_std_width(a);
	for (int q = 0; q < VCQ_COUNT; q++) w = SDL_max(w, ui_text_width(f, "Converted Quality") + ui_text_width(f, vm_quality(q)));
	for (int k = 0; k < VCV_COUNT; k++) w = SDL_max(w, ui_text_width(f, "Convert Videos") + ui_text_width(f, vm_convert(k)));
	return SDL_max(w + menu_row_h(), menu_std_width(a));   /* the gap between, menu_draw_ex's */
}

static void vid_menu(app *a)
{
	vid_set_ctx c = { 0 };
	vm_src src = V.src;
	int sort = V.sort;

	menu_run(a, &(menu_style){ .accent = VIDEO_ACCENT, .fixed_w = vid_menu_width(a) },
	         vid_set_build, vid_set_key, &c);
	if (V.src != src || V.sort == sort) return;
	/* Another order: from its top. */
	V.tabwant[VT_MOVIES][0] = V.tabwant[VT_SHOWS][0] = V.want[0][0] = '\0';
	V.cur = 0;
	texload_forget();
	vid_ask(false);
}

/* ---- a play -------------------------------------------------------------- */

static struct {
	const vid_src *s, *also;         /* also: the server a card file was downloaded from */
	vid_item it, also_it;
	vid_play p;
	vr_status st;
	bool any, quit;                  /* a status was read; the menu over it ended it */
	bool shown;                      /* there was a picture */
	vr_state told;
	unsigned told_at;
	unsigned slept, idle_from;       /* plat_run_asleep_ms, and since when it stands */
} VR;

static void vid_report(void)
{
	unsigned now = plat_now_ms();
	bool paused = VR.st.state == VPL_PAUSED;
	long len = VR.st.len_ms > 0 ? VR.st.len_ms : VR.p.dur_ms;

	if (vr_read(VID_STATUS, &VR.st)) VR.any = true;
	paused = VR.st.state == VPL_PAUSED;
	if (VR.st.state != VPL_PLAYING && !paused) return;
	VR.shown = true;
	if (VR.st.state == VR.told && now - VR.told_at < 1000) return;
	VR.told = VR.st.state;
	VR.told_at = now;
	len = VR.st.len_ms > 0 ? VR.st.len_ms : VR.p.dur_ms;
	VR.s->report(&VR.it, &VR.p, paused, VR.st.at_ms, len);
	if (VR.also) VR.also->report(&VR.also_it, &VR.p, paused, VR.st.at_ms, len);
}

/* Paused and left alone for as long as a menu would be (plorpos-b94k.10): the
 * same clock, held by the same charger. The player counts from the last button;
 * what it said before a sleep or a menu over it does not count again. */
static void vid_idle(const app *a)
{
	unsigned now = plat_now_ms(), ms = (unsigned)(a->auto_off ? a->auto_off : a->auto_poweroff) * 1000u;

	if (plat_run_asleep_ms() != VR.slept || keep_awake()) {
		VR.slept = plat_run_asleep_ms();
		VR.idle_from = now;
	}
	if (!V.sleep || !ms || musec_playing() || VR.st.state != VPL_PAUSED) return;
	if (VR.st.idle_ms < (long)ms || now - VR.idle_from < ms) return;
	fprintf(stderr, "power: paused video idle\n");
	VR.idle_from = now;
	plat_run_idle(a->auto_off ? PWR_SLEEP : PWR_POWEROFF);
}

/* native_tick's work for a video. Muse is paused by the launch, so the volume
 * keys' holds are the player's volume and nothing of Muse's, unless it was
 * started again over the video. */
static bool vid_tick(void *ctx);
#if defined(PLATFORM_RGDS)
static void vid_tick_sec(void) { plat_child_quiet(vid_tick(NULL)); }
#endif
static bool vid_tick(void *ctx)
{
	aout_state s = aout_now();
	const char *out = aout_device(&s);

	muse_poll();
	cpu_gov_follow(true);                /* a menu over it sets the shelf's, Muse's powersave */
#if defined(PLATFORM_RGDS)
	plat_rgds_child_tick();
	muse_panel_game_tick(vid_tick_sec);
#endif
	if (musec_playing()) music_keys();
	else plat_musickey_take();
	recent_flush();
#if defined(PLAT_PIPEWIRE)
	/* PipeWire moves the sound; this only says that a headset went. */
	plat_child_audio(musec_playing() ? NULL : out, out);
#else
	plat_child_audio(musec_playing() ? NULL : out, aout_link(&s));
	bt_volume_follow(aout_named(&s) ? out : "", false);
#endif
	vid_report();
	if (ctx) vid_idle(ctx);
	vid_tick_all();
	return musec_playing();
}

static run_choice vid_on_menu(void *ctx)
{
	run_choice c;

	/* The place first: from the menu over it the power button ends the lot. */
	vid_report();
	c = native_menu(ctx);
	if (c == RUN_QUIT) VR.quit = true;
	VR.idle_from = plat_now_ms();
	return c == RUN_RESET ? RUN_CONTINUE : c;
}

/* `poll` until it answers, a panel over the list once it has taken a moment.
 * 0: B, or the launcher is going. */
static int vid_wait(app *a, const char *msg, int (*poll)(void *), void *ctx)
{
	unsigned t0 = plat_now_ms();
	ui_pace pace = {0};
	int r = 0;

	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	while (a->running && !want_quit && (r = poll(ctx)) == 0) {
		plat_input_poll(&a->in);
		muse_poll();
		vid_tick_all();
		if (a->in.quit_requested) { a->running = false; break; }
		if (power_check(a) == PWR_POWEROFF) { power_off(a); break; }
		if (menu_leaving(a)) break;
		if (plat_now_ms() - t0 < 150 || !screen_draw_due(a, &pace, 0)) { SDL_Delay(IDLE_POLL_MS); continue; }
		wait_panel(a, "Video", msg);
	}
	g_menu_closing = false;
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	return r;
}

static int vid_poll_play(void *ctx) { return vid_cur()->play_poll(ctx); }

typedef struct { vid_item it; unsigned until; } vid_next;
static int vid_poll_next(void *ctx)
{
	vid_next *n = ctx;
	int r = vid_cur()->next_poll(&n->it);

	return r ? r : (int)(plat_now_ms() - n->until) >= 0 ? -1 : 0;
}

/* Muse stopped, and the sound free for the player: one codec on most of
 * these devices, one opener for a headset on all. */
static void vid_quiet_muse(void)
{
	unsigned t0 = plat_now_ms();

	if (!musec_playing()) return;
	musec_pause();
	while (musec_playing() && plat_now_ms() - t0 < 500) { muse_poll(); SDL_Delay(5); }
}

/* The tracks of a conversion (plorpos-b94k.35): the ones asked for, not has_:
 * the server's choice. Kept for the episodes after. */
typedef struct { bool has_aud, has_sub; vid_track aud, sub; } vid_want;

/* What it can be asked for with, as the player's menu has them. */
static struct { vid_track aud[VID_AUDS], sub[VID_SUBS]; int naud, nsub; } VTR;

static int vid_tracks_of(int (*list)(const vid_track **out), vid_track *t, int max)
{
	const vid_track *l = NULL;
	int n = list ? list(&l) : 0;

	if (n > max) n = max;
	if (n > 0) memcpy(t, l, (size_t)n * sizeof *t);
	return n > 0 ? n : 0;
}

static void vid_tracks_get(const vid_src *s)
{
	VTR.naud = VR.p.converted ? vid_tracks_of(s->auds, VTR.aud, VID_AUDS) : 0;
	VTR.nsub = VR.p.converted ? vid_tracks_of(s->subs, VTR.sub, VID_SUBS) : 0;
}

/* The ones it plays with. */
static vid_want vid_want_on(void)
{
	vid_want w = { 0 };

	for (int i = 0; i < VTR.naud; i++) if (VTR.aud[i].on) { w.has_aud = true; w.aud = VTR.aud[i]; }
	for (int i = 0; i < VTR.nsub; i++) if (VTR.sub[i].on) { w.has_sub = true; w.sub = VTR.sub[i]; }
	return w;
}

/* The player's choice of them into `w`; its name for the wait, NULL without one. */
static const char *vid_want_take(vid_want *w)
{
	bool aud = VR.st.aud > 0 && VR.st.aud <= VTR.naud, sub = VR.st.sub > 0 && VR.st.sub <= VTR.nsub;

	if (aud) { w->has_aud = true; w->aud = VTR.aud[VR.st.aud - 1]; }
	if (sub) { w->has_sub = true; w->sub = VTR.sub[VR.st.sub - 1]; }
	return aud && sub ? "Changing audio and subtitles..." : aud ? "Changing audio..." : sub ? "Changing subtitles..." : NULL;
}

/* For another episode: by name and language, as the ids are this one's. One
 * asked for before the play by its id alone was for this one only. */
static void vid_want_next(vid_want *w)
{
	w->aud.id[0] = w->sub.id[0] = '\0';
	w->has_aud &= w->aud.label[0] || w->aud.lang[0];
	w->has_sub &= w->sub.label[0] || w->sub.lang[0];
}

static bool vid_swaps(const app *a)
{
	vr_status st;

	return a->in_video && vr_read(VID_STATUS, &st) && st.swap;
}

/* Behind the wait between two conversions of one video: not the list. */
static void vid_black(app *a, void *ctx)
{
	(void)ctx;
	SDL_SetRenderDrawColor(a->r, 0, 0, 0, 255);
	SDL_RenderClear(a->r);
}

/* Hands the screen to the player and takes it back; VR says how it went. */
static int vid_run(app *a, bool has_next, bool paused, const char *notice)
{
	char elf[CFG_STR * 2], ca[CFG_STR * 2], ep[300], title[480];
	char *argv[] = { elf, (char *)VID_SESSION, NULL };
#if !defined(PLAT_PIPEWIRE)
	aout_state as = aout_now();
#endif
	vr_session ses = { 0 };
	int rc;

	snprintf(elf, sizeof elf, "%s/plorpos-video", P_ROOT);
	snprintf(ca, sizeof ca, "%s/cacert.pem", P_ROOT);
	vm_episode(&VR.it, ep, sizeof ep);
	snprintf(title, sizeof title, "%s", ep[0] && VR.it.show[0] ? VR.it.show : VR.it.title);
	ses.title = title;
	ses.subtitle = ep;
	ses.has_next = has_next;
#if defined(PLAT_PIPEWIRE)
	ses.sink = "";                       /* aout_device's is a label here, no device */
#else
	ses.sink = aout_device(&as);
#endif
	ses.ca = ca;
	ses.alang = V.alang;
	ses.slang = V.slang;
	ses.turn = V.turn;
	ses.abswap = ab_swapped();
	ses.status = VID_STATUS;
	ses.auds = VTR.aud;
	ses.naud = VTR.naud;
	ses.subs = VTR.sub;
	ses.nsub = VTR.nsub;
	ses.paused = paused;
	ses.notice = notice;
	unlink(VID_STATUS);
	vid_quiet_muse();
	plat_child_audio_reset();
	if (!vr_write(VID_SESSION, &VR.p, &ses)) return -2;
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_H700)
	/* As run_pico8: Diatom off the headset for as long as the player runs. */
	g_pico8_runs = true;
	if (aout_named(&as)) {
		plat_resident_audio_drain();
		aout_apply(false);
		if (!plat_resident_audio_wait("", 500)) fprintf(stderr, "video: Diatom is still on the headset\n");
	}
#endif
	g_game_gov = GOV_ONDEMAND;           /* as clean as performance, measured, at lower clocks */
	cpu_gov_follow(true);
	g_cur_tag[0] = '\0';                 /* no game: any the switcher names is another */
	a->in_video = true;
	a->pico8_splore = false;
	gesture_tight(false);                /* a DS game before it leaves the edges narrow */
	plat_run_own_menu();
	VR.slept = 0;
	VR.idle_from = plat_now_ms();
	rc = run_alone(a, argv, vid_on_menu, vid_tick);
	a->in_video = false;
#if !defined(PLATFORM_GKD) && !defined(PLATFORM_H700)
	g_pico8_runs = false;
#endif
	cpu_gov_follow(false);
	if (vr_read(VID_STATUS, &VR.st)) VR.any = true;
	if (VR.any && VR.st.turn != V.turn) {
		V.turn = VR.st.turn;
		vid_caps_turned(V.turn != 0);
		db_set_int(db_dev(), "vid.turn", V.turn);
	}
	unlink(VID_STATUS);
	unlink(VID_SESSION);                 /* a player that never started left it */
	return rc;
}

static void vid_lang_keep(char *val, size_t n, const char *key, const char *now)
{
	if (!strcmp(val, now)) return;
	snprintf(val, n, "%s", now);
	db_set_str(db_dev(), key, val);
}

/* What was chosen in a conversion is the language for originals too. */
static void vid_want_keep(const vid_want *w, const vid_want *was)
{
	if (w->has_sub && w->sub.lang[0] && strcmp(w->sub.lang, was->sub.lang)) vid_lang_keep(V.slang, sizeof V.slang, "vid.slang", w->sub.lang);
	if (w->has_aud && w->aud.lang[0] && strcmp(w->aud.lang, was->aud.lang)) vid_lang_keep(V.alang, sizeof V.alang, "vid.alang", w->aud.lang);
}

/* And the other way round: `now`, chosen in an original, for a conversion after it. */
static void vid_want_lang(bool *has, vid_track *t, const char *was, const char *now)
{
	if (!now[0] || !strcmp(was, now)) return;
	*has = true;
	memset(t, 0, sizeof *t);
	snprintf(t->lang, sizeof t->lang, "%.7s", now);
}

/* The episode after, unless B: A at once, or by itself. */
static bool vid_up_next(app *a, const vid_item *it)
{
	unsigned t0 = plat_now_ms(), was;
	char ep[300], line[160], sec[8];
	ui_pace pace = {0};
	int sel = 0;

	vm_episode(it, ep, sizeof ep);
	ui_fit_text(ui_font(UI_F_MENU), ep, line, sizeof line, menu_std_width(a));
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	while (a->running && !want_quit) {
		unsigned gone = plat_now_ms() - t0;
		int left = gone < VID_UPNEXT_MS ? (int)((VID_UPNEXT_MS - gone + 999) / 1000) : 0;
		menu_row rows[] = { { line, NULL, false }, { "Play Now", sec, true }, { "Cancel", NULL, true } };

		snprintf(sec, sizeof sec, "%d", left);
		if (left == 0) return true;
		plat_input_poll(&a->in);
		muse_poll();
		vid_tick_all();
		vid_poll();                          /* the list behind it */
		if (a->in.quit_requested) { a->running = false; return false; }
		was = plat_now_ms();
		if (power_check(a) == PWR_POWEROFF) { power_off(a); return false; }
		if (menu_leaving(a)) { g_menu_closing = false; return false; }
		/* It slept in power_check. Nothing plays by itself after a sleep: the list. */
		if (plat_now_ms() - was > 1000) return false;
		if (in_repeat(&a->in, IN_UP) || in_repeat(&a->in, IN_DOWN)) sel ^= 1;
		if (a->in.pressed[IN_ACCEPT]) return sel == 0;
		vol_keys(&a->in);
		ui_redraw_at(plat_now_ms() + 250);
		if (!screen_draw_due(a, &pace, (Uint32)left)) { SDL_Delay(IDLE_POLL_MS); continue; }
		draw_shelf(a);
		SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(a->r, 0, 0, 0, 120);
		SDL_RenderFillRect(a->r, NULL);
		menu_draw(a, "Up Next", rows, 3, sel + 1, menu_std_width(a), VIDEO_ACCENT);
		draw_chrome(a->r);
		plat_present(a->r);
	}
	return false;
}

/* Whatever closes Video from inside it: a game picked over a video, the
 * shelf asked for, power. */
static bool vid_leaving(const app *a)
{
	bool go = !a->running || want_quit || g_switch_tag[0] || g_sw_shelf || g_go_switcher;

#if defined(PLATFORM_ROTATE)
	/* Only a turn that asks for a screen. The ones made with something paused
	 * (SW_GO_GAME on) are taken where it was paused, or are over. */
	go = go || (g_sw_go && g_sw_go < SW_GO_GAME);
#endif
	return go;
}

static bool vid_heavy_ok(app *a, const char *yes)
{
	return vid_confirm(a, "Video", NULL, "This file is more than this device plays smoothly. It may stutter.", yes);
}

/* Plays `it` from start_ms, then the episodes after it for as long as they
 * are wanted. `sub`: a vid_track id, "" none, NULL as the source has it. */
static void vid_play_from(app *a, const vid_item *first, long start_ms, const char *sub)
{
	const vid_src *s = vid_cur();
	char elf[CFG_STR * 2];
	vid_item it = *first;
	unsigned again = 0;                  /* when a new conversion was last asked for */
	bool asked;
	vid_want want = { .has_sub = sub != NULL }, was = want;     /* was: before the change being made */
	vid_want old = { 0 };                /* what it played with then */
	bool back = false;                   /* to those: the server may have saved the new ones */
	const char *change = NULL, *notice = NULL;                   /* that change, in words; it failed */
	bool same = false, paused = false;   /* on in the same video; it was paused */
	vid_next nx = { 0 };
	void (*const under)(app *a, void *ctx) = g_shelf_under;
	int has = -1;

	snprintf(elf, sizeof elf, "%s/plorpos-video", P_ROOT);
	if (access(elf, X_OK) != 0) { vid_say(a, "The video player is missing from this card"); return; }
	if (it.heavy && !vid_heavy_ok(a, "Play Anyway")) return;
	asked = it.heavy;
	if (sub) snprintf(want.sub.id, sizeof want.sub.id, "%s", sub);
	for (;;) {
		const vid_want *ask;
		int rc;
		long at, len;
		bool done;

		memset(&VR, 0, sizeof VR);
		VR.s = s;
		VR.it = it;
		if (same) it.at_ms = -1;             /* from start_ms, not where the server has it */
		else {
			has = -1;
			memset(&nx, 0, sizeof nx);
			if (it.kind == VK_EPISODE) s->next_ask(&it);
		}
		ask = back ? &old : &want;
		back = false;
		if (s->play_as) s->play_as(&it, start_ms, ask->has_aud ? &ask->aud : NULL, ask->has_sub ? &ask->sub : NULL);
		else s->play_ask(&it, start_ms, NULL);
		if (same) g_shelf_under = vid_black;
		rc = vid_wait(a, change ? change : "Getting it ready...", vid_poll_play, &VR.p);
		g_shelf_under = under;
		if (rc <= 0) {
			s->play_cancel();
			if (rc < 0 && change) { want = was; back = true; change = NULL; notice = "The change did not work"; continue; }
			if (rc < 0) vid_say(a, s->why()[0] ? s->why() : "The video could not be opened");
			return;
		}
		if (VR.p.refused) {                  /* it has the server's own tracks: the old ones */
			if (!change) memset(&was, 0, sizeof was);
			want = was;
			change = NULL;
			notice = "The change did not work";
		}
		/* A server's file is known only now. Once, not at each episode. */
		if (VR.p.heavy && !asked) {
			if (!vid_heavy_ok(a, "Play Anyway")) { s->play_cancel(); return; }
			asked = true;
		}
		if (it.kind == VK_EPISODE && !same) {
			/* Known by now, or the player goes without its Next row. */
			nx.until = plat_now_ms() + 500;
			has = vid_wait(a, "Getting it ready...", vid_poll_next, &nx);
			if (!a->running) { s->play_cancel(); return; }
		}
		if (V.src == VSRC_LOCAL) VR.also = vid_server_of(VR.p.url, &VR.also_it);
		vid_tracks_get(s);
		/* It came down meanwhile: the file's own tracks, by the language picked. */
		if (change && !VR.p.converted) vid_want_keep(&want, &was);
		rc = vid_run(a, has == 1, paused, notice);
		notice = NULL;

		len = VR.st.len_ms > 0 ? VR.st.len_ms : VR.p.dur_ms > 0 ? VR.p.dur_ms : it.dur_ms;
		at = VR.st.at_ms;
		/* Failed before a picture: the place it was opened at, not the start.
		 * One killed while it loaded has said its place, in mid-film too. */
		if (!VR.any || (VR.st.state == VPL_FAILED && at <= 0 && !VR.st.gone)) at = VR.p.start_ms;
		done = VR.any && vr_done(&VR.st, len);
		/* Only to go on with other tracks, in its last minutes: not seen yet. */
		if (VR.st.swap && done && !VR.quit) s->play_cancel();
		else s->stopped(&it, &VR.p, at, len, done);
		if (VR.also) VR.also->stopped(&VR.also_it, &VR.p, at, len, done);
		memset(VR.p.url, 0, sizeof VR.p.url);
		if (VR.any && VR.st.state != VPL_FAILED && VR.st.state != VPL_LOADING) {
			if (!VR.p.converted) {
				vid_want_lang(&want.has_sub, &want.sub, V.slang, VR.st.slang);
				vid_want_lang(&want.has_aud, &want.aud, V.alang, VR.st.alang);
			}
			vid_lang_keep(V.slang, sizeof V.slang, "vid.slang", VR.st.slang);
			vid_lang_keep(V.alang, sizeof V.alang, "vid.alang", VR.st.alang);
			if (change) vid_want_keep(&want, &was);
		}
		vid_ask(false);
		plat_input_flush();
		memset(&a->in, 0, sizeof a->in);
		if (access(TORTOS_POWEROFF_FLAG, F_OK) == 0) { a->running = false; return; }
		if (plat_run_power_pressed()) { power_off(a); return; }
		if (vid_leaving(a)) return;
		if (rc == -2) { vid_say(a, "The video could not be started"); return; }
		/* The new tracks never came to a picture: the old ones, from the same place. */
		if (change && VR.st.state == VPL_FAILED && !VR.shown && !VR.quit) {
			want = was;
			back = true;
			change = NULL;
			notice = "The change did not work";
			start_ms = at;
			same = true;
			continue;
		}
		was = want;
		change = VR.quit ? NULL : vid_want_take(&want);
		if (change) old = vid_want_on();
		if (change && VR.st.swap) {
			/* In its last 5 s the player would start over: a conversion is
			 * opened 3 s before what is asked for. */
			start_ms = len > 6000 && at > len - 3000 ? len - 3000 : at;
			paused = VR.st.state == VPL_PAUSED;
			same = true;
			continue;
		}
		/* The conversion went stale or the server dropped it, as in a sleep: a
		 * new one from the same place, unless the last did not last either. */
		if (VR.st.gone && VR.p.converted && !VR.quit && (!again || plat_now_ms() - again > 15000)) {
			fprintf(stderr, "video: asking for a new conversion\n");
			start_ms = at;
			again = plat_now_ms() | 1;
			same = true;
			paused = false;
			continue;
		}
		if (VR.st.state == VPL_FAILED) {
			vid_say(a, VR.st.why[0] ? VR.st.why : "The video could not be played");
			return;
		}
		if (rc != 0 && !VR.quit) {
			fprintf(stderr, "video: the player ended with %d\n", rc);
			vid_say(a, "The player stopped unexpectedly");
			return;
		}
		if (VR.any && VR.st.state == VPL_ENDED && !done) {
			vid_say(a, "This video stops before its end. The file may be incomplete.");
			return;
		}
		if (VR.quit || it.kind != VK_EPISODE) return;
		if (!VR.st.next && !(VR.st.state == VPL_ENDED && V.autonext)) return;
		if (has != 1) has = s->next_poll(&nx.it);
		if (has != 1) return;
		/* Its season's list, if up, goes along with it: B leaves it there too. */
		if (V.lv[V.depth].kind == VL_EPISODES) {
			snprintf(V.want[V.depth], sizeof V.want[0], "%s", nx.it.id);
			V.synced = false;
		}
		if (!VR.st.next && !vid_up_next(a, &nx.it)) return;
		it = nx.it;
		start_ms = it.at_ms;
		again = 0;
		same = paused = false;
		if (change) vid_want_keep(&want, &was);
		change = NULL;
		vid_want_next(&want);
	}
}

/* The subtitles a server offers are known once it has a play ready: asked
 * for, listed, then asked for again with the one chosen. */
static void vid_play_subs(app *a, const vid_item *it)
{
	enum { MAX = VID_SUBS };
	const vid_src *s = vid_cur();
	static vid_track t[MAX];
	const char *labels[MAX];
	const vid_track *list = NULL;
	vid_play p;
	int n, r, at = 0, k;

	s->play_ask(it, it->at_ms, NULL);
	r = vid_wait(a, "Looking for subtitles...", vid_poll_play, &p);
	n = r > 0 ? s->subs(&list) : 0;
	if (n > MAX) n = MAX;
	if (n > 0) memcpy(t, list, (size_t)n * sizeof *t);
	s->play_cancel();
	memset(&p, 0, sizeof p);
	if (r < 0) vid_say(a, s->why()[0] ? s->why() : "The video could not be opened");
	if (r <= 0) return;
	if (n <= 0) { vid_say(a, "Nothing to choose here. The player's menu has the subtitles in the file."); return; }
	for (int i = 0; i < n; i++) {        /* "Off" is the first of them */
		labels[i] = t[i].label;
		if (t[i].on) at = i;
	}
	if ((k = vid_pick(a, "Subtitles", labels, n, at)) < 0) return;
	vid_play_from(a, it, it->at_ms, t[k].id);
}

#include "viddl_ui.h"

/* ---- X: an item's menu --------------------------------------------------- */

typedef struct { vm_item_ui u; vm_item_row ids[VMI_COUNT + 2]; vm_item_row chosen; } vid_item_ctx;

static int vid_item_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vid_item_ctx *c = ctx;

	return vm_item_build(&c->u, rows, c->ids, VMI_COUNT + 2 < max ? VMI_COUNT + 2 : max, heading);
}

static menu_result vid_item_key(app *a, void *ctx, in_button key, int sel)
{
	vid_item_ctx *c = ctx;

	(void)a;
	if (key != IN_ACCEPT) return MENU_STAY;
	c->chosen = c->ids[sel];
	return MENU_DONE;
}

static int vid_poll_orig(void *ctx) { (void)ctx; return vid_cur()->dl_poll(); }

/* The original as it is, or nothing: what the file is only the server knows. */
static bool vid_orig_ok(app *a, const vid_item *it)
{
	const vid_src *s = vid_cur();
	int r;

	s->dl_ask(it);
	r = vid_wait(a, "Asking the server...", vid_poll_orig, NULL);
	if (r == VO_NEVER)
		vid_say(a, "The player cannot open this file. Only a converted copy will work here.");
	else if (r == VO_FAILED)
		vid_say(a, s->why()[0] ? s->why() : "The server did not answer");
	return r == VO_YES || (r == VO_HEAVY && vid_heavy_ok(a, "Download Anyway"));
}

static void vid_item_menu(app *a, const vid_item *row)
{
	const vid_src *s = vid_cur();
	vid_item it = *row;
	vid_item_ctx c = { .chosen = VMI_COUNT };

	if (it.kind == VK_SEASON) { vid_season_menu(a, &it); return; }
	c.u.it = &it;
	c.u.listed = vmk_is(s->name, &it, VMK_WATCH);
	c.u.narrow = UI_PORTRAIT;
	c.u.conv = vid_conv_now();
	c.u.can_subs = s->subs != NULL;
	c.u.can_dl = s->dl_add != NULL;
	c.u.why = it.dl < 0 && s->dl_why ? s->dl_why(&it) : NULL;
	c.u.can_del = s->del && (V.src == VSRC_LOCAL || it.dl == 1 || it.dl < 0);
	menu_run(a, &(menu_style){ .accent = VIDEO_ACCENT, .fixed_w = menu_std_width(a) },
	         vid_item_build, vid_item_key, &c);
	if (g_menu_closing || !a->running) return;
	switch (c.chosen) {
	case VMI_RESUME:    vid_play_from(a, &it, it.at_ms, NULL); break;
	case VMI_START:     vid_play_from(a, &it, 0, NULL); break;
	case VMI_SUBS:      vid_play_subs(a, &it); break;
	case VMI_WATCHED:   s->set_watched(&it, !(it.watched && !it.at_ms)); break;
	case VMI_WATCHLIST:
		muse_toast(!vmk_set(s->name, &it, VMK_WATCH, !c.u.listed) ? "The card could not be written"
		           : c.u.listed ? "Removed from Watchlist" : "Added to Watchlist");
		if (V.lv[V.depth].kind == VL_WATCHLIST) vid_ask(false);
		break;
	case VMI_DL_ORIG:
		if (!vid_orig_ok(a, &it)) break;
		/* fall through */
	case VMI_DL_CONV:
		s->dl_add(&it, c.chosen == VMI_DL_ORIG);
		muse_toast("Downloading");
		break;
	case VMI_DL_AGAIN:  s->dl_add(&it, it.dl == -1); muse_toast("Downloading"); break;
	case VMI_DL_CANCEL: s->dl_cancel(&it); muse_toast("Download cancelled"); break;
	case VMI_DELETE:
		if (it.dl < 0) { s->dl_cancel(&it); muse_toast("Deleted"); break; }   /* only a part, or nothing */
		if (vid_confirm(a, "Delete", it.title, V.src != VSRC_LOCAL ? "Only the copy on the card is removed."
		                : vid_local_sides(&it) ? "The video, its subtitles and pictures are removed from the card."
		                                       : "The file is removed from the card.", "Delete"))
			muse_toast(s->del(&it) ? "Deleted" : "Could not delete");
		break;
	default: break;
	}
}

/* ---- Y: favorites -------------------------------------------------------- */

#define VID_FAV_HOLD_MS 500u

/* Y acts as it comes up, so that held it can mean something else, at once: 1 a
 * tap, 2 held, 0 neither. With another button, taken by the list (a row out of
 * sight), or with a menu or another list since the last look (`pass`, the
 * screen's loop, counts on), it is nothing. */
static int vid_y(const in_state *in, unsigned pass)
{
	static bool was, spent;
	static unsigned last;
	bool down = in->down[IN_Y];
	int r = 0;

	if (pass != last + 1) was = false;
	last = pass;
	if (in->pressed[IN_Y]) spent = false;
	else if (down && !was) spent = true;
	for (int b = 0; b < IN_COUNT; b++) if (b != IN_Y && in->pressed[b]) spent = true;
	if (!spent) {
		if (down && SDL_GetTicks() - in->down_since[IN_Y] >= VID_FAV_HOLD_MS) { spent = true; r = 2; }
		else if (!down && (was || in->pressed[IN_Y])) r = 1;
	}
	was = down;
	return r;
}

static void vid_fav_tap(void)
{
	const vid_item *it = &V.rows[V.cur];
	const char *src = vid_cur()->name;

	if (it->kind == VK_SEASON) { muse_toast("Y marks shows and episodes"); return; }
	if (!vmk_set(src, it, VMK_FAV, !vmk_is(src, it, VMK_FAV))) muse_toast("The card could not be written");
	/* Unmarked among the favorites, it leaves them. */
	if (vid_list_marks(V.lv[V.depth].kind) && V.tab != VT_WATCHLIST) vid_ask(false);
	else ui_redraw_now();
}

static void vid_fav_hold(void)
{
	if (V.depth || (V.tab != VT_MOVIES && V.tab != VT_SHOWS)) { muse_toast("Hold Y in Movies or TV Shows"); return; }
	V.favs = !V.favs;
	vid_tab_set(V.tab);
}

/* ---- the screen ---------------------------------------------------------- */

static void vid_screen(app *a)
{
	ui_pace pace = {0};
	gl_scroll gs = { 0 };
	static unsigned pass;
	bool first = V.lv[0].head[0] == '\0';

	vid_settings_load();
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	ui_hit_take();
	if (first) vid_tab_set(VT_CONTINUE);
	else vid_ask(false);
	while (!vid_leaving(a)) {
		gl_list L;
		int n, was = V.cur, hit, t = -1, y;
		in_state *in = &a->in;

		pass++;
		g_menu_closing = false;
		muse_screen_poll();
		vid_tick_all();
		vid_poll();
		n = V.n;
		gl_poll(a, &gs, true);
		if (in->quit_requested) { a->running = false; break; }
		if (power_check(a) == PWR_POWEROFF) { power_off(a); break; }
		vol_keys(in);
		if (in_repeat(in, IN_BRIGHTUP)) plat_brightness_nudge(+1);
		if (in_repeat(in, IN_BRIGHTDN)) plat_brightness_nudge(-1);
		if (in->pressed[IN_SWITCHER] && g_sc_hold == SC_SWITCHER) { g_go_switcher = true; break; }
		if (in->pressed[IN_SWITCHER] || in->pressed[IN_SELECT]) {
			shortcut_keys(a, NULL, NULL);
			ui_redraw_now();
			continue;
		}
		/* Nothing begun yet: the films, the first time Video opens. */
		if (first && !V.moved && V.tab == VT_CONTINUE && V.st == VS_DONE && n == 0) { vid_tab_set(VT_MOVIES); continue; }
		for (int b = 0; b < IN_COUNT; b++) if (in->pressed[b]) V.moved = true;

		if (in->pressed[IN_BACK]) {
			if (V.depth == 0) break;
			V.depth--;
			V.cur = 0;
			vid_ask(false);
			continue;
		}
		hit = ui_hit_take();
		if (hit >= GL_HIT_TAB && hit < GL_HIT_TAB + vid_tabs()) t = hit - GL_HIT_TAB;
		if (in_repeat(in, IN_L2)) t = (V.tab + vid_tabs() - 1) % vid_tabs();
		if (in_repeat(in, IN_R2)) t = (V.tab + 1) % vid_tabs();
		if (t >= 0) { V.moved = true; vid_tab_set(t); continue; }
		if (in->pressed[IN_MENU]) { vid_menu(a); ui_redraw_now(); continue; }

		if (n > 0) {
			int page;

			vid_describe(a, &L);
			page = gl_rows(&L);
			if (in_repeat(in, IN_UP))   V.cur = (V.cur + n - 1) % n;
			if (in_repeat(in, IN_DOWN)) V.cur = (V.cur + 1) % n;
			if (in_repeat(in, IN_L1) || in_repeat(in, IN_LEFT))  V.cur = gl_page_step(V.cur, n, page, -1);
			if (in_repeat(in, IN_R1) || in_repeat(in, IN_RIGHT)) V.cur = gl_page_step(V.cur, n, page, +1);
			gl_scroll_apply(&gs, L.key, &V.cur, n);
			if (V.cur != was) snprintf(V.want[V.depth], sizeof V.want[0], "%s", V.rows[V.cur].id);
			if (in->pressed[IN_ACCEPT]) {
				vid_item it = V.rows[V.cur];

				snprintf(V.want[V.depth], sizeof V.want[0], "%s", it.id);
				if (it.kind == VK_SHOW || it.kind == VK_SEASON) vid_down(&it);
				else vid_play_from(a, &it, it.at_ms, NULL);
				ui_redraw_now();
				continue;
			}
			if (in->pressed[IN_X]) { vid_item_menu(a, &V.rows[V.cur]); ui_redraw_now(); continue; }
		} else if (V.st == VS_FAILED || V.st == VS_DONE) {
			if (in->pressed[IN_ACCEPT] && !vid_cur()->ready() && V.src != VSRC_LOCAL) {
				if (vid_sign_in(a, V.src)) vid_src_set(V.src);
				ui_redraw_now();
				continue;
			}
			if (in->pressed[IN_X]) { vid_ask(true); continue; }
		}
		y = vid_y(in, pass);
		if (y == 2) { vid_fav_hold(); continue; }
		if (y == 1 && n > 0) { vid_fav_tap(); continue; }
		if (screen_draw_due(a, &pace, (Uint32)(V.tab * 7919 + V.depth * 104729 + V.cur * 31 + n * 131 + (int)V.st +
		                                      (muse_toast_now() != NULL) * 17))) {
			tick_tint(a);
			vid_draw(a, NULL);
			draw_chrome(a->r);
			plat_present(a->r);
		} else {
			SDL_Delay(IDLE_POLL_MS);
		}
	}
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
}

/* Video's card. The switcher over a video may have picked a game. */
static void vid_open(app *a)
{
	void (*was_under)(app *a, void *ctx) = g_shelf_under;
	void *was_ctx = g_shelf_under_ctx;
	sw_pick pk;

	g_shelf_under = vid_draw;
	g_shelf_under_ctx = NULL;
	vid_screen(a);
	g_shelf_under = was_under;
	g_shelf_under_ctx = was_ctx;
	vid_textures_forget();
	ui_redraw_now();
	if (g_switch_tag[0] && a->running && !want_quit) {
		bool found = sw_find(a, g_switch_tag, g_switch_file, &pk.sys, &pk.item);

		g_switch_tag[0] = '\0';
		if (found) switcher_launch(a, &pk);
	}
}
