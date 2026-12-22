#pragma once

#include "Core/AudioClip.h"
#include "Core/Stretcher.h"
#include "Core/TimeMap.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace vortex::chops
{

inline constexpr int kMinPitchSemitones = -12;
inline constexpr int kMaxPitchSemitones = 12;
inline constexpr int kMaxRepeat = 4;

/**
    One editable chop slot. `sliceIndex` selects the source slice of the
    rendered loop; the edit describes how that slice is auditioned inside the
    output slot. Reordering the vector reorders the chops.
*/
struct ChopEdit
{
    int sliceIndex = 0;
    int pitchSemitones = 0;   // -12..+12, slot length preserved
    int repeat = 1;           // 1..4 (2/3/4 audible as repeats)
    bool reverse = false;
    bool muted = false;
};

/** Straight, unedited chop order for a valid loop plan. */
std::vector<ChopEdit> defaultChops (const loop::LoopPlan& plan);

/** True when `edits` is a permutation of every slice in `plan` with valid values. */
bool validateChops (const loop::LoopPlan& plan,
                    const std::vector<ChopEdit>& edits,
                    std::string* error = nullptr);

struct ChopsRequest
{
    /** Empty means defaultChops(plan); otherwise must be a full permutation. */
    std::vector<ChopEdit> edits;
    double spliceFadeMs = 3.0;
    float targetPeak = kLoopPeakCeiling;  // -1 dBFS ceiling
    float targetRms = kLoopTargetRms;     // common level with the main loop
    bool removeDc = true;
    bool normalize = true;
};

/**
    Renders the edited chops into one loop of exactly `plan.loopFrames` frames.

    Every output slot keeps the destination slot length from the slice grid.
    Pitch edits are rendered with the supplied stretcher at timeRatio 1.0 and
    cached per (slice, pitch), so repeats and reorders never retrigger the
    same pitch shift. Slot joins and loop edges receive short equal-power
    splice fades; the final loop is matched to `targetRms` and kept under
    `targetPeak` when requested.
    Cancellation never returns partial audio.
*/
bool renderChops (const AudioClip& loop,
                  const loop::LoopPlan& plan,
                  const ChopsRequest& request,
                  IStretcher& stretcher,
                  AudioClip& output,
                  std::string* error = nullptr,
                  const std::atomic<bool>* cancel = nullptr);

} // namespace vortex::chops
