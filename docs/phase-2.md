# Phase 2 — Arrangement engine (plan)

Goal: turn one rendered loop into a family of musically-related variations, in
key, on the same sample-accurate grid — without another tempo pass.

## Scope

| In | Out (later phase) |
|---|---|
| In-key transposition of a rendered loop | Synced in-plugin preview (Phase 3) |
| Variation styles over the slice grid | Full song arrangement across multiple loops |
| Deterministic (seeded) variation generation | Meter detection beyond 4/4 heuristics |
| Metadata + file naming for transposed/varied loops | New time-stretch backends |
| Minimal UI: style picker, transpose control, drag | Visual redesign (Phase 3) |

## Design

### 1. Transposition happens at stretch time

`IStretcher` already takes an independent `pitchScale`, and it is verified
pitch-exact (220 Hz source: +3 st → 261.6 Hz, −2 st → 196.0 Hz, +7 st → 329.5 Hz,
all with exact lengths). So transposition is one more field on the plan, not a
second resampling pass.

* `LoopPlan` gains `pitchSemitones` and `targetKeyRoot`.
* `renderLoop()` passes `pitchScale = 2^(semitones/12)`, `timeRatio` unchanged.
* Key-aware moves map musical intervals to semitones (`+4th = +5`, `+5th = +7`,
  `+octave = +12`, scale degrees for major/minor); with `key.confidence < 0.2`
  fall back to chromatic and add a warning.
* **ACID root note must move with the audio**: `exporter` writes
  `rootNote + semitones` (clamped 0–127). Otherwise the DAW is told the wrong
  pitch for the loop.

### 2. Variations operate on markers, not on stretched slices

Re-stretching each slice would reintroduce the phase discontinuity the renderer
avoids. Variations therefore re-arrange *regions of the already-rendered loop*
and re-join them with short equal-power fades.

| Style | Rule | Musical use |
|---|---|---|
| `Straight` | identity | reference |
| `Drop` | silence one slice (default: last slice of bar 2 or 4) | breathing room before a drop |
| `Stutter` | repeat slice *k* *n* times at 1/*n* length, push the rest later | fill / build |
| `Roll` | last slice of the loop repeated 4× at 1/4 length | transition fill |
| `Reverse` | reverse the final bar | turnaround |
| `HalfTime` | play each slice twice (bar pairs collapse) | half-time feel |

Rules that keep it honest:

* output length is always exactly `loopFrames` (splices are placed on the grid,
  never by scaling the whole buffer);
* 3 ms equal-power fades at every splice (measured: max sample step equal to the
  waveform's natural slope, i.e. no clicks);
* peak re-normalised to −1 dBFS, DC removed, no per-slice gain jumping;
* `Drop`/`Stutter` never touch the first slice, so the loop still starts on the
  downbeat.

### 3. Determinism

`VariationSpec { style, seed, transposeSemitones }` plus a small xorshift RNG for
choices like *which* slice to drop. Same spec ⇒ byte-identical audio, which makes
the feature testable and gives the UI a stable "regenerate" story.

### 4. API sketch

```cpp
struct VariationSpec { Style style; uint32_t seed; int transposeSemitones; };
struct LoopVariation { std::string name; VariationSpec spec; AudioClip audio; int acidRootNote; };

std::vector<LoopVariation> generateVariations (const AudioClip& loop,
                                               const loop::LoopPlan& plan,
                                               const analysis::KeyResult& key,
                                               const VariationRequest& request);
```

The engine keeps its staged shape: `renderLoop()` → `generateVariations()` →
`exportLoop()` per variation; the UI renders a list, each entry drag-and-droppable.

## Test plan (target ≈ 200 checks in `CoreTests`)

| Area | Assertions |
|---|---|
| Transposition | +12 st doubles zero-crossing rate; length unchanged for −5…+7; formant option does not alter length |
| Metadata | ACID root note follows transposition and clamps at 0/127; file name carries the new key |
| Length invariant | every style × {2, 4, 8} bars × {4, 8, 16} grid ⇒ exactly `loopFrames` |
| Splice quality | max adjacent-sample step ≤ 1.5 × natural slope of the source; no NaN; peak = −1 dBFS ± 0.5 dB |
| Style semantics | `Drop` silences exactly one slice; `Stutter` repeats the chosen slice exactly *n* times; `Reverse` is its own inverse on the bar |
| Determinism | same spec twice ⇒ identical buffers; different seed ⇒ at least one differing slice |
| Key mapping | major/minor interval tables; low-confidence fallback warns instead of guessing |
| Regression | Phase 1 suite (143 checks) stays green, including the ratio invariant |

## Risks and mitigations

| Risk | Mitigation |
|---|---|
| Rubber Band pitch shift smears formants on vocals | A/B against `preserveFormants` on a sung fixture; keep formant preservation on by default |
| Splice clicks on sustained material | equal-power fades + the measured-slope assertion above |
| Transposing a loop whose key was misdetected | confidence gate, warning, and a manual key/semitone override |
| Variation styles sounding gimmicky | styles are deliberately parameter-light and grid-locked; Phase 3 can add macros |

## Precondition before this phase can be called done

CI still has not executed a single run (all runs since Phase 0 sit at
`in_progress` with no jobs), so nothing can be gated automatically yet. Phase 2
should not be merged on local evidence alone if Actions can be fixed first — worth
checking billing/runner settings on the account.

## Definition of done

* new `Core/Arrangement.*` + tests, Phase 1 suite still green locally and in CI;
* `LoopExporter` writes transposed root notes and variation suffixes;
* editor can pick a style, transpose, generate and drag each variation;
* README + this document updated with the shipped behaviour.
