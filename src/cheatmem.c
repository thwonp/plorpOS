/* SPDX-License-Identifier: MIT */
/* Memory entries, RAM codes and FBNeo's cheat files. See cheatmem.h. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cheatmem.h"

/* ---------- memory --------------------------------------------------------- */

bool mem_field(mem_entry *m, const char *field, const char *value)
{
	const struct { const char *name; unsigned *to; } F[] = {
		{ "cheat_type",            &m->type },
		{ "memory_search_size",    &m->size },
		{ "address",               &m->address },
		{ "value",                 &m->value },
		{ "repeat_count",          &m->count },
		{ "repeat_add_to_address", &m->address_step },
		{ "repeat_add_to_value",   &m->value_step },
		{ "address_bit_position",  &m->mask },
	};
	size_t i;

	if (!strcmp(field, "big_endian")) {
		m->big = !strcmp(value, "true") || !strcmp(value, "1");
		return true;
	}
	for (i = 0; i < sizeof F / sizeof F[0]; i++) {
		char *end;

		if (strcmp(field, F[i].name)) continue;
		*F[i].to = (unsigned)strtoul(value, &end, 0);
		if (end == value || *end) m->bad = true;
		if (F[i].to == &m->address) m->placed = true;
		return true;
	}
	return false;
}

bool mem_place(cheat_kind kind, mem_entry *m)
{
	unsigned a = m->address;

	if (kind == CHT_A26) {
		/* 128 bytes at $80. The files count from either. */
		if (a > 0xFF) return false;
		m->address = a & 0x7F;
	} else if (kind == CHT_A78) {
		/* 4 KB at $1800, parts of it seen elsewhere too. */
		if ((a >= 0x40 && a <= 0xFF) || (a >= 0x140 && a <= 0x1FF)) a += 0x2000;
		else if (a >= 0x2800 && a <= 0x2FFF) a -= 0x800;
		if (a < 0x1800 || a > 0x27FF) return false;
		m->address = a - 0x1800;
	}
	return true;
}

bool mem_line(const mem_entry *m, unsigned size, char *out)
{
	unsigned bytes = m->size < 4 ? 1 : m->size == 4 ? 2 : 4;

	if (m->bad || !m->placed || m->type > 7 || m->size > 5 || m->count > 65536 || size < bytes || m->address > size - bytes)
		return false;
	snprintf(out, MEM_LINE, "@poke %u %u %u %u %u %u %u %u %u", m->type, m->size, m->big, m->address, m->value,
	         m->count, m->address_step, m->value_step, m->mask);
	return true;
}

/* n hex digits at s, -1 if they are not. */
static long hex(const char *s, int n)
{
	char d[9];
	int i;

	for (i = 0; i < n; i++) if (!isxdigit((unsigned char)s[i])) return -1;
	memcpy(d, s, (size_t)n);
	d[n] = '\0';
	return strtol(d, NULL, 16);
}

bool mem_code(cheat_kind kind, const char *s, size_t n, char *out)
{
	mem_entry m = MEM_ENTRY;
	long at = -1, value = -1;
	unsigned size = 0;

	if (kind == CHT_SMS && n == 9 && s[4] == '-' && hex(s, 2) == 0 && hex(s, 4) >= 0 && hex(s + 5, 4) >= 0) {
		at = hex(s + 2, 2) << 8 | hex(s + 5, 2);
		value = hex(s + 7, 2);
		if (at < 0xC000) return false;   /* ROM, or the cartridge's RAM */
		at &= 0x1FFF;                    /* 8 KB, seen twice */
		size = 8u << 10;
	} else if (kind == CHT_SNES_GG && n == 8 && hex(s, 6) >= 0) {
		at = hex(s, 6);
		value = hex(s + 6, 2);
		if ((at & 0xFE0000) == 0x7E0000) at &= 0x1FFFF;
		else if (!(at & 0x40E000)) at &= 0x1FFF;   /* the first 8 KB, in most banks */
		else return false;                         /* ROM: nothing to write */
		size = 128u << 10;
	} else if (kind == CHT_GB && n == 8 && s[0] == '9' && s[1] <= '7' && hex(s + 1, 7) >= 0) {
		/* The order of Gambatte's map: C000, bank 1, FF80, the other banks,
		 * which a Game Boy game does not have. */
		const long bank = s[1] - '0';

		at = hex(s + 6, 2) << 8 | hex(s + 4, 2);
		value = hex(s + 2, 2);
		if (at >= 0xFF80 && at < 0xFFFF) at += 0x2000 - 0xFF80;
		else if (at < 0xC000 || at > 0xDFFF) return false;   /* the cartridge, or registers */
		else if (at >= 0xD000 && bank > 1) at += 0x2080 + (bank - 2) * 0x1000 - 0xD000;
		else at -= 0xC000;                                   /* bank 0 is 1 there */
		size = 0x8080;
	} else if (kind == CHT_NGP && n == 7 && s[4] == ':') {
		at = hex(s, 4);
		value = hex(s + 5, 2);
		size = 16u << 10;
	} else if ((kind == CHT_A26 || kind == CHT_A78) && ((n == 7 && s[4] == ':') || (n == 5 && s[2] == ':'))) {
		at = hex(s, (int)n - 3);
		value = hex(s + n - 2, 2);
		size = kind == CHT_A26 ? 128 : 4u << 10;
	}
	if (at < 0 || value < 0) return false;
	m.address = (unsigned)at;
	m.placed = true;
	m.value = (unsigned)value;
	return mem_place(kind, &m) && mem_line(&m, size, out);
}

