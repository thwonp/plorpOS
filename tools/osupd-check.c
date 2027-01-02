/* SPDX-License-Identifier: MIT */
/* The system's update (plorpos-1g08): src/osupd.c's rules, then src/ota.c's own
 * steps as an H700 on a card in a temporary folder, with the downloads copied
 * from files. What matters most: BaseOS installs any .bosupd on the card's
 * root, so only Restart may leave one there. */
#define TORTOS_PLATFORM_H          /* platform.h needs SDL: what ota.c uses of it */
#define PLATFORM_H700
#define TORTOS_VERSION "2.1.3"
#include <stdbool.h>
static const char *P_CARD, *P_ROOT;
static int g_pct = 80;
static bool g_charging;
static bool plat_battery(int *pct, bool *charging) { *pct = g_pct; *charging = g_charging; return g_pct >= 0; }
#include "../src/ota.h"
static char g_release[300];
#undef OTA_OS_RELEASE
#define OTA_OS_RELEASE g_release
#include "../src/ota.c"

static int fails;
static void ck(int c, const char *w) { if (!c) { printf("  FAIL %s\n", w); fails++; } }

/* --- the network: the job's URLs, answered from files */
static char T[200], g_list[300], g_rel[300], g_file[300];
static int g_gets;

int net_spawn_get(const char *url, const char *out, const char *cfg, int timeout_s)
{
	const char *from = strstr(url, "/releases?") ? g_list : strstr(url, "/releases/tags/v1.7.2") ? g_rel : g_file;
	pid_t p = fork();

	(void)cfg; (void)timeout_s;
	g_gets++;
	if (p == 0) { execlp("cp", "cp", from, out, (char *)NULL); _exit(127); }
	return p;
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f || fputs(text, f) < 0 || fclose(f) != 0) { perror(path); exit(1); }
}

static bool on_card(const char *name)
{
	char p[600];

	snprintf(p, sizeof p, "%s/%s", P_CARD, name);
	return access(p, F_OK) == 0;
}

static void run(ota_job *j, ota_phase while_a, ota_phase while_b)
{
	for (int i = 0; i < 1000 && (j->phase == while_a || j->phase == while_b); i++) { ota_poll(j); usleep(5000); }
}

#define UPD "baseos-rg34xxsp-1.7.2.bosupd"
#define DL  "https://github.com/pvaibhav/BaseOS/releases/download/v1.7.2/"

static void release(const char *name, const char *url, const char *digest)
{
	char t[1500];

	snprintf(t, sizeof t, "{\"tag_name\":\"v1.7.2\",\"assets\":["
	         "{\"name\":\"baseos-rg34xx-1.7.2.bosupd\",\"size\":9,\"digest\":\"sha256:00\",\"browser_download_url\":\"" DL "x\"},"
	         "{\"name\":\"%s\",\"size\":7,%s\"browser_download_url\":\"%s\"}]}", name, digest, url);
	put(g_rel, t);
}

static void list(const char *ver, const char *line)
{
	char t[1500];

	snprintf(t, sizeof t, "[{\"tag_name\":\"plorpos-v9\",\"prerelease\":true,\"body\":\"<!-- plorpos-os: baseos=v9.9 -->\",\"assets\":[]},"
	         "{\"tag_name\":\"plorpos-v%s\",\"draft\":false,\"prerelease\":false,\"body\":\"%s\\r\\n## Notes\",\"assets\":["
	         "{\"name\":\"SHA256SUMS\",\"size\":1,\"browser_download_url\":\"https://x/S\"},"
	         "{\"name\":\"plorpOS-v%s-h700.zip\",\"size\":5,\"browser_download_url\":\"https://x/z\"}]}]", ver, line, ver);
	put(g_list, t);
}

static void installed(const char *build)
{
	char t[200];

	snprintf(t, sizeof t, "BASEOS=1\nBASEOS_BUILD=%s\nBASEOS_TARGET=rg34xxsp\nBASEOS_MODEL=\"RG34XX SP\"\n", build);
	put(g_release, t);
}

