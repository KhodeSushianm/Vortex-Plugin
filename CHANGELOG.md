# Changelog

All notable changes to Vortex are documented here. Versions follow the plugin
version in `CMakeLists.txt`; phases describe the build order rather than a
separate release line.

## [Unreleased]

### Added

- Top-bar glyphs: GENERATE shows a dice, undo/redo use curved-arrow glyphs and
  the settings gear opens the renders folder menu.
- Top-bar settings gear, `2x OS` quality pill, global BYPASS toggle and the
  compact status LED to the right of the RevChop action cluster.

### Changed

- README and the Chops/FX guides now describe the 1.6 compact RevChop layout
  instead of the hidden waveform/hero pipeline.

## [1.6.1] - 2026-12-25

### Fixed

- FX cards now show on the FX page before a sample is sliced.
- FX page hides the chop-only controls (FADE knob, PROCESS column, empty pad).
- FX header toggles read as proper buttons; MIX slider no longer crowds them.
- Footer slider tick labels are no longer clipped at the edges.
- Removed the hard-edged glow rectangles behind the right column.

## [1.6.0] - 2026-12-25

### Changed

- New RevChop-style appearance: top bar, mode switch, chop tiles, FX cards,
  sliders and footer. The Onyx colour palette is unchanged.

### Added

- Centered preset browser from the top-bar `PRESET` button: `CHOP PRESETS` and
  `FX PRESETS` scopes, `MORE` / `FAVOURITES` / `OVERWRITE` tabs, favourite
  hearts, user preset add/overwrite/delete and built-in FX rack presets.
- Per-slot post-effect `Tone` (0..100, 100 = open) on every FX slot, with menu
  options, reset, card marker and session persistence.
- FX cards: power LED, effect name, mode pill, amount readout, quarter-ticked
  amount meter and Tone marker. Click toggles, horizontal drag or wheel changes
  amount, right-click opens all controls.
- Expanded FX rack to eight slots and fourteen effects (Halftime, Resample,
  Movement, Filter, Tape Stop, Freeze), with 200+ built-in presets.
- User chop/FX presets and favourites stored in session XML alongside the FX
  rack (XML v9 -> v10).
- CoreTests coverage for every effect/mode, preset invariants, default rack,
  disabled-slot passthrough and amount/Tone/variant validation.

### Changed

- Docs aligned with the current pad/FX workflow: `README.md`, `docs/chops.md`,
  `docs/fx.md`, `docs/PROJECT_STATUS_AND_NEXT_STEPS.md` and
  `docs/PROJECT_STATUS_AND_AI_HANDOFF.md`.

## [1.5.0] - 2026-12-23

### Added

- Top bar actions: `GENERATE` slices or renders, `UNDO` and `REDO` step through
  chop edits, and `PRESET` loads a built-in effect rack.
- Bottom control strip: `FADE` sets the splice fade of the chop render (0-20
  ms), `PITCH` mirrors the transpose, `MIX` scales the depth of every effect
  slot (0-100%), and `OUTPUT` sets the plugin output level (-24 to +6 dB).
- A `DRAG TO EXPORT` tile above the renders button in the strip. Drag it into
  FL Studio, or click it to open the exported file.

### Changed

- The pad rows are shorter so the new control strip fits, and the reversed-row
  hint moved into the gap between the two rows.
- The seed readout and its shuffle button moved into the control strip. The
  right column no longer draws over the pad.

### Added (state)

- The output level is saved with the project.

## [1.4.0] - 2026-12-23

### Changed

- The chop pad now follows the RevChop layout: a full-width `FORWARD` row of
  eight chops sits above a `REVERSED` row of the same eight chops, and the
  pager pills moved to the right end of the pad header. Eight chops show per
  page instead of six.
- Clicking a chop in the `REVERSED` row flips that slot between forward and
  reverse. The lower row always previews the reversed waveform.

## [1.3.0] - 2026-12-23

Chops became a manual pad instead of a reorder list, and a six-slot effect rack
processes the final chop render, so the output can differ from the sample in any
way the user builds.

### Added

- An `FX` tab with a six-slot effect rack on the chop render. Each slot picks
  Low Pass, High Pass, Drive, Chorus, Delay, Reverb, Gate or Stutter, with an
  amount from 0 to 100, an on/off state, `Reset` and `Clear Rack`.
- Rack presets: `Off`, `Lo-Fi Tape`, `Dub Echo`, `Stutter Gate`, `Wide Chorus`
  and `Telephone`.
