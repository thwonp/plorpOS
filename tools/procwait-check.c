/* SPDX-License-Identifier: MIT */
/* The launcher's "is the old emulator really gone" check (plorpos-0spp.29).
 *
 *     make check-procwait
 *
 * Real processes, no device: a child that ignores SIGTERM, one that is
 * already a zombie, a pid that never existed, and one that is not killable
 * and a live one given no time to die. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/procwait.h"

static int failures;
#define CHECK(c, m) do { if (!(c)) { printf("  FAIL: %s\n", m); failures++; } } while (0)

int main(void)
{
	pid_t p;
	unsigned t0;

	CHECK(pw_gone(0) && pw_gone(-1), "no pid is gone");
	CHECK(pw_gone(0x3ffffe), "a pid that never existed is gone");
	CHECK(!pw_gone(getpid()), "this process is not gone");

	/* a child that shrugs off TERM, as a core stuck in a save would */
	p = fork();
	if (p == 0) { signal(SIGTERM, SIG_IGN); for (;;) pause(); }
	usleep(50000);
	CHECK(!pw_gone(p), "a live child is not gone");
	kill(p, SIGTERM);
	usleep(50000);
	CHECK(!pw_gone(p), "SIGTERM does not end it");
	/* parent here is the reaper, so it becomes a zombie, which counts as gone */
	t0 = pw_now_ms();
	CHECK(pw_kill_wait(p, 3000), "kill_wait reports it gone");
	CHECK(pw_now_ms() - t0 < 1000, "and promptly");
	waitpid(p, NULL, 0);
	CHECK(pw_gone(p), "reaped is gone");

	/* not gone inside the budget must say so (zero budget: no time to die) */
	p = fork();
	if (p == 0) for (;;) pause();
	usleep(50000);
	CHECK(!pw_kill_wait(p, 0), "a live process with no time left is not gone");
	kill(p, SIGKILL);
	waitpid(p, NULL, 0);

	if (failures) { printf("procwait-check: %d FAILED\n", failures); return 1; }
	printf("procwait-check: ok\n");
	return 0;
}
