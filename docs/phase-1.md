# Phase 1 — Offline engine

Phase 1 turns the Phase 0 spike into a working loop generator: **import →
analyse → time-map → slice → export**, with no plugin host involved until the
final drag onto the Playlist.

Design goals:

* **Testable without JUCE.** The whole engine lives in `VortexCore`, a C++23
  static library with no JUCE dependency. `Tests/CoreTests.cpp` builds it with a
  plain compiler and runs 143 assertions in about a second.
* **No audio-thread work.** Analysis and stretching are slow, allocation-heavy
  operations; the editor runs them on a worker thread and only touches the audio
  thread to read host tempo.
* **Deterministic lengths.** Every stage returns sample-exact frame counts so the
  loop lines up with the DAW grid (`loopFrames` is computed, not measured).

## Pipeline

```
EngineRequest
  └─ IAudioDecoder (JUCE adapter)      ── AudioClip: planar float, native SR
      └─ analyzeClip()                 ── AnalysisResult: bpm, key, onsets, stats
          └─ makeLoopPlan()            ── LoopPlan: ratio, loopFrames, slice grid
              └─ renderLoop()          ── IStretcher (Rubber Band R3) + cleanup
                  └─ exportLoop()      ── 24-bit WAV + ACID chunk
```

`OfflineEngine` exposes three entry points so the UI never re-does work:

| Call | Used by | Work |
|---|---|---|
| `loadAndAnalyze()` | drop / **LOAD SAMPLE** | decode + analyse |
| `renderFromAnalysis()` | **SLICE** | plan + stretch + clean |
| `run()` | tests / CLI | both, with progress + cancellation |

Cancellation is a `std::atomic<bool>` polled between stages; a cancelled run
returns `ok == false, error == "cancelled"` rather than a partial loop.

## Analysis

### Onsets — `Analysis/OnsetDetector`

1. Hann-windowed frames (1024 samples, 256 hop at 44.1/48 kHz; 512 below 32 kHz).
2. Magnitudes are log-compressed (`log1p(11 · mag)`), differenced against the
   previous frame and rectified — classic spectral flux.
3. The envelope is peak-picked against an adaptive threshold: `median(±12
   frames) · 1.6 + 0.055`, with a 45 ms minimum gap.
4. Each accepted onset is refined in the time domain to the first sample that
   crosses 25 % of the local peak, which matters for transient snapping.

Silence returns `valid == false` instead of an empty grid.

### Tempo — `Analysis/TempoEstimator`

Autocorrelation of the onset-strength envelope, evaluated over the lag range that
corresponds to 60–200 BPM:

* the envelope mean is removed so density does not bias the result;
* a log-normal prior (centre 120 BPM, 0.9 octave width) breaks near-ties;
* the winning lag is refined by parabolic interpolation;
* **octave correction**: a click train correlates equally well at the beat and at
  two beats, so the shortest lag whose score is within 12 % of the strongest is
  preferred. Without this, 174 BPM reads as 87 BPM.
* phase is found by sliding one period and taking the maximum onset energy;
* confidence is `rawScore / zeroLagScore`, and half/double readings are reported
  separately rather than silently corrected.

If autocorrelation fails, the median inter-onset interval provides a fallback at
reduced confidence; if that also fails, the fallback tempo (120 BPM) is used and
the UI says so.

### Key — `Analysis/KeyDetector`

Chromagram from 4096-point FFT frames restricted to 55 Hz–2 kHz (above that,
harmonics dominate), square-root weighted so loud partials do not swallow the
chord tones. The 12-bin chroma is correlated against the Krumhansl-Kessler major
and minor profiles over all 12 rotations; confidence combines the winning
correlation with its margin over the runner-up.

Key is metadata in Phase 1 (file name, ACID root note) and becomes the basis for
in-key transposition in Phase 2.

## Time map — `Core/TimeMap`

`makeLoopPlan()` is pure arithmetic, so it is fully unit-tested:

```
timeRatio           = sourceBpm / targetBpm
loopFrames          = bars × beatsPerBar × 60 / targetBpm × sampleRate
sourceFramesNeeded  = round(loopFrames / timeRatio)
sliceMarkers[k]     = round(loopFrames × k / sliceCount)     k = 0…sliceCount
sourceSliceStarts[k]= round(sliceMarkers[k] / timeRatio)
```

Guard rails:

| Rule | Behaviour |
|---|---|
| `bars ∈ {1, 2, 4, 8, 16}`, `slicesPerBar ∈ {2, 4, 8, 16}` | rejected with a message |
| `targetBpm ∈ [20, 300]`, finite source BPM | rejected with a message |
| `timeRatio` outside 0.5–2.0 | clamped, warning added |
| `sourceFramesNeeded > sourceFrames` | `tiled = true`, warning added |
| slice marker within 35 ms of an onset | snapped, `snappedSliceCount++` |
| snapping would reorder the grid | snapped marker is discarded |

