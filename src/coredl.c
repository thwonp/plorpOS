/* SPDX-License-Identifier: MIT */
#include "coredl.h"

#if defined(PLATFORM_ANDROID) || defined(ANDROID_HOST_CHECK)
#include "net.h"
#include "plat_tmp.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- SHA-256 (FIPS 180-4) ---------------------------------------------- */

static const uint32_t K[64] = {
	0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
	0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
	0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
	0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
	0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
	0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
	0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
	0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))

static void sha_block(uint32_t *h, const unsigned char *p)
{
	uint32_t w[64], v[8];
	int i;

	for (i = 0; i < 16; i++)
		w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 |
		       (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
	for (; i < 64; i++) {
		uint32_t a = w[i - 15], b = w[i - 2];

		w[i] = w[i - 16] + (ROR(a, 7) ^ ROR(a, 18) ^ a >> 3) + w[i - 7] + (ROR(b, 17) ^ ROR(b, 19) ^ b >> 10);
	}
	memcpy(v, h, sizeof v);
	for (i = 0; i < 64; i++) {
		uint32_t t1 = v[7] + (ROR(v[4], 6) ^ ROR(v[4], 11) ^ ROR(v[4], 25)) +
		              ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
		uint32_t t2 = (ROR(v[0], 2) ^ ROR(v[0], 13) ^ ROR(v[0], 22)) +
		              ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));

		memmove(v + 1, v, 7 * sizeof *v);
		v[4] += t1;
		v[0] = t1 + t2;
	}
	for (i = 0; i < 8; i++) h[i] += v[i];
}

