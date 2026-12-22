# Phase 3 — Musical Event Model

## Goal

Introduce a deterministic, source-aligned musical event representation that turns Phase 1/2 analysis output into explicit timeline objects. This is a data-model foundation only; it does not generate arrangements, synthesize notes, or alter audio.

## Model

- Each event has a stable deterministic ID, source frame range (end-exclusive), source time range, beat position/duration, bar index, beat-within-bar, a conservative event class, and the measured `SliceFeatures`.
- Event classes are limited to `Transient`, `Sustained`, and `Silence`. The model does not infer kick/snare/instrument identity or create melody/chords.
- Onset timestamps are normalized (finite, in-range, sorted, duplicate-coalesced) before feature extraction.
- Event ranges must partition the source clip exactly: first frame 0, final frame N, adjacent ranges contiguous and non-overlapping.
- Musical position uses the supplied BPM and beat-grid origin; negative beat/bar positions are supported for material before the grid origin.
- IDs are deterministic for the same source boundaries and ordering.

## API

- `vortex::music::buildEventTimeline(...)` builds an `EventTimeline` from an `AudioClip`, onset times/strengths, BPM, first-beat offset, and meter.
- Invalid clips, tempo, meter, or classification thresholds return `valid=false` and an explanatory error.
- The API is JUCE-free and belongs to `VortexCore`.

## Non-goals

- No arrangement planning or variation generation (Phase 4).
- No DSP or audio rendering changes.
- No AI-generated notes, chords, or external model dependency.
- No UI changes or state-format migration.

## Verification

The core test suite covers deterministic IDs, exact source coverage, beat/bar mapping, event classification, unsorted/duplicate/invalid onsets, negative grid offsets, and invalid input rejection.
