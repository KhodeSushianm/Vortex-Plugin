#pragma once

#include "Core/Analysis/OnsetDetector.h"

#include <vector>

namespace vortex::analysis
{

struct TempoSettings
{
    double minBpm = 60.0;
    double maxBpm = 200.0;
    double priorBpm = 120.0;          // log-normal prior centre: the most common loop tempo
    double priorWidthOctaves = 0.9;   // width of the prior in octaves
    double minConfidence = 0.12;      // below this the result is flagged unreliable
};

struct TempoResult
{
    bool valid = false;
    double bpm = 0.0;
    double confidence = 0.0;
    double firstBeatSeconds = 0.0;    // phase of the beat grid
    double alternativeBpm = 0.0;      // half/double-time reading, for the UI
    bool alternativeIsDouble = false;
    std::vector<double> beatTimes;
};

/**
    Tempo estimation from the onset-strength envelope.

    Uses the autocorrelation of the envelope, weighted by a log-normal tempo
    prior, then refines the winning lag with parabolic interpolation. Working on
    the envelope rather than raw IOIs means swung or syncopated material still
    resolves to the underlying pulse.
*/
TempoResult estimateTempo (const OnsetResult& onsets, const TempoSettings& settings = {});

/** Median inter-onset interval, folded into the configured range. Used as a fallback. */
double estimateBpmFromOnsets (const std::vector<double>& onsetTimes,
                              double minBpm = 60.0,
                              double maxBpm = 200.0);

} // namespace vortex::analysis