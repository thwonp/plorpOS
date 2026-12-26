/* SPDX-License-Identifier: MIT */
/* Emulator cores as downloads: an app package cannot hold them all, and what
 * it holds cannot be removed. res/manifest.tsv pins each core's version, size
 * and SHA-256 (plorp's cores/manifest.tsv):
 *
 *   base <TAB> URL/
 *   id file version url size sha256 license source commit     (tab-separated)
 *
 * id is the core's name in systems.cfg, url is relative to base. A file is
 * used only after its size and hash match: it is written as <file>.part, made
 * read-only (Android loads no writable code) and renamed.
 *
 * A row <id>-assets is no core but a zip of files core <id> reads from the
 * card's Bios folder: it is unpacked there and only its record is kept.
 * Android only. */
#ifndef TORTOS_COREDL_H
#define TORTOS_COREDL_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define COREDL_MAX 48

typedef struct {
	char id[48], file[64], version[48], url[256], sha256[65], license[48];
	long long size;
} core_row;

typedef enum { CORE_NONE, CORE_OLD, CORE_OK } core_state;

/* `base_override`: a file whose first line replaces the manifest's base (a
 * test server), or NULL. Returns the number of cores. */
int  coredl_load(const char *manifest, const char *base_override, const char *cores_dir,
                 const char *bios_dir);
int  coredl_count(void);
const core_row *coredl_at(int i);
const core_row *coredl_find(const char *id);      /* NULL: no such core yet */
const core_row *coredl_assets(const core_row *c); /* what else it needs, NULL: nothing */
bool coredl_is_assets(const core_row *c);
core_state coredl_state(const core_row *c);
bool coredl_remove(const core_row *c);            /* and its assets' record: got again with it */
void coredl_tidy(void);                           /* what downloads cut off by a kill left */

/* One download, driven a step at a time from a screen's loop. */
typedef enum { CDL_FETCH, CDL_VERIFY, CDL_UNPACK, CDL_DONE, CDL_FAILED } cdl_phase;
#define CDL_BUSY(d) ((d)->phase < CDL_DONE)
typedef struct {
	const core_row *c;
	cdl_phase phase;
	long long got;                /* bytes in while fetching */
	const char *err;              /* CDL_FAILED: what to say: why, and on a second line what to do */
	char  msg[96];                /* err, where it has a number in it */
	int   pid;
	char  part[512], cfg[512], code[520];
	void *hash;
} core_dl;
bool coredl_start(core_dl *d, const core_row *c);
void coredl_step(core_dl *d);
void coredl_cancel(core_dl *d);

/* SHA-256, for the check. */
typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; size_t n; } sha256_ctx;
void sha256_init(sha256_ctx *s);
void sha256_add(sha256_ctx *s, const void *p, size_t n);
void sha256_hex(sha256_ctx *s, char out[65]);
#endif
