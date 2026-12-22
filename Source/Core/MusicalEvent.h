#pragma once

#include "Core/Analysis/SliceFeatureExtractor.h"
#include "Core/AudioClip.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vortex::music
{

/** Coarse event class inferred only from measured audio descriptors. */
enum class EventKind
{
    Transient,
    Sustained,
    Silence
};

/**
    A source-backed musical event. Frame and second coordinates refer to the
    original clip; beat coordinates are derived from the supplied tempo grid.
    No instrument identity or harmonic content is invented by this model.
*/
struct MusicalEvent
{
    std::uint64_t id = 0;             // deterministic for a fixed source timeline
    EventKind kind = EventKind::Sustained;

    std::int64_t sourceStartFrame = 0;
    std::int64_t sourceEndFrame = 0;  // exclusive

    double startSeconds = 0.0;
    double endSeconds = 0.0;
    double startBeat = 0.0;           // may be negative before the beat-grid origin
    double durationBeats = 0.0;
    std::int64_t barIndex = 0;        // zero-based, may be negative
    double beatInBar = 0.0;           // [0, beatsPerBar)

    analysis::SliceFeatures features;
};

struct EventModelSettings
{
    int beatsPerBar = 4;
    double silencePeakDb = -72.0;
    double silenceRatioThreshold = 0.98;
    float transientStrengthThreshold = 0.35f;
};

struct EventTimeline
{
    bool valid = false;
    std::string error;
    double bpm = 0.0;
    double firstBeatSeconds = 0.0;
    int beatsPerBar = 4;
    std::int64_t sourceFrames = 0;
    double sourceSampleRate = 0.0;
    std::vector<MusicalEvent> events;
};

/**
    Builds a deterministic, source-aligned event timeline from onset times.
    Onsets are clip-relative seconds; matching strengths are optional and
    normalized by the onset detector to [0, 1]. Events partition the complete
    clip without gaps or overlaps.
*/
EventTimeline buildEventTimeline (const AudioClip& clip,
                                  const std::vector<double>& onsetTimes,
                                  const std::vector<float>& onsetStrengths,
                                  double bpm,
                                  double firstBeatSeconds = 0.0,
                                  const EventModelSettings& settings = {});

const char* eventKindName (EventKind kind) noexcept;

} // namespace vortex::music
