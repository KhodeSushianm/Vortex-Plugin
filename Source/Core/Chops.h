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

/** `sliceIndex` value of an empty output slot: the slot stays silent. */
inline constexpr int kEmptySlice = -1;

/**
    One output slot of the chop pad. `sliceIndex` selects the source slice of
    the rendered loop, or `kEmptySlice` for a silent slot. The edit describes
    how that slice plays inside the slot, whose length comes from the slice
    grid. Slots are placed by the user: any slice may appear in more than one
    slot, and a slot may be empty.
*/
struct ChopEdit
{
    int sliceIndex = 0;
    int pitchSemitones = 0;   // -12..+12, slot length preserved
    int repeat = 1;           // 1..4 (2/3/4 audible as repeats)
    bool reverse = false;
    bool muted = false;
};

/** Generation styles for the Generate button and the chop presets. */
enum class ChopStyle
{
    Chill,
    Spontaneous,
    Wild
};

/** The rendered loop in its original order: every slice in its own slot. */
std::vector<ChopEdit> defaultChops (const loop::LoopPlan& plan);

/**
    A seeded random pad: every slot gets a source slice, a rest, a reverse, a
    pitch shift or a repeat. The same seed and plan always give the same pad.
*/
std::vector<ChopEdit> randomChops (const loop::LoopPlan& plan, std::uint32_t seed);

/** Styled random pad used by Generate (Chill / Spontaneous / Wild). */
std::vector<ChopEdit> randomChops (const loop::LoopPlan& plan, std::uint32_t seed, ChopStyle style);

/** One built-in chop preset (69 in total, mapped onto 23 musical patterns). */
struct ChopPreset
{
    std::string name;
    std::string description;
    int pattern = 0;
    int variant = 0;
};

/** All built-in chop presets, in browser order. */
std::vector<ChopPreset> chopPresets();

/** Builds the pad for a preset index; out-of-range indices fall back to the original order. */
std::vector<ChopEdit> presetChops (const loop::LoopPlan& plan, int presetIndex);

/**
    True when `edits` holds exactly one entry per output slot and every entry
    has a valid value. Duplicate slices and empty slots are allowed.
*/
bool validateChops (const loop::LoopPlan& plan,
                    const std::vector<ChopEdit>& edits,
                    std::string* error = nullptr);

struct ChopsRequest
{
    /** Empty means defaultChops(plan); otherwise one entry per output slot. */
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
