/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_OTA_H
#define TORTOS_OTA_H
#include <stdbool.h>

#include "otawarn.h"

/* Check for update (plorpos-koo): Network Services finds the newest stable
 * release on GitHub with this port's zip, downloads it, and has
 * plorpOS/ota.sh unpack it; the next boot swaps it in (the launch scripts run
 * `ota.sh apply`). The release rule it relies on is docs/building.md's
 * "Releases": plorpOS-v<VERSION>-<OTA_PORT>.zip and a SHA256SUMS beside it.
 *
 * With plorpOS up to date, the same check offers the system's update, where
 * OTA_OS is set: the version our newest release approves (osupd.h), from that
 * system's own GitHub release. It waits in .ota/ too; ota_os_install() puts it
 * on the card's root, where the system installs it at the next start.
 *
 * No drawing here: main.c's update screen polls an ota_job once a frame. */

/* The port's name in the release's zip names. The RG DS also defines
 * PLATFORM_GKD, and the Rotate and the Flip PLATFORM_H700: they go first.
 * So does the GKD on the BasedOS fork (PLATFORM=gkdb): its zip is
 * "gkd350based", never "gkd", which a GKD on ROCKNIX downloads. Each name
 * here must equal the one its packager writes: make check-ota-names. */
#if defined(PLATFORM_RGDS)
#define OTA_PORT "rgds"
#elif defined(PLATFORM_BASEDOS)
#define OTA_PORT "gkd350based"
/* The system under plorpOS, updated from the same row (plorpos-1g08). */
#define OTA_OS         "basedos"
#define OTA_OS_NAME    "BasedOS"
#define OTA_OS_REPO    "theycallmeboxy/BasedOS"
#define OTA_OS_RELEASE "/etc/basedos-release"
#define OTA_OS_VARS    "BASEDOS_"
#define OTA_OS_EXT     "based"
#define OTA_OS_OLDEST  "0.1.0"     /* an older one updates by hand: install-gkd350based.md */
#elif defined(PLATFORM_GKD)
#define OTA_PORT "gkd"
#elif defined(PLATFORM_ROTATE)
#define OTA_PORT "rotate-update"
#elif defined(PLATFORM_MIYOO)
#define OTA_PORT "miyoominiflip"
#elif defined(PLATFORM_H700)
#define OTA_PORT "h700"
#define OTA_OS         "baseos"
#define OTA_OS_NAME    "BaseOS"
#define OTA_OS_REPO    "pvaibhav/BaseOS"
#define OTA_OS_RELEASE "/etc/baseos-release"
#define OTA_OS_VARS    "BASEOS_"
#define OTA_OS_EXT     "bosupd"
#define OTA_OS_OLDEST  "1.0"       /* before it, no second slot to update into */
#elif defined(PLATFORM_OAKMOSS)
#define OTA_PORT OAKMOSS_BOARD
#elif defined(PLATFORM_BRICK)
#define OTA_PORT "brick"
#endif

#ifdef OTA_PORT
#define OTA_ROWS 1
#else
#define OTA_ROWS 0
#endif

typedef enum {
	OTA_IDLE,
	OTA_CHECKING,    /* asking GitHub */
	OTA_UPTODATE,    /* nothing newer than this build: "No updates available" */
	OTA_FOUND,       /* ver/size say what; ota_download() to take it */
	OTA_FETCHING,    /* got of size */
	OTA_STAGING,     /* verifying, then unpacking done of total */
	OTA_READY,       /* unpacked; the next boot installs it */
	OTA_ERROR        /* err says which */
} ota_phase;

typedef struct {
	ota_phase phase;
	const char *what;         /* "plorpOS", or the system: "BaseOS" */
	bool      os;             /* the system's update, not ours */
	char      from[32];       /* os: the version installed now */
	char      ver[32];        /* the release found */
	char      warn[OTAWARN_MAX + 1]; /* its warning (or an in-between one) to show before the download; "" = none */
	long long size;           /* its zip, bytes */
	long long got;            /* downloaded so far */
	bool      verifying;      /* OTA_STAGING: checking the checksum */
	int       done, total;    /* OTA_STAGING: entries unpacked */
	/* OTA_ERROR: "fetch" (network, GitHub), "space" (the card), "battery", "checksum",
	 * "unpack" or "failed". */
	char      err[24];
	/* private */
	char      name[96], url[512], sums_url[512], sum[65];
	char      os_url[512], os_tag[32], target[32];
	int       pid, step;
	unsigned  last_ms;
} ota_job;

void ota_check(ota_job *j);      /* -> OTA_CHECKING */
void ota_download(ota_job *j);   /* OTA_FOUND -> OTA_FETCHING, or OTA_ERROR "space" */
void ota_poll(ota_job *j);       /* once a frame: a waitpid and, 4x a second, a stat */
void ota_cancel(ota_job *j);     /* stops a check or a download; the file goes */
/* OTA_READY and os, the player said Restart: the file onto the card's root, as
 * the last thing before the restart. False (OTA_ERROR): nothing is left there. */
bool ota_os_install(ota_job *j);
/* MB of free card the update needs before it is downloaded: the zip, and what
 * it unpacks to (about 2.3 times the zip on every port; 3 to be safe). A
 * system's update is not unpacked on the card. */
int  ota_need_mb(const ota_job *j);
/* At startup: an update installed at this boot runs, so the previous version
 * it kept (plorpOS.prev) can go. In the background. A system's update file the
 * system did not install goes too. */
void ota_boot(void);

#endif
