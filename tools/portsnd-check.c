/* SPDX-License-Identifier: MIT */
/* Host check of a port's own /dev/snd (src/portsnd.c, plorpos-lxzb.55), with
 * main.c's own look at the cards, volume and port_sound as outgate-check.c has
 * them. A port is taken at its worst: it opens "default" at every step. */
#define main outgate_main
#include "outgate-check.c"
#undef main

#include <sys/types.h>
static int portsnd_node(const char *path, dev_t rdev);
#include "../src/portsnd.c"

static int portsnd_node(const char *path, dev_t rdev)
{
	FILE *f = fopen(path, "wx");

	(void)rdev;
	return f ? fclose(f) : -1;
}

#define musec_playing musec_heard
#include "portsound.inc"

static void look(void)
{
	aout_state s = aout_now();

	g_clk += 8;
	port_sound(&s, child_volume(&s));
}

static bool there(const char *dir)
{
	char c[64], p[64];

	snprintf(c, sizeof c, W "%s/controlC1", dir);
	snprintf(p, sizeof p, W "%s/pcmC1D0p", dir);
	return access(c, F_OK) == 0 && access(p, F_OK) == 0;
}

/* What the port is heard at on the DAC; -1: it is on the codec, or there is no DAC. */
static int heard_in(const char *dir) { return there("dev") && there(dir) ? g_out : -1; }
static int port_heard(void) { return heard_in("port"); }
static int heard_before(void) { return heard_in("dev"); }   /* without a /dev/snd of its own */

static bool conf_has(const char *what)
{
	char b[256] = "";
	FILE *f = fopen(PORTSND_CONF ".default", "r");

	if (f) { b[fread(b, 1, sizeof b - 1, f)] = '\0'; fclose(f); }
	return strstr(b, what) != NULL;
}

/* The kernel: nodes gone, at least 0.1 s, nodes again. No look in between. */
static void pull(void) { unlink(W "dev/pcmC1D0p"); unplug(); }
static void push(void) { plug(); put(W "dev/pcmC1D0p", ""); }
static void swap_dac(void) { pull(); usleep(100000); push(); }

int main(void)
{
	int loud = 0;
	const char *dirs[] = { "proc", "proc/card1", "dev", "bt", "port", "sys", "sys/card0", "sys/card1" };

	mkdir(W, 0755);
	for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
		char p[64];

		snprintf(p, sizeof p, W "%s", dirs[i]);
		mkdir(p, 0755);
	}
	put(W "proc/card1/usbbus", "003/002\n");
	put(W "dev/controlC0", ""); put(W "dev/pcmC0D0p", ""); put(W "dev/timer", "");
	unlink(W "bt_sink"); unlink(W "bt_vol"); unlink(OUTGATE_FILE); link_down(); pull();
	(void)outgate_main;

	push();
	g_refuses = true;
	ck(portsnd_begin() && access(W "port/controlC0", F_OK) == 0 && access(W "port/pcmC0D0p", F_OK) == 0 &&
	   access(W "port/timer", F_OK) == 0, "the codec and the timer are the port's");
	g_clk += 500;
	look();
	ck(heard_before() == 127 && port_heard() == -1 && !conf_has("default"), "a DAC that refuses its level: the codec (before: 127)");
	g_refuses = false;
	g_clk += 2000;
	look();
	ck(port_heard() == 38 && conf_has("pcm.!default \"" DAC "\""), "once it takes it: the DAC, at 38");

	swap_dac();
	ck(heard_before() == 127 && port_heard() == -1 && !conf_has("default"), "pulled and put back with no look between: the codec (before: 127)");
	look();
	ck(port_heard() == 38, "then the DAC at 38");

	pull();
	usleep(50000);
	ck(!there("port") && !conf_has("default"), "pulled: the codec");
	push();
	ck(port_heard() == -1, "mid-port: not before the launcher looked");
	g_clk += 500;
	look();
	ck(port_heard() == 38, "then at 38");

	/* In a suspend nothing runs, the watch neither: gone and back at once. */
	pull(); push();
	g_wakes++;
	look();                            /* before the thaw */
	ck(port_heard() == 38, "another DAC after a sleep: 38 before the thaw");
	usleep(50000);
	ck(port_heard() == 38, "and it stays, the old one's events notwithstanding");
	g_out = 127;
	g_wakes++;
	g_refuses = true;
	look();
	ck(port_heard() == -1, "kept over the sleep and refusing: the codec");
	g_refuses = false;
	g_clk += 2000;
	look();

	unlink(W "dev/pcmC1D0p");
	unlink(W "port/pcmC1D0p");
	put(W "dev/pcmC1D0p", "");
	usleep(50000);
	ck(port_heard() == 38, "a node that comes after the first is the port's too");

	g_heard = true;
	look();
	ck(!there("port") && !conf_has("default"), "Muse has the DAC: the codec");
	g_heard = false;
	look();
	ck(port_heard() == 38, "and it is the port's again");
	portsnd_end();
	ck(!there("port") && access(W "port/controlC0", F_OK) != 0, "after the port: nothing left");

	srandom(55);
	if (!freopen("/dev/null", "w", stderr) || !portsnd_begin()) return 1;
	for (int i = 0; i < 20000; i++) {
		switch (random() % 12) {
		case 0:
			if (random() % 40 == 0) swap_dac();
			break;
		case 1: pull(); break;                     /* the next push: see 2 */
		case 2:
			if (!there("dev")) { if (there("port")) usleep(100000); push(); }
			break;
		case 3: g_wakes++; if (random() % 2) { pull(); push(); } look(); break;
		case 4: g_refuses = !g_refuses; break;
		case 5: g_clk += 700; break;
		case 6: if (g_level < 9) plat_volume_nudge(+1); break;
		default: look(); break;
		}
		if (port_heard() > 57) loud++;
	}
	portsnd_end();
	printf("  (%d loud of 20000)\n", loud);
	ck(loud == 0, "no order of plugs, sleeps and refusals lets the port have a DAC louder than it was set");
	return fails != 0;
}
