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
#define DESC_MAX  160
#define LUA_MAX   1000                  /* one line typed by hand; the core compiles it */

/* ---------- which core takes what ------------------------------------------ */

/* Read from each core's source or disassembly at the version shipped. `kind`
 * is what its retro_cheat_set reads; `max` how many it holds: Snes9x's table
 * has 150 places and no check. `mem` is the memory it shows, if that is the
 * memory the game itself uses (cheatmem.h): not arqN64's, a swapped copy, nor
 * Yabanjin's, which shows none, nor where RetroArch's files have no such
 * cheats. A core that is not here has nothing for either.
 *
 * `tag` is for a core of two machines, the special one first. */
static const cheat_core CORES[] = {
	{ "fceumm",             NULL,  CHT_NES,     CHEATS_ON_MAX, 2u << 10 },
	{ "snes9x2010",         NULL,  CHT_SNES,    150,           128u << 10 },
	{ "snes9x2005_plus",    NULL,  CHT_SNES,    150,           128u << 10 },
	{ "arq_snes",           NULL,  CHT_SNES,    CHEATS_ON_MAX, MEM_ANY },
	{ "mednafen_supafaust", NULL,  CHT_SNES_GG, CHEATS_ON_MAX, 128u << 10 },
	{ "gambatte",           NULL,  CHT_GB,      CHEATS_ON_MAX, MEM_ANY },
	{ "mgba",               "GBA", CHT_GBA,     CHEATS_ON_MAX, 0 },
	{ "mgba",               NULL,  CHT_GB,      CHEATS_ON_MAX, 0 },
	{ "pokedaisy_gbc",      "GBA", CHT_GBA,     CHEATS_ON_MAX, 0 },
	{ "pokedaisy_gbc",      NULL,  CHT_GB,      CHEATS_ON_MAX, 0 },
	{ "armgba",             "GBA", CHT_GBA,     CHEATS_ON_MAX, 0 },
	{ "armgba",             NULL,  CHT_GB,      CHEATS_ON_MAX, 0 },
	{ "pokedaisy_gba",      NULL,  CHT_GBA,     CHEATS_ON_MAX, 0 },
	{ "gpsp",               NULL,  CHT_GBA_CB,  20,            0 },
	{ "picodrive",          "SMS", CHT_SMS,     CHEATS_ON_MAX, 8u << 10 },
	{ "picodrive",          "GG",  CHT_SMS,     CHEATS_ON_MAX, 8u << 10 },
	{ "picodrive",          NULL,  CHT_MD,      CHEATS_ON_MAX, 64u << 10 },
	{ "mednafen_pce_fast",  NULL,  CHT_PCE,     CHEATS_ON_MAX, 8u << 10 },
	{ "pcsx_rearmed",       NULL,  CHT_PS,      CHEATS_ON_MAX, 2u << 20 },
	{ "arq_n64",            NULL,  CHT_N64,     CHEATS_ON_MAX, 0 },
	{ "yabanjin",           NULL,  CHT_SATURN,  CHEATS_ON_MAX, 0 },
	{ "flycastrophe",       NULL,  CHT_MEMORY,  CHEATS_ON_MAX, 16u << 20 },
	{ "ppsspp",             NULL,  CHT_PSP,     CHEATS_ON_MAX, MEM_ANY },
	{ "dsperate",           NULL,  CHT_DS,      CHEATS_ON_MAX, 0 },
	{ "pokedaisy_ds",       NULL,  CHT_DS,      CHEATS_ON_MAX, 0 },
	{ "fbneo",              NULL,  CHT_FBNEO,   CHEATS_ON_MAX, MEM_ANY },
	{ "mednafen_ngp",       NULL,  CHT_NGP,     CHEATS_ON_MAX, 16u << 10 },
	{ "race",               NULL,  CHT_NGP,     CHEATS_ON_MAX, 16u << 10 },
	{ "arq_atr",            "A2600", CHT_A26,   CHEATS_ON_MAX, 128 },
	{ "arq_atr",            "A7800", CHT_A78,   CHEATS_ON_MAX, 4u << 10 },
	{ "fake08",             NULL,  CHT_LUA,     CHEATS_ON_MAX, 0 },
};

