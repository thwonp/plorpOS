/* SPDX-License-Identifier: MIT */
/* RetroArch .cht files. See cheats.h.
 *
 * The format is RetroArch's config file: `key = "value"` or `key = value` a
 * line, with cheat<N>_desc, _code and _handler the ones that matter here. Its
 * `cheats = N` count is not trusted: entries are what the file has. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cheats.h"
#include "cheatmem.h"
#include "cheats_ds.h"

#define FILE_MAX  (16u * 1024 * 1024)   /* the database's largest is 3 MB */
#define INDEX_MAX 100000
#define DESC_MAX  160
#define ANY_MAX   4096                  /* Diatom's own bound */
#define LUA_MAX   1000                  /* one line typed by hand; the core compiles it */

/* ---------- which core reads what ------------------------------------------ */

/* Read from each core's retro_cheat_set at the version shipped. A core that is
 * not here has an empty one. Flycast's and both Neo Geo Pocket cores' are empty
 * too, but their memory can be written (cheatmem.c). Snes9x's table has 150
 * places and no check. */
static const struct { const char *core; cheat_kind kind; int max; } CORES[] = {
	{ "fceumm",             CHT_NES,     ANY_MAX },
	{ "snes9x2010",         CHT_SNES,    150 },
	{ "snes9x2005_plus",    CHT_SNES,    150 },
	{ "arq_snes",           CHT_SNES,    ANY_MAX },
	{ "mednafen_supafaust", CHT_SNES_GG, ANY_MAX },
	{ "gambatte",           CHT_GB,      ANY_MAX },
	{ "armgba",             CHT_GBA,     ANY_MAX },
	{ "pokedaisy_gba",      CHT_GBA,     ANY_MAX },
	{ "gpsp",               CHT_GBA_CB,  20 },
	{ "mednafen_pce_fast",  CHT_PCE,     ANY_MAX },
	{ "pcsx_rearmed",       CHT_PS,      ANY_MAX },
	{ "arq_n64",            CHT_N64,     ANY_MAX },
	{ "yabanjin",           CHT_SATURN,  ANY_MAX },
	{ "ppsspp",             CHT_PSP,     ANY_MAX },
	{ "dsperate",           CHT_DS,      ANY_MAX },
	{ "pokedaisy_ds",       CHT_DS,      ANY_MAX },
	{ "fbneo",              CHT_FBNEO,   ANY_MAX },
	{ "flycastrophe",       CHT_MEMORY,  ANY_MAX },
	{ "mednafen_ngp",       CHT_NGP,     ANY_MAX },
	{ "race",               CHT_NGP,     ANY_MAX },
	{ "fake08",             CHT_LUA,     ANY_MAX },
};

/* The Flip's FBNeo is three cores, fbneo and fbneo_<family> (shelf_core). */
const char *cheats_core(const char *core)
{
	return !strncmp(core, "fbneo_", 6) ? "fbneo" : core;
}

cheat_kind cheats_kind(const char *core, const char *tag, int *max_codes)
{
	bool gba = tag && !strcmp(tag, "GBA");
	size_t i;

	*max_codes = ANY_MAX;
	if (!core || !tag) return CHT_NONE;
	/* One core, two machines. */
	if (!strcmp(core, "picodrive"))
		return !strcmp(tag, "SMS") || !strcmp(tag, "GG") ? CHT_SMS : CHT_MD;
	if (!strcmp(core, "mgba") || !strcmp(core, "pokedaisy_gbc"))
		return gba ? CHT_GBA : CHT_GB;
	for (i = 0; i < sizeof CORES / sizeof CORES[0]; i++) {
		if (strcmp(cheats_core(core), CORES[i].core)) continue;
		*max_codes = CORES[i].max;
		return CORES[i].kind;
	}
	return CHT_NONE;
}

/* ---------- a code, in the core's form ------------------------------------- */

typedef struct { char *s; size_t n, cap; int lines; bool bad; } text;

static void put(text *t, const char *s, size_t n)
{
	if (t->bad) return;
	if (t->n + n + 1 > t->cap) {
		size_t cap = (t->n + n + 1) * 2;
		char *p = realloc(t->s, cap);

		if (!p) { t->bad = true; return; }
		t->s = p;
		t->cap = cap;
	}
	memcpy(t->s + t->n, s, n);
	t->n += n;
	t->s[t->n] = '\0';
}

/* `shape` against a whole token: x a hex digit, * a letter or digit, anything
 * else itself. */
