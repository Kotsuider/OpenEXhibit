# Configuration, translations and fonts

The engine reads `ExHIBIT.ini`, then `OpenExHIBIT.ini` from the game directory.
The second file overrides the first. The repository [example](../OpenExHIBIT.ini)
contains no translation-specific settings or diagnostic entry script.

## Paths and translations

`--game DIRECTORY` selects the resource/configuration root; without it, the
launch working directory is used. `--user-data DIRECTORY` selects a separate
save profile. Relative CLI paths resolve against the launch directory;
relative overlays and `USER_FOLDER` resolve against the game root.
Existing saves are not migrated automatically.

```ini
[release]
entry=start

[resources]
priority_folders=translation;patch
```

Resource lookup checks the listed directories in order, then the original
resources. A translation mirrors each resource's relative path: for example,
`translation/rld/chapter.rld` overrides `rld/chapter.rld`.
The engine does not download or unpack translations automatically.

The `[setting]` keys `USER_FOLDER`, `TITLE`, `W_VIEW` and `H_VIEW` override the
profile directory, window title and logical resolution. Normally the game's
geometry should be retained: UI coordinates are tied to its resources.

## Scenario encoding

```ini
[encoding]
rld=auto
chapter.rld=utf-8
another.rld=cp932
```

`rld` sets the default. A key naming an `.rld` file overrides that filename
regardless of its directory; filename matching is case-insensitive.
Supported values are `auto`, `utf-8`, `cp932`, `gbk` and `gb18030`.
`auto` retains the existing decoding path; it is not universal encoding
detection. This option changes string decoding, not the RLD binary header
or integer fields. Save text encoding follows the separate save format.

## Fonts

```ini
[font]
font=fonts/MyFont.ttf
dialogue_font=fonts/MyFont.ttf
history_font=fonts/MyFont.ttf
font_size=24
history_font_size=24
```

A supported SDL_ttf font file path or installed family name can be supplied.
An empty override retains game/system fallback selection; a particular family
is not guaranteed to exist on another OS. An explicit font path makes port
configuration more predictable. The font must contain the required language's
glyphs and must be distributed under its own license.

Changing the font affects line wrapping and page count. Lines are laid out
using the actual textbox geometry before typewriter output begins; long
dialogue continues on subsequent pages when advanced. The speaker name has
a separate area.

### Custom symbols (EUDC)

Some games supply an extra font for CP932 user-defined characters (`U+E000–U+E757`). OpenEXhibit reads the following setting from `ExHIBIT.ini`. You can override it in `OpenExHIBIT.ini`.

```ini
[setting]
EUDC=res\retouch.tte
```

The engine tries the configured file first, then `res/retouch.tte` and `retouch.tte` in the game directory. An empty setting enables automatic lookup. Resource overlays also apply. No system font installation or game-specific mode is required.

Dialogue, speaker names and backlog text use the extra font only for supported symbols. Other characters keep the usual font. If no extra font opens, the usual font handles the entire string. The console reports the selected file on a line starting with `[TextboxUI] EUDC:`.

## Translations with custom character mappings

```ini
[remap]
source_characters=><
target_characters=«»
```

The two strings are mapped character by character in order. This configures
translation display; it does not convert the scenario to another encoding.
If a translation uses a custom TTF and nonstandard code positions, preserve
its font and mapping table. Ordinary Unicode text does not need remapping.

## Saves and graphics

```ini
[saving]
save_mode=original

[graphics]
modern-rule=1
modern-animation=1
```

`original` and `enhanced` use different storage and restoration contracts:
see [save modes](SAVES.md). Quick saves do not depend on `save_mode`.
`modern-rule=0` uses a threshold mask; `1` enables smooth reveals.
`modern-animation=1` enables continuous fades and subpixel layer movement.
These are intentional visual extensions. Restart the game to apply changes.

## Diagnostics

```ini
[debug]
overlay=0
console=0
```

`overlay=1` enables the upper diagnostic badge, including the quick-load
message. `console=1` enables the Windows console window. The example disables
both; internal defaults may enable diagnostics when no override is present.