const cheat_core *cheats_core(const char *core, const char *tag)
{
	size_t i;

	if (!core || !tag) return NULL;
	if (!strncmp(core, "fbneo_", 6)) core = "fbneo";   /* the Flip's three builds of it (shelf_core) */
	for (i = 0; i < sizeof CORES / sizeof CORES[0]; i++)
		if (!strcmp(core, CORES[i].name) && (!CORES[i].tag || !strcmp(tag, CORES[i].tag))) return &CORES[i];
	return NULL;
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
		/* GameShark: 01 is a write, 9x one into a bank (mem_code), and
		 * Gambatte takes any other type and does nothing. */
		return (is_shape(s, n, "xxxxxxxx") && s[0] == '0' && s[1] == '1') ||
		       is_shape(s, n, "xxx-xxx-xxx") || is_shape(s, n, "xxx-xxx");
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

/* mGBA reads a GameShark code of any type as 01, which writes into the bank the
 * game has switched in, as its 01 codes do. That is what 9x means for the first
 * 4 KB, and as good as an 01 for bank 1; for the banks after it, it would
 * write into another one. It shows Diatom no memory to do better. */
static bool gb_bank_ok(const char *s, size_t n)
{
	return is_shape(s, n, "xxxxxxxx") && s[0] == '9' &&
	       (toupper((unsigned char)s[6]) == 'C' ? s[1] <= '7' : toupper((unsigned char)s[6]) == 'D' && s[1] <= '1');
}

/* Codes that each stand alone, joined by the file with + or ;. One line each:
 * Snes9x reads only one at a time. All or nothing, because half a cheat is
 * not the cheat its name says. */
static void convert_singles(const cheat_core *core, const char *code, text *t)
{
	const cheat_kind k = core->kind;
	const char *p = code;

	for (;;) {
		char poke[MEM_LINE];
		size_t n;
		bool own;

		p += strspn(p, "+;, \t");
		if (!*p) return;
		n = strcspn(p, "+;, \t");
		own = single_ok(k, p, n) || (k == CHT_GB && !core->mem && gb_bank_ok(p, n));
		if (!own && (!core->mem || !mem_code(k, p, n, poke))) { t->bad = true; return; }
		if (t->n) put(t, "\n", 1);
		put(t, own ? p : poke, own ? n : strlen(poke));
		t->lines++;
		p += n;
	}
}

/* The types PCSX has a case for (libpcsxcore/cheat.h); it takes the others and
 * does nothing. */
static bool ps_type(const char *addr)
{
	static const char types[] = "30 80 10 11 1F 20 21 50 C2 D0 D1 D2 D3 D4 E0 E1 E2 E3";
	size_t i;

	for (i = 0; i < sizeof types; i += 3)
		if (types[i] == toupper((unsigned char)addr[0]) && types[i + 1] == toupper((unsigned char)addr[1])) return true;
	return false;
}

/* Codes of an address and a value, where one may decide the next, so a cheat
 * stays one string - but for the Saturn, whose core reads a single pair and
 * keeps the order. Any spacing in, 12345678+1234+... out: PCSX counts the
 * separators. */
static void convert_pairs(cheat_kind k, const char *code, text *t)
{
	const char *p = code;
	bool any = false, data = false;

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
		if (k == CHT_PS && addr[0] == '0' && !data) continue;
		if (k == CHT_PS && (data ? addr[0] == '0' : !ps_type(addr))) { t->bad = true; return; }
		data = !data && !strncasecmp(addr, "C2", 2);   /* copy: the next line is where to, of any type */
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
static char *convert(const cheat_core *core, const char *code, int *lines)
{
	const cheat_kind k = core->kind;
	text t = { 0 };

	switch (k) {
	case CHT_DS:
		*lines = 1;
		return cheats_ds_code(code);
	case CHT_LUA:
		/* As it is: only Lua can tell what is wrong with it, and the core
		 * turns such a cheat off. */
		t.bad = strlen(code) > LUA_MAX || !strncmp(code, "@poke ", 6);   /* Diatom's own */
		if (code[strspn(code, " \t")]) { put(&t, code, strlen(code)); t.lines = 1; }
		break;
	case CHT_PSP:
		convert_psp(code, &t);
		break;
	case CHT_GBA: case CHT_GBA_CB: case CHT_PS: case CHT_N64: case CHT_SATURN:
		convert_pairs(k, code, &t);
		break;
	default:
		convert_singles(core, code, &t);
	}
	if (t.bad || !t.lines) { free(t.s); return NULL; }
	*lines = t.lines;
	return t.s;
}

/* ---------- the file ------------------------------------------------------- */

bool cheats_find(const char *dir, const char *folder, const char *game, char *out, size_t n)
{
	const char *base = strrchr(game, '/'), *dot;
	int len, i;

	base = base ? base + 1 : game;
	dot = strrchr(base, '.');
	len = dot && dot != base ? (int)(dot - base) : 0;
	{
		const struct { int len; const char *ext; } name[] = {
			{ (int)strlen(base), ".cht" },
			{ len, ".cht" },
			{ len > 3 && !strncasecmp(base + len - 3, ".p8", 3) ? len - 3 : 0, ".cht" },
			{ len, ".ini" },
		};

		for (i = 0; i < 4; i++) {
			if (!name[i].len) continue;
			snprintf(out, n, "%s/%s/%.*s%s", dir, folder, name[i].len, base, name[i].ext);
			if (access(out, R_OK) == 0) return true;
		}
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

/* The place in `at` of the cheat `id`, or the free one where it goes. */
static int *place(const cheat_list *l, unsigned id)
{
	unsigned i = id & (l->places - 1);

	while (l->at[i] && l->e[l->at[i] - 1].id != id) i = (i + 1) & (l->places - 1);
	return &l->at[i];
}

/* Room for one more, in `e` and in `at`, which is kept half empty. */
static bool grow(cheat_list *l)
{
	unsigned places = l->places ? l->places * 2 : 64;
	cheat *e;
	int *at, i;

	if ((unsigned)l->n < l->places / 2) return true;
	if (l->n >= CHEATS_MAX || !(e = realloc(l->e, places / 2 * sizeof *e))) return false;
	l->e = e;
	if (!(at = calloc(places, sizeof *at))) return false;
	free(l->at);
	l->at = at;
	l->places = places;
	for (i = 0; i < l->n; i++) *place(l, l->e[i].id) = i + 1;
	return true;
}

void cheats_add(cheat_list *l, const char *desc, const char *code, int index, char *codes, int n, int group)
{
	cheat c = { .codes = codes, .n = n, .id = hash_of(desc, code), .group = group };
	int *at;

	if (!grow(l) || !(c.desc = clean_desc(desc, index))) { free(codes); return; }
	while (*(at = place(l, c.id))) {
		const cheat *e = &l->e[*at - 1];

		/* The same cheat twice is one. Two that only share a number are
		 * not, which happens among tens of thousands: the next is free. */
		if (!strcmp(e->codes, codes) && (!desc || !*desc || !strcmp(e->desc, c.desc))) {
			free(c.desc);
			free(codes);
			return;
		}
		c.id++;
	}
	l->e[l->n++] = c;
	*at = l->n;
}

typedef struct { char *desc, *code; bool poke, seen; mem_entry mem; } raw;

/* RetroArch's memory entries from *i on that are one cheat: a condition decides
 * about the entry after it, and the database gives a cheat of several entries
 * as "Name", "Name (Continued)", ... The last one's index goes back in *i. All
 * or nothing, as with codes. */
static char *memory_cheat(const raw *r, int top, int *i, const cheat_core *core, int *lines)
{
	static const char more[] = "(Continued)";
	text t = { 0 };
	bool writes = false;
	int at = *i, next;

	for (;; at = next) {
		mem_entry place = r[at].mem;
		const mem_entry *m = &place;
		char line[MEM_LINE];
		size_t len;

		if (mem_place(core->kind, &place) && mem_line(m, core->mem, line)) {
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

	memset(l, 0, sizeof *l);
	if (!(l->core = cheats_core(core, tag)) || !(buf = cheats_read_all(path, &len))) return false;
	for (i = 0; (size_t)i < len; i++) if (!buf[i]) buf[i] = ' ';   /* a binary: no line ends early */

	if ((dot = strrchr(path, '.')) && !strcmp(dot, ".ini")) {
		if (l->core->kind == CHT_FBNEO) ini_load(l, buf, path);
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
		if (*field != '_' || at < 0 || at >= CHEATS_MAX) continue;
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
		/* A heading: there is nothing to say about it. */
		if (!r[i].poke && (!r[i].code || !r[i].code[strspn(r[i].code, "+;, \t")])) continue;
		codes = r[i].poke ? memory_cheat(r, top, &i, l->core, &n) : convert(l->core, r[i].code, &n);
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
	free(l->at);
	memset(l, 0, sizeof *l);
}

/* ---------- on and off ----------------------------------------------------- */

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
	if (!l->e[i].on && l->codes + l->e[i].n > l->core->max) return false;
	l->e[i].on = !l->e[i].on;
	l->e[i].failed = l->e[i].stopped = false;
	l->codes += l->e[i].on ? l->e[i].n : -l->e[i].n;
	for (j = 0; l->e[i].on && l->e[i].group && j < l->n; j++)
		if (j != i && l->e[j].on && l->e[j].group == l->e[i].group) {
			l->e[j].on = false;
			l->codes -= l->e[j].n;
		}
	return true;
}

/* Whether `which`, "0,2", has a number below `line`; those are taken off it. */
static bool named(const char **which, int line)
{
	bool yes = false;
	char *end;

	while (isdigit((unsigned char)**which) && strtol(*which, &end, 10) < line) {
		yes = true;
		*which = end + (*end == ',');
	}
	return yes;
}

bool cheats_failed(cheat_list *l, const char *which, const char *stopped)
{
	int i, line = 0;
	bool more = false;

	for (i = 0; i < l->n; i++) {
		cheat *e = &l->e[i];

		if (!e->sent) continue;
		line += e->n;
		e->failed = named(&which, line);
		if (named(&stopped, line)) { more |= !e->stopped; e->stopped = true; }
	}
	return more;
}

char *cheats_saved(const cheat_list *l)
{
	char *s = malloc((size_t)cheats_on(l) * 9 + 1), *p = s;
	int i;

	if (!s) return NULL;
	*p = '\0';
	for (i = 0; i < l->n; i++)
		if (l->e[i].on && !l->e[i].stopped) p += sprintf(p, "%s%08x", p == s ? "" : ",", l->e[i].id);
	return s;
}

void cheats_restore(cheat_list *l, const char *saved)
{
	const char *p = saved;
	int i;

	for (i = 0; i < l->n; i++) l->e[i].on = false;
	l->codes = 0;
	while (l->n && p && *p) {
		char *end;
		unsigned id = (unsigned)strtoul(p, &end, 16);

		if (end == p) return;
		i = *place(l, id) - 1;
		if (i >= 0 && !l->e[i].on) cheats_toggle(l, i);
		p = *end == ',' ? end + 1 : end;
	}
}

bool cheats_write(cheat_list *l, const char *path)
{
	FILE *f = fopen(path, "we");
	bool ok = f != NULL;
	int i;

	if (!f) return false;
	for (i = 0; i < l->n; i++) {
		l->e[i].sent = l->e[i].on && !l->e[i].stopped;
		if (l->e[i].sent && fprintf(f, "%s\n", l->e[i].codes) < 0) ok = false;
	}
	return fclose(f) == 0 && ok;
}
