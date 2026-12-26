# Chops mode

Chops mode turns the rendered loop into a grid of editable slices. It is the
main view: the pad opens after every `SLICE`, and the automatic variation and
arrangement tabs are hidden.

## Editing model

The chop pad has one slot per grid position. Each slot stores:

- `sliceIndex` — source slice in the rendered loop, or `-1` (`kEmptySlice`)
  for a silent slot. Any slice may be placed in more than one slot.
- `pitchSemitones` — `-12..+12`, rendered at `timeRatio 1.0` with Rubber Band
  formant preservation so the destination slot keeps its length.
- `repeat` — `1..4`; the slice prefix is repeated inside the same slot length
  for x2/x3/x4.
- `reverse` — plays the slice backwards.
- `muted` — leaves the destination slot silent.

`VortexCore::Chops` (`Source/Core/Chops.h/.cpp`) provides `defaultChops`,
`validateChops` and `renderChops`. The list must hold one entry per output slot;
duplicate slices and empty slots are accepted. Pitch-shifted slices are cached per
`(sliceIndex, pitchSemitones)` so repeats, reverses and reordered slots reuse the
same stretched audio. The renderer applies splice fades at slot joins and loop
edges, removes DC, normalises to -1 dBFS and returns exactly `plan.loopFrames`
frames.

## UI behaviour

- The `CHOPS | FX` switch sits at the top-left of the main panel; the compact
  Chops page is the default view.
- The `CHOP MODE / LENGTH` segmented control (1/4 Bar, 1/2 Bar, 1 Bar, 2 Bars,
  4 Bars, Transient) sits at the top-centre of the panel, with the FADE dial on
  the left.
- The pad follows the RevChop arrangement: a `FORWARD` row of eight tall chops
  sits above a `REVERSED` row of the same eight chops. Chops are numbered in
  output order and shown eight per page with a mini waveform and a small page
  caption. Mouse wheel over a tile turns pages.
- Clicking a chop in the `REVERSED` row flips that slot between forward and
  reverse, so the lower row is a one-click reverse for the upper row.
- The previous / next page arrows sit at the right end of the top-bar preset
  pill, next to the preset name and favourite heart.
- The top bar also carries undo/redo glyph buttons, the settings gear (renders
  folder menu), the `2x OS` pill, the global BYPASS toggle and the status LED.
- The bottom strip carries PITCH and OUTPUT horizontal sliders around the large
  central MIX dial, with a value pill under each dial.
- Left-click drag carries a translucent copy of the tile and places that chop
  in the slot under the cursor. The source slot keeps its chop, so the same
  chop can fill several slots.
- Right-click opens Reverse, Pitch (`-12..+12`), Repeat (x2/x3/x4), Mute,
  Duplicate To Next Slot, Clear Slot, `Shuffle Pad` and Reset. A cleared slot
  renders silence. There are no Move Left/Right entries.
- The `RANDOM` button in the right column (or `Shuffle Pad`) builds a seeded
  random pad: random slices, rests, reverses, pitch shifts and repeats. The
  same seed always builds the same pad, and the seed row shows its value.
- The right-column button becomes PROCESS. Rendering runs on a worker thread
  and can be cancelled with Escape or the load/cancel button.
- When rendering finishes, the DRAG TO EXPORT tile and the preview button are
  enabled. Click preview (or press Space) to audition the final loop, or drag
  the tile to the host.
- Copying/exporting in Chops mode writes only the final loop as a 24-bit WAV
  with an ACID chunk, named with the normal loop metadata plus `_Chops`. No
  per-chop WAV files or slice folders are written.
- Final-output files are re-created on demand if deleted outside the plugin.

## Invalidation

Chop edits and final output reset when bars, grid, transpose, manual source
tempo or host tempo change, or when a new sample is loaded. Re-slicing with
unchanged settings preserves edits if the persisted plan signature still matches
the new render.

## Session state

`VortexState` XML version 10 stores the Chops state:

- `chopsMode`
- plan signature: `chopBars`, `chopSlicesPerBar`, `chopTransposeSemitones`,
  `chopSourceBpm`, `chopTargetBpm`
- a `Chops` element containing one `Chop` child per slot with `slice`, `pitch`,
  `repeat`, `reverse` and `muted`

The same XML document also stores the FX rack and mode (`<Fx>` with per-slot
`kind`, `amount`, `variant`, `tone` and `enabled`), global FX and strip
settings, preset favourites and user chop/FX presets; see `docs/fx.md`.

Loading an older state written before Chops defaults to Chops off and no saved
edits; the first render creates default chops. On restore, saved edits are only
applied when the plan signature matches the newly rendered loop and
`validateChops` accepts the list; otherwise the editor falls back to default
chops.
