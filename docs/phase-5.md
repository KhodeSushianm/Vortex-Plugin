# Phase 5 — Intelligent Arrangement integration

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
