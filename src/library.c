/* SPDX-License-Identifier: MIT */
#include "library.h"
#include "replace.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <sys/stat.h>

/* Disc-image extensions, in launch preference. A folder holding one of these
 * is a disc-based game -- a PC Engine CD title, typically -- and becomes one
 * entry launching the image inside it. .m3u wins so a multi-disc set is a
 * single entry with disc switching. */
static const char *DISC_EXTS[] = {
	"m3u", "chd", "cue", "ccd", "toc", "iso", "img", "pbp", "bin", NULL
};

static const char *ext_of(const char *name)
{
	const char *dot = strrchr(name, '.');
	return (dot && dot != name) ? dot + 1 : NULL;
}

/* Is ext one of the (comma or space separated) extensions in list? An empty
 * list means everything is allowed. */
static bool ext_allowed(const char *ext, const char *list)
{
	const char *p = list;
	size_t n;

	if (!list || !*list) return true;
	if (!ext) return false;
	n = strlen(ext);
	while (*p) {
		const char *start = p;
		while (*p && *p != ',' && *p != ' ') p++;
		if ((size_t)(p - start) == n && strncasecmp(start, ext, n) == 0) return true;
		while (*p == ',' || *p == ' ') p++;
	}
	return false;
}

/* Is this filename a disc image? The shelf needs to know because a disc may
 * need firmware a cartridge on the same shelf does not - see disc_bios in
 * config.h. Same table the disc-folder ranking uses, so the two cannot drift.
 *
 * Except .bin: on the Genesis shelf a .bin is a cartridge, and a disc kept as
 * .bin tracks is launched through its .cue (disc_rank prefers it), so a .bin
 * that reaches the shelf on its own is never the disc (plorpos-gkd.71). */
bool lib_is_disc(const char *name)
{
	const char *ext = ext_of(name);
	int i;

	if (!ext || !strcasecmp(ext, "bin")) return false;
	for (i = 0; DISC_EXTS[i]; i++)
		if (strcasecmp(ext, DISC_EXTS[i]) == 0) return true;
	return false;
}

bool lib_nds_cut(const char *path)
{
	unsigned char h[0x84];
	struct stat st;
	uint32_t used;
	FILE *f = fopen(path, "rb");
	bool cut = false;

	if (!f) return false;
	if (fread(h, 1, sizeof h, f) == sizeof h && fstat(fileno(f), &st) == 0) {
		used = h[0x80] | h[0x81] << 8 | h[0x82] << 16 | (uint32_t)h[0x83] << 24;
		/* 512 MB is the largest card: more is no size at all. */
		cut = used <= 512u << 20 && (uint64_t)st.st_size < used;
	}
	fclose(f);
	return cut;
}

static int disc_rank(const char *name)
{
	const char *ext = ext_of(name);
	if (!ext) return -1;
	for (int i = 0; DISC_EXTS[i]; i++)
		if (strcasecmp(ext, DISC_EXTS[i]) == 0) return i;
	return -1;
}

/* Pick the file to launch inside a game folder: the best-ranked disc image,
 * ties broken alphabetically so a discs-only folder lands on Disc 1. Scrape Art
 * lists folder games by the same rule (artscrape.c read_roms). */
bool lib_folder_game(const char *dirpath, char *out, size_t outsz)
{
	DIR *d = opendir(dirpath);
	struct dirent *e;
	int best = 9999;
	char pick[LIB_NAME] = "";

	if (!d) return false;
	while ((e = readdir(d))) {
		int r;
		if (e->d_name[0] == '.') continue;
		r = disc_rank(e->d_name);
		if (r < 0) continue;
		if (r < best || (r == best && strcasecmp(e->d_name, pick) < 0)) {
			best = r;
			snprintf(pick, sizeof pick, "%s", e->d_name);
		}
	}
	closedir(d);
	if (!pick[0]) return false;
	snprintf(out, outsz, "%s", pick);
	return true;
}

static bool is_file(const char *full, const struct dirent *e);

