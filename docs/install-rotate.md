# Installing plorpOS on the RG Rotate

You need the Rotate, a microSD card (8 GB or more) and a computer. plorpOS runs
from the card on [base618](https://github.com/thwonp/base618) (Armbian, Debian
trixie). Android (stock or GammaOS) stays on the device: with the card out, it
starts Android as before.

### 1. Flash the SPL (once per unit)

The Rotate only starts a card with base618's SPL in its boot loader slot. Get
`base618-v0.2-spl.zip` from
[base618's v0.2 release](https://github.com/thwonp/base618/releases/tag/v0.2).
Only `splloader` (boot0) is written; `splloader_bak` keeps the unit's own SPL.
Skip this step if the unit already runs base618. Pick one way:

- **From GammaOS** (adb on any PC, USB debugging on):
  ```sh
  adb root
  adb push spl-cm4.img flash-spl-android.sh /data/local/tmp/
  adb shell sh /data/local/tmp/flash-spl-android.sh
  adb pull /sdcard/base618-spl-backup
  ```
  Keep the pulled backup.
- **From stock or GammaOS, Linux over USB:** get `spl-flasher.zip` from
  [beebono's ROCKNIX-T618 release](https://github.com/beebono/distribution/releases/tag/beta-20260818)
  and unzip it next to the `base618-v0.2-spl` folder, then:
  ```sh
  SPD_DUMP=$PWD/spl-flasher/spd_dump-linux ./base618-v0.2-spl/flash-spl.sh spl-flasher
  ```
  Enter download mode: unplug the unit, power it off, slide the screen open,
  hold Home/Back (front, between the sticks) and plug it in. The screen stays
  dark; keep it plugged in for about a minute. USB access needs `sudo` or a udev
  rule (base618's
  [install.md](https://github.com/thwonp/base618/blob/main/docs/install.md#1-the-spl-once-per-unit)).
- **From stock or GammaOS, Windows (untested):** copy `spl-cm4.img` into
  beebono's `spl-flasher` folder and run there:
  ```bat
  spd_dump.exe --wait 300 keep_charge 1 fdl fdl1-dl.bin 0x5500 fdl fdl2-dl.bin 0x9EFFFE00 exec write_part splloader spl-cm4.img poweroff
  ```
  Then enter download mode as above. Don't use the zip's `flash-spl.bat`: it
  writes both slots.

### 2. Extract the image

Download `plorpOS-v<version>-rotate.img.xz` from
[Releases](https://github.com/thwonp/plorpOS/releases) and check it against
`SHA256SUMS`. Unpack it to `plorpOS-v<version>-rotate.img` first, with
[7-Zip](https://www.7-zip.org/) for example. Some imagers fail on `.xz` files.

### 3. Flash the image

Write `plorpOS-v<version>-rotate.img` to the card with your imager of choice
([Etcher](https://etcher.balena.io/), [Rufus](https://rufus.ie/), `dd`, etc).

### 4. Boot

Put the card in and turn the Rotate on. With a USB cable plugged in it stops at
the charging screen: hold Power to go on.

The first boot can take a minute. It copies the unit's own audio and sleep
firmware off its storage (nothing there is written), makes an exFAT partition,
`PLORPOS`, across the rest of the card and puts plorpOS on it. It shows
"plorpOS: setup complete" and powers off, once. Turn it on again.

# Device specific notes for the RG Rotate

### Swivel

Closed (screen over the buttons), the picture turns with it. System Settings:

- **Rotate (Closed)**: `nothing`, `sleep` or `open Muse+`, in a game too.
- **Rotate (Open)**: `wake only`, `main shelf`, `recents` or `resume last game`.
  Opening always wakes a sleeping Rotate.
- **Rotate Open Always Resumes Game** (on to start): with a game running,
  opening goes back to the game; only `recents` acts (the game switcher). Off,
  Rotate (Open) applies as set: `main shelf` ends the game (saved as Quit saves
  it).

No **Auto Off** row on the Rotate.

### Touch

Open or closed, touch does what the buttons do. **MENU > Controls** has a Touch
page.

| Touch | Does |
|---|---|
| tap | selects what is under it; A on the selected item |
| drag a menu or list | scrolls it, a flick coasts |
| swipe sideways on a menu row | changes its value, one step |
| swipe elsewhere | d-pad (longer moves further, a flick coasts) |
| swipe in from the left or right edge | B |
| swipe down from the top edge | Muse+ (or what **Shortcuts > Select (Top Swipe)** says), in a game too |
| swipe up from the bottom edge | game switcher (or what **Shortcuts > Menu Hold (Bottom Swipe)** says), in a game too |
| pinch two fingers together | the same; not in a DS game |
| spread two fingers apart | closes Recent games |
| long press | Y on what is under it (favorite a game) |
| two-finger tap | X on what is under it (game info) |
| three-finger tap | Menu |
| long press in a game | the in-game menu; not in a DS or PokeDaisy game |

### Buttons

- Menu held + Vol+/Vol- = brightness.
- The **side key** controls Muse+, on the shelf and in a game: tap = play/pause,
  hold = previous track, double tap = next.
- **Sleep Button Lock** also ignores the touch panel. The side key stays live.

### Display

- **Integer Overscale** (next whole size, edges cropped) is offered on top of
  Stretch, Aspect and Integer.
- DS layouts: **Overlay**, **Offset** (one screen big, one small), **Even
  Split**, **Single Screen**. **Screen Layout** hotkey: MENU + X by default.
- DS stylus: touch the bottom screen, or the d-pad (Stylus Mode). The cursor
  hides after 2 s still.
- Shared DS controls: [guide](guide.md#nintendo-ds).

### SSH

**Network Services > SSH** starts it (off on a fresh card). Log in as `root`,
password `plorpos`.

### Audio

- No 3.5mm jack, so Volume Limiter has no 3.5mm row.
- Bluetooth headsets: see the [guide](guide.md#bluetooth).

### Ports

The **Ports** shelf opens with **PortMaster**. Run it on Wi-Fi; ports install
to `Roms/Ports/`. A port is `Name.sh` plus a `Name/` folder, so you can also
copy them on. A copied port that needs a runtime downloads it at its first
start: do that on Wi-Fi (the screen stays black meanwhile). Support is
unofficial: report problems to plorpOS, not the PortMaster team. How ports run:
[how-it-works](how-it-works.md#ports).

### Limitations

- Native PICO-8 needs your own `pico8_64` and `pico8.dat` (Raspberry Pi build)
  in `Bios/`; then set the PICO-8 shelf menu's **Core** to **Pico-8 Native**.
  **Splore** (first entry on the shelf) needs Wi-Fi. No save states or rewind.
  Without the files, PICO-8 carts play on fake-08.
- No rewind on the Nintendo 64, the Dreamcast or the PSP. Heavy games may run
  below full speed ([guide](guide.md#nintendo-64)). Dreamcast runs at 640x480;
  Mesa 26 (below) made it about 11 % faster.

# Adding Content

| Folder | What |
|---|---|
| `Roms/<System>/` | games, one folder per system (see `plorpOS/systems.cfg`) |
| `Bios/` | BIOS files, loose |
| `Saves/` | saves, one folder per system |
| `Music/` | albums, one folder each |
| `Audiobooks/` | books |
| `Videos/Movies/`, `Videos/TV Shows/` | videos ([names](guide.md#video)); not over Over The Hare |

### Copy them to the card

Turn the Rotate off, put the card in a computer and copy onto the `PLORPOS`
partition.

### Over Wi-Fi

Join a network under **MENU > Wi-Fi**. Then **MENU > Network Services > Over
The Hare** shows an address and a PIN. Open the address in a browser, enter the
PIN and drag files into their folders. See the [guide](guide.md).

# Updating plorpOS

Settings and saves are kept either way.

### Over Wi-Fi

1. **MENU > Network Services > Check for update.**
2. Confirm the download, then the restart. The update installs during the
   restart. If the new version won't start, the old one comes back.

Details: [guide](guide.md#check-for-update).

### By hand

1. Unzip `plorpOS-v<version>-rotate-update.zip`.
2. Copy its `plorpOS/` folder over the one on `PLORPOS`.

### Base system

A release that changes the system underneath (the kernel, say) comes only as a
new card image: flash it (steps 2-4).

2.0 also updates the device tree so opening the swivel wakes the Rotate from
sleep. The first start after updating a 1.9.x card shows "System updated" and
restarts once by itself.

2.0.2 also updates the graphics drivers to Mesa 26.1.6 (see below). That needs
no restart of its own: it installs while the update's restart boots.

### Mesa 26 (graphics drivers)

Mesa 26.1.6 over Debian's 25.0.7: Dreamcast games run about 11 % faster
(Sonic Adventure 2 at 640x480: 52 to 58 fps) and a rare Panfrost crash is gone.
The update zip carries the ten packages (about 20 MB) and the ports' Mesa (about 4 MB).
The first start after the update installs them, a few seconds before the screen
comes up (the update's own restart is the only one). Nothing happens on the next
starts. It only touches a card whose Mesa is exactly Debian's 25.0.7. If the
install fails the card is left as it was, the reason is in
`.userdata/rotate/mesa26-update.log`, and it does not try again until you delete
`.userdata/rotate/mesa26.skip`.

**By hand** (a card that skips the update, or you want it now). In an ssh or
serial session as root, with Wi-Fi up:

```sh
apt update
apt install -t trixie-backports \
  libegl-mesa0 libgbm1 libgl1-mesa-dri libglx-mesa0 mesa-libgallium \
  libegl-mesa0:armhf libgbm1:armhf libgl1-mesa-dri:armhf libglx-mesa0:armhf mesa-libgallium:armhf
reboot
```

apt should list only those ten. Without Wi-Fi, install the debs from the update
zip's `plorpOS/rotate/mesa/` instead: `dpkg -i *_26.1.6-1~bpo13+1_*.deb` in that
folder. Check: `dpkg-query -W mesa-libgallium` shows `26.1.6-1~bpo13+1` for
arm64 and armhf, and `ls /usr/lib/aarch64-linux-gnu | grep gallium` shows
`libgallium-26.1.6-1~bpo13+1.so`. Exact steps and offline recovery:
[base618 docs/mesa-26.md](https://github.com/thwonp/base618/blob/main/docs/mesa-26.md).

**Going back:** the update does not carry Mesa 25.0.7. To go back to the release
before, reinstall the v2.0.1 update zip (the same steps). That puts v2.0.1's plorpOS
back; it does not touch the graphics packages, so a card that already took Mesa
26 stays on it. Ports (PortMaster) use a second Mesa of their own,
`/usr/lib/plorpos-mesa`, which the update also moves to 26.1.6; the 25.0.7 one
stays beside it on the card as `plorpos-mesa.25.0.7`.
A card flashed from a new image already
has Mesa 26.

Rebooting while the Rotate is on a charger or a computer lands on the charge
screen: hold Power to start it.

# Removing plorpOS

### Steps

1. Take the card out. The Rotate starts Android.

The SPL from step 1 stays in `splloader`; without a plorpOS or base618 card the
unit boots Android as before.

# FAQ

### What does the image put on the card?

The base618 system, then at first boot the `PLORPOS` partition:

```
plorpOS/                      the launcher, its cores and settings
Roms/  Saves/  Bios/  Music/  a folder per system in Roms/ and Saves/
```

A wiped `PLORPOS` partition is set up again at the next boot.
