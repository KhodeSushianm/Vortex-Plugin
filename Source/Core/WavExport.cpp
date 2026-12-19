#include "Core/WavExport.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace vortex::io
{

bool writeWav24 (const juce::File& file,
                 const juce::AudioBuffer<float>& buffer,
                 double sampleRate)
{
    if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() <= 0)
        return false;

    file.getParentDirectory().createDirectory();
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat format;
    const auto numChannels = static_cast<unsigned int> (buffer.getNumChannels());

    std::unique_ptr<juce::AudioFormatWriter> writer (
        format.createWriterFor (stream.get(), sampleRate, numChannels, 24, {}, 0));

    if (writer == nullptr)
        return false;

    stream.release(); // writer now owns the stream

    const bool wrote = writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    writer->flush();
    return wrote;
}

} // namespace vortex::io