/* A check run to its answer. */
static ota_phase check(ota_job *j)
{
	ota_check(j);
	run(j, OTA_CHECKING, OTA_CHECKING);
	return j->phase;
}

#define LINE "<!-- plorpos-os: baseos=v1.7.2 basedos=v0.1.0-rc.2 -->"
#define SUM  "239f59ed55e737c77147cf55ad0c1b030b6d7ee748a7426952f9b852d5a935e5"   /* "payload" */
#define DIG  "\"digest\":\"sha256:" SUM "\","

static void flow(void)
{
	static ota_job j;
	char cmd[300], card[260], p[600];

	snprintf(T, sizeof T, "%s/osupd-check.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(T)) { perror(T); exit(1); }
	snprintf(card, sizeof card, "%s/card", T);
	mkdir(card, 0755);
	P_CARD = P_ROOT = card;
	if (!freopen("/dev/null", "w", stderr)) exit(1);      /* ota.c's own log */
	snprintf(g_release, sizeof g_release, "%s/baseos-release", T);
	snprintf(g_list, sizeof g_list, "%s/list.json", T);
	snprintf(g_rel, sizeof g_rel, "%s/rel.json", T);
	snprintf(g_file, sizeof g_file, "%s/file", T);
	put(g_file, "payload");
	release(UPD, DL UPD, DIG);
	installed("v1.4.0");

	/* What is offered */
	list("2.1.4", LINE);
	ck(check(&j) == OTA_FOUND && !j.os && !strcmp(j.ver, "2.1.4") && !strcmp(j.what, "plorpOS"), "a newer plorpOS goes first");
	list("2.1.3", "## No line");
	g_gets = 0;
	ck(check(&j) == OTA_UPTODATE && g_gets == 1, "no line: no offer, the system's release not asked for");
	list("2.1.3", "<!-- plorpos-os: basedos=v0.1.0 -->");
	ck(check(&j) == OTA_UPTODATE, "a line without this system: no offer");
	list("2.1.3", LINE);
	g_gets = 0;
	ck(check(&j) == OTA_FOUND && j.os && !strcmp(j.from, "1.4.0") && !strcmp(j.ver, "1.7.2") && !strcmp(j.name, UPD)
	   && j.size == 7 && g_gets == 2, "approved and newer: offered, two requests");
	ck(ota_need_mb(&j) == MARGIN_MB, "room for the file and the margin");
	installed("v1.7.2");
	ck(check(&j) == OTA_UPTODATE, "installed already: no offer");
	installed("v1.7.3");
	ck(check(&j) == OTA_UPTODATE, "a newer one installed: no offer");
	installed("v1.4.0-3-gabc1234");
	ck(check(&j) == OTA_UPTODATE, "a development build: no offer");
	unlink(g_release);
	ck(check(&j) == OTA_UPTODATE, "no release file: no offer");
	installed("v1.4.0");
	release(UPD, DL UPD, "");
	ck(check(&j) == OTA_ERROR && !strcmp(j.err, "fetch"), "no digest: an error");
	release("baseos-rg40xxv-1.7.2.bosupd", DL "baseos-rg40xxv-1.7.2.bosupd", DIG);
	ck(check(&j) == OTA_UPTODATE, "nothing for this device: no offer");
	put(g_rel, "not json");
	ck(check(&j) == OTA_ERROR && !strcmp(j.err, "fetch"), "a broken answer: an error");
	release(UPD, DL UPD, DIG);

	/* Battery */
	g_pct = 49;
	check(&j); ota_download(&j);
	ck(j.phase == OTA_ERROR && !strcmp(j.err, "battery") && !on_card(".ota"), "49 %: refused before the download");
	g_pct = -1;
	check(&j); ota_download(&j);
	ck(j.phase == OTA_ERROR && !strcmp(j.err, "battery"), "battery unknown: refused");
	g_pct = 10; g_charging = true;
	check(&j); ota_download(&j);
	ck(j.phase == OTA_FETCHING, "10 % on the charger: goes on");

	/* Every way out before Restart */
	ota_cancel(&j);
	ck(!on_card(UPD) && !on_card(".ota"), "canceled while downloading: nothing left");
	check(&j); ota_download(&j); run(&j, OTA_FETCHING, OTA_FETCHING);
	ck(j.phase == OTA_STAGING && !on_card(UPD), "downloaded: not on the root");
	ota_cancel(&j);
	ck(!on_card(UPD) && !on_card(".ota"), "canceled while checking it: nothing left");
	check(&j); ota_download(&j); run(&j, OTA_FETCHING, OTA_STAGING);
	ck(j.phase == OTA_READY && !on_card(UPD) && on_card(".ota/" UPD ".part"), "ready: still not on the root");
	os_boot();
	ck(!on_card(UPD), "power cut when ready: nothing on the root");
	ota_cancel(&j);
	ck(!on_card(UPD) && !on_card(".ota") && !ota_os_install(&j) && !on_card(UPD), "Cancel at the restart: nothing left");
	put(g_file, "damaged");
	check(&j); ota_download(&j); run(&j, OTA_FETCHING, OTA_STAGING);
	ck(j.phase == OTA_ERROR && !strcmp(j.err, "checksum") && !on_card(UPD) && !on_card(".ota"), "damaged: nothing left");
	put(g_file, "payload");

	/* Restart */
	check(&j); ota_download(&j); run(&j, OTA_FETCHING, OTA_STAGING);
	ck(ota_os_install(&j) && on_card(UPD) && on_card(".ota/os") && !on_card(".ota/" UPD ".part"), "Restart: on the root, under its own name");
	os_boot();
	ck(!on_card(UPD) && !on_card(".ota"), "the system left it: removed at the next start");
	snprintf(p, sizeof p, "%s/%s", card, UPD);
	put(p, "the owner's own");
	os_boot();
	ck(on_card(UPD), "a file the player put there stays");

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", T);
	if (system(cmd) != 0) fails++;
}

static bool newer(const char *a, const char *b) { return osupd_newer(a, b, "0"); }

int main(void)
{
	char o[OSUPD_TAG_MAX];

	/* The line */
	ck(osupd_tag(LINE, "baseos", o) && !strcmp(o, "v1.7.2"), "baseos");
	ck(osupd_tag("## x\n" LINE "\nmore", "basedos", o) && !strcmp(o, "v0.1.0-rc.2"), "basedos, not at the top");
	ck(osupd_tag("<!--plorpos-os:baseos=v1.7.2-->", "baseos", o) && !strcmp(o, "v1.7.2"), "no spaces");
	ck(osupd_tag("<!-- plorpos-warn: a -->\n" LINE, "baseos", o), "after the warning");
	ck(!osupd_tag(NULL, "baseos", o) && !osupd_tag("", "baseos", o), "no body");
	ck(!osupd_tag("plorpos-os: baseos=v1.7.2", "baseos", o), "not in a comment");
	ck(!osupd_tag("<!-- plorpos-os: baseos=v1.7.2", "baseos", o), "never closed");
	ck(!osupd_tag("<!-- plorpos-os: basedos=v1 -->", "baseos", o), "not this system");
	ck(!osupd_tag("<!-- plorpos-os: xbaseos=v1 baseos2=v2 -->", "baseos", o), "only the whole name");
	ck(!osupd_tag("<!-- plorpos-os: baseos= -->", "baseos", o), "empty tag");
	ck(!osupd_tag("<!-- plorpos-os: baseos=v1/../../x -->", "baseos", o), "a slash");
	ck(!osupd_tag("<!-- plorpos-os: baseos=v1.7.2 basedos=v1?x -->", "baseos", o) && !o[0], "bad characters anywhere: none of it");
	ck(!osupd_tag("<!-- plorpos-os: baseos=v1.7.2\nbasedos=v1 -->", "baseos", o), "two lines");
	ck(!osupd_tag("<!-- plorpos-os: baseos=v1.7.2.3.4.5.6.7.8.9.10.11.12.13.14 -->", "baseos", o), "too long");

	/* Versions */
	ck(newer("v1.7.2", "v1.4.0") && newer("v1.10.0", "v1.9.9") && newer("v2.0", "v1.99.99"), "numbers");
	ck(!newer("v1.4.0", "v1.7.2") && !newer("v1.7.2", "v1.7.2") && !newer("v1.7", "v1.7.0"), "older or equal");
	ck(newer("v0.1.0-rc.2", "v0.1.0-rc.1") && !newer("v0.1.0-rc.1", "v0.1.0-rc.2"), "rc.1 < rc.2");
	ck(newer("v0.1.0", "v0.1.0-rc.2") && !newer("v0.1.0-rc.2", "v0.1.0") && !newer("v0.1.0-rc.2", "v0.1.0-rc.2"), "rc < release");
	ck(newer("v0.1.0-rc.10", "v0.1.0-rc.9") && newer("v0.1.1-rc.1", "v0.1.0"), "rc.9 < rc.10, 0.1.0 < 0.1.1-rc.1");
	ck(newer("v0.1.0-rc.1", "v0.1.0-pre.9") && newer("v0.1.0-rc.1.1", "v0.1.0-rc.1"), "words, and a longer suffix");
	ck(!newer("v1.8.0", "v1.7.2-3-gabc1234") && !newer("v1.8.0", "v1.7.2-dirty") && !newer("v1.8.0", "v1.7.2-rc.1-dirty"), "development builds");
	ck(!newer("v1.8.0", "") && !newer("v1.8.0", "unknown") && !newer("v1.8.0", "abc1234") && !newer("latest", "v1.0"), "not a release's name");
	ck(!osupd_newer("v0.1.0-rc.2", "v0.0.1-pre.8", "0.1.0") && osupd_newer("v0.1.0-rc.2", "v0.1.0-rc.1", "0.1.0"), "under the oldest");

	/* The file */
	{
		static const char j0[] = "{\"assets\":[{\"name\":\"basedos-gkd350hultra-0.1.0.based\",\"size\":39802880,"
			"\"digest\":\"sha256:" SUM "\",\"browser_download_url\":\"https://github.com/theycallmeboxy/BasedOS/releases/download/v0.1.0-rc.2/basedos-gkd350hultra-0.1.0.based\"}]}";
		jsv r = js_root(j0, sizeof j0 - 1);
		osupd_file u;

		ck(osupd_pick(r, "theycallmeboxy/BasedOS", "v0.1.0-rc.2", "basedos", "gkd350hultra", "based", &u) == 1
		   && u.size == 39802880 && !strcmp(u.sum, SUM), "rc.2's file is named without the rc");
		ck(osupd_pick(r, "theycallmeboxy/BasedOS", "v0.1.0-rc.1", "basedos", "gkd350hultra", "based", &u) == -1, "another tag's address");
		ck(osupd_pick(r, "someone/else", "v0.1.0-rc.2", "basedos", "gkd350hultra", "based", &u) == -1, "another repo's address");
		ck(osupd_pick(r, "theycallmeboxy/BasedOS", "v0.1.0-rc.2", "basedos", "gkd350", "based", &u) == 0, "another device");
		ck(osupd_pick(r, "theycallmeboxy/BasedOS", "v0.1.1", "basedos", "gkd350hultra", "based", &u) == 0, "another version");
	}

	flow();
	if (fails) { printf("osupd-check: %d FAILED\n", fails); return 1; }
	printf("osupd-check: ok\n");
	return 0;
}
