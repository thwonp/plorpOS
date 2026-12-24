/* SPDX-License-Identifier: MIT */
/* Video's downloads beyond the one item's (plorpos-b94k.33, .34). Part of
 * vid_ui.h, which includes it once. The words are vidmenu.c's. */

/* ---- Download Queue, from Video's menu ------------------------------------ */

static int vid_queue_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vm_queue_ui *u = ctx;
	const vid_src *s = vid_cur();

	u->n = s->dl_queue(u->it, VMQ_MAX, &u->pct);
	if (!s->dl_status(u->foot, sizeof u->foot)) u->foot[0] = '\0';
	return vm_queue_build(u, rows, max, heading);
}

static menu_result vid_queue_key(app *a, void *ctx, in_button key, int sel)
{
	vm_queue_ui *u = ctx;

	(void)a;
	if (key == IN_X && sel >= 0 && sel < u->n && sel < VMQ_MAX) {
		vid_cur()->dl_cancel(&u->it[sel]);
		muse_toast("Download cancelled");
	}
	return MENU_STAY;
}

static void vid_queue_screen(app *a)
{
	static vm_queue_ui u;                /* 48 items: off the stack */

	menu_run(a, &(menu_style){ .accent = VIDEO_ACCENT, .fixed_w = vid_menu_width(a), .toasts = true },
	         vid_queue_build, vid_queue_key, &u);
}
