#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "Core/Stretcher.h"

namespace vortex::audio
{

/** Phase 0 name for the engine's quality setting (kept so the spike API still builds). */
using StretchQuality = vortex::StretchQuality;

/**
    Offline time-stretch / pitch-shift using Rubber Band (offline study + process pass).

    @param input       source audio (any channel count >= 1)
    @param sampleRate  sample rate of input and output
    @param timeRatio   output length / input length (see vortex::tempo::stretchRatioForTempos)
    @param pitchScale  2^(semitones/12); 1.0 = no pitch change
    @param quality     R3 (default) or R2 engine
    @param preserveFormants  keep formants for vocals / sustained instruments

    The result is trimmed/zero-padded to exactly round(inputSamples * timeRatio) frames.
*/
juce::AudioBuffer<float> stretchOffline (const juce::AudioBuffer<float>& input,
                                         double sampleRate,
                                         double timeRatio,
                                         double pitchScale = 1.0,
                                         StretchQuality quality = StretchQuality::Finer,
                                         bool preserveFormants = true);

} // namespace vortex::audio