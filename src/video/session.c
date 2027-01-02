/* SPDX-License-Identifier: MIT */
/* The session and status files (session.h), and the player's small decisions
 * that can be tested without a picture. */
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "player.h"

static void copy(char *out, size_t n, const char *v)
{
	snprintf(out, n, "%s", v);
}

static void track_read(vp_track *t, int max, int *n, const char *v)
{
	char lang[8];
	int on, at = 0;

	if (*n >= max || sscanf(v, "%d %7s %n", &on, lang, &at) < 2 || !at) return;
	t[*n].on = on != 0;
	copy(t[*n].lang, sizeof t->lang, strcmp(lang, "-") ? lang : "");
	copy(t[(*n)++].name, sizeof t->name, v + at);
}

bool vp_session_read(const char *path, vp_session *s)
{
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;
	bool long_url = false;
	FILE *f = fopen(path, "re");

	memset(s, 0, sizeof *s);
	unlink(path);
	if (!f) return false;
	while ((len = getline(&line, &cap, f)) > 0) {
		char *v = strchr(line, '=');

		while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
		if (!v) continue;
		*v++ = '\0';
		if (!strcmp(line, "url")) {
			long_url = strlen(v) >= sizeof s->url;
			copy(s->url, sizeof s->url, v);
		}
		else if (!strcmp(line, "proxy")) copy(s->proxy, sizeof s->proxy, v);
		else if (!strcmp(line, "title")) copy(s->title, sizeof s->title, v);
		else if (!strcmp(line, "subtitle")) copy(s->subtitle, sizeof s->subtitle, v);
		else if (!strcmp(line, "sink")) copy(s->sink, sizeof s->sink, v);
		else if (!strcmp(line, "ca")) copy(s->ca, sizeof s->ca, v);
		else if (!strcmp(line, "alang")) copy(s->alang, sizeof s->alang, v);
		else if (!strcmp(line, "slang")) copy(s->slang, sizeof s->slang, v);
		else if (!strcmp(line, "status")) copy(s->status, sizeof s->status, v);
		else if (!strcmp(line, "start_ms")) s->start_ms = atol(v);
		else if (!strcmp(line, "dur_ms")) s->dur_ms = atol(v);
		else if (!strcmp(line, "turn")) s->turn = atoi(v);
		else if (!strcmp(line, "abswap")) s->abswap = atoi(v) != 0;
		else if (!strcmp(line, "converted")) s->converted = atoi(v) != 0;
		else if (!strcmp(line, "sub")) copy(s->sub, sizeof s->sub, v);
		else if (!strcmp(line, "sub_on")) s->sub_on = atoi(v) != 0;
		else if (!strcmp(line, "atrack")) track_read(s->atrack, VP_ATRACKS, &s->natrack, v);
		else if (!strcmp(line, "strack")) track_read(s->strack, VP_STRACKS, &s->nstrack, v);
		else if (!strcmp(line, "paused")) s->paused = atoi(v) != 0;
		else if (!strcmp(line, "second")) s->second = atoi(v) != 0;
#ifdef PLATFORM_ANDROID
		else if (!strcmp(line, "soft")) s->soft = atoi(v) != 0;
#endif
		else if (!strcmp(line, "hw")) s->hw = atoi(v) != 0;
		else if (!strcmp(line, "notice")) copy(s->notice, sizeof s->notice, v);
		else if (!strcmp(line, "next")) copy(s->next, sizeof s->next, v);
		else if (!strcmp(line, "has_next")) s->has_next = atoi(v) != 0;
	}
	if (line) explicit_bzero(line, cap);
	free(line);
	fclose(f);
	if (s->start_ms < 0) s->start_ms = 0;
	if (s->dur_ms < 0) s->dur_ms = 0;
	if (s->turn < 0 || s->turn >= VP_TURNS) s->turn = VP_UPRIGHT;
	return s->url[0] && !long_url;
}