static bool is_shape(const char *s, size_t n, const char *shape)
{
	size_t i;

	if (strlen(shape) != n) return false;
	for (i = 0; i < n; i++) {
		unsigned char c = (unsigned char)s[i];

		if (shape[i] == 'x' ? !isxdigit(c) : shape[i] == '*' ? !isalnum(c) : c != (unsigned char)shape[i])
			return false;
	}
	return true;
}

static bool single_ok(cheat_kind k, const char *s, size_t n)
{
	switch (k) {
	case CHT_NES:
		if (n == 6 || n == 8) {
			/* A Game Genie code: these letters, and not all hex. */
			size_t i;

			for (i = 0; i < n && strchr("APZLGITYEOXUKSVN", toupper((unsigned char)s[i])); i++) ;
			if (i == n) return true;
		}
		return is_shape(s, n, "xxxxxxxx") || is_shape(s, n, "xxxx:xx") || is_shape(s, n, "xxxx?xx:xx");
	case CHT_SNES:
		return is_shape(s, n, "xxxx-xxxx") || is_shape(s, n, "xxxxxxxx");
	case CHT_SNES_GG:
		return is_shape(s, n, "xxxx-xxxx");
	case CHT_GB:
		return is_shape(s, n, "xxxxxxxx") || is_shape(s, n, "xxx-xxx-xxx") || is_shape(s, n, "xxx-xxx");
	case CHT_MD:
		/* Not xxxxxx:xx: PicoDrive always reads four digits after the colon. */
		return is_shape(s, n, "****-****") || is_shape(s, n, "xxxxxx:xxxx");
	case CHT_SMS:
		/* Not Action Replay's 00xx-xxxx, which mem_code has: PicoDrive leaves
		 * the RAM of these two alone, and in a game over 48 KB patches the
		 * ROM instead. */
		return is_shape(s, n, "xxx-xxx-xxx") || is_shape(s, n, "xxx-xxx");
	case CHT_PCE:
		return is_shape(s, n, "xxxxxx:xx");
	default:
		return false;
	}
}

/* Codes that each stand alone, joined by the file with + or ;. One line each:
 * Snes9x reads only one at a time. All or nothing, because half a cheat is
 * not the cheat its name says. */
static void convert_singles(cheat_kind k, const char *code, text *t)
{
	const char *p = code;

	for (;;) {
		char poke[MEM_LINE];
		size_t n;
		bool own;

		p += strspn(p, "+;, \t");
		if (!*p) return;
		n = strcspn(p, "+;, \t");
		if (!(own = single_ok(k, p, n)) && !mem_code(k, p, n, poke)) { t->bad = true; return; }
		if (t->n) put(t, "\n", 1);
		put(t, own ? p : poke, own ? n : strlen(poke));
		t->lines++;
		p += n;
	}
}

/* Codes of an address and a value, where one may decide the next, so a cheat
 * stays one string - but for the Saturn, whose core reads a single pair and
 * keeps the order. Any spacing in, 12345678+1234+... out: PCSX counts the
 * separators. */
static void convert_pairs(cheat_kind k, const char *code, text *t)
{
	const char *p = code;
	bool any = false;

	for (;;) {
		char digits[17], addr[9];
		size_t n = 0;

		p += strspn(p, "+;, \t:-");
		if (!*p) break;
		while (isxdigit((unsigned char)*p) && n < 16) digits[n++] = *p++;
		if (isxdigit((unsigned char)*p) || (*p && !strchr("+;, \t:-", *p)) || n < 8) { t->bad = true; return; }
		if (n == 8) {
			p += strspn(p, "+;, \t:-");
			while (isxdigit((unsigned char)*p) && n < 16) digits[n++] = *p++;
			if (isxdigit((unsigned char)*p) || (*p && !strchr("+;, \t:-", *p))) { t->bad = true; return; }
		}
		if (n != 12 && !(n == 16 && k == CHT_GBA)) { t->bad = true; return; }
		memcpy(addr, digits, 8);
		addr[8] = '\0';
		/* A line the core skips is no line: with none left the PlayStation's
		 * refuses the cheat and loses its place in the list. */
		if (k == CHT_PS && addr[0] == '0') continue;
		if (k == CHT_SATURN && !strchr("13Dd", addr[0])) continue;
		if (any) put(t, k == CHT_SATURN ? "\n" : "+", 1);
		put(t, addr, 8);
		put(t, k == CHT_SATURN || k == CHT_N64 ? " " : "+", 1);
		put(t, digits + 8, n - 8);
		if (k == CHT_SATURN || !any) t->lines++;
		any = true;
	}
	/* gpSP's own bounds: 64 lines and 1024 bytes a cheat. */
	if (k == CHT_GBA_CB && t->n > 64 * 14 - 1) t->bad = true;
}

