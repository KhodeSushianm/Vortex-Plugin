# Vortex

> A melodic sampler and loop generator plugin for FL Studio (VST3, Windows).

Vortex turns melodic / instrumental samples into ready-to-use 2-, 4- or 8-bar loops:
drop a sample in, set the chop grid, hit **Slice**, and drag the result straight
onto FL Studio's Playlist. Phase 2 adds in-key transposition and a family of
seeded arrangement variations (Straight, Drop, Stutter, Roll, Reverse, Half Time)
on the same sample-accurate grid. Phase 3 introduces the **Obsidian** 3D UI and
an in-plugin preview that locks to the host transport.

> **Scope:** melodic and instrumental material only (synths, keys, strings, pads,
> vocals, etc.). Drum/percussion samples are intentionally not supported.

## Status

| Phase | Description | State |
|---|---|---|
| 0 | Spike: toolchain, CI, host tempo, playback, WAV export, external drag-and-drop, Rubber Band | ✅ done |
| 1 | Offline engine: import → analyze → time-map → slice → export | ✅ done |
| 2 | Arrangement engine: in-key transposition, styles, seeded variations | ✅ done |
| 3 | UI (minimal 3D, neutral palette, soft animations) + synced preview | ✅ done |
| 4 | Polish, optimise, package, release | ⏳ |

## What Phase 3 does

Phase 3 replaces the Phase 1/2 panel UI with the **Obsidian** design — a matte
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
    LoopExporter.*      file naming, folders, 24-bit + ACID, per-slice export
    OfflineEngine.*     import → analyse → time-map → slice → variations pipeline
    OfflineStretch.*    Phase 0 wrapper, kept only for the legacy test binary
    TestTone.*          Phase 0 click fixture, used by the tests only
    WavExport.*         Phase 0 JUCE writer, used by the tests only
  Adapters/             JUCE file decoder, Rubber Band stretcher
  Plugin/               processor (host state + synced preview hosting) and Obsidian editor
Tests/
  CoreTests.cpp         engine + preview playback tests, no JUCE required
  TestMain.cpp          JUCE/Rubber Band integration + Phase 0 tests
docs/phase-1.md         design notes, test matrix, measurements
docs/phase-2.md         arrangement engine design and shipped behaviour
docs/phase-3.md         Obsidian UI + synced preview design and playback protocol
```

## Build & test (CI)

CI runs on every push and pull request (`windows-latest`):

```
cmake -S . -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Vortex_VST3 VortexTests --parallel
ctest --test-dir build -C Release --output-on-failure
```

`VortexCoreTests` is attached to `VortexTests` as a build dependency, so both
suites are built and executed by the existing steps. The packaged
`Vortex-Windows-VST3.zip` is uploaded as the workflow artifact
`Vortex-VST3-Windows`.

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
3. Check the detected tempo/key; adjust **bars** and **slices/bar**.
4. Optionally set **transpose** and pick an arrangement style (or **All styles**).
5. Press **SLICE** (or **GENERATE**) — the loop is rendered at the host tempo and
   the selected variations are built and exported. **SHUFFLE** advances the seed
   for Drop/Stutter; any setting change asks for a rebuild.
6. Click a rendered tile (or the round play button) to audition it. While FL
   Studio is playing the preview locks to the Playlist bar lines; with the
   transport stopped it free-runs so you can still hear the loop. Click again
   to stop.
7. Drag the main tile or any variation tile onto the Playlist or Channel Rack.
   The WAV carries ACID tempo and transposed root-note metadata, so FL Studio
   imports it in time and in key.

Renders land in `Documents/Vortex/Renders/`.

## Known limitations

* Windows VST3 only (Phase 4 adds other formats/platforms if needed).
* 4/4 is assumed for bar length and accenting; odd meters are not detected yet.
* Transposition uses the detected key; if detection confidence is low the engine
  falls back to chromatic semitones and shows a warning. The editor's transpose
  picker covers ±12 semitones (the engine accepts ±24).
* Changing transpose, style, seed or grid invalidates the current export; press
  SLICE/GENERATE again to rebuild (there is no live re-render).
* Tempo detection is octave-ambiguous on material whose pulse is genuinely
  ambiguous (e.g. 8th-note-only patterns); the analyser reports its confidence
  and the half/double alternative so a manual override can follow.
* The preview is a dry, host-synced audition bus (loops at the rendered tempo,
  0.85 gain); it is not yet a mastered monitor path or MIDI-triggered sampler.
* Changing the host tempo after a render invalidates both the exported tiles and
  the preview until SLICE/GENERATE is pressed again.
* The analyser is not a stem separator: polyphonic mixes work, but onsets in
  dense material are less precise than in single-instrument loops.

## License

GPL-3.0-or-later (required by the Rubber Band Library's GPL license).