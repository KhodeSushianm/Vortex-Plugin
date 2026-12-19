#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace vortex::io
{

/** Writes a buffer to a 24-bit PCM WAV file. Creates parent folders as needed. */
bool writeWav24 (const juce::File& file,
                 const juce::AudioBuffer<float>& buffer,
                 double sampleRate);

} // namespace vortex::io
