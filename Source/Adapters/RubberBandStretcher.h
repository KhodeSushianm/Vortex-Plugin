#pragma once

#include "Core/Stretcher.h"

namespace vortex::adapters
{

/**
    Rubber Band backed stretcher (offline study + process pass).

    Uses the R3 engine for melodic material by default, with optional formant
    preservation. Both passes are required in offline mode; the result has
    exactly round(inputFrames * timeRatio) frames, and a render missing more
    than two frames is reported as an error instead of being padded.
*/
class RubberBandClipStretcher final : public IStretcher
{
public:
    RubberBandClipStretcher() = default;

    bool stretch (const AudioClip& input,
                  const StretchSettings& settings,
                  AudioClip& output,
                  std::string* error,
                  const std::atomic<bool>* cancel = nullptr) override;
};

} // namespace vortex::adapters