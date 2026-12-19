#pragma once

#include "Core/OfflineEngine.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace vortex::adapters
{

/**
    JUCE-backed decoder: gives the offline engine WAV/AIFF/FLAC/MP3/OGG input
    without the core having to know anything about juce::AudioFormat.
*/
class JuceFileDecoder final : public engine::IAudioDecoder
{
public:
    JuceFileDecoder();

    bool decode (const std::string& path,
                 AudioClip& output,
                 std::string* formatDescription,
                 std::string* error) override;

private:
    juce::AudioFormatManager formats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JuceFileDecoder)
};

} // namespace vortex::adapters