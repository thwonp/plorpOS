/* SPDX-License-Identifier: MIT */
/* Video's downloads beyond the one item's (plorpos-b94k.33, .34). Part of
 * vid_ui.h, which includes it once. The words are vidmenu.c's. */

/* ---- Download Queue, from Video's menu ------------------------------------ */

static int vid_queue_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	static vid_item q[VMQ_MAX];
	vm_queue_ui *u = ctx;
	const vid_src *s = vid_cur();

	vm_queue_take(u, q, s->dl_queue(q, VMQ_MAX, &u->pct));
	for (int i = 0; i < u->rows; i++)
		if (u->over[i] && !u->over[i][0]) u->over[i] = s->dl_why(&u->it[i])[0] ? "failed" : "done";
	if (!s->dl_status(u->foot, sizeof u->foot)) u->foot[0] = '\0';
	return vm_queue_build(u, rows, max, heading);
}

static menu_result vid_queue_key(app *a, void *ctx, in_button key, int sel)
{
	vm_queue_ui *u = ctx;

	(void)a;
	if (key == IN_X && sel >= 0 && sel < u->rows && !u->over[sel]) {
		vid_cur()->dl_cancel(&u->it[sel]);
		u->over[sel] = "cancelled";
		muse_toast("Download cancelled");
	}
	return MENU_STAY;
}

static void vid_queue_screen(app *a)
{
	static vm_queue_ui u;                /* 48 items: off the stack */

	u.rows = 0;
	menu_run(a, &(menu_style){ .accent = VIDEO_ACCENT, .fixed_w = vid_menu_width(a), .toasts = true },
	         vid_queue_build, vid_queue_key, &u);
}

/* ---- X: a season's menu --------------------------------------------------- */

/* What a converted copy is made in, as the Converted Quality row has it. */
static const char *vid_conv_now(void) { return vm_conv(V.quality, vid_caps_device()->h); }

typedef struct { vm_season_ui u; vm_season_row ids[VMN_COUNT + 2], chosen; } vid_season_ctx;

static int vid_poll_season(void *ctx) { return vid_cur()->season_poll(ctx); }

static int vid_season_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vid_season_ctx *c = ctx;

	return vm_season_build(&c->u, rows, c->ids, VMN_COUNT + 2 < max ? VMN_COUNT + 2 : max, heading);
}

static menu_result vid_season_key(app *a, void *ctx, in_button key, int sel)
{
	vid_season_ctx *c = ctx;

	(void)a;
	if (key != IN_ACCEPT) return MENU_STAY;
	c->chosen = c->ids[sel];
	return MENU_DONE;
}

/* What is known of the season first: then nothing in the menu changes under
 * the cursor, and an episode of another show by the same name is not in it. */
static void vid_season_menu(app *a, const vid_item *it)
{
	const vid_src *s = vid_cur();
	vid_season_ctx c = { .chosen = VMN_COUNT };
	vid_season *n = &c.u.s;
	char msg[160];
	int r;

	if (!s->season_ask) return;
	s->season_ask(it);
	r = vid_wait(a, "Asking the server...", vid_poll_season, n);
	if (r < 0) vid_say(a, s->why()[0] ? s->why() : "The server did not answer");
	if (r <= 0) return;
	if (!n->todo && !n->going) {
		vid_say(a, n->n ? "The whole season is on this " VID_CARD " already." : "No episodes here.");
		return;
	}
	c.u.it = it;
	c.u.narrow = UI_PORTRAIT;
	c.u.conv = vid_conv_now();
	menu_run(a, &(menu_style){ .accent = VIDEO_ACCENT, .fixed_w = vid_menu_width(a) }, vid_season_build, vid_season_key, &c);
	if (g_menu_closing || !a->running || c.chosen == VMN_COUNT) return;
	if (c.chosen == VMN_CANCEL) {
		r = s->season_cancel();
		snprintf(msg, sizeof msg, r == 1 ? "Download cancelled" : "%d downloads cancelled", r);
		muse_toast(msg);
		return;
	}
	if (c.chosen == VMN_ORIG && n->never == n->todo) {
		vid_say(a, "The player cannot open these files. Only converted copies will work here.");
		return;
	}
	if (vm_season_ask(n, c.chosen == VMN_ORIG, msg, sizeof msg) && !vid_confirm(a, "Video", NULL, msg, "Download Anyway")) return;
	r = s->season_add(c.chosen == VMN_ORIG);
	snprintf(msg, sizeof msg, "%d episode%s added", r, r == 1 ? "" : "s");
	muse_toast(msg);
}
