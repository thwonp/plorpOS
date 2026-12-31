/* SPDX-License-Identifier: MIT */
/* WiFi over the stock wpa_supplicant. See wifi.h for the position: none of
 * this is TortOS's own networking, it is a client of firmware that already
 * works.
 *
 * Everything runs through fork/execv rather than popen, and that is not
 * fastidiousness. An SSID is 32 arbitrary octets chosen by whoever owns the
 * access point, it arrives here from the air, and this process is root. A
 * network named `"; rm -rf / #` handed to a shell is a remote command
 * execution from anyone standing near the device. execv passes arguments as
 * a vector and never parses them, which removes the whole class rather than
 * escaping around it -- and it fixes the ordinary bugs too, since SSIDs with
 * spaces and quotes in them are common and legal.
 *
 * The passphrase still reaches wpa_cli as an argument, so it is briefly
 * visible in /proc/<pid>/cmdline. Closing that means speaking the control
 * protocol over its unix socket directly instead of shelling out at all.
 * Worth doing if this device ever runs anything untrusted; today the only
 * processes on it are the launcher, the emulator and the stock firmware, and
 * anything that could read that cmdline is already root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "wifi.h"
#if defined(PLATFORM_ANDROID)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#endif

#if defined(__linux__) && !defined(PLATFORM_ANDROID)

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

/* Run a command, capture stdout, return its exit status (-1 if it could not
 * be run at all). `out` is always NUL-terminated. */
