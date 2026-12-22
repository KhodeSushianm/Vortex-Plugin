#include "Core/Arrangement.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace vortex::arrangement
{

namespace
{

constexpr double kHalfPi = 1.5707963267948966;

struct XorShift32
{
    explicit XorShift32 (std::uint32_t seed)
        : state (seed == 0 ? 0x9E3779B9u : seed)
    {
    }

    std::uint32_t next()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    std::uint32_t state;
};

std::uint32_t seedForStyle (std::uint32_t baseSeed, VariationStyle style)
{
    auto seed = baseSeed ^ (0x9E3779B9u * (static_cast<std::uint32_t> (style) + 1u));
    return seed == 0 ? 1u : seed;
}

int wrapRoot (int root)
{
    auto wrapped = root % 12;

    if (wrapped < 0)
        wrapped += 12;

    return wrapped;
}

bool validateLoopAndPlan (const AudioClip& loop,
                          const loop::LoopPlan& plan,
                          std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (loop.isEmpty() || loop.sampleRate <= 0.0)
        return fail ("cannot vary an empty loop");

    if (! plan.valid || plan.loopFrames <= 0 || plan.sliceCount <= 0)
        return fail ("cannot vary without a valid loop plan");

    if (loop.numFrames() != plan.loopFrames)
        return fail ("loop length does not match the plan");

    if (plan.sliceMarkers.size() != static_cast<size_t> (plan.sliceCount + 1))
        return fail ("loop plan has incomplete slice markers");

    if (plan.sliceMarkers.front() != 0 || plan.sliceMarkers.back() != plan.loopFrames)
        return fail ("slice markers do not span the loop");

    for (size_t i = 1; i < plan.sliceMarkers.size(); ++i)
    {
        if (plan.sliceMarkers[i] <= plan.sliceMarkers[i - 1])
            return fail ("slice markers must be strictly increasing");
    }

    return true;
}

void copySegment (const AudioClip& source,
                  int64_t sourceStart,
                  AudioClip& destination,
                  int64_t destinationStart,
                  int64_t frames)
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

void zeroRange (AudioClip& clip, int64_t start, int64_t frames)
{
    if (frames <= 0)
        return;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        auto* dst = clip.getWrite (ch) + start;
        std::fill_n (dst, frames, 0.0f);
    }
}

/** Equal-power fade to zero on both sides of a splice point. */
void fadeSplice (AudioClip& clip, int64_t position, int64_t fadeFrames)
{
    if (fadeFrames <= 0 || clip.isEmpty())
        return;

    const auto frames = clip.numFrames();

    if (position <= 0 || position >= frames)
        return;

    const auto left = std::min (fadeFrames, position);
    const auto right = std::min (fadeFrames, frames - position);

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        auto* data = clip.getWrite (ch);

        for (int64_t i = 0; i < left; ++i)
        {
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (left);
            data[position - left + i] *= static_cast<float> (std::cos (x * kHalfPi));
        }

        for (int64_t i = 0; i < right; ++i)
        {
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (right);
            data[position + i] *= static_cast<float> (std::sin (x * kHalfPi));
        }
    }
}

void applySplices (AudioClip& clip, const std::vector<int64_t>& splices, int64_t fadeFrames)
{
    if (fadeFrames <= 0)
        return;

    auto points = splices;
    std::sort (points.begin(), points.end());
    points.erase (std::unique (points.begin(), points.end()), points.end());

    for (const auto position : points)
        fadeSplice (clip, position, fadeFrames);

    // The loop wraps from the last sample back to the first, so both outer
    // edges get the same short fade (the renderer already faded its own loop).
    fadeEdges (clip, fadeFrames, fadeFrames);
}

bool allFinite (const AudioClip& clip)
{
    for (const auto& channel : clip.chans)
        for (const auto sample : channel)
            if (! std::isfinite (sample))
                return false;

    return true;
}

struct BuiltVariation
{
    AudioClip audio;
    int focusSlice = -1;
    int repeatCount = 0;
    std::vector<int64_t> splices;
};