- `PROCESS` renders the pad through the rack, writes one final WAV with the
  `FX` suffix when a slot is on, and keeps the final tile auditionable and
  draggable.
- The rack is stored in session XML v5 (`<Fx><Slot kind amount enabled/></Fx>`).
- `Source/Core/Fx.*` holds the offline effect chain; core tests cover filter,
  drive, delay timing, gate, chain length and state keys.
- `Shuffle Pad` (the `RANDOM` button in Chops mode) builds a seeded random pad
  with random slices, rests, reverses, pitch shifts and repeats.
- `Record from DAW input (sidechain)` in the load menu records up to 60 seconds
  of the sidechain input, saves it as a 24-bit WAV in
  `Documents/Vortex/Recordings/` and analyses it as a new sample.

### Changed

- The `VARIATIONS` and `ARRANGE` tabs are hidden. The chop pad is the main view
  and opens after every `SLICE`.

### Changed

- A chop is placed into a slot, not swapped with it. Dragging one chop onto
  another slot copies it there, so the same slice can fill several slots.
- Any slot can be cleared and renders silence, so the loop may contain rests
  and gaps.
- The right-click menu of a slot gains `Duplicate To Next Slot` and `Clear
  Slot`. Reverse, Pitch, Repeat and Mute stay per slot.
- Chops are no longer limited to a permutation of the source slices: the pad
  accepts duplicates and empty slots, and the rendered WAV follows the pad.

### Fixed

- A saved empty slot is restored as an empty slot instead of being dropped from
  the saved list.

## [1.2.1] - 2026-12-22

Quality and interface pass on top of v1.2.0. No new features.

### Fixed

- `ARRANGE` is always part of the mode switch. It used to be hidden until a
  render was ready, which left an empty gap in the segmented track and made the
  mode impossible to find.
