# Vortex Plugin — Project Status & Next Steps

**Last reviewed:** 2026-12-22
**Repository:** `Suushian/Vortex-Plugin`
**Branch:** `main` only
**Last code commit before this update:** `946e248`

> This document is the operational handoff for a future AI contributor. Treat
> GitHub state and CI evidence as authoritative; do not infer a green build from
> code or documentation alone.

## Executive status

- **Milestone count:** 8 (Phases 0–7; Phase 3b is a sub-phase of Phase 3).
- **Verified milestones:** 8 of 8 (**100%**).
- **Outstanding work:** none from the numbered phase plan.
- **Phase 5 gate:** satisfied. Windows CI run 111 (run ID `51117786339`) built,
  tested and packaged commit `8f4826f` successfully. That commit contains the
  corrected arrangement cancellation test.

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
| 6 — Chops mode | Complete | Chop edit model and renderer, UI interactions, final-loop export, state XML v4, regression coverage. |
| 7 — Test hardening / v1.1.0 | Complete | Edge-path tests, golden render hash, cancellation boundaries, benchmark, packaging. |

Maintenance after Phase 7: PRs #30–35 (Chops swap animation, layout/focus
refinements, larger Onyx window, lighter animations and idle CPU work) shipped as
v1.1.1. The 1.1.2 interface pass followed (resizable Onyx surface, shared layout
metrics, readable secondary text, chop undo).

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

- Verify the Arrange tiles visually in a host; no GUI session has been recorded.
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
branch at version 1.2.0.