int safeRepeatCount (int wanted, int64_t sliceFrames)
{
    auto count = std::max (1, wanted);

    // Never create empty repeat segments on absurdly small grids.
    while (count > 1 && sliceFrames / count <= 0)
        --count;

    return count;
}

void buildDrop (const AudioClip& base,
                const loop::LoopPlan& plan,
                std::uint32_t seed,
                BuiltVariation& built)
{
    XorShift32 rng (seed);

    std::vector<int> candidates;

    for (int bar = 1; bar < plan.bars; bar += 2)
    {
        const auto index = (bar + 1) * plan.slicesPerBar - 1;

        if (index >= 1 && index < plan.sliceCount)
            candidates.push_back (index);
    }

    if (candidates.empty() && plan.sliceCount > 1)
        candidates.push_back (plan.sliceCount - 1);

    if (candidates.empty())
    {
        built.audio = base;
        return;
    }

    const auto chosen = candidates[static_cast<size_t> (rng.next() % candidates.size())];
    built.audio = base;
    built.focusSlice = chosen;

    const auto start = plan.sliceMarkers[static_cast<size_t> (chosen)];
    const auto end = plan.sliceMarkers[static_cast<size_t> (chosen + 1)];
    zeroRange (built.audio, start, end - start);
    built.splices.push_back (start);
    built.splices.push_back (end);
}

void buildStutter (const AudioClip& base,
                   const loop::LoopPlan& plan,
                   std::uint32_t seed,
                   BuiltVariation& built)
{
    XorShift32 rng (seed);

    if (plan.sliceCount < 2)
    {
        built.audio = base;
        return;
    }

    // Never touch the first slice: the loop still starts on the downbeat.
    const auto chosen = 1 + static_cast<int> (rng.next() % static_cast<std::uint32_t> (plan.sliceCount - 1));
    const auto start = plan.sliceMarkers[static_cast<size_t> (chosen)];
    const auto end = plan.sliceMarkers[static_cast<size_t> (chosen + 1)];
    const auto length = end - start;
    const auto repeats = safeRepeatCount (2 + static_cast<int> (rng.next() % 3u), length);

    built.focusSlice = chosen;
    built.repeatCount = repeats;
    built.audio = AudioClip::silent (base.numChannels(), base.numFrames(), base.sampleRate);

    copySegment (base, 0, built.audio, 0, start);

    for (int r = 0; r < repeats; ++r)
    {
        const auto dst = start + (length * r) / repeats;
        const auto dstEnd = start + (length * (r + 1)) / repeats;
        const auto partLength = dstEnd - dst;
        copySegment (base, start, built.audio, dst, partLength);

        if (r > 0)
            built.splices.push_back (dst);
    }

    if (end < base.numFrames())
    {
        copySegment (base, end, built.audio, end, base.numFrames() - end);
        built.splices.push_back (end);
    }
}

void buildRoll (const AudioClip& base,
                const loop::LoopPlan& plan,
                BuiltVariation& built)
{
    const auto chosen = plan.sliceCount - 1;
    const auto start = plan.sliceMarkers[static_cast<size_t> (chosen)];
    const auto end = plan.sliceMarkers[static_cast<size_t> (chosen + 1)];
    const auto length = end - start;
    const auto repeats = safeRepeatCount (4, length);

    built.focusSlice = chosen;
    built.repeatCount = repeats;
    built.audio = AudioClip::silent (base.numChannels(), base.numFrames(), base.sampleRate);
    copySegment (base, 0, built.audio, 0, start);

    for (int r = 0; r < repeats; ++r)
    {
        const auto dst = start + (length * r) / repeats;
        const auto dstEnd = start + (length * (r + 1)) / repeats;
        copySegment (base, start, built.audio, dst, dstEnd - dst);

        if (r > 0)
            built.splices.push_back (dst);
    }

    if (end < base.numFrames())
        copySegment (base, end, built.audio, end, base.numFrames() - end);
}

