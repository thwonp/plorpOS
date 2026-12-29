/* SPDX-License-Identifier: MIT */
/* Private to platform.c and the device file built with it (platform_brick.c).
 * Not for the rest of the launcher: that talks to platform.h.
 *
 * platform.c holds what every device shares - the diatom socket, the level
 * state behind the OSD and its nudges, the power key while a game runs. The
 * device file drives the hardware under it. These are the names that cross
 * between the two. */
#ifndef TORTOS_PLATFORM_DEV_H
#define TORTOS_PLATFORM_DEV_H

#include <signal.h>
#include <stdbool.h>
#include <sys/types.h>

#include "platform.h"

/* Defined in platform.c, opened and read by the device file too. */
extern int fd_power;                         /* -1 when the device has none */

/* Menu as the Brick and the GKD read it: a press, turned here into what the
 * H700 and the Rotate already do - a tap on release unless another button
 * went with it, and the game switcher when held alone SWITCHER_HOLD_MS
 * (plorpos-gl5.4). down[IN_MENU] stays the key's level, so chords still see
 * it held. Called at the end of plat_input_poll; reset by plat_input_flush
 * with whether Menu is down right then (a held one is spent). */
void menu_filter(in_state *st);
void menu_filter_reset(bool held_now);
/* START alone (shortcut.h), which set_btn watches: plat_input_flush threw the
 * queue away, or a press read elsewhere is replayed to this screen. */
void start_flushed(void);
void start_replayed(void);
extern volatile sig_atomic_t g_terminating;
/* One line to the resident emulator; false when it is not connected. */
bool dsend(const char *fmt, ...);

/* Press or release one button: `pressed` on the edge, `down` while held. */
void set_btn(in_state *st, in_button b, bool down);
/* The same for a press that is no button's: a finger's A stays A whatever
 * Swap A and B in Menus says (abswap.h). */
void set_btn_as(in_state *st, in_button b, bool down);

/* The level state and its hardware, defined by the device file. mixer_fd and
 * disp_fd read >= 0 when the levels can be changed at all. */
extern int mixer_fd, disp_fd;
extern int cur_vol, cur_bright;
int  clampi(int v, int lo, int hi);
void levels_save(void);
void apply_volume(int v);
/* PipeWire: true once after the sound went to a new DAC or headset. The level
 * is the output's from then on, plat_sink_level (plorpos-lxzb.44). */
bool sink_new(void);
#ifdef PLATFORM_RGDS
int rgds_out_limit(void);
#endif
void apply_brightness(int b);
void backlight_off(void);
/* Forget what was remembered about the jack and the mute switch - called when
 * input ownership comes back from a game (plat_resident_wait). */
void jack_forget(void);
void mute_forget(void);
/* capacity + status from a /sys/class/power_supply/<node> directory. */
/* true: a resident game is about to own the screen; false: it handed it back.
 * Under a compositor the launcher's window has to get out of its way. */
void screen_yield(bool to_game);
/* The launcher sent STOP and the game's EXIT has not come yet (platform.c). */
bool plat_resident_stopping(void);
/* The resident Diatom's pid, from the socket's peer; -1 if none. */
pid_t diatom_pid(void);
bool battery_read(const char *dir, int *pct, bool *charging);
/* true: that power_supply directory says online 0. */
bool supply_offline(const char *dir);
/* Up to ms for a POWER press (1) or release (0) on fd_power; platform.c. */
bool power_key_within(int ms, int value);
#if defined(PLATFORM_H700)
/* The RG SP's lid, on the PMIC's input node beside POWER: closing presses
 * KEY_INSERT, opening KEY_DELETE, each held about a second (measured
 * 2026-10-06). Closing is a POWER tap; opening wakes a light sleep - a deep
 * one only POWER can end, BaseOS's Super Standby leaves the lid out. */
#define LID_CLOSE_KEY 110
#define LID_OPEN_KEY  111
#endif
/* The node Menu arrives on and its key code, for plat_run's on_menu;
 * device file. -1 when the device does not offer it there. */
int  menu_key(int *code);
/* The node the volume keys (KEY_VOLUMEUP/DOWN) arrive on, for plat_run;
 * -1 when the device does not offer it there. */
int  levels_fd(void);
/* Whether Home is held now, which makes the volume keys brightness keys. */
bool levels_alt(void);
/* A level key on menu_key's node: +1 or -1, *bright saying which level; 0
 * for any other key. For a device whose level keys share the pad's node. */
int  levels_key(int code, bool *bright);
/* Take a frozen child's window off the screen for plat_run's menu. While it
 * is hidden the pad is the launcher's alone, so what is pressed in the menu
 * is not replayed to the child when it thaws. false: this device cannot, and
 * Menu ends the child instead. */
bool child_hide(pid_t pid);
/* Give the pad back, and with `show` put the window back fullscreen. */
void child_restore(pid_t pid, bool show);
/* Silence a child's sound stream, or let it be heard: plat_run's on_tick.
 * Cheap to call every tick - it acts on a change, and on the first call for
 * a pid whatever it asks, because the sound server remembers a mute by
 * program name and a new run can start out muted. */
void child_quiet(pid_t pid, bool on);
#if defined(PLATFORM_RGDS)
/* The window of plat_beside_start's player: sway's rules for it, before it is
 * there; onto the secondary, over ours (false: not mapped yet); and after it. */
void rgds_beside_rules(void);
bool rgds_beside_place(void);
void rgds_beside_gone(void);
#endif

#endif
