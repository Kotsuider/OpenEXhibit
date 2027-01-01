# DLT, dialogue pages and effect snapshots

[Opcode reference](../README.md) · [Instruction format](../FORMAT.md)

## Original contract

- 7D: a0 slot 0..2, a1 target frame interval in milliseconds, a2 transition duration.
  This is not a speed multiplier.-1 with zero duration restores the original
  interval; native behavior interpolates the interval linearly.
- 77: a0 slot, a1 coverage, a2 fade, a3 explicit frame:-1 leaves position unchanged,
  0 selects the last frame, positive values are one-based. Seeking applies the
  base and preceding deltas, including palette chunks.
- 74 CSV v0/v1/v2: slot, sourceKind, id/path, layer, coverage, fadeMs, x, y, minWidth,
  minHeight, surfaceArgument, intervalMs,[flags],[proxyPath].73 inserts exitFade
  after the first12 fields.
- 76: slot, id, layer, x, y, minWidth, minHeight, surfaceArgument, intervalMs.
  Preparation is separate from 77 startup. Existing UI layers retain geometry;
  a new surface uses max(DLT, minimum size) without stretching the animation.
- Proxy is a separate GYU frame for an interrupted animation wait, not a
  replacement DLT decoder. Native tmExitDelta calls drawProxy depending on the wait result.

## Implementation

delta_animation.* owns interval tween phase, seeking and proxy pixels.
script_vm_opcodes_animation.cpp handles7D,74/76/77. script_vm_delta_surfaces.cpp
renders through UILayerManager's callback in parent-layer order with clipping.
Prepared slots are invisible. A1ms minimum interval and SDL event loop avoid
native division by zero/blocking threads. Negative targets also restore the
original interval during a tween, a safe extension. Zero file intervals use 42 ms fallback.

Quick reads QFX versions 1–11. Version 11 adds one [0x74](../74.md) alpha target flag per active DLT stream. Versions 1–10 restore streams in color mode.

The snapshot includes DLT interval and proxy state, camera phase, Handycam history and source, weather RGBA images and scroll phase, scene offset, dialogue and page index. SDL pointers are never serialized. Enhanced embeds the same payload in an optional FXS1 block. Native saves use a separate layout.

Saves at dialogue/choice points may retain supported asynchronous phases.
Blocking4A/4B/4C/SceneExit, video/audio fades and unfinished character transitions
are rejected before file writing. This is not serialization of arbitrary VM
state. New files are not intended for the original engine.

textbox_paging.cpp computes pages from actual font/style/textRect, rubyOffset,
font height and line spacing at UTF-8 boundaries. Full-page wrapping is computed
before printing and fixed as explicit newlines to prevent words jumping down
mid-reveal. The pointer reserves22 horizontal pixels; full height remains
available (three lines in Clear). setDialoguePages/advanceDialogue serve mouse,
Auto, Skip and Ctrl: complete current printing, then next page, then next instruction.
Voice starts once; history stores the whole dialogue. Quick/Enhanced restore
the page fully printed. Old files without page state begin at the first page
of saved text. Native checkpoint/replay retains its separate contract.

## Open questions

Reverse DLT variants, physical aliases, special surfaceArgument/flags, auto-proxy*,
coverage interaction with concurrent UI fades and exact original pixel/timing
equivalence remain partial. Queue79/7A/7B still needs current-version regression
coverage. Changing font/geometry between save/load recalculates pages and clamps
the index. An area too small for one glyph still advances without an infinite loop.
