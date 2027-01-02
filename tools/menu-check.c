/* SPDX-License-Identifier: MIT */
/* What does a menu contain, for a given state?
 *
 * This check is the point of ADR-0001. A screen's build function takes state
 * and produces rows, touching no renderer and no device, so the answer can be
 * had here rather than by looking at a handheld. Every menu defect this
 * project has had was some form of "nobody noticed the list was wrong", and
 * every one of them needed a device to see.
 *
 * If this file ever needs SDL to link, the decision has failed. Do not add it -
 * reopen ADR-0001 instead.
 */
#include "../src/wifi_menu.h"
#include "../src/sys_menu.h"
#include "../src/cards.h"
#include "../src/game_menu.h"

#include <stdio.h>
#include <stdbool.h>
#include <string.h>

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

static int live_count(const menu_row *r, int n)
{
	int i, k = 0;
	for (i = 0; i < n; i++) if (r[i].live) k++;
	return k;
}

static int rule_at(const menu_row *r, int n)
{
	int i;
	for (i = 0; i < n; i++) if (!r[i].label) return i;
	return -1;
}

/* Every screen must be able to say "nothing here" without offering a row that
 * does nothing when pressed. The radio-off case is the one that used to draw a
 * selectable placeholder. */
static void off_state(void)
{
	wifi_ui w;
	menu_row rows[64];
	const char *heading;
	int n;

	memset(&w, 0, sizeof w);
	w.on = false;
	n = wifi_build(&w, rows, 64, &heading);

	printf("radio off:\n");
	ck(heading && !strcmp(heading, "Wi-Fi"), "the screen names itself (plorpos-eiz)");
	ck(n == WIFI_TOP_ROWS + 2, "switch, rule, note");
	ck(rows[WIFI_ROW_SWITCH].live, "the switch is live");
	ck(!strcmp(rows[WIFI_ROW_SWITCH].label, "Wi-Fi"), "row 0 is the switch");
	ck(!strcmp(rows[WIFI_ROW_SWITCH].value, "off"), "the switch reads off");
	ck(rule_at(rows, n) == WIFI_TOP_ROWS, "the rule separates the footer");
	ck(ROW_IS_NOTE(rows[WIFI_TOP_ROWS + 1]), "the footer is a note");
	ck(!rows[WIFI_TOP_ROWS + 1].live, "the footer is not selectable");
	ck(live_count(rows, n) == 1, "only the switch can be chosen (Cheevos went to Game Settings)");

	/* Network Services, its own screen since plorpos-eiz: what the network
	 * is for, and no switch. */
	w.services = true;
	n = wifi_build(&w, rows, 64, &heading);
	printf("Network Services, radio off:\n");
	ck(heading && !strcmp(heading, "Network Services"), "the screen names itself");
	ck(n == NS_ROWS, "its rows and no footer with no address to show");
	ck(!strcmp(rows[NS_ROW_XFER].label, "Over The Hare"), "Over The Hare is here");
	ck(!strcmp(rows[NS_ROW_XFER].value, "needs Wi-Fi"), "OTH says why it is dead");
	ck(!rows[NS_ROW_XFER].live, "OTH is not selectable offline");
	for (n = 0; n < NS_ROWS; n++) ck(strcmp(rows[n].label, "Wi-Fi") != 0, "no Wi-Fi switch here");
}

/* The state the async scan produces on entry: saved networks up immediately,
 * the footer saying what is happening, nothing claiming a signal it has not
 * measured. */
static void scanning_state(void)
{
	wifi_ui w;
	menu_row rows[64];
	const char *heading;
	int n;

	memset(&w, 0, sizeof w);
	w.on = true;
	w.scanning = true;
	w.scanned = false;
	w.n = 2;
	snprintf(w.nets[0].ssid, sizeof w.nets[0].ssid, "ReinFi");
	w.nets[0].known = true;
	snprintf(w.nets[1].ssid, sizeof w.nets[1].ssid, "Transport");
	w.nets[1].known = true;
	wifi_label(&w);
	n = wifi_build(&w, rows, 64, &heading);

	printf("scanning, two saved networks:\n");
	ck(n == WIFI_TOP_ROWS + 4, "fixed rows, two networks, rule, note");
	ck(live_count(rows, n) == 3, "switch and both networks are choosable");
	ck(!strcmp(rows[WIFI_TOP_ROWS].label, "ReinFi"), "the first saved network is listed");
	ck(!strcmp(rows[WIFI_TOP_ROWS].value, "saved"), "no signal word before the scan lands");
	ck(rule_at(rows, n) == WIFI_TOP_ROWS + 2, "rule after the networks");
	ck(!strcmp(rows[WIFI_TOP_ROWS + 3].label, "Scanning..."), "footer says what is happening");
	ck(ROW_IS_NOTE(rows[WIFI_TOP_ROWS + 3]), "the progress line is a note");
}

/* After results land the footer becomes the key legend, and the legend only
 * offers forget when there is something to forget. */
static void scanned_state(void)
{
	wifi_ui w;
	menu_row rows[64];
	const char *heading;
	int n;

	memset(&w, 0, sizeof w);
	w.on = true;
	w.scanned = true;
	w.n = 1;
	snprintf(w.nets[0].ssid, sizeof w.nets[0].ssid, "Cafe");
	w.nets[0].known = false;
	w.nets[0].secured = true;
	w.nets[0].signal = -55;
	wifi_label(&w);
	n = wifi_build(&w, rows, 64, &heading);

	printf("scan done, one unsaved network:\n");
	ck(n == WIFI_TOP_ROWS + 3, "fixed rows, network, rule, note");
	ck(!strcmp(rows[WIFI_TOP_ROWS].value, "strong"), "-55 dBm reads as strong");
	ck(!strcmp(rows[WIFI_TOP_ROWS + 2].label, "Y: rescan"), "no forget offered with nothing saved");

	w.nets[0].known = true;
	wifi_label(&w);
	n = wifi_build(&w, rows, 64, &heading);
	ck(!strcmp(rows[WIFI_TOP_ROWS + 2].label, "Y: rescan   X: forget"), "forget offered once saved");
	ck(!strcmp(rows[WIFI_TOP_ROWS].value, "strong - saved"), "a saved network in range shows both");
}

/* Connected: Over The Hare opens
 * and the footer says where the device is - the network, then the address
 * another machine types in (plorpos-z0d.1). wifi_label asks the radio, which
 * a build machine does not have, so the connection is stated after it. */
static void connected_state(void)
{
	wifi_ui w;
	menu_row rows[64];
	const char *heading;
	int n;

	memset(&w, 0, sizeof w);
	w.on = true;
	w.scanned = true;
	w.n = 1;
	snprintf(w.nets[0].ssid, sizeof w.nets[0].ssid, "kitchen");
	w.nets[0].known = true;
	w.nets[0].signal = -50;
	wifi_label(&w);
	w.connected = true;
	snprintf(w.conn, sizeof w.conn, "kitchen · 192.168.0.55");
	n = wifi_build(&w, rows, 64, &heading);

	printf("connected:\n");
	ck(n == WIFI_TOP_ROWS + 4, "fixed rows, network, rule, where, legend");
	ck(rule_at(rows, n) == WIFI_TOP_ROWS + 1, "rule after the network");
	ck(!strcmp(rows[WIFI_TOP_ROWS + 2].label, "kitchen · 192.168.0.55"),
	   "the footer names the network and the address");
	ck(ROW_IS_NOTE(rows[WIFI_TOP_ROWS + 2]) && !rows[WIFI_TOP_ROWS + 2].live,
	   "and is a note, not a stop");
	ck(!strcmp(rows[WIFI_TOP_ROWS + 3].label, "Y: rescan   X: forget"), "the legend stays last");

	w.services = true;
	n = wifi_build(&w, rows, 64, &heading);
	printf("Network Services, connected:\n");
	ck(rows[NS_ROW_XFER].live && !rows[NS_ROW_XFER].value, "OTH is live and unqualified");
	ck(n == NS_ROWS + 2 && rule_at(rows, n) == NS_ROWS, "its rows, a rule, where the device is");
	ck(!strcmp(rows[NS_ROWS + 1].label, "kitchen · 192.168.0.55") && !rows[NS_ROWS + 1].live,
	   "the footer names the network and the address");
}

/* The bands are a judgment on a measured number and the boundary is not
 * validated - see BACKLOG. Pinned here so it cannot move by accident. */
static void strength_words(void)
{
	printf("signal words:\n");
	ck(!strcmp(wifi_strength(-40), "strong"), "-40 strong");
	ck(!strcmp(wifi_strength(-60), "strong"), "-60 is the strong boundary");
	ck(!strcmp(wifi_strength(-61), "good"),   "-61 good");
	ck(!strcmp(wifi_strength(-72), "good"),   "-72 is the good boundary");
	ck(!strcmp(wifi_strength(-73), "weak"),   "-73 weak, the measured cliff");
}

/* A build must never write past what it was given. */
static void respects_max(void)
{
	wifi_ui w;
	menu_row rows[4];
	const char *heading;
	int n, i;

	memset(&w, 0, sizeof w);
	w.on = true;
	w.scanned = true;
	w.n = WIFI_MAX_NETS;
	for (i = 0; i < WIFI_MAX_NETS; i++)
		snprintf(w.nets[i].ssid, sizeof w.nets[i].ssid, "net%d", i);
	wifi_label(&w);
	n = wifi_build(&w, rows, 4, &heading);

	printf("a small buffer:\n");
	ck(n <= 4, "never returns more rows than it was offered");
}


/* ---------- the two MENU-button menus ------------------------------------- */

static const char *val(const menu_row *r) { return r->value ? r->value : ""; }

/* A device with no network. Three rows depend on one, and all three have to
 * say so rather than silently doing nothing: Over The Hare, Box Art, and Box
 * Art's counterpart in the system menu. */
