#pragma once

#include "Core/AudioClip.h"

#include <atomic>
#include <string>

namespace vortex
{

enum class StretchQuality
{
    Finer,  // Rubber Band R3 - highest quality, for melodic/instrument content
    Faster  // Rubber Band R2 - lighter on CPU
};

struct StretchSettings
{
    double timeRatio = 1.0;      // output length / input length
    double pitchScale = 1.0;     // 2^(semitones/12)
    StretchQuality quality = StretchQuality::Finer;
    bool preserveFormants = false; // only wanted for vocals
};

/**
    Time-stretch backend.

    The engine depends on this interface rather than on Rubber Band directly, so
    the pipeline can run in unit tests with a deterministic implementation and
    still use the R3/R2 engines in the plugin.
*/
class IStretcher
{
public:
    virtual ~IStretcher() = default;

    /** Must return exactly round(input.numFrames() * timeRatio) frames on success. */
    virtual bool stretch (const AudioClip& input,
                          const StretchSettings& settings,
                          AudioClip& output,
                          std::string* error,
                          const std::atomic<bool>* cancel = nullptr) = 0;
};

/**
    Deterministic, quality-neutral fallback: linear resampling for time stretching
    only, so pitch follows tempo. It rejects any pitchScale other than 1.0 and
    is used by Tests/CoreTests.cpp when Rubber Band is not linked.
*/
class LinearResampleStretcher final : public IStretcher
{
public:
    bool stretch (const AudioClip& input,
                  const StretchSettings& settings,
                  AudioClip& output,
                  std::string* error,
                  const std::atomic<bool>* cancel = nullptr) override;
};

} // namespace vortex