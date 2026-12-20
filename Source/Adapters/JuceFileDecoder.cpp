#include "Adapters/JuceFileDecoder.h"

#include <algorithm>
#include <vector>

namespace vortex::adapters
{

JuceFileDecoder::JuceFileDecoder()
{
    formats.registerBasicFormats();
}

bool JuceFileDecoder::decode (const std::string& path,
                              AudioClip& output,
                              std::string* formatDescription,
                              std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    const juce::File file { juce::String (path) };

    if (! file.existsAsFile())
        return fail ("file not found: " + path);

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return fail ("unsupported or damaged audio file: " + file.getFileName().toStdString());

    const auto sampleRate = reader->sampleRate;

    if (sampleRate < 8000.0 || sampleRate > 384000.0)
        return fail ("unsupported sample rate: " + std::to_string (static_cast<int> (sampleRate)));

    const auto frames = static_cast<int64_t> (reader->lengthInSamples);

    if (frames <= 0)
        return fail ("audio file contains no samples");

    // A loop needs bars, not minutes: 2 minutes of stereo 48 kHz is already
    // ~46 MB per copy, and the decoded clip is referenced by analysis, audition
    // and the render job. Refuse up front instead of allocating.
    constexpr double maxDecodeSeconds = 120.0;

    if (static_cast<double> (frames) / sampleRate > maxDecodeSeconds)
        return fail ("file is longer than 2 minutes; trim it before importing");

    // Stereo or mono only: the slicer renders a single loop, extra channels would
    // just be dropped later anyway.
    const auto channels = std::clamp (static_cast<int> (reader->numChannels), 1, 2);

    output = AudioClip::silent (channels, frames, sampleRate);

    std::vector<float*> pointers (static_cast<size_t> (channels), nullptr);

    constexpr int64_t chunkFrames = 65536;

    for (int64_t position = 0; position < frames; position += chunkFrames)
    {
        const auto count = static_cast<int> (std::min<int64_t> (chunkFrames, frames - position));

        for (int ch = 0; ch < channels; ++ch)
            pointers[static_cast<size_t> (ch)] = output.getWrite (ch) + position;

        if (! reader->read (pointers.data(), channels, position, count))
        {
            output = {};
            return fail ("could not read audio data from " + file.getFileName().toStdString());
        }
    }

    if (formatDescription != nullptr)
    {
        auto description = reader->getFormatName().toStdString();
        description += " " + std::to_string (reader->bitsPerSample) + "-bit";
        description += " " + std::to_string (static_cast<int> (reader->numChannels)) + "ch";
        *formatDescription = description;
    }

    return true;
}

} // namespace vortex::adapters