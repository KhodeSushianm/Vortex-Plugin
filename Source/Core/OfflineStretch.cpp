#include "Core/OfflineStretch.h"

#include "Adapters/RubberBandStretcher.h"
#include "Core/AudioClip.h"

#include <algorithm>
#include <vector>

namespace vortex::audio
{

namespace
{

AudioClip toClip (const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    AudioClip clip = AudioClip::silent (buffer.getNumChannels(), buffer.getNumSamples(), sampleRate);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        std::copy_n (buffer.getReadPointer (ch), buffer.getNumSamples(), clip.getWrite (ch));

    return clip;
}

juce::AudioBuffer<float> toBuffer (const AudioClip& clip)
{
    juce::AudioBuffer<float> buffer (clip.numChannels(), static_cast<int> (clip.numFrames()));

    for (int ch = 0; ch < clip.numChannels(); ++ch)
        std::copy_n (clip.getRead (ch), clip.numFrames(), buffer.getWritePointer (ch));

    return buffer;
}

} // namespace

juce::AudioBuffer<float> stretchOffline (const juce::AudioBuffer<float>& input,
                                         double sampleRate,
                                         double timeRatio,
                                         double pitchScale,
                                         StretchQuality quality,
                                         bool preserveFormants)
{
    if (input.getNumSamples() <= 0 || input.getNumChannels() <= 0 || sampleRate <= 0.0)
        return {};

    // The Phase 0 entry point now shares the engine's Rubber Band adapter, so the
    // spike UI and the offline pipeline cannot drift apart.
    adapters::RubberBandClipStretcher stretcher;

    StretchSettings settings;
    settings.timeRatio = timeRatio;
    settings.pitchScale = pitchScale;
    settings.quality = quality;
    settings.preserveFormants = preserveFormants;

    AudioClip stretched;
    std::string error;

    if (! stretcher.stretch (toClip (input, sampleRate), settings, stretched, &error))
        return {};

    return toBuffer (stretched);
}

} // namespace vortex::audio