/* SPDX-License-Identifier: MIT */
/* Which update of the system under plorpOS may be offered (plorpos-1g08): BaseOS
 * on the H700s, BasedOS on the GKD. The newest full plorpOS release names the
 * versions its owner approved, by their exact release tags, in one line:
 *
 *     <!-- plorpos-os: baseos=v1.7.2 basedos=v0.1.0-rc.2 -->
 *
 * No SDL, no network, no files: ota.c fetches, tools/osupd-check.c tests. What
 * it cannot make sense of is "no offer". */
#ifndef OSUPD_H
#define OSUPD_H

#include <stdbool.h>

#include "rajson.h"

#define OSUPD_TAG_MAX 32

/* The tag the first `plorpos-os:` comment in `body` approves for `os`
 * ("baseos"). The whole line must be name=tag pairs of tag characters. */
bool osupd_tag(const char *body, const char *os, char out[OSUPD_TAG_MAX]);

/* Is release `tag` newer than the installed `build` (v1.4.0, v0.1.0-rc.1)?
 * Pre-releases come before their release and compare among themselves, as
 * BasedOS's own updater does it. False when either is not a release's name (a
 * development build: v1.7.2-3-gabc1234, -dirty), and when the installed one is
 * under `oldest` ("0.1.0", numbers only). */
bool osupd_newer(const char *tag, const char *build, const char *oldest);

typedef struct {
	char      name[96], url[512], sum[65];
	long long size;
} osupd_file;

/* This device's file in GitHub's answer for release `tag`:
 * <os>-<target>-<version>.<ext>, the version with or without a pre-release's
 * suffix. 1 found, 0 the release has none for this device, -1 not a release, or
 * its file must not be used: no sha256 digest or size, or an address outside
 * `repo`'s downloads for this tag. */
int osupd_pick(jsv release, const char *repo, const char *tag, const char *os,
               const char *target, const char *ext, osupd_file *out);

#endif