static int run(char *const argv[], char *out, size_t cap)
{
	int fd[2], status = -1;
	pid_t pid;
	size_t used = 0;

	if (out && cap) out[0] = '\0';
	/* CLOEXEC: another thread's child must not hold the write end, or the read
	 * below ends only when that child does. */
	if (pipe2(fd, O_CLOEXEC) < 0) return -1;

	pid = fork();
	if (pid < 0) { close(fd[0]); close(fd[1]); return -1; }
	if (pid == 0) {
		close(fd[0]);
		dup2(fd[1], STDOUT_FILENO);
		dup2(fd[1], STDERR_FILENO);
		close(fd[1]);
		execv(argv[0], argv);
		_exit(127);
	}
	close(fd[1]);
	for (;;) {
		ssize_t n;
		char scratch[256];
		char *dst = (out && used + 1 < cap) ? out + used : scratch;
		size_t room = (out && used + 1 < cap) ? cap - used - 1 : sizeof scratch;
		n = read(fd[0], dst, room);
		if (n <= 0) break;
		if (dst != scratch) used += (size_t)n;
	}
	if (out && cap) out[used] = '\0';
	close(fd[0]);
	if (waitpid(pid, &status, 0) < 0) return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Our own wpa_supplicant and udhcpc, where the system loads the driver and
 * leaves the rest to the frontend: BaseOS on the H700, oakMOSS on the MagicX
 * boards, and the BasedOS fork on the GKD (plorpos-gkd.94), which has no
 * ConnMan. */
#if defined(PLATFORM_H700) || defined(PLATFORM_OAKMOSS) || defined(PLATFORM_BASEDOS)
#define WIFI_OWN_DAEMON 1
#endif

/* The TrimUI radio - and the H700's under BaseOS, which is the same
 * wpa_supplicant and BusyBox udhcpc with nothing around them: BaseOS loads the
 * driver and leaves the daemon, the credentials and the lease to the frontend
 * (plorpos-7ny.5). Where the two differ is marked PLATFORM_H700. */
#if !defined(PLATFORM_GKD) || defined(PLATFORM_BASEDOS)

#if defined(PLATFORM_MIYOO)
/* The Miyoo Mini Flip (plorpos-f1p.21): the stock firmware's supplicant, under
 * /customer/app, with no /run, no /sbin/ip and no default udhcpc script. The
 * RTL8188FU driver is loaded here, not by the OS as on BaseOS. Saved networks
 * stay in the firmware's /appconfigs conf, the stock firmware's own. */
#define WPA_CLI   "/customer/app/wpa_cli"
#define WPA_SUPP  "/customer/app/wpa_supplicant"
#define WPA_CONF  "/appconfigs/wpa_supplicant.conf"
#define IP_BIN    "/bin/ip"
#define UDHCPC_SCRIPT "/etc/init.d/udhcpc.script"
#else
#define WPA_CLI   "/usr/sbin/wpa_cli"
#define WPA_SUPP  "/usr/sbin/wpa_supplicant"
#define IP_BIN    "/sbin/ip"
#endif
#if defined(WIFI_OWN_DAEMON)
#include "platform.h"
#if defined(PLATFORM_MIYOO) || defined(PLATFORM_OAKMOSS)   /* no /run on either */
#define WPA_SOCK "/var/run/wpa_supplicant"
#else
#define WPA_SOCK "/run/wpa_supplicant"
#endif
#else
#define WPA_SOCK "/etc/wifi/sockets"
#endif
#define WLAN     "wlan0"

/* wpa_cli with the socket and interface always supplied, because forgetting
 * either makes it talk to a default path that does not exist here and fail in
 * a way that looks like "no wifi" rather than "wrong arguments". */
static int wpa(char *out, size_t cap, const char *a, const char *b,
               const char *c, const char *d)
{
	char *argv[10];
	int n = 0;

	argv[n++] = (char *)WPA_CLI;
	argv[n++] = (char *)"-p";
	argv[n++] = (char *)WPA_SOCK;
	argv[n++] = (char *)"-i";
	argv[n++] = (char *)WLAN;
	if (a) argv[n++] = (char *)a;
	if (b) argv[n++] = (char *)b;
	if (c) argv[n++] = (char *)c;
	if (d) argv[n++] = (char *)d;
	argv[n] = NULL;
	return run(argv, out, cap);
}

static bool wpa_ok(const char *a, const char *b, const char *c, const char *d)
{
	char out[128];
	return wpa(out, sizeof out, a, b, c, d) == 0 && strncmp(out, "OK", 2) == 0;
}

/* One value out of `key=value` output. */
static bool kv(const char *text, const char *key, char *out, int cap)
{
	size_t klen = strlen(key);
	const char *p = text;

	while (p && *p) {
		if (!strncmp(p, key, klen) && p[klen] == '=') {
			const char *v = p + klen + 1;
			const char *e = strchr(v, '\n');
			int n = e ? (int)(e - v) : (int)strlen(v);
			if (n >= cap) n = cap - 1;
			memcpy(out, v, (size_t)n);
			out[n] = '\0';
			return true;
		}
		p = strchr(p, '\n');
		if (p) p++;
	}
	return false;
}

#if defined(PLATFORM_ROTATE)
/* The Rotate is the H700's model on Debian: no udhcpc, and none needed -
 * systemd-networkd asks for the address whenever the link comes up and drops
 * it when the link goes (/etc/systemd/network/20-wlan0.network,
 * plorpos-3yv.17). So every lease step here is the network's, not ours. */
#define LEASES_OURS 0
#else
#define LEASES_OURS 1
#endif

static bool g_dhcp_asked;   /* one lease request per association */
static void dhcp_start(void);

#if defined(UDHCPC_SCRIPT)
#define UDHCPC_S " -s " UDHCPC_SCRIPT
#else
#define UDHCPC_S ""
#endif
#if defined(WIFI_OWN_DAEMON)
/* The lease, once the link is up - as launch_frontend.sh does at boot. Not
 * left to wifi_status: that asks only when something polls it, and the Wi-Fi
 * screen reads it once, after its scan, which finishes before the association
 * does - so turning Wi-Fi on there never fetched an address (2026-10-06).
 * Detached, like dhcp_start, so nothing waits on the radio. */
static void dhcp_after_join(void)
{
	pid_t pid;

	if (!LEASES_OURS) return;
	pid = fork();
	if (pid < 0) return;
	if (pid == 0) {
		if (fork() == 0) {
			char *argv[] = { (char *)"/bin/sh", (char *)"-c", (char *)
				"i=0; until " WPA_CLI " -p " WPA_SOCK " -i " WLAN " status 2>/dev/null"
				" | grep -q '^wpa_state=COMPLETED'; do [ $i -ge 30 ] && exit;"
				" sleep 1; i=$((i + 1)); done;"
				" exec /sbin/udhcpc -i " WLAN UDHCPC_S " -S -t 5 -T 7 -b -q", NULL };
			int null = open("/dev/null", O_RDWR);

			if (null >= 0) { dup2(null, 1); dup2(null, 2); }
			execv(argv[0], argv);
			_exit(127);
		}
		_exit(0);
	}
	waitpid(pid, NULL, 0);
	g_dhcp_asked = true;
}
#endif

#if defined(WIFI_OWN_DAEMON)
/* Network time on BaseOS (plorpos-2wl.25): its own ntpd supervisor, switched
 * with Wi-Fi. A never-set clock reads 1970 and every https download fails
 * until it is right; with Wi-Fi off nothing is left waking every 5 s for a
 * route. timedatectl keeps the choice in /data, and BaseOS starts it again at
 * the next boot. In the background: the menu never waits on it.
 *
 * oakMOSS on the Zero 40 runs no time daemon (plorpos-5tm.9): one BusyBox
 * ntpd -q a join sets the clock and the RTC (UTC) and exits, as radio.sh does
 * at boot and after a sleep; Wi-Fi off stops one still waiting for an answer.
 *
 * The Flip's firmware runs none either under plorpOS (plorpos-5tm.10), and its
 * BusyBox 1.20 ntpd exits at once if pool.ntp.org does not resolve, so the
 * one-shot waits for the lease's default route first (2 min at most, and only
 * while wpa_supplicant runs). launch.sh does the same at boot.
 *
 * The BasedOS fork on the GKD runs none either, and does as the Zero 40. */
static void net_time(bool on)
{
#if defined(PLATFORM_MIYOO)
	char *argv[] = { (char *)"/bin/sh", (char *)"-c", on
		? (char *)"(i=0; until " IP_BIN " route | grep -q '^default'; do"
		  " pidof wpa_supplicant > /dev/null && [ $i -lt 120 ] || exit;"
		  " sleep 1; i=$((i + 1)); done;"
		  " ntpd -n -q -p pool.ntp.org && hwclock -w -u) > /dev/null 2>&1 &"
		: (char *)"killall -q ntpd > /dev/null 2>&1", NULL };

	run(argv, NULL, 0);
#elif defined(PLATFORM_OAKMOSS) || defined(PLATFORM_BASEDOS)
	char *argv[] = { (char *)"/bin/sh", (char *)"-c", on
		? (char *)"(/usr/sbin/ntpd -n -q -p pool.ntp.org && /sbin/hwclock -w -u) > /dev/null 2>&1 &"
		: (char *)"killall -q ntpd > /dev/null 2>&1", NULL };

	run(argv, NULL, 0);
#else
	char *argv[] = { (char *)"/bin/sh", (char *)"-c", on
		? (char *)"/usr/bin/timedatectl set-ntp true > /dev/null 2>&1 &"
		: (char *)"/usr/bin/timedatectl set-ntp false > /dev/null 2>&1 &", NULL };

	if (access("/usr/bin/timedatectl", X_OK) == 0) run(argv, NULL, 0);
#endif
}
#endif

#if defined(PLATFORM_H700)
/* BaseOS's word on a built-in radio: BASEOS_WIFI=0 on the RG28XX. */
static bool baseos_no_radio(void)
{
	char line[64];
	bool no = false;
	FILE *f = fopen("/etc/baseos-release", "r");

	if (!f) return false;
	while (fgets(line, sizeof line, f))
		if (strncmp(line, "BASEOS_WIFI=0", 13) == 0) no = true;
	fclose(f);
	return no;
}
#endif

bool wifi_up(void)
{
	char out[128];
	int i;

	if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
	    strstr(out, "PONG")) return true;
#if defined(PLATFORM_H700)
	/* No built-in radio and no USB adapter's wlan0: say so now, not after
	 * the ~1 min of waits below for a radio that never comes (plorpos-7ny.44.5). */
	if (access("/sys/class/net/" WLAN, F_OK) != 0 && baseos_no_radio()) return false;
#endif

#if defined(WIFI_OWN_DAEMON)
	/* Our own daemon, on the card's config so saved networks survive a
	 * BaseOS update. wlan0 can be late - BaseOS loads the driver in the
	 * background, and a slow radio holds it until ~7 s uptime - so the start
	 * is retried while waiting, not attempted once. */
	{
		char conf[512];
		FILE *f;

#if defined(WPA_CONF)
		snprintf(conf, sizeof conf, "%s", WPA_CONF);
		/* The driver first: launch.sh loads it at boot, but Wi-Fi switched
		 * off and on later, or Wi-Fi off at boot, leaves no wlan0. */
		if (access("/sys/class/net/" WLAN, F_OK) != 0) {
			char *drv[] = { (char *)"/bin/sh", (char *)"-c", (char *)
				"grep -q 8188fu /proc/modules || insmod /mnt/SDCARD/plorpOS/8188fu.ko;"
				" /customer/app/axp_test wifion; sleep 2", NULL };
			run(drv, NULL, 0);
		}
		{
			char *up[] = { (char *)IP_BIN, (char *)"link", (char *)"set",
			               (char *)"dev", (char *)WLAN, (char *)"up", NULL };
			run(up, NULL, 0);
		}
#else
		snprintf(conf, sizeof conf, "%s/wpa_supplicant.conf", P_USERDATA);
#if defined(PLATFORM_OAKMOSS)
		/* oakMOSS leaves the supplicant to the launcher, and on the Zero 40
		 * loads no radio: the XR829's driver by name (it pulls in xradio_core
		 * and _mac); wlan0 is there ~3 s later (measured 2026-11-17). The
		 * Zero 28's RTL8189ES is loaded at boot, and again here after Wi-Fi
		 * was switched off (radio.sh unloads it). Never xradio there: it
		 * rescans SDIO and knocks the Realtek off (oakMOSS TODO.md). */
		if (access("/sys/class/net/" WLAN, F_OK) != 0) {
#if defined(PLATFORM_ZERO40)
			char *drv[] = { (char *)"/usr/sbin/modprobe", (char *)"xradio_wlan", NULL };
#else
			char *drv[] = { (char *)"/usr/sbin/modprobe", (char *)"8189es", NULL };
#endif
			run(drv, NULL, 0);
		}
		{
			char *up[] = { (char *)IP_BIN, (char *)"link", (char *)"set",
			               (char *)"dev", (char *)WLAN, (char *)"up", NULL };
			for (i = 0; i < 10 && access("/sys/class/net/" WLAN, F_OK) != 0; i++) sleep(1);
			run(up, NULL, 0);
		}
#endif
#endif
		if (access(conf, F_OK) != 0 && (f = fopen(conf, "w"))) {
			fputs("update_config=1\n", f);
			fclose(f);
		}
		for (i = 0; i < 20; i++) {
			char *argv[] = { (char *)WPA_SUPP, (char *)"-B",
			                 (char *)"-D", (char *)"nl80211,wext",
			                 (char *)"-i", (char *)WLAN, (char *)"-C",
			                 (char *)WPA_SOCK, (char *)"-c", conf, NULL };
			if (access("/sys/class/net/" WLAN, F_OK) == 0 && run(argv, NULL, 0) == 0)
				break;
			sleep(1);
		}
	}
#else
	{
		char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
		                 (char *)"start", NULL };
		run(argv, NULL, 0);
	}
