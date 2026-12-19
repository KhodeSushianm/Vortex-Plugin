#include "Core/WavExport.h"

#include "Core/WavIo.h"

#include <algorithm>

namespace vortex::io
{

bool writeWav24 (const juce::File& file,
                 const juce::AudioBuffer<float>& buffer,
                 double sampleRate)
{
    if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() <= 0)
        return false;

    file.getParentDirectory().createDirectory();

    // One WAV writer for the whole project (Core/WavIo.cpp): the spike helper no
    // longer needs juce::AudioFormatWriter, which avoids a second implementation
    // and the deprecated JUCE writer API.
    auto clip = AudioClip::silent (buffer.getNumChannels(), buffer.getNumSamples(), sampleRate);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        std::copy_n (buffer.getReadPointer (ch), buffer.getNumSamples(), clip.getWrite (ch));

    return writeWav24File (file.getFullPathName().toStdString(), clip, {}, nullptr);
}

} // namespace vortex::io