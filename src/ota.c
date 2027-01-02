/* SPDX-License-Identifier: MIT */
/* See ota.h. */
#include "plat_tmp.h"
#include "ota.h"

#ifdef OTA_PORT
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "net.h"
#include "otawarn.h"
#if defined(PLATFORM_ANDROID)
#include "coredl.h"                    /* its SHA-256 */
#else
#include "platform.h"
#endif
#include "rajson.h"
#include "replace.h"

#ifndef TORTOS_VERSION
#define TORTOS_VERSION "0.0"
#endif

#if !defined(PLATFORM_ANDROID)
/* Ten is plenty: a port's newest zip is never further back than that. A card
 * can point the check at a test mirror: one URL in <card>/.ota-url. */
#define OTA_API   "https://api.github.com/repos/thwonp/plorpOS/releases?per_page=10"
#define OTA_PRE   "plorpOS-v"
#define OTA_SUF   "-" OTA_PORT ".zip"
#else
/* The release marked Latest, never a draft or a pre-release: plorp's cores are
 * releases of the same repository, and any page of the list may be all theirs.
 * A test server's address is built in (PD_OTA_URL, docs/building.md) and
 * never read from the device: any app with files access can write to the card,
 * and must not say where updates come from. Without one only https will do. */
#ifdef OTA_TEST_URL
#define OTA_API   OTA_TEST_URL
#define OTA_WEB   ""
#else
#define OTA_API   "https://api.github.com/repos/thwonp/plorp-android/releases/latest"
#define OTA_WEB   "https://"
#endif
#define OTA_PRE   "plorp-v"
#define OTA_SUF   ".apk"
#define OTA_KEPT  PLAT_TMP "/plorp-update.kept"
#endif
#define REL_JSON  PLAT_TMP "/plorpos-ota-releases.json"
#define SUMS_TMP  PLAT_TMP "/plorpos-ota-SHA256SUMS"
#define STATE     PLAT_TMP "/plorpos-ota.state"
#define CFG       PLAT_TMP "/plorpos-ota.curl"
#define MARGIN_MB 64

/* Dotted numbers, compared as numbers: 1.10 is newer than 1.9, 1.9.1 than 1.9. */
static int ver_cmp(const char *a, const char *b)
{
	for (;;) {
		char *ea, *eb;
		long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);

		if (x != y) return x < y ? -1 : 1;
		if (*ea != '.' && *eb != '.') return 0;
		a = *ea == '.' ? ea + 1 : ea;
		b = *eb == '.' ? eb + 1 : eb;
	}
}

#if defined(PLATFORM_ANDROID)
typedef struct { FILE *f; sha256_ctx s; } hashing;

/* The download and all that belongs to it. */
static void drop(ota_job *j)
{
	hashing *h = j->hash;

	if (h) { fclose(h->f); free(h); j->hash = NULL; }
	unlink(OTA_APK ".part");
	unlink(OTA_APK);
	unlink(OTA_KEPT);
}
#endif

static void fail(ota_job *j, const char *why)
{
#if defined(PLATFORM_ANDROID)
	drop(j);
#endif
	snprintf(j->err, sizeof j->err, "%s", why);
	j->phase = OTA_ERROR;
	fprintf(stderr, "ota: %s\n", why);
}

#if !defined(PLATFORM_ANDROID)
static unsigned now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static void dir_path(char *out, size_t n, const char *leaf)
{
	snprintf(out, n, "%s/.ota%s%s", P_CARD, leaf[0] ? "/" : "", leaf);
}
#endif

static bool get(ota_job *j, const char *url, const char *out, int timeout_s)
{
	j->pid = net_spawn_get(url, out, CFG, NULL, timeout_s);
	return j->pid > 0;
}

/* -1 still running, else curl's exit status. */
static int reap(ota_job *j)
{
	int st;
	pid_t r;

	if (j->pid <= 0) return 1;
	r = waitpid(j->pid, &st, WNOHANG);
	if (r == 0) return -1;
	j->pid = 0;
	unlink(CFG);
	return (r > 0 && WIFEXITED(st)) ? WEXITSTATUS(st) : 1;
}

#if !defined(PLATFORM_ANDROID)
/* plorpOS/ota.sh in the background, never waited for: the menu stays live
 * and the script reports through STATE. */