#endif
	/* The stock start_service retries `ifconfig wlan0 up` five times with
	 * usleep 500000 between, so the socket is not there the instant this
	 * returns. Wait for the socket rather than for a guessed duration. */
	for (i = 0; i < 20; i++) {
		sleep(1);
		if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
		    strstr(out, "PONG")) {
#if defined(WIFI_OWN_DAEMON)
			dhcp_after_join();
			net_time(true);
#else
			/* The scan can finish before auto-association. Start the vendor
			 * DHCP client now; its retries wait for the link without a UI poll. */
			g_dhcp_asked = true;
			dhcp_start();
#endif
			return true;
		}
	}
	return false;
}

/* An address left on a dead link would read as connected to everything that
 * checks one - wifi_status included, the moment any network associates. */
static void lease_drop(void)
{
	/* BusyBox is shared; the applet link is /usr/bin on Brick, /bin on H700. */
	char *kill_dhcp[] = { (char *)"/bin/busybox", (char *)"killall",
	                      (char *)"udhcpc", NULL };
	char *flush[] = { (char *)IP_BIN, (char *)"addr", (char *)"flush",
	                  (char *)"dev", (char *)WLAN, NULL };

	if (!LEASES_OURS) return;
	run(kill_dhcp, NULL, 0);
	run(flush, NULL, 0);
}

void wifi_down(void)
{
	g_dhcp_asked = false;
#if defined(WIFI_OWN_DAEMON)
	/* The daemon goes, and the lease with it (lease_drop). And the lease is
	 * forgotten as asked for: wifi_status re-arms only on a state it can
	 * read, and with no daemon it reads none - so the next association after
	 * an off/on never asked for an address (measured 2026-10-06). */
	char out[64];

	wpa(out, sizeof out, "terminate", NULL, NULL, NULL);
	lease_drop();
	net_time(false);
#if defined(PLATFORM_ROTATE)
	/* And the radio with it: wlan0 down is what stops the firmware - 188 mA
	 * connected and idle, 121 mA down, and unloading the driver as well only
	 * 119 (2026-10-18). wpa_supplicant leaves the link up as it found it. */
	{
		char *down[] = { (char *)IP_BIN, (char *)"link", (char *)"set",
		                 (char *)"dev", (char *)WLAN, (char *)"down", NULL };
		run(down, NULL, 0);
	}
#endif
#else
	char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
	                 (char *)"stop", NULL };
	/* The stock stop takes wlan0 down, but leaves our udhcpc retrying on
	 * that dead interface. Stop it and clear the lease before the radio. */
	lease_drop();
	run(argv, NULL, 0);
#endif
}

/* Saved networks, so the list can say which ones are already known. */
static int known_ssids(char list[][WIFI_SSID_MAX], int max)
{
	char out[4096];
	char *line, *save;
	int n = 0;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return 0;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end;
		if (!tab) continue;                       /* the header has no tabs */
		if (!strncmp(line, "network id", 10)) continue;
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (n < max) snprintf(list[n++], WIFI_SSID_MAX, "%s", tab);
	}
	return n;
}

/* Parse a scan_results block. Split out so the blocking and non-blocking
 * entry points share one parser rather than drifting apart. Destroys `buf`. */
static int parse_results(char *buf, wifi_net *out, int max)
{
	char known[WIFI_MAX_NETS][WIFI_SSID_MAX];
	char *line, *save;
	int n = 0, nknown, i;

	nknown = known_ssids(known, WIFI_MAX_NETS);

	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *f[5], *p = line;
		int col = 0, sig;
		wifi_net e;

		if (!strncmp(line, "bssid", 5)) continue; /* header */
		/* bssid \t freq \t signal \t flags \t ssid, and the ssid is last
		 * because it may itself contain anything except a tab. */
		while (col < 5) {
			f[col++] = p;
			p = strchr(p, '\t');
			if (!p) break;
			*p++ = '\0';
		}
		if (col < 5) continue;                    /* hidden: no ssid column */
		if (!f[4][0]) continue;

		memset(&e, 0, sizeof e);
		snprintf(e.ssid, sizeof e.ssid, "%s", f[4]);
		sig = atoi(f[2]);
		e.signal = sig;
		e.secured = strstr(f[3], "WPA") || strstr(f[3], "WEP");
		for (i = 0; i < nknown; i++)
			if (!strcmp(known[i], e.ssid)) { e.known = true; break; }

		/* One row per SSID. An access point with two radios answers twice and
		 * a mesh answers once per node; showing the same name three times
		 * would be a list of hardware, not a list of networks. Strongest
		 * wins, because that is the one it will actually associate with. */
		for (i = 0; i < n; i++)
			if (!strcmp(out[i].ssid, e.ssid)) break;
		if (i < n) {
			if (e.signal > out[i].signal) out[i].signal = e.signal;
			continue;
		}
		if (n < max) out[n++] = e;
	}

	/* Strongest first. n is at most WIFI_MAX_NETS, so an insertion sort is
	 * the right amount of machinery. */
	for (i = 1; i < n; i++) {
		wifi_net t = out[i];
		int j = i - 1;
		while (j >= 0 && out[j].signal < t.signal) { out[j + 1] = out[j]; j--; }
		out[j + 1] = t;
	}
	return n;
}

/* The networks the supplicant already holds, with no scan and no radio time.
 * Instant, so a screen has something to show while a scan runs. Signal is 0 and
 * meaningless until the scan lands - a saved network is not necessarily in
 * range, and this deliberately does not pretend to know. */
int wifi_known(wifi_net *out, int max)
{
	char list[WIFI_MAX_NETS][WIFI_SSID_MAX];
	int n, i, k = 0;

	n = known_ssids(list, WIFI_MAX_NETS);
	for (i = 0; i < n && k < max; i++) {
		memset(&out[k], 0, sizeof out[k]);
		/* Bounded read, not just a bounded write. known_ssids terminates
		 * every row, but the compiler cannot see that and assumes the copy
		 * could run the whole 24 x 33 array. */
		snprintf(out[k].ssid, sizeof out[k].ssid, "%.*s",
		         (int)(WIFI_SSID_MAX - 1), list[i]);
		out[k].known = true;
		out[k].secured = true;    /* a saved network needed a key, or did not */
		k++;
	}
	return k;
}

