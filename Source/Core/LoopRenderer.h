#pragma once

#include "Core/Stretcher.h"
#include "Core/TimeMap.h"

#include <atomic>
#include <string>

namespace vortex::loop
{

struct RenderSettings
{
    float targetPeak = kLoopPeakCeiling;  // -1 dBFS ceiling
    float targetRms = kLoopTargetRms;     // common level for every output
    double edgeFadeMs = 1.5;              // kills the click, keeps the downbeat attack
    double tileCrossfadeMs = 8.0;         // cross-fade when the source has to be repeated
    bool removeDc = true;
    bool normalize = true;
    bool preserveFormants = false;        // only wanted for vocals
};

struct RenderedLoop
{
    AudioClip audio;
    LoopPlan plan;
};

/**
    Renders the loop: tile (if needed) -> stretch to the target length ->
    DC-remove -> fade edges -> match the common output level.

    The stretch is applied to the whole loop in one pass rather than per slice,
    which avoids the phase discontinuities you get when each slice is stretched
    independently while producing exactly the same number of frames.
*/
bool renderLoop (const AudioClip& source,
                 const LoopPlan& plan,
                 IStretcher& stretcher,
                 const RenderSettings& settings,
                 RenderedLoop& output,
                 std::string* error,
                 const std::atomic<bool>* cancel = nullptr);

/** Extracts one slice of an already-rendered loop (for per-slice export/preview). */
AudioClip extractSlice (const AudioClip& renderedLoop, const LoopPlan& plan, int sliceIndex);

} // namespace vortex::loop