static void script(const char *a1, const char *a2, const char *a3)
{
	char sh[512];
	pid_t p;

	snprintf(sh, sizeof sh, "%s/ota.sh", P_ROOT);
	p = fork();
	if (p == 0) {
		if (fork() == 0) {
			int fd = open("/dev/null", O_RDWR);

			if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); close(fd); }
			setsid();
			execl("/bin/sh", "sh", sh, a1, P_CARD, a2, a3, (char *)NULL);
			_exit(127);
		}
		_exit(0);
	}
	if (p > 0) waitpid(p, NULL, 0);
}
#endif

void ota_check(ota_job *j)
{
	char url[512];

	ota_cancel(j);
	memset(j, 0, sizeof *j);
	snprintf(url, sizeof url, "%s", OTA_API);
#if !defined(PLATFORM_ANDROID)
	char over[600];
	FILE *f;

	snprintf(over, sizeof over, "%s/.ota-url", P_CARD);
	if ((f = fopen(over, "r"))) {
		if (fgets(url, sizeof url, f)) url[strcspn(url, "\r\n")] = '\0';
		fclose(f);
		fprintf(stderr, "ota: checking the test mirror %s\n", url);
	}
#endif
	unlink(REL_JSON);
	if (!get(j, url, REL_JSON, 30)) { fail(j, "fetch"); return; }
	j->phase = OTA_CHECKING;
}

/* The newest release that is neither a draft nor a pre-release and has this
 * port's zip. GitHub lists them newest first. The warning (otawarn.h) is the
 * first one in any such release newer than this build, so a device skipping
 * v2.1 for v2.1.1 still hears v2.1's. Release bodies are read from their
 * first OTA_BODY bytes: the line goes at the top. */
#define OTA_BODY 8192