/* A name with its extension and any "(Disc N)" / "(CD N)" taken out, for
 * telling one game's discs from several games. */
static void disc_stem(const char *name, char *out, size_t n)
{
	const char *dot = strrchr(name, '.');
	size_t len = dot && dot != name ? (size_t)(dot - name) : strlen(name), o = 0, i;

	for (i = 0; i < len && o + 1 < n; i++) {
		if (name[i] == '(' && (!strncasecmp(name + i + 1, "disc ", 5) || !strncasecmp(name + i + 1, "cd ", 3))) {
			const char *close = memchr(name + i, ')', len - i);

			if (close) {
				i = (size_t)(close - name);
				while (o > 0 && out[o - 1] == ' ') o--;   /* "Game (Disc 1)" -> "Game" */
				continue;
			}
		}
		out[o++] = name[i];
	}
	while (o > 0 && out[o - 1] == ' ') o--;
	out[o] = '\0';
}

static bool ext_is(const char *name, const char *const *list)
{
	const char *ext = ext_of(name);

	for (; ext && *list; list++)
		if (!strcasecmp(ext, *list)) return true;
	return false;
}

int lib_subfolder(const char *sysdir, const char *sub, const char *exts, lib_emit emit, void *ctx)
{
	static const char *const SHEETS[] = { "cue", "ccd", "toc", NULL };
	static const char *const TRACKS[] = { "bin", "img", "sub", "wav", NULL };
	char dir[LIB_PATH * 2], (*names)[LIB_NAME] = NULL, stem[LIB_NAME], first[LIB_NAME] = "";
	int n = 0, cap = 0, sheets = 0, discs = 0, i, games = 0;
	bool m3u = false, one_title = true, other = false;
	struct dirent *e;
	DIR *d;

	if (snprintf(dir, sizeof dir, "%s/%s", sysdir, sub) >= (int)sizeof dir || !(d = opendir(dir)))
		return 0;
	while ((e = readdir(d))) {
		char full[LIB_PATH * 3];

		if (e->d_name[0] == '.' || strlen(e->d_name) >= LIB_NAME) continue;
		snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
		if (!is_file(full, e)) continue;
		if (n == cap) {
			void *bigger = realloc(names, (size_t)(cap ? cap * 2 : 32) * sizeof *names);

			if (!bigger) break;
			names = bigger;
			cap = cap ? cap * 2 : 32;
		}
		snprintf(names[n++], LIB_NAME, "%s", e->d_name);
	}
	closedir(d);
	for (i = 0; i < n; i++) {
		const char *ext = ext_of(names[i]);

		if (ext && !strcasecmp(ext, "m3u")) m3u = true;
		if (ext_is(names[i], SHEETS)) sheets++;
		if (disc_rank(names[i]) >= 0) {
			discs++;
			disc_stem(names[i], stem, sizeof stem);
			if (!first[0]) snprintf(first, sizeof first, "%s", stem);
			else if (strcasecmp(first, stem) && !(sheets && ext_is(names[i], TRACKS))) one_title = false;
		} else if (ext_allowed(ext, exts)) {
			other = true;
		}
	}
	/* A track named after its sheet is the same title, so a cue/bin pair
	 * reads as one; a different .bin beside a single sheet is still a track. */
	if (m3u || sheets == 1 || (discs > 0 && one_title && !other)) {
		char inside[LIB_NAME], file[LIB_PATH];

		if (lib_folder_game(dir, inside, sizeof inside) &&
		    snprintf(file, sizeof file, "%s/%s", sub, inside) < (int)sizeof file) {
			emit(ctx, file, sub, true);
			games = 1;
		}
	} else {
		for (i = 0; i < n; i++) {
			char file[LIB_PATH], name[LIB_NAME], *dot;

			if (!ext_allowed(ext_of(names[i]), exts)) continue;
			if (sheets && ext_is(names[i], TRACKS)) continue;
			if (snprintf(file, sizeof file, "%s/%s", sub, names[i]) >= (int)sizeof file) continue;
			snprintf(name, sizeof name, "%s", names[i]);
			if ((dot = strrchr(name, '.')) && dot != name) *dot = '\0';
			emit(ctx, file, name, false);
			games++;
		}
	}
	free(names);
	return games;
}

