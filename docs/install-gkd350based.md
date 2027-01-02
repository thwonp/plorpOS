# Installing plorpOS on the GKD 350H Ultra

Starting in plorpOS 2.0, GKD 350H Ultra is built on top of BasedOS, while
earlier builds were built over stock ROCKNIX.

BasedOS installs beside the GKD's stock ROCKNIX and leaves it unchanged. You
can start ROCKNIX for one boot, switch BasedOS off, or remove it.

You need:

- the GKD, charged above 30% or plugged in
- a microSD card for plorpOS, FAT32 or exFAT
- **`plorpOS-v<version>-gkd350based.zip`** from
  [plorpOS releases](https://github.com/thwonp/plorpOS/releases/latest)
- for step 1, a computer, phone or tablet with an SSH app, or a spare SD card
- recommended: a card of 8 GB or more that can be erased, for a backup

**Already on plorpOS 2.0 or later?** See [Updating plorpOS](#updating-plorpos).

**Already on plorpOS for ROCKNIX?** Follow the same steps. Your card keeps its
games, saves and settings; step 2 says what to change on it.

### 1. Install BasedOS

Take the plorpOS card out and turn the GKD on. Its stock menu starts. Then use
**one** of these:

**Over Wi-Fi**

1. On the GKD, press START > **Network Settings**. Turn on Wi-Fi and SSH, join
   your network and note the **IP address**.
2. On your computer, phone or tablet, connect with SSH: `ssh root@` and that
   address, such as `ssh root@192.168.0.55`. The password is empty: press Enter.
3. Paste this and press Enter:

   ```sh
   U=https://github.com/theycallmeboxy/BasedOS/releases/download/v0.1.0-rc.2/basedos-setup.sh; (curl -fsSL -o /tmp/basedos-setup.sh "$U" || wget -O /tmp/basedos-setup.sh "$U") && sh /tmp/basedos-setup.sh
   ```

**With a spare SD card**

1. Unzip
   [`basedos-setup-card-v0.1.0-rc.2.zip`](https://github.com/theycallmeboxy/BasedOS/releases/download/v0.1.0-rc.2/basedos-setup-card-v0.1.0-rc.2.zip)
   onto the card (FAT32 or exFAT).
2. Turn the GKD off, put the card in and turn it on.
3. Open **Ports** and start **BasedOS Setup**.

**Then, either way**

1. Choose **Install BasedOS on the eMMC**.
2. It offers a **recovery card**, a backup of the GKD. Recommended: it takes 5
   to 25 minutes and erases the card you use.
3. Confirm when it asks: type the word it shows or, on the GKD, press A, B, X,
   Y in that order.
4. When setup is done, turn the GKD off and take the card out.

Need more help? See
[BasedOS's guide](https://github.com/theycallmeboxy/BasedOS/blob/main/docs/user-guide.md#setup-methods).
Use the command or zip above, not the guide's: plorpOS needs BasedOS
v0.1.0-rc.2 or newer.

### 2. Prepare the card

Copy everything inside the zip to the root of the plorpOS card, replacing what
is there.

From plorpOS on ROCKNIX, first rename the card's `plorpOS/` (or `TortOS/` on a
1.9.x card) to `plorpOS-old/`, then copy. Delete `plorpOS-old/` once
everything works.

- Settings, saves, play time and achievements (`.userdata/`, `Saves/`) carry
  over.
- Join Wi-Fi and pair Bluetooth headsets again: BasedOS doesn't see ROCKNIX's
  settings.
- The three folders on the GKD's `system.d` share can stay. The first boot
  removes the old build's `launch.sh`, so ROCKNIX (Start at power-on) starts
  EmulationStation.

### 3. Boot

Put the card in and turn the GKD on: the GameKiddy logo, plorpOS's logo, then
the shelf. From the second boot on it is plorpOS's logo from the start
([Boot logo](#boot-logo)).

# Device specific notes for the GKD 350H Ultra

### Base system

plorpOS runs on [BasedOS](https://github.com/theycallmeboxy/BasedOS): the GKD's own
kernel, drivers and firmware, without ROCKNIX's userland or a compositor.

Hold a button while turning the GKD on (the logo labels them):

| Hold | Does |
|---|---|
| **Start** | starts ROCKNIX for this boot only |
| **Select** | maintenance mode: Wi-Fi and SSH on, and a menu to start ROCKNIX once, update BasedOS (from the card or over Wi-Fi), disable BasedOS, uninstall it, restart or power off |

- Disabling or uninstalling BasedOS asks for A, B, X, Y in that order. Once
  disabled, ROCKNIX's Ports > **BasedOS Manager** enables it again.
- If BasedOS fails to start three times in a row, the GKD starts ROCKNIX. Run
  setup from ROCKNIX and choose **Repair BasedOS**.

### Controls

- Home + volume = brightness.

### Display

- **Display Mode** adds **Integer Overscale** (the next whole size, edges
  cropped) for the square screen.

### SSH

**Network Services > SSH** (off on a fresh card). No Samba.

- Log in as `root`, password `plorpos`. Change it with `passwd`; plorpOS keeps
  yours.
- Maintenance mode uses the same login.

### Tailscale

Only plorpOS's own traffic uses the tailnet (the kernel has no tunnel driver).

- Muse+ streams, Plex, Audiobookshelf, podcasts and plorpOS's other web
  requests go through it.
- Other tailnet devices can still reach the GKD: SSH and the Syncthing web
  page.
- Anything else on the GKD can't reach tailnet devices: SSH or ping from the
  GKD, Syncthing with a tailnet-only device, ports.

### Nintendo DS

Shared DS controls: [guide](guide.md#nintendo-ds).

- Layouts: **Overlay**, **Offset** (one screen big, one small), **Even Split**,
  **Single Screen**. **Screen Layout** hotkey: MENU + X by default.
- The stick moves a stylus cursor over the bottom screen; R2 touches. The
  cursor hides after 2 s still.

### Nintendo 64, Dreamcast and PSP

Shared notes: [guide](guide.md#nintendo-64). Bonus systems: most games run at
full speed, the heaviest may not. No rewind.

- While an N64 game runs, the GPU is held at its top clock; it is released
  when the game quits.
- **Resolution** (game shelf X menu > Game Overrides, or shelf menu > Defaults) steps down for speed.

### Native PICO-8

1. Copy `pico8_64` and `pico8.dat` from PICO-8's **Raspberry Pi** download
   into `Bios/`.
2. PICO-8 shelf menu > **Core** > **Pico-8 Native** (fake-08 is the default).
3. **Splore** is the first entry on the PICO-8 shelf. It needs Wi-Fi.

No rewind on native PICO-8.

### Ports

The **Ports** shelf opens with **PortMaster**. Run it on Wi-Fi; ports install
to `Roms/Ports/`. 64- and 32-bit ports both work. A port is `Name.sh` plus a
`Name/` folder, so you can also copy them on. A copied port that needs a
runtime downloads it at its first start: do that on Wi-Fi (the screen stays
black meanwhile). Support is unofficial: report problems to plorpOS, not the
PortMaster team. How ports run: [how-it-works](how-it-works.md#ports).

- Qt6 ports (Dust Racing 2D) draw sideways.
- A 32-bit port that plays sound straight to the hardware (no SDL or OpenAL)
  is silent.

### Boot logo

There are two:

- **`boot-logo.bmp.gz`** on the card's root, shown while plorpOS starts.
  Delete it to see BasedOS's own screen.
- **The one at power-on**, on the GKD. The GameKiddy logo is kept beside it. To
  put it back, over SSH:

  ```sh
  rm /mnt/SDCARD/plorpOS/gkdb/bootlogo.bmp.gz
  mount -o remount,rw /boot
  cp /boot/.backup/logo_mini_plus.bmp.gz.stock /boot/.backup/logo_mini_plus.bmp.gz
  mount -o remount,ro /boot
  ```

A plorpOS update brings both files back: delete them again after updating.

# Adding Content

| Folder | What |
|---|---|
| `Roms/<System>/` | games, one folder per system ([Supported systems](https://github.com/thwonp/plorpOS/blob/main/README.md#supported-systems)) |
| `Bios/` | BIOS files, loose |
| `Music/` | albums, one folder each |
| `Audiobooks/` | books |
| `Videos/Movies/`, `Videos/TV Shows/` | videos ([names](guide.md#video)); not over Over The Hare |

### Copy them to the card

Put the card in a computer and copy into the folders above.

### Over Wi-Fi

Join a network under **MENU > Wi-Fi**. Then **MENU > Network Services > Over
The Hare** shows an address and a PIN. Open the address in a browser, enter
the PIN and drag files into their folders. See the [guide](guide.md).

# Updating plorpOS

Settings, saves, play time and achievements (`.userdata/`, `Saves/`) are kept
either way.

### Over Wi-Fi

1. **MENU > Network Services > Check for update.**
2. Confirm the download, then the restart. If the new version won't start, the
   old one comes back.

Details: [guide](guide.md#check-for-update).

### By hand

1. Unzip `plorpOS-v<version>-gkd350based.zip`.
2. Copy its contents onto the card, replacing what is there.

### BasedOS

plorpOS 2.1 also runs on the older BasedOS for plorpOS
(`v0.0.1-pre.8.plorpos.1`), so this update is recommended, not required.
plorpOS no longer needs its own BasedOS: updates now come from BasedOS itself.

**Update plorpOS to 2.1 first**, and start it once. With an older plorpOS,
the new BasedOS sets the SSH password to `root`.

This update replaces the files the GKD starts from. BasedOS recommends a
recovery card first: run setup (step 1 above) and choose **Make a recovery
card**.

From `v0.0.1-pre.8.plorpos.1`:

1. Download the `.based` file from the
   [BasedOS release](https://github.com/theycallmeboxy/BasedOS/releases/tag/v0.1.0-rc.2) and change its ending
   to `.bosupd`. Put it on the card's root.
2. Charge the GKD to 30% or more. Turn it off, then hold **Select** while
   turning it on.
3. Choose **Install update** and confirm. It restarts twice: keep it on until
   the shelf is back.

Later updates, from 0.1.0 on: once plorpOS is up to date, **Check for update**
also offers the BasedOS version we have approved. Charge to 50% or plug in
first. It installs during the restart: leave it on.

Or hold **Select** at power-on > **Update BasedOS**, then

- **Install from SD card**: the release's `.based` file on the card's root, or
- **Install from OTA (release)**: over Wi-Fi. **OTA (preview)** also offers
  test versions.

Or run the new release's setup from ROCKNIX and choose **Update to BasedOS**.

#### Going back

Versions before 0.1.0 can't be installed from the card any more. Start ROCKNIX
(hold **Start** at power-on), run the setup of the
[old release](https://github.com/thwonp/BasedOS/releases/tag/v0.0.1-pre.8.plorpos.1)
and choose **Repair BasedOS**. This way is untested; the recovery card also
brings the old version back.

# Removing plorpOS

### Steps

1. Hold **Select** at power-on and choose **Uninstall BasedOS**, or run setup
   from ROCKNIX and choose **Uninstall BasedOS**.
2. ROCKNIX is as it was. plorpOS's boot logo stays until you put the GameKiddy
   one back ([Boot logo](#boot-logo)).

# FAQ

### It says "Waiting for a card with a frontend"

The card has no `System/launch_frontend.sh`. Copy the zip's contents to its
root.

### plorpOS keeps closing

After five quick failures BasedOS shows a screen saying so. Hold **Select**
there for a second for maintenance mode, which has Wi-Fi and SSH. The log is
`.userdata/gkd/logs/tortos.log` on the card.

### The GKD starts ROCKNIX

BasedOS failed to start three times, or was disabled. If Ports > **BasedOS
Manager** offers **Enable BasedOS**, use that. Otherwise run setup from ROCKNIX
and choose **Repair BasedOS**.