static void tortos_menu_offline(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;
	int n;

	memset(&u, 0, sizeof u);
	u.wifi = WIFI_OFF;
	u.cards = "Plain Jane";
	u.gamelist = "Coverflow";
	u.sys_order = "Year";
	u.auto_off = 120;
	n = sys_menu_build(&u, rows, &b, &heading);

	printf("plorpOS menu, radio off:\n");
	ck(n == PM_ROWS, "every row is filled");
	ck(!strcmp(heading, "plorpOS"), "heading");
	ck(!strcmp(rows[PM_WIFI].label, "Wi-Fi"), "Wi-Fi is its own row (plorpos-eiz)");
	ck(!strcmp(val(&rows[PM_WIFI]), "off"), "and reads the radio: off");
	ck(!strcmp(rows[PM_NET].label, "Network Services") && rows[PM_NET].live && !rows[PM_NET].value,
	   "Network Services opens, with no value");
	ck(PM_STATS == 0 && PM_WIFI == 1 && PM_NET < PM_SYSTEM && PM_SYSTEM < PM_UI && PM_UI < PM_GAME &&
	   PM_GAME < PM_CONTROLS && PM_CONTROLS < PM_ABOUT,
	   "Play Time, Wi-Fi, (Bluetooth), Network Services, System, UI, Game, Controls, About");
	{
		int k;
		for (k = 0; k < n; k++) ck(strcmp(rows[k].label, "Audio Output") != 0, "Audio Output is in System Settings");
	}
	ck(!strcmp(rows[PM_SYSTEM].label, "System Settings") && rows[PM_SYSTEM].live
	   && !rows[PM_SYSTEM].value, "System Settings opens, with no value");
	ck(!strcmp(rows[PM_UI].label, "UI Settings") && rows[PM_UI].live
	   && !rows[PM_UI].value, "UI Settings opens, with no value");
	ck(!strcmp(rows[PM_GAME].label, "Game Settings") && rows[PM_GAME].live
	   && !rows[PM_GAME].value, "Game Settings opens, with no value");
	ck(!strcmp(rows[PM_ABOUT].label, "About"), "About is only About");
	n = sys_menu_scraping_build(&u, rows, &heading);
	ck(n == SC_ROWS && !strcmp(heading, "Scraping"), "Scraping submenu");
	ck(!strcmp(rows[SC_BOXART].label, "Scrape Systems"), "Box Art is Scrape Systems (plorpos-bn9.2)");
	ck(!strcmp(val(&rows[SC_BOXART]), "needs Wi-Fi"), "Scrape Systems says why");
	ck(!rows[SC_BOXART].live, "Scrape Systems is not selectable offline");
	ck(rows[SC_IMPORT].live, "Import is selectable offline");
	{
		static const char *const names[] = { "Game Boy", "SNES" };
		bool on[2] = { true, false };

		n = sys_menu_scrape_pick_build(names, on, 2, rows, &heading);
		ck(n == SP_FIRST + 2 + 2 && !strcmp(heading, "Scrape Systems"), "Scrape Systems: All, two systems, rule, note");
		ck(!strcmp(rows[SP_ALL].label, "All") && !strcmp(val(&rows[SP_ALL]), "off"),
		   "All reads off while one is unchecked");
		ck(!strcmp(rows[SP_FIRST].label, "Game Boy") && !strcmp(val(&rows[SP_FIRST]), "on")
		   && !strcmp(val(&rows[SP_FIRST + 1]), "off"), "each system shows its check");
		ck(ROW_IS_NOTE(rows[n - 1]), "a note says what START does");
		on[1] = true;
		sys_menu_scrape_pick_build(names, on, 2, rows, &heading);
		ck(!strcmp(val(&rows[SP_ALL]), "on"), "All reads on when every system is checked");
		n = sys_menu_scrape_pick_build(names, on, 0, rows, &heading);
		ck(!rows[SP_ALL].live && !rows[SP_FIRST].live, "no systems: nothing to check");
	}
	n = sys_menu_system_build(&u, rows, &b, &heading);
	ck(n == ST_ROWS && !strcmp(heading, "System Settings"), "System Settings submenu");
	ck(!strcmp(rows[ST_CLOCK].label, "Date & Time") && rows[ST_CLOCK].live, "Date & Time leads");
	ck(ST_AUDIO == ST_CLOCK + 1 && !strcmp(rows[ST_AUDIO].label, "Audio Output"),
	   "Audio Output follows it (plorpos-eiz)");
	ck(!strcmp(rows[ST_AUTO_OFF].label, "Auto Off"), "then Auto Off");
	ck(!strcmp(val(&rows[ST_SLEEP]), "2m"), "120s reads as 2m");
	for (int k = 0; k < n; k++)
		ck(strcmp(rows[k].label, "Battery Percentage") != 0,
		   "no Battery Percentage: it is UI Settings' now (plorpos-bn9.11)");
	ck(!strcmp(val(&rows[ST_MUTESW]), "mute"), "Mute Switch defaults to mute");
	/* Volume Limiter (plorpos-bn9.9): a door under Audio Output, three limits
	 * on a Brick, each its own percentage. */
	ck(ST_VOLLIM == ST_AUDIO + 1 && !strcmp(rows[ST_VOLLIM].label, "Volume Limiter")
	   && rows[ST_VOLLIM].live && !rows[ST_VOLLIM].value, "Volume Limiter is a door under Audio Output");
	/* Shortcuts (plorpos-b94k.64): one door after the sleep rows, before the
	 * side switch, and the four buttons behind it. */
	ck(ST_SHORTCUTS > ST_SLEEP && ST_SHORTCUTS < ST_MUTESW && !strcmp(rows[ST_SHORTCUTS].label, "Shortcuts")
	   && rows[ST_SHORTCUTS].live && !rows[ST_SHORTCUTS].value, "Shortcuts is a door under the sleep rows");
	memcpy(u.sc, SC_DEFAULT, sizeof u.sc);
	n = sys_menu_shortcuts_build(&u, rows, &heading);
	ck(n == SH_ROWS && !strcmp(heading, "Shortcuts"), "Shortcuts: its rows");
	ck(!strcmp(rows[0].label, "Start") && !strcmp(val(&rows[0]), "Off"), "Start, Off");
	ck(!strcmp(rows[1].label, "Menu Press") && !strcmp(val(&rows[1]), "Menu"), "Menu Press, Menu");
	ck(!strcmp(rows[2].label, "Menu Hold") && !strcmp(val(&rows[2]), "Switcher"), "Menu Hold, Switcher");
	ck(!strcmp(rows[3].label, "Select") && !strcmp(val(&rows[3]), "Muse+"), "Select, Muse+");
	n = sys_menu_system_build(&u, rows, &b, &heading);
	/* Swap A and B in Menus (plorpos-ip8t) under that, off until set. */
	ck(ST_ABSWAP == ST_SHORTCUTS + 1 && !strcmp(rows[ST_ABSWAP].label, "Swap A and B in Menus")
	   && !strcmp(val(&rows[ST_ABSWAP]), "off"), "Swap A and B in Menus follows, off");
	u.ab_swap = true;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_ABSWAP]), "on"), "and on when set");
	u.ab_swap = false;
	ck(ST_KEYBOARD == ST_ABSWAP + 1 && !strcmp(rows[ST_KEYBOARD].label, "Keyboard Layout")
	   && !strcmp(val(&rows[ST_KEYBOARD]), "QWERTY"), "Keyboard Layout after it, QWERTY");
	u.kb_abc = true;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_KEYBOARD]), "ABC"), "and ABC when set");
	u.kb_abc = false;
	u.vlim[AOUT_BT] = 100; u.vlim[AOUT_USB] = 40; u.vlim[AOUT_WIRED] = 10;
	n = sys_menu_vollimit_build(&u, rows, &b, &heading);
	ck(n == 3 && !strcmp(heading, "Volume Limiter"), "Volume Limiter: three outputs on the Brick");
	ck(!strcmp(rows[VL_BT].label, "Bluetooth Limit") && !strcmp(val(&rows[VL_BT]), "100%"),
	   "Bluetooth Limit reads 100%");
	ck(!strcmp(rows[VL_DAC].label, "DAC Limit") && !strcmp(val(&rows[VL_DAC]), "40%"),
	   "DAC Limit reads its own");
	ck(!strcmp(rows[VL_WIRED].label, "3.5mm Limit") && !strcmp(val(&rows[VL_WIRED]), "10%"),
	   "3.5mm Limit reads its own");
	n = sys_menu_ui_build(&u, rows, &heading);
	ck(n == US_ROWS && !strcmp(heading, "UI Settings"), "UI Settings submenu");
	ck(!strcmp(val(&rows[US_THEME]), "Plain Jane"), "the card set names itself");
	ck(!strcmp(val(&rows[US_DIR]), "Coverflow"), "and so does the gamelist layout");
	ck(rows[US_DIR].live, "Gamelist Layout is reachable offline too");
	ck(US_BATTPCT == US_FONTS + 1 && !strcmp(rows[US_BATTPCT].label, "Battery Percentage")
	   && !strcmp(val(&rows[US_BATTPCT]), "off") && rows[US_BATTPCT].live,
	   "Battery Percentage after Fonts, off to begin with (plorpos-bn9.11)");
	ck(rows[US_THEME].live, "UI Theme is reachable offline, being a look and not a service");
	ck(US_TILES == US_ROWS - 1 && !strcmp(rows[US_TILES].label, "Visible Tiles")
	   && !rows[US_TILES].value && rows[US_TILES].live,
	   "Visible Tiles, a door, last - Ports Tile is gone (plorpos-bn9.10)");
	for (int k = 0; k < n; k++)
		ck(strcmp(rows[k].label, "Ports Tile") != 0, "no Ports Tile row");
	{
		const char *tn[] = { "Ports", "Muse+", "Game Boy" };
		bool ton[] = { false, true, true };

		n = sys_menu_tiles_build(tn, ton, 3, rows, &heading);
		ck(n == 3 && !strcmp(heading, "Visible Tiles"), "Visible Tiles: a row a shelf");
		ck(!strcmp(rows[0].label, "Ports") && !strcmp(val(&rows[0]), "off") && rows[0].live,
		   "a hidden one reads off, as Scrape Systems' rows");
		ck(!strcmp(val(&rows[1]), "on") && !strcmp(val(&rows[2]), "on"), "a shown one reads on");
	}
	n = sys_menu_ui_build(&u, rows, &heading);
	ck(!strcmp(rows[US_ORDER].label, "System Order") && !strcmp(val(&rows[US_ORDER]), "Year")
	   && rows[US_ORDER].live, "System Order reads Year, offline too");
	ck(!strcmp(rows[US_FONTS].label, "Fonts") && !rows[US_FONTS].value && rows[US_FONTS].live,
	   "Fonts is a door after System Order (plorpos-bn9.6)");
	u.head_font = "Fredoka"; u.font = "Quicksand";
	u.head_size = 90; u.body_size = 150;
	n = sys_menu_fonts_build(&u, rows, &b, &heading);
	ck(n == UF_ROWS && !strcmp(heading, "Fonts"), "Fonts submenu");
	ck(!strcmp(rows[UF_HEADFONT].label, "Header Font") && !strcmp(val(&rows[UF_HEADFONT]), "Fredoka")
	   && !strcmp(rows[UF_HEADSIZE].label, "Header Size") && !strcmp(val(&rows[UF_HEADSIZE]), "90%")
	   && !strcmp(rows[UF_FONT].label, "Body Font") && !strcmp(val(&rows[UF_FONT]), "Quicksand")
	   && !strcmp(rows[UF_BODYSIZE].label, "Body Size") && !strcmp(val(&rows[UF_BODYSIZE]), "150%"),
	   "each face, then its size in percent");
	n = sys_menu_build(&u, rows, &b, &heading);
	/* Live since 2026-09-06, when the pairing screen landed. The row used to
	 * be dead and read "not yet", which was true of the screen and false of
	 * the feature - game audio had been going to a headset for three days. */
	ck(rows[PM_BT].live, "Bluetooth is reachable now that pairing exists");
	/* Always reachable, even with no radio and no cable: it is the row you go
	 * to in order to say "not Bluetooth", so it must not vanish with the thing
	 * it refuses. */
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(rows[ST_AUDIO].label, "Audio Output") && rows[ST_AUDIO].live, "Audio Output is reachable offline");
	ck(!strcmp(val(&rows[ST_AUDIO]), "auto (speaker)"),
	   "and Auto names where it landed rather than only saying Auto");
}

/* The row has to say a PLACE. "Auto" alone makes the player guess which of
 * three they are about to hear. */
static void audio_row(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;

	memset(&u, 0, sizeof u);
	printf("the Audio Output row:\n");

	u.audio_policy = AOUT_AUTO;
	u.audio_dest = AOUT_WIRED;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_AUDIO]), "auto (wired)"), "auto, on a cable");

	u.audio_dest = AOUT_BT;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_AUDIO]), "auto (bluetooth)"), "auto, on a headset");

	u.audio_dest = AOUT_USB;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_AUDIO]), "auto (USB DAC)"), "auto, on a USB DAC");

	/* Pinned says the place with no "auto", because there is no rule left to
	 * describe - it is just where the sound is. */
	u.audio_policy = AOUT_SPEAKER;
	u.audio_dest = AOUT_SPK;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_AUDIO]), "speaker"), "pinned reads as the place");

	/* Pinned to Speaker with a cable in is still the cable: the pin refuses
	 * Bluetooth, never the jack. */
	u.audio_dest = AOUT_WIRED;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_AUDIO]), "wired"),
	   "and a cable still shows through the Speaker pin");
}

/* Connected and signed in. The Wi-Fi row shows the network's NAME - a settings
 * row says what the setting is, and the address lives on the About page. */
static void tortos_menu_online(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;
	int n;

	memset(&u, 0, sizeof u);
	u.wifi = WIFI_CONNECTED;
	u.ssid = "kitchen";
	u.auto_off = 0;
	n = sys_menu_build(&u, rows, &b, &heading);

	ck(n == PM_ROWS, "row count does not depend on the network");
	printf("plorpOS menu, connected:\n");
	ck(!strcmp(val(&rows[PM_WIFI]), "kitchen"), "Wi-Fi shows the network name");
	sys_menu_scraping_build(&u, rows, &heading);
	ck(rows[SC_BOXART].live, "Box Art is live");
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_SLEEP]), "never"), "0s reads as never");
	ck(!strcmp(val(&rows[ST_AUTO_OFF]), "never"), "Auto Off unset reads as never");
	u.mute_lock = true;
	sys_menu_system_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[ST_MUTESW]), "muse button lock"), "Mute Switch reads muse button lock");
	u.batt_pct = true;
	sys_menu_ui_build(&u, rows, &heading);
	ck(!strcmp(val(&rows[US_BATTPCT]), "on"), "Battery Percentage reads on");

	/* THE SCREENSCRAPER ROW HAS THREE STATES, one more than the Cheevos row
	 * beside it: the developer key comes from the environment at build time,
	 * so a build can exist that cannot sign anyone in at all. That state is
	 * the one worth pinning - a row that opens a keyboard and then refuses
	 * whatever is typed would look like a rejected password. */
	printf("the ScreenScraper account row:\n");
	ck(!u.ss_have, "the fixture above has no key");
	sys_menu_scraping_build(&u, rows, &heading);
	ck(!strcmp(val(&rows[SC_SS]), "not in this build"), "and the row says so");
	ck(!rows[SC_SS].live, "and does not open");

	u.ss_have = true;
	sys_menu_scraping_build(&u, rows, &heading);
	ck(!strcmp(val(&rows[SC_SS]), "sign in"), "a key with no account invites one");
	ck(rows[SC_SS].live, "and opens");

	u.ss_in = true;
	u.ss_name = "someone";
	n = sys_menu_scraping_build(&u, rows, &heading);
	ck(!strcmp(val(&rows[SC_SS]), "someone"), "an account shows its name");
	ck(rows[SC_SS].live, "and stays open, to change it");
	ck(n == SC_ROWS, "and none of that changes the row count");
	n = sys_menu_build(&u, rows, &b, &heading);

	/* Controls needs nothing of the device - no network, no account, no
	 * card - so it is live in every state this menu can be in, and it sits
	 * with About at the end where the rows you only read live. */
	printf("the Controls row:\n");
	ck(!strcmp(rows[PM_CONTROLS].label, "Controls"), "it is there");
	ck(rows[PM_CONTROLS].live, "and live with the radio down and nobody signed in");
	ck(!rows[PM_CONTROLS].value, "and says nothing in the value column");
	ck(PM_CONTROLS == PM_ABOUT - 1, "and sits just above About");
}

/* Connecting and idle are not the same as off, and the row must not flatten
 * them: "not connected" and "connecting" answer different questions. */
static void wifi_row_wording(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;

	memset(&u, 0, sizeof u);
	printf("the Wi-Fi row's three off states:\n");

	u.wifi = WIFI_CONNECTING;
	sys_menu_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[PM_WIFI]), "connecting"), "connecting");

	u.wifi = WIFI_IDLE;
	sys_menu_build(&u, rows, &b, &heading);
	ck(!strcmp(val(&rows[PM_WIFI]), "not connected"), "up but unassociated");

	/* Connected with no name yet: better to say nothing useful than to print
	 * an empty value where a network name belongs. */
	u.wifi = WIFI_CONNECTED;
	u.ssid = "";
	sys_menu_build(&u, rows, &b, &heading);
	ck(val(&rows[PM_WIFI])[0] != 0, "connected with no SSID still says something");
}

/* The system menu. Games and Core carry real values, so a wrong count here is
 * a row lying about the machine it describes. */