static void pick(ota_job *j)
{
	static const char pre[] = OTA_PRE, suf[] = OTA_SUF;
	char *text = NULL, name[96], ver[24], *body = NULL;
	long len;
	jsv root, it = {0}, rel, v, assets, ai, as;
	FILE *f = fopen(REL_JSON, "rb");

	if (f && fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && len < (4 << 20)
	    && fseek(f, 0, SEEK_SET) == 0 && (text = malloc((size_t)len + 3))
	    && fread(text + 1, 1, (size_t)len, f) == (size_t)len) {
		/* One release alone (releases/latest) is a list of one. */
		text[0] = text[1] == '{' ? '[' : ' ';
		text[++len] = text[1] == '{' ? ']' : ' ';
		text[++len] = '\0';
	} else {
		free(text);
		text = NULL;
	}
	if (f) fclose(f);
	unlink(REL_JSON);
	if (!text) { fail(j, "fetch"); return; }
	body = malloc(OTA_BODY);       /* NULL: no warnings, nothing else changes */

	root = js_root(text, (size_t)len);
	while (js_next(root, &it, &rel)) {
		bool zip = false;
		char sums[sizeof j->sums_url] = "", url[sizeof j->url] = "", cname[sizeof j->name] = "";
		char sum[72] = "";
		long long size = 0;

		if (js_member(rel, "draft", &v) && js_is_true(v)) continue;
		if (js_member(rel, "prerelease", &v) && js_is_true(v)) continue;
		if (!js_member(rel, "assets", &assets)) continue;
		ai = (jsv){0};
		while (js_next(assets, &ai, &as)) {
			size_t n;

			if (!js_member(as, "name", &v) || !js_str(v, name, sizeof name)) continue;
			n = strlen(name);
			if (!strcmp(name, "SHA256SUMS")) {
				if (js_member(as, "browser_download_url", &v))
					js_str(v, sums, sizeof sums);
				continue;
			}
			if (zip || n <= sizeof pre - 1 + sizeof suf - 1 || strncmp(name, pre, sizeof pre - 1)
			    || strcmp(name + n - (sizeof suf - 1), suf))
				continue;
			n -= sizeof pre - 1 + sizeof suf - 1;
			if (n >= sizeof ver || memchr(name + sizeof pre - 1, '-', n)) continue;
			memcpy(ver, name + sizeof pre - 1, n);
			ver[n] = '\0';
			if (!js_member(as, "browser_download_url", &v) || !js_str(v, url, sizeof url))
				continue;
			snprintf(cname, sizeof cname, "%s", name);
			size = js_member(as, "size", &v) ? js_int(v) : 0;
			if (js_member(as, "digest", &v)) js_str(v, sum, sizeof sum);
			zip = true;
		}
		if (!zip) continue;
		if (!j->name[0]) {                           /* the release to install */
			snprintf(j->name, sizeof j->name, "%s", cname);
			snprintf(j->ver, sizeof j->ver, "%s", ver);
			snprintf(j->url, sizeof j->url, "%s", url);
			snprintf(j->sums_url, sizeof j->sums_url, "%s", sums);
			j->size = size;
			/* Android's; the others have SHA256SUMS. */
			if (!strncmp(sum, "sha256:", 7) && strspn(sum + 7, "0123456789abcdef") == 64)
				snprintf(j->sum, sizeof j->sum, "%.64s", sum + 7);
		}
		/* Only what this build would be updating past; older ones end the scan. */
		if (ver_cmp(ver, TORTOS_VERSION) <= 0 || j->warn[0]) break;
		if (body && js_member(rel, "body", &v) && js_str(v, body, OTA_BODY))
			otawarn_find(body, j->warn, sizeof j->warn);
	}
	free(body);
	free(text);
	if (!j->name[0] || ver_cmp(j->ver, TORTOS_VERSION) <= 0) {
		fprintf(stderr, "ota: up to date (v%s; newest with a %s file: %s)\n",
		        TORTOS_VERSION, OTA_PORT, j->name[0] ? j->ver : "none");
		j->phase = OTA_UPTODATE;
		return;
	}
#if defined(PLATFORM_ANDROID)
	if (!j->sum[0] || j->size <= 0 || strncmp(j->url, OTA_WEB, sizeof OTA_WEB - 1)) { fail(j, "fetch"); return; }
#else
	if (!j->sums_url[0] || j->size <= 0) { fail(j, "fetch"); return; }
#endif
	fprintf(stderr, "ota: v%s available (%lld bytes)%s\n", j->ver, j->size, j->warn[0] ? ", with a warning" : "");
#if !defined(PLATFORM_ANDROID)
	char path[600];

	/* Downloaded and unpacked already, then left for later: ready as it is. */
	dir_path(path, sizeof path, "ready");
	if ((f = fopen(path, "r"))) {
		char l1[64] = "", l2[32] = "";

		if (fgets(l1, sizeof l1, f) && fgets(l2, sizeof l2, f)) {
			l2[strcspn(l2, "\n")] = '\0';
			if (!strcmp(l2, j->ver)) { fclose(f); j->phase = OTA_READY; return; }
		}
		fclose(f);
	}
#endif
	j->phase = OTA_FOUND;
}

/* Android: the download, the installer's copy of it, and what it unpacks. */
int ota_need_mb(const ota_job *j)
{
	return (int)(j->size * 4 / 1048576) + MARGIN_MB;
}

#if defined(PLATFORM_ANDROID)

void ota_download(ota_job *j)
{
	struct statvfs s;

	if (j->phase != OTA_FOUND) return;
	if (statvfs(PLAT_TMP, &s) != 0
	    || (long long)s.f_bavail * (long long)s.f_frsize / 1048576 < ota_need_mb(j)) {
		fail(j, "space");
		return;
	}
	drop(j);
	/* An hour at most: a slow network is slow, and B stops it. */
	if (!get(j, j->url, OTA_APK ".part", 3600)) { fail(j, "fetch"); return; }
	j->got = 0;
	j->phase = OTA_FETCHING;
}

static void stage(ota_job *j)
{
	hashing *h = calloc(1, sizeof *h);

	if (!h || !(h->f = fopen(OTA_APK, "rb"))) { free(h); fail(j, "failed"); return; }
	sha256_init(&h->s);
	j->hash = h;
	j->verifying = true;
	j->phase = OTA_STAGING;
}

