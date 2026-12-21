#pragma once

#include <cmath>
#include <cstdint>

namespace vortex::tempo
{

/** Number of audio samples in one beat (quarter note). */
inline double samplesPerBeat (double bpm, double sampleRate) noexcept
{
    if (bpm <= 0.0 || sampleRate <= 0.0)
        return 0.0;

    return sampleRate * 60.0 / bpm;
}

/** Number of audio samples in one bar. */
inline double samplesPerBar (double bpm, double sampleRate, int beatsPerBar = 4) noexcept
{
    return samplesPerBeat (bpm, sampleRate) * static_cast<double> (beatsPerBar);
}

/** Exact sample count for a loop of `bars` bars (rounded to nearest sample). */
inline int64_t totalSamplesForBars (int bars, double bpm, double sampleRate, int beatsPerBar = 4) noexcept
{
    return static_cast<int64_t> (std::llround (static_cast<double> (bars)
                                               * static_cast<double> (beatsPerBar)
                                               * samplesPerBeat (bpm, sampleRate)));
}

/**
    Rubber Band time ratio to fit a sample at `sourceBpm` to a project at `targetBpm`.
    Time ratio = output length / input length. Slower source (sourceBpm < targetBpm)
    must be shortened, hence source / target.
*/
inline double stretchRatioForTempos (double sourceBpm, double targetBpm) noexcept
{
    if (sourceBpm <= 0.0 || targetBpm <= 0.0)
        return 1.0;

    return sourceBpm / targetBpm;
}

/** Manual source-tempo overrides live in the same 20..300 BPM window as the host. */
inline bool isValidSourceBpm (double bpm) noexcept
{
    return std::isfinite (bpm) && bpm >= 20.0 && bpm <= 300.0;
}

/** Pitch scale factor for a transposition in semitones. */
inline double pitchScaleForSemitones (double semitones) noexcept
{
    return std::pow (2.0, semitones / 12.0);
}

} // namespace vortex::tempo
