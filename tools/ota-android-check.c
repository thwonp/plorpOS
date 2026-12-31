/* SPDX-License-Identifier: MIT */
/* The Android app's own update up to Android's installer (src/ota.c): which
 * release it takes from a list with the cores' releases in it, that only the
 * very file GitHub names passes, and that nothing is left behind. The network is
 * a stand-in that copies files; the Makefile sets PLAT_TMP and the version. */
#include "../src/coredl.h"
#include "../src/net.h"
#include "../src/ota.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad;
#define OK(c) do { if (!(c)) { bad++; fprintf(stderr, "ota-android-check:%d: %s\n", __LINE__, #c); } } while (0)

bool net_online(void) { return true; }
/* The API's answer is LIST, any other address the file APK. */
#define LIST PLAT_TMP "/list"
#define APK  PLAT_TMP "/apk"
static int curl_exit;
int net_spawn_get(const char *url, const char *out, const char *cfg, const char *code, int timeout_s)
{
	pid_t pid = fork();

	(void)cfg; (void)code; (void)timeout_s;
	if (pid == 0) {
		if (curl_exit) _exit(curl_exit);
		execlp("cp", "cp", strstr(url, "api.github.com") ? LIST : APK, out, (char *)NULL);
		_exit(127);
	}
	return pid;
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f) { perror(path); exit(1); }
	fputs(text, f);
	fclose(f);
}

static char sum[65];                     /* of APK's "good" */
#define CORES "{\"draft\":false,\"prerelease\":false,\"body\":\"\",\"assets\":[{\"name\":\"fceumm_libretro.so\"," \
              "\"size\":4,\"digest\":\"sha256:00\",\"browser_download_url\":\"https://x/fceumm_libretro.so\"}]}"

/* One release as the API has it. */
static const char *rel(const char *ver, const char *flags, const char *scheme, int size, const char *digest, const char *body)
{
	static char out[4][1024];
	static int i;
	char *o = out[i++ & 3];

	snprintf(o, sizeof out[0], "{%s,\"body\":\"%s\",\"assets\":[{\"name\":\"plorp-v%s.apk\",\"size\":%d,\"digest\":%s%s%s,"
	         "\"browser_download_url\":\"%s://x/plorp-v%s.apk\"}]}", flags, body, ver, size,
	         digest ? "\"sha256:" : "null", digest ? digest : "", digest ? "\"" : "", scheme, ver);
	return o;
}
#define PLAIN "\"draft\":false,\"prerelease\":false"
#define GOOD(ver) rel(ver, PLAIN, "https", 4, sum, "")

static ota_phase settle(ota_job *j, ota_phase from)
{
	while (j->phase == from || j->phase == OTA_STAGING) { ota_poll(j); usleep(500); }
	return j->phase;
}
static ota_phase look(ota_job *j, const char *a, const char *b, const char *c)
{
	char t[4096];

	snprintf(t, sizeof t, "[%s%s%s%s%s]", a, b ? "," : "", b ? b : "", c ? "," : "", c ? c : "");
	put(LIST, t);
	ota_check(j);
	return settle(j, OTA_CHECKING);
}
static ota_phase fetch(ota_job *j) { ota_download(j); return settle(j, OTA_FETCHING); }
static bool clean(void) { return access(OTA_APK, F_OK) && access(OTA_APK ".part", F_OK) && access(PLAT_TMP "/plorp-update.kept", F_OK); }

/* A download kept, as a start finds it. */
static void wait_as(const char *ver, const char *text)
{
	ota_job j = {0};

	snprintf(j.ver, sizeof j.ver, "%s", ver);
	snprintf(j.sum, sizeof j.sum, "%s", sum);
	put(OTA_APK, text);
	ota_keep(&j);
}