void ota_poll(ota_job *j)
{
	static unsigned char buf[256 * 1024];
	hashing *h = j->hash;
	struct stat st;
	char hex[65];
	size_t n = 0;
	int rc;

	if (j->phase == OTA_CHECKING) {
		if ((rc = reap(j)) < 0) return;
		if (rc != 0) { fail(j, "fetch"); return; }
		pick(j);
	} else if (j->phase == OTA_FETCHING) {
		if (stat(OTA_APK ".part", &st) == 0) j->got = st.st_size;
		/* More than was promised is not our file. */
		if (j->got > j->size) { ota_cancel(j); fail(j, "checksum"); return; }
		if ((rc = reap(j)) < 0) return;
		if (rc != 0) { fail(j, rc == 23 ? "space" : "fetch"); return; }      /* 23: curl could not write */
		if (stat(OTA_APK ".part", &st) != 0 || st.st_size != j->size) { fail(j, "checksum"); return; }
		if (replace_file(OTA_APK ".part", OTA_APK) != 0) { fail(j, "failed"); return; }
		stage(j);
	} else if (j->phase == OTA_STAGING) {
		/* A few MB a call, so the screen keeps drawing. */
		for (int i = 0; i < 12 && (n = fread(buf, 1, sizeof buf, h->f)); i++) sha256_add(&h->s, buf, n);
		if (n) return;
		if (ferror(h->f)) { fail(j, "failed"); return; }
		sha256_hex(&h->s, hex);
		if (strcmp(hex, j->sum)) { fail(j, "checksum"); return; }
		fclose(h->f);
		free(h);
		j->hash = NULL;
		j->phase = OTA_READY;
	}
}

void ota_cancel(ota_job *j)
{
	if (j->pid > 0) {
		kill(j->pid, SIGKILL);
		waitpid(j->pid, NULL, 0);
		j->pid = 0;
		unlink(CFG);
	}
	unlink(REL_JSON);
	drop(j);
	j->phase = OTA_IDLE;
}

void ota_keep(const ota_job *j)
{
	FILE *f = fopen(OTA_KEPT, "w");

	if (!f) return;
	fprintf(f, "%s %s\n", j->ver, j->sum);
	fclose(f);
}

/* What ota_keep wrote, if it is of use to this build. */
static bool kept(ota_job *j)
{
	FILE *f = fopen(OTA_KEPT, "r");
	bool ok;

	memset(j, 0, sizeof *j);
	if (!f) return false;
	ok = fscanf(f, "%23s %64s", j->ver, j->sum) == 2 && ver_cmp(j->ver, TORTOS_VERSION) > 0;
	fclose(f);
	return ok && access(OTA_APK, R_OK) == 0;
}

bool ota_kept(bool allowed)
{
	ota_job j;

	if (kept(&j) && allowed) return true;
	drop(&j);
	return false;
}

bool ota_resume(ota_job *j)
{
	if (!kept(j)) return false;
	unlink(OTA_KEPT);
	stage(j);
	return true;
}

void ota_boot(void) {}

#else

void ota_download(ota_job *j)
{
	struct statvfs s;
	char path[600];

	if (j->phase != OTA_FOUND) return;
	if (statvfs(P_CARD, &s) != 0
	    || (long long)s.f_bavail * (long long)s.f_frsize / 1048576 < ota_need_mb(j)) {
		fail(j, "space");
		return;
	}
	/* An update downloaded or unpacked before and never installed: gone. Its marker first, off the card before the
	 * files are: a power cut in between must not leave half an update marked ready (plorpos-0spp.71). */
	dir_path(path, sizeof path, "ready");
	if (unlink(path) == 0) sync();
	else if (errno != ENOENT) { fail(j, "failed"); return; }
	dir_path(path, sizeof path, "");
	if (access(path, F_OK) == 0) {
		char cmd[700];

		snprintf(cmd, sizeof cmd, "rm -rf '%s'", path);
		if (system(cmd) != 0) { fail(j, "failed"); return; }
	}
	if (mkdir(path, 0755) != 0) { fail(j, "failed"); return; }
	unlink(SUMS_TMP);
	if (!get(j, j->sums_url, SUMS_TMP, 30)) { fail(j, "fetch"); return; }
	j->step = 0;
	j->got = 0;
	j->phase = OTA_FETCHING;
}

/* The zip's line in SHA256SUMS: "<64 hex>  <name>". */
static bool find_sum(ota_job *j)
{
	char line[256];
	FILE *f = fopen(SUMS_TMP, "r");
	bool ok = false;

	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		char *n = line + 64;

		line[strcspn(line, "\r\n")] = '\0';
		if (strlen(line) < 66) continue;
		while (*n == ' ' || *n == '*') n++;
		if (strcmp(n, j->name)) continue;
		memcpy(j->sum, line, 64);
		j->sum[64] = '\0';
		ok = strspn(j->sum, "0123456789abcdef") == 64;
		break;
	}
	fclose(f);
	unlink(SUMS_TMP);
	return ok;
}

