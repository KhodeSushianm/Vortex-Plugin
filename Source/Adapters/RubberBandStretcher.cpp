#include "Adapters/RubberBandStretcher.h"

#include <rubberband/RubberBandStretcher.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace vortex::adapters
{

bool RubberBandClipStretcher::stretch (const AudioClip& input,
                                       const StretchSettings& settings,
                                       AudioClip& output,
                                       std::string* error,
                                       const std::atomic<bool>* cancel)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    auto cancelled = [cancel]
    {
        return cancel != nullptr && cancel->load();
    };

    if (cancelled())
        return fail ("cancelled");

    if (input.isEmpty() || input.sampleRate <= 0.0)
        return fail ("input is empty");

    if (input.numChannels() > 64)
        return fail ("too many channels for the stretcher");

    const auto totalIn = input.numFrames();
    const auto channels = input.numChannels();
    const auto timeRatio = std::clamp (settings.timeRatio, 0.1, 10.0);
    const auto pitchScale = std::clamp (settings.pitchScale, 0.25, 4.0);
    const auto totalOut = std::max<int64_t> (1, static_cast<int64_t> (std::llround (static_cast<double> (totalIn) * timeRatio)));

    // Option set follows the library's own guidance: offline + Finer +
    // ChannelsTogether is the highest-quality stretch. The transient and
    // detector flags do nothing on the R3 engine, so they are not set. Formant
    // preservation shifts the timbre and is only wanted for vocals.
    int options = RubberBand::RubberBandStretcher::OptionProcessOffline
                | RubberBand::RubberBandStretcher::OptionChannelsTogether;

    options |= (settings.quality == StretchQuality::Finer)
                   ? RubberBand::RubberBandStretcher::OptionEngineFiner
                   : RubberBand::RubberBandStretcher::OptionEngineFaster;

    if (std::abs (pitchScale - 1.0) > 1.0e-9)
    {
        options |= RubberBand::RubberBandStretcher::OptionPitchHighQuality;

        if (settings.preserveFormants)
            options |= RubberBand::RubberBandStretcher::OptionFormantPreserved;
    }

    constexpr int blockSize = 8192;

    try
    {
        RubberBand::RubberBandStretcher stretcher (static_cast<size_t> (std::lround (input.sampleRate)),
                                                  static_cast<size_t> (channels),
                                                  options,
                                                  timeRatio,
                                                  pitchScale);

        stretcher.setExpectedInputDuration (static_cast<size_t> (totalIn));
        stretcher.setMaxProcessSize (blockSize);

        std::vector<const float*> inputPointers (static_cast<size_t> (channels), nullptr);
        std::vector<float*> outputPointers (static_cast<size_t> (channels), nullptr);

        auto bindInput = [&] (int64_t offset)
        {
            for (int ch = 0; ch < channels; ++ch)
                inputPointers[static_cast<size_t> (ch)] = input.getRead (ch) + offset;
        };

        // Pass 1: study the whole input (offline mode wants to see it all first).
        for (int64_t pos = 0; pos < totalIn; pos += blockSize)
        {
            if (cancelled())
                return fail ("cancelled");

            const auto n = std::min<int64_t> (blockSize, totalIn - pos);
            bindInput (pos);
            stretcher.study (inputPointers.data(), static_cast<size_t> (n), pos + n >= totalIn);
        }

        output = AudioClip::silent (channels, totalOut, input.sampleRate);
        int64_t written = 0;

        // Pass 2: process and drain into the output buffer at the write cursor.
        for (int64_t pos = 0; pos < totalIn && written < totalOut; pos += blockSize)
        {
            if (cancelled())
                return fail ("cancelled");

            const auto n = std::min<int64_t> (blockSize, totalIn - pos);
            bindInput (pos);
            stretcher.process (inputPointers.data(), static_cast<size_t> (n), pos + n >= totalIn);

            for (int guard = 0; guard < 100000 && written < totalOut; ++guard)
            {
                if (cancelled())
                    return fail ("cancelled");

                const auto available = static_cast<int64_t> (stretcher.available());

                if (available <= 0)
                    break;

                const auto want = std::min<int64_t> ({ available, blockSize, totalOut - written });

                for (int ch = 0; ch < channels; ++ch)
                    outputPointers[static_cast<size_t> (ch)] = output.getWrite (ch) + written;

                const auto got = static_cast<int64_t> (stretcher.retrieve (outputPointers.data(), static_cast<size_t> (want)));

                if (got <= 0)
                    break;

                written += got;
            }
        }

        // Drain whatever offline mode is still holding back.
        for (int guard = 0; guard < 100000 && written < totalOut; ++guard)
        {
            if (cancelled())
                return fail ("cancelled");

            const auto available = static_cast<int64_t> (stretcher.available());

            if (available <= 0)
                break;

            const auto want = std::min<int64_t> ({ available, blockSize, totalOut - written });

            for (int ch = 0; ch < channels; ++ch)
                outputPointers[static_cast<size_t> (ch)] = output.getWrite (ch) + written;

            const auto got = static_cast<int64_t> (stretcher.retrieve (outputPointers.data(), static_cast<size_t> (want)));

            if (got <= 0)
                break;

            written += got;
        }

        // Offline mode should produce exactly totalOut frames. Allow at most two
        // frames of rounding (zero-filled by the already-silent buffer); anything
        // shorter than that is a backend failure, not something to hide as a
        // silent tail.
        if (written + 2 < totalOut)
        {
            output = {};
            return fail ("Rubber Band produced only " + std::to_string (written) + " of "
                         + std::to_string (totalOut) + " frames");
        }
    }
    catch (const std::exception& e)
    {
        output = {};
        return fail (std::string ("Rubber Band failed: ") + e.what());
    }
    catch (...)
    {
        output = {};
        return fail ("Rubber Band failed with an unknown error");
    }

    return true;
}

} // namespace vortex::adapters