static void system_menu(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;
	int n;

	memset(&u, 0, sizeof u);
	u.games = true;
	u.wifi = WIFI_CONNECTED;
	u.sys_name = "Game Boy";
	u.sys_core = "gambatte";
	u.game_count = 412;
	u.dmode = "Sharp";
	u.shader = "Scanlines"; u.shader_live = true;
	u.overrides = true;
	n = sys_menu_build(&u, rows, &b, &heading);

	/* plorpos-bn9.3: system options only, the shelf's defaults and every
	 * game's own a level down. */
	printf("system menu:\n");
	ck(n == SM_ROWS, "Sort By, Defaults, Layout, Reset Overrides, Scrape Shelf, Rescan Folder");
	ck(!strcmp(rows[SM_SORT].label, "Sort By"), "Sort By leads");
	ck(!strcmp(rows[SM_DEFAULTS].label, "Game Boy Defaults") && rows[SM_DEFAULTS].live,
	   "the defaults row is named for the shelf");
	ck(!strcmp(rows[SM_RESET].label, "Reset Overrides") && rows[SM_RESET].live,
	   "Reset Overrides under it, and live");
	ck(SM_LAYOUT == SM_RESET - 1 && !strcmp(rows[SM_LAYOUT].label, "Layout") && rows[SM_LAYOUT].live &&
	   !strcmp(rows[SM_LAYOUT].value, "Default"),
	   "Layout directly above Reset Overrides, Default until chosen (plorpos-b94k.65)");
	ck(!strcmp(rows[SM_BOXART].label, "Scrape Shelf") && rows[SM_BOXART].live,
	   "Scrape Shelf is live on a network");
	ck(!strcmp(rows[SM_RESCAN].label, "Rescan Folder") && rows[SM_RESCAN].live, "Rescan last");
	for (int r = 0; r < n; r++) {
		ck(strcmp(rows[r].label, "Core") && strcmp(rows[r].label, "Default Display Mode"),
		   "no Core or Default rows at the top level");
		ck(strcmp(rows[r].label, "Games") != 0, "no Games count row: the shelf shows it (plorpos-9jo)");
	}
	ck(!strcmp(heading, "Game Boy"), "heading is the system, not TortOS");
	u.overrides = false;
	ck(sys_menu_build(&u, rows, &b, &heading) == SM_ROWS - 1 &&
	   !strcmp(rows[sm_index(false, SM_BOXART)].label, "Scrape Shelf") &&
	   !strcmp(rows[sm_index(false, SM_RESCAN)].label, "Rescan Folder") &&
	   sm_row_at(false, SM_RESET) == SM_BOXART &&
	   !strcmp(rows[sm_index(false, SM_LAYOUT)].label, "Layout") &&
	   sm_row_at(false, SM_LAYOUT) == SM_LAYOUT,
	   "a shelf diatom does not play (Ports) has no Reset row");
	u.governor = "performance";
	ck(sys_menu_build(&u, rows, &b, &heading) == SM_ROWS && !strcmp(rows[SM_RESET].label, "Reset Overrides"),
	   "unless the launcher sets the governor: Reset for its games' governors (plorpos-6u0z.5)");
	{
		sr_row ids[SR_MENU_ROWS];
		int cnt[SR_ROWS] = { 0 };

		cnt[SR_GOVERNOR] = 1;
		u.shader_live = true;
		int rn = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(rn == 2 && ids[0] == SR_ALL && ids[1] == SR_GOVERNOR && rows[1].live,
		   "Ports' Reset Overrides: Reset All and Governor only");
	}
	{
		sd_row ids[SD_ROWS];
		int dn;

		u.ports = true;
		dn = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		{
			sys_ui gba = { .sys_name = "Game Boy Advance", .dmode = "Aspect", .bezel = "Off" };
			menu_row br[SD_ROWS]; sd_row bi[SD_ROWS];
			int bn = sys_menu_defaults_build(&gba, br, bi, &b, &heading);

			ck(bn == 4 && bi[1] == SD_DISPLAY && bi[2] == SD_BEZEL && bi[3] == SD_SHADER &&
			   br[2].live && !strcmp(br[2].label, "Bezel") && !strcmp(br[2].value, "Off"),
			   "GBA Defaults: Bezel between Display Mode and Shader (plorpos-nxyf)");
			gba.bezel = NULL;
			bn = sys_menu_defaults_build(&gba, br, bi, &b, &heading);
			ck(bn == 3 && bi[2] == SD_SHADER, "nothing to choose: no Bezel row");
		}
		ck(dn == 2 && ids[0] == SD_CORE && ids[1] == SD_GOVERNOR,
		   "Ports Defaults: Core and Governor - no Display Mode or Shader, which never reach a port");
		u.governor = NULL;
		dn = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(dn == 1 && ids[0] == SD_CORE, "and Core alone where no governor is set");
		u.ports = false;
	}
	u.governor = NULL;
	u.overrides = true;

	/* The same menu with the radio down. Only Scrape Shelf changes. */
	u.wifi = WIFI_OFF;
	sys_menu_build(&u, rows, &b, &heading);
	ck(!rows[SM_BOXART].live, "Scrape Shelf dies with the radio");
	ck(!strcmp(val(&rows[SM_BOXART]), "needs Wi-Fi"), "and says why");
	ck(rows[SM_RESCAN].live, "Rescan does not need a network");
	u.wifi = WIFI_CONNECTED;

	/* <Shelf> Defaults. */
	{
		sd_row ids[SD_ROWS];

		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		printf("shelf defaults:\n");
		ck(!strcmp(heading, "Game Boy Defaults"), "headed with the shelf's name");
		ck(n == 4 && ids[0] == SD_CORE && ids[1] == SD_DISPLAY && ids[2] == SD_SHADER &&
		   ids[3] == SD_HOTKEYS,
		   "Core, Display Mode, Shader, Hotkeys (Turbo inside it); no Palette or DS Display");
		ck(!strcmp(val(&rows[0]), "gambatte") && !rows[0].live, "one core: a fact, greyed");
		ck(!strcmp(rows[1].label, "Display Mode") && !strcmp(val(&rows[1]), "Sharp"),
		   "display mode is passed through");
		ck(!strcmp(rows[2].label, "Shader") && !strcmp(val(&rows[2]), "Scanlines") && rows[2].live,
		   "and carries the system's shader");
		u.engine = "PokeDaisy"; u.palette = "Auto";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(rows[0].live && !strcmp(val(&rows[0]), "PokeDaisy"), "two cores: the default, live");
		ck(n == 5 && ids[4] == SD_PALETTE && !strcmp(val(&rows[4]), "Auto"),
		   "a Game Boy shelf's Palette, under Hotkeys");
		u.color = "Off";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 6 && ids[4] == SD_PALETTE && ids[5] == SD_COLOR && !strcmp(rows[5].label, "Color Correction") &&
		   !strcmp(val(&rows[5]), "Off") && rows[5].live, "Color Correction, its own row under Palette (plorpos-imbk)");
		u.palette = NULL; u.color = "On";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 5 && ids[4] == SD_COLOR && !strcmp(val(&rows[4]), "On"), "without Palette on the Game Boy Advance shelf");
		u.palette = "Auto"; u.blend = "Off";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 7 && ids[6] == SD_BLEND && !strcmp(rows[6].label, "Frame Blending") && !strcmp(val(&rows[6]), "Off") &&
		   rows[6].live, "Frame Blending under Color Correction (plorpos-ptoa)");
		u.palette = NULL; u.blend = NULL;
		u.engine = NULL; u.color = NULL;
		u.overrides = false;
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 3, "no Hotkeys or Turbo where diatom does not play");
		u.overrides = true;
		u.shader = NULL; u.shader_live = false;
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(!strcmp(val(&rows[2]), "None") && !rows[2].live,
		   "Shader reads None and is not a stop when it cannot apply");
		u.shader = "Scanlines"; u.shader_live = true;

		/* The DS (plorpos-6ei.13): its layouts are Layout, and Display - Aspect
		 * or Stretch - sits under it where the panel is not 4:3. */
		u.nds = true; u.fill = "Stretch"; u.dmode = "Top Overlay";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 5 && ids[2] == SD_FILL && !strcmp(rows[1].label, "Layout")
#if !defined(PLATFORM_RGDS)
		   && !strcmp(val(&rows[1]), "Top Overlay") && !strcmp(rows[2].label, "Display")
		   && !strcmp(val(&rows[2]), "Stretch") && rows[2].live
