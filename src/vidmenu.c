/* SPDX-License-Identifier: MIT */
#include "vidmenu.h"

#include "abswap.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

void vm_time(long ms, char *out, size_t n)
{
	long s = (ms + 500) / 1000, m = (s + 30) / 60;

	if (s < 60)      snprintf(out, n, "%ld s", s);
	else if (m < 60) snprintf(out, n, "%ld min", m);
	else if (m % 60) snprintf(out, n, "%ld h %ld min", m / 60, m % 60);
	else             snprintf(out, n, "%ld h", m / 60);
}

static void number(const vid_item *it, char *out, size_t n)
{
	if (it->season > 0 && it->episode > 0) snprintf(out, n, "S%d E%d", it->season, it->episode);
	else if (it->episode > 0)              snprintf(out, n, "Episode %d", it->episode);
	else if (it->season > 0)               snprintf(out, n, "Season %d", it->season);
	else                                   out[0] = '\0';
}

void vm_episode(const vid_item *it, char *out, size_t n)
{
	char num[32];

	out[0] = '\0';
	if (it->kind != VK_EPISODE) return;
	number(it, num, sizeof num);
	/* "Episode 5" named "Episode 5" is said once. */
	if (num[0] && strcmp(num, it->title)) snprintf(out, n, "%s - %s", num, it->title);
	else snprintf(out, n, "%s", it->title);
}

void vm_row(const vid_item *it, vid_list_kind k, char *title, size_t nt, char *value, size_t nv)
{
	bool mixed = k == VL_CONTINUE || k == VL_DOWNLOADS || k == VL_FAV_SHOWS;

	value[0] = '\0';
	switch (it->kind) {
	case VK_EPISODE:
		if (mixed && it->show[0]) {
			snprintf(title, nt, "%s", it->show);
			number(it, value, nv);
		} else if (it->episode > 0 && strncasecmp(it->title, "Episode ", 8)) {
			snprintf(title, nt, "%d. %s", it->episode, it->title);
		} else snprintf(title, nt, "%s", it->title);
		return;
	case VK_SEASON:
	case VK_SHOW:
		snprintf(title, nt, "%s", it->title);
		if (it->count > 0) snprintf(value, nv, "%d", it->count);
		return;
	default:
		snprintf(title, nt, "%s", it->title);
		if (it->year > 0) snprintf(value, nv, "%d", it->year);
	}
}

int vm_under(const vid_item *it, vid_list_kind k, char out[][160], int max)
{
	char t[48] = "", num[32];
	int n = 0;

	if (it->dur_ms > 0) vm_time(it->dur_ms, t, sizeof t);
	if (it->kind == VK_SHOW || it->kind == VK_SEASON) {
		if (it->kind == VK_SHOW && it->year > 0 && n < max) snprintf(out[n++], 160, "%d", it->year);
		if (it->count > 0 && n < max)
			snprintf(out[n++], 160, "%d episode%s%s", it->count, it->count == 1 ? "" : "s", it->watched ? ", watched" : "");
		return n;
	}
	if (it->kind == VK_EPISODE && (k == VL_CONTINUE || k == VL_DOWNLOADS || k == VL_FAV_SHOWS)) {
		number(it, num, sizeof num);
		/* the row has the show; its number is there too, so here the name */
		if (n < max) snprintf(out[n++], 160, "%.159s", it->title);
	}
	if (n < max && (it->year > 0 || t[0])) {
		if (it->year > 0 && t[0]) snprintf(out[n++], 160, "%d, %s", it->year, t);
		else if (t[0])            snprintf(out[n++], 160, "%s", t);
		else                      snprintf(out[n++], 160, "%d", it->year);
	}
	if (n < max && it->dl == 2) snprintf(out[n++], 160, "Downloading");
	else if (n < max && it->dl < 0) snprintf(out[n++], 160, "Download failed");
	else if (n < max && it->at_ms > 0 && it->dur_ms > it->at_ms) {
		vm_time(it->dur_ms - it->at_ms, t, sizeof t);
		snprintf(out[n++], 160, "%s left", t);
	} else if (n < max && it->watched) snprintf(out[n++], 160, "Watched");
	else if (n < max && it->heavy) snprintf(out[n++], 160, "May not play smoothly");
	return n;
}