void ota_poll(ota_job *j)
{
	char zip[600], part[620];
	unsigned now;
	int rc;

	switch (j->phase) {
	case OTA_CHECKING:
		if ((rc = reap(j)) < 0) return;
		if (rc != 0) { fail(j, "fetch"); return; }
		pick(j);
		return;
	case OTA_FETCHING:
		dir_path(zip, sizeof zip, j->name);
		snprintf(part, sizeof part, "%s.part", zip);
		now = now_ms();
		if (j->step == 1 && now - j->last_ms >= 250) {
			struct stat st;

			j->last_ms = now;
			if (stat(part, &st) == 0) j->got = st.st_size;
		}
		if ((rc = reap(j)) < 0) return;
		if (rc != 0) { unlink(part); fail(j, "fetch"); return; }
		if (j->step == 0) {
			if (!find_sum(j)) { fail(j, "fetch"); return; }
			/* An hour at most: a slow network is slow, and B stops it. */
			if (!get(j, j->url, part, 3600)) { fail(j, "fetch"); return; }
			j->step = 1;
			return;
		}
		if (replace_file(part, zip) != 0) { unlink(part); fail(j, "failed"); return; }
		j->got = j->size;
		unlink(STATE);
		script("stage", zip, j->sum);
		j->verifying = true;
		j->phase = OTA_STAGING;
		return;
	case OTA_STAGING: {
		char l[96] = "";
		FILE *f;

		now = now_ms();
		if (now - j->last_ms < 250) return;
		j->last_ms = now;
		if (!(f = fopen(STATE, "r"))) return;
		if (!fgets(l, sizeof l, f)) l[0] = '\0';
		fclose(f);
		l[strcspn(l, "\n")] = '\0';
		if (!strncmp(l, "unpack ", 7)) {
			j->verifying = false;
			sscanf(l + 7, "%d %d", &j->done, &j->total);
		} else if (!strncmp(l, "ready", 5)) {
			j->phase = OTA_READY;
		} else if (!strncmp(l, "error ", 6)) {
			fail(j, !strcmp(l + 6, "space") ? "space" : !strcmp(l + 6, "checksum") ? "checksum"
			        : !strcmp(l + 6, "unpack") ? "unpack" : "failed");
		}
		return;
	}
	default:
		return;
	}
}

void ota_cancel(ota_job *j)
{
	char zip[600], part[620];

	if (j->pid > 0) {
		kill(j->pid, SIGKILL);
		waitpid(j->pid, NULL, 0);
		j->pid = 0;
		unlink(CFG);
	}
	if (j->phase == OTA_FETCHING && j->name[0]) {
		dir_path(zip, sizeof zip, j->name);
		snprintf(part, sizeof part, "%s.part", zip);
		unlink(part);
		unlink(zip);
		dir_path(zip, sizeof zip, "");
		rmdir(zip);
	}
	if (j->phase == OTA_CHECKING) unlink(REL_JSON);
	j->phase = OTA_IDLE;
}

void ota_boot(void)
{
	char prev[600];

	snprintf(prev, sizeof prev, "%s/plorpOS.prev", P_CARD);
	if (access(prev, F_OK) != 0) return;
	fprintf(stderr, "ota: v%s started; removing the previous version\n", TORTOS_VERSION);
	script("ok", NULL, NULL);
}

void ota_keep(const ota_job *j) { (void)j; }
bool ota_kept(bool allowed)     { (void)allowed; return false; }
bool ota_resume(ota_job *j)     { (void)j; return false; }

#endif

#else

void ota_check(ota_job *j)    { j->phase = OTA_ERROR; }
void ota_download(ota_job *j) { (void)j; }
void ota_poll(ota_job *j)     { (void)j; }
void ota_cancel(ota_job *j)   { j->phase = OTA_IDLE; }
int  ota_need_mb(const ota_job *j) { (void)j; return 0; }
void ota_keep(const ota_job *j) { (void)j; }
bool ota_kept(bool allowed)     { (void)allowed; return false; }
bool ota_resume(ota_job *j)     { (void)j; return false; }
void ota_boot(void) {}

#endif