#endif
		   , "DS: Layout, then Display");
		u.fill = NULL;
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 4 && ids[2] == SD_SHADER, "DS on a 4:3 panel: no Display row");
		u.nds = false; u.dmode = "Sharp";

		/* Governor (plorpos-6u0z): under Shader, above Hotkeys, where the
		 * launcher sets one; the value is the kernel's name. */
		u.governor = "ondemand";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 5 && ids[2] == SD_SHADER && ids[3] == SD_GOVERNOR && ids[4] == SD_HOTKEYS &&
		   !strcmp(rows[3].label, "Governor") && !strcmp(val(&rows[3]), "ondemand") && rows[3].live,
		   "Governor between Shader and Hotkeys");
		u.governor = NULL;

		/* A system's core settings (plorpos-0spp.27, .18, .27 follow-up): directly under Display Mode, Resolution
		 * then Edge Coverage, and no "(next launch)" - nothing is running when they are edited. */
		u.res = "Native"; u.edge = "Off"; u.edge_label = "Edge Coverage";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 6 && ids[1] == SD_DISPLAY && ids[2] == SD_RES && ids[3] == SD_EDGE && ids[4] == SD_SHADER &&
		   rows[2].live && !strcmp(rows[2].label, "Resolution") && !strcmp(val(&rows[2]), "Native") &&
		   rows[3].live && !strcmp(rows[3].label, "Edge Coverage") && !strcmp(val(&rows[3]), "Off"),
		   "a Nintendo 64 shelf's Resolution and Edge Coverage sit under Display Mode");
		u.edge = NULL; u.res = "640x480";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 5 && ids[2] == SD_RES && ids[3] == SD_SHADER, "a Dreamcast shelf has Resolution alone");
		u.skip = "Off";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 6 && ids[2] == SD_RES && ids[3] == SD_SKIP && ids[4] == SD_SHADER && !strcmp(rows[3].label, "Frame Skip") &&
		   !strcmp(val(&rows[3]), "Off") && rows[3].live, "a PSP shelf has Frame Skip under Resolution (plorpos-5usn)");
		u.edge = "Auto"; u.edge_label = "30 FPS Limit";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 7 && ids[2] == SD_RES && ids[3] == SD_EDGE && ids[4] == SD_SKIP && !strcmp(rows[3].label, "30 FPS Limit") &&
		   !strcmp(val(&rows[3]), "Auto") && rows[3].live, "and 30 FPS Limit between the two (plorpos-0spp.77)");
		u.skip = u.edge = NULL;
		u.nds = true; u.fill = "Stretch"; u.res = "Native";
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(ids[1] == SD_DISPLAY && ids[2] == SD_RES && ids[3] == SD_FILL, "PS1 on the RG DS: Resolution directly under Layout");
		u.nds = false; u.fill = NULL;
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		for (int i = 0; i < n; i++) ck(!strstr(rows[i].label, "next launch"), "no row says (next launch)");
		u.res = NULL;
		n = sys_menu_defaults_build(&u, rows, ids, &b, &heading);
		ck(n == 4 && ids[2] == SD_SHADER, "no Resolution row on a shelf whose core has none");
		{
			sr_row rids[SR_MENU_ROWS];
			int cnt[SR_ROWS] = { 0 };

			cnt[SR_RES] = 2;
			n = sys_menu_reset_build(&u, cnt, rows, rids, &b, &heading);
			ck(rids[n - 1] == SR_RES && !strcmp(rows[n - 1].label, "Resolution") && !strcmp(val(&rows[n - 1]), "2"),
			   "Reset Overrides lists a game's own Resolution/Edge Coverage while any is left");
		}
	}

	/* The core settings: what a database row says, and the step to the next. */
	{
		const core_setting *dc = core_setting_for("DC", 0), *n64 = core_setting_for("N64", 1), *psp = core_setting_for("PSP", 0),
		                   *skip = core_setting_skip("PSP"), *lim = core_setting_other("PSP"), *lang = core_setting_other("DC");

		printf("core settings:\n");
		ck(dc && n64 && psp && !core_setting_for("PS", 0) && !core_setting_for(NULL, 0) && !core_setting_for("DC", 2) &&
		   core_setting_for("N64", 0) && !core_setting_for("N64", 2), "Dreamcast and N64 have two; nothing else");
		ck(lang && lang == core_setting_for("DC", 1) && !lang->res && !strcmp(lang->label, "Language") &&
		   !strcmp(lang->key, "coreopt.DC.reicast_language") && lang->n == 6 && !strcmp(core_setting_name(lang, NULL), "English") &&
		   !strcmp(core_setting_step(lang, NULL, 1), "Japanese") && !strcmp(core_setting_step(lang, NULL, -1), "Italian") &&
		   !strcmp(core_setting_step(lang, "Italian", 1), "English") && core_setting_index(lang, "Default") == -1,
		   "Dreamcast's Language: six, English unless picked, no Default (plorpos-8454)");
		ck(skip && skip == core_setting_for("PSP", 2) && !core_setting_for("PSP", 3) && !skip->res && !core_setting_skip("N64") &&
		   !core_setting_skip("DC") && !core_setting_skip("PS") && !core_setting_skip(NULL), "PSP: Resolution, 30 FPS Limit and Frame Skip, which no other system has");
		ck(lim && lim == core_setting_for("PSP", 1) && !strcmp(lim->label, "30 FPS Limit") && !strcmp(core_setting_name(lim, NULL), "Auto") &&
		   !strcmp(core_setting_step(lim, NULL, 1), "enabled") && !strcmp(core_setting_step(lim, "enabled", 1), "disabled") &&
		   !strcmp(core_setting_step(lim, "disabled", 1), "auto"), "30 FPS Limit: Auto, On, Off");
		ck(!strcmp(core_setting_name(skip, NULL), "Off") && !strcmp(core_setting_step(skip, NULL, 1), "1") &&
		   !strcmp(core_setting_step(skip, "1", 1), "2") && !strcmp(core_setting_step(skip, "2", 1), "disabled") &&
		   !strcmp(core_setting_step(skip, NULL, -1), "2"), "Frame Skip: Off, 1, 2");
		ck(!strcmp(core_setting_name(psp, NULL), "480x272") && !strcmp(core_setting_step(psp, NULL, 1), "960x544") &&
		   !strcmp(core_setting_step(psp, NULL, -1), "360x204") && !strcmp(core_setting_step(psp, "360x204", -1), "1440x816"),
		   "PSP: 1x unless picked; 0.75x below it, 2x and 3x above");
		ck(!strcmp(core_setting_name(dc, NULL), "640x480"), "no row: the core's own 640x480");
		ck(!strcmp(core_setting_name(dc, "320x240"), "320x240"), "a row says its own");
		ck(!strcmp(core_setting_step(dc, NULL, 1), "960x720") && !strcmp(core_setting_step(dc, "960x720", 1), "320x240") &&
		   !strcmp(core_setting_step(dc, "320x240", -1), "960x720"), "Resolution steps and wraps");
		ck(!strcmp(core_setting_step(dc, "1280x960", 1), "960x720"), "and from a value the list lacks, steps from the default");
		ck(!strcmp(core_setting_name(n64, NULL), "Off") && !strcmp(core_setting_name(n64, "enabled"), "On"),
		   "Edge Coverage: Off, On");
		ck(!strcmp(core_setting_step(n64, NULL, 1), "enabled") && !strcmp(core_setting_step(n64, "enabled", 1), "disabled"),
		   "and turns over");
		ck(!strcmp(core_setting_name(n64, "auto"), "auto"), "an Auto set by hand still reads as itself");
		ck(core_setting_res("N64") == core_setting_for("N64", 0) && core_setting_res("N64")->res &&
		   core_setting_other("N64") == n64 && !n64->res && !core_setting_other("PS") &&
		   core_setting_res("DC") == dc && core_setting_res("PSP") == psp && !core_setting_res("NES") &&
		   !core_setting_res(NULL), "Resolution on N64/DC/PSP; Edge Coverage is N64's other one");
		ck(!strcmp(core_setting_res("N64")->label, "Resolution") && !strcmp(n64->label, "Edge Coverage"),
		   "labels carry no (next launch)");
	}

	/* A game's own value, and the order a launch applies them (plorpos-0spp.27 follow-up). */
	{
		const core_setting *dc = core_setting_res("DC"), *n64r = core_setting_res("N64"), *n64e = core_setting_other("N64");
		char o[96] = "keep";
		/* What the core ends up with: the launch sends the shelf's rows (or the built-in value when there are none),
		 * then the game's own - the last SETOPT/--core-option for a key wins. */
		struct { char key[40]; char val[24]; } cur = { "", "" };
		const char *game[] = { NULL, "320x240", "1280x960" };
		const char *shelf[] = { NULL, "960x720" };
		const char *want[3][2] = { { "640x480", "960x720" }, { "320x240", "320x240" }, { "640x480", "960x720" } };

		printf("game resolution precedence:\n");
		for (int g = 0; g < 3; g++)
			for (int sh = 0; sh < 2; sh++) {
				const char *eq;

				snprintf(cur.val, sizeof cur.val, "%s", dc->dflt);             /* built-in */
				if (shelf[sh]) snprintf(cur.val, sizeof cur.val, "%s", shelf[sh]);   /* shelf default */
				if (core_setting_game_opt(dc, game[g], o, sizeof o) && (eq = strchr(o, '=')))
					snprintf(cur.val, sizeof cur.val, "%s", eq + 1);              /* per-game */
				ck(!strcmp(cur.val, want[g][sh]), "game beats shelf default beats built-in; a value off the list is ignored");
			}
		ck(core_setting_game_opt(dc, "320x240", o, sizeof o) && !strcmp(o, "reicast_internal_resolution=320x240"),
		   "Dreamcast: the core's own option name and value");
		ck(core_setting_game_opt(n64r, "2", o, sizeof o) && !strcmp(o, "arq_n64_resolution=2"), "N64 Resolution: a global-tag key");
		ck(!strcmp(core_setting_name(n64r, NULL), "Native") && !core_setting_game_opt(n64r, "0.75", o, sizeof o) &&
		   !strcmp(core_setting_step(n64r, "1", -1), "3"), "Native unless picked, and nothing below it");
		ck(core_setting_game_opt(n64e, "enabled", o, sizeof o) && !strcmp(o, "arq_n64_gl_coverage=enabled"), "N64 Edge Coverage");
		strcpy(o, "keep");
		ck(!core_setting_game_opt(dc, NULL, o, sizeof o) && !core_setting_game_opt(dc, "", o, sizeof o) &&
		   !core_setting_game_opt(n64e, "2", o, sizeof o) && !strcmp(o, "keep"), "no row, empty or foreign value: nothing sent");
		{
			const core_setting *sk = core_setting_skip("PSP");

			ck(!core_setting_skip_opt(sk, NULL, NULL, o, sizeof o) && !core_setting_skip_opt(sk, "disabled", NULL, o, sizeof o) &&
			   !core_setting_skip_opt(sk, "disabled", "disabled", o, sizeof o) && !core_setting_skip_opt(sk, "3", NULL, o, sizeof o) &&
			   !strcmp(o, "keep"), "Frame Skip Off: nothing sent");
			ck(core_setting_skip_opt(sk, "2", "1", o, sizeof o) && !strcmp(o, "ppsspp_frameskip=2"), "a game's own beats the shelf's");
			ck(core_setting_skip_opt(sk, "disabled", "1", o, sizeof o) && !strcmp(o, "ppsspp_frameskip=disabled"),
			   "and a game's Off is said where the shelf skips");
		}
		ck(core_setting_game_opt(core_setting_other("PSP"), "disabled", o, sizeof o) && !strcmp(o, "ppsspp_limit_30fps=disabled"),
		   "30 FPS Limit: the core's option, and a game's Off");
		ck(core_setting_game_opt(core_setting_other("DC"), "English", o, sizeof o) && !strcmp(o, "reicast_language=English"),
		   "Language: a game's own English is said, so it beats a shelf in another");
		ck(core_setting_index(dc, "640x480") == 1 && core_setting_index(dc, NULL) == -1 && core_setting_index(NULL, "x") == -1,
		   "index into the list, -1 for default");
	}

	/* The governor table (plorpos-6u0z): ondemand where every core measured
	 * clean, performance for the DS, PlayStation and anything not measured. */
	{
		static const char *const on[] = { "A2600", "A7800", "NES", "GB", "GBC", "GBA", "SFC", "SMS", "GG", "MD",
		                                  "PCE", "NGP", "NGPC", "NEOGEO", "ARCADE" };
		static const char *const perf[] = { "NDS", "PS", "SEGACD", "32X", "SATURN", "DC", "PSP", "PORTS", "PICO8", "N64", "" };
		bool ok = true;

		printf("governor defaults:\n");
		for (size_t i = 0; i < sizeof on / sizeof on[0]; i++) ok = ok && gov_builtin(on[i]) == GOV_ONDEMAND;
		ck(ok, "light systems: ondemand");
		ok = true;
		for (size_t i = 0; i < sizeof perf / sizeof perf[0]; i++) ok = ok && gov_builtin(perf[i]) == GOV_PERFORMANCE;
		ck(ok && gov_builtin(NULL) == GOV_PERFORMANCE, "DS, PlayStation and the unmeasured: performance");
		ck(gov_find("powersave") == GOV_POWERSAVE && gov_find("Performance") == -1 && gov_find(NULL) == -1,
		   "names are the kernel's, exactly");
	}

	/* Reset Overrides. */
	{
		sr_row ids[SR_MENU_ROWS];
		int cnt[SR_ROWS] = { 0 };

		cnt[SR_DISPLAY] = 3;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		printf("reset overrides:\n");
		ck(!strcmp(heading, "Reset Overrides"), "its heading");
		ck(n == 5 && ids[0] == SR_ALL && !strcmp(rows[0].label, "Reset All") && rows[0].live,
		   "Reset All on top, live while anything is set (plorpos-bn9.24)");
		ck(ids[1] == SR_DISPLAY && ids[2] == SR_SHADER && ids[3] == SR_HOTKEYS && ids[4] == SR_TURBO,
		   "no Core on one core, no Palette off the Game Boy, no Governor where none is set");
		ck(!strcmp(val(&rows[1]), "3") && rows[1].live, "a count, live");
		ck(!strcmp(val(&rows[2]), "0") && !rows[2].live, "0 is greyed");
		cnt[SR_PALETTE] = 1;
		u.core_game = true;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 7 && ids[1] == SR_CORE && ids[5] == SR_PALETTE && rows[5].live,
		   "a choice of core lists Core; rows left behind are still listed to clear");
		memset(cnt, 0, sizeof cnt);
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(ids[0] == SR_ALL && !rows[0].live, "Reset All greyed with nothing to reset");
		u.core_game = false;
		u.governor = "performance"; cnt[SR_GOVERNOR] = 2;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[3] == SR_GOVERNOR && !strcmp(rows[3].label, "Governor") &&
		   !strcmp(val(&rows[3]), "2") && rows[3].live && rows[0].live,
		   "Governor after Shader, counted; Reset All covers it");
		u.governor = NULL; memset(cnt, 0, sizeof cnt);
		u.color = "Off"; cnt[SR_COLOR] = 2;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[5] == SR_COLOR && !strcmp(rows[5].label, "Color Correction") && !strcmp(val(&rows[5]), "2") &&
		   rows[5].live && rows[0].live, "Color Correction counted; Reset All covers it");
		u.color = NULL; memset(cnt, 0, sizeof cnt);
		u.blend = "Off"; cnt[SR_BLEND] = 3;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[5] == SR_BLEND && !strcmp(rows[5].label, "Frame Blending") && !strcmp(val(&rows[5]), "3") &&
		   rows[5].live && rows[0].live, "Frame Blending counted; Reset All covers it");
		u.blend = NULL; memset(cnt, 0, sizeof cnt);
		u.skip = "Off"; cnt[SR_SKIP] = 1;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[5] == SR_SKIP && !strcmp(rows[5].label, "Frame Skip") && !strcmp(val(&rows[5]), "1") &&
		   rows[5].live && rows[0].live, "PSP: Frame Skip counted; Reset All covers it");
		u.skip = NULL; memset(cnt, 0, sizeof cnt);
		u.pad = true; cnt[SR_PAD] = 1;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[5] == SR_PAD && !strcmp(rows[5].label, "Controller") && !strcmp(val(&rows[5]), "1") &&
		   rows[5].live && rows[0].live, "PlayStation: Controller counted; Reset All covers it");
		u.pad = false; memset(cnt, 0, sizeof cnt);
		u.edge = "English"; u.edge_label = "Language"; cnt[SR_LANG] = 1;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 6 && ids[5] == SR_LANG && !strcmp(rows[5].label, "Language") && !strcmp(val(&rows[5]), "1") &&
		   rows[5].live && rows[0].live, "Dreamcast: Language counted; Reset All covers it");
		u.edge_label = "Edge Coverage"; memset(cnt, 0, sizeof cnt);
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(n == 5, "and no Language row on another shelf");
		u.edge = u.edge_label = NULL;
		u.bezel = "Built-in"; cnt[SR_BEZEL] = 2;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(ids[2] == SR_BEZEL && !strcmp(rows[2].label, "Bezel") &&
		   !strcmp(val(&rows[2]), "2") && rows[2].live && rows[0].live,
		   "Reset Overrides counts bezels and enables Reset All");
		u.bezel = NULL;
		n = sys_menu_reset_build(&u, cnt, rows, ids, &b, &heading);
		ck(ids[2] == SR_BEZEL && rows[2].live, "leftover bezel overrides can be cleared where there is no row");
		memset(cnt, 0, sizeof cnt);

	}

	/* Favorites, which is not a system: no core and no folder, so four of the
	 * six rows have nothing to describe and one of them - Display Mode -
	 * would give a game a different aspect depending on the shelf it was
	 * launched from. */
	{
		sys_ui f = u;
		menu_row frows[MENU_MAX_ROWS];
		menu_bufs fb;
		const char *fhead = NULL;
		int fn, k;

		f.fav = true;   /* by what it has: no core, no folder */
		f.sys_name = "Favorites";
		f.sys_core = "";
		fn = sys_menu_build(&f, frows, &fb, &fhead);
		printf("the Favorites shelf's menu:\n");
		ck(fn == SM_FAV_ROWS, "two rows, not six");
		ck(!strcmp(frows[0].label, "Sort By"), "what order they are in");
		ck(!strcmp(frows[1].label, "Layout") && frows[1].live &&
		   !strcmp(frows[1].value, "Default"), "Layout under Sort By");
		for (k = 0; k < fn; k++) {
			ck(strcmp(frows[k].label, "Core") != 0, "no Core: it has none");
			ck(strcmp(frows[k].label, "Display Mode") != 0,
			   "no Display Mode: the owner's system decides that");
			ck(strcmp(frows[k].label, "Box Art") != 0, "no Box Art: no folder");
			ck(strcmp(frows[k].label, "Rescan Folder") != 0, "and nothing to rescan");
		}
	}

	/* Muse, which is not a system either: no core, no ROM folder, no display
	 * mode. What it does have is a folder of music, two orders to see it in,
	 * and Rescan Folder for music copied in. */
	{
		sys_ui m = u;
		menu_row mrows[MENU_MAX_ROWS];
		menu_bufs mb;
		const char *mhead = NULL;
		int mn, k;

		m.muse = true;
		m.sys_name = "Muse+";
		m.sys_core = "";
		m.game_count = 7;
		m.sort = NULL;
		m.wifi = WIFI_CONNECTED;     /* the case above left the radio down */
		mn = sys_menu_build(&m, mrows, &mb, &mhead);
		printf("Muse's shelf menu:\n");
		ck(mn == 9, "nine rows with only music: Audio Settings after Playback Settings (owner); Hotkeys, Search last (vq4t) (plorpos-935, bn9.14); Most Played is a smart playlist now (637q)");
		ck(!strcmp(mrows[mn - 2].label, "Hotkeys") && mrows[mn - 2].live,
		   "Hotkeys out of Playback Settings (plorpos-bn9.14)");
		ck(!strcmp(mrows[mn - 1].label, "Search") && mrows[mn - 1].live, "Search last, below Hotkeys (owner, plorpos-vq4t)");
		ck(!strcmp(mrows[0].label, "Albums") && !strcmp(val(&mrows[0]), "7"),
		   "how many albums");
		ck(!strcmp(mrows[2].label, "Sort By") && mrows[2].live &&
		   !strcmp(val(&mrows[2]), "Artist"),
		   "Sort By, and by artist when nothing says otherwise");
		ck(!strcmp(mrows[1].label, "Source") && !strcmp(val(&mrows[1]), "Local Music"),
		   "Source second, above Sort By (owner), Local Music");
		ck(mrows[1].live, "and it opens while there is another Source to choose");
		m.muse_src_only = true;
		sys_menu_build(&m, mrows, &mb, &mhead);
		ck(!mrows[1].live, "grey when it is the one Visible Source");
		m.muse_src_only = false;
		sys_menu_build(&m, mrows, &mb, &mhead);
		ck(!strcmp(mrows[3].label, "Playback Settings") && mrows[3].live,
		   "then Muse's own settings");
		ck(!strcmp(mrows[4].label, "Audio Settings") && mrows[4].live,
		   "Audio Settings: ReplayGain and the Equalizer, between Playback and UI Settings (owner)");
		ck(!strcmp(mrows[5].label, "UI Settings") && mrows[5].live,
		   "UI Settings: Tab Settings, Now-Playing Layout, Visible Sources (plorpos-935)");
		ck(!strcmp(mrows[6].label, "Local Music Settings") && mrows[6].live,
		   "the card's own rows - Album Art, Rescan Folder - behind Local Music Settings");
		for (k = 0; k < mn; k++)
			ck(strcmp(mrows[k].label, "Album Art") && strcmp(mrows[k].label, "Rescan Folder") &&
			   strcmp(mrows[k].label, "Tab Settings"),
			   "Album Art, Rescan Folder and Tab Settings are not top rows any more");
		m.sort = "Album";
		m.wifi = WIFI_OFF;
		sys_menu_build(&m, mrows, &mb, &mhead);
		ck(!strcmp(val(&mrows[2]), "Album"), "the order it is in");
		ck(mrows[2].live && mrows[6].live,
		   "and neither Sort By nor Local Music Settings needs a network");
		for (k = 0; k < mn; k++) {
			ck(strcmp(mrows[k].label, "Display") != 0, "no Display: Coverflow is a tab");
			ck(strcmp(mrows[k].label, "Core") != 0, "no Core: it has none");
			ck(strcmp(mrows[k].label, "Display Mode") != 0, "no Display Mode");
		}

		/* Source (plorpos-9rf.2): four of them, Show is gone. On books
		 * no Album Art and the orders a book goes by. */
		m.sort = NULL;
		m.wifi = WIFI_CONNECTED;
		mn = sys_menu_build(&m, mrows, &mb, &mhead);
		for (k = 0; k < mn; k++) ck(strcmp(mrows[k].label, "Show") != 0, "no Show row");
		ck(!strcmp(mrows[1].label, "Source") && !strcmp(val(&mrows[1]), "Local Music"),
		   "Source, Local Music");
		m.muse_books = true;
		m.muse_src = MSRC_BOOKS;
		m.game_count = 2;
		mn = sys_menu_build(&m, mrows, &mb, &mhead);
		ck(mn == 9, "nine rows on books");
		ck(!strcmp(mrows[0].label, "Books") && !strcmp(val(&mrows[0]), "2"),
		   "how many books");
		ck(!strcmp(val(&mrows[2]), "Author"), "by author when nothing says otherwise");
		ck(!strcmp(val(&mrows[1]), "Local Audiobooks"), "Source, on books");
		ck(!strcmp(mrows[mn - 3].label, "Local Books Settings"), "the card's books: Local Books Settings");
		for (k = 0; k < mn; k++)
			ck(strcmp(mrows[k].label, "Album Art") != 0,
			   "no Album Art on books: MusicBrainz knows records");
		m.muse_src = MSRC_ABS;
		mn = sys_menu_build(&m, mrows, &mb, &mhead);
		ck(mn == 9 && !strcmp(val(&mrows[1]), "Audiobookshelf") &&
		   !strcmp(mrows[mn - 3].label, "Audiobookshelf Settings"),
		   "Audiobookshelf: its settings after Source");
		m.muse_src = MSRC_PODCASTS;
		mn = sys_menu_build(&m, mrows, &mb, &mhead);
		ck(mn == 8 && !strcmp(mrows[0].label, "Episodes") && !strcmp(val(&mrows[1]), "Podcasts") &&
		   !strcmp(mrows[mn - 3].label, "Podcast Settings"),
		   "Podcasts: Episodes, its settings after Source");
		{
			sm_muse_row ids[SM_MUSE_ROWS];

			ck(sys_menu_muse_rows(true, MSRC_BOOKS, false, ids) == 9 && ids[1] == SMM_SOURCE &&
			   ids[2] == SMM_SORT && ids[3] == SMM_SETTINGS && ids[4] == SMM_AUDIO &&
			   ids[5] == SMM_UI && ids[6] == SMM_LOCAL,
			   "books alone: the count, Sort By, Source, Playback, Audio and UI Settings, Local Books Settings");
			ck(sys_menu_muse_rows(false, MSRC_PLEX, false, ids) == 9 && ids[1] == SMM_SOURCE &&
			   ids[3] == SMM_SETTINGS && ids[4] == SMM_AUDIO && ids[5] == SMM_UI && ids[6] == SMM_SRV,
			   "Plex: no local settings, Plex Settings after UI Settings");
			ck(sys_menu_muse_rows(false, MSRC_JELLYFIN, true, ids) == 10 && ids[1] == SMM_SOURCE &&
			   ids[5] == SMM_UI && ids[6] == SMM_SRV && ids[7] == SMM_DLQ,
			   "Jellyfin: Plex's rows - its Settings, then Download Queue");
			ck(sys_menu_muse_rows(true, MSRC_ABS, false, ids) == 9 && ids[3] == SMM_SETTINGS &&
			   ids[5] == SMM_UI && ids[6] == SMM_ABS,
			   "Audiobookshelf: Audiobookshelf Settings after UI Settings");
			ck(sys_menu_muse_rows(true, MSRC_PODCASTS, false, ids) == 8 && ids[0] == SMM_COUNT &&
			   ids[1] == SMM_SOURCE && ids[2] == SMM_SETTINGS && ids[3] == SMM_AUDIO &&
			   ids[4] == SMM_UI && ids[5] == SMM_POD,
			   "Podcasts: no Sort By, Podcast Settings after UI Settings");
			ck(sys_menu_muse_rows(false, MSRC_PLEX, true, ids) == 10 && ids[6] == SMM_SRV &&
			   ids[7] == SMM_DLQ,
			   "Plex downloading: Download Queue right after Plex Settings (ps8.8)");
			ck(sys_menu_muse_rows(true, MSRC_PODCASTS, true, ids) == 9 && ids[6] == SMM_DLQ,
			   "Podcasts downloading: Download Queue after Podcast Settings");
			ck(sys_menu_muse_rows(true, MSRC_BOOKS, true, ids) == 9,
			   "a card's own books: no Download Queue, whatever is said");
		}
	}
}