int main(void)
{
	ota_job j = {0};
	sha256_ctx s;

	mkdir(PLAT_TMP, 0755);
	sha256_init(&s); sha256_add(&s, "good", 4); sha256_hex(&s, sum);
	put(APK, "good");

	/* Which release. This build is 0.1.0. */
	OK(look(&j, "", NULL, NULL) == OTA_UPTODATE);
	OK(look(&j, CORES, CORES, NULL) == OTA_UPTODATE);
	put(LIST, CORES); ota_check(&j); OK(settle(&j, OTA_CHECKING) == OTA_UPTODATE);
	put(LIST, GOOD("0.1.1")); ota_check(&j); OK(settle(&j, OTA_CHECKING) == OTA_FOUND && !strcmp(j.ver, "0.1.1"));
	put(LIST, "<html>"); ota_check(&j); OK(settle(&j, OTA_CHECKING) != OTA_FOUND);
	OK(look(&j, CORES, GOOD("0.1.0"), NULL) == OTA_UPTODATE);
	OK(look(&j, CORES, GOOD("0.0.9"), NULL) == OTA_UPTODATE);
	OK(look(&j, rel("0.3.0", "\"draft\":true,\"prerelease\":false", "https", 4, sum, ""),
	        rel("0.2.0", "\"draft\":false,\"prerelease\":true", "https", 4, sum, ""), GOOD("0.1.0")) == OTA_UPTODATE);
	OK(look(&j, CORES, GOOD("0.1.10"), rel("0.1.9", PLAIN, "https", 4, sum, "<!-- plorpos-warn: Mind this -->")) == OTA_FOUND);
	OK(!strcmp(j.ver, "0.1.10") && j.size == 4 && !strcmp(j.warn, "Mind this"));

	/* Nothing to check it by, or not over https: not taken. */
	OK(look(&j, rel("0.1.1", PLAIN, "https", 4, NULL, ""), NULL, NULL) == OTA_ERROR);
	OK(look(&j, rel("0.1.1", PLAIN, "https", 4, "abc", ""), NULL, NULL) == OTA_ERROR);
	OK(look(&j, rel("0.1.1", PLAIN, "http", 4, sum, ""), NULL, NULL) == OTA_ERROR);

	/* The file GitHub names, whole. */
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND && fetch(&j) == OTA_READY && access(OTA_APK, R_OK) == 0);
	ota_cancel(&j);
	OK(clean());
	put(APK, "evil");
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND && fetch(&j) == OTA_ERROR && !strcmp(j.err, "checksum") && clean());
	put(APK, "goo");
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND && fetch(&j) == OTA_ERROR && !strcmp(j.err, "checksum") && clean());
	put(APK, "good and more");
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND && fetch(&j) == OTA_ERROR && !strcmp(j.err, "checksum") && clean());
	put(APK, "good");
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND);
	curl_exit = 56;
	OK(fetch(&j) == OTA_ERROR && !strcmp(j.err, "fetch") && clean());
	curl_exit = 0;
	OK(look(&j, rel("0.1.1", PLAIN, "https", 2000000000, sum, ""), NULL, NULL) == OTA_FOUND);
	j.size *= 100000;                    /* 200 TB */
	OK(fetch(&j) == OTA_ERROR && !strcmp(j.err, "space") && clean());

	/* Kept over a restart: once, only if allowed, checked again, and not by the version it brought. */
	OK(look(&j, GOOD("0.1.1"), NULL, NULL) == OTA_FOUND && fetch(&j) == OTA_READY);
	ota_keep(&j);
	OK(ota_kept(true) && ota_resume(&j) && settle(&j, OTA_STAGING) == OTA_READY && !strcmp(j.ver, "0.1.1"));
	OK(!ota_resume(&j));
	OK(!ota_kept(true) && clean());
	wait_as("0.1.1", "evil");
	OK(ota_kept(true) && ota_resume(&j) && settle(&j, OTA_STAGING) == OTA_ERROR && !strcmp(j.err, "checksum") && clean());
	wait_as("0.1.1", "good");
	OK(!ota_kept(false) && clean());
	wait_as("0.1.0", "good");
	OK(!ota_kept(true) && clean());

	if (!bad) puts("ok: the Android app's update takes the right release and only the right file");
	return bad != 0;
}
