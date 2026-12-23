/* SPDX-License-Identifier: MIT */
/* rename_changed (src/atomic.c, plorpos-7ny.48.1): a file rewritten with what it holds already is left alone. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/atomic.h"

static int bad;
static char d[200], p[240], t[250];

static void put(const char *f, const char *s, size_t n)
{
	FILE *o = fopen(f, "wb");

	if (!o || fwrite(s, 1, n, o) != n || fclose(o) != 0) { perror(f); exit(1); }
}

/* path holds a, the temporary b: is path the same file after, and does it hold b? */
static void one(const char *what, const char *a, size_t an, const char *b, size_t bn, bool kept)
{
	static char got[20000];
	struct stat was, is;
	size_t n;
	FILE *f;
	int r;

	put(p, a, an);
	stat(p, &was);
	put(t, b, bn);
	r = rename_changed(t, p);
	f = fopen(p, "rb");
	n = f ? fread(got, 1, sizeof got, f) : 0;
	if (f) fclose(f);
	if (r != 0 || stat(p, &is) != 0 || (is.st_ino == was.st_ino) != kept || n != bn || memcmp(got, b, bn) ||
	    access(t, F_OK) == 0) { printf("FAIL: %s\n", what); bad = 1; }
}

int main(void)
{
	static char a[10000], b[10000];
	struct stat was, is;

	snprintf(d, sizeof d, "%s/samefile-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(d)) { perror(d); return 1; }
	snprintf(p, sizeof p, "%s/f.m3u", d);
	snprintf(t, sizeof t, "%s.new", p);
	memset(a, 'x', sizeof a);
	memcpy(b, a, sizeof b);

	one("same", "#EXTM3U\n", 8, "#EXTM3U\n", 8, true);
	one("same, several blocks", a, sizeof a, b, sizeof b, true);
	one("same, exactly one block", a, 4096, b, 4096, true);
	one("both empty", "", 0, "", 0, true);
	one("one track more", a, 4096, b, 4097, false);
	one("one track less", a, 4097, b, 4096, false);
	one("now empty", a, 10, "", 0, false);
	b[9999] = 'y';
	one("last byte", a, sizeof a, b, sizeof b, false);

	unlink(p);                                       /* missing */
	put(t, "new", 3);
	if (rename_changed(t, p) != 0 || stat(p, &is) != 0 || is.st_size != 3) { puts("FAIL: missing"); bad = 1; }

	if (geteuid() != 0) {                            /* there, but not to be read: replaced */
		put(p, "new", 3);
		put(t, "new", 3);
		stat(p, &was);
		chmod(p, 0);
		if (rename_changed(t, p) != 0 || stat(p, &is) != 0 || is.st_ino == was.st_ino) { puts("FAIL: unreadable"); bad = 1; }
	}
	unlink(p);                                       /* a read that fails (a folder): rename's error, the temporary kept */
	mkdir(p, 0755);
	put(t, "new", 3);
	if (rename_changed(t, p) == 0 || access(t, F_OK) != 0) { puts("FAIL: read error"); bad = 1; }
	unlink(t);
	rmdir(p);
	rmdir(d);
	if (!bad) puts("ok: a file is replaced only when it changes");
	return bad;
}