/* The labels, on their own - NextUI's spelling (settings.cpp's
 * screen_timeout_labels/sleep_timeout_labels): seconds through 90s, whole
 * minutes from 2m. A minute and a half reads "90s" there, so it does here. */
static void auto_off_words(void)
{
	char s[16];
	struct { int sec; const char *want; } t[] = {
		{ 0, "never" }, { 5, "5s" }, { 30, "30s" }, { 60, "60s" },
		{ 90, "90s" }, { 120, "2m" }, { 300, "5m" }, { 600, "10m" },
	};
	size_t i;

	printf("auto off labels:\n");
	for (i = 0; i < sizeof t / sizeof t[0]; i++) {
		sys_menu_auto_off_label(t[i].sec, s, sizeof s);
		ck(!strcmp(s, t[i].want), t[i].want);
	}
}


/* ---------- where the cursor can go --------------------------------------- */

/* Walk the whole menu and collect every row the cursor can actually rest on.
 * A row that is drawn but cannot be selected is fine; a row that CAN be
 * selected and then does nothing when pressed is the defect. */
static int reachable(const menu_row *rows, int n, int *out, int max)
{
	int sel = 0, k = 0, i;

	if (!rows[0].live) sel = menu_step_sel(rows, n, 0, +1);
	if (!rows[sel].live) return 0;      /* nothing live at all */
	for (i = 0; i < n && k < max; i++) {
		out[k++] = sel;
		sel = menu_step_sel(rows, n, sel, +1);
		if (sel == out[0]) break;       /* wrapped */
	}
	return k;
}

static bool holds(const int *v, int n, int want)
{
	int i;
	for (i = 0; i < n; i++) if (v[i] == want) return true;
	return false;
}

/* The migration of the system menu onto the runner changed this on purpose:
 * the cursor used to walk every row, including the four that only report a
 * fact. Now it visits what can be pressed. */
static void cursor_reaches(void)
{
	sys_ui u;
	menu_bufs b;
	menu_row rows[MENU_MAX_ROWS];
	const char *heading;
	int got[MENU_MAX_ROWS], n, k;

	memset(&u, 0, sizeof u);
	u.games = true;
	u.wifi = WIFI_CONNECTED;
	u.sys_name = "NES"; u.sys_core = "nestopia";
	u.game_count = 3; u.dmode = "Native";
	u.shader = "None"; u.shader_live = true;
	u.overrides = true;
	n = sys_menu_build(&u, rows, &b, &heading);
	k = reachable(rows, n, got, MENU_MAX_ROWS);

	printf("system menu, what the cursor can reach:\n");
	ck(k == SM_ROWS, "every row: nothing here only reports");
	ck(holds(got, k, SM_SORT) && holds(got, k, SM_DEFAULTS) && holds(got, k, SM_LAYOUT) &&
	   holds(got, k, SM_RESET) &&
	   holds(got, k, SM_BOXART) && holds(got, k, SM_RESCAN), "each of them");

	memset(&u, 0, sizeof u);
	u.wifi = WIFI_OFF;
	n = sys_menu_build(&u, rows, &b, &heading);
	k = reachable(rows, n, got, MENU_MAX_ROWS);

	printf("plorpOS menu offline, what the cursor can reach:\n");
	/* No network needed to pair a headset, so it stays reachable offline -
	 * unlike the three rows above, which do need one. */
	ck(holds(got, k, PM_BT), "Bluetooth is reachable with no network");
	ck(k == PM_ROWS, "every row is a stop: nothing here needs the network now");
	ck(holds(got, k, PM_SYSTEM) && holds(got, k, PM_UI), "both settings submenus");
	ck(holds(got, k, PM_WIFI), "Network Services is reachable, which is how you fix that");
	ck(holds(got, k, PM_ABOUT), "About is reachable");
	/* Play Time reads what is already stored and asks nothing of the network,
	 * so it stays reachable when everything else is grayed out. */
	ck(holds(got, k, PM_STATS), "Play Time is reachable offline");
}

/* The bound is the point. An all-dead menu must terminate, not spin. */
static void step_terminates(void)
{
	menu_row dead[3];
	int i;

	for (i = 0; i < 3; i++) dead[i] = (menu_row){ "x", NULL, false };
	printf("a menu with nothing live:\n");
	ck(menu_step_sel(dead, 3, 1, +1) == 1, "forward stays put");
	ck(menu_step_sel(dead, 3, 1, -1) == 1, "backward stays put");
	ck(menu_step_sel(dead, 0, 0, +1) == 0, "an empty menu is survivable");
}

/* Walking down a list and back must end up looking at the top of it again.
 *
 * The list here is the game info screen as a scraped game builds it: Cheevos
 * and Year lead, and neither is a stop for the cursor. On the device on
 * 2026-09-16, one walk down to Favorite scrolled both off the top and nothing
 * afterwards brought them back - the window moved only when the CURSOR would
 * leave it, and no cursor can ever be up there.
 *
 * Walked rather than asserted at one position, because every single frame of
 * that walk was correct on its own. */
