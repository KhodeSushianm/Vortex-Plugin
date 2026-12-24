#pragma once

#include "Core/AudioClip.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vortex::loop
{

/** How the loop is chopped: the classic slice grid, a fixed musical length per
    chop, or transient-driven slice points. */
enum class ChopLength
{
    Grid,
    QuarterBar,
    HalfBar,
    Bar,
    TwoBars,
    FourBars,
    Transient
};

struct LoopSettings
{
    int bars = 4;
    int beatsPerBar = 4;
    int slicesPerBar = 8;
    ChopLength chopLength = ChopLength::Grid;
    double transientSensitivity = 50.0; // 0..100: higher picks up more onsets

    double targetBpm = 120.0;
    int targetSampleRate = 0;        // reserved: output stays at the source rate for now
    int transposeSemitones = 0;      // in-key transposition, baked in at stretch time (-24..+24)

    bool quantizeSlices = true;      // snap slice markers onto detected transients
    double quantizeToleranceMs = 8.0; // small window: a marker may not leave its beat

    double minTimeRatio = 0.5;       // guard rails: at most 2x faster ...
    double maxTimeRatio = 2.0;       // ... or 2x slower than the source
};

/**
    Everything the renderer needs, in one immutable object.

    Two coordinate systems are in play:
      - source: frames of the imported clip, at its own tempo
      - loop:   frames of the rendered loop, at the host tempo
    `timeRatio` maps one onto the other (loopLength = sourceLength / timeRatio).
*/
struct LoopPlan
{
    bool valid = false;
    std::string error;

    double sourceBpm = 0.0;
    double targetBpm = 0.0;
    double timeRatio = 1.0;          // output length / input length

    int64_t sourceFrames = 0;        // frames actually consumed from the source
    double sourceSeconds = 0.0;

    // Source frame where the material starts: the first detected onset when it
    // is close to the head, so the loop begins on a hit instead of a pickup.
    int64_t sourceStartFrame = 0;

    int bars = 0;
    int beatsPerBar = 4;
    int slicesPerBar = 0;
    int sliceCount = 0;
    ChopLength chopLength = ChopLength::Grid;
    double transientSensitivity = 50.0;
    bool variableSlices = false;     // markers are not a uniform bars*slicesPerBar grid

    int64_t loopFrames = 0;
    double loopSeconds = 0.0;

    int64_t sourceFramesNeeded = 0;  // loopFrames / timeRatio: material consumed
    bool tiled = false;              // source had to be repeated to fill the loop

    int pitchSemitones = 0;          // transposition applied in the single stretch pass
    int targetKeyRoot = -1;          // 0..11 after transposition, -1 when unknown

    std::vector<int64_t> sliceMarkers;       // sliceCount + 1 entries, loop domain
    std::vector<int64_t> sourceSliceStarts;   // same size, source domain (reference)
    std::vector<int64_t> loopOnsets;          // detected transients mapped to the loop domain
    int snappedSliceCount = 0;

    std::vector<std::string> warnings;

    /** Index of the slice that contains `loopFrame`, or -1. */
    int sliceAt (int64_t loopFrame) const;
};

/**
    Builds the loop plan.

    @param source      imported clip (already trimmed)
    @param sourceBpm   tempo of the source material
    @param settings    bar count, grid, target tempo
    @param onsetTimes  optional detected onsets (seconds, source domain) used for
                       transient snapping and for starting the loop on the first
                       hit when `quantizeSlices` is on
*/
LoopPlan makeLoopPlan (const AudioClip& source,
                       double sourceBpm,
                       const LoopSettings& settings,
                       const std::vector<double>* onsetTimes = nullptr);

} // namespace vortex::loop