bool vp_status_write(const char *path, const vp_status *s)
{
	static const char *const names[] = { "loading", "playing", "paused", "ended", "failed" };
	const char *edge = s->edge == VP_T_TOP ? "top" : s->edge == VP_T_BOTTOM ? "bottom" : s->edge == VP_T_RIGHT_EDGE ? "right" : "";
	char tmp[300];
	FILE *f;
	int fd;

	if (!path[0]) return false;
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)) < 0) return false;
	if (!(f = fdopen(fd, "w"))) { close(fd); return false; }
	fprintf(f, "state=%s\nat_ms=%ld\nlen_ms=%ld\nwhy=%s\nnext=%d\nalang=%s\nslang=%s\ngone=%d\nturn=%d\nidle_ms=%ld\naud=%d\nsub=%d\nswap=%d\ntouches=%d\nedges=%d\nedge=%s\nfast=%d\npaused=%d\n",
	        names[s->state], s->at_ms, s->len_ms, s->why ? s->why : "", s->next,
	        s->alang, s->slang, s->gone, s->turn, s->idle_ms,
	        s->aud, s->sub, s->swap, s->touches, s->edges, edge, s->fast, s->paused);
	if (fclose(f) != 0) return false;
	return rename(tmp, path) == 0;
}

in_button vp_turned(in_button b, vp_turn t)
{
	static const in_button at[] = { IN_UP, IN_RIGHT, IN_DOWN, IN_LEFT };   /* clockwise */

	for (int i = 0; t != VP_UPRIGHT && i < 4; i++)
		if (at[i] == b) return at[(i + (t == VP_LEFT ? 1 : 3)) % 4];
	return b;
}

int vp_sub_pos(int h, int below)
{
	/* Two lines and mpv's margin under them, in hundredths of the height, at
	 * sub-font-size 46 of 720 and the sub-scale of an upright panel. */
	int pos = h > 0 && below > 0 ? 100 - below * 100 / h + 15 : 100;

	return pos > 100 ? 100 : pos;
}

bool vp_remote(const char *url)
{
	return url[0] != '/' && strstr(url, "://") != NULL;
}

static bool has(const char *text, const char *what)
{
	return strcasestr(text, what) != NULL;
}

vp_err vp_err_from_log(const char *t)
{
	if (has(t, "HTTP error 401") || has(t, "HTTP error 403")) return VP_E_REFUSED;
	if (has(t, "HTTP error 404") || has(t, "HTTP error 410")) return VP_E_GONE;
	if (has(t, "certificate") || has(t, "x509")) return VP_E_CERT;
	if (has(t, "HTTP error") || has(t, "resolve") || has(t, "Connection") ||
	    has(t, "timed out") || has(t, "unreachable") || has(t, "No route") ||
	    has(t, "handshake")) return VP_E_OPEN;
	return VP_E_NONE;
}

const char *vp_err_text(vp_err e)
{
	switch (e) {
	case VP_E_LOST:    return "The connection to the server was lost.";
	case VP_E_GONE:    return "The server no longer has this video.";
	case VP_E_REFUSED: return "The server refused to play this video.";
	case VP_E_CERT:    return "The server's certificate was not accepted.";
	case VP_E_FORMAT:  return "This video can't be played.";
#ifdef PLATFORM_ANDROID
	case VP_E_FILE:    return "The file isn't on the device.";
#else
	case VP_E_FILE:    return "The file isn't on the card.";
#endif
	case VP_E_NONE:
	case VP_E_OPEN:    break;
	}
	return "The server didn't answer.";
}

long vp_seek_step(int n)
{
	return n < 6 ? 10000 : n < 16 ? 30000 : 60000;
}

#define END_ROOM_MS 5000

long vp_seek_clamp(long from, long by, long len)
{
	long to = from + by;

	if (len > 0 && by > 0 && to > len - END_ROOM_MS) {
		to = len - END_ROOM_MS;
		if (to < from) to = from;
	}
	return to < 0 ? 0 : to;
}

bool vp_cut_short(long at, long len)
{
	/* A server's playlist runs a few seconds past its last frame. */
	return len > 0 && at < len - 20000 && at < len / 100 * 98;
}

/* The launcher's own bands and distance (platform_gkd.c, edge_watch). */
#define EDGE_IN_PX 60