static void window_returns(void)
{
	menu_row rows[9];
	int vis = 8, first = 0, sel, i;

	for (i = 0; i < 9; i++) rows[i] = (menu_row){ "row", NULL, false };
	rows[2].live = rows[7].live = rows[8].live = true;   /* Synopsis, art, fav */

	printf("a list whose first two rows cannot be selected:\n");
	sel = menu_step_sel(rows, 9, 0, +1);
	ck(sel == 2, "opens on the first row that can be");
	first = menu_window_first(rows, 9, sel, vis, first);
	ck(first == 0, "and shows the rows above it");

	sel = menu_step_sel(rows, 9, sel, +1);
	first = menu_window_first(rows, 9, sel, vis, first);
	sel = menu_step_sel(rows, 9, sel, +1);
	first = menu_window_first(rows, 9, sel, vis, first);
	ck(sel == 8 && first == 1, "walking to the bottom scrolls the top away");

	sel = menu_step_sel(rows, 9, sel, -1);
	first = menu_window_first(rows, 9, sel, vis, first);
	ck(sel == 7 && first == 1, "one step back does not move the window");

	sel = menu_step_sel(rows, 9, sel, -1);
	first = menu_window_first(rows, 9, sel, vis, first);
	ck(sel == 2 && first == 0, "reaching the top row brings the top back");

	/* The cursor still wins when what is above it cannot fit. */
	for (i = 0; i < 9; i++) rows[i].live = false;
	rows[8].live = true;
	ck(menu_window_first(rows, 9, 8, 4, 0) == 5, "a cursor is never pushed off");
	ck(menu_window_first(rows, 9, 8, 9, 0) == 0, "a list that fits never scrolls");
}


/* What scrolls, and what is cut short.
 *
 * The rule reads "the row under the cursor, and rows the cursor can never
 * reach" - and it used to infer the second half from `live`, which is right
 * everywhere except the one list that uses `live` for something else. There
 * `live` means EARNED, so a long achievement title scrolled or was cut
 * depending on whether the player had it. Reported from the device
 * 2026-09-16. */
static void what_scrolls(void)
{
	menu_row live_row = { "a long label", "v", true };
	menu_row dead_row = { "a long label", "v", false };

	printf("which rows scroll:\n");
	ck(menu_row_moves(live_row, true, false), "the row under the cursor does");
	ck(!menu_row_moves(live_row, false, false), "one the cursor left does not");
	ck(menu_row_moves(dead_row, false, false),
	   "a row the cursor cannot reach does, having no other way to be read");

	/* A list whose cursor visits every row: `live` is about color there, so
	 * only the cursor decides. */
	ck(menu_row_moves(live_row, true, true), "with visits_all, the cursor still does");
	ck(menu_row_moves(dead_row, true, true), "and an unearned row under it does too");
	ck(!menu_row_moves(dead_row, false, true),
	   "but an unearned row elsewhere is cut like any other");
	ck(!menu_row_moves(live_row, false, true), "exactly like an earned one");
}


/* ---------- the game info screen ------------------------------------------ */

/* Five rows at most: the three that describe the game, then the two that do
 * something about it. The order reversed on 2026-09-17 - it used to lead with
 * what the cursor could act on - so it is asserted rather than assumed, which
 * is also how the old order got pinned and had to be unpinned here.
 *
 * What is NOT here is as deliberate as what is: no File, no Size, no Box Art
 * byte count, no Favorite, which Y does from the shelf, and no Saves, which
 * the carousel shows with the frames themselves. A row is easy to put back by
 * habit. */
static void info_rows(void)
{
	game_info gi;
	menu_row rows[GI_MAX];
	int got[GI_MAX], n, k, i;

	memset(&gi, 0, sizeof gi);
	snprintf(gi.cheevos, sizeof gi.cheevos, "12 of 78");
	gi.has_cheevos = true;
	gi.has_art = true;

	n = gi_rows(rows, &gi, true);
	printf("game info, nothing scraped, art present and a network:\n");
	ck(n == 2, "Achievements and the art action, and nothing else to say");
	ck(!strcmp(rows[0].label, "Achievements"), "Achievements leads when nothing describes the game");
	ck(!strcmp(val(&rows[0]), "12 of 78"), "and carries the count");
	ck(rows[0].live, "and opens the set, the way the in-game row does");
	ck(!strcmp(rows[1].label, "Replace Box Art"), "art present offers a replace");
	for (i = 0; i < n; i++) {
		ck(strcmp(rows[i].label, "File") != 0, "no File row");
		ck(strcmp(rows[i].label, "Size") != 0, "no Size row");
		ck(strcmp(rows[i].label, "Box Art") != 0, "no Box Art row");
		ck(strcmp(rows[i].label, "Favorite") != 0, "no Favorite row");
		ck(strcmp(rows[i].label, "Saves") != 0, "no Saves row");
	}
	k = reachable(rows, n, got, GI_MAX);
	ck(k == 2, "two stops: the set and the action");

	gi.has_cheevos = false;
	snprintf(gi.cheevos, sizeof gi.cheevos, "none");
	gi.has_art = false;
	n = gi_rows(rows, &gi, false);
	printf("game info, no set, no art and no network:\n");
	ck(!rows[0].live, "a game with no set has nothing to open");
	ck(!strcmp(rows[1].label, "Get Box Art"), "no art offers a get, not a replace");
	ck(!strcmp(val(&rows[1]), "needs Wi-Fi"), "and says why it is dead");
	ck(!rows[1].live, "which it is");
	k = reachable(rows, n, got, GI_MAX);
	ck(k == 0, "nothing on the screen can be chosen");

	/* Scraped, which adds the three rows ABOVE Cheevos and nowhere else. The
	 * shapes below are the whole of what a scrape can leave behind. */
	gi.has_cheevos = true;
	snprintf(gi.cheevos, sizeof gi.cheevos, "12 of 78");
	gi.has_art = true;
	gi.scraped = true;
	gi.has_synopsis = true;
	snprintf(gi.year, sizeof gi.year, "1995");
	snprintf(gi.genre, sizeof gi.genre, "Platform,Shoot'em Up");
	n = gi_rows(rows, &gi, true);
	printf("game info, scraped with a year, a genre and prose:\n");
	ck(n == 5, "three rows more than an unscraped game");
	ck(!strcmp(rows[0].label, "Synopsis"), "what the game IS leads");
	ck(rows[0].live, "and opens, because the prose does not fit on a row");
	ck(!strcmp(rows[1].label, "Year") && !strcmp(val(&rows[1]), "1995"),
	   "then when it came out");
	ck(!strcmp(rows[2].label, "Genre") && !strcmp(val(&rows[2]), "Platform,Shoot'em Up"),
	   "then what kind, as the scrape joined it");
	ck(!strcmp(rows[3].label, "Achievements"),
	   "then what there is to shoot for, which is worth seeing before starting");
	ck(!strcmp(rows[4].label, "Replace Box Art"), "and the action last");
	k = reachable(rows, n, got, GI_MAX);
	ck(k == 3, "three stops: the synopsis, the set and the action");

	gi.has_synopsis = false;
	n = gi_rows(rows, &gi, true);
	printf("game info, scraped with no prose:\n");
	ck(!strcmp(val(&rows[0]), "none"), "Synopsis says none");
	ck(!rows[0].live, "and does nothing, the way the in-game Cheevos row does");

	gi.year[0] = '\0';
	gi.has_synopsis = true;
	n = gi_rows(rows, &gi, true);
	printf("game info, scraped with no year:\n");
	ck(n == 4, "the Year row is simply absent");
	ck(!strcmp(rows[0].label, "Synopsis"), "and Synopsis still leads");
	ck(!strcmp(rows[1].label, "Genre"), "with the genre where the year was");

	gi.genre[0] = '\0';
	n = gi_rows(rows, &gi, true);
	printf("game info, scraped with neither year nor genre:\n");
	ck(n == 3, "both are simply absent");
	ck(!strcmp(rows[1].label, "Achievements"), "leaving the prose and the two actions");

	/* A game on the card (everything but Splore): Delete Game, last, and
	 * live without a network. plorpos-gkd.69. */
	gi.deletable = true;
	gi.year[0] = '\0';
	n = gi_rows(rows, &gi, false);
	printf("game info, a game on the card:\n");
	ck(!strcmp(rows[n - 1].label, "Delete Game"), "Delete Game comes last");
	ck(!strcmp(rows[n - 3].label, "Rename") && rows[n - 3].live,
	   "Rename above Box Art, live without a network (plorpos-gkd.86.4, bn9.23)");
	ck(rows[n - 1].live, "and needs no network");
	k = reachable(rows, n, got, GI_MAX);
	ck(got[k - 1] == n - 1, "and is reachable");
	snprintf(gi.year, sizeof gi.year, "1995");
	snprintf(gi.genre, sizeof gi.genre, "Platform");
	gi.overrides = true;
	n = gi_rows(rows, &gi, true);
	ck(n == GI_MAX, "every row at once fits GI_MAX");
	ck(!strcmp(rows[n - 4].label, "Game Overrides") && rows[n - 4].live &&
	   !strcmp(rows[n - 3].label, "Rename") && !strcmp(rows[n - 2].label, "Replace Box Art"),
	   "Game Overrides, Rename, Box Art, Delete (plorpos-bn9.23)");
	gi.deletable = false;
	n = gi_rows(rows, &gi, true);
	for (i = 0; i < n; i++)
		ck(strcmp(rows[i].label, "Delete Game") != 0, "Splore has no Delete Game");
	ck(!strcmp(rows[n - 2].label, "Game Overrides") && !strcmp(rows[n - 1].label, "Replace Box Art"),
	   "no Rename: Game Overrides, then Box Art");
	gi.overrides = false;
	n = gi_rows(rows, &gi, true);
	for (i = 0; i < n; i++)
		ck(strcmp(rows[i].label, "Game Overrides") != 0, "not where diatom does not play");
}

/* Game Overrides (plorpos-bn9.5). */
static void game_overrides(void)
{
	go_ui u;
	menu_row rows[GO_ROWS];
	go_row ids[GO_ROWS];
	int n;

	memset(&u, 0, sizeof u);
	n = go_rows(&u, rows, ids);
	printf("game overrides, a one-core shelf on a Brick:\n");
	ck(n == 3 && ids[0] == GO_CORE && ids[1] == GO_DISPLAY && ids[2] == GO_HOTKEYS,
	   "Core, Display Mode, Hotkeys (Turbo Assignments inside it, plorpos-5tm.26)");
	ck(!rows[0].live && !strcmp(rows[0].value, GO_DEFAULT), "one core: greyed");
	for (int i = 0; i < n; i++) ck(!strcmp(rows[i].value, GO_DEFAULT), "every row the shelf's default");

	u.bezel_shown = u.shaders = true;
	n = go_rows(&u, rows, ids);
	ck(n == 5 && ids[2] == GO_BEZEL && ids[3] == GO_SHADER && rows[2].live &&
	   !strcmp(rows[2].value, GO_DEFAULT), "Bezel over Shader, the shelf's default until the game has its own");
	u.bezel = "Off";
	go_rows(&u, rows, ids);
	ck(!strcmp(rows[2].value, "Off"), "a game's own Off is not the shelf's default");
	memset(&u, 0, sizeof u);

	u.core_live = true; u.core = "PokeDaisy"; u.shaders = true; u.shader = "Scanlines";
	u.palette_shown = true; u.hotkeys = true; u.dmode = "Aspect";
	n = go_rows(&u, rows, ids);
	printf("game overrides, a Game Boy game with its own:\n");
	ck(n == 5 && ids[2] == GO_SHADER && ids[3] == GO_HOTKEYS && ids[4] == GO_PALETTE,
	   "Shader under Display, Palette under Hotkeys");
	ck(rows[0].live && !strcmp(rows[0].value, "PokeDaisy"), "the game's core");
	ck(!strcmp(rows[1].value, "Aspect") && !strcmp(rows[3].value, "custom") &&
	   !strcmp(rows[4].value, GO_DEFAULT), "own values, custom hotkeys, the shelf's palette");
	u.palette_shown = false; u.color_shown = true;
	n = go_rows(&u, rows, ids);
	ck(n == 5 && ids[4] == GO_COLOR && !strcmp(rows[4].label, "Color Correction") && !strcmp(rows[4].value, GO_DEFAULT),
	   "a Color game: Color Correction where Palette would be, the shelf's until it has its own");
	u.color = "On";
	go_rows(&u, rows, ids);
	ck(!strcmp(rows[4].value, "On"), "then its own");
	u.blend_shown = true;
	n = go_rows(&u, rows, ids);
	ck(n == 6 && ids[5] == GO_BLEND && !strcmp(rows[5].label, "Frame Blending") && !strcmp(rows[5].value, GO_DEFAULT),
	   "Frame Blending last, where the core has it");

	memset(&u, 0, sizeof u);
	u.nds = true; u.fill_shown = true; u.fill = "Stretch";
	n = go_rows(&u, rows, ids);
	printf("game overrides, a DS game:\n");
	ck(n == 4 && !strcmp(rows[1].label, "Layout") && ids[2] == GO_FILL && !strcmp(rows[2].label, "Display"),
	   "Layout, then Display");

	memset(&u, 0, sizeof u);
	u.dmode = "Aspect"; u.res_shown = true; u.edge_shown = true; u.edge = "On"; u.edge_label = "Edge Coverage";
	n = go_rows(&u, rows, ids);
	printf("game overrides, an N64 game:\n");
	ck(n == 5 && ids[1] == GO_DISPLAY && ids[2] == GO_RES && ids[3] == GO_EDGE && ids[4] == GO_HOTKEYS &&
	   !strcmp(rows[2].label, "Resolution") && !strcmp(rows[2].value, GO_DEFAULT) && rows[2].live &&
	   !strcmp(rows[3].label, "Edge Coverage") && !strcmp(rows[3].value, "On"),
	   "Resolution, Edge Coverage under Display Mode; Shelf Default until the game has its own");
	u.edge_shown = false; u.res = "2x";
	n = go_rows(&u, rows, ids);
	ck(n == 4 && ids[2] == GO_RES && !strcmp(rows[2].value, "2x"), "a Dreamcast game: Resolution alone, its own value");
	u.skip_shown = true;
	n = go_rows(&u, rows, ids);
	ck(n == 5 && ids[2] == GO_RES && ids[3] == GO_SKIP && !strcmp(rows[3].label, "Frame Skip") &&
	   !strcmp(rows[3].value, GO_DEFAULT) && rows[3].live, "a PSP game: Frame Skip under Resolution");
	u.skip = "1";
	go_rows(&u, rows, ids);
	ck(!strcmp(rows[3].value, "1"), "then its own");
	u.skip_shown = false;
	u.pad_shown = true;
	n = go_rows(&u, rows, ids);
	ck(n == 5 && ids[3] == GO_PAD && !strcmp(rows[3].label, "Controller") && !strcmp(rows[3].value, "Standard") &&
	   rows[3].live, "a PlayStation game on a unit with a stick: Controller, Standard until set (plorpos-gkd.48)");
	u.dualshock = true;
	go_rows(&u, rows, ids);
	ck(!strcmp(rows[3].value, "DualShock"), "then DualShock");
	u.pad_shown = false;
	n = go_rows(&u, rows, ids);
	ck(n == 4 && ids[3] == GO_HOTKEYS, "no Controller on a unit without one");
	u.res_shown = false;
	n = go_rows(&u, rows, ids);
	ck(n == 3, "no Resolution on a shelf without one");

	memset(&u, 0, sizeof u);
	u.turbo = true;
	n = go_rows(&u, rows, ids);
	printf("game overrides, a game with its own turbo only:\n");
	ck(ids[2] == GO_HOTKEYS && !strcmp(rows[2].value, "custom"), "Hotkeys says custom (turbo is inside it)");

	memset(&u, 0, sizeof u);
	u.shaders = true; u.governors = true;
	n = go_rows(&u, rows, ids);
	printf("game overrides, where the launcher sets the governor:\n");
	ck(n == 5 && ids[2] == GO_SHADER && ids[3] == GO_GOVERNOR && ids[4] == GO_HOTKEYS &&
	   !strcmp(rows[3].label, "Governor") && !strcmp(rows[3].value, GO_DEFAULT),
	   "Governor under Shader, the shelf's until the game has its own");
	u.governor = "powersave";
	go_rows(&u, rows, ids);
	ck(!strcmp(rows[3].value, "powersave"), "the game's own, by name");
	u.gov_only = true;
	n = go_rows(&u, rows, ids);
	ck(n == 1 && ids[0] == GO_GOVERNOR && !strcmp(rows[0].value, "powersave"),
	   "a game diatom does not play (Ports, Splore, native PICO-8): Governor alone");
}