const char *vm_src_name(vm_src s)
{
	static const char *const N[] = { "Local", "Plex", "Jellyfin" };

	return s >= 0 && s < VSRC_COUNT ? N[s] : "";
}

const char *vm_empty(vm_src s, vid_list_kind k, bool ready, bool waiting, const char *why)
{
	static char b[256];

	if (waiting) return "Looking for videos...";
	if (s != VSRC_LOCAL && !ready) {
		snprintf(b, sizeof b, "Not signed in to %s.\n%s", vm_src_name(s), ab_text("Press A to sign in"));
		return b;
	}
	if (why && *why) { snprintf(b, sizeof b, "%s\nX: try again", why); return b; }
	switch (k) {
	case VL_CONTINUE:  return "Nothing started yet.\nWhat you watch waits here";
	case VL_DOWNLOADS: return "No downloads.\nPress X on a movie or episode\nto download it";
	case VL_WATCHLIST: return "Your watchlist is empty.\nPress X on a movie or show\nto add it";
	case VL_FAV_MOVIES: return "No favorite movies.\nY on a movie marks it.\nHold Y to see all movies";
	case VL_FAV_SHOWS: return "No favorite TV shows.\nY on a show or episode marks it.\nHold Y to see all shows";
	case VL_SEASONS:
	case VL_EPISODES:  return "No episodes here.";
	case VL_SHOWS:
		if (s == VSRC_LOCAL) return "No TV shows found.\nPut each one in its own folder\nin Videos/TV Shows/";
		return "No TV shows on this server.";
	default:
		if (s == VSRC_LOCAL) return "No movies found.\nPut them in Videos/Movies/\non the card";
		return "No movies on this server.";
	}
}

