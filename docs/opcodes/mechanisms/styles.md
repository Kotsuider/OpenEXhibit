# Message window styles

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original semantics

- Dispatch0x48 around 102150 takes an ID and, since v1, a closing duration.
  When a visible frame changes ID or receives-1, it calls
  leaveMessage→messageFrame→enterMessage and writes R77. Requesting the same
  visible style does nothing.
- messageFrame91761/setFontProperty91710 resolves a negative ID through S14low8
  and unknown IDs through definition0. It changes text/name layers, background
  and print flags, updating S14low8 while preserving higher bits.
- defMessageArea95470 selects0x49 layout by parameterVersion, not style ID.
- setFrame85120/90138 and createBgLayer79490 distinguish image and imageless
  frames; missing platePath does not mean a default blue plate.

A window style includes background/text/name geometry, colors, families and
metrics, plus original flags and Ruby; it is not merely a font face.

## Def layout

FontProperty begins at a version-dependent zero-based CSV index:

| 0x49 version | Font record start |
|---:|---:|
| 0 | 19 |
| 1 | 21 |
| 2+ | 22 |

Each record has nine fields: family, flags, weight, line skip, size, charset,
pitch/family, text color, secondary color. The next record is the name font.
Clear styles0/1 use v2; styles2/3/4 use v0. Speaker color comes from the name
record, not the ruby-color position. FontResolver uses the same headers when
finding declared families.

The parser reads frame mode low8, geometry, text/name areas, platePath,
sizes, weight, line spacing and colors. Mode1 uses natural image dimensions.
Mode2 creates a black imageless surface through setFrame(nullptr,...), not a
fallback blue plate. Text/name output clips to its area and restores renderer
clip state afterward to avoid affecting later GUI elements.

## One translation font file

Explicit dialogue_font/font overrides retain priority for every style.
Separate TTFs per style are unnecessary: independently cached instances use
the required sizes/line skip. font_size scales relative to definition0;
the source TTF is unchanged.

Weight>=700 approximates bold with SDL_ttf synthesis without modifying shared
Config/history instances. Actual CJK glyphs missing from the override use a
Japanese fallback at matching size. A single three-byte dash in translated
text does not trigger Japanese fallback for the whole dialogue.

Flags, charset, pitch/family and secondary color are only partly interpreted.
Full GDI equivalence, italics, vertical text, Ruby, every shadow/outline mode
and GUI DLT are not claimed. Synthetic bold need not match a dedicated face pixel-for-pixel.

## Changing and restoring state

- 0x48 selects the definition and updates S14low8 and story R77.
- A visible style change clears old text/name, closes using args1 or S22,
  selects the definition and opens using S21. The same visible ID is unchanged
  except for forced refresh-1.
- 0x13 button nesting is not reset by style changes.
- Native builders record the real ID in R77; loaders accept known Def styles.
- Quick/enhanced snapshots also retain R77 and restore the style, without an
  extra format extension for this field.

Exact GDI colored-frame blending, special print flags and full original
transition animation remain limited. Plate-load errors are logged; an
unknown ID is distinct from a missing resource.
