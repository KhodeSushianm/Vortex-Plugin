#include "Core/MusicalEvent.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace vortex::music
{
namespace
{

std::uint64_t makeEventId (std::int64_t start, std::int64_t end, std::size_t ordinal) noexcept
{
    // FNV-1a over the stable source coordinates and ordinal; zero is reserved.
    std::uint64_t hash = 14695981039346656037ull;
    const auto mix = [&hash] (std::uint64_t value)
    {
        for (int i = 0; i < 8; ++i)
        {
            hash ^= (value >> (i * 8)) & 0xffu;
            hash *= 1099511628211ull;
        }
    };
    mix (static_cast<std::uint64_t> (start));
    mix (static_cast<std::uint64_t> (end));
    mix (static_cast<std::uint64_t> (ordinal));
    return hash == 0 ? 1 : hash;
}

double positiveModulo (double value, double modulus) noexcept
{
    auto result = std::fmod (value, modulus);
    if (result < 0.0)
        result += modulus;
    return result;
}

EventKind classify (const analysis::SliceFeatures& features,
                    const EventModelSettings& settings) noexcept
{
    if (features.peakDb <= settings.silencePeakDb
        || features.silenceRatio >= settings.silenceRatioThreshold)
        return EventKind::Silence;

    if (features.transientStrength >= settings.transientStrengthThreshold)
        return EventKind::Transient;

    return EventKind::Sustained;
}

} // namespace

EventTimeline buildEventTimeline (const AudioClip& clip,
                                  const std::vector<double>& onsetTimes,
                                  const std::vector<float>& onsetStrengths,
                                  double bpm,
                                  double firstBeatSeconds,
                                  const EventModelSettings& settings)
{
    EventTimeline result;
    result.bpm = bpm;
    result.firstBeatSeconds = firstBeatSeconds;
    result.beatsPerBar = settings.beatsPerBar;

    const auto fail = [&result] (const char* message)
    {
        result.error = message;
        result.events.clear();
        result.valid = false;
        return result;
    };

    if (clip.isEmpty() || ! std::isfinite (clip.sampleRate) || clip.sampleRate <= 0.0)
        return fail ("source clip is empty or has an invalid sample rate");

    if (! std::isfinite (bpm) || bpm <= 0.0 || bpm > 1000.0)
        return fail ("BPM must be finite and in (0, 1000]");

    if (! std::isfinite (firstBeatSeconds))
        return fail ("first beat position must be finite");

    if (settings.beatsPerBar < 1 || settings.beatsPerBar > 16)
        return fail ("beats per bar must be between 1 and 16");

    if (! std::isfinite (settings.silencePeakDb)
        || ! std::isfinite (settings.silenceRatioThreshold)
        || settings.silenceRatioThreshold < 0.0 || settings.silenceRatioThreshold > 1.0
        || ! std::isfinite (settings.transientStrengthThreshold)
        || settings.transientStrengthThreshold < 0.0f || settings.transientStrengthThreshold > 1.0f)
        return fail ("event classification thresholds are invalid");

    // Sort valid onset/strength pairs so callers are not required to pre-sort.
    std::vector<std::pair<double, float>> ordered;
    ordered.reserve (onsetTimes.size());
    const auto duration = clip.durationSeconds();
    for (std::size_t i = 0; i < onsetTimes.size(); ++i)
    {
        const auto time = onsetTimes[i];
        if (! std::isfinite (time) || time <= 0.0 || time >= duration)
            continue;
        const auto strength = i < onsetStrengths.size() && std::isfinite (onsetStrengths[i])
                                  ? std::clamp (onsetStrengths[i], 0.0f, 1.0f) : 0.0f;
        ordered.emplace_back (time, strength);
    }
    std::stable_sort (ordered.begin(), ordered.end(),
                      [] (const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<double> sortedTimes;
    std::vector<float> sortedStrengths;
    sortedTimes.reserve (ordered.size());
    sortedStrengths.reserve (ordered.size());
    for (const auto& onset : ordered)
    {
        if (! sortedTimes.empty() && onset.first == sortedTimes.back())
        {
            sortedStrengths.back() = std::max (sortedStrengths.back(), onset.second);
            continue;
        }
        sortedTimes.push_back (onset.first);
        sortedStrengths.push_back (onset.second);
    }

    analysis::SliceFeatureSettings featureSettings;
    const auto features = analysis::extractSliceFeatures (clip, sortedTimes, sortedStrengths, featureSettings);
    if (features.empty())
        return fail ("no source events could be extracted");

    const auto frames = clip.numFrames();
    result.sourceFrames = frames;
    result.sourceSampleRate = clip.sampleRate;
    result.events.reserve (features.size());

    const auto beatsPerSecond = bpm / 60.0;
    for (std::size_t i = 0; i < features.size(); ++i)
    {
        const auto& feature = features[i];
        auto startFrame = static_cast<std::int64_t> (std::llround (feature.startSeconds * clip.sampleRate));
        auto endFrame = static_cast<std::int64_t> (std::llround (feature.endSeconds * clip.sampleRate));
        startFrame = std::clamp<std::int64_t> (startFrame, 0, frames);
        endFrame = std::clamp<std::int64_t> (endFrame, 0, frames);
        if (endFrame <= startFrame)
            continue;

        MusicalEvent event;
        event.id = makeEventId (startFrame, endFrame, i);
        event.kind = classify (feature, settings);
        event.sourceStartFrame = startFrame;
        event.sourceEndFrame = endFrame;
        event.startSeconds = static_cast<double> (startFrame) / clip.sampleRate;
        event.endSeconds = static_cast<double> (endFrame) / clip.sampleRate;
        // Compute in extended precision and validate before converting the bar
        // coordinate to int64_t. A finite but extreme grid origin can otherwise
        // make the floating-to-integer conversion undefined.
        const auto startBeatWide = (static_cast<long double> (event.startSeconds)
                                    - static_cast<long double> (firstBeatSeconds))
                                   * static_cast<long double> (beatsPerSecond);
        const auto durationBeatsWide = (static_cast<long double> (event.endSeconds)
                                        - static_cast<long double> (event.startSeconds))
                                       * static_cast<long double> (beatsPerSecond);
        const auto barIndexWide = std::floor (startBeatWide
                                              / static_cast<long double> (settings.beatsPerBar));
        if (! std::isfinite (startBeatWide) || ! std::isfinite (durationBeatsWide)
            || ! std::isfinite (barIndexWide)
            || barIndexWide < static_cast<long double> (std::numeric_limits<std::int64_t>::min())
            || barIndexWide > static_cast<long double> (std::numeric_limits<std::int64_t>::max()))
            return fail ("beat-grid position is outside the supported range");

        event.startBeat = static_cast<double> (startBeatWide);
        event.durationBeats = static_cast<double> (durationBeatsWide);
        event.barIndex = static_cast<std::int64_t> (barIndexWide);
        event.beatInBar = positiveModulo (event.startBeat, static_cast<double> (settings.beatsPerBar));
        event.features = feature;
        result.events.push_back (std::move (event));
    }

    if (result.events.empty())
        return fail ("event extraction produced no valid source ranges");

    // The feature extractor is expected to partition the source. Enforce that
    // invariant here so downstream arrangement code can rely on exact coverage.
    if (result.events.front().sourceStartFrame != 0
        || result.events.back().sourceEndFrame != frames)
        return fail ("event ranges do not cover the complete source clip");

    for (std::size_t i = 1; i < result.events.size(); ++i)
        if (result.events[i - 1].sourceEndFrame != result.events[i].sourceStartFrame)
            return fail ("event ranges contain a gap or overlap");

    result.valid = true;
    return result;
}

const char* eventKindName (EventKind kind) noexcept
{
    switch (kind)
    {
        case EventKind::Transient: return "Transient";
        case EventKind::Sustained: return "Sustained";
        case EventKind::Silence:   return "Silence";
    }
    return "Unknown";
}

} // namespace vortex::music
