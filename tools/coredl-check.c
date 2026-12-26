/* SPDX-License-Identifier: MIT */
/* The Android app's two lists and its download check: src/coredl.c's manifest,
 * hash and what counts as installed, src/apps.c's app list. The network side
 * is a stand-in that copies a file. */
#include "../src/apps.h"
#include "../src/coredl.h"
#include "../src/net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad;
#define OK(c) do { if (!(c)) { bad++; fprintf(stderr, "coredl-check:%d: %s\n", __LINE__, #c); } } while (0)

static char asked[600];
static bool online = true;
bool net_online(void) { return online; }
/* A name with "exit-N" in it: curl ends with N. No such file: 22 and a 404. */
int net_spawn_get(const char *url, const char *out, const char *cfg, const char *code, int timeout_s)
{
	pid_t pid;

	(void)cfg; (void)timeout_s;
	snprintf(asked, sizeof asked, "%s", url);
	pid = fork();
	if (pid == 0) {
		const char *src = strrchr(url, '=') + 1, *e = strstr(src, "exit-");
		FILE *f = fopen(code, "w");

		if (f) { fputs(access(src, R_OK) == 0 ? "200" : "404", f); fclose(f); }
		if (e) _exit(atoi(e + 5));
		if (access(src, R_OK) != 0) _exit(22);
		execlp("cp", "cp", src, out, (char *)NULL);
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

static cdl_phase run(core_dl *d, const char *id)
{
	coredl_start(d, coredl_find(id));
	while (CDL_BUSY(d)) { coredl_step(d); usleep(1000); }
	return d->phase;
}

int main(void)
{
	char dir[] = "/tmp/coredl-check.XXXXXX", p[256], m[4096], cores[256], hex[65];
	sha256_ctx s;
	core_dl d;
	struct stat st;

	/* FIPS 180-4's vectors, and the two padding edges. */
	sha256_init(&s); sha256_hex(&s, hex);
	OK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	sha256_init(&s); sha256_add(&s, "abc", 3); sha256_hex(&s, hex);
	OK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	sha256_init(&s); sha256_add(&s, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56); sha256_hex(&s, hex);
	OK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
	sha256_init(&s);
	for (int i = 0; i < 1000000; i += 1000) { char a[1000]; memset(a, 'a', sizeof a); sha256_add(&s, a, sizeof a); }
	sha256_hex(&s, hex);
	OK(!strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));

	if (!mkdtemp(dir)) return 1;
	snprintf(cores, sizeof cores, "%s/cores", dir);
	mkdir(cores, 0755);
	snprintf(p, sizeof p, "%s/abc", dir);
	put(p, "abc");
	snprintf(m, sizeof m,
	         "# a comment\nbase\thttp://nowhere/?f=\n"
	         "good\tgood_libretro.so\t1\t%s\t3\tba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\tMIT\tsrc\tabc\n"
	         "size\tsize_libretro.so\t1\t%s\t4\tba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\tMIT\tsrc\tabc\n"
	         "hash\thash_libretro.so\t1\t%s\t3\t0000000000000000000000000000000000000000000000000000000000000000\tMIT\tsrc\tabc\n"
	         "none\tnone_libretro.so\t1\t%s-gone\t3\tba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\tMIT\tsrc\tabc\n"
	         "up\t../up.so\t1\tx\t3\tba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\tMIT\tsrc\tabc\n"
	         "short\tshort.so\t1\tx\t3\tabc\n", p, p, p, p);
	snprintf(p, sizeof p, "%s/manifest.tsv", dir);
	put(p, m);
	OK(coredl_load(p, NULL, cores, dir) == 4);        /* the path out and the short hash are refused */
	OK(coredl_find("up") == NULL && coredl_find("good") != NULL);
	OK(coredl_state(coredl_find("good")) == CORE_NONE);
	OK(run(&d, "good") == CDL_DONE);
	OK(!strncmp(asked, "http://nowhere/?f=/", 19));
	OK(coredl_state(coredl_find("good")) == CORE_OK);
	snprintf(p, sizeof p, "%s/good_libretro.so", cores);
	OK(stat(p, &st) == 0 && (st.st_mode & 0777) == 0444 && st.st_size == 3);
	OK(run(&d, "good") == CDL_DONE);              /* over the one that is there */
	OK(run(&d, "size") == CDL_FAILED && coredl_state(coredl_find("size")) == CORE_NONE);
	OK(run(&d, "hash") == CDL_FAILED && coredl_state(coredl_find("hash")) == CORE_NONE);
	OK(run(&d, "none") == CDL_FAILED);
	/* Why, and what to do. */
	OK(!strncmp(d.err, "The server does not have", 24) && strchr(d.err, '\n'));
	OK(access(d.code, F_OK) != 0 && access(d.cfg, F_OK) != 0);
	online = false;
	OK(run(&d, "none") == CDL_FAILED && !strncmp(d.err, "No network\n", 11));
	online = true;
	run(&d, "hash");
	OK(!strncmp(d.err, "The file came damaged\n", 22));
	{
		static const char *const URL[] = { "exit-6", "exit-7", "exit-60", "exit-23", "exit-99" };
		static const char *const WHY[] = { "The server was not found\n", "The server does not answer\n", "No secure connection\n",
		                                   "The download could not be saved\n", "The download failed (99)\n" };
		core_row c = *coredl_find("good"), big = c;

		for (int i = 0; i < 5; i++) {
			snprintf(c.url, sizeof c.url, "http://x/?f=%s", URL[i]);
			coredl_start(&d, &c);
			while (CDL_BUSY(&d)) { coredl_step(&d); usleep(1000); }
			OK(!strncmp(d.err, WHY[i], strlen(WHY[i])));
		}
		big.size = 1LL << 60;                 /* no card holds it: not even begun */
		OK(!coredl_start(&d, &big) && !strncmp(d.err, "Not enough space\nFree ", 22));
	}
	snprintf(p, sizeof p, "%s/hash_libretro.so.part", cores);
	OK(access(p, F_OK) != 0);                     /* nothing half done is left */
	snprintf(p, sizeof p, "%s/good_libretro.so.sha256", cores);
	put(p, "1111111111111111111111111111111111111111111111111111111111111111 0\n");
	OK(coredl_state(coredl_find("good")) == CORE_OLD);
	OK(coredl_remove(coredl_find("good")) && coredl_state(coredl_find("good")) == CORE_NONE);

	/* A test server's address. */
	snprintf(p, sizeof p, "%s/url", dir);
	put(p, "http://other/\n");
	snprintf(m, sizeof m, "%s/manifest.tsv", dir);
	coredl_load(m, p, cores, dir);
	coredl_start(&d, coredl_find("none"));
	OK(!strncmp(asked, "http://other//", 14));
	coredl_cancel(&d);
	OK(d.phase == CDL_FAILED);

	/* A core's own files: unpacked into the bios folder, a record and no zip. */
	{
		char cmd[1024], z[256], sum[80] = "", bios[256];
		long long size;
		FILE *f;

		snprintf(bios, sizeof bios, "%s/Bios", dir);
		snprintf(cmd, sizeof cmd, "cd %s && mkdir -p X && echo hi > X/file && zip -qr a.zip X && sha256sum a.zip", dir);
		OK((f = popen(cmd, "r")) != NULL && fscanf(f, "%64s", sum) == 1 && pclose(f) == 0);
		snprintf(z, sizeof z, "%s/a.zip", dir);
		OK(stat(z, &st) == 0);
		size = st.st_size;
		snprintf(m, sizeof m, "base\thttp://x/?f=\nfoo\tfoo.so\t1\tx\t3\t%s\nfoo-assets\tfoo-assets.zip\t1\t%s\t%lld\t%s\n",
		         sum, z, size, sum);
		snprintf(p, sizeof p, "%s/m2.tsv", dir);
		put(p, m);
		OK(coredl_load(p, NULL, cores, bios) == 2);
		OK(coredl_assets(coredl_find("foo")) == coredl_find("foo-assets"));
		OK(coredl_is_assets(coredl_find("foo-assets")) && !coredl_is_assets(coredl_find("foo")));
		OK(coredl_state(coredl_find("foo-assets")) == CORE_NONE);
		OK(run(&d, "foo-assets") == CDL_DONE && coredl_state(coredl_find("foo-assets")) == CORE_OK);
		snprintf(p, sizeof p, "%s/X/file", bios);
		OK(access(p, R_OK) == 0);
		snprintf(p, sizeof p, "%s/foo-assets.zip.part", cores);
		OK(access(p, F_OK) != 0);
		coredl_remove(coredl_find("foo"));     /* its files are to come again with it */
		OK(coredl_state(coredl_find("foo-assets")) == CORE_NONE);
		put(p, "half");
		coredl_tidy();
		OK(access(p, F_OK) != 0);
	}

	/* PPSSPP's files: a record without them on the card is not installed. */
	snprintf(p, sizeof p, "%s/m3.tsv", dir);
	put(p, "ppsspp-assets\tppsspp-assets.zip\t1\tx\t3\tba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n");
	OK(coredl_load(p, NULL, cores, dir) == 1);
	snprintf(p, sizeof p, "%s/.ppsspp-assets.zip.sha256", dir);   /* on the card, with them */
	put(p, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad 1\n");
	OK(coredl_state(coredl_at(0)) == CORE_NONE);
	snprintf(p, sizeof p, "%s/PPSSPP", dir);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/PPSSPP/ppge_atlas.zim", dir);
	put(p, "x");
	OK(coredl_state(coredl_at(0)) == CORE_OK);

	snprintf(p, sizeof p, "%s/apps.tsv", dir);
	put(p, "b.b/.Main\tzeta\t/i/b.png\t0\na.a/a.Main\tAlpha\t/i/a.png\t1\nnot an app\nc/c\t\t/i/c.png\n");
	OK(apps_load(p) == 3);
	OK(!strcmp(apps_at(0)->label, "Alpha") && apps_at(0)->system);
	OK(!strcmp(apps_at(1)->label, "c/c"));
	OK(apps_find("b.b/.Main") && !apps_find("b.b/.Main")->system && !apps_find("x/y"));
	OK(apps_load("/nonexistent") == 0 && apps_count() == 0);

	if (!bad) printf("coredl-check: ok\n");
	return bad != 0;
}