void buildReverse (const AudioClip& base,
                   const loop::LoopPlan& plan,
                   BuiltVariation& built)
{
    built.audio = reverseFinalBar (base, plan);

    const auto barStartIndex = (plan.bars - 1) * plan.slicesPerBar;

    if (barStartIndex > 0 && barStartIndex < plan.sliceCount)
        built.splices.push_back (plan.sliceMarkers[static_cast<size_t> (barStartIndex)]);
}

void buildHalfTime (const AudioClip& base,
                    const loop::LoopPlan& plan,
                    BuiltVariation& built)
{
    built.audio = AudioClip::silent (base.numChannels(), base.numFrames(), base.sampleRate);

    int bar = 0;

    for (; bar + 1 < plan.bars; bar += 2)
    {
        const auto baseSlice = bar * plan.slicesPerBar;

        for (int j = 0; j < plan.slicesPerBar; ++j)
        {
            const auto sourceIndex = baseSlice + j;
            const auto sourceStart = plan.sliceMarkers[static_cast<size_t> (sourceIndex)];
            const auto sourceLength = plan.sliceMarkers[static_cast<size_t> (sourceIndex + 1)] - sourceStart;

            for (int copy = 0; copy < 2; ++copy)
            {
                const auto slotIndex = baseSlice + j * 2 + copy;
                const auto dstStart = plan.sliceMarkers[static_cast<size_t> (slotIndex)];
                const auto dstEnd = plan.sliceMarkers[static_cast<size_t> (slotIndex + 1)];
                const auto dstLength = dstEnd - dstStart;
                const auto length = std::min (sourceLength, dstLength);
                copySegment (base, sourceStart, built.audio, dstStart, length);

                // Snapped markers can make the source and destination slot
                // lengths differ slightly; fade the resulting cut as well.
                if ((length != sourceLength || length != dstLength) && length > 0 && dstStart + length < base.numFrames())
                    built.splices.push_back (dstStart + length);
            }
        }
    }

    // Odd bar counts (only 1 is supported): repeat every slice twice in place.
    if (bar < plan.bars)
    {
        const auto firstSlice = bar * plan.slicesPerBar;

        for (int j = 0; j < plan.slicesPerBar; ++j)
        {
            const auto index = firstSlice + j;
            const auto start = plan.sliceMarkers[static_cast<size_t> (index)];
            const auto end = plan.sliceMarkers[static_cast<size_t> (index + 1)];
            const auto length = end - start;

            for (int r = 0; r < 2; ++r)
            {
                const auto dst = start + (length * r) / 2;
                const auto dstEnd = start + (length * (r + 1)) / 2;
                copySegment (base, start, built.audio, dst, dstEnd - dst);
            }
        }
    }

    // Every slot boundary of the rearranged loop is a join between copied
    // regions, so all of them receive the short splice fade.
    for (int k = 1; k < plan.sliceCount; ++k)
        built.splices.push_back (plan.sliceMarkers[static_cast<size_t> (k)]);
}

} // namespace

const char* variationStyleName (VariationStyle style)
{
    switch (style)
    {
        case VariationStyle::Straight: return "Straight";
        case VariationStyle::Drop:     return "Drop";
        case VariationStyle::Stutter:  return "Stutter";
        case VariationStyle::Roll:     return "Roll";
        case VariationStyle::Reverse:  return "Reverse";
        case VariationStyle::HalfTime: return "Half Time";
    }

    return "Unknown";
}

const char* variationStyleKey (VariationStyle style)
{
    switch (style)
    {
        case VariationStyle::Straight: return "straight";
        case VariationStyle::Drop:     return "drop";
        case VariationStyle::Stutter:  return "stutter";
        case VariationStyle::Roll:     return "roll";
        case VariationStyle::Reverse:  return "reverse";
        case VariationStyle::HalfTime: return "halftime";
    }

    return "variation";
}