- Arrange tiles now describe what each structure does (for example "Slices swap
  inside each bar") instead of two percentages.
- Arrange mode shows a short explanation when no loop has been rendered yet.
- The display meta line shows the stretch factor when the loop had to be
  stretched, and turns red beyond 1.15x.

### Changed

- Rubber Band options follow the library's guidance: offline + Finer +
  ChannelsTogether, with high-quality pitch only when pitch changes and formant
  preservation only when it is requested. The smooth-transient and soft-detector
  flags are gone: they do nothing on the R3 engine and dulled the attacks.
- The loop starts on the first detected hit inside the first beat, so a pickup
  no longer moves the downbeat off the loop point.
- A stretch within 0.5 % of 1.0 is skipped entirely.
- Slice markers may snap by at most 8 ms (was 35 ms), so an edit can no longer
  cut across the beat it belongs to.
- Loop edge fades are 1.5 ms (was 4 ms) to keep the downbeat attack.
- Chop repeats and truncated chops receive short fades, so they no longer click.
- Arrange rendering uses cubic interpolation and a 2 ms equal-power fade at each
  join instead of linear interpolation and hard cuts.
- Every loop, variation, arrangement and chops output is matched to one RMS
  level (`kLoopTargetRms`, about -18.8 dBFS) with a -1 dBFS peak ceiling, so
  switching between outputs no longer jumps in level.

### Verified

- CoreTests updated for the common output level and for the musical start
  frame; new checks cover the level matcher, the arrangement level and the
  start-on-hit rule.

## [1.2.0] - 2026-12-22

Phase 5 — intelligent arrangement. Feature release on top of v1.1.1.

### Added

- Arrangement planner (`Core/ArrangementEngine.*`): four deterministic,
  feature-aware structures built only from the rendered loop's own slices —
  Faithful Flow, Energy Arc, Broken Groove and Breakdown Return.
- Arrangement audio rendering on the destination grid: each source slice is
  resampled to its slot length and explicit rests stay silent.
- `ARRANGE` mode in the Onyx mode switch with four auditionable, draggable and
  exportable tiles; the six variations and Chops mode stay independent.
- Slice feature extraction (`Analysis/SliceFeatureExtractor.*`) and a
  deterministic musical event timeline (`Core/MusicalEvent.*`) as the analysis
  foundation for the planner.
- `OfflineEngine` integration, cancellation checks for planning and rendering,
  and CoreTests coverage for planner invariants, audio dimensions, rest silence
  and the full pipeline.

### Verified

- Windows CI run 111 (run ID `51117786339`) on commit `8f4826f` passed: VST3
  build, both test suites, benchmark and packaging.

## [1.1.2] - 2026-12-22

Interface professional pass: resizable window, readable secondary text and a
single source of truth for the layout.

### Changed

- The editor window can now be resized from 75 % to 150 % of the design size.
  The whole interface lives on one 980 x 680 surface that is scaled and centred
  as a unit, so controls keep their proportions and spacing at every size.
- Every control and paint call now reads its position from one metrics block
  instead of repeated literals; the vertical rhythm between the display, main
  row, mode switch and tiles is a consistent 16 px, and the last tile row now
  clears the footer.
- The Arrange mode shows four wider tiles in two columns, so the grid no longer
  leaves two empty cells.
- Secondary text uses a brighter grey (`faint`, about 4.8:1 on the background)
  and no label is smaller than 10 px.
- The footer reports the real export sample rate instead of a hard-coded
  `48 KHZ`, and the duplicated seed readout was removed; the right column shows
  the last exported file and its folder instead.
- BPM readouts drop the trailing `.0` (`128` instead of `128.0`).
- The preferred typefaces fall back through Segoe UI, Arial and JUCE's default
  when Bahnschrift is not installed.

### Added

- Chop edits can be undone and redone (Ctrl+Z, Ctrl+Shift+Z or Ctrl+Y, 32 steps).
- Ctrl+M reduces background motion; the choice is saved with the session, and
  the ambient backdrop clock dropped from 20 Hz to 15 Hz.
- Hovering the window shows the full text of a status error, which the strip
  otherwise ellipsizes.

### Fixed

- Documentation and theme comments referenced a 900 x 620 design and a
  `Designs/vortex-onyx.html` file that is not in the repository; both now match
  the 980 x 680 canvas that the code builds.

## [1.1.1] - 2026-12-22

UI consistency pass and Chops swap fix.

### Fixed

- Dragging a chop tile onto another one now swaps just those two chops instead
  of shifting every chop in between, so unrelated tiles stay put. The dragged
  tile follows the cursor as a translucent ghost, the hovered target shows a
  clear `SWAP HERE` state, and both swapped tiles glide into each other's slots
  with a brief highlight flash while page turns, menus and new drags wait for
  the transition.
- Interactive tiles no longer clip their hover lift, selected halo or drop
  highlight at the component edge; variation tiles, the main-loop row, key and
  HUD source BPM field now keep consistent alignment, spacing and ellipsis when
  content is long.
- Ghost button (tab/selector) selected state now eases in and out like the
  other controls instead of snapping; keyboard focus rings match each control's
  corner radius.
- Waveform region shading no longer accumulates progressively brighter layers
  toward later bars, and the playhead band is softer and better balanced.
- Round and pill buttons (preview, seed shuffle, input audition, hero slice,
  load sample, mode tabs, chop pager and renders) now reserve a paint margin so
  their shadows, glows and pressed offsets are no longer cut off at the
  component edge.
- The `Variations` / `Chops` switch is now a single recessed segmented control
  with calm active/hover states instead of two floating buttons, and the chop
  pager uses matching compact pills with a clear gap from the track.
- Grid spacing was rebalanced: the main-loop row is slimmer, the grid header
  gets its own band with breathing room, tile rows grew from a 4px to a 10px
  gutter, and the `Renders` button moved up into the top bar beside the preview
  button so the footer is reserved for the seed and version readouts.
- The footer/hint spacing was rebalanced, the display panel gained a soft drop
  shadow and sheen, and rows/tiles received subtle top highlights and bottom
  shading so the chrome reads as one cohesive Onyx surface.
- The editable `Source BPM` field now has rounded corners, a clean focus
  outline and breathing room below its label; focus rings on the round buttons
  follow their circular shape.
- Knobs no longer paint a faint hover box, and focus outlines across the custom
  controls are shown only for keyboard focus (Tab) so clicking or dragging with
  the mouse never draws a white rectangle around a control.

### Changed

- The editor window grew from 900 x 620 to 980 x 680 and every region was
  re-laid out around it: a taller top bar holding the HUD, preview and
  `Renders`, a wider display panel with a larger waveform well, roomier 188 x 91
  tiles in the 3 x 2 grid, a larger hero disc, evenly spaced knobs and a slim
  footer band, with no overlaps or clipping.
- The flat background gradient was replaced with a cached procedural Onyx
  backdrop (brushed hatch, fine dot grid, film grain, vignette and soft light
  pools) plus a slow ambient layer of drifting light and dust motes painted on
  its own child layer below the chrome, so background motion never repaints the
  interactive controls.
- Micro-animations were added across even the smallest details: status LED
  glow and busy pulse, crossfaded status/file/caption/pager text, eased enable
  and playing fades on buttons and knobs, play/pause glyph morphs, input-pill
  appear transitions, hero disc/content slide-fades, waveform and tile peak
  morphs, breathing empty-state hints, eased grid/playhead/drop-highlight
  fades and chop-tile content fades. Per-control timers stop once settled.

### Performance

- The animated backdrop is now split into a static surface baked once into an
  opaque RGB image (recut only on resize) plus a cheap ambient pass composited
  from that cache, instead of a full ARGB surface. This shrinks the backdrop's
  memory by ~25% and lowers the ambient clock from 24 Hz to a smooth-enough
  20 Hz, and it draws the sheen as a slim sweeping band rather than a
  full-window gradient. The background is still animated, just far lighter.
- The editor's 30 Hz timer now cheaply bails out while the plugin window is
  hidden (it still reaps finished worker jobs so threads never pile up), so a
  loaded-but-closed plugin does not keep redrawing.
- The busy status-LED pulse is throttled to ~15 Hz while preserving full-rate
  glow/text crossfades.
- Chop-drag and file-drop repaints are scoped to the grid/display regions
  instead of repainting the whole window on every pointer move.

## [1.1.0] - 2026-12-22

Milestone release collecting the improvement chain: resource and CPU
optimisation, UX gaps, Chops mode and test hardening/CI release evidence.

### Fixed

- Exported loop base names made only of dots (or whitespace and dots) now fall
  back to `Vortex Loop` instead of producing an empty file name; truncating a
  long name to 96 characters trims any trailing spaces or dots left behind.
- A rendered loop stays in the `Ready` state and remains auditionable and
  draggable if its exported WAV is moved or deleted outside the plugin; the
  missing main/variation file is re-exported on demand from the in-memory
  render.
- Cancelling a job now reaches the Rubber Band render and variation stages
  through an atomic cancel flag, so a superseded render stops promptly instead
  of running to completion while the next job starts.
- The audio thread no longer memset the two preview channels twice per block:
  the preview player already zeroes every channel it renders, so `processBlock`
  only clears host channels the preview does not write.
- Main-loop and variation tiles now reconcile their hover/pressed state after
  an external drag-to-host returns, so a drag that swallows mouse-exit events
  no longer leaves a stuck highlight.
- Pausing a preview now keeps the last selected tile visibly selected (and
  resuming continues in that selection) instead of dropping the selection ring
  while the preview selection is still active; stopping via a new load/render
  clears the selection explicitly.
- Long main-loop titles are clamped and ellipsized before the WAV tag and
  mini-waveform instead of drawing underneath them.
- Added hover tooltips for the main controls, tiles, knobs, hero button and
  renders-folder menu.

### Changed

- The editor's 30 Hz timer now skips the full component-state sync when none of
  its inputs changed, rebuilds the top-bar tempo/key strings only when the BPM
  or analysis revision actually changes, and throttles the busy-state top-strip
  repaint to 15 Hz. An idle tick is now almost free.
- `onyx::uiFont`/`bodyFont` cache font instances by (size, weight, tracking)
  instead of re-running the system typeface lookup on every paint.

### Added

- Chops mode: the 3 x 2 area switches between `VARIATIONS` and `CHOPS`, showing
  numbered chop tiles with mini waveforms, paging and mouse-wheel paging.
  Left-drag reorders chops; right-click offers Reverse, Pitch (-12..+12),
  Repeat (x2/x3/x4), Mute and Reset. The hero becomes `RENDER CHOPS` and
  produces an auditionable/draggable final-output tile.
- `VortexCore::Chops` implements the chop edit model, validation, pitch caching
  (slot length preserved through Rubber Band), repeats, reversed slices, mute,
  splice fades, normalisation and cancellation.
- Chops export writes only the final loop WAV with ACID metadata (24-bit, exact
  loop length); per-chop WAVs are never emitted.
- Session state XML v4 persists Chops mode, chop edits and the plan signature.
  Older states load with Chops off, and edits are accepted on restore only when
  the signature matches and the list validates.
- Chops regression tests cover default/validation, reordering, mute, reverse,
  repeats, pitch cache/stretch, splice fades/normalisation, cancellation and
  final-loop-only export.
- Test hardening for edge paths: the bar/grid matrix now covers 2/4/8/16 bars
  and 2/4/8/16 slice grids plus the 1-bar odd path; new checks cover 1-bar and
  16-bar exact lengths, both time-ratio clamps, 96 kHz mono render/export,
  malformed WAV headers (short `acid`, bad `blockAlign`), cancellation at
  decode/analysis/planning/render/variation/chop boundaries, and a stored
  golden render hash for the loop plus six variations.
- Release 1.1.0: `CMakeLists.txt` version, updated README/CHANGELOG, Windows CI
  test/benchmark/VST3 artifact confirmation, and tag `v1.1.0` publishing the
  versioned zip with SHA-256 through the release job.
- Manual source-tempo override in the top bar (`SOURCE BPM`): type any value
  from 20 to 300 BPM, or `AUTO`/empty to use the detected tempo. The value is
  persisted in the session and invalidates a rendered loop so it is re-sliced
  at the corrected stretch ratio. Out-of-range or malformed entries are
  rejected with an explanatory notice instead of being stored.
- Configurable renders folder: the new `RENDERS` button in the footer can open
  the folder, choose a custom location, or reset to the default
  `Documents/Vortex/Renders`. The chosen absolute path is persisted in the
  session (backward-compatible `VortexState` attribute; existing projects
  without it keep the default folder) and is used for all subsequent exports.
- Regression checks for the 20–300 BPM source-tempo guard and automatic
  fallback when a stored manual tempo is out of range.
- Lightweight CI baseline benchmark (`VortexBenchmark`) measuring analysis,
  planning, Rubber Band render and six-variation generation time plus estimated
  audio-buffer memory, and a preview-player per-block cost so the audio-thread
  budget is measurable.
- Regression tests for dot-only/truncated base names, mid-render/mid-variation
  cancellation, and for the preview player fully clearing the block it is given
  (the contract the processor now relies on).

## [1.0.0] - 2026-12-20

Phase 4 - polish, performance, packaging and release.

### Added

- Versioned Windows VST3 package (`Vortex-1.0.0-Windows-VST3.zip`) containing
  the VST3 bundle, `README.md`, `CHANGELOG.md` and `LICENSE`, plus a SHA-256
  checksum.
- Tag-driven release pipeline: pushing a `v*` tag publishes a GitHub Release
  from the CI-built package.
- Release version shown in the editor footer from the CMake project version.
- Preview resampling checks for 96 kHz stereo clips and right-channel-only
  output layouts.

### Changed

- Real-time preview interpolation now resolves the wrapped Hermite taps once
  per output sample and reuses the left result for mono clips instead of
  interpolating each output channel separately.
- Variation generation computes the DC-free base loop once and shares it across
  all non-straight styles, removing repeated full-loop copies and DC passes.
- The round preview button is enabled whenever any clip can be auditioned,
  including the raw analysed input when no rendered loop exists yet.

## [0.4.0] - Phase 3b / Onyx refinement

- Onyx 900 x 620 monochrome UI with explicit Empty / Analysed / Rendering /
  Stale / Ready view states and a 3 x 2 grid of six seeded variations.
- Layered 3D rotary knobs rotated by vertical drag (wheel steps, double-click
  resets); popup menus removed.
- Larger Bahnschrift / Segoe UI typography and 60 Hz frame-rate-independent
  easing for hover, press, selection and fade transitions.
- Input audition: the `INPUT` pill or a click on the waveform plays the raw
  analysed source through the same synced, lock-free preview handshake.
- Real failures set the error state; non-fatal engine warnings appear as a
  compact informational notice and long text is ellipsized.
- Key HUD no longer duplicates the mode (`A` + `MINOR`, meta line `A minor`).

## [0.3.0] - Phase 3

- Obsidian 720 x 768 UI with click-to-audition tiles and drag-to-FL tiles.
- Host-synced in-plugin preview (`Core/PreviewPlayback.*`): lock-free clip
  generation handshake, PPQ / sample-position sync, 44.1 kHz resampling, loop
  wrap and 8 ms fades with no audio-thread allocation.
- Session state XML v3 preserving transpose, seed and legacy style field.

## [0.2.0] - Phase 2

- In-key transposition baked into the single Rubber Band stretch pass, with
  transposed ACID root note and file names.
- Six deterministic arrangement styles on the rendered slice grid: Straight,
  Drop, Stutter, Roll, Reverse and Half Time, joined with equal-power splice
  fades and fixed loop length.
- Per-variation WAV export and drag tiles; seed shuffle and regeneration.

## [0.1.0] - Phases 0-1

- JUCE 9 / Rubber Band 4 VST3 skeleton, Windows CI, WAV export and external
  drag-and-drop.
- JUCE-free offline engine: import, analyse (onsets, tempo, key), time-map,
  Rubber Band stretch, normalise, 24-bit WAV + ACID export.
- Core and JUCE/Rubber Band test suites run by CTest on Windows CI.
