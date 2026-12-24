# Vortex Plugin — Project Status & Next Steps

**Last reviewed:** 2026-12-24
**Repository:** `Suushian/Vortex-Plugin`
**Branch:** `main`
**Last verified merged commit at review:** `c020c50` (PR #40)
**Current release line:** `1.5.0` (`CMakeLists.txt`)

> This document is the operational handoff for a future AI contributor. Treat
> GitHub state and CI evidence as authoritative; do not infer a green build from
> code or documentation alone.

## Executive status

- **Milestone count:** 8 (Phases 0-7; Phase 3b is a sub-phase of Phase 3).
- **Verified milestones:** 8 of 8 (**100%**).
- **Outstanding planned work:** none from the numbered phase plan.
- **Phase 5 gate:** satisfied. Windows CI run 111 (run ID `51117786339`) built,
  tested and packaged commit `8f4826f` successfully. That commit contains the
  corrected arrangement cancellation test.
- **Post-plan maintenance:** the RevChop parity work merged PRs #38 (preset
  browser, favourites, user presets, XML v9), #39 (FX tile controls and header
  polish), and #40 (per-slot Tone, XML v10). The FX card visuals/drag control
  and docs/QA pass is the current maintenance increment; its Windows CI run is
  the merge gate.

The earlier version of this document reported Phase 5 as pending because no run
existed for the fix commit. That gap is now closed: the Phase 5 branch was
merged into `main` as a fast-forward, and CI ran on the resulting `main` HEAD.

## Phase-by-phase status

| Phase | Status | Scope / delivered work |
|---|---|---|
| 0 — Spike | Complete | JUCE/VST3 skeleton, Rubber Band, host tempo/transport, WAV export, drag-and-drop, initial CI. |
| 1 — Offline engine | Complete | Decode, analysis, tempo/key/onset detection, time-map, slicing, 24-bit WAV + ACID export, cancellation, core tests. |
| 2 — Arrangement engine | Complete | In-key transposition, six deterministic variation styles, seeded generation, metadata, export, editor integration. |
| 3 — UI and preview | Complete | Obsidian UI, host-synchronised preview, lock-free clip handshake. |
| 3b — Onyx redesign | Complete | 980 × 680 Onyx UI, explicit view states, controls, tiles, audition. |
| 4 — v1.0.0 release | Complete | Performance work, versioning, packaging, checksum, tag-driven release. |
| 5 — Intelligent Arrangement | **Complete (verified)** | Four feature-aware arrangements, audio rendering, Arrange mode, cancellation, tests. Evidence below. |
| 6 - Chops mode | Complete | Chop edit model and renderer, RevChop-style two-row eight-slot pad, final-loop export, per-slot Tone/FX integration, state XML v10, regression coverage. |
| 7 - Test hardening / v1.1.0 | Complete | Edge-path tests, golden render hash, cancellation boundaries, benchmark, packaging. |

Maintenance after Phase 7: PRs #30-35 (Chops swap animation, layout/focus
refinements, larger Onyx window, lighter animations and idle CPU work) shipped
as v1.1.1. The 1.1.2 interface pass followed (resizable Onyx surface, shared
layout metrics, readable secondary text, chop undo). The 1.3-1.5 RevChop parity
line then added the Chop/FX pad layout, preset browser, user presets and
favourites, expanded FX rack and session XML v10.

### Recent maintenance (2026-12-23 to 2026-12-24)

| PR | Merge commit | Delivered |
|---|---|---|
| #38 | `22fc6ae` | Preset browser overlay, favourites, user chop/FX presets, XML v9. |
| #39 | `8190aed` | FX tile click/wheel controls, preset name in the top bar, refreshed `docs/fx.md`. |
| #40 | `c020c50` | Per-slot post-effect Tone (0..100), Tone submenu/reset, XML v10, CoreTests coverage. |
| current | pending | FX card visuals (power LED, effect name, mode pill, amount meter, Tone marker), drag-to-adjust amount, docs alignment and QA tests. |

### FX card and QA pass (current increment)

- `VortexChopTile` gained an `FxSlot` card mode: power indicator, effect name,
  mode pill, amount/`OFF` readout, amount meter with quarter ticks and a Tone
  marker; disabled slots render dimmed while preserving the Onyx palette.
- FX interactions: click toggles on/off; horizontal drag changes amount
  (2 px per percent, clamped 0..100) with a preview ring and live tile update;
  wheel changes amount in 5% steps; right-click opens the full menu.
- `updateChopTiles` now feeds structured FX slot data and cancels interrupted
  drags on mode change or busy state. Existing chop drag/swap behaviour is
  unchanged.
- `Tests/CoreTests.cpp` now covers every effect and mode variant (key round
  trip, names, validation, length/channels/sample-rate preservation, finite
  output, untouched input), preset uniqueness/Off ordering, default rack
  invariants, disabled-slot passthrough and amount/Tone/variant validation.