/* ---------- FBNeo's files --------------------------------------------------
 *
 *   cheat "Infinite Lives"
 *   default 0
 *   0 "Disabled"
 *   1 "Enabled", 0, 0x100123, 0x09
 *
 * After an option's name: a CPU, an address and a byte, over and over. The core
 * takes them as "cpu,address,byte,..." (mk/patches/fbneo-cheats.patch); without
 * the patch it has no use for them. */

#define INI_WRITES 512          /* the core's own bound, an option */
#define INI_DEPTH  2
#define INI_FILES  16           /* included by one, all told: against a file that includes itself */

/* The "quoted" text at *p, ended in place; *p after it. */
static char *quoted(char **p)
{
	char *s = *p + strspn(*p, " \t"), *end;

	if (*s != '"' || !(end = strchr(s + 1, '"'))) return NULL;
	*end = '\0';
	*p = end + 1;
	return s + 1;
}

/* What follows an option's name, in the core's form; NULL if it is not whole. */
static char *ini_writes(const char *p)
{
	char *out = malloc(strlen(p) * 2 + 1), *o = out;
	int n = 0;

	if (!out) return NULL;
	for (;; n++) {
		unsigned long long v;
		char *end;

		p += strspn(p, ", \t\r");
		if (!*p || !strncmp(p, "//", 2)) break;
		v = strtoull(p, &end, 0);
		if (end == p || (*end && !strchr(", \t\r", *end)) ||
		    (n % 3 == 0 && v > 7) || (n % 3 == 1 && (!v || v > 0xFFFFFFFFull)) || (n % 3 == 2 && v > 0xFF)) break;
		o += sprintf(o, n ? ",%llX" : "%llX", v);
		p = end;
	}
	if (!n || n % 3 || n / 3 > INI_WRITES || (*p && strncmp(p, "//", 2))) { free(out); return NULL; }
	return out;
}

typedef struct { char *name; const char *option; char *codes; int options; } ini_cheat;

/* A cheat whose only choice is on or off goes by its own name. */
static void ini_flush(cheat_list *l, ini_cheat *c)
{
	if (c->codes) cheats_add(l, c->name, c->codes, l->n, c->codes, 1, 0);
	c->codes = NULL;
}

static void ini_option(cheat_list *l, ini_cheat *c, const char *option, char *codes, int group)
{
	char desc[512];

	snprintf(desc, sizeof desc, "%s: %s", c->name, option);
	cheats_add(l, desc, codes, l->n, codes, 1, group);
}

static void ini_text(cheat_list *l, char *text, const char *path, int *group, int depth, int *files)
{
	ini_cheat c = { 0 };
	char *p, *next, *q;
	bool other = false;

	for (p = text; p; p = next) {
		next = strchr(p, '\n');
		if (next) *next++ = '\0';
		p += strspn(p, " \t\r\xEF\xBB\xBF");
		if (!strncmp(p, "include", 7) && isspace((unsigned char)p[7])) {
			char file[1024], *more;
			const char *slash = strrchr(path, '/');
			size_t len;

			p += 7;
			ini_flush(l, &c);
			c.name = NULL;
			/* A file beside this one, and no further. */
			if (depth == INI_DEPTH || !(q = quoted(&p)) || strchr(q, '/') || !*files) continue;
			--*files;
			snprintf(file, sizeof file, "%.*s%s.ini", slash ? (int)(slash - path) + 1 : 0, path, q);
			if ((more = cheats_read_all(file, &len))) {
				ini_text(l, more, file, group, depth + 1, files);
				free(more);
			}
		} else if (!strncmp(p, "cheat", 5) && isspace((unsigned char)p[5])) {
			p += 5;
			ini_flush(l, &c);
			c.name = quoted(&p);
			c.options = 0;
			other = false;
			++*group;
		} else if (!strncmp(p, "type", 4) && isspace((unsigned char)p[4])) {
			other = strtol(p + 4, NULL, 0) != 0;   /* written once, or watched: not offered */
		} else if (isdigit((unsigned char)*p) && c.name) {
			long n = strtol(p, &p, 10);
			char *codes, *option = quoted(&p);

			if (!option || (!n && !p[strspn(p, ", \t\r")])) continue;   /* "Disabled" */
			if (!n || other || !(codes = ini_writes(p))) { l->skipped++; continue; }
			if (++c.options == 1) { c.option = option; c.codes = codes; continue; }
			if (c.codes) ini_option(l, &c, c.option, c.codes, *group);
			c.codes = NULL;
			ini_option(l, &c, option, codes, *group);
		}
	}
	ini_flush(l, &c);
}

void ini_load(cheat_list *l, char *text, const char *path)
{
	int group = 0, files = INI_FILES;

	ini_text(l, text, path, &group, 0, &files);
}
