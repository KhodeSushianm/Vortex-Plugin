#pragma once

#include "Core/AudioClip.h"

#include <vector>

namespace vortex::analysis
{

struct OnsetSettings
{
    int fftSize = 1024;             // power of two, scaled up automatically for low sample rates
    int hopSize = 256;
    float logCompression = 11.0f;   // log1p(k * magnitude): compresses dynamics before flux
    float thresholdDelta = 0.055f;  // minimum height above the local median, in normalised units
    int medianWindow = 12;          // frames on each side for the adaptive threshold
    double minGapSeconds = 0.045;   // two onsets closer than this are merged
};

struct OnsetResult
{
    bool valid = false;
    std::vector<double> times;      // seconds from the start of the analysed clip
    std::vector<float> strengths;   // 0..1, relative to the loudest onset
    std::vector<float> envelope;    // onset strength envelope, one value per hop
    double hopSeconds = 0.0;
    double fftSizeSeconds = 0.0;
};

/**
    Spectral-flux onset detection.

    Frames are log-compressed, differenced against the previous frame, rectified
    and then peak-picked against an adaptive (local median) threshold, which is
    what makes it usable both for legato pads and for plucky melodic loops.
*/
OnsetResult detectOnsets (const AudioClip& clip, const OnsetSettings& settings = {});

} // namespace vortex::analysis