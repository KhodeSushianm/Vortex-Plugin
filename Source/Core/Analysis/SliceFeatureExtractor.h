#pragma once

#include "Core/AudioClip.h"

#include <vector>

namespace vortex::analysis
{

struct SliceFeatureSettings
{
    int fftSize = 1024;
    int hopSize = 512;
    double rolloffFraction = 0.85;
    float silenceThreshold = 0.01f; // relative to the slice peak
};

struct SliceFeatures
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    double durationSeconds = 0.0;
    double rmsDb = -200.0;
    double peakDb = -200.0;
    double crestFactor = 0.0;
    double spectralCentroidHz = 0.0;
    double spectralBandwidthHz = 0.0;
    double spectralRolloffHz = 0.0;
    double zeroCrossingRate = 0.0;
    double lowBandEnergy = 0.0;
    double midBandEnergy = 0.0;
    double highBandEnergy = 0.0;
    double silenceRatio = 0.0;
    float transientStrength = 0.0f;
    bool valid = false;
};

/** Extracts deterministic time/frequency descriptors for onset-delimited regions. */
std::vector<SliceFeatures> extractSliceFeatures (const AudioClip& clip,
                                                 const std::vector<double>& onsetTimes,
                                                 const std::vector<float>& onsetStrengths = {},
                                                 const SliceFeatureSettings& settings = {});

} // namespace vortex::analysis
