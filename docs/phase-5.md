# Phase 5 — Intelligent Arrangement integration

**Status: shipped.** Verified by Windows CI run 111 (run ID `51117786339`) on
commit `8f4826f`, which built the VST3, ran both test suites and packaged the
artifact successfully. The earlier failure of the cancellation test was fixed
by correcting the expected stage from `Rendering` to `Planning`.

## Goal

Connect the Phase 4 structural planner to the plugin offline render pipeline and Onyx interface without changing the existing six variation styles or Chops workflow.

## Shipped scope

- The offline render path generates four feature-aware arrangement maps using the current loop plan, slice features and variation seed.
- Each map is rendered to an audio clip on the same destination grid. Source slices are linearly resampled to their destination slot duration; explicit rest events remain silent.
- Onyx exposes the four arrangements as a distinct mode with auditionable, draggable and exportable WAV tiles.
- Existing six variations remain in their own mode; Chops remains independent.
- Arrangement outputs use stable filename suffixes and reuse the existing preview, drag-and-drop and export path.
- Cancellation is polled during event-map rendering; output vectors are published only after the complete set has rendered successfully.

## Invariants

- Arrangement audio length, sample rate and channel count match the rendered loop for the plugin's current bar count.
- Source references and destination coordinates are validated before audio writes.
- Rest events are zero-filled.
- Existing variation selection, preview, export and Chops state are not reinterpreted as arrangement indices.

## Verification

VortexCoreTests covers arrangement audio dimensions, faithful-flow sample identity, explicit silence for rest events, and the existing planner invariants. Windows CI is the release gate for the plugin and Onyx integration.

### Evidence

| Item | Value |
|---|---|
| Workflow run | 111, run ID `51117786339` |
| Tested commit | `8f4826f` (`Fix arrangement planning cancellation test stage`) |
| Branch | `main` (the Phase 5 branch was merged into `main` as a fast-forward) |
| Result | success |
| Jobs | Configure, build plugin and tests, run unit tests, benchmark, package VST3, upload artifact — all success |
| Release job | skipped, as designed (tags only) |