std::vector<VariationStyle> allVariationStyles()
{
    return { VariationStyle::Straight,
             VariationStyle::Drop,
             VariationStyle::Stutter,
             VariationStyle::Roll,
             VariationStyle::Reverse,
             VariationStyle::HalfTime };
}

int intervalSemitones (MusicalInterval interval)
{
    switch (interval)
    {
        case MusicalInterval::Unison:       return 0;
        case MusicalInterval::MinorSecond:  return 1;
        case MusicalInterval::MajorSecond:  return 2;
        case MusicalInterval::MinorThird:   return 3;
        case MusicalInterval::MajorThird:   return 4;
        case MusicalInterval::PerfectFourth: return 5;
        case MusicalInterval::Tritone:      return 6;
        case MusicalInterval::PerfectFifth: return 7;
        case MusicalInterval::MinorSixth:   return 8;
        case MusicalInterval::MajorSixth:   return 9;
        case MusicalInterval::MinorSeventh: return 10;
        case MusicalInterval::MajorSeventh: return 11;
        case MusicalInterval::Octave:       return 12;
    }

    return 0;
}

int keyAwareSemitones (const analysis::KeyResult& key,
                       int scaleDegreeOffset,
                       std::vector<std::string>* warnings)
{
    if (! key.valid || key.confidence < kMinKeyConfidence)
    {
        if (warnings != nullptr)
            warnings->push_back ("Key confidence is low; transposition falls back to chromatic semitones");

        // Chromatic fallback: treat each scale degree as one semitone.
        return scaleDegreeOffset;
    }

    static constexpr int majorSteps[7] { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int minorSteps[7] { 0, 2, 3, 5, 7, 8, 10 };
    const auto* steps = key.minor ? minorSteps : majorSteps;

    auto octave = scaleDegreeOffset / 7;
    auto degree = scaleDegreeOffset % 7;

    if (degree < 0)
    {
        degree += 7;
        --octave;
    }

    return octave * 12 + steps[degree];
}

int transposedKeyRoot (int sourceRoot, int semitones)
{
    if (sourceRoot < 0 || sourceRoot > 11)
        return -1;

    return wrapRoot (sourceRoot + semitones);
}

int transposedRootMidiNote (int sourceRoot, int semitones)
{
    if (sourceRoot < 0 || sourceRoot > 11)
        return -1;

    return std::clamp (analysis::rootNoteToMidi (sourceRoot) + semitones, 0, 127);
}

void applyKeyContext (loop::LoopPlan& plan,
                      const analysis::KeyResult& key,
                      std::vector<std::string>* warnings)
{
    plan.targetKeyRoot = key.valid ? transposedKeyRoot (key.root, plan.pitchSemitones) : -1;

    if (plan.pitchSemitones != 0 && (! key.valid || key.confidence < kMinKeyConfidence))
    {
        if (warnings != nullptr)
            warnings->push_back ("Low key confidence: transposition of "
                                 + std::to_string (plan.pitchSemitones)
                                 + " semitones uses chromatic intervals");
    }
}

AudioClip reverseFinalBar (const AudioClip& loop, const loop::LoopPlan& plan)
{
    if (loop.isEmpty() || ! plan.valid || plan.sliceCount <= 0
        || plan.sliceMarkers.size() != static_cast<size_t> (plan.sliceCount + 1))
        return {};

    auto out = loop;
    const auto barStartIndex = (plan.bars - 1) * plan.slicesPerBar;

    if (barStartIndex < 0 || barStartIndex >= plan.sliceCount)
        return out;

    const auto start = std::clamp<int64_t> (plan.sliceMarkers[static_cast<size_t> (barStartIndex)], 0, loop.numFrames());
    const auto frames = loop.numFrames();

    for (int ch = 0; ch < out.numChannels(); ++ch)
    {
        auto* data = out.getWrite (ch);
        std::reverse (data + start, data + frames);
    }

    return out;
}

bool generateVariations (const AudioClip& loop,
                         const loop::LoopPlan& plan,
                         const analysis::KeyResult& key,
                         const VariationRequest& request,
                         std::vector<LoopVariation>& output,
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

    output.clear();

    if (cancelled())
        return fail ("cancelled");

    if (! validateLoopAndPlan (loop, plan, error))
        return false;

    if (! std::isfinite (request.spliceFadeMs) || request.spliceFadeMs < 0.0 || request.spliceFadeMs > 100.0)
        return fail ("splice fade must be between 0 and 100 ms");

    if (! std::isfinite (request.targetPeak) || request.targetPeak <= 0.0f || request.targetPeak > 1.0f)
        return fail ("target peak must be in (0, 1]");

    auto styles = request.styles.empty() ? allVariationStyles() : request.styles;

    if (styles.empty())
        return fail ("no variation styles requested");

    const auto fadeFrames = static_cast<int64_t> (std::llround (request.spliceFadeMs * 0.001 * loop.sampleRate));

    // Every non-straight style rearranges the same DC-free copy of the loop,
    // so clean it once instead of copying and DC-correcting it per style.
    AudioClip base;

    if (std::any_of (styles.begin(), styles.end(),
                     [] (VariationStyle style) { return style != VariationStyle::Straight; }))
    {
        base = loop;

        if (request.removeDc)
            removeDcOffset (base);
    }

    output.reserve (styles.size());

    for (const auto style : styles)
    {
        if (cancelled())
            return fail ("cancelled");

        LoopVariation variation;
        variation.spec.style = style;
        variation.spec.seed = seedForStyle (request.baseSeed, style);
        variation.spec.transposeSemitones = plan.pitchSemitones;
        variation.name = variationStyleName (style);

        if (key.valid && key.root >= 0 && key.root <= 11)
            variation.acidRootNote = transposedRootMidiNote (key.root, plan.pitchSemitones);
        else if (plan.targetKeyRoot >= 0 && plan.targetKeyRoot <= 11)
            variation.acidRootNote = analysis::rootNoteToMidi (plan.targetKeyRoot);

        if (style == VariationStyle::Straight)
        {
            variation.audio = loop;
            output.push_back (std::move (variation));
            continue;
        }

        BuiltVariation built;

        switch (style)
        {
            case VariationStyle::Straight:
                built.audio = base;
                break;
            case VariationStyle::Drop:
                buildDrop (base, plan, variation.spec.seed, built);
                break;
            case VariationStyle::Stutter:
                buildStutter (base, plan, variation.spec.seed, built);
                break;
            case VariationStyle::Roll:
                buildRoll (base, plan, built);
                break;
            case VariationStyle::Reverse:
                buildReverse (base, plan, built);
                break;
            case VariationStyle::HalfTime:
                buildHalfTime (base, plan, built);
                break;
        }

        if (built.audio.numFrames() != loop.numFrames() || built.audio.numChannels() != loop.numChannels())
            return fail (std::string ("variation ") + variationStyleName (style) + " changed the loop shape");

        applySplices (built.audio, built.splices, fadeFrames);

        if (request.normalize)
            matchLoudness (built.audio, request.targetRms, request.targetPeak);

        if (! allFinite (built.audio))
            return fail (std::string ("variation ") + variationStyleName (style) + " produced invalid samples");

        variation.focusSlice = built.focusSlice;
        variation.repeatCount = built.repeatCount;
        variation.audio = std::move (built.audio);
        output.push_back (std::move (variation));
    }

    if (cancelled())
        return fail ("cancelled");

    return true;
}

void applySpliceFades (AudioClip& clip, const std::vector<int64_t>& splices, int64_t fadeFrames)
{
    applySplices (clip, splices, fadeFrames);
}

std::vector<LoopVariation> generateVariations (const AudioClip& loop,
                                               const loop::LoopPlan& plan,
                                               const analysis::KeyResult& key,
                                               const VariationRequest& request)
{
    std::vector<LoopVariation> output;
    generateVariations (loop, plan, key, request, output, nullptr);
    return output;
}

} // namespace vortex::arrangement
