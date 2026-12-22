# Intelligent Arrangement Engine

This module adds a structural arrangement-planning and rendering layer on
top of the Phase 2 slice grid and slice descriptors. The planner creates event
maps that reference only existing source slices; the Phase 5 offline pipeline
renders those maps into fixed-grid audio clips. It does not synthesize new
notes, chords, instruments or external samples.

Source slices are linearly resampled to the duration of their destination grid
slot. Explicit rest events remain silent. The plugin exposes the four rendered
arrangements through the Onyx Arrange mode for audition, WAV export and drag
and drop.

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
feature-aware planning, malformed-plan overflow guards, audio-map dimensions,
faithful-flow sample identity, explicit rest silence, OfflineEngine integration,
cancellation and invalid settings.
