/* SPDX-License-Identifier: MIT */
#if !defined(PLATFORM_MIYOO)
#include "vidplay.h"
#include "video/session.h"

#include <stdio.h>
#include <string.h>

static const char NO_CHANGE[] = "The change did not work";

/* ---- tracks --------------------------------------------------------------- */

static int tracks_of(int (*list)(const vid_track **out), vid_track *t, int max)
{
	const vid_track *l = NULL;
	int n = list ? list(&l) : 0;

	if (n > max) n = max;
	if (n > 0) memcpy(t, l, (size_t)n * sizeof *t);
	return n > 0 ? n : 0;
}

/* The ones it plays with. */
static vpl_want want_on(const vid_on *o)
{
	vpl_want w = { 0 };

	for (int i = 0; i < o->naud; i++) if (o->aud[i].on) { w.has_aud = true; w.aud = o->aud[i]; }
	for (int i = 0; i < o->nsub; i++) if (o->sub[i].on) { w.has_sub = true; w.sub = o->sub[i]; }
	return w;
}

/* The player's choice of them into `want`; its name for the wait, NULL without one. */
static const char *want_take(vid_on *o)
{
	vpl_want *w = &o->want;
	bool aud = o->st.aud > 0 && o->st.aud <= o->naud, sub = o->st.sub > 0 && o->st.sub <= o->nsub;

	if (aud) { w->has_aud = true; w->aud = o->aud[o->st.aud - 1]; }
	if (sub) { w->has_sub = true; w->sub = o->sub[o->st.sub - 1]; }
	return aud && sub ? "Changing audio and subtitles..." : aud ? "Changing audio..." : sub ? "Changing subtitles..." : NULL;
}

/* For another episode: by name and language, as the ids are this one's. One
 * asked for before the play by its id alone was for this one only. */
static void want_next(vpl_want *w)
{
	w->aud.id[0] = w->sub.id[0] = '\0';
	w->has_aud &= w->aud.label[0] || w->aud.lang[0];
	w->has_sub &= w->sub.label[0] || w->sub.lang[0];
}

static void lang_keep(const vid_on *o, bool subs, const char *now)
{
	char *val = subs ? o->l->slang : o->l->alang;

	if (!strcmp(val, now)) return;
	snprintf(val, VPL_LANG, "%s", now);
	o->l->keep(subs);
}

/* What was chosen in a conversion is the language for originals too. */
static void want_keep(const vid_on *o)
{
	const vpl_want *w = &o->want, *was = &o->was;

	if (w->has_sub && w->sub.lang[0] && strcmp(w->sub.lang, was->sub.lang)) lang_keep(o, true, w->sub.lang);
	if (w->has_aud && w->aud.lang[0] && strcmp(w->aud.lang, was->aud.lang)) lang_keep(o, false, w->aud.lang);
}

/* And the other way round: `now`, chosen in an original, for a conversion after it. */
static void want_lang(bool *has, vid_track *t, const char *was, const char *now)
{
	if (!now[0] || !strcmp(was, now)) return;
	*has = true;
	memset(t, 0, sizeof *t);
	snprintf(t->lang, sizeof t->lang, "%.7s", now);
}

/* ---- the steps ------------------------------------------------------------ */

void vpl_begin(vid_on *o, const vid_src *s, bool local, const vpl_langs *l, const vid_item *it, long start_ms, const char *sub)
{
	memset(o, 0, sizeof *o);
	o->s = s;
	o->local = local;
	o->l = l;
	o->it = *it;
	o->start_ms = start_ms;
	o->want.has_sub = sub != NULL;
	o->was = o->want;
	if (sub) snprintf(o->want.sub.id, sizeof o->want.sub.id, "%s", sub);
}

