# Intelligent Arrangement Engine

This module adds a structural arrangement-planning layer on top of the Phase 2
slice grid and slice descriptors. It creates event maps; it does not render or
synthesize new notes. Audio rendering and advanced splice processing remain
downstream work.

## Inputs and controls

- Existing valid LoopPlan and its source-slice grid.
- AnalysisResult sliceFeatures descriptors (RMS and transient strength).
- bars (1..64), creativity (0..1), fidelity (0..1), and a 32-bit seed.
- If feature descriptors are absent, the planner uses neutral energy values and
  remains deterministic.

## Generated structures

1. **Faithful Flow** — repeats the source bar order without structural edits.
2. **Energy Arc** — selects whole source bars by feature-derived energy to form
   a low-to-high phrase contour while preserving each selected bar's internal
   slice order.
3. **Broken Groove** — keeps each downbeat fixed and deterministically exchanges
   selected offbeat subdivisions within a bar.
4. **Breakdown Return** — creates phrase-level breakdown regions by inserting
   rests on selected non-downbeat slots, then restores the full source pattern.

Every output is a fixed-grid event map. Events refer only to source slices;
rests are explicit. No generated pitch, melody, chord or external sample is
introduced.

## Invariants

- The output has exactly bars * slicesPerBar events.
- Every non-rest source index is in the source loop's slice range.
- Destination bar/slot coordinates are ordered and complete.
- Downbeats are preserved by Broken Groove and Breakdown Return.
- Same input and seed produce identical event maps.
- fidelityScore + structuralChange == 1 within floating-point tolerance.
- Invalid controls and malformed plans fail without partial output.

## Verification

The JUCE-free VortexCoreTests suite covers deterministic output, seed
sensitivity, structural diversity, event bounds, downbeat preservation,
feature-aware planning, malformed-plan overflow guards, OfflineEngine
integration, cancellation at the planning boundary and invalid settings.
