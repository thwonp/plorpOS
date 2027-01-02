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

plorpOS finds the window and fits the picture so the game sits exactly in it. Any size works. The sizes below only
save you some stretching. Make the picture as large as the screen, with the window in the middle.

A PNG with no window works too, such as a photo or a pattern. It goes behind the game, so you only see it in the black
bars.

### Window sizes in pixels

Pick the table for the **Display Mode** you play in. One PNG works in both, but is stretched a little in the other.

**Aspect**

| Device | Screen | Game Boy, Color | Game Boy Advance | NES, SNES | Genesis | Other 4:3 consoles |
|---|---|---|---|---|---|---|
| Brick | 1024x768 | 853x768 | 1024x683 | 1003x768 | 998x768 | no bars |
| Brick Pro | 1280x720 | 800x720 | 1080x720 | 940x720 | 935x720 | 960x720 |
| RG35XX family, RG28XX, Zero 28, RG DS | 640x480 | 533x480 | 640x427 | 627x480 | 624x480 | no bars |
| RG SP, RG34XX SP | 720x480 | 533x480 | no bars | 627x480 | 624x480 | 640x480 |
| RG Rotate | 720x720 | 720x648 | 720x480 | 720x551 | 720x554 | 720x540 |
| Zero 40 | 480x800 | 480x432 | 480x320 | 480x367 | 480x369 | 480x360 |
| Miyoo Mini Flip | 752x560 | 622x560 | 752x501 | 731x560 | 728x560 | 747x560 |
| GKD 350H Ultra | 1600x1440 | no bars | 1600x1067 | 1600x1225 | 1600x1232 | 1600x1200 |

**Integer**

| Device | Screen | Game Boy, Color | Game Boy Advance | NES, SNES | Genesis |
|---|---|---|---|---|---|
| Brick | 1024x768 | 800x720 | 960x640 | 768x672 | 960x672 |
| Brick Pro | 1280x720 | 800x720 | 960x640 | 768x672 | 960x672 |
| RG35XX family, RG28XX, Zero 28, RG DS | 640x480 | 480x432 | 480x320 | 512x448 | 640x448 |
| RG SP, RG34XX SP | 720x480 | 480x432 | no bars | 512x448 | 640x448 |
| RG Rotate | 720x720 | 640x576 | 720x480 | 512x448 | 640x448 |
| Zero 40 | 480x800 | 480x432 | 480x320 | 256x224 | 320x224 |
| Miyoo Mini Flip | 752x560 | 480x432 | 720x480 | 512x448 | 640x448 |
| GKD 350H Ultra | 1600x1440 | no bars | 1440x960 | 1536x1344 | 1600x1120 |

A few games use another size. Other consoles are left out of Integer because their size changes from game to game.

## If it does not show

- **No Bezel row:** there is nothing to pick for that system, or its games fill your screen in every shape (Game Boy and
  Game Boy Color on the GKD, Game Boy Advance on the RG SP and RG34XX SP). Ports and PokeDaisy have none.
- **The bars stay black:** there are no bars in **Display Mode** `Stretch`. Or the PNG is damaged, or larger than
  3840x2160 (1920x1200 on the Mini Flip).
- **It is not in the list:** the name must end in `.png`, and the file must be in the right system's folder.
- The first start with a new PNG takes a moment longer.
