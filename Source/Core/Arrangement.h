#pragma once

#include "Core/Analysis/KeyDetector.h"
#include "Core/AudioClip.h"
#include "Core/TimeMap.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace vortex::arrangement
{

/** Key moves below this confidence fall back to chromatic and warn. */
inline constexpr double kMinKeyConfidence = 0.2;

/** Deterministic variation styles that operate on the rendered slice grid. */
enum class VariationStyle
{
    Straight,
    Drop,
    Stutter,
    Roll,
    Reverse,
    HalfTime
};

const char* variationStyleName (VariationStyle style);   // "Half Time"
const char* variationStyleKey (VariationStyle style);    // "halftime", for file names
std::vector<VariationStyle> allVariationStyles();

/** Fixed musical intervals expressed in semitones. */
enum class MusicalInterval
{
    Unison,
    MinorSecond,
    MajorSecond,
    MinorThird,
    MajorThird,
    PerfectFourth,
    Tritone,
    PerfectFifth,
    MinorSixth,
    MajorSixth,
    MinorSeventh,
    MajorSeventh,
    Octave
};

int intervalSemitones (MusicalInterval interval);

/**
    Maps a diatonic scale-degree move to semitones using the detected key
    (major or natural minor, octave-aware, negative moves allowed).
    With an invalid or low-confidence key it falls back to one semitone per
    degree (chromatic) and appends a warning when `warnings` is provided.
*/
int keyAwareSemitones (const analysis::KeyResult& key,
                       int scaleDegreeOffset,
                       std::vector<std::string>* warnings = nullptr);

/** (root + semitones) wrapped into 0..11; -1 when the source root is unknown. */
int transposedKeyRoot (int sourceRoot, int semitones);

/** MIDI root note moved by semitones and clamped to 0..127; -1 when unknown. */
int transposedRootMidiNote (int sourceRoot, int semitones);

/**
    Adds key context to a plan before rendering: sets `targetKeyRoot` and warns
    when a transposition was requested on a low-confidence/unknown key.
*/
void applyKeyContext (loop::LoopPlan& plan,
                      const analysis::KeyResult& key,
                      std::vector<std::string>* warnings = nullptr);

struct VariationSpec
{
    VariationStyle style = VariationStyle::Straight;
    std::uint32_t seed = 1;
    int transposeSemitones = 0;   // already baked into the rendered loop
};

struct LoopVariation
{
    std::string name;
    VariationSpec spec;
    AudioClip audio;
    int acidRootNote = -1;        // transposed root note for ACID metadata
    int focusSlice = -1;          // slice chosen by Drop/Stutter/Roll, -1 otherwise
    int repeatCount = 0;          // retrigger count for Stutter/Roll, 0 otherwise
};

struct VariationRequest
{
    std::vector<VariationStyle> styles;   // empty => every style
    std::uint32_t baseSeed = 1;
    double spliceFadeMs = 3.0;            // equal-power fade at artificial splices
    float targetPeak = kLoopPeakCeiling;  // -1 dBFS ceiling
    float targetRms = kLoopTargetRms;     // common level with the main loop
    bool removeDc = true;
    bool normalize = true;
};

/**
    Reverses the final bar of `loop` in place (returned as a new clip) without
    any fades or normalisation. This is the pure building block of the Reverse
    style and is an involution on the final bar.
*/
AudioClip reverseFinalBar (const AudioClip& loop, const loop::LoopPlan& plan);

/**
    Builds deterministic, in-key variations of an already-rendered loop.

    Every variation is exactly `plan.loopFrames` long. Variations rearrange
    regions of the rendered loop and join them with short equal-power fades;
    they never time-stretch or re-pitch individual slices.
*/
bool generateVariations (const AudioClip& loop,
                         const loop::LoopPlan& plan,
                         const analysis::KeyResult& key,
                         const VariationRequest& request,
                         std::vector<LoopVariation>& output,
                         std::string* error = nullptr,
                         const std::atomic<bool>* cancel = nullptr);

/**
    Applies equal-power fades around `splices` and over both loop edges.
    Shared by chop assembly and the variation engine.
*/
void applySpliceFades (AudioClip& clip, const std::vector<int64_t>& splices, int64_t fadeFrames);

std::vector<LoopVariation> generateVariations (const AudioClip& loop,
                                               const loop::LoopPlan& plan,
                                               const analysis::KeyResult& key,
                                               const VariationRequest& request = {});

} // namespace vortex::arrangement
