# Vortex

> A melodic sampler and loop generator plugin for FL Studio (VST3, Windows).

Vortex turns melodic / instrumental samples into ready-to-use 2-, 4- or 8-bar loops:
drop a sample in, set the chop grid, hit **Slice**, and drag the result straight
onto FL Studio's Playlist. Phase 2 adds in-key transposition and a family of
seeded arrangement variations (Straight, Drop, Stutter, Roll, Reverse, Half Time)
on the same sample-accurate grid. Phase 3b replaces the Obsidian UI with the
monochrome **Onyx** 980 x 680 interface and keeps the in-plugin preview that
locks to the host transport. Phase 4 splits the v1.0.0 release: preview and
variation hot paths are tuned, audition states are polished, and Windows
packaging is versioned with checksums and tag-driven GitHub releases. **Chops
mode** adds a per-slice editor on the same rendered loop: place chops in any
slot, leave slots empty, reverse, pitch-shift, repeat, mute or reset them, then
render and export one final loop.
**Arrange mode** (Phase 5) adds four feature-aware structural arrangements built
from the same rendered slices: Faithful Flow, Energy Arc, Broken Groove and
Breakdown Return; its engine stays available for legacy sessions while the
current pad opens in `CHOPS` and `FX` modes.
**FX rack mode** runs the final loop through eight effect slots with fourteen
effects, per-slot amount, mode and post-effect `Tone`, master HP/LP filters and
global bypass, collapse, wet-only, tail and mix controls. The preset browser
stores favourites and user chop/FX presets in session XML v10.

> **Scope:** melodic and instrumental material only (synths, keys, strings, pads,
> vocals, etc.). Drum/percussion samples are intentionally not supported.

## Status

| Phase | Description | State |
|---|---|---|
| 0 | Spike: toolchain, CI, host tempo, playback, WAV export, external drag-and-drop, Rubber Band | ✅ done |
| 1 | Offline engine: import → analyze → time-map → slice → export | ✅ done |
| 2 | Arrangement engine: in-key transposition, styles, seeded variations | ✅ done |
| 3 | Obsidian 3D UI + synced preview | ✅ done |
| 3b | Onyx 980 × 680 redesign, 6-variation grid, explicit view states | ✅ done |
| 4 | Polish, optimise, package, release | ✅ done (v1.0.0) |
| 5 | Intelligent arrangement: four feature-aware arrangements + Arrange mode | ✅ done (v1.2.0) |
| 6-7 | Chops mode, memory/CPU/UX improvements, test hardening | ✅ done (v1.1.0) |

Current build: **v1.6.1** in `CMakeLists.txt`, with the RevChop-style eight-slot
chop pad, eight-slot/fourteen-effect FX rack, preset browser and session XML v10.

The editor is a compact single-panel RevChop layout in the Onyx palette: a top
bar (two-tone wordmark, preset pill with page arrows, GENERATE with a dice
glyph, undo/redo glyph buttons, shuffle, settings gear, `2x OS` pill, BYPASS and
a status LED), a `CHOPS | FX` tab switch, the centred `CHOP MODE / LENGTH`
segmented control with a FADE dial, a two-row pad of eight tall chips per row
(`FORWARD` above `REVERSED`) over concentric rings, a right column with
PROCESS / audition / DRAG TO EXPORT / NEW SOURCE, and a bottom strip with
PITCH and OUTPUT horizontal sliders around the large central MIX dial. The FX
page swaps the pad for eight tall effect cards with display graphs and two
parameter knobs, and the footer swaps MIX for the master HP/LP filter. The
earlier waveform/hero pipeline stays in the code base but is hidden.

## What v1.1.0 does

The v1.1.0 milestone completes the improvement chain on top of the 1.0.0
release:

* **Resources and performance** — bounded imports, shared decoded source,
  idle-timer gating, cached fonts and a leaner audio-thread preview path.