Markers are always strictly increasing and end exactly on `loopFrames`.

> **Correction (post-merge).** The first version of this code took
> `loopFrames × ratio` of source and then stretched it *by* `ratio`, which
> shortened the loop by `ratio²` and padded the tail with silence. The plan now
> consumes `loopFrames / ratio`, the renderer rejects a short backend render
> instead of padding it, and the test suite asserts the rendered tail carries
> as much energy as the head.

## Rendering — `Core/LoopRenderer`

One Rubber Band pass for the whole loop rather than one pass per slice: per-slice
stretching introduces a phase discontinuity at every boundary, which is audible
as a click and drifts the groove. Slices are therefore *markers* on a continuous
render, plus optional per-slice WAV export.

Steps: tile (if needed) → stretch → trim/pad to `loopFrames` → DC removal →
4 ms equal-power edge fades → peak normalise to -1 dBFS. A backend that fails or
returns nonsense is surfaced as an error, never silently zero-filled.

## Export — `Core/LoopExporter`

`Name_128bpm_4bar_Cmaj.wav`, illegal characters replaced, duplicates suffixed with
` (2)`.

24-bit PCM plus an `acid` chunk, which is what makes the drag-to-Playlist flow
feel native in FL Studio:

| Offset (from chunk body) | Field | Value |
|---|---|---|
| 0 | flags (DWORD) | `0x2` loop, `0x4` root note valid, `0x8` tempo valid |
| 4 | root note (WORD) | MIDI note of the detected key root |
| 12 | numBeats (DWORD) | `bars × beatsPerBar` |
| 16 / 18 | meter denominator / numerator | 4 / 4 |
| 20 | tempo (float) | host tempo |

The chunk is verified by an independent parser in the tests (`wave` module /
manual offsets), not just by our own reader.

## Tests

`Tests/CoreTests.cpp` — 143 checks, no JUCE:

| Suite | Coverage |
|---|---|
| FFT | forward vs naive DFT, inverse round trip, spectral peak location |
| AudioClip | peak/RMS/DC, normalise, mono, range clamping, silence bounds, tiling, fades |
| WavIo | 24-bit + ACID round trip, 16-bit, float, truncated/invalid input |
| OnsetDetector | 128 BPM click train (count + spacing), silence, tiny clip |
| TempoEstimator | 72/96/128/174 BPM, confidence, beat grid, IOI fallback |
| KeyDetector | C major scale, A harmonic minor, silence, naming, MIDI mapping |
| TimeMap | exact loop frames, ratio invariant, tiling, clamped ratio, snapping, invalid input |
| LoopRenderer | exact length, normalisation, edge fades, head/tail energy, backend failure |
| LoopExporter | file naming, 24-bit + ACID values, per-slice files, unique names |
| OfflineEngine | end-to-end run, tempo detection, manual override, cancellation, decoder failure |

`Tests/TestMain.cpp` adds the JUCE/Rubber Band integration path: a real 120 BPM
click WAV → `JuceFileDecoder` → engine → `RubberBandClipStretcher` → export →
read back with `juce::WavAudioFormat`, plus the Phase 0 stretch/export tests.

Measured on the reference machine (Linux, g++ 14, single core):

| Operation | Time |
|---|---|
| 4-bar loop, 8 s output, Rubber Band R3 | ~470 ms |
| Full engine run incl. analyse + 32 slices | ~500 ms |
| Core test suite (143 checks) | ~1 s |
| Core test suite under ASan + UBSan | all green |

## Phase 0 fixes folded in

* **CI never finished** (run #1 stuck in `in_progress`) — tests and build targets
  are now explicit, and `VortexCoreTests` runs without a display or audio device.
* `getStateInformation()` persisted the *host* tempo and restored it, which is
  wrong (the DAW owns tempo). State now stores sample path, bar count, grid and
  manual BPM override.
* `fadeEdges()` used a cosine on the fade-out, so the last sample kept full gain
  (audible click on every loop). Both edges are now sine ramps to zero.
* The Phase 0 stretcher dropped its start delay via `getStartDelay()`, which is
  always 0 in offline mode; the adapter now relies on offline delay compensation
  and trims/pads to the exact length.
* `WavExport` used the deprecated JUCE writer API; it now delegates to the single
  core WAV writer.
* Test helper hard-coded 48 kHz when estimating frequency by zero crossings.
* Starting the transport mid-bar fired a click on the first sample; the beat
  index is now seeded from the playhead so clicks land on beats.

## Next: Phase 2

* in-key transposition using the detected key and a pitch-scale plan;
* styles/variations (slice reordering, stutter, reverse) on top of `LoopPlan`;
* meter detection to replace the 4/4 assumption;
* a manual tempo/key override control (the engine already accepts
  `manualSourceBpm`).
