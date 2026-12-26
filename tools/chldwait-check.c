/* SPDX-License-Identifier: MIT */
/* What plat_run waits on for its child's end (plorpos-b94k.13).
 *
 *     make check-chldwait
 *
 * Real processes: the end comes at once, and the other children a launcher has
 * (curl for the covers) neither wake that wait nor cut any other short, on the
 * thread that starts them or another. */
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/chldwait.h"
#include "../src/procwait.h"

static int failures;
#define CHECK(c, m) do { if (!(c)) { printf("  FAIL: %s\n", m); failures++; } } while (0)

static pid_t child(int ms)
{
	pid_t p = fork();

	if (p == 0) { usleep((useconds_t)ms * 1000); _exit(7); }
	return p;
}

static volatile bool stop;

static void *others(void *arg)            /* one ends every 60 ms */
{
	(void)arg;
	while (!stop) { waitpid(child(1), NULL, 0); usleep(60000); }
	return NULL;
}

static int fds(void)
{
	int n = 0;

	for (int i = 0; i < 256; i++) n += fcntl(i, F_GETFD) >= 0;
	return n;
}

/* plat_run's loop: 100 ms naps, each a tick, until the child is gone. */
static int run(int ms, unsigned *took, int *status)
{
	chld_wait w;
	pid_t p;
	unsigned t0 = pw_now_ms();
	int ticks = 0;

	cw_open(&w);
	p = child(ms);
	cw_start(&w, p);
	while (waitpid(p, status, WNOHANG) != p) {
		struct pollfd f = { w.fd, POLLIN, 0 };
		uint64_t n;

		if (poll(&f, 1, 100) > 0 && read(w.fd, &n, sizeof n) == (ssize_t)sizeof n) continue;
		ticks++;
	}
	cw_close(&w);
	*took = pw_now_ms() - t0;
	return ticks;
}

int main(void)
{
	pthread_t th;
	chld_wait w;
	unsigned took, t0;
	uint64_t n;
	int st = 0, ticks, before = fds();
	pid_t p;

	ticks = run(210, &took, &st);
	CHECK(took >= 210 && took < 285, "a child's end is seen at once");
	CHECK(ticks == 2, "two naps in 210 ms");
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 7, "its exit status is the caller's to read");

	pthread_create(&th, NULL, others, NULL);
	ticks = run(1510, &took, &st);
	CHECK(ticks >= 13 && ticks <= 15, "children ending all the time: as many naps as without");
	CHECK(took < 1590, "and its own end is seen at once");
	stop = true;
	pthread_join(th, NULL);

	/* the thread that started the children sleeps as long as it asked to */
	cw_open(&w);
	p = child(1000);
	cw_start(&w, p);
	pid_t o[4];
	for (int i = 0; i < 4; i++) o[i] = child(50 + 100 * i);
	t0 = pw_now_ms();
	CHECK(poll(NULL, 0, 200) == 0, "poll is not cut short");
	CHECK(usleep(200000) == 0 && pw_now_ms() - t0 >= 400, "nor usleep");
	for (int i = 0; i < 4; i++) waitpid(o[i], NULL, 0);
	CHECK(read(w.fd, &n, sizeof n) < 0, "their ends are not its child's");
	waitpid(p, &st, 0);
	cw_stop(&w);
	CHECK(read(w.fd, &n, sizeof n) == (ssize_t)sizeof n && n == 1, "its child's is");

	/* another after it, as Reset does; reaped before the thread looks */
	p = child(0);
	waitpid(p, &st, 0);
	cw_start(&w, p);
	cw_stop(&w);
	CHECK(read(w.fd, &n, sizeof n) == (ssize_t)sizeof n, "one that is gone already does not hang it");
	n = 1ull << 32;                      /* the video player's word, then its end */
	CHECK(write(w.fd, &n, sizeof n) == (ssize_t)sizeof n, "the child's own word");
	CHECK(read(w.fd, &n, sizeof n) == (ssize_t)sizeof n && n >= 1ull << 32, "is told from the end");
	cw_close(&w);

	for (int i = 0; i < 100; i++) run(0, &took, &st);
	CHECK(fds() == before, "nothing is left open");

	if (failures) { printf("chldwait-check: %d FAILED\n", failures); return 1; }
	printf("chldwait-check: ok\n");
	return 0;
}
