#include "Core/Stretcher.h"

#include <algorithm>
#include <cmath>

namespace vortex
{

bool LinearResampleStretcher::stretch (const AudioClip& input,
                                       const StretchSettings& settings,
                                       AudioClip& output,
                                       std::string* error,
                                       const std::atomic<bool>* cancel)
{
    if (input.isEmpty() || input.sampleRate <= 0.0)
    {
        if (error != nullptr)
            *error = "input is empty";

        return false;
    }

    if (cancel != nullptr && cancel->load())
    {
        if (error != nullptr)
            *error = "cancelled";

        output = {};
        return false;
    }

    // This fallback is a plain resampler: pitch follows tempo by design, so an
    // independent pitch shift is impossible here. Fail loudly instead of
    // silently ignoring pitchScale; the Rubber Band adapter is the real backend.
    if (std::abs (settings.pitchScale - 1.0) > 1.0e-9)
    {
        if (error != nullptr)
            *error = "linear fallback only supports time stretching (pitchScale must be 1.0)";

        output = {};
        return false;
    }

    const auto ratio = std::clamp (settings.timeRatio, 0.05, 20.0);
    const auto srcFrames = input.numFrames();
    const auto dstFrames = std::max<int64_t> (1, static_cast<int64_t> (std::llround (static_cast<double> (srcFrames) * ratio)));
    const auto channels = input.numChannels();

    output = AudioClip::silent (channels, dstFrames, input.sampleRate);

    const auto step = static_cast<double> (srcFrames) / static_cast<double> (dstFrames);

    for (int64_t i = 0; i < dstFrames; ++i)
    {
        if ((i & 4095) == 0 && cancel != nullptr && cancel->load())
        {
            if (error != nullptr)
                *error = "cancelled";

            output = {};
            return false;
        }

        const auto position = static_cast<double> (i) * step;
        const auto index = static_cast<int64_t> (position);
        const auto frac = static_cast<float> (position - static_cast<double> (index));
        const auto next = std::min (index + 1, srcFrames - 1);
        const auto current = std::min (index, srcFrames - 1);

        for (int ch = 0; ch < channels; ++ch)
        {
            const auto a = input.sample (ch, current);
            const auto b = input.sample (ch, next);
            output.getWrite (ch)[static_cast<size_t> (i)] = a + (b - a) * frac;
        }
    }

    return true;
}

} // namespace vortex
