/* SPDX-License-Identifier: MIT */
/* Is a process really gone? The launcher starts a second copy of a game (the
 * one-shot fallback) only after the first emulator is, and this is the check:
 * SIGKILL is a request until the kernel has torn the process down, and one
 * stuck writing to a slow card is still there, still holding the card, the
 * GL context and the audio device, for as long as that takes
 * (plorpos-0spp.29). Header-only so tools/procwait-check.c can run it. */
#ifndef PROCWAIT_H
#define PROCWAIT_H

#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>

/* Gone: no such pid, or a zombie (dead, waiting for its parent to reap it -
 * holds nothing but its table slot). */
static inline bool pw_gone(pid_t pid)
{
	char path[48], buf[256];
	FILE *f;
	size_t n;
	const char *p;

	if (pid <= 0) return true;
	if (kill(pid, 0) != 0) return errno == ESRCH;
	snprintf(path, sizeof path, "/proc/%ld/stat", (long)pid);
	f = fopen(path, "r");
	if (!f) return errno == ENOENT;
	n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = '\0';
	p = strrchr(buf, ')');            /* comm may hold spaces and parens */
	return p && p[1] == ' ' && (p[2] == 'Z' || p[2] == 'X');
}

static inline unsigned pw_now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000u + (unsigned)t.tv_nsec / 1000000u);
}

/* SIGKILL pid and wait up to limit_ms for it to be gone, killing again every
 * second. True if gone. A process in uninterruptible sleep can outlast any
 * limit; the caller must then NOT start a second copy of what it was running. */
static inline bool pw_kill_wait(pid_t pid, unsigned limit_ms)
{
	unsigned t0 = pw_now_ms(), last = 0;

	if (pid <= 0) return true;
	for (;;) {
		unsigned el = pw_now_ms() - t0;

		if (pw_gone(pid)) return true;
		if (el >= limit_ms) return false;
		if (!last || el - last >= 1000) { kill(pid, SIGKILL); last = el ? el : 1; }
		nanosleep(&(struct timespec){ 0, 20 * 1000 * 1000 }, NULL);
	}
}

#endif