/* A scan that does not block the caller.
 *
 * The settling rule is the same one wifi_scan has always used and it is not
 * negotiable: results fill in over several seconds and the WEAK entries arrive
 * last. Measured 2026-08-29, a flat 3-second wait returned one network where
 * the radio could see two, and the one it dropped was the weaker of the pair -
 * exactly the network somebody is squinting at the list for. Two identical
 * counts in a row means it has finished; a cap stops a radio that never settles
 * from scanning forever.
 *
 * What changed is only WHO waits. This holds the same state across calls and
 * does at most one scan_results per second, so a screen can poll it from the
 * frame it is already drawing instead of standing still for nine. */
static char g_scan[8192];
static int  g_scan_last, g_scan_stable, g_scan_ticks;
static bool g_scanning;
static time_t g_scan_next;

bool wifi_scan_start(void)
{
	char buf[512];

	if (wpa(buf, sizeof buf, "ping", NULL, NULL, NULL) != 0 ||
	    !strstr(buf, "PONG")) return false;
	wpa(buf, sizeof buf, "scan", NULL, NULL, NULL);
	g_scan[0] = '\0';
	g_scan_last = -1;
	g_scan_stable = 0;
	g_scan_ticks = 0;
	g_scan_next = time(NULL) + 1;
	g_scanning = true;
	return true;
}

/* 0 while running, 1 when results are ready to take, -1 if no scan is running.
 * Safe to call every frame: it does nothing until its next second is due. */
int wifi_scan_poll(void)
{
	const char *q;
	int c = 0;

	if (!g_scanning) return -1;
	if (time(NULL) < g_scan_next) return 0;
	g_scan_next = time(NULL) + 1;

	if (++g_scan_ticks >= 9) { g_scanning = false; return 1; }  /* cap */
	if (wpa(g_scan, sizeof g_scan, "scan_results", NULL, NULL, NULL) != 0)
		return 0;

	for (q = g_scan; *q; q++) if (*q == '\n') c++;
	if (c > 0 && c == g_scan_last) {
		if (++g_scan_stable >= 2) { g_scanning = false; return 1; }
	} else {
		g_scan_stable = 0;
		g_scan_last = c;
	}
	return 0;
}

int wifi_scan_take(wifi_net *out, int max)
{
	if (g_scan_last <= 0) return 0;           /* radio up, nothing heard */
	return parse_results(g_scan, out, max);
}

/* The blocking form, kept for the --wifi diagnostic where standing still is
 * exactly what is wanted. Built on the same three calls so there is one scan
 * implementation rather than two that can disagree. */
int wifi_scan(wifi_net *out, int max)
{
	if (!wifi_scan_start()) return -1;
	while (wifi_scan_poll() == 0) sleep(1);
	return wifi_scan_take(out, max);
}

/* Ask for a lease. The vendor's own invocation, from /etc/wifi/udhcpc_wlan0.
 *
 * Lifted out of wifi_connect because associating is not the only way to end up
 * associated: wpa_supplicant rejoins a saved network by itself the moment it
 * starts, and nothing was fetching an address for that.
 *
 * Fire and forget, NOT run(). run() waits, and this can take `-t 5 -T 7` -
 * thirty-five seconds - before -b gives up and backgrounds itself. wifi_status
 * is polled from the menu, so waiting there would stall the shelf for half a
 * minute on a network that is simply slow to answer. Double-forked so the
 * child is reparented to init and there is no zombie to reap, because nothing
 * here is going to come back and wait for it. */
static void dhcp_start(void)
{
	pid_t pid;

	if (!LEASES_OURS) return;
	pid = fork();
	if (pid < 0) return;
	if (pid == 0) {
		if (fork() == 0) {
			char *argv[] = { (char *)"/sbin/udhcpc", (char *)"-i", (char *)WLAN,
#if defined(UDHCPC_SCRIPT)
			                 (char *)"-s", (char *)UDHCPC_SCRIPT,
#endif
			                 (char *)"-S", (char *)"-t", (char *)"5",
			                 (char *)"-T", (char *)"7", (char *)"-b",
			                 (char *)"-q", NULL };
			int null = open("/dev/null", O_RDWR);

			if (null >= 0) { dup2(null, 1); dup2(null, 2); }
			execv(argv[0], argv);
			_exit(127);
		}
		_exit(0);
	}
	waitpid(pid, NULL, 0);          /* the middle one, which exits at once */
}

wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	char out[2048], state[64];

	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';

	if (wpa(out, sizeof out, "status", NULL, NULL, NULL) != 0) return WIFI_OFF;
	if (!kv(out, "wpa_state", state, sizeof state)) return WIFI_OFF;

	if (ssid && ssid_cap) kv(out, "ssid", ssid, ssid_cap);
	if (ip && ip_cap) kv(out, "ip_address", ip, ip_cap);

	/* COMPLETED is associated, which is not the same as usable.
	 *
	 * wpa_supplicant rejoins a saved network on its own at startup, so the
	 * state reaches COMPLETED with no lease, no route and no udhcpc ever
	 * having run - and reporting that as CONNECTED put the SSID in the menu
	 * and lit up every row that needs the network. Over The Hare then opened
	 * and said "Wi-Fi went away", which is the one thing that had not
	 * happened. An association with no address is still connecting.
	 *
	 * And it will stay that way unless something asks: the only udhcpc call
	 * used to be inside wifi_connect, the path taken by choosing an SSID by
	 * hand. Asking here is what makes an auto-rejoin finish by itself. */
	if (!strcmp(state, "COMPLETED")) {
		char addr[64];

		if (kv(out, "ip_address", addr, sizeof addr) && addr[0]) {
			g_dhcp_asked = false;  /* armed again for the next association */
			return WIFI_CONNECTED;
		}
		/* Once per association, not once per poll: this is called from
		 * menu_build, and a udhcpc per frame would be a fork bomb wearing a
		 * status query's clothes. */
		if (!g_dhcp_asked) { g_dhcp_asked = true; dhcp_start(); }
		return WIFI_CONNECTING;
	}
#if defined(WIFI_OWN_DAEMON)
	g_dhcp_asked = false;              /* not associated: arm for the next one */
#endif
	/* Brick's client is already retrying while association completes. Keep
	 * its flag through scans/handshakes; off or a successful lease re-arms it. */
	if (!strcmp(state, "SCANNING") || !strcmp(state, "DISCONNECTED") ||
	    !strcmp(state, "INACTIVE"))   return WIFI_IDLE;
	return WIFI_CONNECTING;
}

/* The id wpa_supplicant already has for this SSID, or -1. */
static int saved_id(const char *ssid, char *out_id, size_t cap)
{
	char out[4096];
	char *line, *save;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return -1;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t'), *end;
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		snprintf(out_id, cap, "%.15s", line);
		return 0;
	}
	return -1;
}

