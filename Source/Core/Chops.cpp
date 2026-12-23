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
    return randomChops (plan, seed, ChopStyle::Spontaneous);
}

std::vector<ChopEdit> randomChops (const loop::LoopPlan& plan, std::uint32_t seed, ChopStyle style)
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

    int restChance = 12;
    int reverseChance = 22;
    int pitchChance = 18;
    int repeatChance = 14;
    int muteChance = 6;

    switch (style)
    {
        case ChopStyle::Chill:
            restChance = 8;
            reverseChance = 34;
            pitchChance = 8;
            repeatChance = 8;
            muteChance = 2;
            break;

        case ChopStyle::Spontaneous:
            break;

        case ChopStyle::Wild:
            restChance = 18;
            reverseChance = 48;
            pitchChance = 42;
            repeatChance = 34;
            muteChance = 9;
            break;
    }

    edits.reserve (static_cast<size_t> (plan.sliceCount));

    for (int i = 0; i < plan.sliceCount; ++i)
    {
        ChopEdit edit;

        if (chanceDist (rng) < restChance)
        {
            edit.sliceIndex = kEmptySlice;
            edits.push_back (edit);
            continue;
        }

        edit.sliceIndex = sliceDist (rng);
        edit.reverse = chanceDist (rng) < reverseChance;
        edit.muted = chanceDist (rng) < muteChance;

        if (chanceDist (rng) < pitchChance)
            edit.pitchSemitones = style == ChopStyle::Wild && chanceDist (rng) < 45
                                      ? (chanceDist (rng) < 50 ? 12 : -12)
                                      : pitchDist (rng);

        if (chanceDist (rng) < repeatChance)
            edit.repeat = repeatDist (rng);

        edits.push_back (edit);
    }

    return edits;
}

std::vector<ChopPreset> chopPresets()
{
    static const char* bases[] {
        "Reverse Every Other", "Reverse Order", "Reverse Pairs", "Reverse Pickups",
        "Reverse Roll Fill", "Reverse The Fourth", "Octave Sandwich", "Ping Pong Pairs",
        "Pumped Mirror", "Quarter Roll Fill", "Shimmer Half Speed", "Mirror Roll",
        "Stutter Steps", "Tape Echo Chops", "Night Shift", "Half Time Bounce",
        "Double Up", "Drift Apart", "Broken Loop", "Pickup Call", "Ghost Slices",
        "Wide Swings", "Final Stretch"
    };
    static const char* suffixes[] { "", " II", " III" };

    std::vector<ChopPreset> presets;
    presets.reserve (69);

    for (int pattern = 0; pattern < 23; ++pattern)
    {
        for (int variant = 0; variant < 3; ++variant)
        {
            ChopPreset preset;
            preset.name = std::string (bases[pattern]) + suffixes[variant];
            preset.pattern = pattern;
            preset.variant = variant;
            preset.description = pattern == 0 ? "chops, the canonical reverse-every-other pad"
                                               : (pattern < 6 ? "reverse pattern chops"
                                                              : (pattern < 12 ? "octave and mirror chops"
                                                                              : "rhythmic chop patterns"));
            presets.push_back (std::move (preset));
        }
    }

    return presets;
}