* **UX gaps** — manual source-tempo override, configurable renders folder,
  drag-hover cleanup, stable pause selection and tooltip polish.
* **Chops mode** — editable per-slice tiles with drag-to-place and a right-click
  Reverse/Pitch/Repeat/Mute/Duplicate/Clear/Reset menu, a `RENDER CHOPS` hero, final-loop-only
  24-bit ACID export and session-state persistence (introduced in XML v4; the
  current session schema is XML v10).
* **Test hardening and release** — expanded edge-path coverage, golden render
  hash, cancellation checks at every stage boundary, benchmark evidence and a
  tag-driven `v1.1.0` Windows VST3 package with SHA-256 checksum.

## What Phase 4 does

Phase 4 completes the **v1.0.0** Windows release without changing the engine
contract, preview protocol, state XML format (v3 at that release) or Onyx layout:

* **Versioned release** — `CMakeLists.txt` declares version 1.0.0; the editor
  footer reads `V1.0.0 · ONYX` from the same `VORTEX_VERSION` definition the
  plugin is built with. See `CHANGELOG.md` for the release history.
* **Preview hot path** — the wrapped Hermite indices are resolved once per
  sample and shared across output channels, and mono clips are interpolated
  once then mirrored, instead of running a full interpolation pass per channel.
* **Variation memory/CPU** — one DC-free base copy is shared by all five
  rearranging styles (Straight still returns the untouched loop), removing
  repeated full-loop copies and DC passes while keeping byte-identical results.
* **Audition polish** — the round preview button is enabled as soon as the raw
  analysed source clip exists, so the header toggle falls back to input
  audition before any loop is rendered. Input clicks/waveform/tiles still share
  the same fade-switch preview handshake.
* **Packaging** — CI stages the VST3 bundle with `README.md`, `CHANGELOG.md`
  and `LICENSE` as `Vortex-1.0.0-Windows-VST3.zip` plus a `.sha256` checksum,
  uploaded in the `Vortex-VST3-Windows` artifact. Pushing a `v*` tag runs the
  same build/tests and publishes a GitHub Release with the package attached.

See `docs/phase-4.md` for the Phase 4 spec and install steps.

## Modes

Vortex is a chop pad. The mode switch in the 3 x 2 grid header offers `CHOPS`
and `FX`. The automatic variation and arrangement views are no longer shown:
their engine stays for old sessions, but the pad is the main view and opens by
itself after `SLICE`.

## What Chops mode does

After a loop is rendered, the pad opens with one tile per slice:

* **Numbered chop tiles** — every slice of the rendered loop gets a numbered tile
  with its own mini-waveform. The pad shows two rows of eight: the `FORWARD` row
  plays each slot as edited, and the `REVERSED` row previews the same slot
  reversed. Eight chops show per page with `PREV`/`NEXT` in the pad header;
  rolling the mouse wheel over a tile also turns pages.
* **Reverse, place and edit** — clicking a tile in the `REVERSED` row flips that
  slot between forward and reversed. Left-click and drag a tile from the upper
  row onto another slot to place that chop there; the source slot keeps its
  chop, so one slice can fill many slots. Right-click opens `Reverse`, `Pitch`
  (-12..+12 semitones), `Repeat` (x2/x3/x4), `Mute`, `Duplicate To Next Slot`,
  `Clear Slot`, `Shuffle Pad` and `Reset`. A cleared slot renders silence, so
  the loop can contain rests. Pitch edits preserve each slot's length using
  Rubber Band and are cached per slice/pitch pair.
