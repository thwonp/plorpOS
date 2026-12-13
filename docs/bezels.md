# Optional bezels

Bezels decorate unused display space without applying an effect to the game.
They are currently exposed on RG Rotate. No artwork is bundled or downloaded.
The matching Diatom frontend must support `RUN bezel=` and `SETBEZEL`.

## Install a pack

A pack is a display-sized DTBZ raster with a transparent rectangular opening.
Install a console's default pack as `bezels/<tag>.dtbz`, using a lower-case
system tag (for example `gb`, `gbc`, or `gba`). It is labelled Classic.
Named styles live in `bezels/<tag>/<Style Name>.dtbz`. Off is always present.
The catalog is discovered from files, not a built-in console or artwork list.
It refreshes when launcher display assets reload, including a library rescan.

To convert an externally supplied PNG and KNULLI-compatible inset metadata:

```sh
python3 tools/prepare-bezel.py artwork.png artwork.info output.dtbz
```

The converter checks canvas/insets/opacity, rejects an entirely opaque opening,
and clears every pixel in that opening. The runtime independently rejects
nontransparent opening pixels, malformed payloads and canvas-size mismatches.
Keep the source credits and applicable artwork license beside installed packs.
The MIT software license does not grant rights to third-party artwork.
Artwork-specific fitting and redistribution permission are outside this feature.

## Selection

A console with installed packs gets Bezel between Display Mode and Shader in
its Defaults menu. Game Overrides adds Shelf Default, Off and installed styles.
In-game changes save for that game when Save Per-Game Overrides is on; otherwise
they last until the next launch. Reset Overrides includes Bezel; Reset All also
clears game bezel overrides. Neither operation changes the console default.
All untouched console defaults are Off.

Bezel controls are disabled outside Aspect mode. Selection is retained while
another mode runs and restored on returning to Aspect. PokeDaisy's expanded
output is excluded. Without an installed pack the row is hidden.

Preferences use the device database, like display and shader settings:
`bezel.<TAG>` is the default; `bezel.<TAG>.<filename>` is a game's override.
Filename and owning-system rules match other overrides, including Favorites.
Explicit Off differs from Shelf Default. A removed style resolves to Off.

## Boundaries and checks

- `bezel.c` owns bounded file discovery and an app-owned catalog keyed by tag.
- `bezel_settings.c` owns setting keys, inheritance and temporary/persisted choices.
- Existing pure menu builders own rows; main.c connects them to the menu runner
  and existing launch, override-reset and paused-game protocol paths.
- Diatom owns decoding, display geometry and session lifetime. Ports receive only
  pixels; the layer is after game shaders and before notices. Screen effects
  remain in Shader. No console, PNG or KNULLI logic enters Diatom.

A rejected runtime replacement preserves the current image and setting. A bad
initial pack falls back to ordinary display. An older frontend ignores the RUN
field and refuses the new command; the launcher does not save a refused change.

`make check-bezel` tests discovery, catalog isolation, setting persistence and
conversion with synthetic fixtures. `make check-menus` tests defaults, game
controls, Aspect gating and reset rows. Diatom's `make check-bezel` verifies
protocol/rendering, including a top-aligned 10:9 aperture; `make check-bezel-gl`
checks the GLES compositor, independently of ROMs and third-party artwork.

The prepared format and its limits are documented in Diatom's `docs/bezels.md`.