void vpl_ask(vid_on *o)
{
	const vpl_want *w = o->back ? &o->old : &o->want;

	o->also = NULL;
	memset(&o->p, 0, sizeof o->p);
	memset(&o->st, 0, sizeof o->st);
	o->any = o->quit = o->shown = o->hw = false;
	o->told = VPL_NONE;
	o->told_at = 0;
	o->back = false;
	o->say = NULL;
	if (o->same) o->it.at_ms = -1;       /* from start_ms, not where the server has it */
	if (o->s->play_as) o->s->play_as(&o->it, o->start_ms, w->has_aud ? &w->aud : NULL, w->has_sub ? &w->sub : NULL);
	else o->s->play_ask(&o->it, o->start_ms, NULL);
}

vpl_step vpl_answer(vid_on *o, int r)
{
	if (r <= 0) {
		o->s->play_cancel();
		if (r < 0 && o->change) {
			o->want = o->was;
			o->back = true;
			o->change = NULL;
			o->notice = NO_CHANGE;
			return VPL_AGAIN;
		}
		if (r < 0) o->say = o->s->why()[0] ? o->s->why() : "The video could not be opened";
		return VPL_OVER;
	}
	if (o->p.refused) {                  /* it has the server's own tracks: the old ones */
		if (!o->change) memset(&o->was, 0, sizeof o->was);
		o->want = o->was;
		o->change = NULL;
		o->notice = NO_CHANGE;
	}
	return VPL_GO;
}

void vpl_ready(vid_on *o)
{
	if (o->local) o->also = vid_server_of(o->p.url, &o->also_it);
	if (o->also && !o->s->beside) o->also = o->also->beside;      /* a play beside has one there too */
	o->naud = o->p.converted ? tracks_of(o->s->auds, o->aud, VID_AUDS) : 0;
	o->nsub = o->p.converted ? tracks_of(o->s->subs, o->sub, VID_SUBS) : 0;
	/* It came down meanwhile: the file's own tracks, by the language picked. */
	if (o->change && !o->p.converted) want_keep(o);
	snprintf(o->alang, sizeof o->alang, "%s", o->l->alang);
	snprintf(o->slang, sizeof o->slang, "%s", o->l->slang);
}

void vpl_report(vid_on *o, const char *status, unsigned now)
{
	bool paused;
	long len;

	if (vr_read(status, &o->st)) o->any = true;
	paused = o->st.state == VPL_PAUSED;
	if (o->st.state != VPL_PLAYING && !paused) return;
	o->shown = true;
	if (o->st.state == o->told && now - o->told_at < 1000) return;
	o->told = o->st.state;
	o->told_at = now;
	len = o->st.len_ms > 0 ? o->st.len_ms : o->p.dur_ms;
	o->s->report(&o->it, &o->p, paused, o->st.at_ms, len);
	if (o->also) o->also->report(&o->also_it, &o->p, paused, o->st.at_ms, len);
}

void vpl_ended(vid_on *o)
{
	const vr_status *st = &o->st;

	o->notice = NULL;
	o->len = st->len_ms > 0 ? st->len_ms : o->p.dur_ms > 0 ? o->p.dur_ms : o->it.dur_ms;
	o->at = st->at_ms;
	/* Failed before a picture: the place it was opened at, not the start.
	 * One killed while it loaded has said its place, in mid-film too. */
	if (!o->any || (st->state == VPL_FAILED && o->at <= 0 && !st->gone)) o->at = o->p.start_ms;
	o->done = o->any && vr_done(st, o->len);
	/* To go on with other tracks, or back to the old ones from new ones that
	 * never came: the place is told, and it is not seen to its end yet. */
	o->p.goes_on = !o->quit && (st->swap || (o->change && st->state == VPL_FAILED && !o->shown));
	o->s->stopped(&o->it, &o->p, o->at, o->len, o->done && !o->p.goes_on);
	if (o->also) o->also->stopped(&o->also_it, &o->p, o->at, o->len, o->done && !o->p.goes_on);
	memset(o->p.url, 0, sizeof o->p.url);
	/* Compared with what it was started with, not the setting: beside a play on
	 * the other screen that may have been changed meanwhile (plorpos-b94k.51). */
	if (o->any && st->state != VPL_FAILED && st->state != VPL_LOADING) {
		if (!o->p.converted) {
			want_lang(&o->want.has_sub, &o->want.sub, o->slang, st->slang);
			want_lang(&o->want.has_aud, &o->want.aud, o->alang, st->alang);
		}
		if (strcmp(o->slang, st->slang)) lang_keep(o, true, st->slang);
		if (strcmp(o->alang, st->alang)) lang_keep(o, false, st->alang);
		if (o->change) want_keep(o);
		/* Left with a pick not yet taken (B at once, or Quit): its language. */
		if (!st->swap && (st->aud || st->sub)) {
			o->was = o->want;
			want_take(o);
			want_keep(o);
		}
	}
}