* **Random pad** — the `RANDOM` button in the right column (or `Shuffle Pad`
  in a slot's right-click menu) builds a new seeded pad: random slices, rests,
  reverses, pitch shifts and repeats. `UNDO` restores the previous pad.
* **Render and audition** — the hero button becomes `RENDER CHOPS`. Rendering
  builds the final loop in the background, then shows an auditionable and
  draggable final-output tile (click to preview, drag to FL Studio).
* **Final-loop export only** — `RENDER CHOPS` writes one 24-bit WAV with an ACID
  chunk at the exact loop length, with splice fades and normalisation. No
  per-chop WAV files are written.
* **Invalidation and persistence** — changing bars, grid, transpose, source
  tempo or host tempo resets the chop edits and stale final output. Chops mode,
  edits, the plan signature, the FX rack, preset favourites and user presets are
  stored in session state XML v10; older sessions load with Chops off and
  default chops.

See `docs/chops.md` for the edit model, render pipeline and state details.

## What recording does

Press `LOAD SAMPLE` and choose `Record from DAW input (sidechain)`. Vortex
records the audio routed to its sidechain input until you press `LOAD SAMPLE`
again (`Stop recording and use take`). The take is saved as a 24-bit WAV in
`Documents/Vortex/Recordings/` and analysed like a normal sample, so you can
slice and chop it right away.

* Vortex is an instrument, so the sidechain input is optional. In FL Studio,
  route a mixer channel to Vortex's sidechain input before you record.
* A take holds up to 60 seconds.
* An empty take (no audio routed) is reported in the status line.

## What the effect rack does

After a loop is rendered, the mode switch also offers `FX`: eight effect slots
that run on the final chop render.

* **Eight slots, fourteen effects** — Low Pass, High Pass, Drive, Chorus, Delay,
  Reverb, Gate, Stutter, Halftime, Resample, Movement, Filter, Tape Stop and
  Freeze. Each tile is an FX card with a power LED, effect name, mode pill,
  amount readout and amount meter with a post-effect Tone marker.
* **Tile controls** — click a card to turn that slot on or off; drag horizontally
  on a card or roll the mouse wheel over it to change the amount (wheel steps
  of 5, drag about 2 px per percent; dragging a disabled slot enables it).
  Right-click opens the full menu: `Turn On`/`Turn Off`, `Effect`, `Mode`,
  `Amount` (0..100), `Tone` (0..100, 100 fully open), `FX Presets`, `Reset` and
  `Clear Rack`.
* **Presets and favourites** — `Off`, `Lo-Fi Tape`, `Dub Echo`, `Stutter Gate`,
  `Wide Chorus`, `Telephone` and 200+ built-in racks across all effects. The
  top-bar `PRESET` button opens the preset browser with `CHOP PRESETS` and
  `FX PRESETS` scopes, `MORE`/`FAVOURITES`/`OVERWRITE` tabs, hearts for
  favourites, and `ADD`/`OVERWRITE`/`DELETE` for user presets. The current rack
  and preset state are saved with the project.
* **Chain order** — slots run front to back. An off slot passes its input
  through, and an empty rack returns the loop unchanged.
* **Master FX page controls** — `BYPASS ALL FX`, `COLLAPSE UNUSED`, `FX ONLY`
  (wet signal without the dry loop), `INCLUDE FX TAIL` (two-second silent tail
  for delay/reverb ring-out), `FX MIX` (scales every enabled slot) and master
  HP/LP filter knobs.
* **Process and export** — the hero button becomes `PROCESS`. It renders the
  pad through the rack, writes one 24-bit WAV with an `FX` suffix when a slot
  is on, and shows the final tile for audition and drag to the DAW.
* **Tempo-aware effects** — Delay, Gate and Stutter follow the host BPM.
* **Persistence** — the rack, its mode, global FX controls, preset favourites
  and user presets live in session state XML v10 (`kind`, `amount`, `variant`,
  `tone` and `enabled` per slot); older sessions load with the rack off and
  eight default slots, Tone at 100.

See `docs/fx.md` for the effect ranges, card interactions, contract and state
details.

## What Phase 3b does

Phase 3b swaps the Obsidian window for **Onyx** — a dark, minimal 980 × 680
horizontal layout in white/silver on charcoal — while keeping every engine,
export, state and preview behaviour intact:

* **Onyx layout** — top bar with live Tempo/Key HUD and status LED; recessed
  waveform display with file meta and a display-state line; the `Main loop`
  drag row; a 3 × 2 grid of six variation tiles (always all six styles — the
  style picker is gone; the later pad replaces this grid with the Chops/FX
  rows); and a right column with the 208 px **SLICE** hero
  (progress ring, `S L I C E` while rendering, pulsing `RE-SLICE` when stale),
  `BARS` / `GRID` / `TRANSPOSE` knobs and the seed strip.
* **Explicit view states** — Empty, Analysed, Rendering, Stale and Ready drive
  the entire presentation: stale renders keep the previous waveform, main row
  and tiles visible but dimmed and inert, delete the old exported WAVs/clips,
  and preview the new key as `source → target (+N)` until SLICE is pressed.
* **Knobs** — drag vertically to rotate through the allowed values (smooth,
  eased motion; no popup menus), wheel steps, double-click resets to 4 / 8 / 0.
  The three dials are rendered with layered metal bezels, knurled caps and
  glowing pointers; the HUD key shows root + mode once (`A` + `MINOR`).
* **Audition input and output** — an `INPUT` pill in the waveform well (or a
  click on the waveform itself) plays the raw analysed sample; the main row,
  variation tiles and round header play/pause button audition the rendered loop
  and variations. All paths share the existing fade-switch preview handshake.
* **Typography & motion** — Bahnschrift display type and Segoe UI body copy at
  larger, clearer sizes with stronger contrast. Hover/press/selection/fade
  transitions use frame-rate-independent easing (~220–280 ms, 60 Hz while
  settling); continuous motion is limited to playheads, the render ring and a
  slower stale pulse.
* **Errors vs. notices** — only real failures turn the status label/LED into
  `Error` (red message in the display-state line, ellipsized so it cannot
  overlap the meta line). Non-fatal engine warnings (e.g. a tiled source or low
  key confidence) leave the loop ready and show as a compact informational
  notice in the display foot.

See `docs/phase-3b.md` for the full spec.

## What Phase 3 does

Phase 3 replaced the Phase 1/2 panel UI with the **Obsidian** design — a matte
graphite window with raised neumorphic cards, a restrained warm amber accent and
soft hover/press motion — and adds an audition path that keeps you inside FL
Studio:

* **Obsidian layout** (720 × 768 fixed): header with mark, title and live status
  pill; sample card with file info, loaded waveform and bar regions; four readout
  cards (Tempo, Key, Bars, Grid); the amber **SLICE** button alongside the
  transpose dial, **SHUFFLE** and **GENERATE**; seven style chips; the main
  drag-to-FL tile and a 2 × 3 grid of variation tiles with real mini-waveforms;
  a slim progress/status strip and a footer echoing the seed.
* **Real-time preview** (`Core/PreviewPlayback.*`) — rendered loops and
  variations are published to the processor through a lock-free, allocation-free
  handshake. The audio thread reads the clip directly, resamples with cubic
  Hermite interpolation (44.1 kHz sources on 48 kHz hosts included), wraps
  seamlessly at the loop boundary, mirrors mono to stereo and applies an 8 ms
  fade in/out with 0.85 master gain.
* **Host sync** — while FL Studio is rolling, the loop phase is derived from
  the host PPQ position (or `timeInSamples` when PPQ is unavailable) at the host
  tempo, so the preview restarts on bar lines in time with the Playlist. With
  the transport stopped it free-runs at the host BPM so a tile click auditions
  immediately.
* **Click to audition, drag to use** — click any variation tile or the main
  tile (or the round header play/pause button) to preview it; selected tiles
  glow amber and show a moving playhead on the waveform. Dragging a tile still
  exports/drops the 24-bit WAV to FL Studio. Switching clips while playing
  fades the old one out before publishing the new one.
* **Ownership safety** — the editor keeps published clips alive until the audio
  thread acknowledges a newer generation; clips never acknowledged (host not
  processing at teardown) are intentionally kept alive rather than freed under
  a running callback.

## What Phase 2 does

Phase 2 builds a variation family on top of one rendered loop, **without a second
tempo pass**:

* **In-key transposition** — `LoopPlan::pitchSemitones` is baked into the single
  Rubber Band stretch (`pitchScale = 2^(semitones/12)`, `timeRatio` unchanged).
  `Arrangement.h` maps musical intervals and scale degrees to semitones for the
  detected major/minor key; when key confidence is below 0.2 it falls back to
  chromatic semitones and adds a warning.
* **ACID metadata follows the audio** — the exported root note moves by the
  transposition (clamped to 0–127) and the file name carries the transposed key.
* **Six styles** over the rendered slice grid: `Straight` (identity), `Drop`
  (silences the last slice of bar 2 or bar 4), `Stutter` (repeats a non-first
  slice 2–4× within its own span), `Roll` (last slice repeated 4×), `Reverse`
  (final bar reversed), `Half Time` (each slice played twice, two bars collapse
  into one).
* **Deterministic** — a base seed picks choices such as the Drop/Stutter slice
  with a small xorshift RNG; the same request produces byte-identical audio.
* **Loop-safe edits** — every variation is exactly `loopFrames` long, removes DC,
  fades artificial splices with ~3 ms equal-power fades and re-normalises to
  −1 dBFS. Variations rearrange rendered regions; they never re-stretch slices.
* **Drag each variation** — the editor exports the main loop plus every
  generated variation (`<name>_<bpm>bpm_<bars>bar_<key>_<style>.wav`) and shows
  one draggable tile per variation. Style picker, transpose selector (−12…+12
  semitones), SHUFFLE (next seed) and GENERATE (rebuild) live in the new
  arrangement panel; the style and seed are saved with the project state.

## What Phase 1 does

The offline engine is a JUCE-free library (`VortexCore`) that turns a file into a
tempo-matched loop in five stages:

1. **Import** — WAV/AIFF/FLAC/MP3/OGG decode, mono/stereo, 8 kHz–384 kHz, 5-minute
   guard rail, channel clamp.
2. **Analyse** — silence trim, peak/RMS/DC/crest stats, spectral-flux onsets,
   tempo with octave correction, Krumhansl-Schmuckler key detection.
3. **Time-map** — source tempo → host tempo ratio, exact loop length in samples,
   slice grid, transient snapping, tiling when the source is shorter than the loop.
4. **Slice** — one continuous Rubber Band pass (R3, formant preservation) for the
   whole loop, DC removal, 4 ms edge fades, peak normalisation to -1 dBFS.
5. **Export** — 24-bit WAV with an `acid` chunk (tempo, bar count, meter, root
   note), so FL Studio imports the loop already knowing its tempo.

### Analysis details

| Stage | Method | Notes |
|---|---|---|
| Onsets | log-compressed spectral flux, adaptive median threshold, peak picking, sample-level refinement | ~5.8 ms hop at 44.1/48 kHz |
| Tempo | autocorrelation of the onset-strength envelope + log-normal prior + parabolic refinement, then octave correction | 60–200 BPM, reports half/double alternative |
| Key | chromagram (55 Hz–2 kHz) correlated against major/minor profiles | 12 roots × 2 modes |
| Quality | silence bounds, DC offset, peak, RMS, crest factor | warnings surface in the UI |

### Time-map rules

```
timeRatio  = sourceBpm / targetBpm          (output length / input length)
loopFrames = bars × beatsPerBar × 60 / targetBpm × sampleRate
sourceFramesNeeded = loopFrames / timeRatio
```

* `timeRatio` is clamped to 0.5–2.0 and the clamp is reported as a warning.
* A source shorter than `sourceFramesNeeded` is tiled with an equal-power
  cross-fade (8 ms), so a 2-bar sample can fill a 4-bar loop.
* Slice markers are computed on the sample-accurate grid, then snapped to the
  nearest detected transient (35 ms window, 8 ms minimum spacing).

## Layout

```
Source/
  Core/                 portable engine (no JUCE)
    AudioClip.*         planar clip + trim/normalise/tile helpers
    Dsp/Fft.*           radix-2 FFT + Hann/magnitude helpers
    WavIo.*             WAV reader (PCM8/16/24/32, float32) + writer (16/24/float + ACID)
    Analysis/           OnsetDetector, TempoEstimator, KeyDetector, AudioAnalyzer
    TimeMap.*           LoopPlan: ratio, loop length, slice grid, snapping
    Stretcher.*         IStretcher interface + deterministic linear fallback
    LoopRenderer.*      tile → stretch (tempo + pitch) → clean → normalise
    PreviewPlayback.*   JUCE-free real-time preview transport (interpolation, wrap, fades)
    Arrangement.*       key-aware intervals, seeded variations (6 styles)
    Chops.*             chop edits, validation, pitch-cached final-loop render
    LoopExporter.*      file naming, folders, 24-bit + ACID, per-slice export
    OfflineEngine.*     import → analyse → time-map → slice → variations pipeline
    OfflineStretch.*    Phase 0 wrapper, kept only for the legacy test binary
    TestTone.*          Phase 0 click fixture, used by the tests only
    WavExport.*         Phase 0 JUCE writer, used by the tests only
  Adapters/             JUCE file decoder, Rubber Band stretcher
  Plugin/               processor (host state + synced preview hosting) + Onyx editor
    UI/                 OnyxTheme.h (palette/helpers), OnyxControls.cpp (controls)
Tests/
  CoreTests.cpp         engine + preview playback tests, no JUCE required
  TestMain.cpp          JUCE/Rubber Band integration + Phase 0 tests
CHANGELOG.md            release history through v1.0.0
docs/phase-1.md         design notes, test matrix, measurements
docs/phase-2.md         arrangement engine design and shipped behaviour
docs/phase-3.md         Obsidian UI + synced preview design and playback protocol
docs/phase-3b.md        Onyx 980 x 680 redesign, controls, view states
docs/phase-4.md         v1.0.0 polish, performance, packaging and release
docs/chops.md           Chops mode editing, render pipeline, export and state
```

## Build & test (CI)

CI runs on every push and pull request (`windows-latest`):

```
cmake -S . -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Vortex_VST3 VortexTests --parallel
ctest --test-dir build -C Release --output-on-failure
```

`VortexCoreTests` is attached to `VortexTests` as a build dependency, so both
suites are built and executed by the existing steps.

The package step reads the version from `CMakeLists.txt` and uploads
`Vortex-<version>-Windows-VST3.zip` (VST3 bundle + README + CHANGELOG + LICENSE)
with a matching `.sha256` checksum in the workflow artifact
`Vortex-VST3-Windows`. For v1.0.0 the files were
`Vortex-1.0.0-Windows-VST3.zip` and `Vortex-1.0.0-Windows-VST3.zip.sha256`; for
v1.1.0 the same package step produces `Vortex-1.1.0-Windows-VST3.zip` and its
`.sha256` checksum.
Pushing a `v*` tag also runs the `release` job, which attaches both files to a
GitHub Release with generated notes. To install, extract the zip and copy
`Vortex.vst3` to `C:\Program Files\Common Files\VST3` (or your VST3 folder),
then rescan plugins in FL Studio.

`VortexCoreTests` has no JUCE dependency, so the engine can be developed and
tested anywhere with a C++23 compiler:

```
g++ -std=c++23 -O2 -I Source Tests/CoreTests.cpp \
    Source/Core/AudioClip.cpp Source/Core/WavIo.cpp Source/Core/TimeMap.cpp \
    Source/Core/Stretcher.cpp Source/Core/LoopRenderer.cpp Source/Core/PreviewPlayback.cpp \
    Source/Core/Arrangement.cpp Source/Core/LoopExporter.cpp Source/Core/OfflineEngine.cpp \
    Source/Core/Dsp/Fft.cpp Source/Core/Analysis/*.cpp -o core_tests && ./core_tests
```

## Using it in FL Studio

1. Load **Vortex** as a VST3 instrument.
2. Drop a melodic sample on the window (or press **LOAD SAMPLE**).
3. Check the detected tempo/key; drag the **Bars** and **Grid** knobs vertically
   (or scroll the wheel) to change them.
4. Optionally drag **Transpose** (-12..+12 semitones) and shuffle the **Seed**.
5. Press **SLICE** — the loop is rendered at the host tempo and the pad opens
   with the chop grid. Changing bars, grid, transpose, seed or the host tempo
   marks the result stale until **RE-SLICE** is pressed.
6. Audition the raw sample with the `INPUT` pill in the waveform (or by clicking
   the waveform). Audition the output by clicking a rendered tile, the main row,
   or the round play/pause button. While FL Studio is playing the preview locks
   to the Playlist bar lines; with the transport stopped it free-runs. Click
   again to stop.
7. Drag the main row or a final-output tile onto the Playlist or Channel Rack.
   The WAV carries ACID tempo and transposed root-note metadata, so FL Studio
   imports it in time and in key.
8. In `CHOPS`, drag an upper-row tile onto the slot where it should play, click
   a `REVERSED` row tile to flip a slot, or right-click for
   Reverse/Pitch/Repeat/Mute/Duplicate/Clear/Reset or `Shuffle Pad`; then press
   `RENDER CHOPS`. Audition or drag the final-output tile; only that final loop
   WAV is written. Changing bars, grid, transpose or tempo resets the edits.
9. In `FX`, click a card to turn a slot on or off, drag or roll the wheel on a
   card to change its amount, and right-click for all controls (effect, mode,
   amount, Tone, presets, reset). Use the master FX controls as needed, then
   press `PROCESS` to audition and drag the processed final loop. Open `PRESET`
   to load built-in chop/FX presets, mark favourites or save user presets.
10. To use audio from the DAW instead of a file, open the load menu and pick
    `Record from DAW input (sidechain)`.

Renders land in `Documents/Vortex/Renders/`.

## Known limitations

* Windows x64 VST3 only (no VST2, AU, AAX, standalone build or code-signed installer).
* 4/4 is assumed for bar length and accenting; odd meters are not detected yet.
* Transposition uses the detected key; if detection confidence is low the engine
  falls back to chromatic semitones and shows a warning. The editor's transpose
  picker covers ±12 semitones (the engine accepts ±24).
* Changing transpose, seed, grid or bars invalidates the current export; press
  SLICE again to rebuild (there is no live re-render).
* The engine still renders all six arrangement styles for legacy sessions; the
  current pad UI hides the variation/arrangement tabs and focuses on `CHOPS` and
  `FX`. The legacy `variationStyle` state value is kept for compatibility but
  ignored.
* Tempo detection is octave-ambiguous on material whose pulse is genuinely
  ambiguous (e.g. 8th-note-only patterns); the analyser reports its confidence
  and the half/double alternative so a manual override can follow.
* The preview is a dry, host-synced audition bus (loops at the rendered tempo,
  0.85 gain); it is not yet a mastered monitor path or MIDI-triggered sampler.
* Changing the host tempo after a render invalidates both the exported tiles and
  the preview until SLICE is pressed again. The same applies to Chops edits:
  bars, grid, transpose or tempo changes reset them, and only the final loop is
  exported in Chops mode.
* The analyser is not a stem separator: polyphonic mixes work, but onsets in
  dense material are less precise than in single-instrument loops.

## License

GPL-3.0-or-later (required by the Rubber Band Library's GPL license).