static int game_cmp(const void *pa, const void *pb)
{
	return lib_order(pa, pb);
}

void lib_sort(game_list *l)
{
	if (l->count > 1) qsort(l->items, (size_t)l->count, sizeof *l->items, game_cmp);
}

/* The display title: `name` up to the first bracketed group that follows a
 * space. ROM sets carry their cataloging in the filename - "(USA)", "(Rev 1)",
 * "(En,Fr,De)", "[!]", "[T+Eng]" - and a shelf is not a catalog, so the card
 * shows the game and the file keeps the provenance.
 *
 * The space before the bracket is what makes this safe to do blindly: a name
 * that OPENS with a bracket, which is how BIOS and disc-set folders are often
 * marked, has nothing before it to cut and survives whole. Cutting to nothing
 * falls back to the full name for the same reason - an empty card is worse
 * than a noisy one.
 *
 * Box-art lookup deliberately keeps using `name`: two dumps of one game share
 * a title but not a filename, and the title would point both at the same
 * .media file. Sorting goes by the title with `name` breaking the tie
 * (lib_order), which keeps the two in a fixed order. */
void lib_title(const char *name, char *out, size_t n)
{
	const char *cut = NULL, *p;

	/* Searching from the second character, never the first: a name that OPENS
	 * with a bracket is how BIOS images and disc sets are usually marked, and
	 * it has nothing in front of the bracket to keep, so it survives whole
	 * instead of becoming nothing. */
	for (p = name; *p; p++) {
		if (p != name && (*p == '(' || *p == '[')) { cut = p; break; }
	}
	if (!cut) { snprintf(out, n, "%s", name); return; }

	/* Take any run of spaces before the bracket with it. */
	while (cut > name && (cut[-1] == ' ' || cut[-1] == '\t')) cut--;
	if (cut == name) { snprintf(out, n, "%s", name); return; }

	snprintf(out, n, "%.*s", (int)(cut - name), name);
}

void lib_free(game_list *l)
{
	free(l->items);
	l->items = NULL;
	l->count = 0;
	l->scanned = false;
}

/* readdir tells us the type on ext4; on the FAT32 card it usually does not,
 * and then a stat is the only way. Asking d_type first saves one syscall per
 * entry on the filesystems that answer. */
static bool is_dir(const char *full, const struct dirent *e)
{
#ifdef DT_DIR
	if (e->d_type == DT_DIR) return true;
	if (e->d_type != DT_UNKNOWN) return false;
#else
	(void)e;
#endif
	{
		struct stat st;
		return stat(full, &st) == 0 && S_ISDIR(st.st_mode);
	}
}

static bool is_file(const char *full, const struct dirent *e)
{
#ifdef DT_REG
	if (e->d_type == DT_REG) return true;
	if (e->d_type != DT_UNKNOWN) return false;
#else
	(void)e;
#endif
	{
		struct stat st;
		return stat(full, &st) == 0 && S_ISREG(st.st_mode);
	}
}

static void note_skip(game_list *out, const char *name)
{
	if (out->skipped < LIB_SKIPS_SHOWN)
		snprintf(out->skipped_eg[out->skipped], LIB_NAME, "%s", name);
	out->skipped++;
}

/* ---- scan cache (see library.h) ---------------------------------------- */
static char g_cache_dir[512];
static bool g_cache_read;

void lib_cache_dir(const char *dir)
{
	snprintf(g_cache_dir, sizeof g_cache_dir, "%s", dir ? dir : "");
	if (g_cache_dir[0]) mkdir(g_cache_dir, 0755);
}
void lib_cache_use(bool read) { g_cache_read = read; }

/* 0002 (plorpos-tcx9): the subfolders read, with their mtimes, after the
 * skipped names - a game copied into one changes only its mtime, so each is
 * checked by a stat (no directory read) before the cache is trusted. */
