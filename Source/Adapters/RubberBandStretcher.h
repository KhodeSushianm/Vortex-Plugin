#pragma once

#include "Core/Stretcher.h"

namespace vortex::adapters
{

/**
    Rubber Band backed stretcher (offline study + process pass).

    Uses the R3 engine for melodic material by default, with optional formant
    preservation. Both passes are required in offline mode; the result is trimmed
    or zero-padded to exactly round(inputFrames * timeRatio) frames so the engine
    can trust the loop length.
*/
class RubberBandClipStretcher final : public IStretcher
{
public:
    RubberBandClipStretcher() = default;

    bool stretch (const AudioClip& input,
                  const StretchSettings& settings,
                  AudioClip& output,
                  std::string* error) override;
};

} // namespace vortex::adapters