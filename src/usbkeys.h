/* SPDX-License-Identifier: MIT */
#ifndef USBKEYS_H
#define USBKEYS_H

#include <stdbool.h>

/* A USB DAC's or USB headset's own keys (plorpos-j0b5.1): next, previous and
 * play/pause go to Muse as a Bluetooth headset's do; volume steps the level
 * as the device's keys do, unless `volume` is false (a game holds it). */
void usbkeys_poll(bool volume);

#endif