vpl_step vpl_result(vid_on *o, int rc, bool autonext, unsigned now)
{
	const vr_status *st = &o->st;

	if (rc == -2) { o->say = "The video could not be started"; return VPL_OVER; }
#if defined(PLATFORM_ANDROID)
	if (rc == VP_X_HUNG && !o->quit && !o->soft) {       /* on from its place, on the CPU */
		o->was = o->want;
		o->change = NULL;
		o->notice = "Hardware decoding failed: it may stutter now";
		o->start_ms = o->len > 6000 && o->at > o->len - 6000 ? o->len - 6000 : o->at;     /* later, the player starts over */
		o->paused = st->state == VPL_PAUSED;
		o->same = o->soft = true;
		return VPL_AGAIN;
	}
#endif
	/* The new tracks never came to a picture: the old ones, from the same place. */
	if (o->change && st->state == VPL_FAILED && !o->shown && !o->quit) {
		/* Dropped by the server before a picture, as in a long sleep: the
		 * same tracks once more. */
		if (st->gone && (!o->again || now - o->again > 15000)) {
			o->start_ms = o->at;
			o->again = now | 1;
			o->same = true;
			return VPL_AGAIN;
		}
		o->want = o->was;
		o->back = true;
		o->change = NULL;
		o->notice = NO_CHANGE;
		o->start_ms = o->at;
		o->same = true;
		return VPL_AGAIN;
	}
	/* It went down in the video engine, or was left hanging there: the same
	 * video from its place, which the engine is not given again (vid_hw_done). */
	if (o->hw && !o->quit && (rc == -1 || rc == VP_X_HUNG)) {
		fprintf(stderr, "video: on in software\n");
		o->was = o->want;
		o->change = NULL;
		o->notice = "Hardware decoding failed: it may stutter now";
		o->start_ms = o->len > 6000 && o->at > o->len - 6000 ? o->len - 6000 : o->at;     /* later, the player starts over */
		o->paused = st->state == VPL_PAUSED;
		o->same = true;
		return VPL_AGAIN;
	}
	if (rc == VP_X_HUNG_LEFT) return VPL_OVER;
	o->was = o->want;
	o->change = o->quit ? NULL : want_take(o);
	if (o->change) o->old = want_on(o);
	if (o->change && st->swap) {
		/* In its last 5 s the player would start over: a conversion is
		 * opened 3 s before what is asked for. */
		o->start_ms = o->len > 6000 && o->at > o->len - 3000 ? o->len - 3000 : o->at;
		o->paused = st->state == VPL_PAUSED;
		o->same = true;
		return VPL_AGAIN;
	}
	/* The conversion went stale or the server dropped it, as in a sleep: a
	 * new one from the same place, unless the last did not last either. */
	if (st->gone && o->p.converted && !o->quit && (!o->again || now - o->again > 15000)) {
		fprintf(stderr, "video: asking for a new conversion\n");
		o->start_ms = o->at;
		o->again = now | 1;
		o->same = true;
		o->paused = st->paused;
		return VPL_AGAIN;
	}
	if (st->state == VPL_FAILED) {
		o->say = st->why[0] ? st->why : "The video could not be played";
		return VPL_OVER;
	}
	if (rc != 0 && !o->quit) {
		fprintf(stderr, "video: the player ended with %d\n", rc);
		o->say = "The player stopped unexpectedly";
		return VPL_OVER;
	}
	if (o->any && st->state == VPL_ENDED && !o->done) {
		o->say = "This video stops before its end. The file may be incomplete.";
		return VPL_OVER;
	}
	if (o->quit || o->it.kind != VK_EPISODE) return VPL_OVER;
	return st->next || (st->state == VPL_ENDED && autonext) ? VPL_NEXT : VPL_OVER;
}