/* CWCheat: _L 0xAAAAAAAA 0xVVVVVVVV, over and over. */
static void convert_psp(const char *code, text *t)
{
	const char *p = code;
	int words = 0;

	for (;;) {
		size_t n;

		p += strspn(p, "+; \t");
		if (!*p) break;
		n = strcspn(p, "+; \t");
		if (n == 2 && p[0] == '_') { p += n; continue; }
		if (n != 10 || p[0] != '0' || (p[1] | 32) != 'x' || !is_shape(p + 2, 8, "xxxxxxxx")) {
			t->bad = true;
			return;
		}
		put(t, words % 2 ? " " : words ? " _L " : "_L ", words % 2 ? 1 : words ? 4 : 3);
		put(t, p, n);
		words++;
		p += n;
	}
	if (words % 2) t->bad = true;
	t->lines = words > 0;
}

/* NULL: nothing this core can use. */
static char *convert(cheat_kind k, const char *code, int *lines)
{
	text t = { 0 };

	if (k == CHT_DS) { *lines = 1; return cheats_ds_code(code); }
	if (k == CHT_LUA) {
		/* As it is: only Lua can tell what is wrong with it, and the core
		 * turns such a cheat off. */
		size_t n = strlen(code);

		if (n > LUA_MAX) return NULL;
		if (code[strspn(code, " \t")]) { put(&t, code, n); t.lines = 1; }
	} else if (k == CHT_PSP) convert_psp(code, &t);
	else if (k == CHT_GBA || k == CHT_GBA_CB || k == CHT_PS || k == CHT_N64 || k == CHT_SATURN)
		convert_pairs(k, code, &t);
	else convert_singles(k, code, &t);
	if (t.bad || !t.lines) { free(t.s); return NULL; }
	*lines = t.lines;
	return t.s;
}

/* ---------- the file ------------------------------------------------------- */

bool cheats_find(const char *dir, const char *folder, const char *game, char *out, size_t n)
{
	const char *base = strrchr(game, '/'), *dot;

	base = base ? base + 1 : game;
	snprintf(out, n, "%s/%s/%s.cht", dir, folder, base);
	if (access(out, R_OK) == 0) return true;
	dot = strrchr(base, '.');
	if (dot && dot != base) {
		snprintf(out, n, "%s/%s/%.*s.cht", dir, folder, (int)(dot - base), base);
		if (access(out, R_OK) == 0) return true;
		if (dot - base > 3 && !strncasecmp(dot - 3, ".p8", 3)) {
			snprintf(out, n, "%s/%s/%.*s.cht", dir, folder, (int)(dot - 3 - base), base);
			if (access(out, R_OK) == 0) return true;
		}
	}
	if (dot && dot != base) {
		snprintf(out, n, "%s/%s/%.*s.ini", dir, folder, (int)(dot - base), base);
		if (access(out, R_OK) == 0) return true;
	}
	if (n) out[0] = '\0';
	return false;
}

char *cheats_read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rbe");
	struct stat st;
	char *s = NULL;

	if (!f) return NULL;
	if (fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode)) {
		size_t want = st.st_size > (off_t)FILE_MAX ? FILE_MAX : (size_t)st.st_size;

		if ((s = malloc(want + 1))) {
			*len = fread(s, 1, want, f);
			s[*len] = '\0';
		}
	}
	fclose(f);
	return s;
}

/* The value after the =, ended in place: between quotes, or to the end of the
 * line or a comment. To the last quote, so a name with quotes in it stays
 * whole. */
static char *value_of(char *p)
{
	char *end;

	p += strspn(p, " \t");
	end = p + strlen(p);
	while (end > p && isspace((unsigned char)end[-1])) end--;
	if (*p == '"') {
		p++;
		if (end > p && end[-1] != '"') {   /* a comment after it */
			char *q = strrchr(p, '"');

			if (q) end = q + 1;
		}
		if (end > p && end[-1] == '"') end--;
	} else {
		char *hash = strchr(p, '#');

		if (hash && hash < end) end = hash;
		while (end > p && isspace((unsigned char)end[-1])) end--;
	}
	if (end < p) end = p;
	*end = '\0';
	return p;
}