bool wifi_connect(const char *ssid, const char *psk)
{
	char out[256], id[16], quoted[WIFI_SSID_MAX + 4], qpsk[80];
	bool reused = false;
	int i;

	if (!ssid || !*ssid) return false;
	if (!wifi_up()) return false;

	/* An already-saved network is joined by its id. Creating a second entry
	 * for it and handing that entry no passphrase produced a key_mgmt=NONE
	 * config - an OPEN network - pointed at a WPA2 access point, which cannot
	 * associate. That is what "connect to a saved network" did until
	 * 2026-08-29, and it failed every time. */
	if (psk && *psk) {
		/* A new passphrase for a known SSID replaces the old entry rather
		 * than sitting beside it, or the stale one competes to associate. */
		if (saved_id(ssid, id, sizeof id) == 0)
			wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	} else if (saved_id(ssid, id, sizeof id) == 0) {
		reused = true;
	}

	if (!reused && wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0)
		return false;
	if (!reused)
	{	/* the id is the last line, and there may be a status line above it */
		char *nl = strrchr(out, '\n');
		char *v = out;
		while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
		if (nl) v = nl + 1;
		snprintf(id, sizeof id, "%.15s", v);
	}
	if (!id[0] || id[0] < '0' || id[0] > '9') return false;

	/* wpa_supplicant wants the value quoted INSIDE the argument: the quotes
	 * are part of the config syntax, not shell quoting, and execv would never
	 * have stripped them anyway. */
	if (!reused) {
		snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
		if (!wpa_ok("set_network", id, "ssid", quoted)) goto fail;

		if (psk && *psk) {
			snprintf(qpsk, sizeof qpsk, "\"%s\"", psk);
			if (!wpa_ok("set_network", id, "psk", qpsk)) goto fail;
		} else {
			/* Genuinely open, and only because the scan said so. */
			if (!wpa_ok("set_network", id, "key_mgmt", "NONE")) goto fail;
		}
	}

	if (!wpa_ok("enable_network", id, NULL, NULL)) goto fail;
	if (!wpa_ok("select_network", id, NULL, NULL)) goto fail;

	/* Association is not instant and a wrong passphrase looks exactly like a
	 * slow one until the supplicant gives up, so this waits rather than
	 * reporting a success the moment the command was accepted. */
	for (i = 0; i < 20; i++) {
		sleep(1);
		if (wifi_status(NULL, 0, NULL, 0) == WIFI_CONNECTED) break;
	}
	if (wifi_status(NULL, 0, NULL, 0) != WIFI_CONNECTED) goto fail;

	/* Only now is the credential worth keeping. Saving before association
	 * would fill the config with passwords that never worked. */
	wpa(out, sizeof out, "save_config", NULL, NULL, NULL);

	dhcp_start();
	return true;

fail:
	/* select_network disables every OTHER network, so a failed attempt used
	 * to leave the whole saved list switched off - one bad try and the device
	 * never rejoined anything again, silently, with wpa_state sitting at
	 * INACTIVE and the saved entry marked [DISABLED]. Put them back. */
	if (!reused) wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
#if defined(WIFI_OWN_DAEMON)
	/* And stay off: enabled, the saved list would rejoin the previous
	 * network the moment this returns, and a failed join must not do that
	 * (user, 2026-10-05). It rejoins at the next Wi-Fi on or boot. */
	wpa(out, sizeof out, "disconnect", NULL, NULL, NULL);
#endif
	return false;
}

bool wifi_forget(const char *ssid)
{
	char out[4096];
	char *line, *save;
	bool hit = false;
#if defined(WIFI_OWN_DAEMON)
	char cur[64];

	wifi_status(cur, sizeof cur, NULL, 0);
#endif

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return false;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end, id[16];
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		snprintf(id, sizeof id, "%.15s", line);
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		if (wpa_ok("remove_network", id, NULL, NULL)) hit = true;
	}
	if (hit) {
		char tmp[128];
		wpa(tmp, sizeof tmp, "save_config", NULL, NULL, NULL);
#if defined(WIFI_OWN_DAEMON)
		/* The network in use: its lease stayed on wlan0, and another saved
		 * network rejoining read as connected on the old address, never
		 * asking for its own (plorpos-7ny.5, 2026-10-06). */
		if (!strcmp(cur, ssid)) lease_drop();
#endif
	}
	return hit;
}

#if defined(PLATFORM_ROTATE)
/* SSH is Debian's ssh.service, off on a fresh card (plorpos-3yv.13.4), and
 * the switch enables it, so it is still on after a reboot. Turning it off
 * keeps the sessions already open. In the background: enable/disable reload
 * systemd, ~4 s here, and the menu would stand still that long (measured). */
bool wifi_svc_on(wifi_svc s)
{
	char *argv[] = { (char *)"/usr/bin/systemctl", (char *)"is-enabled", (char *)"--quiet",
	                 (char *)"ssh", NULL };
	return s == WIFI_SSH && run(argv, NULL, 0) == 0;
}

bool wifi_svc_set(wifi_svc s, bool on)
{
	char *argv[] = { (char *)"/bin/sh", (char *)"-c", on
		? (char *)"/usr/bin/systemctl enable --now ssh > /dev/null 2>&1 &"
		: (char *)"/usr/bin/systemctl disable --now ssh > /dev/null 2>&1 &", NULL };
	return s == WIFI_SSH && run(argv, NULL, 0) == 0;
}
#endif

#if (defined(PLATFORM_MIYOO) || defined(PLATFORM_OAKMOSS)) && defined(__linux__)
#include "db.h"
/* SSH on the Flip is plorpOS's own dropbear (plorpos-f1p.62.2), off on a
 * fresh card. The switch is the "ssh" setting, which boot.env carries to
 * launch.sh so it is still on after a reboot; plorpOS/ssh.sh starts and stops
 * it for both. Login is as plorpos with the password plorpos, or with a key
 * from plorpOS/ssh/authorized_keys. */
bool wifi_svc_on(wifi_svc s)
{
	return s == WIFI_SSH && db_get_int(db_dev(), "ssh", 0);
}

bool wifi_svc_set(wifi_svc s, bool on)
{
	char *argv[] = { (char *)"/bin/sh", (char *)"/mnt/SDCARD/plorpOS/ssh.sh",
	                 on ? (char *)"start" : (char *)"stop", NULL };
	if (s != WIFI_SSH || !db_set_int(db_dev(), "ssh", on ? 1 : 0)) return false;
	db_write_boot_env();
	run(argv, NULL, 0);
	return true;
}
#endif

#if defined(PLATFORM_BASEDOS)
#include "db.h"
/* SSH on the BasedOS fork is the base's OpenSSH, which BasedOS leaves to the
 * frontend: off on a fresh card (root has no password there). The switch is
 * the "ssh" setting, which boot.env carries to launch_frontend.sh so it is
 * still on after a reboot. Off stops the listener by its pid file and keeps
 * the sessions already open. (unverified on the device: plorpos-gkd.94.1) */
bool wifi_svc_on(wifi_svc s)
{
	return s == WIFI_SSH && db_get_int(db_dev(), "ssh", 0);
}

bool wifi_svc_set(wifi_svc s, bool on)
{
	char *argv[] = { (char *)"/bin/sh", (char *)"-c", on
		? (char *)"[ -f /run/sshd.pid ] || /etc/init.d/sshd > /dev/null 2>&1"
		: (char *)"kill $(cat /run/sshd.pid) > /dev/null 2>&1", NULL };

	if (s != WIFI_SSH || !db_set_int(db_dev(), "ssh", on ? 1 : 0)) return false;
	db_write_boot_env();
	run(argv, NULL, 0);
	return true;
}
#endif

#else  /* PLATFORM_GKD: ROCKNIX's ConnMan, driven the way ROCKNIX drives it */

