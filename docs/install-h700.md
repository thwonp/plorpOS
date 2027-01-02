# Installing plorpOS on an Anbernic H700 (RG SP, RG34xxSP, RG35XX H, RG35XX SP, RG28XX)

One zip runs on the **RG SP**, **RG34xxSP**, **RG35XX H**, **RG35XX SP** and
**RG28XX**. You need the device, one or two microSD cards and a computer.

One card is simplest: plorpOS goes on BaseOS's own storage partition. With two
cards, games and plorpOS live on the second card and BaseOS stays alone on the
first.

### 1. BaseOS on the first card (TF1)

Write the latest stable [BaseOS](https://github.com/pvaibhav/BaseOS/releases)
for your model to a card, as BaseOS's instructions say. Latest stable BaseOS
should work. This release was tested against
[1.7.2](https://github.com/pvaibhav/BaseOS/releases/tag/v1.7.2) on the RG35XX
SP and [1.4.0](https://github.com/pvaibhav/BaseOS/releases/tag/v1.4.0) on the
others (the RG28XX against 1.5.4).

Put it in the slot marked **TF1** and turn the device on once. It grows its
storage, then says there is no frontend. Turn it off.

### One card

Put the TF1 card back in the computer. It shows a drive named **BASEOS**: unzip
`plorpOS-v<version>-h700.zip` and copy everything inside it to the root of
that drive. `System/` must be at the top level. Put the card back in TF1 and
turn the device on. Skip steps 2-4.

### 2. Format the second card (TF2)

FAT32 or exFAT, with a **Master Boot Record** partition scheme, not GPT. BaseOS
reads only the first partition, and a GPT card from a Mac starts with a hidden
EFI one. On a Mac: Disk Utility, *View > Show All Devices*, and erase the card
itself, not its volume.

### 3. Copy the zip onto it

Unzip `plorpOS-v<version>-h700.zip` and copy everything inside it to the root of
the card, not into a folder. `System/` must be at the top level.

### 4. Boot

Put the card in the slot marked **TF2** and turn the device on. BaseOS starts
plorpOS in a few seconds.

# Device specific notes for the H700s

### Base system

plorpOS is the frontend for [BaseOS](https://github.com/pvaibhav/BaseOS), by
Prashant Vaibhav. BaseOS lives on TF1 and starts the frontend it finds on TF2,
or on its own BASEOS partition with one card. plorpOS does not include or
change BaseOS.

### Models

| Model | Screen | Sticks | Lid | `<device>` folder |
|---|---|---|---|---|
| RG SP | 720x480 | none | yes | `rgsp` |
| RG34xxSP | 720x480 | two | yes | `rg34xx` |
| RG35XX H | 640x480 | two | no | `rg35xx` |
| RG35XX SP | 640x480 | none | yes | `rg35xx` |
| RG28XX | 640x480 (portrait panel, turned) | none | no | `rg28xx` |

Saved Wi-Fi networks (with passwords) are in
`.userdata/<device>/wpa_supplicant.conf` on the plorpOS card, logs in
`.userdata/<device>/logs/`.

The RG28XX has no Wi-Fi or Bluetooth of its own: plug in a USB dongle (below).
plorpOS sets its panel to 60 Hz (from 57.7), so games run at full speed.

### Controls

- **Brightness:** hold Menu and press Volume +/-.
- **Lid:** closing it sleeps, like a tap of POWER; opening wakes from that
  sleep. After it has gone on into deep sleep, only POWER wakes it.
- Two-stick models: left stick = d-pad. Right stick and stick clicks are free
  for hotkeys (game menu > Hotkeys).

### Clock

The clock sets itself from the network while Wi-Fi is on. A new device without
Wi-Fi starts at 1970: set **System Settings > Date & Time**, or secure
downloads (Splore's carts, for one) fail.

### USB DACs

Work on every model. Older BaseOS on the RG35XX H and RG35XX SP has no USB
audio driver, so plorpOS loads its own at start.

### USB Wi-Fi and Bluetooth dongles

Plug one in with a USB-C OTG adapter, at boot or later. Set it up under
**MENU > Wi-Fi** or **MENU > Bluetooth**. It reconnects after sleep and after a
replug. Models with built-in radios keep using those.

| Chip | Known dongles | Tested |
|---|---|---|
| Realtek RTL8188EUS (Wi-Fi, 2.4 GHz) | TP-Link TL-WN725N | yes |
| CSR8510 A10 (Bluetooth) | generic "CSR 4.0" dongles | yes |
| Realtek RTL8188CU/FU, 8192CU/EU/FU, 8723AU/BU, 8710BU | | no |
| Realtek RTL8811AU/8821AU, 8812AU, 8811CU/8821CU, 8812BU/8822BU | TP-Link Archer T2U Nano, T3U | no |
| Ralink RT2870/3070/3572/5370, MediaTek MT7601U | | no |
| Atheros AR9271 | TP-Link TL-WN722N v1 | no |
| Realtek USB Bluetooth (RTL8761B and others) | | no |

The RG28XX has one USB-C port: with a dongle in, `adb` is off. Unplug it and
reboot to get `adb` back.

### Nintendo DS

Shared DS controls: [guide](guide.md#nintendo-ds).

- Most games need no BIOS.
- **Layouts:** **Overlay** (one screen fills the display at 4:3, the other 80%
  opaque over its bottom-right corner), **Single Screen** (full height),
  **Hybrid** (one screen at 2x, the other in the width left at its right).
- **Display**: **Aspect** (4:3, default), **Stretch** (RG SP and RG34xxSP
  only) or **Integer** (2x, 512x384).
- **Stylus, no-stick models:** bind **Stylus Mode** (d-pad moves a cursor,
  shown while the bottom screen is up) and **Stylus Tap** (hold to touch) in
  Hotkeys.
- **Stylus, two-stick models:** the right stick (see guide).
- The heaviest 3D scenes skip drawing a frame instead of slowing down (from
  [slotPlus](https://github.com/nelynes/slotPlus)). Golden Sun: Dark Dawn still
  runs a few percent slow in its busiest stretches.
- No rewind (each state is about 6 MB). Nor on the Saturn (10 MB), the
  Nintendo 64, the Dreamcast or the PSP.

### Nintendo 64, Dreamcast and PSP

Shared notes: [guide](guide.md#nintendo-64). Bonus systems: most games run at
full speed, the heaviest may not (heavy N64 scenes about 54-56 fps, Sonic
Adventure 2 about 54-57 on the Dreamcast, God of War on the PSP about half
speed).

- The first N64 game on a card builds its graphics programs: about 9 seconds
  of black screen before the first picture, and it runs a little slower for the
  first minute. After that they load from the card's `.userdata/` (not synced).
- Dreamcast runs at 640x480; **Resolution** has 320x240 and 960x720.
- The RG SP, RG35XX SP and RG28XX have no sticks: bind **D-pad as Stick** in
  [Hotkeys](guide.md#hotkeys) for N64, Dreamcast and PSP games.

### Ports

The **Ports** shelf (last) opens with **PortMaster**. Run it on Wi-Fi; ports
install to `Roms/Ports/`. A port is `Name.sh` plus a `Name/` folder, so you can
also copy them on. A copied port that needs a runtime downloads it at its first
start: do that on Wi-Fi (the screen stays black meanwhile). Support is
unofficial: report problems to plorpOS, not the PortMaster team. How ports run:
[how-it-works](how-it-works.md#ports).

- Some ports need the game's own files (Downwell wants your GOG installer or
  Steam `data.win`). Put them where the port's page says.
- Some download a runtime the first time (Java for Mindustry, about 47 MB).
  Do that on Wi-Fi.
- First launches can be slow: Balatro about 30 s, Mindustry about 20 s.
- 32-bit (box86) ports such as Shovel Knight run.
- Ports built for a 720 px panel crop on the 640 px models. Apotris: switch its
  screen shape from 3:2 to 4:3 in its settings.
- Ports that need a stick (Mindustry) can't be played on the RG SP, RG35XX SP or
  RG28XX. On the RG35XX H the sticks and L3/R3 reach ports as a gamepad's.

### Native PICO-8

PICO-8 is sold by Lexaloffle and not included. fake-08 plays carts without it.

1. From the **Raspberry Pi** download, copy `pico8_64` and `pico8.dat` into
   `Bios/`.
2. PICO-8 shelf menu > **Core** > **Pico-8 Native** (the same row switches
   back).
3. **Splore** is the shelf's first entry while `Bios/pico8_64` is there. It
   needs Wi-Fi.

No rewind.

### adb (developers)

BaseOS offers `adb`, but only with a USB-A to USB-C cable attached before the
device is turned on. A USB-C to USB-C cable from a USB-C-only computer does
nothing.

# Adding Content

| Folder | What |
|---|---|
| `Roms/<System>/` | games, one folder per system (named as in `plorpOS/systems.cfg`) |
| `Bios/` | BIOS files, loose ([which ones](../README.md#supported-systems)) |
| `Music/` | albums, one folder each |
| `Audiobooks/` | books |
| `Videos/Movies/`, `Videos/TV Shows/` | videos ([names](guide.md#video)); not over Over The Hare |

### Copy them to the card

Put the plorpOS card (TF2, or TF1 with one card) in a computer and copy into the folders above.

### Over Wi-Fi

Join a network under **MENU > Wi-Fi**. Then **MENU > Network Services > Over
The Hare** shows an address and a PIN (new every time). Open the address in a
browser, enter the PIN and drag files into their folders. They are on the shelf
when you leave the screen. See the [guide](guide.md).

# Updating plorpOS

Settings, saves, play time and achievements (`.userdata/`, `Saves/`) are kept
either way.

### Over Wi-Fi

1. **MENU > Network Services > Check for update.**
2. Confirm the download, then the restart. The update installs during the
   restart. If the new version won't start, the old one comes back.

Details: [guide](guide.md#check-for-update).

### By hand

1. Unzip `plorpOS-v<version>-h700.zip`.
2. Copy its contents onto the plorpOS card, replacing what is there.

### BaseOS

**Over Wi-Fi:** once plorpOS is up to date, **Check for update** also offers the
BaseOS version we have approved. Charge to 50% or plug in first.
If you are on BaseOS 1.2.1 or older, it may offer nothing: update by hand.

**By hand:** put the `.bosupd` file for your model on the root of the plorpOS
card and restart.

BaseOS installs it during the start, restarts by itself and deletes the file.
This takes a few minutes: leave it on. plorpOS, games and saves are not touched.

# Removing plorpOS

### Steps

Delete `System/` and `plorpOS/` from the plorpOS card. BaseOS then says there is no
frontend, as before.

# FAQ

### It says ADD FRONTEND TO SD CARD

BaseOS did not find `System/`. Check that `System/` is at the root of the card
(or the BASEOS drive), not inside a folder, and that a second card is Master
Boot Record (not GPT).

### I have a 1.9.x card (`TortOS/`). How do I update?

Update by hand. The first start moves anything in `TortOS/` that `plorpOS/`
lacks (your PICO-8 files, say) and deletes the rest.

### What does the zip put on the card?

```
System/       the frontend hook BaseOS looks for (launch_frontend.sh)
plorpOS/      the launcher, its cores and settings
Roms/  Saves/  Bios/  Music/  Audiobooks/  Videos/
INSTALL.md    this guide
```

`Saves/` has a folder per console, ready for saves from another device.
