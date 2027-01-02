/* SPDX-License-Identifier: MIT */
/* What does signing in to RetroAchievements say when it fails?
 *
 *     make check-rasignin
 *
 * A server on this machine answers with a status and a body, and ra_sign_in
 * asks it through the device's own route: net.c and curl.
 */
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../src/net.h"
#include "../src/rafetch.h"

static int failures;
static char g_url[64];
static int g_listen;
static const char *g_status, *g_body;

const char *ra_check_url(void) { return g_url; }

static void *serve(void *arg)
{
	(void)arg;
	for (;;) {
		char req[4096], reply[512];
		int c = accept(g_listen, NULL, NULL), n = 0;
		ssize_t r;

		if (c < 0) return NULL;
		/* The whole request: the headers, then what they say follows. */
		while (n < (int)sizeof req - 1 && (r = read(c, req + n, sizeof req - 1 - (size_t)n)) > 0) {
			char *end, *len;

			req[n += (int)r] = '\0';
			if (!(end = strstr(req, "\r\n\r\n"))) continue;
			len = strstr(req, "Content-Length:");
			if (!len || n - (int)(end + 4 - req) >= atoi(len + 15)) break;
		}
		n = snprintf(reply, sizeof reply,
		             "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",
		             g_status, strlen(g_body), g_body);
		if (write(c, reply, (size_t)n) != n) perror("write");
		close(c);
	}
}

static void sign_in(const char *status, const char *body, bool ok, const char *want)
{
	char err[160];
	bool got;

	g_status = status;
	g_body = body;
	got = ra_sign_in("someone", "not-a-real-password", err, sizeof err);
	if (got != ok || strcmp(err, want)) {
		printf("  FAIL: %s: %s \"%s\", want %s \"%s\"\n", status, got ? "in" : "out",
		       err, ok ? "in" : "out", want);
		failures++;
	}
}

int main(void)
{
	struct sockaddr_in sa = { .sin_family = AF_INET };
	socklen_t len = sizeof sa;
	net_field f = { "r", "login2" };
	char out[256];
	pthread_t th;

	unsetenv("http_proxy");
	sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	g_listen = socket(AF_INET, SOCK_STREAM, 0);
	if (g_listen < 0 || bind(g_listen, (struct sockaddr *)&sa, sizeof sa) ||
	    listen(g_listen, 4) || getsockname(g_listen, (struct sockaddr *)&sa, &len) ||
	    pthread_create(&th, NULL, serve, NULL)) {
		perror("server");
		return 1;
	}
	snprintf(g_url, sizeof g_url, "http://127.0.0.1:%d/", ntohs(sa.sin_port));

	printf("rasignin: what a failed sign-in says\n");
	sign_in("401 Unauthorized", "{\"Success\":false,\"Error\":\"Invalid\"}", false,
	        "wrong user name or password");
	sign_in("500 Internal Server Error", "oops", false,
	        "retroachievements.org refused (HTTP 500)");
	sign_in("429 Too Many Requests", "", false,
	        "retroachievements.org refused (HTTP 429)");
	sign_in("200 OK", "{\"Success\":false,\"Error\":\"Account locked\"}", false,
	        "Account locked");
	sign_in("200 OK", "{\"Success\":true,\"Token\":\"abc\"}", true, "");

	/* The other callers: the body on success, -1 on a refusal. */
	g_status = "200 OK";
	g_body = "{\"Success\":true}";
	if (net_post_buf(&f, 1, out, sizeof out, 5) != (long)strlen(g_body) || strcmp(out, g_body)) {
		printf("  FAIL: net_post_buf's body: \"%s\"\n", out);
		failures++;
	}
	g_status = "404 Not Found";
	if (net_post_buf(&f, 1, out, sizeof out, 5) != -1 || out[0]) {
		printf("  FAIL: net_post_buf on a 404\n");
		failures++;
	}

	/* Nobody there: a port with the listener gone. */
	shutdown(g_listen, SHUT_RDWR);
	pthread_join(th, NULL);
	close(g_listen);
	sign_in("no server", "", false, "could not reach retroachievements.org");

	/* A killed launcher's request files go at the next start; the rest of /tmp stays. */
	{
		static const char *const LEFT[] = { "tortos-ra-7-0.curl", "tortos-jf-cfg-7-1",
		                                    "plorpos-ota.curl", "muse.sock", "tortos_btkey" };
		char dir[] = "/tmp/rasignin-XXXXXX", p[128];
		int i;

		if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
		for (i = 0; i < 5; i++) {
			snprintf(p, sizeof p, "%s/%s", dir, LEFT[i]);
			close(open(p, O_WRONLY | O_CREAT, 0600));
		}
		net_sweep_tmp(dir);
		for (i = 0; i < 5; i++) {
			snprintf(p, sizeof p, "%s/%s", dir, LEFT[i]);
			if ((access(p, F_OK) == 0) != (i >= 3)) {
				printf("  FAIL: sweep: %s\n", LEFT[i]);
				failures++;
			}
			unlink(p);
		}
		rmdir(dir);
	}

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