void vpl_next(vid_on *o, const vid_item *it)
{
	o->it = *it;
	o->start_ms = it->at_ms;
	o->again = 0;
	o->same = o->paused = false;
#if defined(PLATFORM_ANDROID)
	o->soft = false;
#endif
	if (o->change) want_keep(o);
	o->change = NULL;
	want_next(&o->want);
}

/* ---- the play beside everything else ------------------------------------- */

#define TICK_MS 90u
#define NEXT_MS 500u                 /* a play that is ready waits this long to know the one after it */

static struct {
	const vpb_ops *ops;
	vpb_state is;
	bool busy;                       /* a call of ours is running: its muse_poll is not a tick */
	unsigned at;
	const vid_src *s;                /* the source itself: next_ask is not among beside's calls */
	bool ready;                      /* asked for, and there */
	unsigned ready_at;
	bool held;                       /* nothing plays by itself (vpb_hold)... */
	int touches;                     /* ...until a finger plays it: st.touches as it came */
	bool after;                      /* the episode that follows, not one picked */
	bool asker, sure;                /* somebody is there to be asked about p.heavy; and said yes */
	int has;                         /* next: 0 waiting for it, 1 there, -1 none */
	vid_item next;
	vid_on o;
} B;
static bool g_yields;                /* to Muse, which was asked for after it */

static void vpb_off(void)
{
	B.is = VPB_OFF;
	if (B.o.say) B.ops->say(B.o.say);
}

static void vpb_ask(void)
{
	B.is = VPB_ASKED;
	B.ready = false;
	B.touches = 0;                   /* a new player counts anew */
	if (B.held) B.o.paused = true;
	if (!B.o.same) {
		B.has = B.s->next_ask && B.o.it.kind == VK_EPISODE && B.ops->autonext() ? 0 : -1;
		if (!B.has) B.s->next_ask(&B.o.it);
	}
	vpl_ask(&B.o);
}

/* A swipe in from an edge, and a tap that pauses, are fingers too: the hold goes
 * with one that has it play, or try to (plorpos-b94k.57). */
static void vpb_touched(void)
{
	bool plays = B.o.st.state == VPL_PLAYING || (B.o.st.state == VPL_FAILED && !B.o.st.paused);

	if (B.o.st.touches != B.touches && plays) B.held = false;
}

static void vpb_over(int rc, unsigned now)
{
	if (vr_read(B.ops->status, &B.o.st)) B.o.any = true;
	vpb_touched();
	vpl_ended(&B.o);
	/* Never by itself: the player has offered the next one, and says so. */
	switch (vpl_result(&B.o, rc, false, now)) {
	case VPL_AGAIN: vpb_ask(); return;
	case VPL_NEXT:
		if (B.held || B.has != 1 || !B.ops->autonext()) break;
		vpl_next(&B.o, &B.next);
		B.after = true;
		vpb_ask();
		return;
	default: break;
	}
	vpb_off();
}

static void vpb_answered(int r, unsigned now)
{
	switch (vpl_answer(&B.o, r)) {
	case VPL_AGAIN: vpb_ask(); return;
	case VPL_GO:    break;
	default:        vpb_off(); return;
	}
	vpl_ready(&B.o);
	if (!B.o.paused) g_yields = false;
	B.is = VPB_ON;
	if (!B.ops->start(&B.o)) vpb_over(-2, now);
}