/* ROCKNIX keeps the network in system.cfg, not in ConnMan. At every boot, and
 * after every resume, its scripts run `wifictl enable|disable` from
 * wifi.enabled, and `wifictl enable` rewrites ConnMan's profile from wifi.ssid
 * and wifi.key and deletes every other network ConnMan had saved. Anything
 * set in ConnMan alone is undone by the next wake. So this writes those keys
 * and calls wifictl, exactly as the stock menu does, and asks ConnMan only
 * what it can see. The cost is ROCKNIX's: one remembered network.
 *
 * The keys are written here in C rather than through set_setting, a shell
 * function that pushes its value through sed. An SSID comes off the air, and
 * the file header says what that means for a shell. */
#include <signal.h>

#include "atomic.h"

#define CONNMANCTL "/usr/bin/connmanctl"
#define WIFICTL    "/usr/bin/wifictl"
#define CFG        "/storage/.config/system/configs/system.cfg"
#define CFG_STOCK  "/usr/config/system/configs/system.cfg"   /* before the first write */
#define CM_PROFILE "/storage/.cache/connman/wifi.config"
#define SYSTEMCTL  "/usr/bin/systemctl"
#define SSHD_MARK  "/storage/.cache/services/sshd.conf"  /* sshd.service's condition */

#ifndef PLATFORM_RGDS   /* no ConnMan there: nm() below */
static int cm(char *out, size_t cap, const char *a, const char *b, const char *c)
{
	char *argv[] = { (char *)CONNMANCTL, (char *)a, (char *)b, (char *)c, NULL };
	return run(argv, out, cap);
}
#endif

static void wifictl(const char *verb)
{
	char *argv[] = { (char *)WIFICTL, (char *)verb, NULL };
	run(argv, NULL, 0);
}

/* The first `key=` line, as ROCKNIX's own get_setting reads it. */
static bool cfg_get(const char *key, char *out, int cap)
{
	char line[512];
	size_t klen = strlen(key);
	FILE *f = fopen(CFG, "r");
	bool hit = false;

	out[0] = '\0';
	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		if (strncmp(line, key, klen) || line[klen] != '=') continue;
		line[strcspn(line, "\r\n")] = '\0';
		snprintf(out, (size_t)cap, "%s", line + klen + 1);
		hit = true;
		break;
	}
	fclose(f);
	return hit;
}

/* Replace the first `key=` line, or append one. A newline in the value would
 * forge a second key, so it is refused rather than escaped: the file has no
 * escaping. */
static bool cfg_set(const char *key, const char *val)
{
	char line[512];
	size_t klen = strlen(key);
	bool done = false;
	FILE *in, *out;

	if (strpbrk(val, "\r\n")) return false;
	in = fopen(CFG, "r");
	if (!in) in = fopen(CFG_STOCK, "r");
	out = atomic_open(CFG, 0644);
	if (!out) { if (in) fclose(in); return false; }
	while (in && fgets(line, sizeof line, in)) {
		if (!done && !strncmp(line, key, klen) && line[klen] == '=') {
			fprintf(out, "%s=%s\n", key, val);
			done = true;
		} else {
			fputs(line, out);
		}
	}
	if (in) fclose(in);
	if (!done) fprintf(out, "%s=%s\n", key, val);
	return atomic_commit(out, CFG);
}

#ifdef PLATFORM_RGDS
/* The RG DS's ROCKNIX (20261101) runs NetworkManager and iwd, and has no
 * ConnMan: its wifictl is `enable`/`disable` (rfkill) and `connect`, which
 * joins wifi.ssid with wifi.key through nmcli and names the connection after
 * the SSID. The keys in system.cfg are still what its boot scripts go by, so
 * the design above stands - this only asks NetworkManager, not ConnMan, what
 * is on, in range and connected (plorpos-rgds.8). */
#define NMCLI "/usr/bin/nmcli"
static int nm(char *out, size_t cap, const char *a, const char *b, const char *c,
              const char *d, const char *e, const char *f)
{
	char *argv[] = { (char *)NMCLI, (char *)a, (char *)b, (char *)c, (char *)d,
	                 (char *)e, (char *)f, NULL };
	return run(argv, out, cap);
}

static bool powered(void)
{
	char out[64];
	return nm(out, sizeof out, "-t", "-f", "WIFI", "radio", NULL, NULL) == 0 &&
	       !strncmp(out, "enabled", 7);
}

/* One `nmcli -t` line's last field, cut off; ':' inside a value is "\:", so
 * the last unescaped one is the separator. NULL when there is none. */
static char *nm_cut_last(char *line)
{
	char *p = line + strlen(line);

	while (p > line) {
		p--;
		if (*p == ':' && (p == line || p[-1] != '\\')) { *p = '\0'; return p + 1; }
	}
	return NULL;
}

/* "\:" and "\\" back to the characters, in place. */
static void nm_unescape(char *v)
{
	char *w = v;
	for (; *v; v++) {
		if (*v == '\\' && (v[1] == ':' || v[1] == '\\')) v++;
		*w++ = *v;
	}
	*w = '\0';
}

/* The wifi device's row of `dev status`: its name, state and connection. */
static bool nm_wifi_dev(char *dev, int dcap, char *state, int scap, char *conn, int ccap)
{
	char buf[2048], *line, *save;

	if (nm(buf, sizeof buf, "-t", "-f", "TYPE,DEVICE,STATE,CONNECTION", "dev", "status", NULL) != 0)
		return false;
	for (line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *d, *st, *c;

		if (strncmp(line, "wifi:", 5)) continue;
		d = line + 5;
		if (!(st = strchr(d, ':'))) continue;
		*st++ = '\0';
		if (!(c = strchr(st, ':'))) continue;
		*c++ = '\0';
		nm_unescape(c);
		snprintf(dev, (size_t)dcap, "%s", d);
		snprintf(state, (size_t)scap, "%s", st);
		snprintf(conn, (size_t)ccap, "%s", c);
		return true;
	}
	return false;
}
#else
/* The radio is on when ConnMan's wifi technology is powered. */
static bool powered(void)
{
	char out[2048];
	const char *p, *next;

	if (cm(out, sizeof out, "technologies", NULL, NULL) != 0) return false;
	p = strstr(out, "/net/connman/technology/wifi");
	if (!p) return false;
	next = strstr(p + 1, "/net/connman/");
	p = strstr(p, "Powered = True");
	return p && (!next || p < next);
}

/* One `connmanctl services` line: three state flags, a space, the name padded
 * to a column, then the service id. The name may hold spaces, the id never
 * does, so the id is the last word and the name is everything before it.
 * Destroys `line`. False for anything that is not a named wifi service. */
static bool cm_line(char *line, char *state, char **name, char **id)
{
	char *sp, *end;

	if (strlen(line) < 5) return false;
	sp = strrchr(line, ' ');
	if (!sp || strncmp(sp + 1, "wifi_", 5)) return false;
	*state = line[2];
	*id = sp + 1;
	for (end = sp; end > line + 4 && end[-1] == ' '; end--) ;
	*end = '\0';
	*name = line + 4;
	return (*name)[0] != '\0';              /* hidden: no name to show */
}
#endif /* !PLATFORM_RGDS: powered() and cm_line() */

#ifndef PLATFORM_RGDS
/* One field of `connmanctl services <id>`, up to the end of its line. */
static bool cm_field(const char *id, const char *field, char *out, int cap)
{
	char buf[2048];
	const char *p, *e;
	int n;

	if (cm(buf, sizeof buf, "services", id, NULL) != 0) return false;
	p = strstr(buf, field);
	if (!p) return false;
	p += strlen(field);
	e = strchr(p, '\n');
	n = e ? (int)(e - p) : (int)strlen(p);
	if (n >= cap) n = cap - 1;
	memcpy(out, p, (size_t)n);
	out[n] = '\0';
	return true;
}
#endif

