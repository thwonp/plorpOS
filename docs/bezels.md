# Bezels

A bezel is a picture in the black bars around a game. It never covers the game or changes its size.
**Built-in** ones come with plorpOS. You can add your own: any PNG works.

## Use your own

1. Copy the PNG into the system's folder in `Bezels/` on the SD card. The folders have the same names as in `Roms/`:
   `Bezels/Game Boy/Wood.png`. [Over The Hare](guide.md#over-the-hare) can send it over Wi-Fi.
2. On the system's shelf: **MENU > Game Boy Defaults > Bezel**, press A, pick `Wood`.

For one game only: X on the game > **Game Overrides > Bezel**. While playing: **MENU > Bezel**.

The list is Off, Built-in (if the system has one), then your PNGs by name.

Packs made for KNULLI, Batocera or NextUI work as they are. Copy only the PNG files.

## Make one

1. Make a picture the size of your screen.
2. In the middle, erase a window for the game, so that it is see-through (not black or white).
3. Save it as a PNG.

plorpOS finds the window and fits the picture so the game sits exactly in it. Any size works. These only save you
some stretching:

| Device | Screen |
|---|---|
| Brick | 1024x768 |
| Brick Pro | 1280x720 |
| RG35XX family, RG28XX, Zero 28, RG DS | 640x480 |
| RG SP, RG34XX SP | 720x480 |
| RG Rotate | 720x720 |
| Zero 40 | 480x800 |
| Miyoo Mini Flip | 752x560 |
| GKD 350H Ultra | 1600x1440 |

| System | Window, as large as fits your screen |
|---|---|
| Game Boy, Game Boy Color | 10:9 (on the Brick 853x768) |
| Game Boy Advance | 3:2 (on the Brick 1024x683) |
| Most TV consoles | 4:3 |

A PNG with no window fills the whole screen behind the game, so a photo or a pattern works too.

## If it does not show

- **No Bezel row:** there is nothing to pick for that system, or its games fill your screen in every shape (Game Boy and
  Game Boy Color on the GKD, Game Boy Advance on the RG SP and RG34XX SP). The DS, Ports and PokeDaisy have none.
- **The bars stay black:** there are no bars in **Display Mode** `Stretch`. Or the PNG is damaged, or larger than
  3840x2160 (1920x1200 on the Mini Flip).
- **It is not in the list:** the name must end in `.png`, and the file must be in the right system's folder.
- The first start with a new PNG takes a moment longer.
