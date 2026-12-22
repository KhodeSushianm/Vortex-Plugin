# Phase 3b - Onyx UI redesign (shipped)

Goal: replace the Obsidian 720 x 768 interface with the approved **Onyx**
980 x 680 dark minimal design, without changing any engine, export, state or
preview-handshake behaviour.

## Scope

| In | Out (later phase) |
|---|---|
| Onyx visual system: monochrome white/silver on charcoal, airy spacing | Resizable / multi-theme UI |
| Fixed 980 x 680 horizontal editor | MIDI-triggered sampler playback |
| Hero **SLICE** disc + progress ring, three rotary knobs, seed strip | Tempo-following re-render without SLICE |
| 3 x 2 variation grid after SLICE (always six seeded styles) | Live re-render while dragging a knob |
| Explicit view states: Empty / Analysed / Rendering / Stale / Ready | Waveform recording / editing |

## Shipped behaviour

### 1. Onyx layout (980 x 680)

| Region | Contents |
|---|---|
| Top bar (h 48) | Vortex mark + `VORTEX` wordmark, live `TEMPO` / `KEY` HUD, round preview play/pause (28 px), status LED + label (`Empty / Loaded / Working / Playing / Stale / Ready / Error`) |
| Display (22, 64, 536, 236) | Note badge, file name + sub-line (`Loaded` / `Analysed` / `Rendering`), ghost `Load sample` button, recessed waveform well (38, 120, 504, 145) with bar regions, slice gridlines and synced playhead, meta foot (`duration - rate - channels - key`) and display-state line |
| Main loop row (22, 312, 536, 56) | Silver arrow disc, `Main loop / DRAG TO FL STUDIO`, mini waveform, `WAV 24-BIT` tag; click auditions, drag exports |
| Grid (22, 380, 536, 208) | 3 x 2 tiles (172 x 99) with title, style subtitle, grip dots and mirrored waveform playhead; hidden in Empty/Analysed/Rendering behind a dashed empty-note; dimmed and inert in Stale |
| Right column (x 578, w 300) | 208 px hero (166 px silver disc, progress/spin/pulse ring), hero caption, `BARS` / `GRID` / `TRANSPOSE` knobs, seed strip (`SEED XXXX` + dice shuffle), usage hint |
| Footer (y 598..620) | `SEED XXXX - 48 KHZ / 24-BIT WAV + ACID` and `V0.4 - ONYX` |

Palette: `#0b0c0e / #101216 / #0a0b0d` background wash with a faint top glow,
`#15171b` surfaces, `#07080a` waveform well, `#f2f4f7` text, `#8a9099 / #5c626c`
muted text, `#c9cfd8 / #f6f8fb` silver/white accent, `#d9694c` errors only.
Typography: **Bahnschrift** display/labels and **Segoe UI** body copy at larger,
clearer sizes. Hover/press/selection/fade transitions use frame-rate
independent exponential easing driven by 60 Hz timers that stop once settled;
continuous animation is limited to preview playheads, the render ring/spin and
the stale hero pulse (4.2 s spin, 4.8 s pulse).

### 2. Controls

* **Hero** - `SLICE` in Empty/Analysed/Ready, `S L I C E` while rendering
  (progress ring + `Rendering NN%` caption), `RE-SLICE` with the slow pulse
  when the render is stale. Hero sub-label always shows `{bars} bars - {bars *
  grid} slices`; disabled at 35% opacity in Empty.
* **Knobs** - vertical mouse drag rotates through the allowed values (`Bars`
  2/4/8/16, `Grid` 2/4/8/16 slices per bar, `Transpose` -12..+12 semitones) with
  smoothly eased angular/snap motion and stepped changes; mouse wheel steps;
  double-click resets to 4 / 8 / 0. No popup menus. Each dial has a layered
  machined bezel, detent ticks, recessed value arc, knurled cap, medallion and
  glowing pointer.
* **Seed** - dice button advances the saved seed by 1; a render in progress
  disables knobs, seed and load.
* **Preview (input + output)** - the round top-bar button, main row and tile
  clicks audition rendered output; the `INPUT` pill inside the waveform well
  (or clicking the waveform) auditions the raw analysed source clip. All paths
  share the Phase 3 synced handshake (45 ms fade-switch, generation ownership,
  retired clip ack, zombie fallback at teardown). The waveform shows source
  peaks and its playhead while input auditioning is active, then returns to the
  rendered loop waveform.
* **Key HUD** - displays root note (`A`) and mode unit (`MINOR`/`MAJOR`) once;
  the display meta shows the full key (`A minor`), avoiding duplicated units.
  The meta key preview after transpose reads `source -> target (+N)`.

### 3. View states and staleness

| State | Condition | Behaviour |
|---|---|---|
| Empty | no sample analysed | empty drop-zone copy in the waveform well, hero disabled, dashed empty-note |
| Analysed | `analysed.ok`, no render | source waveform with meta, hero ready, grid prompt |
| Rendering | worker job running | waveform at 55%, spinning progress ring, live percent caption, status LED pulses, `Working` |
| Stale | render invalidated by bars / grid / transpose / seed / host tempo | previous waveform, main row and tiles stay visible but dimmed to 42% and non-interactive; exported WAV files and preview clips are deleted; hero shows `RE-SLICE`; meta previews `source -> target (+N)` from the new settings |
| Ready | loop rendered and WAV exported | rendered waveform with bar/slice regions, active main row and six tiles, `SLICE` back to active |

Only real failures (decode/render/export errors, missing sample path) set the
top-bar label and LED to `Error` and show the message in `#d9694c` in the
display-state line; the message is ellipsized and the meta line clips to the
remaining width so long text never overlaps. Non-fatal engine warnings (tiled
source, low key confidence, tempo-ratio clamp, channel clamp) leave the ready
state intact and appear as a compact informational notice in the display foot.

### 4. Always six variations

The Studio/Phase 2 style picker is removed from the editor. `makeRequest()`
always clears `variationStyles`, so every render builds all six seeded styles
(Straight, Drop, Stutter, Roll, Reverse, Half Time). The legacy
`SessionState::variationStyle` XML field is still read and written for state
compatibility but is ignored by the editor.

## Files

* `Source/Plugin/UI/OnyxTheme.h` - palette, typography, gradient/icon/peak
  helpers shared by the editor and controls.
* `Source/Plugin/UI/OnyxControls.cpp` - `VortexLookAndFeel`, `VortexIconButton`,
  `VortexGhostButton`, `VortexInputButton`, `VortexKnob`, `VortexHeroButton`,
  `VortexWaveView`, `VortexMainRow`, `VortexResultTile`.
* `Source/Plugin/PluginEditor.h/.cpp` - editor layout, painted chrome, state
  machine, jobs, export/drag, synced preview (input source + rendered output).
* `CMakeLists.txt` - adds `Source/Plugin/UI/OnyxControls.cpp` to the `Vortex`
  target.
