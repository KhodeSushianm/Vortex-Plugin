#pragma once

#include "Core/Analysis/KeyDetector.h"
#include "Core/Analysis/OnsetDetector.h"
#include "Core/Analysis/SliceFeatureExtractor.h"
#include "Core/Analysis/TempoEstimator.h"
#include "Core/AudioClip.h"

#include <string>
#include <vector>

namespace vortex::analysis
{

struct AnalysisSettings
{
    OnsetSettings onset;
    TempoSettings tempo;
    KeySettings key;
    SliceFeatureSettings sliceFeatures;

    bool trimSilence = true;
    float silenceThresholdDb = -55.0f;
    double minDurationSeconds = 0.25;

    /** Used when tempo detection fails or the user overrides it in the UI. */
    double fallbackBpm = 120.0;
};

struct AnalysisResult
{
    bool valid = false;
    std::string error;

    double sampleRate = 0.0;
    double durationSeconds = 0.0;

    double bpm = 0.0;
    double bpmConfidence = 0.0;
    bool bpmDetected = false;          // false => bpm came from the fallback
    double firstBeatSeconds = 0.0;
    double alternativeBpm = 0.0;

    KeyResult key;
    int beatsPerBarGuess = 4;          // 4/4 assumed until Phase 2 adds meter detection

    int64_t contentStart = 0;
    int64_t contentEnd = 0;

    double peakDb = -200.0;
    double rmsDb = -200.0;
    double crestFactor = 0.0;
    double dcOffset = 0.0;

    double onsetRatePerSecond = 0.0;
    int onsetCount = 0;
    std::vector<double> onsets;
    OnsetResult onsetDetail;
    std::vector<SliceFeatures> sliceFeatures;

    std::vector<std::string> warnings;
};

/**
    Full analysis pass: trim, loudness stats, onsets, tempo and key.

    All times are relative to the start of `clip` (not to the trimmed content),
    so they can be used directly for slicing.
*/
AnalysisResult analyzeClip (const AudioClip& clip, const AnalysisSettings& settings = {});

} // namespace vortex::analysis