void vp_finger_down(vp_finger *f, float x, float y, int w, int h)
{
	*f = (vp_finger){ .down = true, .x = x, .y = y };
	f->edge = y < GESTURE_BAND_PX ? VP_T_TOP : y > h - GESTURE_BAND_PX ? VP_T_BOTTOM :
	          x > w - GESTURE_BAND_PX ? VP_T_RIGHT_EDGE : VP_T_NONE;
}

vp_touch vp_finger_move(vp_finger *f, float x, float y)
{
	float in = f->edge == VP_T_TOP ? y - f->y : f->edge == VP_T_BOTTOM ? f->y - y : f->x - x;

	if (!f->down || f->fired || !f->edge || in < EDGE_IN_PX) return VP_T_NONE;
	f->fired = true;
	return f->edge;
}

vp_touch vp_finger_up(vp_finger *f, float x, float y, int w, int h)
{
	vp_touch t = vp_finger_move(f, x, y);
	float dx = x - f->x, dy = y - f->y, still = w / 20.0f;

	if (!f->down || f->fired) { f->down = false; return t; }
	f->down = false;
	if (dx * dx + dy * dy < still * still) return VP_T_TAP;      /* near an edge too */
	if (f->edge) return VP_T_NONE;
	if (dx * dx > dy * dy) return dx > w * .15f ? VP_T_RIGHT : dx < w * -.15f ? VP_T_LEFT : VP_T_NONE;
	return dy > h * .3f ? VP_T_LEAVE : VP_T_NONE;
}

void vp_time(char *out, size_t n, long ms)
{
	long s = ms < 0 ? 0 : ms / 1000;

	if (s >= 3600) snprintf(out, n, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
	else snprintf(out, n, "%ld:%02ld", s / 60, s % 60);
}

/* The two- and three-letter codes files and servers use, and the name. */
static const struct { const char *code, *name; } langs[] = {
	{ "en eng", "English" }, { "ja jpn jp", "Japanese" }, { "es spa", "Spanish" },
	{ "fr fre fra", "French" }, { "de ger deu", "German" }, { "it ita", "Italian" },
	{ "pt por pob", "Portuguese" }, { "nl dut nld", "Dutch" }, { "ru rus", "Russian" },
	{ "zh chi zho cmn yue", "Chinese" }, { "ko kor", "Korean" }, { "pl pol", "Polish" },
	{ "sv swe", "Swedish" }, { "da dan", "Danish" }, { "no nor nob nb nn nno", "Norwegian" },
	{ "fi fin", "Finnish" }, { "cs cze ces", "Czech" }, { "sk slo slk", "Slovak" },
	{ "hu hun", "Hungarian" }, { "ro rum ron", "Romanian" }, { "el gre ell", "Greek" },
	{ "tr tur", "Turkish" }, { "ar ara", "Arabic" }, { "he heb iw", "Hebrew" },
	{ "hi hin", "Hindi" }, { "th tha", "Thai" }, { "vi vie", "Vietnamese" },
	{ "id ind", "Indonesian" }, { "uk ukr", "Ukrainian" }, { "bg bul", "Bulgarian" },
	{ "hr hrv", "Croatian" }, { "sr srp", "Serbian" }, { "ca cat", "Catalan" },
};

static int lang_row(const char *code)
{
	char want[8];
	size_t n = 0;

	/* "en-GB", "pt_BR": the part before the country. */
	while (code[n] && code[n] != '-' && code[n] != '_' && n < sizeof want - 1) {
		want[n] = (char)tolower((unsigned char)code[n]);
		n++;
	}
	want[n] = '\0';
	if (n < 2 || n > 3) return -1;
	for (size_t i = 0; i < sizeof langs / sizeof langs[0]; i++)
		for (const char *p = langs[i].code; p; p = strchr(p, ' ')) {
			if (*p == ' ') p++;
			if (!strncmp(p, want, n) && (p[n] == ' ' || !p[n])) return (int)i;
		}
	return -1;
}

const char *vp_lang_name(const char *code)
{
	int i = code ? lang_row(code) : -1;

	return i < 0 ? NULL : langs[i].name;
}

bool vp_same_lang(const char *a, const char *b)
{
	int i = lang_row(a);

	return !strcasecmp(a, b) || (i >= 0 && i == lang_row(b));
}
