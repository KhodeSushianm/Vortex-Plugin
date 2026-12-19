#include "Core/OfflineStretch.h"

#include <rubberband/RubberBandStretcher.h>

#include <algorithm>
#include <cmath>

namespace vortex::audio
{

juce::AudioBuffer<float> stretchOffline (const juce::AudioBuffer<float>& input,
                                         double sampleRate,
                                         double timeRatio,
                                         double pitchScale,
                                         StretchQuality quality,
                                         bool preserveFormants)
{
    const auto totalIn = input.getNumSamples();
    const auto numChannels = input.getNumChannels();

    if (totalIn <= 0 || numChannels <= 0 || sampleRate <= 0.0)
        return {};

    timeRatio = std::clamp (timeRatio, 0.1, 10.0);
    pitchScale = std::clamp (pitchScale, 0.25, 4.0);

    const auto totalOut = std::max (1, static_cast<int> (std::llround (totalIn * timeRatio)));

    int options = RubberBand::RubberBandStretcher::OptionProcessOffline
                | RubberBand::RubberBandStretcher::OptionTransientsSmooth
                | RubberBand::RubberBandStretcher::OptionDetectorSoft
                | RubberBand::RubberBandStretcher::OptionPitchHighQuality
                | RubberBand::RubberBandStretcher::OptionChannelsTogether;

    options |= (quality == StretchQuality::Finer)
                   ? RubberBand::RubberBandStretcher::OptionEngineFiner
                   : RubberBand::RubberBandStretcher::OptionEngineFaster;

    if (preserveFormants)
        options |= RubberBand::RubberBandStretcher::OptionFormantPreserved;

    RubberBand::RubberBandStretcher stretcher (static_cast<size_t> (std::lround (sampleRate)),
                                               static_cast<size_t> (numChannels),
                                               options,
                                               timeRatio,
                                               pitchScale);

    stretcher.setExpectedInputDuration (static_cast<size_t> (totalIn));
    stretcher.setMaxProcessSize (8192);

    constexpr int blockSize = 8192;
    const auto inputPtrs = input.getArrayOfReadPointers();

    // Pass 1: study the whole input (required in offline mode).
    for (int pos = 0; pos < totalIn; pos += blockSize)
    {
        const int n = std::min (blockSize, totalIn - pos);
        const bool isFinal = (pos + n) >= totalIn;
        const float* ptrs[64] = {};

        for (int ch = 0; ch < std::min (numChannels, 64); ++ch)
            ptrs[ch] = inputPtrs[ch] + pos;

        stretcher.study (ptrs, static_cast<size_t> (n), isFinal);
    }

    juce::AudioBuffer<float> output (numChannels, totalOut);
    output.clear();

    juce::AudioBuffer<float> scratch (numChannels, blockSize);
    int toDrop = stretcher.getStartDelay();
    int written = 0;

    auto drain = [&](bool lastPass)
    {
        while (written < totalOut)
        {
            const int avail = stretcher.available();

            if (avail <= 0)
                break;

            const int want = std::min ({ avail, blockSize, totalOut - written });

            if (toDrop > 0)
            {
                const int drop = std::min (toDrop, want);
                stretcher.retrieve (scratch.getArrayOfWritePointers(), static_cast<size_t> (drop));
                toDrop -= drop;
                continue;
            }

            const int got = static_cast<int> (
                stretcher.retrieve (scratch.getArrayOfWritePointers(), static_cast<size_t> (want)));

            if (got <= 0)
                break;

            for (int ch = 0; ch < numChannels; ++ch)
                output.copyFrom (ch, written, scratch, ch, 0, got);

            written += got;
        }

        juce::ignoreUnused (lastPass);
    };

    // Pass 2: process the input again and collect the output.
    for (int pos = 0; pos < totalIn && written < totalOut; pos += blockSize)
    {
        const int n = std::min (blockSize, totalIn - pos);
        const bool isFinal = (pos + n) >= totalIn;
        const float* ptrs[64] = {};

        for (int ch = 0; ch < std::min (numChannels, 64); ++ch)
            ptrs[ch] = inputPtrs[ch] + pos;

        stretcher.process (ptrs, static_cast<size_t> (n), isFinal);
        drain (isFinal);
    }

    // Collect any remaining frames (offline mode may still hold tail output).
    for (int guard = 0; written < totalOut && guard < 100000; ++guard)
    {
        const int before = written;
        drain (true);

        if (written == before)
            break;
    }

    return output;
}

} // namespace vortex::audio