- Docs aligned to current behaviour: `README.md`, `docs/chops.md`,
  `docs/fx.md`, this status file and `docs/PROJECT_STATUS_AND_AI_HANDOFF.md`.
- QA limitation: UI changes are verified by code inspection and CI build/tests;
  no interactive Windows host GUI session has been recorded for the FX cards.

## Phase 5 — verification evidence

| Item | Value |
|---|---|
| Workflow run | 111, run ID `51117786339` |
| Tested commit | `8f4826f` — `Fix arrangement planning cancellation test stage` |
| Branch | `main` |
| Result | success |
| Jobs | Configure, build plugin and tests, run unit tests, benchmark, package VST3, upload artifact — all success |
| Release job | skipped, as designed (tags only) |

Earlier failure for context: run #107 (run ID `51106272871`) on commit `f4c05c4`
failed one CoreTests check, `cancellation during intelligent arrangement planning
stops the run`, because the test watched `EngineStage::Rendering` while the engine
reports `EngineStage::Planning`. Commit `8f4826f` corrected the expectation.

## Branch and merge audit

At review time the repository had `main` plus three phase branches. All three were
ancestors of the Phase 5 branch and were merged into `main` as fast-forwards:

| Branch | Unique commits at merge | Outcome |
|---|---:|---|
| `phase/audio-intelligence-layer` | 5 | merged into `main` |
| `phase/musical-event-model` | 3 | merged into `main` |
| `phase/intelligent-arrangement-engine` | 13 (+2 docs commits) | merged into `main` |

All three remote branches were deleted afterwards on explicit user request. Only
`main` remains, locally and on the remote. Their feature files are present in
`main`, including `Source/Core/MusicalEvent.*`,
`Source/Core/Analysis/SliceFeatureExtractor.*` and
`Source/Core/ArrangementEngine.*`.

## Technical map

### Phase 5 source and docs

- `Source/Core/ArrangementEngine.h/.cpp` — deterministic arrangement event-map planner and audio renderer.
- `Source/Core/OfflineEngine.h/.cpp` — arrangement request/result integration.
- `Source/Plugin/PluginEditor.h/.cpp` — Arrange mode and four arrangement tiles.
- `Tests/CoreTests.cpp` — planner, render, integration and cancellation checks.
- `docs/intelligent-arrangement-engine.md` — planner model, controls, invariants.
- `docs/phase-5.md` — Phase 5 scope and verification evidence.

### Adjacent foundation

- `Source/Core/MusicalEvent.h/.cpp` — deterministic source-aligned event timeline.
- `Source/Core/Analysis/SliceFeatureExtractor.h/.cpp` — per-slice feature extraction.
- `docs/musical-event-model.md` — model contract and limitations.

### Interface

- `Source/Plugin/UI/OnyxTheme.h` — palette, typography, icon and drawing helpers.
- `Source/Plugin/UI/OnyxControls.cpp` — custom controls.
- `Source/Plugin/PluginEditor.cpp` — layout surface, chrome painting, jobs, modes.

## Phase 5 behavioural invariants (keep these true)

- Four structures: Faithful Flow, Energy Arc, Broken Groove and Breakdown Return.
- Event maps reference existing source slices only; no generated notes, chords or samples.
- Output length, sample rate and channel count match the rendered loop.
- Rest events are silent.
- Source indices and destination coordinates are validated before audio writes.
- Broken Groove and Breakdown Return preserve downbeats.
- Same input and seed produce identical maps.
- Cancellation never publishes partial arrangement output.
- The six variation styles and the Chops workflow stay independent.

## Suggested follow-ups (not started, not approved)

- Verify the FX cards, chop pad and preset browser visually in a Windows host;
  no interactive GUI session has been recorded.
- Meter detection beyond the 4/4 assumption.
- Optional CI matrix for a second compiler or platform.

## Working rules and safety rails

1. Work on `main`; create a `fix/**` or `phase/**` branch for risky work (CI also
   runs on those names).
2. Do not release, publish tags, delete branches or force-push without explicit permission.
3. Do not claim a build/test passed unless a real run on the relevant commit proves it.
4. Keep audio-thread safety, cancellation semantics, deterministic output,
   exact-length rendering, export metadata and backward-compatible session state.
5. One design canvas: `m::` metrics in `PluginEditor.cpp` and `onyx::` in the theme.

## Current conclusion

All eight numbered milestones are complete and CI-verified. Phase 5 was the last
open gate and it is now closed by run 111. The repository holds a single `main`
branch at version 1.5.0 with the RevChop-style chop/FX pad, FX cards, preset
browser and session XML v10; the FX card/docs/QA increment is verified by the
Windows CI build/test gate and the docs now match the shipped behaviour.