#define LIBC_MAGIC "LIBC0002"
typedef struct { char magic[8]; int64_t mtime; uint32_t exts, count, skipped, entry, nsub; } libc_hdr;
typedef struct { char name[LIB_NAME]; int64_t mtime; } libc_sub;

static uint32_t libc_hash(const char *s)
{
	uint32_t h = 5381;

	while (s && *s) h = h * 33 + (unsigned char)*s++;
	return h;
}
static void libc_path(char *out, size_t n, const char *folder, const char *suffix)
{
	char flat[128];
	size_t i;

	for (i = 0; folder[i] && i < sizeof flat - 1; i++) flat[i] = folder[i] == '/' ? '_' : folder[i];
	flat[i] = '\0';
	snprintf(out, n, "%s/%s.bin%s", g_cache_dir, flat, suffix);
}

static void libc_save(const char *folder, const char *exts, time_t mtime, const game_list *l,
                      const libc_sub *subs, int nsub)
{
	char path[640], tmp[648];
	libc_hdr h = { LIBC_MAGIC, (int64_t)mtime, libc_hash(exts), (uint32_t)l->count, (uint32_t)l->skipped,
	               (uint32_t)sizeof(game_entry), (uint32_t)nsub };
	FILE *f;
	int i;

	if (!g_cache_dir[0]) return;
	libc_path(path, sizeof path, folder, "");
	libc_path(tmp, sizeof tmp, folder, ".tmp");
	if (!(f = fopen(tmp, "wb"))) return;
	fwrite(&h, sizeof h, 1, f);
	fwrite(l->skipped_eg, sizeof l->skipped_eg, 1, f);
	for (i = 0; i < nsub; i++) {
		fwrite(subs[i].name, strlen(subs[i].name) + 1, 1, f);
		fwrite(&subs[i].mtime, sizeof subs[i].mtime, 1, f);
	}
	for (i = 0; i < l->count; i++) {
		const game_entry *g = &l->items[i];

		fwrite(g->file, strlen(g->file) + 1, 1, f);
		fwrite(g->name, strlen(g->name) + 1, 1, f);
		fwrite(g->title, strlen(g->title) + 1, 1, f);
		fwrite(&g->added, sizeof g->added, 1, f);
	}
	if (fclose(f) != 0 || replace_file(tmp, path) != 0) remove(tmp);
}

/* True and `out` filled when the file matches; false on any doubt (the caller
 * then reads the card). A folder that had no games is always read: Windows
 * copies into a FAT folder without touching its mtime, and a system with no
 * shelf has no Rescan Folder to press. */
static bool libc_load(const char *sysdir, const char *folder, const char *exts, time_t mtime, game_list *out)
{
	char path[640];
	libc_hdr h;
	FILE *f;
	unsigned char *buf = NULL, *p, *end;
	long len;
	game_entry *list = NULL;
	uint32_t i;

	if (!g_cache_dir[0] || !g_cache_read) return false;
	libc_path(path, sizeof path, folder, "");
	if (!(f = fopen(path, "rb"))) return false;
	if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < (long)(sizeof h + sizeof out->skipped_eg) || fseek(f, 0, SEEK_SET)) goto bad;
	if (!(buf = malloc((size_t)len))) goto bad;
	if (fread(buf, 1, (size_t)len, f) != (size_t)len) goto bad;
	fclose(f);
	f = NULL;
	memcpy(&h, buf, sizeof h);
	if (memcmp(h.magic, LIBC_MAGIC, 8) || h.mtime != (int64_t)mtime || h.exts != libc_hash(exts)
	    || h.entry != sizeof(game_entry) || !h.count || h.count > 200000 || h.skipped > 100000 || h.nsub > 100000) goto bad;
	p = buf + sizeof h;
	end = buf + len;
	memcpy(out->skipped_eg, p, sizeof out->skipped_eg);
	p += sizeof out->skipped_eg;
	for (i = 0; i < h.nsub; i++) {   /* each subfolder as it was, or the card is read */
		unsigned char *z = memchr(p, 0, (size_t)(end - p));
		char sub[LIB_PATH * 3];
		struct stat st;
		int64_t was;

		if (!z || (size_t)(end - z - 1) < sizeof was) goto bad;
		memcpy(&was, z + 1, sizeof was);
		snprintf(sub, sizeof sub, "%s/%s", sysdir, (const char *)p);
		if (stat(sub, &st) != 0 || (int64_t)st.st_mtime != was) goto bad;
		p = z + 1 + sizeof was;
	}
	if (h.count && !(list = calloc(h.count, sizeof *list))) goto bad;
	for (i = 0; i < h.count; i++) {
		char *dst[3] = { list[i].file, list[i].name, list[i].title };
		size_t cap[3] = { sizeof list[i].file, sizeof list[i].name, sizeof list[i].title };
		int k;

		for (k = 0; k < 3; k++) {
			unsigned char *z = memchr(p, 0, (size_t)(end - p));

			if (!z || (size_t)(z - p) >= cap[k]) goto bad;
			memcpy(dst[k], p, (size_t)(z - p) + 1);
			p = z + 1;
		}
		if ((size_t)(end - p) < sizeof list[i].added) goto bad;
		memcpy(&list[i].added, p, sizeof list[i].added);
		p += sizeof list[i].added;
	}
	free(buf);
	out->items = list;
	out->count = (int)h.count;
	out->skipped = (int)h.skipped;
	return true;