/* Bytes of the UTF-8 character at s, 0 if it is not one. */
static int utf8_len(const unsigned char *s)
{
	int n = s[0] < 0x80 ? 1 : (s[0] & 0xE0) == 0xC0 && s[0] >= 0xC2 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3
	      : (s[0] & 0xF8) == 0xF0 && s[0] <= 0xF4 ? 4 : 0, i;

	for (i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
	return n;
}

/* A name that can be drawn: one line, UTF-8, not endless, never empty. */
static char *clean_desc(const char *s, int index)
{
	char out[DESC_MAX + 1];
	size_t n = 0;

	for (s = s ? s : ""; *s;) {
		int k = utf8_len((const unsigned char *)s);

		if (n + (size_t)(k ? k : 1) > DESC_MAX) break;
		if (!k) { out[n++] = '?'; s++; continue; }
		if (k == 1 && (unsigned char)*s <= ' ') {
			if (n && out[n - 1] != ' ') out[n++] = ' ';
			s++;
			continue;
		}
		memcpy(out + n, s, (size_t)k);
		n += (size_t)k;
		s += k;
	}
	while (n && out[n - 1] == ' ') n--;
	out[n] = '\0';
	if (!n) snprintf(out, sizeof out, "Cheat %d", index + 1);
	return strdup(out);
}

static unsigned hash_of(const char *desc, const char *code)
{
	unsigned h = 2166136261u;

	for (; desc && *desc; desc++) h = (h ^ (unsigned char)*desc) * 16777619u;
	h = (h ^ 0xFFu) * 16777619u;
	for (; code && *code; code++) h = (h ^ (unsigned char)*code) * 16777619u;
	return h;
}

void cheats_add(cheat_list *l, const char *desc, const char *code, int index, char *codes, int n, int group)
{
	cheat c = { .codes = codes, .n = n, .id = hash_of(desc, code), .group = group };
	int j;

	/* The same cheat twice is one: they could not be remembered apart. */
	for (j = 0; j < l->n && l->e[j].id != c.id; j++) ;
	if (j < l->n) { free(codes); return; }
	if (l->n == CHEATS_MAX) { l->more++; free(codes); return; }
	if (!(c.desc = clean_desc(desc, index))) { free(codes); return; }
	l->e[l->n++] = c;
}

typedef struct { char *desc, *code; bool poke, seen; mem_entry mem; } raw;

/* RetroArch's memory entries from *i on that are one cheat: a condition decides
 * about the entry after it, and the database gives a cheat of several entries
 * as "Name", "Name (Continued)", ... The last one's index goes back in *i. All
 * or nothing, as with codes. */
static char *memory_cheat(const raw *r, int top, int *i, unsigned size, int *lines)
{
	static const char more[] = "(Continued)";
	text t = { 0 };
	bool writes = false;
	int at = *i, next;

	for (;; at = next) {
		const mem_entry *m = &r[at].mem;
		char line[MEM_LINE];
		size_t len;

		if (mem_line(m, size, line)) {
			if (t.n) put(&t, "\n", 1);
			put(&t, line, strlen(line));
			t.lines++;
		} else t.bad = true;
		writes |= mem_writes(m);
		*i = at;
		for (next = at + 1; next < top && !r[next].seen; next++) ;
		if (next < top && r[next].poke) {
			if (mem_is_condition(m)) continue;
			len = r[next].desc ? strlen(r[next].desc) : 0;
			if (len > sizeof more && !strcmp(r[next].desc + len - (sizeof more - 1), more)) continue;
		} else if (mem_is_condition(m)) t.bad = true;
		break;
	}
	if (t.bad || !writes) { free(t.s); return NULL; }
	*lines = t.lines;
	return t.s;
}

bool cheats_load(cheat_list *l, const char *path, const char *core, const char *tag)
{
	size_t len = 0;
	const char *dot;
	char *buf, *p, *next;
	raw *r = NULL;
	int cap = 0, top = 0, i;
	unsigned size = mem_size(core, tag);

	memset(l, 0, sizeof *l);
	l->kind = cheats_kind(core, tag, &l->max_codes);
	if (l->kind == CHT_NONE || !(buf = cheats_read_all(path, &len))) return false;
	for (i = 0; (size_t)i < len; i++) if (!buf[i]) buf[i] = ' ';   /* a binary: no line ends early */

	if (!(l->e = calloc(CHEATS_MAX, sizeof *l->e))) { free(buf); return false; }
	if ((dot = strrchr(path, '.')) && !strcmp(dot, ".ini")) {
		if (l->kind == CHT_FBNEO) ini_load(l, buf, path);
		free(buf);
		return true;
	}

	for (p = buf; p; p = next) {
		char *eq, *field, *end;
		mem_entry other = MEM_ENTRY;
		long at;

		next = strchr(p, '\n');
		if (next) *next++ = '\0';
		p += strspn(p, " \t\xEF\xBB\xBF");
		if (strncmp(p, "cheat", 5) || !isdigit((unsigned char)p[5]) || !(eq = strchr(p, '='))) continue;
		at = strtol(p + 5, &field, 10);
		if (*field != '_' || at < 0 || at >= INDEX_MAX) continue;
		field++;
		*eq = '\0';
		for (end = eq; end > field && isspace((unsigned char)end[-1]); ) *--end = '\0';
		if (strcmp(field, "desc") && strcmp(field, "code") && strcmp(field, "handler") &&
		    !mem_field(&other, field, "0")) continue;
		if (at >= cap) {
			int want = (int)at + 1 > cap * 2 ? (int)at + 1 : cap * 2;
			raw *g = realloc(r, (size_t)want * sizeof *r);

			if (!g) break;
			for (r = g; cap < want; cap++) r[cap] = (raw){ .mem = MEM_ENTRY };
		}
		if (at >= top) top = (int)at + 1;
		r[at].seen = true;
		if (!strcmp(field, "desc")) r[at].desc = value_of(eq + 1);
		else if (!strcmp(field, "code")) r[at].code = value_of(eq + 1);
		else if (!strcmp(field, "handler")) r[at].poke = atoi(value_of(eq + 1)) != 0;
		else mem_field(&r[at].mem, field, value_of(eq + 1));
	}

	for (i = 0; i < top; i++) {
		int first = i, n = 0;
		char *codes;

		if (!r[i].seen) continue;
		codes = r[i].poke ? memory_cheat(r, top, &i, size, &n) : r[i].code ? convert(l->kind, r[i].code, &n) : NULL;
		if (!codes) l->skipped++;
		else cheats_add(l, r[first].desc, r[first].poke ? codes : r[first].code, first, codes, n, 0);
	}
	free(r);
	free(buf);
	return true;
}

void cheats_free(cheat_list *l)
{
	int i;

	for (i = 0; i < l->n; i++) { free(l->e[i].desc); free(l->e[i].codes); }
	free(l->e);
	memset(l, 0, sizeof *l);
}

/* ---------- on and off ----------------------------------------------------- */

static int codes_on(const cheat_list *l)
{
	int i, n = 0;

	for (i = 0; i < l->n; i++) if (l->e[i].on) n += l->e[i].n;
	return n;
}

int cheats_on(const cheat_list *l)
{
	int i, n = 0;

	for (i = 0; i < l->n; i++) n += l->e[i].on;
	return n;
}

bool cheats_toggle(cheat_list *l, int i)
{
	int j;

	if (i < 0 || i >= l->n) return false;
	if (!l->e[i].on && codes_on(l) + l->e[i].n > l->max_codes) return false;
	l->e[i].on = !l->e[i].on;
	for (j = 0; l->e[i].on && l->e[i].group && j < l->n; j++)
		if (j != i && l->e[j].group == l->e[i].group) l->e[j].on = false;
	return true;
}

char *cheats_saved(const cheat_list *l)
{
	char *s = malloc((size_t)cheats_on(l) * 9 + 1), *p = s;
	int i;

	if (!s) return NULL;
	*p = '\0';
	for (i = 0; i < l->n; i++)
		if (l->e[i].on) p += sprintf(p, "%s%08x", p == s ? "" : ",", l->e[i].id);
	return s;
}

void cheats_restore(cheat_list *l, const char *saved)
{
	const char *p = saved;
	int i;

	for (i = 0; i < l->n; i++) l->e[i].on = false;
	while (p && *p) {
		char *end;
		unsigned id = (unsigned)strtoul(p, &end, 16);

		if (end == p) return;
		for (i = 0; i < l->n; i++)
			if (l->e[i].id == id && !l->e[i].on) { cheats_toggle(l, i); break; }
		p = *end == ',' ? end + 1 : end;
	}
}

bool cheats_write(const cheat_list *l, const char *path)
{
	FILE *f = fopen(path, "we");
	bool ok = f != NULL;
	int i;

	if (!f) return false;
	for (i = 0; i < l->n; i++)
		if (l->e[i].on && fprintf(f, "%s\n", l->e[i].codes) < 0) ok = false;
	return fclose(f) == 0 && ok;
}