/* ---------- the in-game menu ---------------------------------------------- */

/* Cheevos, Shader, Palette and Disc are the only rows that can be dead (and the
 * last three are then not drawn at all - gm_compact): Cheevos
 * exactly when the game has no set, Shader exactly when there is no list (every
 * Brick), Palette exactly when the game is not a Game Boy game, Disc exactly
 * when the game was not launched from an .m3u with discs to swap.
 * Everything else is always something A does. */
static void ingame_rows(void)
{
	gm_ui u = { 0 };
	gm_bufs b;
	menu_row rows[GM_ROWS];
	int got[GM_ROWS], n, k;

	u.dmode = "Native"; u.earned = 12; u.total = 40;
	u.nds = false; u.fill = NULL;
	u.shader = "Real LCD"; u.shaders = true; u.palette = "GB Pocket"; u.color = "Off";
	u.disc = "Disc 2"; u.stylus = NULL; u.cheats = "2 on";
	n = gm_rows(&u, rows, &b);

	printf("in-game menu, a game with a set:\n");
	ck(n == GM_ROWS, "every row is built");
	ck(GM_STYLUS == GM_HOTKEYS + 1 && GM_RESET == GM_STYLUS + 1 && !rows[GM_STYLUS].live,
	   "Stylus Stick sits between Hotkeys and Reset, passed over when it does not apply");
	for (k = 0; k < n; k++)
		ck(!strstr(rows[k].label, "Resolution") && !strstr(rows[k].label, "Edge") && !strstr(rows[k].label, "next launch"),
		   "no in-game row is a core graphics setting or says (next launch)");
	u.stylus = "Right Stick";
	gm_rows(&u, rows, &b);
	ck(rows[GM_STYLUS].live && !strcmp(val(&rows[GM_STYLUS]), "Right Stick"), "and says which stick when it does");
	u.stylus = NULL;
	n = gm_rows(&u, rows, &b);
	ck(!strcmp(rows[GM_CONTINUE].label, "Continue"), "Continue leads");
	ck(!strcmp(val(&rows[GM_DISPLAY]), "Native"), "Display carries the mode");
	ck(GM_FILL == GM_DISPLAY + 1 && GM_BEZEL == GM_FILL + 1 && GM_SHADER == GM_BEZEL + 1 && !strcmp(rows[GM_SHADER].label, "Shader"),
	   "Shader is under Display (plorpos-gkd.72.4), the DS's Display between them");
	ck(!rows[GM_FILL].live && !strcmp(rows[GM_DISPLAY].label, "Display Mode"),
	   "not a DS: Display is the mode, no second Display row");
	u.nds = true; u.fill = "Aspect";
	gm_rows(&u, rows, &b);
	ck(!strcmp(rows[GM_DISPLAY].label, "Layout") && rows[GM_FILL].live
	   && !strcmp(rows[GM_FILL].label, "Display") && !strcmp(val(&rows[GM_FILL]), "Aspect"),
	   "a DS: Layout, then Display with its value (plorpos-6ei.13)");
	u.fill = NULL;
	{
		int ids[GM_ROWS], m = gm_compact(rows, gm_rows(&u, rows, &b), ids), hit = 0;
		for (int i = 0; i < m; i++) hit |= ids[i] == GM_FILL;
		ck(!hit && !strcmp(rows[GM_DISPLAY - 1].label, "Layout"), "a DS on a 4:3 panel: no Display row");
	}
	u.nds = false;
	n = gm_rows(&u, rows, &b);
	ck(!strcmp(val(&rows[GM_SHADER]), "Real LCD"), "and carries the shader's name");
	ck(rows[GM_SHADER].live, "and is reachable with a list");
	ck(GM_PALETTE == GM_SHADER + 1 && !strcmp(rows[GM_PALETTE].label, "Palette"),
	   "Palette is under Shader (plorpos-gkd.76)");
	ck(!strcmp(val(&rows[GM_PALETTE]), "GB Pocket"), "and carries the game's palette");
	ck(rows[GM_PALETTE].live, "and is reachable on a Game Boy game");
	ck(GM_COLOR == GM_PALETTE + 1 && !strcmp(rows[GM_COLOR].label, "Color Correction") &&
	   !strcmp(val(&rows[GM_COLOR]), "Off") && rows[GM_COLOR].live, "Color Correction is under Palette (plorpos-imbk)");
	ck(!rows[GM_BLEND].live && !strcmp(val(&rows[GM_BLEND]), "None"), "no Frame Blending on a core without it");
	ck(!rows[GM_SKIP].live && !strcmp(val(&rows[GM_SKIP]), "None"), "no Frame Skip but on a PSP game");
	ck(GM_DISC == GM_SKIP + 1 && !strcmp(rows[GM_DISC].label, "Disc"),
	   "Disc is under both (plorpos-gkd.47)");
	ck(!strcmp(val(&rows[GM_DISC]), "Disc 2"), "and carries the disc in the drive");
	ck(rows[GM_DISC].live, "and is reachable on an .m3u game");
	ck(GM_CHEATS == GM_DISC + 1 && !strcmp(rows[GM_CHEATS].label, "Cheats") &&
	   !strcmp(val(&rows[GM_CHEATS]), "2 on") && rows[GM_CHEATS].live, "Cheats is under Disc and says how many are on (plorpos-4a6l)");
	ck(!strcmp(val(&rows[GM_CHEEVOS]), "12 / 40"), "Achievements counts the set");
	ck(rows[GM_CHEEVOS].live, "and is reachable");
	ck(!strcmp(rows[GM_CHEEVOS + 1].label, "Hotkeys"),
	   "no Sleep: Hotkeys follows Cheevos (a POWER tap sleeps)");
	ck(!strcmp(rows[GM_HOTKEYS].label, "Hotkeys"), "Hotkeys is there");
	ck(rows[GM_HOTKEYS].live, "and is reachable");
	k = reachable(rows, n, got, GM_ROWS);
	ck(k == GM_ROWS - 7, "every row but Stylus Stick, the DS's Display (not a DS game), Frame Blending, Frame Skip, Type and Splore is a stop");

	u.earned = 0; u.total = 0;
	n = gm_rows(&u, rows, &b);
	printf("in-game menu, a game with no set:\n");
	ck(!strcmp(val(&rows[GM_CHEEVOS]), "none"), "Achievements says none");
	ck(!rows[GM_CHEEVOS].live, "and does nothing");
	k = reachable(rows, n, got, GM_ROWS);
	ck(k == GM_ROWS - 8, "so the cursor steps over it");
	ck(!holds(got, k, GM_CHEEVOS), "and never rests on it");
	ck(holds(got, k, GM_QUIT) && holds(got, k, GM_CONTINUE),
	   "the rows either side of it still work");

	u.shaders = false;
	n = gm_rows(&u, rows, &b);
	printf("in-game menu, no shader list (a Brick):\n");
	ck(!strcmp(val(&rows[GM_SHADER]), "None"), "Shader says None");
	ck(!rows[GM_SHADER].live, "and does nothing");
	k = reachable(rows, n, got, GM_ROWS);
	ck(!holds(got, k, GM_SHADER), "so the cursor never rests on it");
	ck(holds(got, k, GM_DISPLAY), "and Display above it still works");

	u.palette = NULL; u.color = NULL;
	n = gm_rows(&u, rows, &b);
	printf("in-game menu, not a Game Boy game:\n");
	ck(!strcmp(val(&rows[GM_PALETTE]), "None"), "Palette says None");
	ck(!rows[GM_PALETTE].live, "and does nothing");
	k = reachable(rows, n, got, GM_ROWS);
	ck(!holds(got, k, GM_PALETTE), "so the cursor never rests on it");
	ck(!rows[GM_COLOR].live && !holds(got, k, GM_COLOR), "nor on Color Correction");
	ck(holds(got, k, GM_HOTKEYS), "and the rows below it still work");

	{
		int ids[GM_ROWS], i, m, shader = 0, palette = 0, disc = 0;

		u.disc = NULL; u.cheats = NULL;
		n = gm_rows(&u, rows, &b);
		ck(!rows[GM_CHEATS].live, "Cheats does nothing on a game with no file of them");
		ck(!strcmp(val(&rows[GM_DISC]), "None") && !rows[GM_DISC].live,
		   "Disc says None and does nothing on a game not launched from an .m3u");
		m = gm_compact(rows, n, ids);
		/* Type, not drawn, is above all of these: a row stands one place before its number. */
		printf("in-game menu as drawn, a Brick's Game Boy-less, one-disc game:\n");
		ck(m == GM_ROWS - 12, "Display (the DS's), Shader, Palette, Color Correction, Frame Blending, Frame Skip, Disc, Cheats, Stylus Stick, Type, Splore are not drawn at all");
		for (i = 0; i < m; i++) {
			if (!strcmp(rows[i].label, "Shader")) shader = 1;
			if (!strcmp(rows[i].label, "Palette")) palette = 1;
			if (!strcmp(rows[i].label, "Disc")) disc = 1;
		}
		ck(!shader && !palette && !disc, "no such label is anywhere");
		ck(ids[GM_DISPLAY] == GM_CHEEVOS && !strcmp(rows[GM_DISPLAY].label, "Achievements"),
		   "the row under Display reads back as Achievements");
		ck(ids[m - 1] == GM_QUIT && !strcmp(rows[m - 1].label, "Save and Quit"),
		   "and the last as Save and Quit");
		ck(!rows[GM_DISPLAY].live,
		   "a dead Cheevos stays drawn (its none is an answer)");

		u.shaders = true; u.palette = "Auto";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 10 && ids[GM_PALETTE - 3] == GM_PALETTE &&
		   ids[GM_PALETTE - 2] == GM_CHEEVOS,
		   "a Game Boy game on the GKD draws every row but Color Correction, Frame Blending, Frame Skip and Disc");

		u.palette = NULL; u.color = "On";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 10 && ids[GM_PALETTE - 3] == GM_COLOR && ids[GM_PALETTE - 2] == GM_CHEEVOS,
		   "a Color game draws Color Correction where Palette would be");
		u.blend = "On";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 9 && ids[GM_PALETTE - 2] == GM_BLEND && !strcmp(rows[GM_PALETTE - 2].label, "Frame Blending") &&
		   !strcmp(val(&rows[GM_PALETTE - 2]), "On") && rows[GM_PALETTE - 2].live, "and Frame Blending under it");
		u.blend = NULL; u.color = NULL;

		u.skip = "2";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 10 && ids[GM_PALETTE - 3] == GM_SKIP && ids[GM_PALETTE - 2] == GM_CHEEVOS &&
		   !strcmp(rows[GM_PALETTE - 3].label, "Frame Skip") && !strcmp(val(&rows[GM_PALETTE - 3]), "2"),
		   "a PSP game draws Frame Skip there (plorpos-5usn)");
		u.skip = NULL;

		u.palette = NULL; u.disc = "Disc 1";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 10 && ids[GM_PALETTE - 3] == GM_DISC &&
		   !strcmp(rows[GM_PALETTE - 3].label, "Disc"),
		   "an .m3u PlayStation game draws Disc where Palette would be");

		u.cheats = "Off";
		n = gm_rows(&u, rows, &b);
		m = gm_compact(rows, n, ids);
		ck(m == GM_ROWS - 9 && ids[GM_PALETTE - 2] == GM_CHEATS && ids[GM_PALETTE - 1] == GM_CHEEVOS &&
		   !strcmp(rows[GM_PALETTE - 2].label, "Cheats"), "a game with a cheat file draws Cheats above Achievements");
	}
	u.bezel = "Wood";
	gm_rows(&u, rows, &b);
	ck(rows[GM_BEZEL].live && !strcmp(val(&rows[GM_BEZEL]), "Wood"), "Bezel is a stop where there is art, and says what it is");
	u.bezel = NULL;
	gm_rows(&u, rows, &b);
	ck(!holds(got, gm_compact(rows, GM_ROWS, got), GM_BEZEL), "and not drawn where there is none");
}