bad:
	if (f) fclose(f);
	free(buf);
	free(list);
	memset(out->skipped_eg, 0, sizeof out->skipped_eg);
	return false;
}

/* lib_scan's pass 2 collects a subfolder's games through this. */
struct scan_ctx { game_entry **list; int *n, *cap; const char *dirpath; };

static void scan_add(void *ctx, const char *file, const char *name, bool folder)
{
	struct scan_ctx *c = ctx;
	game_entry *g;
	struct stat st;
	char full[LIB_PATH * 3];

	for (int k = 0; k < *c->n; k++)
		if (!strcasecmp((*c->list)[k].name, name)) return;
	if (*c->n == *c->cap) {
		/* Grow cap only once the memory is actually there. */
		game_entry *bigger = realloc(*c->list, (size_t)*c->cap * 2 * sizeof **c->list);

		if (!bigger) return;
		*c->list = bigger;
		*c->cap *= 2;
	}
	g = &(*c->list)[(*c->n)++];
	memset(g, 0, sizeof *g);
	snprintf(g->file, sizeof g->file, "%s", file);
	snprintf(g->name, sizeof g->name, "%s", name);
	/* A disc set's FOLDER mtime (copying a disc into it touches the folder);
	 * a game file's own. */
	if (folder) snprintf(full, sizeof full, "%s/%s", c->dirpath, name);
	else snprintf(full, sizeof full, "%s/%s", c->dirpath, file);
	if (stat(full, &st) == 0) g->added = (long)st.st_mtime;
	lib_title(g->name, g->title, sizeof g->title);
}

