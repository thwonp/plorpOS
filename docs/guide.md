# plorpOS guide

Every control, menu and setting that is the same on every device. What differs
by device is in its install guide.

# Installing

Each device has its own install guide:

- [TrimUI Brick, Brick Hammer, Brick Pro](install-brick.md)
- [Anbernic H700: RG SP, RG34xxSP, RG35XX H, RG35XX SP](install-h700.md)
- [Anbernic RG DS](install-rgds.md)
- [Anbernic RG Rotate](install-rotate.md)
- [GKD 350H Ultra](install-gkd350based.md)
- [MagicX Zero 28](install-zero28.md)
- [MagicX Zero 40](install-zero40.md)
- [Miyoo Mini Flip](install-flip.md)
- [RG Nano](install-nano.md)

BIOS files per console: the README's
[Supported systems](../README.md#supported-systems). Building it yourself:
[building.md](building.md).

macOS leaves `._name` files beside everything it copies. plorpOS skips them;
`dot_clean /Volumes/YOURCARD` removes them.

# Controls

**MENU > Controls** has all of this on the device: a page per place (moving,
the shelf, a game, Muse+, anywhere; Touch on touch screens), drawn for your
Gamelist Layout.

### Buttons

| Button | Does |
|---|---|
| **D-pad** along the row | move (systems; games on Coverflow) |
| **D-pad** the other axis | on Detailed List and Art List, move down the list; on Coverflow, jump to the previous / next initial |
| **L1/R1** | jump a screenful |
| **A** | open a system, start or continue a game |
| **B** | back |
| **X** | the game's info screen (X menu) |
| **Y** | favorite. Favorites is a shelf of its own |
| **Volume** | volume, everywhere. Held: steps after 300 ms, then about 11 a second |
| **MENU + volume** | brightness, everywhere, held the same way |
| **MENU** | a menu for where you are: the plorpOS menu (systems row), the system menu (a shelf), the in-game menu (a game) |
| **MENU** inside a menu | closes the whole menu. B goes back one screen |
| **MENU**, held 0.7 s | the game switcher. A tap still opens the menu, on release |
| **SELECT** | Muse+ from anywhere but a running game (the in-game menu included). Again to close |
| **START** | nothing, until you give it something |
| **POWER** tap | sleep: screen dark at once, suspend 10 s later. A tap wakes. In a game, the game is saved first |
| **POWER** held | save and power off |

- **System Settings > [Shortcuts](#shortcuts)** changes what START, MENU, MENU
  held and SELECT open.
- Left stick = d-pad, where there is one. Not in Nintendo 64, Dreamcast and PSP
  games, or a PlayStation game on `DualShock`: there the stick is only a stick.
- Right stick: free for hotkeys. Only games that read it see it, such as a
  PlayStation game with **Controller** on `DualShock` ([X menu](#x-menu)).
- Stick clicks: free for hotkeys. A PlayStation game on `DualShock` gets them as
  L3 and R3, unless a hotkey uses them.
- Device keys (Fn1/Fn2, Mute Switch, Home, side key, lid, swivel): see your
  install guide.

### Touch screens

RG DS, RG Rotate, Zero 40. Each install guide has the full touch table.

- Tap selects; a tap on the selected row opens it (starts the game).
- Drag to scroll a menu or list; a flick coasts.
- In a menu, swipe a row left or right to change its value, one step a swipe.
- A quick tap with two fingers = X (game details), with three = a MENU press.
- Swipe down from the top edge = SELECT (**Select (Top Swipe)** in [Shortcuts](#shortcuts)).
- Swipe up from the bottom edge = MENU held (**Menu Hold (Bottom Swipe)** there).
- Pinch two fingers together = the same as the bottom edge. Spread them apart to
  close the game switcher.
- In a game: the two edge swipes, the pinch and the three-finger tap. Not the
  pinch in a DS game on the RG Rotate and the Zero 40, where the fingers are the
  game's; the three-finger tap works there too. On the RG DS in a DS game, tap
  the top screen.
- In a game, a long press opens the in-game menu on the RG DS and the RG Rotate
  (not in a PokeDaisy game; on the Rotate, not in a DS game either).

### Game switcher

Your recent games as cards.

- Left/Right pick, **A** plays, **X** removes, **Y** favorites.
- Picking another game from inside a game ends the first (saved).

### Never sleeps on a charger

Charging or on a computer, the device never sleeps, suspends or powers off by
itself. Auto Off, Auto Sleep and suspend wait until it is unplugged. Muse+'s
Auto Screen Off still goes dark on time.

### Low battery

- At 10% a message says so, once per charge.
- At 5% (for a minute, not charging) the device powers off cleanly: the game
  is saved and resumes at the next start, as with Auto Off.
- If the battery's voltage shows it is not low, a wrong percentage does neither.
- Only while awake. A device left asleep can still run flat.

# The plorpOS menu

MENU on the systems row: Play Time, Wi-Fi, Bluetooth ([Audio](#bluetooth)),
Network Services, System Settings, UI Settings, Game Settings, Controls, About.

### Play Time

- Left/Right: all time, this year, month, week, today.
- **Y**: one row per game or per system.
- The selected row shows launches, longest session, last played, and (when
  not zero) sessions that ended in a flat battery or a crash.

### Wi-Fi

- The switch and the networks in range. **A** joins, **Y** rescans, **X**
  forgets (asked first; the connected one too).
- The footer shows the network and the device's address.
- Joining a network sets the clock from the internet.

### Network Services

| Row | Does |
|---|---|
| **SSH**, **Samba** | where the device has them: see your install guide |
| **Syncthing** | [below](#syncthing) |
| **Tailscale** | [below](#tailscale) |
| **Over The Hare** | the file server, [below](#over-the-hare). Needs Wi-Fi |
| **Check for update** | [below](#check-for-update) |

### Over The Hare

1. **MENU > Network Services > Over The Hare** shows an address and a PIN.
2. Open the address in a browser on the same network and type the PIN.
3. Drag games into their console's folder, albums into `Music/`, books into
   `Audiobooks/`, [cheat files](#cheats) into their console's folder in `Cheats/`,
   [bezels](bezels.md) into theirs in `Bezels/`.

- The PIN is new every time.
- What you sent is on the shelf when you leave the screen.
- It only works while its screen is open.
- **Tidy names**, in an album's, artist's or book's folder, puts spaces for the
  dots and underscores some downloads have, and drops the year and words like
  FLAC from the folder's name. You see every new name before anything is
  renamed. A name that is taken is skipped.
- **Rename** and **Tidy names** take along the cover, favorites, playlists, play
  counts and a book's place, speed, Timeline and bookmarks. Muse stops if it is
  playing from there.
- **Download logs** (bottom of the first page) gives one `.tar.gz` of the last
  ten boots' logs, with network, headset and account names masked.

### Tailscale

**Network Services > Tailscale** puts the device on your tailnet. Not on the
Miyoo Mini Flip.

- First time: A shows a QR code. Scan it, or open the link under it, and sign
  in. The screen closes once the device is on.
- The row then shows the tailnet address (use it for SSH).
- It signs back in by itself, reboots included. A on the row turns it off.
- Names: `plorpos-brick`, `plorpos-brickpro`, `plorpos-h700`, `plorpos-rotate`,
  `plorpos-rgds`, `plorpos-gkd`, `plorpos-zero40`, `plorpos-zero28`. A
  duplicate gets a number; rename it in Tailscale's admin console.
- MagicDNS names and subnet routes work.
- GKD: only plorpOS's own traffic uses the tailnet. See
  [install-gkd350based](install-gkd350based.md#tailscale).

### Syncthing

**Network Services > Syncthing** keeps `Saves/` in sync with your other
devices. Not on the Miyoo Mini Flip.

- On, the row shows its web page (like `192.168.0.55:8384`). Open it on the
  same network, sign in as `plorpos` / `plorpos`, add your devices and share
  Saves.
- It shares Saves only.
- It stays on across reboots until you switch it off.
- Its ID lives on the card, so a reinstall keeps it.
- Anyone on the network can sign in with that password. Switch it off on
  networks you don't trust.

### Check for update

**Network Services > Check for update** looks for a newer plorpOS on GitHub.

1. It asks before downloading.
2. It asks to restart. The update installs during the restart. **Cancel**
   installs it at the next restart instead.

- Needs free space of about four times the download; it says so if there
  isn't.
- **B** stops a download. Unpacking can't be stopped.
- Settings, saves, games and anything you added to `plorpOS/` stay.
- A card that can no longer be written still starts, with default settings, and
  nothing is saved: repair it on a computer.
- If the new version won't start, the old one comes back and leaves a note in
  `plorpOS/update-failed.log`.
- Miyoo Mini Flip: if the Miyoo logo stays for over 30 seconds, hold **POWER**
  until it turns off, then start it again.
- Full releases only, no pre-releases.
- A release that needs a new card image isn't offered: flash it (see your
  install guide).

### System Settings

| Row | Does |
|---|---|
| **Date & Time** | a row per part of the clock and one for the zone (cities, west to east; A opens the list). Left/Right, set at once, kept through a power-off. Reads `System` until you pick a zone |
| **Audio Output** | `Auto` or `Speaker`, and where Auto landed. See [Audio](#audio) |
| **Volume Limiter** | the most each output may go. See [Volume Limiter](#volume-limiter) |
| **Auto Off** | idle time before the device powers off (back where you were at next start). Setting it turns Auto Sleep to `never`, and the other way round |
| **Auto Sleep** | idle time before it sleeps, as a POWER tap. Counts only on the shelf and in menus, never during play |
| **Shortcuts** | what START, MENU and SELECT open. See [Shortcuts](#shortcuts) |
| **Swap A and B in Menus** | `on`: B confirms and A goes back (Xbox layout) on every plorpOS screen, Muse+ and the in-game menu included. Games keep their buttons (see Button Mapping). Off by default |
| **Keyboard Layout** | the on-screen keyboard's letters: `QWERTY` (the default) or `ABC`, in alphabetical order |

- Device rows (Mute Switch, USB Debugging, Sleep Poweroff, Lid Close, Rotate
  rows): see your install guide.

### Shortcuts

| Row | Opens, unless you change it |
|---|---|
| **Start** | `Off` |
| **Menu Press** | `Menu` |
| **Menu Hold** | `Switcher`. On touch screens **Menu Hold (Bottom Swipe)** |
| **Select** | `Muse+`. On touch screens **Select (Top Swipe)** |
| **Right Swipe** | RG DS only: `Videos`, or `Off`. See [On the second screen](#on-the-second-screen-rg-ds) |

- Each of the first four can be `Menu`, `Switcher`, `Muse+` or `Off`. One of
  them is always `Menu`: the last one can't be changed.
- The button that opened something closes it.
- In a game, a MENU press is always the in-game menu, and START and SELECT are
  the game's. **Menu Hold** and the two swipes do what their row says; on `Menu`
  they open the in-game menu.
- START acts when you let go of it, and only pressed alone. Screens with a use
  for START (the keyboard, the custom EQ, Scrape Systems) keep it.
- Inside Muse+, the button on `Menu` opens Muse+'s own menu. SELECT closes Muse+
  unless it is the one on `Menu`.
- **Menu Hold** on `Muse+` works from any screen. In a game, the game pauses
  under Muse+ and another hold goes back to it. Leave Muse+ any other way and
  the game ends (saved, as Save and Quit) and you land on the main shelf.

### UI Settings

| Row | Does |
|---|---|
| **UI Theme** | `Plain Jane` (a drawn card per system) or `Fancy Pants` (a photo of the console, name under it). Art is in `plorpOS/cards/` |
| **Gamelist Layout** | `Coverflow`, `Detailed List` or `Art List`, for every game shelf without its own (MENU > Layout). See [Look](#look) |
| **System Order** | `Year` (PICO-8 and Arcade first), `A-Z`, or `Maker` (Arcade, Atari, Nintendo, Sega, NEC, SNK, Sony, PICO-8, each by year). Favorites stays first, Video and Muse+ last |
| **Fonts** | below |
| **Battery Percentage** | the charge in a disc top right, green ring charging, red low. Off: only a red dot when low |
| **Visible Tiles** | which shelves have a card on the systems row: Ports, Muse+, Video, every system with games. A or Left/Right toggles; the row changes when you close the list |

- A hidden shelf's games stay in Favorites, Recents and the switcher, and
  Scrape Systems still lists it. SELECT still opens a hidden Muse+.
- **Fonts**: **Header Font** and **Body Font** pick `Fredoka`, `Josefin Sans`,
  `Quicksand`, `Lato` or `Kosugi Maru`. **Header Size** and **Body Size** go
  from `50%` to `150%` in steps of 10.
- **Kosugi Maru** is the font for Japanese (kana and kanji). With it, accented
  letters show plain (é as e).
- Sizes start at `100%`, `90%` on the RG DS, the 4:3 H700s and the Zero 28,
  `80%` on the Brick Pro.

### Game Settings

| Row | Does |
|---|---|
| **Games Auto-Resume** | `on`: a launch loads the autosave, unless the game's save file has changed since (then it starts from the save, and the old autosave goes to an empty slot). `off`: starts fresh (the autosave is still written) |
| **Rewind Speed** | `Off` (default), `1x` to `10x` |
| **Fast-Forward Speed** | `2x`, `4x` or `8x`, for both Fast Forward hotkeys |
| **Confirm Reset/Quit** | the in-game menu asks before Reset or Save and Quit |
| **Save Per-Game Overrides** | `on` (default): changes made in a game are kept for that game. Off: they last until it quits |
| **Rumble Enabled** | `on` (default): a game that rumbles shakes the motor. Greyed where there is none (motors: Bricks, H700s, RG Rotate, Miyoo Mini Flip) |
| **RetroAchievements** | below; shows the signed-in account |
| **Scraping** | below |

**RetroAchievements:**

- **Achievements Enabled**: `off`, games start without their set.
- **RetroAchievements Sign-In**: the account, or `sign in`. Reachable without
  a network.
- **Download Achievement Sets**: every game's set at once, for offline play.
  Skips cached games; counts games with nothing to earn.
- Disc systems, Dreamcast and PSP included, are recognized from `.chd`. A
  Dreamcast `.cdi` or a PSP `.cso` never finds its set.

**Scraping:**

- **Scrape Systems**: check systems (A; A on **All** checks or clears all),
  then START fetches their missing art in one run. Needs Wi-Fi.
- **ScreenScraper**: the account (covers plus year, genre, synopsis). `not in
  this build` when the build has no key.
- **Import gamelist.xml metadata**: reads `gamelist.xml` or
  `miyoogamelist.xml` from each `Roms/<system>/` for year, genre and synopsis.
  No network. **Fill in missing** or **Replace all**. Titles still come from
  file names.

### About

Version, address, battery, uptime.

# Shelves

### Look

- **Coverflow**: a row of box art.
- **Detailed List**: games in a column, the art on the right with year, genre
  and your place (`11 / 156`) under it. Up/Down move, Left/Right jump by
  letter, L1/R1 a screenful.
- **Art List**: the same, with only your place under the art.
- Favorites and Ports follow Gamelist Layout too, and any game shelf can have
  its own ([System menu](#system-menu) > Layout). Muse+ has its own.
- A on a game with an autosave continues it.

### System menu

MENU on a shelf of games. That system only.

| Row | Does |
|---|---|
| **Sort By** | `Name`, `Play Time`, `Last Played` or `Recently Added` (file date). Per system. Unknown games sort last |
| **<Shelf> Defaults** | what every game here plays with until it has its own (e.g. "Super NES Defaults") |
| **Layout** | `Default` (follows UI Settings > Gamelist Layout), `Detailed List`, `Art List` or `Coverflow`. This shelf only |
| **Reset Overrides** | on Ports only for Governor. **Reset All** on top, then a row per kind with how many games have one. Asks Yes/No. The defaults stay |
| **Scrape Shelf** | fetch this system's missing art (needs Wi-Fi) |
| **Rescan Folder** | read the card again for ROMs copied since boot (Over The Hare does it for you) |

On Favorites the menu is only Sort By and Layout.

### <Shelf> Defaults

| Row | Does |
|---|---|
| **Core** | a choice on Game Boy, Game Boy Color, Game Boy Advance, Nintendo DS (and some systems on some devices); PICO-8: fake-08 or native. Elsewhere it names the core |
| **Display Mode** | `Stretch`, `Aspect`, `Integer` (and `Integer Overscale` on square screens). Nintendo DS: **Layout** and **Display** |
| **Bezel** | a picture in the black bars around the game: `Off` (the default), `Built-in`, or [your own PNG](bezels.md). Left/Right steps, A opens the list. Not on Ports or PokeDaisy, or where the game fills the screen |
| **Shader** | Left/Right steps, A opens the list. Greyed on native PICO-8 on the Mini Flip |
| **Governor** | the CPU governor this shelf's games play at - `ondemand`, `performance` or `powersave`. Left/Right steps, A opens the list. Default `ondemand` for the 8- and 16-bit systems, Arcade, Neo Geo and PlayStation, `performance` for the rest. Measured exceptions: PlayStation is `performance` on the RG35XX family and RG SP, Nintendo DS is `ondemand` on the RG DS and Rotate, Arcade is `performance` on the GKD and Flip, and so is Neo Geo on the Flip |
| **Hotkeys** | the shelf's hotkeys, Button Mapping and [Turbo Assignments](#turbo) |
| **Palette** | Game Boy / Game Boy Color / NES: the starting palette. Left/Right steps, A opens the list. A Game Boy game on arqGBA has four: `Grayscale`, `DMG Green`, `GB Pocket`, `GB Light` |
| **Color Correction** | Game Boy Color and Game Boy Advance games, on cores that have it (PokeDaisy's Game Boy core does not): `On` draws the softer colors of the console's own screen. `Off` by default |
| **Frame Blending** | Game Boy, Game Boy Color and Game Boy Advance games, on every core but PokeDaisy: `On` mixes each picture with the one before, so things that flicker to look see-through do look see-through, as on the original screens. The downside: moving things leave a slight trail (longer on arqGBA, which also leaves a little flicker). `Off` by default |
| **Resolution**, **Edge Coverage** | under Display Mode: Dreamcast, PSP, Nintendo 64 and, on the RG DS and GKD, PlayStation (Edge Coverage: N64 only) - [below](#render-settings) |
| **Language** | Dreamcast, under Resolution: the console's language, `English` by default, or Japanese, German, French, Spanish, Italian. Only a disc that holds that language changes. From the next time you start the game; a resumed game or a save state keeps the language it was made in, so pick **Reset** in the in-game menu |
| **30 FPS Limit** | PSP, under Resolution: holds a heavy game to 30 pictures a second, so it runs closer to full speed. `Auto` (the default) does it for God of War (both), Silent Hill: Origins and Syphon Filter: Logan's Shadow; `On` for every game, `Off` for none. From the next time you start the game |
| **Frame Skip** | PSP, under 30 FPS Limit: `Off`, `1` or `2` frames left out after each one drawn. Faster in heavy games, less smooth. Leave it `Off` if the game runs at full speed, and while you go for achievements: with it on, some take longer or are missed |

Changes save at once. A game with its own value keeps it whatever the default
does later.

### X menu

X on a game:

| Row | Does |
|---|---|
| **Synopsis**, **Year**, **Genre** | once scraped; A opens the synopsis |
| **Achievements** | earned / total; A opens the list |
| **Game Overrides** | this game's own settings. On Ports, and on native PICO-8 on the Mini Flip, only Governor |
| **Rename** | the shown name, on the keyboard. The file keeps its name; a rescrape never undoes it. Empty restores the old name |
| **Get Box Art** / **Replace Box Art** | a cover for this game (needs Wi-Fi). The old one stays unless a new one is found |
| **Delete Game** | asked first. Removes the file; saves stay. On Ports, PortMaster's uninstall, saves included |

**Game Overrides** lists Core, Display Mode (Layout and Display on the DS),
Resolution, Edge Coverage, Language, 30 FPS Limit and Frame Skip (below Display Mode, where the system
has them - [below](#render-settings)), Controller (PlayStation), Bezel, Shader,
Governor, Hotkeys, Palette, Color Correction and Frame Blending.

- Each reads **Shelf Default** until the game has its own. Left/Right/A cycle;
  picking Shelf Default drops the game's own.
- Hotkeys opens its screen (with Button Mapping and Turbo Assignments) and
  **Use Shelf Default**; it reads `custom` once the game has its own hotkeys
  or turbo.
- **Controller**: PlayStation, on devices with a stick. `Standard` (default) is
  the pad without sticks; the left stick doubles as the D-pad. `DualShock` is
  for games that need the sticks, such as Ape Escape: the sticks are analog and
  only the D-pad is the D-pad. Leave it on `Standard` otherwise - some older
  games misbehave with a DualShock. It applies the next time the game starts.
  If a game does not use the sticks by itself, press L1+R1+Select in it (the
  pad's Analog button).
- From Favorites or Recents it works on the game's own console.

Changes made in a game (Display Mode, Layout, Shader, Palette, Color
Correction, Frame Skip, Hotkeys,
Button Mapping, turbo, a DS game's swapped screens) are saved as the game's own
while **Save Per-Game Overrides** is on. In-game changes never touch the shelf's
defaults.

### Box art

A card's picture comes from, in order:

1. `Roms/<system>/.media/<name>.png`: yours, or fetched by Scrape Shelf /
   Scrape Systems / Get Box Art.
2. The autosave's last frame.
3. A generated card: the system's color and the title.

The fetch:

- With a ScreenScraper account it asks there first (and brings year, genre,
  synopsis).
- Otherwise, or if missing there, libretro: by file name, then for zips by
  checksum. If libretro's server is down, its GitHub mirror.
- Fetched art is shrunk to screen size. Art you added is never touched.
- Ports need no network: art and details come from PortMaster's
  `gameinfo.xml`.
- A port copied in by hand may download a runtime at its first start: have Wi-Fi
  on for that one.

**Adding your own:** a PNG named like the ROM, in `Roms/<system>/.media/`
(`Black Castle.gb` wants `Black Castle.png`). About 512 px on the long side; it
is never resized. Box Art never overwrites it, and Replace only swaps it when a
new cover is found.

# In a game

### In-game menu

MENU in a game:

| Row | Does |
|---|---|
| **Continue** | back to the game |
| **Save**, **Load** | save state slots. Load opens on the newest one |
| **Display Mode** | Stretch, Aspect, Integer... DS: **Layout** and **Display** |
| **Bezel** | a picture in the black bars. A opens the list; the one you pick shows when you press Continue. [Make your own](bezels.md) |
| **Shader** | the game's shader |
| **Palette** | Game Boy, NES |
| **Color Correction** | Game Boy Color, Game Boy Advance |
| **Frame Blending** | Game Boy, Game Boy Color, Game Boy Advance, not on PokeDaisy: makes flickering things see-through; moving things leave a slight trail |
| **Frame Skip** | PSP: `Off`, `1`, `2`. Faster in heavy games, less smooth. Leave it `Off` if the game runs at full speed |
| **Disc** | multi-disc games |
| **Cheats** | games with a cheat file: [below](#cheats) |
| **Achievements** | the game's list |
| **Hotkeys** | below |
| **Stylus Stick** | DS on a two-stick unit: which stick moves the stylus |
| **Reset** | restart the game |
| **Save and Quit** | write the autosave and go back to the shelf (“Saving…” if it takes over a second) |

If the card is full or broken, a short message says the save did not work. The
older save stays.

<a id="render-settings"></a>
**Resolution** (Dreamcast 320x240 / 640x480 / 960x720, PSP 360x204 / 480x272 / 960x544 / 1440x816,
Nintendo 64 Native / 2x / 3x, PlayStation Native / 2x on the RG DS and GKD) trades
sharpness for speed; pick a lower one if a game stutters. PSP 360x204
is below the console's own size, and off by default: a softer picture, faster in some
games (God of War). **Edge Coverage** (Nintendo 64,
Off / On, Off by default) smooths polygon edges the way the console did, and
costs speed. Both sit under Display Mode in the game shelf's X menu > Game
Overrides (one game) and in the shelf menu > Defaults (the whole shelf). A game's
own value wins over the shelf's; Shelf Default drops it. They apply the next
time you start the game. The Brick, Zero 40 and Zero 28 start Dreamcast at 320x240.

- SELECT in this menu opens Muse+; the game waits paused.
- Native PICO-8 and Splore have this menu too, with display modes, shaders and
  hotkeys like any other game. **Splore** ends the cart and opens Splore.
  Save states work, but only on the device they were made on, and an update can
  end them: the cart then starts from its title. fake-08 and native PICO-8 each
  have their own. Splore has none, and there is no rewind. Add PICO-8 favorites
  in Splore: a cart started from the shelf has no Favourite row.
  Splore's search opens the keyboard by itself; in a cart that wants text, it is **Keyboard** in this menu.
- Native PICO-8 on the Mini Flip: Continue, Display Mode, Reset, Splore, Quit.
  Its Display Mode applies at the next Reset ("Reset game to apply").
- Over a port: Continue, Reset, Quit.
- A game that hangs (while starting, playing or quitting) shows no menu. Hold
  MENU: once it has not answered for 15 seconds (30 while quitting) it is ended
  and the shelf comes back.
- A game started while the last one is still being saved waits for it. After a
  second the shelf says "Saving the last game…"; B gives up the start.

### Cheats

One file a game, in `Cheats/<system>/`, the same folder name as in `Roms/`.

1. Get the game's file:
   - Most systems: RetroArch's collection,
     [libretro-database](https://github.com/libretro/libretro-database), folder
     `cht/`.
   - Arcade and Neo Geo:
     [FBNeo-cheats](https://github.com/finalburnneo/FBNeo-cheats), folder
     `cheats/`.
   - PICO-8: [write it](#pico-8-cheats).
2. Name it as the game and copy it over, by card reader or
   [Over The Hare](#over-the-hare):

   | Game | Its cheats |
   |---|---|
   | `Roms/NES/My Game.zip` | `Cheats/NES/My Game.cht` |
   | `Roms/Arcade/1944.zip` | `Cheats/Arcade/1944.ini` (already named so) |
   | `Roms/Pico-8/My Cart.p8.png` | `Cheats/Pico-8/My Cart.cht` |

   The collection's names often end in `(Game Genie)` or `(Action Replay)`:
   take that off.
3. In the game: MENU > **Cheats**. A turns a cheat on or off, at once. LEFT and
   RIGHT skip 8 rows, L2 and R2 a twentieth of a long list. Those that are on
   come first the next time you open it.

All are off until you turn them on. Your choice is kept for that game.

| Works on | Codes |
|---|---|
| NES | Game Genie, memory |
| SNES | Game Genie, Pro Action Replay, memory (Supafaust: Action Replay codes for RAM only) |
| Game Boy, Game Boy Color | Game Genie, GameShark, memory |
| Game Boy Advance | CodeBreaker, GameShark, Action Replay (Mini Flip: CodeBreaker only) |
| Nintendo 64 | GameShark |
| Nintendo DS | Action Replay DS |
| Genesis, Sega CD, 32X, Master System, Game Gear | Game Genie, Action Replay, memory |
| Saturn | Action Replay |
| Dreamcast | memory |
| TurboGrafx-16, PlayStation, PSP | the collection's, memory |
| Atari 2600, Atari 7800 | the collection's, memory |
| Neo Geo Pocket, Color | the collection's, memory |
| Arcade, Neo Geo | FBNeo `.ini`, memory |
| PICO-8 (fake-08) | a line of Lua |

"Memory" is RetroArch's own kind, which its Cheat Search makes. Not on native
PICO-8 or ports. The RG Nano has its own Cheats menu.

- **Off does not undo what a cheat already changed**: lives and items stay, a
  stopped clock can stay stopped, and some DS cheats work on until **Reset**. A
  save made with a cheat on keeps the change. If a game misbehaves, turn the
  cheat off, then Reset or load a save from before. In an Arcade or Neo Geo
  game, quit it and start it again: Reset does not undo every cheat there.
- PSP: with a cheat on, PPSSPP's own cheat file for that game (`<disc ID>.ini`)
  is overwritten.
- No **Cheats** row: no file with the game's name, or a system without cheats.
- A cheat the system cannot use is left out; the list says how many. Codes with
  `??` need a value: put one in the file.
- An arcade cheat with several values has a row for each, one on at a time.
- Achievements still count: plorpOS earns them in softcore, where
  RetroAchievements allows cheats.

#### PICO-8 cheats

A cheat is a line of the cart's own language, Lua, that runs before each frame.
Find the name of what you want to change in the cart's code (**Code** under the
cart on lexaloffle.com, or the `.p8` file in a text editor) and write the `.cht`
file:

```
cheat0_desc = "9 lives"
cheat0_code = "lives=9"
cheat1_desc = "Full health"
cheat1_code = "if (player) player.hp=5"
```

- A name the code declares with `local` cannot be reached.
- `if (player)`: for something the game makes later.
- **Error** instead of On: the line has a mistake, or used something that was not
  there yet, and the game goes on without it. It is tried again when you turn a
  cheat on or off, load a state or Reset.
- A cheat that runs too long, such as an endless loop, is stopped and shows
  **Error** too. It stays off until you turn it off and on again.
- One line, 1000 characters at most.

### Hotkeys

**Hotkeys** in the in-game menu (or a shelf's Defaults). Each console keeps its
own; none are set for you.

- Actions: **Fast Forward (Hold)**, **Fast Forward (Toggle)**, **Rewind**,
  **Quick Save**, **Quick Load**, **Screenshot**, **Save and Quit**. DS games add Screen Layout, Swap Screens, Blow Into Mic and stylus
  actions. Nintendo 64, Dreamcast, PSP and PlayStation games add **D-pad as
  Stick** (below).
- **Stylus Mode** (DS) and **D-pad as Stick** show a short On / Off notice on
  the game when pressed.
- **Quick Save** writes the game's Auto state and refreshes the Auto card's
  picture. **Quick Load** loads it.
- **Save and Quit** is the menu's Save and Quit in one press, with no
  question.
- Pick an action, **A**, then press its trigger: a button alone or under a
  modifier. **X** clears. A lone MENU tap cancels.
- START works only under a modifier (MENU+START, SELECT+START); alone it
  stays the game's.
- Rewind is greyed ("off in settings") while **Rewind Speed** is Off.
- Rewind stops where you last loaded a state, reset the game or changed the
  disc; it never goes back past it.
- Modifiers and triggers per device: the README's
  [FAQ](../README.md#faq).

### Button Mapping

**Hotkeys > Button Mapping** moves the game's buttons: per game (in game, or
Game Overrides) or per console (<Shelf> Defaults).

- A row per button as the console names it (A, B, C, X, Y, Z on the Genesis; A
  to D on the Neo Geo; I and II on the TurboGrafx-16).
- The Atari 2600's default: fire on **B** or **A**, the difficulty switches on
  **L1** and **R1**, color or B&W on **L2**. The Atari 7800's: left button on
  **B**, right on **A**, Pause on **X**, difficulty on **L1** and **R1**. On both
  **START** is Reset and **SELECT** is Select.
- The Saturn's default, the same on every device: A on **B**, B on **A**, C on
  **R1**; X on **Y**, Y on **X**, Z on **L1**; L on **L2**, R on **R2**. A
  three-button game (A, B, C) is easier with C moved to **Y** or **X**.
- The Nintendo 64's default (arqN64's own): A on **B**, B on **Y**, C-Down on
  **A**, C-Left on **X**, Z on **L2**, L on **L1**, R on **R1**; the right
  stick is the C buttons. On a unit without sticks (the plain Brick), hold
  **START** and press a direction to make the D-pad the control stick, and
  again to switch back (arqN64's Control Swap).
- The Dreamcast's default: A on **B**, B on **A**, X on **Y**, Y on **X**; the
  L and R triggers on **L2** and **R2**.
- **D-pad as Stick** (hotkey; Nintendo 64, Dreamcast and PSP, and PlayStation
  on a unit with a stick): the D-pad becomes the left stick until you press it
  again. It starts Off in every game. Bind it under **Hotkeys**. A PlayStation
  game needs **Controller** on `DualShock`.
- A on a row, then the button that should send it. A button moved leaves its
  old row; a button on no row sends nothing.
- **X** clears a row. **Reset to Default** puts them back.
- Directions, START and SELECT never move. Menus and hotkeys read the real
  buttons.

### Turbo

**Hotkeys > Turbo Assignments**: in a game (in-game menu > Hotkeys), for a
shelf (**<Shelf> Defaults > Hotkeys**) or for one game (**Game Overrides >
Hotkeys**).

- A row per button: **None**, or the button it fires as a turbo (about ten
  presses a second while held). **Left/Right/A** step through. X set to Turbo
  A: X is a turbo A, A stays plain. A set to Turbo A: A is its own turbo.
- A, B, X, Y, L1, R1, L2, R2 can be turbo. Directions, START and SELECT can't.
- In a game a change works at once. It is kept as the game's own while **Save
  Per-Game Overrides** is on; off, it lasts until the game quits.
- A game with none of its own uses the shelf's. **Use Shelf Default** (Game
  Overrides) drops the game's own.
- A turbo follows Button Mapping: with A and B swapped, X set to Turbo A fires
  the game's B.

### Atari 2600 and 7800

- `.a26`, `.bin` or `.zip` in `Roms/Atari 2600/`; `.a78`, `.bin` or `.zip` in
  `Roms/Atari 7800/`. No BIOS.
- **START** is the console's Reset: many 2600 games begin with it. **SELECT**
  picks the game's variation.
- Paddle games (Breakout, Kaboom!) turn with the D-pad or the left stick.
- Folders from other firmwares work as they are: `atari2600`, `A2600`,
  `Atari 2600 (A2600)` or `ATARI`; `atari7800`, `A7800`, `Atari 7800 (A7800)` or
  `SEVENTYEIGHTHUNDRED`. Saves, states and cheats still go under `Atari 2600` and
  `Atari 7800`.
- Keep all the games of a shelf in one folder. With even one game in our own
  folder, the other firmware's folder is no longer read.
- Save states do not pass between the Miyoo Mini Flip and the other devices.

### Nintendo DS

- `.nds` files in `Roms/Nintendo DS/`.
- **Core**: DSperate-lr (default) or PokeDaisy DS. **Nintendo DS Defaults >
  Core** for the shelf, **Game Overrides > Core** for a game. PokeDaisy DS adds
  the Pokemon companion: Party, Dex, Map, Bag, Guide.
  A Pokemon game's first start takes up to 15 seconds while it checks the ROM;
  after that it starts right away.
- **Layout** sets how the two screens sit: per shelf (**Nintendo DS Defaults >
  Layout**) or per game (in-game **Layout**). **Reset Overrides > Display
  Mode** puts every game back on the shelf's.
- **Display** (under Layout, where the panel allows more than one) sets how the
  big screen fills it: Aspect, Stretch or Integer.
- **Screen Layout** hotkey steps through the layouts and keeps the swap.
  **Swap Screens** hotkey puts the other screen big, remembered per game.
- **Stylus**: a touch screen, a stick (right by default; in-game **Stylus
  Stick** picks the left; always on, hides after 2 s still; **R Stick Click**
  taps), or the d-pad (bind **Stylus Mode** and **Stylus Tap**).
- No rewind, except on the GKD and RG Rotate. Save states work.
- Adding or removing the DS BIOS files makes a game start from the beginning:
  its save states need the setup they were made with. They are kept, and load
  again when the files are put back as they were. In-game saves are not
  affected.
- "The file is incomplete" before a game: the `.nds` was cut short. It starts,
  but stops working later; copy it again.
- Which layouts, Display options and stylus your device has: its install
  guide.

### Nintendo 64

- `.z64`, `.n64` or `.v64` in `Roms/Nintendo 64/`. No BIOS.
- On every device but the Mini Flip and RG Nano.
- A bonus system: most games run at full speed, heavy scenes may dip.
- **Resolution** and **Edge Coverage**: game shelf X menu > Game Overrides > Display Mode, or shelf menu > Defaults (see above).
- Buttons and the D-pad as Stick: see Button Mapping above.
- Graphics programs are built on the device and kept in `.userdata/` (not
  synced). The first start of the first game, and of each game after an update
  that changed them, can wait up to about 25 seconds: the screen says
  **Preparing graphics** and counts up. Later starts are quick.
- No rewind. Save states work.

### Sega Saturn

- `.chd`, `.cue`, `.iso`, `.ccd`, `.mds` or `.m3u` in `Roms/Saturn/`.
- A real Saturn BIOS is required in `Bios/` (Yabanjin does not run a built-in
  one). Either `sega_101.bin` (Japan) or `mpr-17933.bin` (USA/Europe) works: the
  game's region picks the matching file, and the other one is used when it is
  missing. One file of either region is enough. A BIOS of any region renamed
  `saturn_bios.bin` is also accepted. If there is none, the core says which
  names to add.
- On every device but the Mini Flip and RG Nano.
- Button defaults are in the Controls section above.

### Dreamcast

- `.chd`, `.gdi`, `.cdi`, `.cue` or `.m3u` in `Roms/Dreamcast/`.
- No BIOS needed. `dc_boot.bin` and `dc_flash.bin` in `Bios/dc/` are used if
  they are there.
- On every device but the Mini Flip and RG Nano.
- A bonus system: most games run at full speed, the heaviest may not.
  **Resolution** is 640x480 by default, 320x240 on the Brick, Brick Pro, Zero 40
  and Zero 28.
- Each game gets its own memory card, `Saves/Dreamcast/<disc ID>.A1.bin`.
- **Language** is English by default: shelf menu > Defaults, or X > Game Overrides
  for one game.
- No rewind. Save states work.

### PSP

- `.iso`, `.cso`, `.chd` or `.pbp` in `Roms/PSP/`. No BIOS.
- On every device but the Mini Flip and RG Nano.
- A bonus system: 2D and lighter 3D games run at full speed, heavy 3D (God of
  War, racing games) runs slower.
- Buttons: Cross on **B**, Circle on **A**, Square on **Y**, Triangle on **X**,
  L and R on **L1** and **R1**. The analog nub is the left stick.
- Game saves go on a shared memory stick, `Saves/PSP/` (its `SAVEDATA/` is a
  PSP's `PSP/SAVEDATA/`). Saves from a PSP or PPSSPP copy straight in.
- `Bios/PPSSPP` holds the emulator's fonts and game fixes, and the PSP
  firmware it installs from a game disc (`NAND/`). Leave it there.
- Compiled shaders are kept per device in `.userdata/`, so a game's second
  start stutters less. They are not synced.
- No rewind. Save states work.

### While music plays

A running game is silent while Muse+ plays (the game's sound only). Pause the
music and the game is heard again. SELECT in the in-game menu switches between
them.

# Audio

Sound goes to the first of: **USB DAC, wired headphones, Bluetooth, speaker.**

- **Audio Output** (System Settings): `Auto` follows that order; `Speaker`
  refuses a DAC and Bluetooth (a jack still works, it is switched in hardware).
  The row shows where sound went, like `auto (wired)`.
- The jack has its own volume range, remapped when a cable goes in or out, so
  plugging in mid-game is not suddenly louder.

### Volume Limiter

**System Settings > Volume Limiter**: **Bluetooth Limit**, **DAC Limit**,
**3.5mm Limit**, 10% to 100% (100% = none). The speaker has none. Only the
outputs your device has are listed.

- The volume buttons stop at the limit. Muse+ follows it.
- A headset, DAC or cable never connects above its limit (or above 30% for a
  first-time headset or DAC).
- Lowering a limit, or switching to an output over it, drops the volume.
- In a game, one press past the limit can be heard for up to 0.1 s.

### USB DAC

Any USB audio device the kernel knows: dongle DAC, USB headset, desktop DAC.

- Plugged in, game sound, Muse+ and native PICO-8 move to it within a second;
  the row reads `auto (USB DAC)`.
- The volume buttons set the DAC's own volume. A DAC with no volume control
  of its own gets one from the handheld instead (not on the GKD, RG DS or
  Rotate, where the system does this itself).
- A DAC's or USB headset's own buttons control Muse+: play/pause, next and
  previous (a FiiO KA13: hold + or -). Volume buttons that report to the
  handheld step its volume, outside games.
- Unplugged, sound falls back to the jack or speaker; Muse+ pauses first.
- Which port: your install guide (Brick: the top port; Zero 28 / Zero 40: the
  OTG port with USB Debugging off).
- Zero 40, Zero 28: a DAC plugged in or out of the OTG port can slow a charger
  in the DC port for up to 40 s: the two ports share one charging limit. It then
  recovers by itself.

### Bluetooth

Not on every device: see your install guide.

1. Put the headset in pairing mode.
2. **MENU > Bluetooth**, **Y** to search, **A** to pair and connect.

- **X** forgets (the bond and its cache go). The toggle on top switches the
  radio.
- Only named devices are listed; paired ones always are.
- Connecting one here disconnects any other. One reconnecting by itself never
  pushes another off.
- A paired headset reconnects by itself, at boot and mid-session, and sound
  moves to it at once, a running game included.
- The volume keys set the headset's volume, and its buttons move the
  device's. On a few headsets the device sets only the starting volume.
- The headset's play, pause and skip control Muse+, everywhere.
- Expect 100-150 ms of latency (any Bluetooth audio).
- If the headset goes, sound moves to the speaker within a second or two,
  Muse+ pauses, and the game keeps running.
- Choppy or dropping? Turn Wi-Fi off while you listen: on many handhelds
  Wi-Fi and Bluetooth share one antenna. Lowering Muse+'s
  **Bluetooth Quality** (Audio Settings) helps too.

# Muse+

The music, audiobook and podcast player.

### Opening it

- **SELECT** from anywhere but a running game (the in-game menu included; the
  game waits paused). Opens Now Playing if something is playing or paused,
  else the tabs. SELECT again closes it; music keeps playing.
- Its card on the systems row (last) opens the tabs, on the playing album.
  **Visible Tiles** hides it.
- **B** goes back a screen: Now Playing > tracks > shelf > out.
- With nothing to play it says where to put files (`Music/`, `Audiobooks/`)
  or to download from a server.

### Menu

MENU anywhere in Muse+:

| Row | Does |
|---|---|
| (count) | Albums, Books or Episodes |
| **Source** | Local Music, Local Audiobooks, [Plex Music](#plex), [Jellyfin Music](#jellyfin), [Audiobookshelf](#audiobookshelf), [Podcasts](#podcasts) |
| **Sort By** | artist (or author), album title, or year (newest first) |
| **Playback Settings** | screen-off, lock and rewind settings (below) |
| **Audio Settings** | **Equalizer**, **ReplayGain**, **Gapless Playback**, **Bluetooth Quality** (below). Not on the Flip |
| **UI Settings** | **Tab Settings**, **Now-Playing Layout**, **Ignore Leading Articles**, **Visible Sources**, **Hidden Playlists** (while one is hidden) |
| **Local Music Settings** | **Album Art**, **Rescan Folder** |
| **Local Books Settings** | **Rescan Folder** |
| **<Source> Settings** | for a server Source |
| **Download Queue** | while downloads run; X on one cancels it |
| **Hotkeys** | below |
| **Search** | finds music, books or podcasts in the Source in use |

- **Search**: type part of a name, in any order or case. Music finds artists,
  albums and songs; books, authors and titles; Podcasts, your shows and their
  episodes. **A** opens the result: a song opens its album with the song
  selected, an episode plays. New podcasts are under
  [Search Podcasts](#podcasts).
- Muse+ opens on the Source you left it on. SELECT with a book playing opens
  the books.
- **Ignore Leading Articles**: `Yes` sorts names as if a leading "The", "A" or "An" were not there, so The Strokes sits under S. Names show as they are. Artists, album order, playlists and the letter jump follow it, for every Source. `No` by default.
- **Visible Sources** hides Sources you don't use. The one in use stays on.

### Tabs

Music: **Artists**, **Albums**, **Favorites**, **Playlists**, **Coverflow**.
Books: **Authors**, **Books**, **Favorites**, **Playlists**, **Coverflow**.

- **L2/R2** step between tabs (wrapping). Muse+ opens on the last one.
- **Tab Settings**: A or Left/Right turns a tab on or off; L2/R2 move it. One
  order for music and books. At least one tab besides Playlists stays on.
- **Artists**: albums per artist. A opens them; B comes back.
- **Albums**: every album with cover, year, artist. **Y** favorites.
- **Favorites**: only favorited albums. Y takes one off.
- **Playlists**: A opens one. **X** on a playlist: Delete (asked first),
  Rename. In a playlist, X on a track: Remove from Playlist; L2/R2 move it.
  RG Rotate: a long press does what X does here.
- **Shuffle All** and **Most Played** lead the Playlists tab of Local Music,
  Plex and Jellyfin. Shuffle All plays the whole library in random order; Most
  Played is the 50 songs you play most in that Source.
- X on a playlist > **Move**: Up/Down carry it, A places it, B puts it back.
- X on Shuffle All, Most Played or a server's smart playlist > **Hide**. **UI
  Settings > Hidden Playlists** lists what is hidden; A shows one again.
- **Coverflow**: album covers in a row. Up/Down jump by initial, L1/R1 a
  window.
- Books' Playlists tab: **Recent Books** (last ten unfinished), **Finished
  Books**, **Random Books** (twelve, new each time). Not editable.

### Music files

`Music/<artist>/<album>/<tracks>`, e.g.
`Music/Radiohead/The Bends/01 Planet Telex.mp3`.

- MP3, M4A, M4B, AAC, FLAC, Ogg, Opus, WAV.
- An album plays by the disc and track numbers in its files' tags when every
  file has its own number; otherwise in file-name order. Audiobooks too.
  `Music/Singles` is always by name. A leading number in a name is hidden.
- An album folder straight in `Music/` moves under its artist when the tags
  agree on one; otherwise it stays.
- Loose songs in `Music/` move to `Music/Singles/` (cover:
  `Music/.media/Singles.png`).
- Covers: the picture in the files, kept in `Music/<artist>/.media/`; else a
  generated card.
- **Album Art** (Local Music Settings) fetches covers over Wi-Fi from
  MusicBrainz / Cover Art Archive for albums with none or a small one. About a
  request a second, so a big library takes a while.

### Playlists

- `.m3u` files in `Music/Playlists/`, readable by other players.
- **X on any track** adds it to a playlist, or a new one named on the
  keyboard.

### Audiobooks

`Audiobooks/<author>/<book>/` or `Audiobooks/<book>/`. A book is one M4B or a
folder of files (name order).

- A on a book opens Now Playing and resumes. The place is saved every 30 s, on
  pause, at file change and at power-off.
- Half circle = started, full circle = finished. A finished book restarts on
  A.
- **X on a book**: **Mark as Complete**, **Mark as Unread** (back to the
  start; the Timeline stays), **Delete Book** (asked first; removes its files).
- Cover: the one in its files, or a picture in its folder.
- Books always play in order. Sort By: author or title.

### Now Playing

Cover, track, position, what comes next, the format (FLAC 16/44.1, OPUS 128)
and the Source.

| Button | Does |
|---|---|
| **A** | pause / play |
| **L1/R1** | previous / next track (or book file). After 3 s, L1 restarts |
| **Left/Right** | seek: hold to move back / ahead, faster the longer you hold (2 s per second at first, doubling every 0.75 s up to 5 min per second, then more slowly up to 30 min per second). You hear short snippets from where it has got to; it stays there when you let go. A quick tap skips back 15 s / ahead 30 s |
| **L2/R2** | skip back 15 s / ahead 30 s |
| **Y** | play mode (music): in order, repeat all, repeat one, shuffle |
| **X** | **More** |
| **B** | the album's tracks, or the list the book came from |

On a touch screen:

- Tap the middle of the cover: pause / play.
- Tap or drag the time bar to seek. It jumps there when you let go.
- Tap the pause, mode or **More** label at the bottom. Holding a finger still
  changes the mode too, and a two-finger tap opens **More**.

- The play mode shows beside the track count and is kept across restarts.
  Shuffle starts from your track and reshuffles when it runs out.
- **Now-Playing Layout**: `Longer Titles` (default; title on up to two lines
  over the cover) or `Original` (text beside the cover).
- In an album's tracks, A plays from that track.

**More** (X):

- **Speed** (books, podcasts): 0.8x to 2x, kept per book.
- **Sleep Timer**: Off, 10 to 90 min. Then playback pauses and the device
  sleeps. Shows "Sleep 23m". A game pauses the countdown (it restarts at full
  length after). Play/pause restarts it unless **Games Reset Sleep Timer** is
  off. Not kept across restarts.
- **Chapters** (books): an M4B's chapters or the book's files. A jumps there.
- **Timeline** (books, podcasts): every play, pause and sync, newest first. A
  goes back to that spot.

### Hotkeys (Muse+)

MENU > **Hotkeys**: Play/Pause, Skip Forward, Skip Backward, Seek Forward,
Seek Backward, Next Track, Previous Track.

- **Skip**: one jump a press, 30 s ahead or 15 s back.
- **Seek**: a hold, as Left/Right above. On a volume key it starts after the
  hold; in a game, where the hold can't be timed, it is a skip.

- **A** on one, then L1, R1, L2, R2, a d-pad or stick direction. A button
  belongs to one action at a time. **X** clears. **Reset to Default** asks
  first.
- The same for every Source. A, B, X, Y don't change.
- **Global**: the volume keys' holds and **Volume Up + Down**. A hold set to
  None steps the volume (in a game it does nothing).
- On Now Playing with the screen on, a held volume key always steps the
  volume.

### Screen off

Sleep leaves music playing: a POWER tap turns off only the screen.

The CPU is held at its lowest clock while music plays outside a game, to save battery. A game plays at its [Governor](#shelf-defaults); the shelf uses `ondemand`.

**Playback Settings:**

| Row | Does |
|---|---|
| **Wake Screen On Press** | `Yes`: Now Playing's buttons work in the dark and wake it; other buttons just wake it. `No`: the screen stays dark, other buttons are ignored, only POWER wakes |
| **Auto Screen Off** | while music plays: **Follow System** (default; Auto Sleep's time, or Auto Off's), 5s to 1m, or Never |
| **Paused Sleep Delay** | after a pause in the dark, how long the buttons stay live before the device suspends (or powers off with Auto Off). **Follow System** (default) or 30s to 10m. Not on a charger |
| **Sleep Button Lock** | `On`: face and shoulder buttons ignored while music plays with the screen dark |
| **Games Reset Sleep Timer** | a play/pause restarts the Sleep Timer |
| **Auto Rewind** | books and podcasts: back 3 s after 10 s paused, 10 s after 1 min, 20 s after 5 min, 30 s after 30 min. Off by default |

**Audio Settings:**

| Row | Does |
|---|---|
| **Equalizer (Music)** / **Equalizer (Books & Pods)** | a parametric EQ profile for each headphone output - Wired, Bluetooth, USB DAC - or Off (the speaker has none). `Preamp` follows the profile's own (`Auto`) or sets +5 to -10 dB over any profile, or with the EQ off; it applies to those three outputs. Left/right step through a row's choices, A lists them all. Profiles are Equalizer APO `ParametricEQ.txt` files in `plorpOS/EQ`, named as the menu lists them: on [squig.link](https://squig.link) pick your headphones, then Equalizer > Export, or download one from AutoEQ. The row names the set for the Source on the shelf: music and the music servers have one, books and podcasts their own (Voice Boost on audiobooks, Bass Boost on music), each with its own Preamp, and what is playing picks which applies. Under it, **Download Profile** fetches AutoEQ's, **Create Custom EQ** is a seven-band graphic EQ (60 Hz to 12 kHz, 1 dB a step) and **Create Custom PEQ** a parametric one (up to 10 filters, each a peak or low/high shelf with its own frequency, gain and Q). Both play as you edit, on the headphone output in use; Start names and saves the profile, with its preamp set so boosts cannot clip. **Manage Profiles** hides the presets you don't want in the lists and deletes your own and downloaded ones. Four starting-point presets come with it: `Loudness` (more bass and treble, for quiet listening), `Voice Boost` (brings speech and vocals forward, trims rumble and mud), `Bass Boost` and `Treble Boost` |
| **ReplayGain** | music only: plays tracks at the level their ReplayGain tags ask for. `Track` evens out every song, `Album` keeps an album's own quiet and loud songs. Off by default. Tags only (REPLAYGAIN_* or Opus R128_*); untagged files play as they are. Tag your library with foobar2000, Mp3tag or `rsgain` |
| **Gapless Playback** | music only: the next track starts with no gap, on by default. Off, each track ends and the next starts on its own |
| **Bluetooth Quality** | how much the Bluetooth headset is sent. `High`, `Balanced` (default) or `Most Stable`: lower ones give a weak or busy link more room, for fewer dropouts, at a quality few will hear on speech. Bluetooth reconnects once, when you leave the screen. Brick, Zero 40, Zero 28 and the H700 devices; the GKD, RG DS and Rotate adjust by themselves |

- In the dark, the volume keys and headset buttons work without lighting the
  screen.
- Under Sleep Button Lock these stay live: volume keys, Vol+ and Vol- together
  (play/pause), a volume-key hold (next/previous), POWER, headset buttons.
- Brick: the Mute Switch can be the lock instead (then the row reads `lock
  switch on`). See [install-brick](install-brick.md#controls).

### Offline

- Off Wi-Fi, streams and downloads aren't tried: **Device is offline**.
- Server not answering: **Could not reach the server**.
- Either way nothing is skipped and a book's place stays.

### Plex

Not on the Miyoo Mini Flip. A free Plex account works; no Plex Pass needed.

1. **Source > Plex Music**.
2. Sign in: open plex.tv/link and enter the code on screen.
3. Pick the server and the library. The first read keeps it on the card
   (about 40 s for 47,000 tracks).

- **Streaming**: **Streaming Quality** Original or Opus 96-320 kbps (128
  default). **Download Quality** likewise.
- **X on an album** downloads it (or deletes the copy) to
  `Music/Plex/<artist>/<album>/`; it then plays from the card and shows under
  Local Music too. During the download X offers **Cancel Download**. A
  downloaded album has a ↓.
- **Favorite Plex Tracks** (first in X > Add to Playlist) syncs both ways with
  5-star / Plexamp loves. **Y on an album** favorites it. Offline changes are
  sent later.
- **Playlists** are the server's. Changes here go to the server at once (needs
  Wi-Fi). Smart playlists play but can't be changed; over 2000 tracks are left
  out.
- **X on a playlist > Download Playlist**: copies it to the card as **Plex
  <name>** under Local Music. **Keep Playlists Synced** (on) keeps copies
  current.
- **Check for Updates** reads what changed (also hourly). **Resync Library**
  reads it all.
- **Pre-fetch Tracks** (1, 3, 5, 10): upcoming tracks fetched ahead; 100 MB
  shared, oldest go first.
- **Tailnet Server**: your server's tailnet address (`100.10.0.0:32400`),
  tried first while [Tailscale](#tailscale) is on.
- Away from home without Tailscale it uses the remote address or Plex's relay.
- Shared servers work. If the owner turned off downloads for you, a download
  says so.
- Plex counts a play at 90%.
- Sign-in: `.userdata/shared/plex/`.

### Jellyfin

Not on the Miyoo Mini Flip.

1. **Source > Jellyfin Music**, type the address with port
   (`192.168.0.2:8096`).
2. **Quick Connect**: in Jellyfin's user menu, Quick Connect, enter the code.
   Or **Use Password**.
3. With several music libraries, pick one or All music. The first sync keeps
   it on the card (47,000 tracks: 3 min at home).

- Works like [Plex](#plex): qualities, Pre-fetch Tracks, Check for Updates,
  Resync Library, Keep Playlists Synced, hourly sync, Download Playlist, all in
  **Jellyfin Settings**.
- Downloads go to `Music/Jellyfin/<artist>/<album>/`.
- **Favorite Jellyfin Tracks** syncs both ways with Jellyfin favorites. Y on
  an album does albums. It can be downloaded, not renamed or deleted.
- **Tailnet Server** as Plex's (`100.10.0.0:8096`). A wrong server is refused
  ("Not a Jellyfin server", "Not the same server"). Empty turns it off.
- Server unreachable: Muse+ shows the copy on the card and retries next time.
- Server side: tag compilations with **ALBUMARTIST**, multi-disc with
  **DISCNUMBER**. Jellyfin splits artists on `/`, `;`, `|` (fix with custom
  delimiters and a whitelist). A non-admin user needs **Allow media
  downloading** and audio transcoding.
- Keep the server off the open internet (some audio plays without sign-in):
  use Tailscale or a reverse proxy.
- Sign-in: `.userdata/shared/jellyfin/`.

### Audiobookshelf

1. **Source > Audiobookshelf**.
2. Type the address (`192.168.0.2:13378`), user name and password. The library
   is kept on the card (about 10 s for 700 books).

- **Your place follows you**, here or in the app, whichever is later. Sent
  every 15 s and on pause; finished at the end. Offline places are sent later
  unless another device has moved on.
- **X on a book** downloads it (or deletes the copy) to
  `Audiobooks/<author>/<title>/`; it shows under Local Audiobooks too and still
  syncs. Mark as Complete / Unread go to the server.
- Books' Playlists tab includes what you heard elsewhere.
- **Audiobookshelf Settings**: Check for Updates, Resync Library, **Server**,
  **Tailnet Server**, Sign Out. Hourly check.
- **Tailnet Server** (`100.10.0.0:13378`) is used while
  [Tailscale](#tailscale) is on. Signing in at a tailnet address fills it in.
- Sign-in: `.userdata/shared/abs/`.

### Podcasts

**Source > Podcasts**. The first time, Podcast Settings opens:

- **Import OPML**: export from your app (AntennaPod: Settings, Import/Export),
  put the file in `Podcasts/`, choose it.
- **Search Podcasts**: Apple's directory. A subscribes.

Tabs: **Podcasts** (shows; A lists episodes, newest first), **New** (100 newest
unplayed), **Downloads**, **Favorites**, **Queue**.

- New episodes are fetched when you open it (at most every 30 min) and on
  **Check for Updates**. Nothing in the background.
- **A** plays (streams on Wi-Fi unless downloaded). If the stream drops it stops
  and keeps the place.
- Plays like a book: Speed, Sleep Timer, Timeline. Played at 95%.
- **X on an episode**: Download / Cancel / Delete, Mark Played / Unplayed, Add
  to Queue / Remove.
- **Y**: favorite.
- **Queue**: what plays next. The playing episode goes on top and leaves when
  done. L1/R1 move an episode.
- **X on a show**: unsubscribe (you choose whether its downloads go).
- Downloads: `Podcasts/<show>/`. **Auto-Delete** removes a download when
  played, or a day after. Favorites are never deleted.

### Offline Mode

Top row of Plex, Jellyfin, Audiobookshelf and Podcast Settings. Keeps that
Source off the network: only downloads show. Muse+ says **Offline Mode** when
it opens there.

- Plays and places made meanwhile go to the server once it is off and there is
  Wi-Fi.
- A place moved on on another device since is kept, not overwritten.

# Video

Movies and TV shows from the card, Plex and Jellyfin. The card is beside Muse+
(not on the Miyoo Mini Flip or the RG Nano).

### Files

- Movies: `Videos/Movies/`, a file or a folder each, `Title (Year).mkv`.
- Shows: `Videos/TV Shows/<Show>/Season 1/`, `Show - S01E02 - Name.mkv`.
- Posters: an image with the movie's name, or `poster.jpg` in its folder.
- Subtitles: a file with the video's name, `Film.srt` or `Film.en.srt`.
- Copy them to the card in a computer: Over The Hare doesn't take videos.
- Only `Movies/` and `TV Shows/` are listed.

A file that is more than the device plays smoothly says so, and asks first.
1080p at 60 fps plays at about 36 pictures a second on the Zeros, the H700s and
the RG DS, or at up to 60 if it is a phone's or a game capture's. The Brick, the
Brick Pro, the GKD and the RG Rotate show all 60.

The Brick and the Brick Pro play H.264 and HEVC up to 1080p with their video
chip, which leaves the CPU cool. 10-bit video does without it. So does one that
ever crashed the player, and everything after a TrimUI firmware update this
version of plorpOS doesn't know yet.

### Buttons

| Button | Does |
|---|---|
| **A** | plays, from where you left it; opens a show or season |
| **X** | the item's menu: Play from Start, Mark Watched, Watchlist, Download, Delete |
| **Y** | marks a favorite, or unmarks it; held, only the favorites, and again for all |
| **B** | up a level, then out |
| **L2 / R2** | tabs: Continue Watching, Watchlist, Movies, TV Shows, Downloads (servers only) |
| **L1 / R1** | a screen up or down |
| **MENU** | Source, Sort By, Subtitles, Audio, Autoplay Next, Sleep When Paused, Sign In; on a server, the two rows below too |

**Sort By** orders Movies and TV Shows: `Name` (default), `Year` or `Recently
Added`, both newest first. Each source keeps its own.

**Favorites** are movies, shows and single episodes. Hold **Y** in Movies or TV
Shows to see only them; favorite episodes come after the shows.

**Watchlist** holds the movies and shows you mean to see: **X**, `Add to
Watchlist`. Each stays, watched or not, until you remove it there.

Favorites and the Watchlist are kept on the card, apart for each source and
account, and show without Wi-Fi. Plex and Jellyfin are not told of them.

While a video plays:

| Button | Does |
|---|---|
| **A / START** | pause, play |
| **Left / Right** | 10 seconds back or on; held, in bigger steps |
| **L1 / R1** | 5 minutes back or on |
| **Up / Down** | next / previous chapter; without chapters, 1 minute on or back |
| **X** | next subtitles, or off |
| **Y** | next audio track |
| **MENU** | Audio, Subtitles, Subtitle Delay, Aspect, Rotate (Zero 40), Next Episode, Start Over, Quit |
| **B** | hides the bar; again, back to the list. The place is kept |

The volume and brightness keys show their bar over the video, as in a game.

**Rotate** turns the picture on the Zero 40, to fill its tall screen: `Left` or
`Right` is where the top of the picture goes. The D-pad turns with it, and the
choice is kept.

**Sleep When Paused** (off by default) lets a paused video sleep, or power off,
after the time set for the rest of plorpOS. On the charger it stays on.

### On the second screen (RG DS)

A movie or episode can play on the second screen, beside the shelf or a game.

- **Start**: **X** on it, `Play on Second Screen`. It goes on from where you
  left it.
- **Stop**: swipe down from its middle, or **X** on it again, `Stop on Second Screen`. The
  place is kept. A video started on the main screen ends it too.

| Touch on the video | Does |
|---|---|
| tap | pause, play |
| swipe left / right | 10 seconds back or on |
| swipe down from the middle | closes it |

From the very top edge a swipe down opens Muse+, not this. A swipe up from the
bottom edge opens the recent games.

- **Sound**: a game is silent while the video plays, and heard while it is
  paused. Muse+ and the video pause each other: the one you started last is heard.
- **DS games** need both screens: starting one ends the video. The place is kept.
- **Sleep**: after a sleep the video is paused; tap it to go on. Auto Sleep waits
  while it plays, not while it is paused.
- **Next episode**: with Autoplay Next on, it starts after 10 seconds. Tap or
  swipe down to cancel.
- **1080p**: over 720p, video and game may stutter, so it asks first. Your yes
  holds for the episodes after it. A next episode never asks: if it is the first
  over 720p, it does not start by itself.
- **Plex and Jellyfin** play a version up to 720p if the server has one. If not,
  they convert to the screen's size here, whatever Convert Videos says (`480p`
  and `Low Data` stay as set). It asks only if the server may not convert.

**Right Swipe** (System Settings > Shortcuts): `Videos` (default) or `Off`. Swipe in from the
second screen's right edge to open Videos there, beside the shelf or a game. What
you pick plays there. Not in DS games, nor while a menu, Muse+ or a video is
open on the main screen. A swipe in from a side goes back, from the first list
it closes them; beside a game **Menu** closes them too, on the shelf any button.

### Conversion

Plex and Jellyfin can convert a video while it plays.

| Row | Does |
|---|---|
| **Convert Videos** | `When Needed` (default): only what is more than the device plays smoothly. `Always`: every video, for a slow connection. `Never`: the original; one that may stutter asks first. What the player cannot open is still converted |
| **Converted Quality** | `Match Screen` (default), `1080p`, `720p`, `480p` or `Low Data`. Only sizes the device plays. **Download Converted** uses it too |

A converted video starts again at the same place, after a few seconds, when you
change its audio or subtitles. On Plex the change is saved for that video, as in
Plex's own apps, and they show it too. Jellyfin keeps its own choice.
Leave before the new tracks have started and Plex does not get the choice.

**Download Original** always takes the file as it is, whatever Convert Videos
says. One that may stutter asks first; one the player cannot open can only be
downloaded with **Download Converted** (**Converted Copy** on the Zero 40), which
shows the quality it will have.

**X on a season** downloads all of it, original or converted: what is on the card
or on its way is skipped. It asks once at most: when some of it may stutter, or
the card has too little room. **Cancel Download** there cancels the season.

**MENU > Download Queue** is there while downloads run: what is on its way, then
the rest in order. **X** cancels one. Those that end while it is open stay listed as
done, failed or cancelled. Failed ones are in the Downloads tab.

A download never replaces a file: with a `Film.mkv` there already it is saved as
`Film (2).mkv`, and deleting it leaves your own files alone.
Deleting a show's last episode, in Local too, takes the poster plorpOS saved for
the show, and the folder if that leaves it empty.

If `Videos/.parts/` holds a file ending in `.check-card`, the power went while a
download was being put in place, and the card may have one file under two names.
Repair the card on a computer before you delete either.

Plex and Jellyfin use the account Muse+ is signed in to. At the end of an
episode the next one starts after 8 seconds; B stays in the list.
