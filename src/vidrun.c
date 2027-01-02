/* SPDX-License-Identifier: MIT */
#include "vidrun.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* One line a key: a line break in a value (a title from a server) would be
 * the next key. */
static void put(FILE *f, const char *key, const char *v)
{
	fprintf(f, "%s=", key);
	for (; v && *v; v++) fputc((unsigned char)*v < ' ' ? ' ' : *v, f);
	fputc('\n', f);
}

static void put_tracks(FILE *f, const char *key, const vid_track *t, int n)
{
	char v[140], lang[8];

	for (int i = 0; i < n; i++) {
		snprintf(lang, sizeof lang, "%s", t[i].lang[0] ? t[i].lang : "-");
		for (char *p = lang; *p; p++) if (*p == ' ') *p = '-';
		snprintf(v, sizeof v, "%d %s %s", t[i].on, lang, t[i].label);
		put(f, key, v);
	}
}

bool vr_write(const char *path, const vid_play *p, const vr_session *s)
{
	int fd;
	FILE *f;
	bool ok;

	if (unlink(path) != 0 && errno != ENOENT) return false;
	if ((fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)) < 0) return false;
	if (!(f = fdopen(fd, "w"))) { close(fd); unlink(path); return false; }
	put(f, "url", p->url);
	put(f, "proxy", p->proxy);
	put(f, "title", s->title);
	put(f, "subtitle", s->subtitle);
	fprintf(f, "start_ms=%ld\ndur_ms=%ld\nconverted=%d\nhas_next=%d\n", p->start_ms, p->dur_ms, p->converted, s->has_next);
	put(f, "sub", p->sub);
	fprintf(f, "sub_on=%d\n", p->sub_on);
	put(f, "sink", s->sink);
	put(f, "ca", s->ca);
	put(f, "alang", s->alang);
	put(f, "slang", s->slang);
	fprintf(f, "turn=%d\nabswap=%d\n", s->turn, s->abswap);
	put(f, "status", s->status);
	fprintf(f, "paused=%d\nsecond=%d\nhw=%d\n", s->paused, s->second, s->hw);
#if defined(PLATFORM_ANDROID)
	fprintf(f, "soft=%d\n", s->soft);
#endif
	put(f, "notice", s->notice);
	put(f, "next", s->next);
	put_tracks(f, "atrack", s->auds, s->naud);
	put_tracks(f, "strack", s->subs, s->nsub);
	ok = !ferror(f);
	if (fclose(f) != 0) ok = false;
	if (!ok) unlink(path);
	return ok;
}

bool vr_read(const char *path, vr_status *out)
{
	static const struct { const char *w; vr_state s; } W[] = {
		{ "loading", VPL_LOADING }, { "playing", VPL_PLAYING }, { "paused", VPL_PAUSED },
		{ "ended", VPL_ENDED }, { "failed", VPL_FAILED },
	};
	static const char *const E[] = { [VRE_TOP] = "top", [VRE_BOTTOM] = "bottom", [VRE_RIGHT] = "right" };
	char l[512];
	vr_status st = { 0 };
	FILE *f = fopen(path, "re");

	if (!f) return false;
	while (fgets(l, sizeof l, f)) {
		char *v = strchr(l, '=');

		l[strcspn(l, "\r\n")] = '\0';
		if (!v) continue;
		*v++ = '\0';
		if (!strcmp(l, "state")) {
			for (size_t i = 0; i < sizeof W / sizeof *W; i++) if (!strcmp(v, W[i].w)) st.state = W[i].s;
		} else if (!strcmp(l, "at_ms"))  st.at_ms = atol(v);
		else if (!strcmp(l, "len_ms"))   st.len_ms = atol(v);
		else if (!strcmp(l, "next"))     st.next = atoi(v) != 0;
		else if (!strcmp(l, "gone"))     st.gone = atoi(v) != 0;
		else if (!strcmp(l, "turn"))     st.turn = atoi(v);
		else if (!strcmp(l, "aud"))      st.aud = atoi(v);
		else if (!strcmp(l, "sub"))      st.sub = atoi(v);
		else if (!strcmp(l, "swap"))     st.swap = atoi(v) != 0;
		else if (!strcmp(l, "idle_ms"))  st.idle_ms = atol(v);
		else if (!strcmp(l, "touches"))  st.touches = atoi(v);
		else if (!strcmp(l, "edges"))    st.edges = atoi(v);
		else if (!strcmp(l, "fast"))     st.fast = atoi(v) != 0;
		else if (!strcmp(l, "paused"))   st.paused = atoi(v) != 0;
		else if (!strcmp(l, "edge")) {
			for (int i = VRE_TOP; i <= VRE_RIGHT; i++) if (!strcmp(v, E[i])) st.edge = (vr_edge)i;
		}
		else if (!strcmp(l, "why"))      snprintf(st.why, sizeof st.why, "%.159s", v);
		else if (!strcmp(l, "alang"))    snprintf(st.alang, sizeof st.alang, "%.31s", v);
		else if (!strcmp(l, "slang"))    snprintf(st.slang, sizeof st.slang, "%.31s", v);
	}
	fclose(f);
	if (st.state == VPL_NONE) return false;
	if (st.at_ms < 0) st.at_ms = 0;
	if (st.len_ms < 0) st.len_ms = 0;
	if (st.turn < 0 || st.turn > 2) st.turn = 0;
	*out = st;
	return true;
}

bool vr_done(const vr_status *st, long len_ms)
{
	long len = st->len_ms > 0 ? st->len_ms : len_ms;

	if (st->state == VPL_FAILED) return false;
	if (len > 0) return st->at_ms > len - len / 10;
	return st->state == VPL_ENDED;
}
