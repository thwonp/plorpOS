/* SPDX-License-Identifier: MIT */
/* The end of one child as something poll() can wait for: an eventfd, written
 * by a thread that waits for that child. Not a SIGCHLD handler: that one would
 * cut short every sleep, poll and socket wait of the launcher, whichever of
 * its children ended (plorpos-b94k.13). No pidfd before Linux 5.3; the Brick
 * has 4.9. Header-only so tools/chldwait-check.c can run it. */
#ifndef CHLDWAIT_H
#define CHLDWAIT_H

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
	int       fd;                    /* -1: nothing will come, poll() skips it */
	pid_t     pid;
	pthread_t th;
	bool      up;
} chld_wait;

static void *cw_main(void *arg)
{
	chld_wait *w = arg;
	siginfo_t si;
	uint64_t one = 1;

	/* WNOWAIT: the caller reaps it. Reaped already is an error, and its end. */
	while (waitid(P_PID, (id_t)w->pid, &si, WEXITED | WNOWAIT) != 0 && errno == EINTR) { }
	if (write(w->fd, &one, sizeof one) < 0) { }
	return NULL;
}

/* Before the fork, so that the child can be given the eventfd. */
static inline void cw_open(chld_wait *w)
{
	memset(w, 0, sizeof *w);
	w->fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
}

/* Without a thread to spare the caller goes by its own timeout. */
static inline void cw_start(chld_wait *w, pid_t pid)
{
	sigset_t all, was;

	if (w->fd < 0 || w->up || pid <= 0) return;
	w->pid = pid;
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &was);   /* SIGTERM and the rest are the main thread's */
	w->up = pthread_create(&w->th, NULL, cw_main, w) == 0;
	pthread_sigmask(SIG_SETMASK, &was, NULL);
}

/* Once the child is reaped: another may follow it (cw_start). */
static inline void cw_stop(chld_wait *w)
{
	if (w->up) pthread_join(w->th, NULL);
	w->up = false;
}

static inline void cw_close(chld_wait *w)
{
	cw_stop(w);
	if (w->fd >= 0) close(w->fd);
	w->fd = -1;
}

#endif
