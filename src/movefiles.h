/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_MOVEFILES_H
#define TORTOS_MOVEFILES_H

#include <stdatomic.h>
#include <stdbool.h>

/* Moves folders from one place to another, a file at a time (pdroid-2v9.11).
 *
 * On one filesystem a file is renamed. Between two it is copied to a hidden name beside its place, read back and compared,
 * renamed in, and only then deleted where it was: stopped at any moment, every file is whole in one of the two places, and
 * the same move again carries on. Nothing there already is written over: a file of the same name stays, and so does ours,
 * unless the two are the same to the byte (a move cut short just before the delete): then ours goes.
 * Links are left alone. Folders left empty are removed. */
#define MF_ROOTS 80

typedef struct {
	char from[512], to[512];          /* the two places */
	char root[MF_ROOTS][160];         /* the folders in them that move */
	int  nroot;
	char skip[160];                   /* one folder inside those that stays, or "" */

	atomic_bool cancel;               /* set by the caller: stops within a moment */

	atomic_int phase;                 /* mf_phase */
	atomic_llong total, done;         /* bytes */
	atomic_int files, moved;          /* to move, and moved */
	atomic_int kept, big, failed;     /* left behind: the name is taken; too big for the card; an error */
	long long need, room;             /* MF_NOROOM: bytes */
} mf_job;

typedef enum { MF_COUNT, MF_MOVE, MF_DONE, MF_CANCELLED, MF_NOROOM } mf_phase;

/* A file anywhere in dir/root. */
bool mf_any(const char *dir, const char *root);

/* One of the two is inside a folder that would move. */
bool mf_overlaps(const mf_job *j);

/* All of it; for a thread. Ends in one of the last three phases. */
void mf_run(mf_job *j);

#endif
