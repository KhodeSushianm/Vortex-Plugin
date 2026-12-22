#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace vortex
{

/**
    Planar, non-interleaved audio buffer used by the offline engine.

    Deliberately free of any JUCE dependency so the whole import -> analyse ->
    time-map -> slice -> export pipeline can be built and unit-tested without a
    plugin host (see Tests/CoreTests.cpp).
*/
struct AudioClip
{
    std::vector<std::vector<float>> chans;
    double sampleRate = 0.0;

    int numChannels() const noexcept { return static_cast<int> (chans.size()); }
    int64_t numFrames() const noexcept { return chans.empty() ? 0 : static_cast<int64_t> (chans[0].size()); }
    bool isEmpty() const noexcept { return numChannels() <= 0 || numFrames() <= 0; }
    double durationSeconds() const noexcept { return sampleRate > 0.0 ? static_cast<double> (numFrames()) / sampleRate : 0.0; }

    const float* getRead (int channel) const noexcept { return chans[static_cast<size_t> (channel)].data(); }
    float* getWrite (int channel) noexcept { return chans[static_cast<size_t> (channel)].data(); }
    float sample (int channel, int64_t frame) const noexcept { return chans[static_cast<size_t> (channel)][static_cast<size_t> (frame)]; }

    static AudioClip silent (int numChannels, int64_t frames, double sampleRate);
};

/** Largest absolute sample value across all channels (0 for an empty clip). */
float clipPeak (const AudioClip& clip) noexcept;

/** Root-mean-square of the whole clip, averaged over channels. */
double clipRms (const AudioClip& clip) noexcept;

/** Mean sample value across the whole clip (DC offset estimator). */
double clipDcOffset (const AudioClip& clip) noexcept;

/** Sums all channels into a single mono channel at the same sample rate. */
AudioClip toMono (const AudioClip& clip);

/** Ensures the clip has at most `maxChannels` channels (nothing is summed). */
void clampChannelCount (AudioClip& clip, int maxChannels);

void applyGain (AudioClip& clip, float gain) noexcept;
void removeDcOffset (AudioClip& clip);
void normalizePeak (AudioClip& clip, float targetPeak);

/**
    Common output level. Every loop, variation, arrangement and chops render is
    brought to the same RMS so switching between them does not jump in level.
    The ceiling keeps the loudest transient under -1 dBFS.
*/
inline constexpr float kLoopTargetRms = 0.115f;    // about -18.8 dBFS
inline constexpr float kLoopPeakCeiling = 0.891f;  // -1 dBFS

/** Matches the clip to a common RMS, then scales down only if the peak exceeds the ceiling. */
void matchLoudness (AudioClip& clip, float targetRms = kLoopTargetRms, float peakCeiling = kLoopPeakCeiling);

/** Copies `count` frames starting at `start`; the range is clamped to the clip. */
AudioClip extractRange (const AudioClip& clip, int64_t start, int64_t count);

/** Equal-power fade over the first/last N frames (no-op when the fade is longer than the clip). */
void fadeEdges (AudioClip& clip, int64_t fadeInFrames, int64_t fadeOutFrames);

/** Equal-power fade in/out over a frame range inside a clip (clamped to the clip). */
void fadeRangeIn (AudioClip& clip, int64_t start, int64_t frames);
void fadeRangeOut (AudioClip& clip, int64_t start, int64_t frames);

/** True when every sample is below `threshold` in absolute value. */
bool isSilent (const AudioClip& clip, float threshold = 1.0e-6f) noexcept;

struct ContentBounds
{
    int64_t start = 0;  // first frame above the threshold
    int64_t end = 0;    // one past the last frame above the threshold
};

/**
    Finds the audible part of a clip.

    The threshold is relative to the clip peak (`thresholdDb` below peak), with a
    `minSilenceMs` guard so a short silent gap does not truncate the result.
*/
ContentBounds findContentBounds (const AudioClip& clip, float thresholdDb = -60.0f, double minSilenceMs = 40.0);

/**
    Repeats `source` until it is exactly `frames` long, cross-fading each seam with
    an equal-power window so tiled material has no clicks.
*/
AudioClip tileToLength (const AudioClip& source, int64_t frames, int64_t crossfadeFrames);

/** Trims or zero-pads a clip to exactly `frames` frames. */
void resizeTo (AudioClip& clip, int64_t frames);

/** Decibel conversion helpers (amplitude, not power). */
inline double gainToDb (double gain) noexcept
{
    return gain > 0.0 ? 20.0 * std::log10 (gain) : -200.0;
}

inline double dbToGain (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

} // namespace vortex