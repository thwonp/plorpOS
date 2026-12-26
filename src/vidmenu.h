/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_VIDMENU_H
#define TORTOS_VIDMENU_H

#include "menu.h"
#include "vid.h"

/* What Video's screens and menus say (ADR-0001: no renderer, no device), held
 * by tools/vidui-check.c. */

/* A list row, its dim end, and up to three lines under the poster. */
void vm_row(const vid_item *it, vid_list_kind k, char *title, size_t nt, char *value, size_t nv);
int  vm_under(const vid_item *it, vid_list_kind k, char out[][160], int max);
/* "S2 E5 - Halloween"; "" for a movie. The player's second line, and Up Next's. */
void vm_episode(const vid_item *it, char *out, size_t n);
/* "2 h 16 min", "24 min", "45 s". */
void vm_time(long ms, char *out, size_t n);

/* The words are for a finger, not the buttons: the lists on the RG DS's second
 * screen, where a tap on an empty list's message does what it says. */
extern bool vm_touch;
/* The empty list: a line a phrase (text_wrap). */
typedef enum { VSRC_LOCAL, VSRC_PLEX, VSRC_JELLYFIN, VSRC_COUNT } vm_src;
const char *vm_src_name(vm_src s);
const char *vm_empty(vm_src s, vid_list_kind k, bool ready, bool waiting, const char *why);

/* An item's menu (X). */
typedef enum { VMI_RESUME, VMI_START, VMI_SUBS, VMI_SECOND, VMI_WATCHED, VMI_WATCHLIST, VMI_DL_AGAIN, VMI_DL_ORIG, VMI_DL_CONV, VMI_DL_CANCEL,
               VMI_DELETE, VMI_COUNT } vm_item_row;
typedef struct {
	const vid_item *it;
	bool can_subs, can_dl, can_del;    /* what the source offers */
	bool listed;                       /* on the Watchlist */
	enum { VM2_NONE, VM2_PLAY, VM2_STOP } second;   /* the RG DS's other screen: it can go there, or is there */
	bool narrow;                       /* an upright panel: short labels */
	const char *why;                   /* a download given up: why, or NULL */
	const char *conv;                  /* what a converted copy is made in: vm_conv */
	char head[700], time[48];
} vm_item_ui;
/* ids[i]: what row i is, VMI_COUNT for one to read. Two more rows than VMI_COUNT may come. */
int vm_item_build(vm_item_ui *u, menu_row *rows, vm_item_row *ids, int max, const char **heading);
/* Download Converted's value for a vid_quality; `lines`: the box's, Match Screen's own words here. */
const char *vm_conv(int q, int lines);

/* Download Queue: row i is it[i], then what is only to read; 0 rows once
 * nothing is to come. A row stays while the screen is up, whatever becomes of
 * its item, so that a press is always for the one it was made on. */
#define VMQ_MAX 48
typedef struct {
	vid_item it[VMQ_MAX];
	const char *over[VMQ_MAX];         /* NULL: to come; else how it ended, "" just now: the caller's to say */
	int rows;                          /* of it[] */
	int now, n, pct;                   /* the row on its way, -1 none; how many are to come in all */
	char foot[96];                     /* vid_src.dl_status */
	char val[VMQ_MAX][56], more[32];
} vm_queue_ui;
void vm_queue_take(vm_queue_ui *u, const vid_item *q, int n);     /* what dl_queue says now: n may be over VMQ_MAX */
int vm_queue_build(vm_queue_ui *u, menu_row *rows, int max, const char **heading);

/* A season's menu (X). */
typedef enum { VMN_ORIG, VMN_CONV, VMN_CANCEL, VMN_COUNT } vm_season_row;
typedef struct {
	const vid_item *it;
	vid_season s;
	bool narrow;
	const char *conv;                  /* as vm_item_ui's */
	char head[500], note[80];
} vm_season_ui;
/* As vm_item_build: two more rows than VMN_COUNT may come. */
int  vm_season_build(vm_season_ui *u, menu_row *rows, vm_season_row *ids, int max, const char **heading);
/* The one question before it starts; false: nothing to ask. */
bool vm_season_ask(const vid_season *s, bool original, char *out, size_t n);

/* Video's own menu (MENU). */
typedef enum { VMS_SOURCE, VMS_SORT, VMS_REFRESH, VMS_QUEUE, VMS_CONVERT, VMS_QUALITY, VMS_SUBS, VMS_AUDIO, VMS_AUTONEXT, VMS_SLEEP, VMS_ACCOUNT, VMS_COUNT } vm_set_row;
typedef struct {
	vm_src src;
	bool narrow;                       /* an upright panel: short labels */
	bool servers;                      /* Plex and Jellyfin are built in */
	bool signed_in;                    /* to src */
	bool sorts;                        /* the list shown has an order to choose */
	int sort;                          /* vid_sort */
	int convert, quality;              /* vid_convert, vid_quality */
	const char *slang, *alang;         /* "" the file's own, "off" none */
	bool autonext;
	bool sleep;                        /* paused, it sleeps as a menu does */
	int queue;                         /* downloads on their way */
	bool queued;                       /* its row was there: it stays, or those below move up under a press */
	char nq[12];
} vm_set_ui;
int vm_set_build(vm_set_ui *u, menu_row *rows, vm_set_row *ids, int max, const char **heading);

const char *vm_sort(int s);
/* Under Video's card on the shelf; -1: not known. */
void vm_shelf(int films, int shows, char *out, size_t n);
const char *vm_convert(int c);
const char *vm_quality(int q);

/* The languages offered. A code the player kept that is not among them is
 * shown as it is. */
int vm_langs(void);
const char *vm_lang_code(int i);           /* "eng" */
const char *vm_lang_name(const char *code);   /* takes "en" and "eng" */
int vm_lang_at(const char *code);          /* -1 not among them */

#endif