std::vector<ChopEdit> presetChops (const loop::LoopPlan& plan, int presetIndex)
{
    if (! plan.valid || plan.sliceCount <= 0)
        return {};

    const auto presets = chopPresets();

    if (presetIndex < 0 || presetIndex >= static_cast<int> (presets.size()))
        return defaultChops (plan);

    const auto& preset = presets[static_cast<size_t> (presetIndex)];
    auto edits = defaultChops (plan);
    const int count = plan.sliceCount;
    const int variant = preset.variant;

    auto reverseAll = [&] { for (auto& e : edits) e.reverse = true; };
    auto setPitch = [&] (int slot, int semitones)
    {
        if (slot >= 0 && slot < count)
            edits[static_cast<size_t> (slot)].pitchSemitones = semitones;
    };

    switch (preset.pattern)
    {
        case 0: // Reverse every other (variant picks the phase)
            for (int i = variant % 2; i < count; i += 2) edits[i].reverse = true;
            break;
        case 1: // Reverse order
            reverseAll();
            std::reverse (edits.begin(), edits.end());
            break;
        case 2: // Reverse pairs
            for (int i = 0; i < count; ++i)
            {
                const bool second = (i / (1 + variant)) % 2 == 1;
                edits[i].reverse = second;
            }
            break;
        case 3: // Reverse pickups
            for (int i = 0; i < count; ++i)
                if (i % 4 == 3) edits[i].reverse = true;
            break;
        case 4: // Reverse roll fill
        {
            reverseAll();
            const int tail = std::min (count, 2 + variant);
            const int last = count - 1;

            for (int i = 0; i < tail && last - i >= 0; ++i)
            {
                if (i % 2 == 1)
                    edits[static_cast<size_t> (last - i)] = edits[static_cast<size_t> (last)];
            }
            break;
        }
        case 5: // Reverse the fourth
            for (int i = 0; i < count; ++i)
                if ((i * 4 / std::max (1, count)) == 3 && i >= (count * 3) / 4)
                    edits[i].reverse = true;
            break;
        case 6: // Octave sandwich
            for (int i = 0; i < count; ++i)
                edits[i].pitchSemitones = (i % 2 == 0 ? 12 : -12) * (variant % 2 == 0 ? 1 : -1);
            break;
        case 7: // Ping pong pairs
            for (int i = 0; i < count; ++i)
            {
                const int pair = (i / 2) % 2;
                if (pair == 1)
                    edits[static_cast<size_t> (i)].reverse = true;
            }
            break;
        case 8: // Pumped mirror
            for (int i = 0; i < count; ++i)
            {
                const int src = count - 1 - i;
                edits[static_cast<size_t> (i)] = edits[static_cast<size_t> (src)];
                edits[static_cast<size_t> (i)].reverse = i % 2 == 0;
                edits[static_cast<size_t> (i)].repeat = 1 + (variant % 2);
            }
            break;
        case 9: // Quarter roll fill
        {
            const int quarter = std::max (1, count / 4);
            const int last = count - 1;

            for (int i = 0; i < quarter; ++i)
                edits[static_cast<size_t> (last - i)] = edits[static_cast<size_t> (last)];
            break;
        }
        case 10: // Shimmer half speed (octave + reverse tail)
            for (int i = 0; i < count; ++i)
            {
                edits[i].pitchSemitones = variant == 0 ? 12 : (variant == 1 ? 7 : -12);
                edits[i].reverse = i >= count / 2;
            }
            break;
        case 11: // Mirror roll
            for (int i = 0; i < count; ++i)
            {
                edits[static_cast<size_t> (i)].sliceIndex = count - 1 - i;
                edits[static_cast<size_t> (i)].reverse = i % 3 == 0;
            }
            break;
        case 12: // Stutter steps
            for (int i = 0; i < count; ++i)
                if (i % 2 == 1)
                    edits[i].repeat = 2 + (variant % 3);
            break;
        case 13: // Tape echo chops
            for (int i = 0; i < count; ++i)
            {
                if (i % 4 == 2) edits[i] = edits[static_cast<size_t> (std::max (0, i - 1))];
                edits[i].pitchSemitones = variant == 2 ? -12 : 0;
            }
            break;
        case 14: // Night shift (down octave reverses)
            for (int i = 0; i < count; ++i)
            {
                edits[i].reverse = true;
                edits[i].pitchSemitones = -12;
            }
            break;
        case 15: // Half time bounce
            for (int i = 0; i < count; ++i)
                edits[i].repeat = (i % 2 == 0) ? 1 : 2;
            break;
        case 16: // Double up
            for (int i = 0; i < count; ++i)
            {
                edits[i].sliceIndex = (i / 2) % count;
                edits[i].repeat = 2;
            }
            break;
        case 17: // Drift apart
            for (int i = 0; i < count; ++i)
            {
                edits[i].sliceIndex = (i + variant) % count;
                edits[i].reverse = (i + variant) % 3 == 0;
            }
            break;
        case 18: // Broken loop
            for (int i = 0; i < count; ++i)
                if (i % 4 == 1) edits[i].sliceIndex = kEmptySlice;
            break;
        case 19: // Pickup call
            for (int i = 0; i < count; ++i)
                if (i % 4 == 0 && i > 0)
                {
                    edits[i].sliceIndex = std::min (count - 1, i + 1);
                    edits[i].reverse = true;
                }
            break;
        case 20: // Ghost slices
            for (int i = 0; i < count; ++i)
            {
                if (i % 2 == 1) edits[i].sliceIndex = kEmptySlice;
                else edits[i].muted = variant == 2;
            }
            break;
        case 21: // Wide swings
            for (int i = 0; i < count; ++i)
            {
                edits[i].reverse = (i / std::max (1, count / 4)) % 2 == 1;
                edits[i].repeat = variant == 0 ? 1 : 2;
            }
            break;
        case 22: // Final stretch
            for (int i = count - 2; i < count; ++i)
                if (i >= 0)
                {
                    edits[static_cast<size_t> (i)].repeat = 4;
                    edits[static_cast<size_t> (i)].reverse = true;
                }
            break;
        default:
            break;
    }

    // Variant II/III applies a seeded twist on top of the base pattern.
    if (variant > 0)
    {
        std::mt19937 rng (static_cast<std::uint32_t> (presetIndex * 2654435761u + 17u));
        std::uniform_int_distribution<int> chanceDist (0, 99);

        for (int i = 0; i < count; ++i)
        {
            if (chanceDist (rng) < 12 + variant * 5)
            {
                auto& edit = edits[static_cast<size_t> (i)];
                edit.pitchSemitones = chanceDist (rng) < 50 ? 0 : (chanceDist (rng) < 50 ? 12 : -12);
                edit.reverse = chanceDist (rng) < 50 ? ! edit.reverse : edit.reverse;
            }
        }
    }

    // Keep any accidental out-of-range pitch within the chop model.
    for (auto& edit : edits)
    {
        edit.pitchSemitones = std::clamp (edit.pitchSemitones, kMinPitchSemitones, kMaxPitchSemitones);
        edit.repeat = std::clamp (edit.repeat, 1, kMaxRepeat);
    }

    setPitch (0, edits.empty() ? 0 : edits.front().pitchSemitones);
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
