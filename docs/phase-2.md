# Phase 2 — Arrangement engine (shipped)

Goal: turn one rendered loop into a family of musically-related variations, in
key, on the same sample-accurate grid — without another tempo pass.

## Scope

| In | Out (later phase) |
|---|---|
| In-key transposition of a rendered loop | Synced in-plugin preview (Phase 3) |
| Variation styles over the slice grid | Full song arrangement across multiple loops |
| Deterministic (seeded) variation generation | Meter detection beyond 4/4 heuristics |
| Metadata + file naming for transposed/varied loops | New time-stretch backends |
| Minimal UI: style picker, transpose control, drag each variation | Visual redesign (Phase 3) |

## Shipped behaviour

### 1. Transposition happens at stretch time

`IStretcher` already takes an independent `pitchScale`, and it is verified
pitch-exact (220 Hz source: +3 st → 261.6 Hz, −2 st → 196.0 Hz, +7 st → 329.5 Hz,
all with exact lengths). So transposition is one more field on the plan, not a
second resampling pass.

* `LoopPlan` carries `pitchSemitones` (from `LoopSettings::transposeSemitones`,
  −24…+24) and `targetKeyRoot` (−1 when unknown).
* `renderLoop()` passes `pitchScale = 2^(semitones/12)` and leaves `timeRatio`
  untouched, so the loop length is unchanged for any transposition.
* `Core/Arrangement.*` provides `MusicalInterval`, `intervalSemitones()` and
  `keyAwareSemitones()` (major / natural-minor scale degrees, octave-aware,
  negative moves allowed). With an invalid key or `key.confidence < 0.2` it falls
  back to chromatic semitones (one semitone per degree) and appends a warning.
* `applyKeyContext()` sets `plan.targetKeyRoot` and records the
  low-confidence-transposition warning before rendering.
* The linear test fallback still rejects `pitchScale != 1.0` loudly; the real
  backend is Rubber Band (R3, formant preservation on by default).

### 2. ACID metadata and file names follow the audio

* `exportLoop()` computes the target root as `transposedKeyRoot(key.root,
  plan.pitchSemitones)` (only when the key is valid), writes the moved MIDI root
  note (`transposedRootMidiNote`, clamped 0–127) into the `acid` chunk, and puts
  the transposed key into the file name.
* `ExportSettings::variantSuffix` appends a style suffix after the key:
  `Vortex Loop_120bpm_4bar_Cmin_drop.wav`.

### 3. Variations operate on markers, not on stretched slices

Re-stretching each slice would reintroduce the phase discontinuity the renderer
avoids. Variations therefore re-arrange *regions of the already-rendered loop*
and re-join them with short equal-power fades.

| Style | Rule | Musical use |
|---|---|---|
| `Straight` | identity (byte-identical to the rendered loop) | reference |
| `Drop` | silence one slice (last slice of bar 2 or bar 4; falls back to the last slice of a 1-bar loop) | breathing room before a drop |
| `Stutter` | pick a non-first slice, repeat its prefix *n* times (2–4, seeded) inside the slice's own span | fill / build |
| `Roll` | last slice of the loop repeated 4× inside its span | transition fill |
| `Reverse` | final bar reversed (all bars before it untouched) | turnaround |
| `Half Time` | each slice of a bar pair played twice across the pair; 1-bar loops duplicate in place | half-time feel |

Rules that keep it honest:

* output length is always exactly `loopFrames` (splices are placed on the grid,
  never by scaling the whole buffer);
* 3 ms equal-power fades at every artificial splice, deduplicated per position;
* peak re-normalised to −1 dBFS, DC removed before rearrangement, no per-slice
  gain jumping;
* `Drop`/`Stutter` never touch the first slice, so the loop still starts on the
  downbeat;
* all generated samples are checked for NaN/Inf.

### 4. Determinism

`VariationSpec { style, seed, transposeSemitones }` plus a small xorshift32 RNG.
Each style derives a stable seed from `VariationRequest::baseSeed` via
`baseSeed ^ (0x9E3779B9 * (styleIndex + 1))`, so the same request produces
byte-identical audio. `SHUFFLE` advances the base seed; `GENERATE` rebuilds the
loop and the selected styles.

`Arrangement.cpp` exposes:

```cpp
struct VariationSpec { VariationStyle style; std::uint32_t seed; int transposeSemitones; };
struct LoopVariation { std::string name; VariationSpec spec; AudioClip audio; int acidRootNote;
                       int focusSlice; int repeatCount; };

bool generateVariations (const AudioClip& loop, const loop::LoopPlan& plan,
                         const analysis::KeyResult& key, const VariationRequest& request,
                         std::vector<LoopVariation>& output, std::string* error = nullptr);
```

Invalid plans, mismatched loop lengths, non-increasing markers, out-of-range
fade/peak settings are rejected with an error message.

### 5. Pipeline and editor

* `OfflineEngine::renderFromAnalysis()` takes an optional
  `std::vector<LoopVariation>*`; `run()` fills `EngineResult::variations`.
  `EngineRequest::variationStyles` (empty = all six) and
  `EngineRequest::variationSeed` control generation. No extra stretch pass is
  performed.
* Editor (`PluginEditor.*`): arrangement panel with style picker, transpose
  picker (−12…+12 semitones), SHUFFLE, GENERATE, plus one draggable tile per
  exported variation. `SLICE` and `GENERATE` both run the engine on the cached
  analysis. Changing tempo, bars, grid, transpose, style or seed invalidates the
  current export until rebuilt.
* Processor state (`version 3`) persists `transposeSemitones`, `variationStyle`
  and `variationSeed` alongside the Phase 1 fields.

## Test coverage

`Tests/CoreTests.cpp` runs about 240 checks (the binary prints the exact count);
`Tests/TestMain.cpp` adds the JUCE / Rubber Band integration checks.

| Area | Assertions |
|---|---|
| Transposition | Rubber Band `renderLoop` at +12 st doubles zero-crossing rate; −5 st shifts down; length unchanged and exact in both cases; linear fallback rejects pitch through the engine |
| Metadata | ACID root note follows transposition (+3 moves A→C, MIDI 69→72) and clamps at 0/127; file name carries the transposed key and variation suffix; unknown key omits the suffix |
| Length invariant | every style × {2, 4, 8} bars × {4, 8, 16} grid, plus a 1-bar loop for the odd-bar paths ⇒ exactly `loopFrames`, normalised to −1 dBFS, finite samples |
| Splice quality | max adjacent-sample step ≤ 1.5 × natural slope of the rendered loop; no NaN; peak = −1 dBFS ± 0.01 |
| Style semantics | `Straight` byte-identical; `Drop` silences exactly one non-first allowed slice and leaves the rest audible; `Stutter` repeats the chosen slice prefix *n* times and preserves prefix/suffix; `Roll` repeats the last slice 4×; `Reverse` final bar is the reverse and `reverseFinalBar` is an involution; `Half Time` fills every slot from its source slice |
| Determinism | same request ⇒ byte-identical buffers and seeds; different seed ⇒ some variation differs; engine-level repeatability |
| Key mapping | major/minor scale-degree tables, negative/cross-octave moves, intervals table, low-confidence/unknown fallback warns, `applyKeyContext` target key |
| Validation | short loop, missing/invalid markers, bad fade, bad peak, invalid plan all rejected with a message |
| Regression | Phase 1 suite stays green (FFT, clip helpers, WAV/ACID, onsets, tempo, key, time-map, renderer, exporter, engine) including the ratio invariant |

## Risks and mitigations

| Risk | Mitigation |
|---|---|
| Rubber Band pitch shift smears formants on vocals | `preserveFormants` stays on by default; `RenderSettings::preserveFormants` exposes an A/B switch |
| Splice clicks on sustained material | equal-power fades + the measured-slope test above |
| Transposing a loop whose key was misdetected | confidence gate, warning, and a picker for manual semitone override |
| Variation styles sounding gimmicky | styles are deliberately parameter-light and grid-locked; Phase 3 can add macros |
| User forgets to rebuild after changing settings | UI clears stale exports/drag tiles and explains which control changed |

## Definition of done

* [x] new `Core/Arrangement.*` + tests; Phase 1 suite stays green in CI.
* [x] `LoopExporter` writes transposed root notes and variation suffixes.
* [x] editor can pick a style, transpose, generate and drag each variation.
* [x] README + this document updated with the shipped behaviour.
* [x] CI (`windows-latest`) builds `Vortex_VST3` and `VortexTests`, runs both test
      suites and uploads the `Vortex-VST3-Windows` artifact.