void sha256_init(sha256_ctx *s)
{
	static const uint32_t H[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
	                               0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
	memcpy(s->h, H, sizeof H);
	s->len = 0;
	s->n = 0;
}

void sha256_add(sha256_ctx *s, const void *data, size_t n)
{
	const unsigned char *p = data;

	s->len += n;
	while (n) {
		size_t k = 64 - s->n;

		if (!s->n && n >= 64) { sha_block(s->h, p); p += 64; n -= 64; continue; }
		if (k > n) k = n;
		memcpy(s->buf + s->n, p, k);
		s->n += k; p += k; n -= k;
		if (s->n == 64) { sha_block(s->h, s->buf); s->n = 0; }
	}
}

void sha256_hex(sha256_ctx *s, char out[65])
{
	uint64_t bits = s->len * 8;
	unsigned char pad[72] = { 0x80 }, l[8];
	int i;

	for (i = 0; i < 8; i++) l[i] = (unsigned char)(bits >> (56 - 8 * i));
	sha256_add(s, pad, (s->n < 56 ? 56 : 120) - s->n);
	sha256_add(s, l, 8);
	for (i = 0; i < 8; i++) snprintf(out + i * 8, 9, "%08x", s->h[i]);
}

/* ---- the manifest -------------------------------------------------------- */

static core_row g_core[COREDL_MAX];
static int      g_ncore;
static char     g_base[256], g_dir[384], g_bios[384];

static bool clean_name(const char *s)
{
	return *s && *s != '.' && !strchr(s, '/');
}

int coredl_load(const char *manifest, const char *base_override, const char *cores_dir,
                const char *bios_dir)
{
	char line[1536];
	FILE *f;

	g_ncore = 0;
	g_base[0] = '\0';
	snprintf(g_dir, sizeof g_dir, "%s", cores_dir);
	snprintf(g_bios, sizeof g_bios, "%s", bios_dir);
	if (!(f = fopen(manifest, "r"))) {
		fprintf(stderr, "cores: no %s\n", manifest);
		return 0;
	}
	while (fgets(line, sizeof line, f) && g_ncore < COREDL_MAX) {
		char *fld[9] = { 0 }, *p = line;
		core_row *c = &g_core[g_ncore];
		int n = 0;

		line[strcspn(line, "\r\n")] = '\0';
		if (!line[0] || line[0] == '#') continue;
		while (n < 9) {
			fld[n++] = p;
			if (!(p = strchr(p, '\t'))) break;
			*p++ = '\0';
		}
		if (!strcmp(fld[0], "base")) { snprintf(g_base, sizeof g_base, "%s", n > 1 ? fld[1] : ""); continue; }
		if (n < 6 || !clean_name(fld[0]) || !clean_name(fld[1]) || strlen(fld[5]) != 64) continue;
		memset(c, 0, sizeof *c);
		snprintf(c->id, sizeof c->id, "%s", fld[0]);
		snprintf(c->file, sizeof c->file, "%s", fld[1]);
		snprintf(c->version, sizeof c->version, "%s", fld[2]);
		snprintf(c->url, sizeof c->url, "%s", fld[3]);
		c->size = atoll(fld[4]);
		snprintf(c->sha256, sizeof c->sha256, "%s", fld[5]);
		if (n > 6) snprintf(c->license, sizeof c->license, "%s", fld[6]);
		if (c->size <= 0) continue;
		g_ncore++;
	}
	fclose(f);
	if (base_override && (f = fopen(base_override, "r"))) {
		if (fgets(line, sizeof line, f)) {
			line[strcspn(line, "\r\n \t")] = '\0';
			if (line[0]) snprintf(g_base, sizeof g_base, "%s", line);
		}
		fclose(f);
		fprintf(stderr, "cores: from %s\n", g_base);
	}
	return g_ncore;
}

int coredl_count(void) { return g_ncore; }
const core_row *coredl_at(int i) { return i >= 0 && i < g_ncore ? &g_core[i] : NULL; }

const core_row *coredl_find(const char *id)
{
	for (int i = 0; i < g_ncore; i++)
		if (!strcmp(g_core[i].id, id)) return &g_core[i];
	return NULL;
}

bool coredl_is_assets(const core_row *c)
{
	size_t n = strlen(c->id);

	return n > 7 && !strcmp(c->id + n - 7, "-assets");
}

const core_row *coredl_assets(const core_row *c)
{
	char id[64];

	snprintf(id, sizeof id, "%s-assets", c->id);
	return coredl_find(id);
}

/* What is installed is said by a file beside the core holding its hash, so
 * the answer costs no hashing and goes with the core. */
static void core_path(const core_row *c, const char *tail, char *out, size_t n)
{
	snprintf(out, n, "%s/%s%s", g_dir, c->file, tail);
}

/* What is installed: beside a core, but for files on the card with them, or a
 * new install of the app would not know them. */
static void rec_path(const core_row *c, char *out, size_t n)
{
	if (coredl_is_assets(c)) snprintf(out, n, "%s/.%s.sha256", g_bios, c->file);
	else core_path(c, ".sha256", out, n);
}

core_state coredl_state(const core_row *c)
{
	char p[512], have[80] = "";
	FILE *f;

	core_path(c, "", p, sizeof p);
	if (!coredl_is_assets(c) && access(p, R_OK) != 0) return CORE_NONE;
	rec_path(c, p, sizeof p);
	if ((f = fopen(p, "r"))) {
		if (!fgets(have, sizeof have, f)) have[0] = '\0';
		fclose(f);
	} else if (coredl_is_assets(c)) {
		return CORE_NONE;
	}
	/* The files are on the card, where they can go without the record:
	 * one of them that the core cannot do without says whether they are there. */
	if (!strcmp(c->id, "ppsspp-assets")) {
		snprintf(p, sizeof p, "%s/PPSSPP/ppge_atlas.zim", g_bios);
		if (access(p, R_OK) != 0) return CORE_NONE;
	}
	return strncmp(have, c->sha256, 64) ? CORE_OLD : CORE_OK;
}

bool coredl_remove(const core_row *c)
{
	char p[512];

	const core_row *x = coredl_assets(c);

	if (x) { rec_path(x, p, sizeof p); unlink(p); }
	rec_path(c, p, sizeof p);
	unlink(p);
	core_path(c, "", p, sizeof p);
	if (unlink(p) != 0 && errno != ENOENT) {
		fprintf(stderr, "cores: %s: %s\n", p, strerror(errno));
		return false;
	}
	fprintf(stderr, "cores: %s removed\n", c->id);
	return true;
}

void coredl_tidy(void)
{
	char p[512];

	for (int i = 0; i < g_ncore; i++) { core_path(&g_core[i], ".part", p, sizeof p); unlink(p); }
}

/* ---- a download ---------------------------------------------------------- */

typedef struct { FILE *f; sha256_ctx s; } hashing;

static void fail(core_dl *d, const char *why)
{
	hashing *h = d->hash;

	if (h) { if (h->f) fclose(h->f); free(h); d->hash = NULL; }
	unlink(d->part);
	unlink(d->cfg);
	unlink(d->code);
	d->err = why;
	d->phase = CDL_FAILED;
	fprintf(stderr, "cores: %s: %.*s\n", d->c->id, (int)strcspn(why, "\n"), why);
}

/* Whether `dir`'s storage lacks room for `need` bytes more; then d->msg says so. */
static bool no_room(core_dl *d, const char *dir, long long need)
{
	struct statvfs v;
	long long room;

	if (statvfs(dir, &v) != 0) return false;
	room = (long long)v.f_bavail * (long long)v.f_frsize;
	if (room >= need) return false;
	snprintf(d->msg, sizeof d->msg, "Not enough space\nFree %lld MB and try again", (need - room) / 1000000 + 1);
	return true;
}

/* A fetch that did not end well, by curl's exit status and the server's. */
static const char *fetch_why(core_dl *d, int curl)
{
	int http = 0;
	FILE *f = fopen(d->code, "r");

	if (f) { if (fscanf(f, "%d", &http) != 1) http = 0; fclose(f); }
	fprintf(stderr, "cores: %s: curl %d, http %d\n", d->c->id, curl, http);
	if (curl == 23) return no_room(d, g_dir, d->c->size - d->got + 1000000) ? d->msg : "The download could not be saved\nTry again";
	if (!net_online()) return "No network\nConnect and try again";
	switch (curl) {
	case 6:  return "The server was not found\nCheck the network, then try again";
	case 7: case 28: return "The server does not answer\nTry again later";
	case 18: case 52: case 55: case 56: case 92: return "The connection broke off\nTry again";
	case 35: case 51: case 60: return "No secure connection\nCheck the date and the network";
	case 22:
		if (http == 404 || http == 410) return "The server does not have this file\nUpdate plorp or try again later";
		snprintf(d->msg, sizeof d->msg, "The server refused it (%d)\nTry again later", http);
		return d->msg;
	}
	snprintf(d->msg, sizeof d->msg, "The download failed (%d)\nTry again", curl);
	return d->msg;
}

#define DAMAGED "The file came damaged\nTry again"
#define UNREAD  "The download could not be read\nTry again"
#define UNSAVED "The core could not be saved\nTry again"

bool coredl_start(core_dl *d, const core_row *c)
{
	char url[600];

	memset(d, 0, sizeof *d);
	d->c = c;
	core_path(c, ".part", d->part, sizeof d->part);
	snprintf(d->cfg, sizeof d->cfg, "%s/core-%ld.curl", PLAT_TMP, (long)getpid());
	snprintf(d->code, sizeof d->code, "%s.code", d->cfg);
	snprintf(url, sizeof url, "%s%s", strstr(c->url, "://") ? "" : g_base, c->url);
	mkdir(g_dir, 0755);
	unlink(d->part);
	d->phase = CDL_FETCH;
	if (no_room(d, g_dir, c->size + 1000000)) { fail(d, d->msg); return false; }
	if ((d->pid = net_spawn_get(url, d->part, d->cfg, d->code, 1800)) <= 0) { fail(d, "The download did not start\nTry again"); return false; }
	fprintf(stderr, "cores: %s from %s\n", c->id, url);
	return true;
}

static void fetch_step(core_dl *d)
{
	struct stat st;
	int status;
	pid_t r;

	if (stat(d->part, &st) == 0) d->got = st.st_size;
	r = waitpid(d->pid, &status, WNOHANG);
	if (r == 0) {
		/* A server sending more than was promised is not sending our file. */
		if (d->got > d->c->size) { kill(d->pid, SIGKILL); waitpid(d->pid, &status, 0); fail(d, DAMAGED); }
		return;
	}
	unlink(d->cfg);
	if (r < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) { fail(d, fetch_why(d, r > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1)); return; }
	unlink(d->code);
	if (stat(d->part, &st) != 0 || st.st_size != d->c->size) { fail(d, DAMAGED); return; }
	d->got = st.st_size;
	hashing *h = calloc(1, sizeof *h);
	if (!h || !(h->f = fopen(d->part, "rb"))) { free(h); fail(d, UNREAD); return; }
	sha256_init(&h->s);
	d->hash = h;
	d->phase = CDL_VERIFY;
}

/* What was installed, beside it: never a record of the new file with the old
 * one there, nor the reverse. */
static void record(core_dl *d)
{
	char rec[512], tmp[520];
	FILE *f;

	rec_path(d->c, rec, sizeof rec);
	snprintf(tmp, sizeof tmp, "%s.new", rec);
	if ((f = fopen(tmp, "w"))) {
		fprintf(f, "%s %s\n", d->c->sha256, d->c->version);
		if (fclose(f) == 0) rename(tmp, rec);
	}
	d->phase = CDL_DONE;
	fprintf(stderr, "cores: %s %s installed\n", d->c->id, d->c->version);
}

/* Android's own unzip, which every version the app runs on has. */
static void unpack_begin(core_dl *d)
{
	mkdir(g_bios, 0755);
	d->phase = CDL_UNPACK;
	d->pid = vfork();
	if (d->pid == 0) {
		execlp("unzip", "unzip", "-o", "-q", d->part, "-d", g_bios, (char *)NULL);
		_exit(127);
	}
	if (d->pid < 0) fail(d, "The files could not be unpacked\nTry again");
}

static void unpack_step(core_dl *d)
{
	int status;
	pid_t r = waitpid(d->pid, &status, WNOHANG);

	if (r == 0) return;
	if (r < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		/* A full card is said to be one: they take their own size again at least. */
		fail(d, no_room(d, g_bios, d->c->size) ? d->msg : "The files could not be unpacked\nTry again");
		return;
	}
	unlink(d->part);
	record(d);
}

/* A few MB a step, so the screen keeps drawing. */
static void verify_step(core_dl *d)
{
	static unsigned char buf[256 * 1024];
	char hex[65], to[512], rec[512];
	hashing *h = d->hash;
	size_t n = 0;

	for (int i = 0; i < 12; i++) {
		if (!(n = fread(buf, 1, sizeof buf, h->f))) break;
		sha256_add(&h->s, buf, n);
	}
	if (n) return;
	if (ferror(h->f)) { fail(d, UNREAD); return; }
	sha256_hex(&h->s, hex);
	if (strcmp(hex, d->c->sha256)) { fail(d, DAMAGED); return; }
	rec_path(d->c, rec, sizeof rec);
	if (coredl_is_assets(d->c)) {
		fclose(h->f);
		free(h);
		d->hash = NULL;
		unlink(rec);
		unpack_begin(d);
		return;
	}
	if (fchmod(fileno(h->f), 0444) != 0 || fsync(fileno(h->f)) != 0) { fail(d, UNSAVED); return; }
	core_path(d->c, "", to, sizeof to);
	unlink(rec);
	if (rename(d->part, to) != 0) { fail(d, UNSAVED); return; }
	fclose(h->f);
	free(h);
	d->hash = NULL;
	record(d);
}

void coredl_step(core_dl *d)
{
	if (d->phase == CDL_FETCH) fetch_step(d);
	else if (d->phase == CDL_VERIFY) verify_step(d);
	else if (d->phase == CDL_UNPACK) unpack_step(d);
}

void coredl_cancel(core_dl *d)
{
	int status;

	if (d->phase == CDL_FETCH || d->phase == CDL_UNPACK) { kill(d->pid, SIGKILL); waitpid(d->pid, &status, 0); }
	if (CDL_BUSY(d)) fail(d, "cancelled");
}
#else
typedef int coredl_unused;   /* an empty file is no ISO C */
#endif