void vpb_play(const vpb_ops *ops, const vid_src *s, bool local, const vpl_langs *l, const vid_item *it, long start_ms,
              const char *sub, unsigned now)
{
	if (B.busy) return;
	vpb_stop();
	B.ops = ops;
	B.s = s;
	B.at = now;
	B.held = g_yields = B.asker = B.sure = B.after = false;
	vpl_begin(&B.o, s->beside, local, l, it, start_ms, sub);
	vpb_ask();
}

void vpb_tick(unsigned now)
{
	int r;

	if (B.is == VPB_OFF || B.busy || now - B.at < TICK_MS) return;
	B.busy = true;
	B.at = now;
	if (B.is == VPB_ASKED) {
		if (!B.ready && (r = B.o.s->play_poll(&B.o.p)) != 0) {
			if (r < 0) vpb_answered(r, now);
			else { B.ready = true; B.ready_at = now; }
		}
		if (vpb_doubt()) {
			if (!B.asker) {
				B.o.s->play_cancel();
				/* One picked, its lists closed before this was known. */
				B.o.say = B.after ? "Not started by itself: over 720p, it may stutter"
				                  : "Over 720p, may stutter: open it again to play";
				vpb_off();
			}
		} else if (B.is == VPB_ASKED && B.ready) {
			if (!B.has) B.has = B.s->next_poll(&B.next);
			if (B.has || now - B.ready_at >= NEXT_MS) vpb_answered(1, now);
		}
	} else if (B.ops->over(&r)) vpb_over(r, now);
	else { vpl_report(&B.o, B.ops->status, now); vpb_touched(); }
	B.busy = false;
}

bool vpb_doubt(void) { return B.is == VPB_ASKED && B.ready && B.o.p.heavy && !B.sure; }
void vpb_asker(bool on) { B.asker = on; }
void vpb_sure(void)
{
	B.sure = true;
	B.held = B.o.paused = g_yields = false;      /* what came while it was asked is older */
}

void vpb_hold(void)
{
	if (B.is == VPB_OFF) return;
	B.held = true;
	B.touches = B.o.st.touches;
	if (B.is == VPB_ASKED) B.o.paused = true;
}

bool vpb_muse(bool asked, bool playing)
{
	static bool asked_was, vid_was;
	bool vid = B.is == VPB_ON && B.o.st.state == VPL_PLAYING;

	if (asked && !asked_was) { g_yields = true; vpb_hold(); }
	if (vid && !vid_was) g_yields = false;
	asked_was = asked;
	vid_was = vid;
	return playing && vid && !g_yields;
}

bool vpb_yields(void) { return g_yields; }

long vpb_stop(void)
{
	long at = -1;

	if (B.is == VPB_OFF || B.busy) return at;
	B.busy = true;
	if (B.is == VPB_ASKED) {
		B.o.s->play_cancel();
		if (B.o.same) at = B.o.start_ms;       /* it was on, and is to go on there */
	} else {
		B.ops->stop();
		if (vr_read(B.ops->status, &B.o.st)) B.o.any = true;
		B.o.quit = true;
		vpl_ended(&B.o);
		at = B.o.at;
	}
	B.is = VPB_OFF;
	B.busy = false;
	return at;
}

bool vpb_has(const vid_src *s, const vid_item *it)
{
	return B.is != VPB_OFF && !strcmp(B.o.s->name, s->name) && B.o.it.srv == it->srv && !strcmp(B.o.it.id, it->id);
}

void vpb_take(vid_item *it, long *start_ms)
{
	long at = vpb_stop();

	if (at < 0) return;
	*start_ms = B.o.st.state == VPL_ENDED ? 0 : at;
	it->at_ms = -1;
}

vpb_state vpb_is(void) { return B.is; }
const vid_item *vpb_next(void) { return B.has == 1 ? &B.next : NULL; }
const vid_on *vpb_on(void) { return B.is == VPB_OFF ? NULL : &B.o; }

#endif
