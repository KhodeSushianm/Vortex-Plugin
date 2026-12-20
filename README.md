# Vortex

> A melodic sampler and loop generator plugin for FL Studio (VST3, Windows).

Vortex turns melodic / instrumental samples into ready-to-use 4- or 8-bar loops:
drop a sample in, set the chop grid, hit **Slice**, and drag the result straight
onto FL Studio's Playlist.

> **Scope:** melodic and instrumental material only (synths, keys, strings, pads,
> vocals, etc.). Drum/percussion samples are intentionally not supported.

## Status

| Phase | Description | State |
|---|---|---|
| 0 | Spike: toolchain, CI, host tempo, playback, WAV export, external drag-and-drop, Rubber Band | ✅ done |
| 1 | Offline engine: import → analyze → time-map → slice → export | ✅ done |
| 2 | Arrangement engine (in-key transposition, styles, variations) | ⏳ |
| 3 | UI (minimal 3D, neutral palette, soft animations) + synced preview | ⏳ |
| 4 | Polish, optimise, package, release | ⏳ |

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
    LoopRenderer.*      tile → stretch → clean → normalise
    LoopExporter.*      file naming, folders, 24-bit + ACID, per-slice export
    OfflineEngine.*     import → analyse → time-map → slice pipeline
    OfflineStretch.*    Phase 0 wrapper, kept only for the legacy test binary
    TestTone.*          Phase 0 click fixture, used by the tests only
    WavExport.*         Phase 0 JUCE writer, used by the tests only
  Adapters/             JUCE file decoder, Rubber Band stretcher
  Plugin/               processor (host state; silent until Phase 3 preview) and editor
Tests/
  CoreTests.cpp         engine tests, no JUCE required
  TestMain.cpp          JUCE/Rubber Band integration + Phase 0 tests
docs/phase-1.md         design notes, test matrix, measurements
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
    Source/Core/Stretcher.cpp Source/Core/LoopRenderer.cpp Source/Core/LoopExporter.cpp \
    Source/Core/OfflineEngine.cpp Source/Core/Dsp/Fft.cpp Source/Core/Analysis/*.cpp \
    -o core_tests && ./core_tests
```

## Using it in FL Studio

1. Load **Vortex** as a VST3 instrument.
2. Drop a melodic sample on the window (or press **LOAD SAMPLE**).
3. Check the detected tempo/key; adjust **bars** and **slices/bar**.
4. Press **SLICE** — the loop is rendered at the host tempo.
5. Drag the tile onto the Playlist or Channel Rack. The WAV carries ACID tempo
   metadata, so FL Studio imports it in time.

Renders land in `Documents/Vortex/Renders/`.

## Known limitations

* Windows VST3 only (Phase 4 adds other formats/platforms if needed).
* 4/4 is assumed for bar length and accenting; odd meters arrive with Phase 2.
* Tempo detection is octave-ambiguous on material whose pulse is genuinely
  ambiguous (e.g. 8th-note-only patterns); the analyser reports its confidence
  and the half/double alternative so a manual override can follow.
* No in-plugin synced preview yet — the drag-to-Playlist path is the audition
  route until Phase 3.
* The analyser is not a stem separator: polyphonic mixes work, but onsets in
  dense material are less precise than in single-instrument loops.

## License

GPL-3.0-or-later (required by the Rubber Band Library's GPL license).