bool lib_scan(const char *roms_root, const char *folder, const char *exts,
              game_list *out)
{
	libc_sub *subs = NULL;
	int nsub = 0, subcap = 0;
	char dirpath[LIB_PATH * 2];
	DIR *d;
	struct dirent *e;
	int cap = 64, n = 0, files_n;
	game_entry *list;

	struct stat dst;
	bool have_dst;

	lib_free(out);
	out->scanned = true;
	out->skipped = 0;
	snprintf(dirpath, sizeof dirpath, "%s/%s", roms_root, folder);
	have_dst = g_cache_dir[0] && stat(dirpath, &dst) == 0;
	if (have_dst && libc_load(dirpath, folder, exts, dst.st_mtime, out)) return out->count > 0;
	d = opendir(dirpath);
	if (!d) return false;
	list = malloc((size_t)cap * sizeof *list);
	if (!list) { closedir(d); return false; }

	/* Pass 1: a file at the top level is a game, launched directly. */
	while ((e = readdir(d))) {
		char full[LIB_PATH * 3];
		char *dot;
		if (e->d_name[0] == '.') continue;
		snprintf(full, sizeof full, "%s/%s", dirpath, e->d_name);
		if (!ext_allowed(ext_of(e->d_name), exts)) {
			/* A folder is the second pass's to judge. */
			if (is_file(full, e)) note_skip(out, e->d_name);
			continue;
		}
		if (!is_file(full, e)) continue;
		if (n == cap) {
			/* Grow cap only once the memory is actually there. Doubling it
			 * first and then bailing would leave the second pass believing
			 * there is room in a buffer that never grew. */
			game_entry *bigger = realloc(list, (size_t)cap * 2 * sizeof *list);
			if (!bigger) break;
			list = bigger;
			cap *= 2;
		}
		memset(&list[n], 0, sizeof list[n]);
		snprintf(list[n].file, sizeof list[n].file, "%s", e->d_name);
		snprintf(list[n].name, sizeof list[n].name, "%s", e->d_name);
		{   /* For the recently-added order. A file that cannot be statted
		     * keeps 0 and sorts to the bottom of that order, which is where
		     * "we do not know when this arrived" belongs. */
			struct stat st;
			if (stat(full, &st) == 0) list[n].added = (long)st.st_mtime;
		}
		dot = strrchr(list[n].name, '.');
		if (dot && dot != list[n].name) *dot = '\0';
		lib_title(list[n].name, list[n].title, sizeof list[n].title);
		{   /* A PICO-8 cart is <name>.p8.png: the .p8 is extension too.
		     * The title only - the name is what saves and lists key on. */
			size_t tl = strlen(list[n].title);
			if (tl > 3 && !strcasecmp(list[n].title + tl - 3, ".p8"))
				list[n].title[tl - 3] = '\0';
		}
		n++;
	}

	/* Pass 2: a subfolder's games (lib_subfolder, plorpos-tcx9) - the folder
	 * as one game (a disc set), or each game file in it. Skip a folder
	 * shadowed by a same-named top-level file so the two layouts cannot
	 * double up, and a file whose name a game already has (saves go by
	 * name). Every subfolder read is noted for the cache. */
	files_n = n;
	rewinddir(d);
	{
		struct scan_ctx sc = { &list, &n, &cap, dirpath };

		while ((e = readdir(d))) {
			char full[LIB_PATH * 3];
			bool shadowed = false;
			struct stat st;

			if (e->d_name[0] == '.' || strlen(e->d_name) >= LIB_NAME) continue;
			snprintf(full, sizeof full, "%s/%s", dirpath, e->d_name);
			if (!is_dir(full, e)) continue;
			if (nsub == subcap) {
				libc_sub *bigger = realloc(subs, (size_t)(subcap ? subcap * 2 : 16) * sizeof *subs);

				if (bigger) { subs = bigger; subcap = subcap ? subcap * 2 : 16; }
			}
			if (nsub < subcap && stat(full, &st) == 0) {
				snprintf(subs[nsub].name, sizeof subs[nsub].name, "%s", e->d_name);
				subs[nsub++].mtime = (int64_t)st.st_mtime;
			}
			for (int k = 0; k < files_n; k++)
				if (strcasecmp(list[k].name, e->d_name) == 0) { shadowed = true; break; }
			if (shadowed) continue;
			if (!lib_subfolder(dirpath, e->d_name, exts, scan_add, &sc)) {
				char shown[LIB_NAME];

				snprintf(shown, sizeof shown, "%.*s/", LIB_NAME - 2, e->d_name);
				note_skip(out, shown);
			}
		}
	}
	closedir(d);

	if (n == 0) {
		free(list);
		if (have_dst) libc_save(folder, exts, dst.st_mtime, out, subs, nsub);
		free(subs);
		return false;
	}
	qsort(list, (size_t)n, sizeof *list, game_cmp);
	out->items = list;
	out->count = n;
	if (have_dst) libc_save(folder, exts, dst.st_mtime, out, subs, nsub);
	free(subs);
	return true;
}