bool wifi_up(void)
{
	int i;

	if (powered()) return true;
#ifdef PLATFORM_RGDS
	/* This wifictl only lifts rfkill: the key the boot scripts read, and
	 * NetworkManager's own switch, are set here. */
	cfg_set("wifi.enabled", "1");
	wifictl("enable");
	nm(NULL, 0, "radio", "wifi", "on", NULL, NULL, NULL);
#else
	wifictl("enable");                      /* also sets wifi.enabled=1 */
#endif
	for (i = 0; i < 20; i++) {
		if (powered()) return true;
		sleep(1);
	}
	return false;
}

void wifi_down(void)
{
#ifdef PLATFORM_RGDS
	cfg_set("wifi.enabled", "0");
#endif
	wifictl("disable");                     /* also sets wifi.enabled=0 */
}

int wifi_known(wifi_net *out, int max)
{
	char ssid[WIFI_SSID_MAX], key[80];

	if (max < 1 || !cfg_get("wifi.ssid", ssid, sizeof ssid) || !ssid[0]) return 0;
	cfg_get("wifi.key", key, sizeof key);
	memset(&out[0], 0, sizeof out[0]);
	snprintf(out[0].ssid, sizeof out[0].ssid, "%s", ssid);
	out[0].known = true;
	out[0].secured = key[0] != '\0';
	return 1;
}

/* `connmanctl scan wifi` returns when the scan is complete (about 2 s here),
 * so the scan runs as a child and the poll only asks whether it has exited.
 * The cap is for a scan that never answers. */
static pid_t  g_scan_pid;
static time_t g_scan_deadline;

bool wifi_scan_start(void)
{
	pid_t pid;

	if (g_scan_pid > 0) return true;        /* one already running */
	if (!powered()) return false;
	pid = fork();
	if (pid < 0) return false;
	if (pid == 0) {
#ifdef PLATFORM_RGDS
		char *argv[] = { (char *)NMCLI, (char *)"-w", (char *)"12", (char *)"dev",
		                 (char *)"wifi", (char *)"rescan", NULL };
#else
		char *argv[] = { (char *)CONNMANCTL, (char *)"scan", (char *)"wifi", NULL };
#endif
		int null = open("/dev/null", O_RDWR);
		if (null >= 0) { dup2(null, 1); dup2(null, 2); }
		execv(argv[0], argv);
		_exit(127);
	}
	g_scan_pid = pid;
	g_scan_deadline = time(NULL) + 15;
	return true;
}

int wifi_scan_poll(void)
{
	if (g_scan_pid <= 0) return -1;
	if (waitpid(g_scan_pid, NULL, WNOHANG) == 0) {
		if (time(NULL) < g_scan_deadline) return 0;
		kill(g_scan_pid, SIGKILL);
		waitpid(g_scan_pid, NULL, 0);
	}
	g_scan_pid = 0;
	return 1;
}

int wifi_scan_take(wifi_net *out, int max)
{
	char buf[8192], saved[WIFI_SSID_MAX];
	char *line, *save;
	int n = 0, i;

#ifdef PLATFORM_RGDS
	if (nm(buf, sizeof buf, "-t", "-f", "SSID,SIGNAL,SECURITY", "dev", "wifi", "list") != 0) return 0;
#else
	if (cm(buf, sizeof buf, "services", NULL, NULL) != 0) return 0;
#endif
	cfg_get("wifi.ssid", saved, sizeof saved);
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		wifi_net e;
#ifdef PLATFORM_RGDS
		/* SSID:SIGNAL:SECURITY - SIGNAL 0-100 on ConnMan's scale, SECURITY
		 * empty for an open network. A hidden network has no SSID. */
		char *sec = nm_cut_last(line), *sig = sec ? nm_cut_last(line) : NULL;

		if (!sig || !line[0]) continue;
		nm_unescape(line);
		memset(&e, 0, sizeof e);
		snprintf(e.ssid, sizeof e.ssid, "%s", line);
		e.signal = atoi(sig) / 2 - 100;
		e.secured = sec[0] != '\0' && strcmp(sec, "--");
#else
		char state, *name, *id, str[16];

		if (!cm_line(line, &state, &name, &id)) continue;
		memset(&e, 0, sizeof e);
		snprintf(e.ssid, sizeof e.ssid, "%s", name);
		/* ConnMan's Strength is 0-100, which is its own 2 x (dBm + 100). */
		e.signal = cm_field(id, "Strength = ", str, sizeof str)
		           ? atoi(str) / 2 - 100 : -100;
		e.secured = !strstr(id, "_none");
#endif
		e.known = saved[0] && !strcmp(saved, e.ssid);

		/* One row per SSID, strongest wins: see the TrimUI parse_results. */
		for (i = 0; i < n; i++)
			if (!strcmp(out[i].ssid, e.ssid)) break;
		if (i < n) {
			if (e.signal > out[i].signal) out[i].signal = e.signal;
			continue;
		}
		if (n < max) out[n++] = e;
	}
	for (i = 1; i < n; i++) {                 /* strongest first */
		wifi_net t = out[i];
		int j = i - 1;
		while (j >= 0 && out[j].signal < t.signal) { out[j + 1] = out[j]; j--; }
		out[j + 1] = t;
	}
	return n;
}

int wifi_scan(wifi_net *out, int max)
{
	if (!wifi_scan_start()) return -1;
	while (wifi_scan_poll() == 0) sleep(1);
	return wifi_scan_take(out, max);
}

/* ConnMan's state flag: O online and R ready have an address; a association
 * and c configuration are on the way. */
wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	char buf[8192];
	char *line, *save;
	wifi_state st = WIFI_IDLE;

	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';
	if (!powered()) return WIFI_OFF;
#ifdef PLATFORM_RGDS
	{
		char dev[32], state[48], conn[WIFI_SSID_MAX];

		(void)buf; (void)line; (void)save;
		if (!nm_wifi_dev(dev, sizeof dev, state, sizeof state, conn, sizeof conn)) return WIFI_IDLE;
		if (!strncmp(state, "connecting", 10)) return WIFI_CONNECTING;
		if (strcmp(state, "connected")) return st;
		/* wifictl names the connection after the SSID. */
		if (ssid && ssid_cap) snprintf(ssid, (size_t)ssid_cap, "%s", conn);
		if (ip && ip_cap) {
			char v4[128];
			if (nm(v4, sizeof v4, "-g", "IP4.ADDRESS", "dev", "show", dev, NULL) == 0) {
				v4[strcspn(v4, "/ |\n")] = '\0';
				snprintf(ip, (size_t)ip_cap, "%s", v4);
			}
		}
		return WIFI_CONNECTED;
	}
#else
	if (cm(buf, sizeof buf, "services", NULL, NULL) != 0) return WIFI_IDLE;
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char state, *name, *id;

		if (!cm_line(line, &state, &name, &id)) continue;
		if (state == 'O' || state == 'R') {
			if (ssid && ssid_cap) snprintf(ssid, (size_t)ssid_cap, "%s", name);
			if (ip && ip_cap) {
				char v4[256], *a;
				if (cm_field(id, "IPv4 = [ ", v4, sizeof v4) &&
				    (a = strstr(v4, "Address="))) {
					a += 8;
					a[strcspn(a, ", ]")] = '\0';
					snprintf(ip, (size_t)ip_cap, "%s", a);
				}
			}
			return WIFI_CONNECTED;
		}
		if (state == 'a' || state == 'c') st = WIFI_CONNECTING;
	}
	return st;
