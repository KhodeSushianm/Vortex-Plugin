#include "Core/Chops.h"
#include "Core/Arrangement.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <utility>

namespace vortex::chops
{

namespace
{

bool validatePlanShape (const AudioClip& loop, const loop::LoopPlan& plan, std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (loop.isEmpty() || loop.sampleRate <= 0.0)
        return fail ("cannot render chops from an empty loop");

    if (! plan.valid || plan.loopFrames <= 0 || plan.sliceCount <= 0)
        return fail ("cannot render chops without a valid loop plan");

    if (loop.numFrames() != plan.loopFrames)
        return fail ("loop length does not match the plan");

    if (plan.sliceMarkers.size() != static_cast<size_t> (plan.sliceCount + 1))
        return fail ("loop plan has incomplete slice markers");

    if (plan.sliceMarkers.front() != 0 || plan.sliceMarkers.back() != plan.loopFrames)
        return fail ("slice markers do not span the loop");

    for (size_t i = 1; i < plan.sliceMarkers.size(); ++i)
        if (plan.sliceMarkers[i] <= plan.sliceMarkers[i - 1])
            return fail ("slice markers must be strictly increasing");

    return true;
}

void copyPrefix (const AudioClip& source, int64_t sourceStart, AudioClip& destination,
                 int64_t destinationStart, int64_t frames)
{
    if (frames <= 0)
        return;

    for (int ch = 0; ch < source.numChannels(); ++ch)
    {
        const auto* src = source.getRead (ch) + sourceStart;
        auto* dst = destination.getWrite (ch) + destinationStart;
        std::copy_n (src, frames, dst);
    }
}

AudioClip reversedCopy (const AudioClip& clip)
{
    auto out = clip;

    for (auto& channel : out.chans)
        std::reverse (channel.begin(), channel.end());

    return out;
}

bool allFinite (const AudioClip& clip)
{
    for (const auto& channel : clip.chans)
        for (const auto sample : channel)
            if (! std::isfinite (sample))
                return false;

    return true;
}

} // namespace

std::vector<ChopEdit> defaultChops (const loop::LoopPlan& plan)
{
    std::vector<ChopEdit> edits;

    if (! plan.valid || plan.sliceCount <= 0)
        return edits;

    edits.reserve (static_cast<size_t> (plan.sliceCount));

    for (int i = 0; i < plan.sliceCount; ++i)
    {
        ChopEdit edit;
        edit.sliceIndex = i;
        edits.push_back (edit);
    }

    return edits;
}

std::vector<ChopEdit> randomChops (const loop::LoopPlan& plan, std::uint32_t seed)
{
    std::vector<ChopEdit> edits;

    if (! plan.valid || plan.sliceCount <= 0)
        return edits;

    // Use a fixed local generator so the pad depends only on the seed and the
    // plan, never on the platform's random_device.
    std::mt19937 rng (seed == 0 ? 1u : seed);
    std::uniform_int_distribution<int> sliceDist (0, plan.sliceCount - 1);
    std::uniform_int_distribution<int> chanceDist (0, 99);
    std::uniform_int_distribution<int> pitchDist (kMinPitchSemitones, kMaxPitchSemitones);
    std::uniform_int_distribution<int> repeatDist (2, kMaxRepeat);

    edits.reserve (static_cast<size_t> (plan.sliceCount));

    for (int i = 0; i < plan.sliceCount; ++i)
    {
        ChopEdit edit;

        if (chanceDist (rng) < 12)
        {
            edit.sliceIndex = kEmptySlice;
            edits.push_back (edit);
            continue;
        }

        edit.sliceIndex = sliceDist (rng);
        edit.reverse = chanceDist (rng) < 22;
        edit.muted = chanceDist (rng) < 6;

        if (chanceDist (rng) < 18)
            edit.pitchSemitones = pitchDist (rng);

        if (chanceDist (rng) < 14)
            edit.repeat = repeatDist (rng);

        edits.push_back (edit);
    }

    return edits;
}

bool validateChops (const loop::LoopPlan& plan,
                    const std::vector<ChopEdit>& edits,
                    std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (! plan.valid || plan.sliceCount <= 0)
        return fail ("cannot validate chops without a valid loop plan");

    if (static_cast<int> (edits.size()) != plan.sliceCount)
        return fail ("chop pad must have one entry per output slot");

    for (const auto& edit : edits)
    {
        // A slot may be empty; any slice may be placed in more than one slot.
        if (edit.sliceIndex < kEmptySlice || edit.sliceIndex >= plan.sliceCount)
            return fail ("chop slice index is out of range");

        if (edit.pitchSemitones < kMinPitchSemitones || edit.pitchSemitones > kMaxPitchSemitones)
            return fail ("chop pitch must be between -12 and +12 semitones");

        if (edit.repeat < 1 || edit.repeat > kMaxRepeat)
            return fail ("chop repeat must be between 1 and 4");
    }

    return true;
}

bool renderChops (const AudioClip& loop,
                  const loop::LoopPlan& plan,
                  const ChopsRequest& request,
                  IStretcher& stretcher,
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

    if (! validatePlanShape (loop, plan, error))
        return false;

    if (! std::isfinite (request.spliceFadeMs) || request.spliceFadeMs < 0.0 || request.spliceFadeMs > 100.0)
        return fail ("splice fade must be between 0 and 100 ms");

    if (! std::isfinite (request.targetPeak) || request.targetPeak <= 0.0f || request.targetPeak > 1.0f)
        return fail ("target peak must be in (0, 1]");

    const auto edits = request.edits.empty() ? defaultChops (plan) : request.edits;

    if (! validateChops (plan, edits, error))
        return false;

    const auto fadeFrames = static_cast<int64_t> (std::llround (request.spliceFadeMs * 0.001 * loop.sampleRate));
    const auto channels = loop.numChannels();
    const auto frames = loop.numFrames();
    const auto sampleRate = loop.sampleRate;

    AudioClip result = AudioClip::silent (channels, frames, sampleRate);

    // Pitch-shifted slices are rendered once per (source slice, pitch) and
    // reused for repeats, reverses and reordered slots.
    std::map<std::pair<int, int>, AudioClip> pitchCache;

    for (int slot = 0; slot < plan.sliceCount; ++slot)
    {
        if (cancelled())
            return fail ("cancelled");

        const auto& edit = edits[static_cast<size_t> (slot)];
        const auto destinationStart = plan.sliceMarkers[static_cast<size_t> (slot)];
        const auto destinationEnd = plan.sliceMarkers[static_cast<size_t> (slot + 1)];
        const auto destinationLength = destinationEnd - destinationStart;

        if (edit.sliceIndex == kEmptySlice || edit.muted || destinationLength <= 0)
            continue;

        const auto key = std::make_pair (edit.sliceIndex, edit.pitchSemitones);
        auto cached = pitchCache.find (key);

        if (cached == pitchCache.end())
        {
            const auto sourceStart = plan.sliceMarkers[static_cast<size_t> (edit.sliceIndex)];
            const auto sourceEnd = plan.sliceMarkers[static_cast<size_t> (edit.sliceIndex + 1)];
            auto slice = extractRange (loop, sourceStart, sourceEnd - sourceStart);

            if (slice.isEmpty())
                return fail ("chop slice could not be extracted");

            if (edit.pitchSemitones != 0)
            {
                StretchSettings stretchSettings;
                stretchSettings.timeRatio = 1.0;
                stretchSettings.pitchScale = tempo::pitchScaleForSemitones (static_cast<double> (edit.pitchSemitones));
                stretchSettings.quality = StretchQuality::Finer;
                stretchSettings.preserveFormants = true;

                AudioClip stretched;
                std::string stretchError;

                if (! stretcher.stretch (slice, stretchSettings, stretched, &stretchError, cancel))
                {
                    if (cancelled())
                        return fail ("cancelled");

                    return fail (stretchError.empty() ? "chop pitch stretch failed" : stretchError);
                }

                if (cancelled())
                    return fail ("cancelled");

                if (stretched.isEmpty() || stretched.numChannels() != channels)
                    return fail ("chop pitch stretch returned an invalid clip");

                // The slot length is fixed: trim or pad any backend rounding.
                resizeTo (stretched, slice.numFrames());

                // A trimmed tail is a hard cut; close it with a short fade.
                const auto tailFade = std::min<int64_t> (fadeFrames, stretched.numFrames() / 4);

                if (tailFade > 0)
                    fadeRangeOut (stretched, stretched.numFrames() - tailFade, tailFade);

                slice = std::move (stretched);
            }

            cached = pitchCache.emplace (key, std::move (slice)).first;
        }

        const auto& processed = cached->second;
        const AudioClip* source = &processed;
        AudioClip reversed;

        if (edit.reverse)
        {
            reversed = reversedCopy (processed);
            source = &reversed;
        }

        const int repeats = edit.repeat;

        for (int r = 0; r < repeats; ++r)
        {
            const auto segmentStart = destinationStart + (destinationLength * r) / repeats;
            const auto segmentEnd = destinationStart + (destinationLength * (r + 1)) / repeats;
            const auto segmentLength = segmentEnd - segmentStart;

            if (segmentLength <= 0)
                continue;

            const auto copyLength = std::min (segmentLength, source->numFrames());
            copyPrefix (*source, 0, result, segmentStart, copyLength);

            // Repeats restart the slice inside the slot, so each seam is a hard
            // cut unless a short fade closes it. Slot edges get the regular
            // splice fade below; these cover the repeat seams and the cut that
            // appears when the slice is longer than the segment.
            const auto regionFade = std::min ({ fadeFrames, segmentLength / 2, copyLength });

            if (regionFade > 0)
            {
                if (r > 0)
                    fadeRangeIn (result, segmentStart, regionFade);

                if (copyLength < segmentLength)
                    fadeRangeOut (result, segmentStart + copyLength - regionFade, regionFade);
            }
        }
    }

    if (request.removeDc)
        removeDcOffset (result);

    // Every slot boundary in the assembled loop is a possible splice.
    std::vector<int64_t> splices;
    splices.reserve (static_cast<size_t> (plan.sliceCount - 1));

    for (int slot = 1; slot < plan.sliceCount; ++slot)
        splices.push_back (plan.sliceMarkers[static_cast<size_t> (slot)]);

    arrangement::applySpliceFades (result, splices, fadeFrames);

    if (request.normalize)
        matchLoudness (result, request.targetRms, request.targetPeak);

    if (cancelled())
        return fail ("cancelled");

    if (! allFinite (result))
        return fail ("chop render produced invalid samples");

    output = std::move (result);
    return true;
}

} // namespace vortex::chops