/* Native PICO-8 in Diatom (plorpos-prsg.3): the in-game menu of any game, on a core without save states. */
static void p8_rows(void)
{
	static const char *want[] = { "Continue", "Keyboard", "Display Mode", "Shader", "Achievements", "Hotkeys", "Reset", "Splore", "Quit" };
	gm_ui u = { .dmode = "Aspect", .shader = "None", .shaders = true, .no_states = true, .splore = true, .type = true };
	menu_row rows[GM_ROWS];
	gm_bufs b;
	int ids[GM_ROWS], n = gm_compact(rows, gm_rows(&u, rows, &b), ids), same = n == 9;

	printf("in-game menu, native PICO-8 in Diatom:\n");
	for (int i = 0; same && i < n; i++) same = !strcmp(rows[i].label, want[i]);
	ck(same, "no Save or Load, Splore above Quit, and Quit does not say it saves");
	u.splore = u.type = false;
	n = gm_compact(rows, gm_rows(&u, rows, &b), ids);
	ck(n == 7 && ids[n - 1] == GM_QUIT && ids[n - 2] == GM_RESET, "in Splore itself no Splore row, and no Type where the keyboard comes by itself");
}

/* Native PICO-8's: the in-game menu's order, less what a frozen process
 * cannot be asked for. */
static void native_rows(void)
{
	menu_row rows[GMN_ROWS];
	int got[GMN_ROWS], n;

	n = gm_native_rows(false, "Aspect", rows);
	printf("native PICO-8 menu:\n");
	ck(n == 5, "five rows");
	ck(!strcmp(rows[GMN_CONTINUE].label, "Continue") &&
	   !strcmp(rows[GMN_DISPLAY].label, "Display Mode") &&
	   !strcmp(rows[GMN_RESET].label, "Reset") &&
	   !strcmp(rows[GMN_SPLORE].label, "Splore") &&
	   !strcmp(rows[GMN_QUIT].label, "Quit"), "Continue, Display, Reset, Splore, Quit");
	ck(!strcmp(rows[GMN_DISPLAY].value, "Aspect"), "Display carries the mode's label");
	ck(reachable(rows, n, got, GMN_ROWS) == GMN_ROWS, "every row is a stop");

	/* In Splore itself the row stays, greyed: Reset is the same thing. */
	n = gm_native_rows(true, "Aspect", rows);
	ck(n == 5 && !rows[GMN_SPLORE].live, "in Splore: Splore greyed, still there");
	ck(reachable(rows, n, got, GMN_ROWS) == 4 && got[3] == GMN_QUIT,
	   "in Splore: Continue, Display, Reset, Quit are the stops");
}

/* The save slots, and the one constant that survived a rename by being written
 * out as a number.
 *
 * The carousel's Auto entry mapped to a hardcoded 9 - MinUI's number for the
 * resume slot. When it was renamed to "auto" on 2026-08-27 every use of the
 * CONSTANT was updated and the literal was missed, so Load -> Auto asked for a
 * `.9.state` that could not exist. Ten days later that turned into a wedged
 * device, because the rejection it caused was misread as a dead emulator.
 *
 * Cheap to assert, and it is the assertion that was missing. */
static void slots(void)
{
	int i;

	printf("save slots:\n");
	ck(gm_slot_at(0) == SLOT_AUTO, "the carousel's first entry is the resume slot");
	ck(gm_slot_at(0) != 9, "and is not MinUI's number for it");
	for (i = 1; i <= GM_SLOTS; i++)
		ck(gm_slot_at(i) == i, "a numbered slot maps to itself");

	/* The resume slot must not collide with one the player can pick, or a
	 * save to the last slot would overwrite the state the exit funnel owns. */
	ck(SLOT_AUTO > GM_SLOTS, "the resume slot is outside the numbered range");
}

/* Where Save lands. A double-tap of A used to overwrite slot 1 every time,
 * which is the slot most likely to hold something wanted. */
static void save_slot(void)
{
	bool have[GM_SLOTS + 1] = { false };
	bool ok;
	int  i;

	printf("which slot Save opens on:\n");
	ck(gm_save_slot(have) == 1, "nothing saved yet: the first slot");

	have[1] = true;
	ck(gm_save_slot(have) == 2, "slot 1 taken: the next empty one");

	have[2] = have[3] = true;
	ck(gm_save_slot(have) == 4, "three taken: still the first empty");

	/* A gap in the middle is where a new save belongs - it is empty, and
	 * nothing is lost by using it. */
	for (i = 1; i <= GM_SLOTS; i++) have[i] = true;
	have[3] = false;
	ck(gm_save_slot(have) == 3, "a freed middle slot is used before any reuse");
	have[3] = true;

	/* An empty last slot is reached the ordinary way, not as the fallback -
	 * the two rules agree here, which is what makes the full case readable. */
	have[GM_SLOTS] = false;
	ck(gm_save_slot(have) == GM_SLOTS, "the last slot, while it is still empty");
	have[GM_SLOTS] = true;

	printf("and when every slot is taken:\n");
	ck(gm_save_slot(have) == GM_SLOTS, "the last slot, so the target never moves");

	/* The case the rule exists for. Slot 1 is where a finished playthrough
	 * or a point-of-no-return save tends to sit, and it is the slot a blind
	 * double-tap used to land on. */
	ck(gm_save_slot(have) != 1, "never slot 1, whatever else is on the card");

	/* Every arrangement of the card, not a sampled few: 64 is small enough to
	 * enumerate, and a rule this cheap has no excuse for an untested corner. */
	printf("and it never aims at Auto:\n");
	for (i = 0, ok = true; i < (1 << GM_SLOTS); i++) {
		int j, got;

		for (j = 1; j <= GM_SLOTS; j++) have[j] = (i >> (j - 1)) & 1;
		got = gm_save_slot(have);
		if (got < 1 || got > GM_SLOTS) ok = false;
	}
	ck(ok, "a numbered slot, for every arrangement of the card");
	ck(SLOT_AUTO > GM_SLOTS, "so the resume slot stays with the exit funnel");
}

/* Load opens on the newest state (plorpos-lxzb.34). Index 0 is Auto. */
static void load_slot(void)
{
	bool have[GM_SLOTS + 1] = { false };
	time_t when[GM_SLOTS + 1] = { 0 };

	printf("which slot Load opens on:\n");
	ck(gm_load_slot(have, when) == -1, "nothing saved: none");

	have[2] = true; when[2] = 200;
	have[5] = true; when[5] = 300;
	ck(gm_load_slot(have, when) == 5, "numbered slots only: the newest");
	when[2] = 400;
	ck(gm_load_slot(have, when) == 2, "wherever the newest sits");

	have[0] = true; when[0] = 500;
	ck(gm_load_slot(have, when) == 0, "Auto newest: Auto");
	when[0] = 100;
	ck(gm_load_slot(have, when) == 2, "Auto oldest: the newer numbered slot");
	when[0] = 400;
	ck(gm_load_slot(have, when) == 0, "equal times: Auto first");
	when[0] = 100; when[5] = 400;
	ck(gm_load_slot(have, when) == 2, "equal numbered slots: the lower one");

	when[5] = 0;
	ck(gm_load_slot(have, when) == 0, "an unreadable time: Auto first, as before");
	have[0] = false;
	ck(gm_load_slot(have, when) == 2, "and with no Auto, the first filled slot");

	have[2] = have[5] = false; have[0] = true;
	ck(gm_load_slot(have, when) == 0, "only Auto");
}

/* Card sets. The rules are in cards.h so they can be checked without a
 * renderer, a device or a directory to read. */
static void card_sets(void)
{
	int i, j, ok;

	printf("card sets:\n");
	ck(CARD_SET_COUNT >= 2, "there is something to switch between");
	ck(!strcmp(CARD_SETS[0].id, CARDS_DEFAULT),
	   "the first set is the default one");
	/* Anything that falls back lands on the default set, so that set is the one
	 * that must never leave a card unnamed. */
	ck(CARD_SETS[0].labeled, "the default set's art names its systems");

	for (i = 0, ok = 1; i < CARD_SET_COUNT; i++) {
		if (!CARD_SETS[i].id[0] || !CARD_SETS[i].dir[0] || !CARD_SETS[i].name[0])
			ok = 0;
		/* The directory goes into a path. A separator in it would build a
		 * path nobody meant. */
		if (strchr(CARD_SETS[i].dir, '/') || strchr(CARD_SETS[i].dir, '\\')) ok = 0;
	}
	ck(ok, "every set has a non-empty id, dir and name, and no separators");

	/* Ids and names must be unique - one is what gets written down and the
	 * other is what gets read off the row. Directories must NOT have to be:
	 * a preset is art and presentation together, so two of them drawing the
	 * same folder a different way is the point, not a mistake. */
	for (i = 0, ok = 1; i < CARD_SET_COUNT; i++)
		for (j = 0; j < i; j++) {
			if (!strcmp(CARD_SETS[i].id, CARD_SETS[j].id)) ok = 0;
			if (!strcmp(CARD_SETS[i].name, CARD_SETS[j].name)) ok = 0;
		}
	ck(ok, "no two sets share an id or a name");

	printf("choosing one by id:\n");
	ck(cards_index("fancy") == 1, "a known id selects its set");
	ck(cards_index("classic") == 0, "so does the default");

	/* The setting outlives the directory. A set that is removed, or a card
	 * written by a build that had one more, must not leave the shelf blank. */
	ck(cards_index("no-such-set") == 0, "an unknown id falls back to the default");
	ck(cards_index("") == 0, "so does an empty one");
	ck(cards_index(NULL) == 0, "and so does none at all");

	printf("gamelist layouts:\n");
	ck(GAMELIST_COUNT == 3, "three layouts");
	ck(!strcmp(GAMELISTS[0].id, GAMELIST_DEFAULT), "the first is the default one");
	ck(!GAMELISTS[0].list, "which is the coverflow the shelf has always been");
	ck(GAMELISTS[1].list && GAMELISTS[1].meta, "Detailed List shows the facts");
	ck(GAMELISTS[2].list && !GAMELISTS[2].meta, "Art List does not");
	ck(gamelist_index("artlist") == 2, "a known id selects its layout");
	/* Same rule as the themes: the setting outlives what it names. */
	ck(gamelist_index("vertical") == 0, "a stored Vertical reads as Coverflow");
	ck(gamelist_index(NULL) == 0, "and so does none at all");
	ck(gamelist_step(2, 1) == 0, "stepping wraps");
	ck(gamelist_step(0, -1) == GAMELIST_COUNT - 1, "in both directions");

	printf("stepping through them:\n");
	ck(cards_step(0, 1) == 1, "forward");
	ck(cards_step(CARD_SET_COUNT - 1, 1) == 0, "and wraps at the end");
	ck(cards_step(0, -1) == CARD_SET_COUNT - 1, "back wraps too");
	for (i = 0, ok = 1; i < CARD_SET_COUNT; i++) {
		int k = cards_step(i, 1);
		if (k < 0 || k >= CARD_SET_COUNT || k == i) ok = 0;
	}
	ck(ok, "a step always lands on a different, real set");
}

/* A shelf's Layout row: its values, and what each draws (plorpos-b94k.65). */
static void shelf_layouts(void)
{
	static const char *const want[] = { "Default", "Detailed List", "Art List", "Coverflow" };
	int own = 0, i, global;

	printf("a shelf's own Gamelist Layout:\n");
	ck(SHELF_GL_COUNT == 4, "four values");
	for (i = 0; i < SHELF_GL_COUNT; i++, own = shelf_gl_step(own, 1)) {
		ck(!strcmp(shelf_gl_name(own), want[i]), "Default, Detailed List, Art List, Coverflow");
		for (global = 0; global < GAMELIST_COUNT; global++) {
			int k = shelf_gl_index(own, global);

			ck(own ? !strcmp(GAMELISTS[k].name, want[i]) : k == global,
			   "Default follows UI Settings, the others override it");
		}
		if (own) ck(shelf_gl_find(GAMELISTS[shelf_gl_index(own, 0)].id) == own, "its id reads back");
	}
	ck(own == 0 && shelf_gl_step(0, -1) == SHELF_GL_COUNT - 1, "steps wrap both ways");
	ck(shelf_gl_find("vertical") == 0 && shelf_gl_find("") == 0 && shelf_gl_find(NULL) == 0,
	   "an unknown id is Default");
}

int main(void)
{
	off_state();
	scanning_state();
	scanned_state();
	connected_state();
	strength_words();
	respects_max();
	tortos_menu_offline();
	tortos_menu_online();
	wifi_row_wording();
	system_menu();
	auto_off_words();
	cursor_reaches();
	slots();
	save_slot();
	load_slot();
	card_sets();
	shelf_layouts();
	step_terminates();
	window_returns();
	what_scrolls();
	info_rows();
	game_overrides();
	ingame_rows();
	p8_rows();
	native_rows();
	audio_row();
	if (fails) { printf("\n%d menu check(s) failed\n", fails); return 1; }
	printf("\nok: menus contain what they should\n");
	return 0;
}