#endif
}

/* Joining is wifictl's: it writes ConnMan's profile from the keys and
 * restarts it. The keys are only kept if the join works; otherwise the old
 * ones go back and the old network is rejoined. A saved network chosen again
 * with no passphrase keeps the one it has. */
bool wifi_connect(const char *ssid, const char *psk)
{
	char old_ssid[WIFI_SSID_MAX], old_key[80], cur[WIFI_SSID_MAX];
	const char *key;
	int i;

	if (!ssid || !*ssid) return false;
	cfg_get("wifi.ssid", old_ssid, sizeof old_ssid);
	cfg_get("wifi.key", old_key, sizeof old_key);
	key = (psk && *psk) ? psk : !strcmp(old_ssid, ssid) ? old_key : "";
	if (!cfg_set("wifi.ssid", ssid) || !cfg_set("wifi.key", key)) goto fail;

#ifdef PLATFORM_RGDS
	/* Joining is `wifictl connect` here: it reads the two keys just written
	 * and returns when nmcli has joined or given up. */
	wifi_up();
	wifictl("connect");
#else
	wifictl("enable");
#endif
	for (i = 0; i < 20; i++) {
		if (wifi_status(cur, sizeof cur, NULL, 0) == WIFI_CONNECTED &&
		    !strcmp(cur, ssid)) return true;
		sleep(1);
	}
fail:
	cfg_set("wifi.ssid", old_ssid);
	cfg_set("wifi.key", old_key);
#ifdef PLATFORM_RGDS
	/* The failed network's connection goes; the old one is joined again. */
	if (strcmp(old_ssid, ssid)) nm(NULL, 0, "connection", "delete", "id", ssid, NULL, NULL);
	if (old_ssid[0]) wifictl("connect");
#else
	if (old_ssid[0]) wifictl("enable");
	else unlink(CM_PROFILE);                 /* nothing to go back to: see wifi_forget */
#endif
	return false;
}

/* Not through wifictl: with no SSID, its connect step matches whatever service
 * is listed first and could join a stranger's open network. Clearing the keys
 * and deleting the profile ConnMan was provisioned from drops the network and
 * leaves the radio on; the next boot's wifictl then writes an empty profile. */
bool wifi_forget(const char *ssid)
{
	char saved[WIFI_SSID_MAX];

	if (!cfg_get("wifi.ssid", saved, sizeof saved) || strcmp(saved, ssid))
		return false;
	if (!cfg_set("wifi.ssid", "") || !cfg_set("wifi.key", "")) return false;
#ifdef PLATFORM_RGDS
	nm(NULL, 0, "connection", "delete", "id", ssid, NULL, NULL);   /* NetworkManager's copy */
#else
	unlink(CM_PROFILE);
#endif
	return true;
}

static const char *const svc_key[WIFI_NSVC] = { "ssh.enabled", "samba.enabled" };

bool wifi_svc_on(wifi_svc s)
{
	char v[8];
	return cfg_get(svc_key[s], v, sizeof v) && !strcmp(v, "1");
}

/* The setting, then what ROCKNIX's 099-networkservices would do with it at the
 * next boot, done now. sshd.service only starts while its marker exists. */
bool wifi_svc_set(wifi_svc s, bool on)
{
	char *verb = on ? (char *)"start" : (char *)"stop";
	char *ssh[]   = { (char *)SYSTEMCTL, verb, (char *)"sshd", NULL };
	char *samba[] = { (char *)SYSTEMCTL, verb, (char *)"nmbd", (char *)"smbd", NULL };

	if (!cfg_set(svc_key[s], on ? "1" : "0")) return false;
	switch (s) {
	case WIFI_SSH:
		if (on) {
			FILE *f = fopen(SSHD_MARK, "a");
			if (f) fclose(f);
		} else {
			unlink(SSHD_MARK);
		}
		return run(ssh, NULL, 0) == 0;
	default:
		return run(samba, NULL, 0) == 0;
	}
}

/* ROCKNIX's Syncthing ran the GKD's Syncthing row (plorpos-gkd.42) until
 * plorpOS shipped its own (plorpos-5jh). Its 099-networkservices starts it at
 * boot from this setting, and two would fight over port 8384. */
bool wifi_rocknix_syncthing_handover(void)
{
	char v[8];
	char *stop[] = { (char *)SYSTEMCTL, (char *)"stop", (char *)"syncthing", NULL };

	if (!cfg_get("syncthing.enabled", v, sizeof v) || strcmp(v, "1")) return false;
	cfg_set("syncthing.enabled", "0");
	run(stop, NULL, 0);
	return true;
}

#endif /* PLATFORM_GKD */

#else  /* host build: no radio, and the shelf still has to run. Android's radio
        * is Android's: only the state is asked. */

bool wifi_up(void) { return false; }
void wifi_down(void) { }
int wifi_scan(wifi_net *out, int max) { (void)out; (void)max; return -1; }
int wifi_known(wifi_net *out, int max) { (void)out; (void)max; return 0; }
bool wifi_scan_start(void) { return false; }
int wifi_scan_poll(void) { return -1; }
int wifi_scan_take(wifi_net *out, int max) { (void)out; (void)max; return 0; }
bool wifi_connect(const char *ssid, const char *psk)
{
	(void)ssid; (void)psk; return false;
}
wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';
#if defined(PLATFORM_ANDROID)
	{
		struct ifaddrs *ifa, *p;
		bool up = false;

		if (getifaddrs(&ifa) != 0) return WIFI_OFF;
		for (p = ifa; p && !up; p = p->ifa_next) {
			if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET ||
			    !(p->ifa_flags & IFF_UP) || (p->ifa_flags & IFF_LOOPBACK)) continue;
			/* wlan and eth are a network another machine can reach; a phone's
			 * mobile data still counts as online (net_online). */
			if (strncmp(p->ifa_name, "wlan", 4) && strncmp(p->ifa_name, "eth", 3)) continue;
			up = true;
			if (ip && ip_cap)
				inet_ntop(AF_INET, &((struct sockaddr_in *)p->ifa_addr)->sin_addr, ip, (socklen_t)ip_cap);
		}
		freeifaddrs(ifa);
		/* The network's name needs the location permission, which a launcher
		 * has no business asking for. */
		if (up && ssid && ssid_cap) snprintf(ssid, (size_t)ssid_cap, "connected");
		return up ? WIFI_CONNECTED : WIFI_IDLE;
	}
#endif
	return WIFI_OFF;
}
bool wifi_forget(const char *ssid) { (void)ssid; return false; }

#endif

#if !defined(PLATFORM_GKD) && !((defined(PLATFORM_ROTATE) || defined(PLATFORM_MIYOO) || defined(PLATFORM_OAKMOSS)) && defined(__linux__))
/* no services to switch: WIFI_SVC_ROWS is 0 */
bool wifi_svc_on(wifi_svc s) { (void)s; return false; }
bool wifi_svc_set(wifi_svc s, bool on) { (void)s; (void)on; return false; }
#endif
