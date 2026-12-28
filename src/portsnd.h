/* SPDX-License-Identifier: MIT */
/* A PortMaster port's sound on the Bricks and Zeros (plorpos-lxzb.55).
 *
 * A port opens "default" itself, whenever it likes, and cannot ask outgate.h.
 * So it gets a /dev/snd of its own, in its own mount namespace: the codec's
 * nodes, and a USB DAC's only while that DAC has the launcher's level. A DAC
 * it may not have is not there for alsa-lib. "default" is the DAC then and the
 * codec otherwise, by an ALSA config that is read anew at each open. */
#ifndef PORTSND_H
#define PORTSND_H

#include <stdbool.h>

/* The config, last in the port's ALSA_CONFIG_PATH. */
#ifndef PORTSND_CONF
#define PORTSND_CONF "/tmp/plorpos-port-asound.conf"
#endif

/* Before the port starts: the codec alone. False: it must not be started. */
bool portsnd_begin(void);
/* Each tick: the DAC the port may open (aout_state.usb_sink), or NULL. */
void portsnd_follow(const char *dac);
void portsnd_end(void);

/* In the forked child, before exec: into the port's own /dev/snd, if one was
 * begun. System calls only. False: it could be heard on a DAC; do not exec. */
bool portsnd_enter(void);

#endif