int vm_item_build(vm_item_ui *u, menu_row *rows, vm_item_row *ids, int max, const char **heading)
{
	const vid_item *it = u->it;
	char ep[300];
	int n = 0;

#define ROW(id, l, v, on) do { if (n < max) { ids[n] = (id); rows[n++] = (menu_row){ l, v, on }; } } while (0)
	vm_episode(it, ep, sizeof ep);
	if (it->kind == VK_EPISODE && it->show[0]) snprintf(u->head, sizeof u->head, "%s\n%s", it->show, ep);
	else snprintf(u->head, sizeof u->head, "%s", it->title);
	*heading = u->head;
	if (it->kind == VK_SHOW) {
		ROW(VMI_WATCHLIST, u->listed ? "Remove from Watchlist" : "Add to Watchlist", NULL, true);
		return n;
	}
	if (it->at_ms > 0) {
		long s = it->at_ms / 1000;

		if (s >= 3600) snprintf(u->time, sizeof u->time, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
		else           snprintf(u->time, sizeof u->time, "%ld:%02ld", s / 60, s % 60);
		ROW(VMI_RESUME, "Resume", u->time, true);
		ROW(VMI_START, "Play from Start", NULL, true);
	} else ROW(VMI_START, "Play", NULL, true);
	if (u->can_subs) ROW(VMI_SUBS, "Play with Subtitles", NULL, true);
	ROW(VMI_WATCHED, it->watched && !it->at_ms ? "Mark Unwatched" : "Mark Watched", NULL, true);
	if (it->kind == VK_MOVIE) ROW(VMI_WATCHLIST, u->listed ? "Remove from Watchlist" : "Add to Watchlist", NULL, true);
	if (it->dl == 2) ROW(VMI_DL_CANCEL, "Cancel Download", NULL, true);
	else if (u->can_dl && it->dl < 0) ROW(VMI_DL_AGAIN, "Try Again", NULL, true);
	else if (u->can_dl && !it->dl) {
		ROW(VMI_DL_ORIG, "Download Original", NULL, true);
		ROW(VMI_DL_CONV, "Download for This Device", NULL, true);
	}
	if (u->can_del && it->dl != 2) ROW(VMI_DELETE, "Delete", NULL, true);
	if (it->dl < 0 && u->why && u->why[0] && n + 2 <= max) {
		ids[n] = VMI_COUNT; rows[n++] = MENU_RULE;
		ids[n] = VMI_COUNT; rows[n++] = MENU_NOTE(u->why);
	}
#undef ROW
	return n;
}

void vm_shelf(int films, int shows, char *out, size_t n)
{
	char f[32] = "", s[32] = "";

	if (films > 0) snprintf(f, sizeof f, "%d movie%s", films, films == 1 ? "" : "s");
	if (shows > 0) snprintf(s, sizeof s, "%d show%s", shows, shows == 1 ? "" : "s");
	if (f[0] || s[0]) snprintf(out, n, "%s%s%s", f, f[0] && s[0] ? ", " : "", s);
	else snprintf(out, n, films == 0 && shows == 0 ? "no movies or shows" : "Movies and TV shows");
}

const char *vm_sort(int s)
{
	static const char *const S[VSO_COUNT] = { "Name", "Year", "Recently Added" };

	return S[s < 0 || s >= VSO_COUNT ? 0 : s];
}

const char *vm_convert(int c)
{
	static const char *const C[VCV_COUNT] = { "When Needed", "Always", "Never" };

	return C[c < 0 || c >= VCV_COUNT ? 0 : c];
}

const char *vm_quality(int q)
{
	static const char *const Q[VCQ_COUNT] = { "Match Screen", "1080p", "720p", "480p", "Low Data" };

	return Q[q < 0 || q >= VCQ_COUNT ? 0 : q];
}

int vm_set_build(vm_set_ui *u, menu_row *rows, vm_set_row *ids, int max, const char **heading)
{
	bool server = u->src != VSRC_LOCAL;
	int n = 0;

#define ROW(id, l, v) do { if (n < max) { ids[n] = (id); rows[n++] = (menu_row){ l, v, true }; } } while (0)
	*heading = "Video";
	if (u->servers) ROW(VMS_SOURCE, "Source", vm_src_name(u->src));
	if (u->sorts) ROW(VMS_SORT, "Sort By", vm_sort(u->sort));
	ROW(VMS_REFRESH, server ? "Refresh" : "Rescan Folder", NULL);
	if (server) {
		ROW(VMS_CONVERT, u->narrow ? "Convert" : "Convert Videos", vm_convert(u->convert));
		ROW(VMS_QUALITY, u->narrow ? "Quality" : "Converted Quality", vm_quality(u->quality));
	}
	ROW(VMS_SUBS, "Subtitles", !strcmp(u->slang, "off") ? "Off" : !u->slang[0] ? "Automatic" : vm_lang_name(u->slang));
	ROW(VMS_AUDIO, "Audio", !u->alang[0] ? "Automatic" : vm_lang_name(u->alang));
	ROW(VMS_AUTONEXT, "Autoplay Next", u->autonext ? "on" : "off");
	ROW(VMS_SLEEP, u->narrow ? "Paused Sleep" : "Sleep When Paused", u->sleep ? "on" : "off");
	if (server) ROW(VMS_ACCOUNT, u->signed_in ? "Sign Out" : "Sign In", NULL);
	if (u->dl[0] && n + 2 <= max) {
		ids[n] = VMS_COUNT; rows[n++] = MENU_RULE;
		ids[n] = VMS_COUNT; rows[n++] = MENU_NOTE(u->dl);
	}
#undef ROW
	return n;
}

static const struct { char two[3], three[4], other[4]; const char *name; } LANGS[] = {
	{ "en", "eng", "",    "English" },    { "es", "spa", "",    "Spanish" },  { "fr", "fra", "fre", "French" },
	{ "de", "deu", "ger", "German" },     { "it", "ita", "",    "Italian" },  { "pt", "por", "",    "Portuguese" },
	{ "nl", "nld", "dut", "Dutch" },      { "pl", "pol", "",    "Polish" },   { "ru", "rus", "",    "Russian" },
	{ "sv", "swe", "",    "Swedish" },    { "ja", "jpn", "",    "Japanese" }, { "ko", "kor", "",    "Korean" },
	{ "zh", "zho", "chi", "Chinese" },
};

int vm_langs(void) { return (int)(sizeof LANGS / sizeof *LANGS); }
const char *vm_lang_code(int i) { return i >= 0 && i < vm_langs() ? LANGS[i].three : ""; }

int vm_lang_at(const char *code)
{
	for (int i = 0; code[0] && i < vm_langs(); i++)
		if (!strcasecmp(code, LANGS[i].two) || !strcasecmp(code, LANGS[i].three) || !strcasecmp(code, LANGS[i].other)) return i;
	return -1;
}

const char *vm_lang_name(const char *code)
{
	int i = vm_lang_at(code);

	return i >= 0 ? LANGS[i].name : code;
}
