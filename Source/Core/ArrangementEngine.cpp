#include "Core/ArrangementEngine.h"
#include "Core/Arrangement.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace vortex::arrangement
{
namespace
{
struct XorShift32
{
    explicit XorShift32 (std::uint32_t value)
        : state (value == 0 ? 0x9E3779B9u : value)
    {
    }

    std::uint32_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    double unit() noexcept
    {
        return static_cast<double> (next()) / static_cast<double> (std::numeric_limits<std::uint32_t>::max());
    }

    std::uint32_t state;
};

std::uint32_t seedFor (std::uint32_t seed, ArrangementKind kind)
{
    const auto value = seed ^ (0x9E3779B9u * (static_cast<std::uint32_t> (kind) + 1u));
    return value == 0 ? 1u : value;
}

bool cancelled (const std::atomic<bool>* flag)
{
    return flag != nullptr && flag->load();
}

/**
    Catmull-Rom read. Straight linear interpolation adds aliasing and grit as
    soon as a destination slot is even a few frames longer than its source;
    a four-point cubic kernel keeps the tone clean at the tiny ratios used here.
*/
float readCubic (const std::vector<float>& data, int64_t frames, double position)
{
    const auto base = static_cast<int64_t> (std::floor (position));
    const auto fraction = static_cast<float> (position - static_cast<double> (base));

    auto at = [&data, frames] (int64_t index) -> float
    {
        return data[static_cast<size_t> (std::clamp<int64_t> (index, 0, frames - 1))];
    };

    const auto y0 = at (base - 1);
    const auto y1 = at (base);
    const auto y2 = at (base + 1);
    const auto y3 = at (base + 2);
    const auto a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
    const auto b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const auto c = -0.5f * y0 + 0.5f * y2;

    return ((a * fraction + b) * fraction + c) * fraction + y1;
}

bool validate (const loop::LoopPlan& plan, const ArrangementRequest& request, std::string* error)
{
    auto fail = [error] (const char* message)
    {
        if (error != nullptr)
            *error = message;
        return false;
    };

    if (! plan.valid || plan.bars <= 0 || plan.slicesPerBar <= 0)
        return fail ("intelligent arrangement requires a valid, complete loop plan");

    if (plan.bars > std::numeric_limits<int>::max() / plan.slicesPerBar)
        return fail ("loop plan slice count is outside the supported range");

    if (plan.sliceCount != plan.bars * plan.slicesPerBar)
        return fail ("intelligent arrangement requires a valid, complete loop plan");

    if (request.bars < 1 || request.bars > 64)
        return fail ("arrangement bars must be between 1 and 64");

    if (! std::isfinite (request.creativity) || request.creativity < 0.0f || request.creativity > 1.0f)
        return fail ("creativity must be in [0, 1]");

    if (! std::isfinite (request.fidelity) || request.fidelity < 0.0f || request.fidelity > 1.0f)
        return fail ("fidelity must be in [0, 1]");

    return true;
}

std::vector<double> makeSliceEnergies (const loop::LoopPlan& plan,
                                       const std::vector<analysis::SliceFeatures>& features)
{
    std::vector<double> energies (static_cast<size_t> (plan.sliceCount), 0.5);

    if (features.empty())
        return energies;

    std::vector<double> raw (energies.size(), 0.0);
    double minimum = std::numeric_limits<double>::max();
    double maximum = 0.0;

    for (int slice = 0; slice < plan.sliceCount; ++slice)
    {
        const auto featureIndex = std::min (features.size() - 1,
            (static_cast<size_t> (slice) * features.size()) / static_cast<size_t> (plan.sliceCount));
        const auto& feature = features[featureIndex];

        if (! feature.valid || ! std::isfinite (feature.rmsDb))
        {
            raw[static_cast<size_t> (slice)] = 0.0;
            continue;
        }

        const auto rms = std::pow (10.0, std::clamp (feature.rmsDb, -200.0, 12.0) / 20.0);
        const auto transient = std::isfinite (feature.transientStrength)
                                  ? std::clamp (static_cast<double> (feature.transientStrength), 0.0, 1.0)
                                  : 0.0;
        raw[static_cast<size_t> (slice)] = rms;
        minimum = std::min (minimum, rms);
        maximum = std::max (maximum, rms);
        energies[static_cast<size_t> (slice)] = transient;
    }

    const auto range = maximum - minimum;

    for (size_t i = 0; i < energies.size(); ++i)
    {
        const auto normalizedRms = range > 1.0e-12 ? (raw[i] - minimum) / range : 0.5;
        energies[i] = std::clamp (0.8 * normalizedRms + 0.2 * energies[i], 0.0, 1.0);
    }

    return energies;
}

std::vector<double> makeBarEnergies (const loop::LoopPlan& plan, const std::vector<double>& sliceEnergies)
{
    std::vector<double> result (static_cast<size_t> (plan.bars), 0.0);

    for (int bar = 0; bar < plan.bars; ++bar)
        for (int slice = 0; slice < plan.slicesPerBar; ++slice)
            result[static_cast<size_t> (bar)] += sliceEnergies[static_cast<size_t> (bar * plan.slicesPerBar + slice)];

    for (auto& value : result)
        value /= static_cast<double> (plan.slicesPerBar);

    return result;
}

void appendEvent (IntelligentArrangement& arrangement, int sourceSlice, int bar, int slot, bool rest = false)
{
    arrangement.events.push_back ({ rest ? -1 : sourceSlice, bar, slot, rest });
}

void finishMetrics (IntelligentArrangement& arrangement, const loop::LoopPlan& plan)
{
    if (arrangement.events.empty())
    {
        arrangement.fidelityScore = 1.0;
        arrangement.structuralChange = 0.0;
        return;
    }

    int changed = 0;

    for (const auto& event : arrangement.events)
    {
        const auto expected = (event.destinationBar % plan.bars) * plan.slicesPerBar + event.destinationSlice;
        if (event.rest || event.sourceSlice != expected)
            ++changed;
    }

    arrangement.structuralChange = static_cast<double> (changed) / arrangement.events.size();
    arrangement.fidelityScore = 1.0 - arrangement.structuralChange;
}

IntelligentArrangement makeFaithful (const loop::LoopPlan& plan, int bars, std::uint32_t seed)
{
    IntelligentArrangement result;
    result.kind = ArrangementKind::FaithfulFlow;
    result.name = arrangementName (result.kind);
    result.seed = seedFor (seed, result.kind);
    result.bars = bars;
    result.events.reserve (static_cast<size_t> (bars * plan.slicesPerBar));

    for (int bar = 0; bar < bars; ++bar)
        for (int slot = 0; slot < plan.slicesPerBar; ++slot)
            appendEvent (result, (bar % plan.bars) * plan.slicesPerBar + slot, bar, slot);

    finishMetrics (result, plan);
    return result;
}

IntelligentArrangement makeEnergyArc (const loop::LoopPlan& plan,
                                      const std::vector<double>& barEnergies,
                                      const ArrangementRequest& request)
{
    IntelligentArrangement result;
    result.kind = ArrangementKind::EnergyArc;
    result.name = arrangementName (result.kind);
    result.seed = seedFor (request.seed, result.kind);
    result.bars = request.bars;
    result.events.reserve (static_cast<size_t> (request.bars * plan.slicesPerBar));
    XorShift32 rng (result.seed);

    for (int bar = 0; bar < request.bars; ++bar)
    {
        const auto baseBar = bar % plan.bars;
        const auto phrasePosition = bar % 4;
        const auto arcTarget = 0.18 + 0.78 * (static_cast<double> (phrasePosition) / 3.0);
        const auto target = 0.5 + (arcTarget - 0.5) * (0.35 + 0.65 * request.creativity);
        auto bestBar = baseBar;
        auto bestScore = std::numeric_limits<double>::max();

        for (int candidate = 0; candidate < plan.bars; ++candidate)
        {
            const auto energyCost = std::abs (barEnergies[static_cast<size_t> (candidate)] - target);
            const auto distance = static_cast<double> (std::abs (candidate - baseBar))
                                  / static_cast<double> (std::max (1, plan.bars - 1));
            const auto score = (1.0 - request.fidelity) * energyCost
                               + request.fidelity * 0.28 * distance
                               + request.creativity * rng.unit() * 0.025;

            if (score < bestScore)
            {
                bestScore = score;
                bestBar = candidate;
            }
        }

        for (int slot = 0; slot < plan.slicesPerBar; ++slot)
            appendEvent (result, bestBar * plan.slicesPerBar + slot, bar, slot);
    }

    finishMetrics (result, plan);
    return result;
}

IntelligentArrangement makeBrokenGroove (const loop::LoopPlan& plan, const ArrangementRequest& request)
{
    IntelligentArrangement result;
    result.kind = ArrangementKind::BrokenGroove;
    result.name = arrangementName (result.kind);
    result.seed = seedFor (request.seed, result.kind);
    result.bars = request.bars;
    result.events.reserve (static_cast<size_t> (request.bars * plan.slicesPerBar));
    XorShift32 rng (result.seed);
    const auto swapProbability = static_cast<double> (request.creativity) * (1.0 - request.fidelity);

    for (int bar = 0; bar < request.bars; ++bar)
    {
        const auto sourceBar = (bar % plan.bars) * plan.slicesPerBar;
        std::vector<int> order (static_cast<size_t> (plan.slicesPerBar));

        for (int slot = 0; slot < plan.slicesPerBar; ++slot)
            order[static_cast<size_t> (slot)] = slot;

        for (int slot = 1; slot + 2 < plan.slicesPerBar; slot += 2)
            if (rng.unit() < swapProbability)
                std::swap (order[static_cast<size_t> (slot)], order[static_cast<size_t> (slot + 2)]);

        for (int slot = 0; slot < plan.slicesPerBar; ++slot)
            appendEvent (result, sourceBar + order[static_cast<size_t> (slot)], bar, slot);
    }

    finishMetrics (result, plan);
    return result;
}

IntelligentArrangement makeBreakdownReturn (const loop::LoopPlan& plan,
                                             const std::vector<double>& sliceEnergies,
                                             const ArrangementRequest& request)
{
    IntelligentArrangement result;
    result.kind = ArrangementKind::BreakdownReturn;
    result.name = arrangementName (result.kind);
    result.seed = seedFor (request.seed, result.kind);
    result.bars = request.bars;
    result.events.reserve (static_cast<size_t> (request.bars * plan.slicesPerBar));
    XorShift32 rng (result.seed);
    const auto restProbability = static_cast<double> (request.creativity) * (1.0 - request.fidelity) * 0.85;

    for (int bar = 0; bar < request.bars; ++bar)
    {
        const auto sourceBar = (bar % plan.bars) * plan.slicesPerBar;
        const auto phrasePosition = bar % 4;
        const bool breakdown = phrasePosition == 1 || phrasePosition == 2;

        for (int slot = 0; slot < plan.slicesPerBar; ++slot)
        {
            const auto sourceSlice = sourceBar + slot;
            const auto energy = sliceEnergies[static_cast<size_t> (sourceSlice)];
            const auto probability = restProbability * (1.0 - 0.35 * energy);
            const bool rest = breakdown && slot != 0 && rng.unit() < probability;
            appendEvent (result, sourceSlice, bar, slot, rest);
        }
    }

    finishMetrics (result, plan);
    return result;
}
} // namespace

const char* arrangementName (ArrangementKind kind)
{
    switch (kind)
    {
        case ArrangementKind::FaithfulFlow:    return "Faithful Flow";
        case ArrangementKind::EnergyArc:       return "Energy Arc";
        case ArrangementKind::BrokenGroove:    return "Broken Groove";
        case ArrangementKind::BreakdownReturn: return "Breakdown Return";
    }

    return "Arrangement";
}

bool generateIntelligentArrangements (const loop::LoopPlan& plan,
                                      const std::vector<analysis::SliceFeatures>& features,
                                      const ArrangementRequest& request,
                                      std::vector<IntelligentArrangement>& output,
                                      std::string* error,
                                      const std::atomic<bool>* cancel)
{
    auto fail = [error, &output] (const char* message)
    {
        output.clear();
        if (error != nullptr)
            *error = message;
        return false;
    };

    output.clear();

    if (cancelled (cancel))
        return fail ("cancelled");

    if (! validate (plan, request, error))
        return false;

    const auto sliceEnergies = makeSliceEnergies (plan, features);
    const auto barEnergies = makeBarEnergies (plan, sliceEnergies);

    output.reserve (4);
    output.push_back (makeFaithful (plan, request.bars, request.seed));

    if (cancelled (cancel))
        return fail ("cancelled");

    output.push_back (makeEnergyArc (plan, barEnergies, request));

    if (cancelled (cancel))
        return fail ("cancelled");

    output.push_back (makeBrokenGroove (plan, request));

    if (cancelled (cancel))
        return fail ("cancelled");

    output.push_back (makeBreakdownReturn (plan, sliceEnergies, request));

    if (cancelled (cancel))
        return fail ("cancelled");

    return true;
}


bool renderIntelligentArrangementAudio (const AudioClip& sourceLoop,
                                        const loop::LoopPlan& plan,
                                        const IntelligentArrangement& arrangement,
                                        AudioClip& output,
                                        std::string* error,
                                        const std::atomic<bool>* cancel)
{
    auto fail = [error, &output] (const char* message)
    {
        output = {};
        if (error != nullptr) *error = message;
        return false;
    };
    output = {};
    if (cancelled (cancel)) return fail ("cancelled");
    if (sourceLoop.isEmpty() || ! plan.valid || plan.bars <= 0 || plan.slicesPerBar <= 0
        || plan.bars > std::numeric_limits<int>::max() / plan.slicesPerBar
        || plan.sliceCount != plan.bars * plan.slicesPerBar || plan.loopFrames <= 0
        || sourceLoop.numFrames() < plan.loopFrames
        || plan.sliceMarkers.size() != static_cast<size_t> (plan.sliceCount + 1))
        return fail ("arrangement audio requires a complete rendered loop and slice map");
    if (arrangement.bars < 1 || arrangement.bars > 64
        || arrangement.bars > std::numeric_limits<int>::max() / plan.slicesPerBar
        || arrangement.events.size() != static_cast<size_t> (arrangement.bars * plan.slicesPerBar))
        return fail ("arrangement event grid is incomplete or outside the supported range");
    for (int slice = 0; slice < plan.sliceCount; ++slice)
        if (plan.sliceMarkers[static_cast<size_t> (slice)] < 0
            || plan.sliceMarkers[static_cast<size_t> (slice + 1)] <= plan.sliceMarkers[static_cast<size_t> (slice)]
            || plan.sliceMarkers[static_cast<size_t> (slice + 1)] > plan.loopFrames)
            return fail ("arrangement source slice markers are invalid");
    const auto outputFrames = static_cast<int64_t> (
        (static_cast<long double> (plan.loopFrames) * arrangement.bars) / plan.bars);
    if (outputFrames <= 0) return fail ("arrangement output length is invalid");
    output = AudioClip::silent (sourceLoop.numChannels(), outputFrames, sourceLoop.sampleRate);
    const auto slicesPerBar = plan.slicesPerBar;
    std::vector<int64_t> eventStarts;
    eventStarts.reserve (arrangement.events.size());
    // A map with no structural change rebuilds the loop itself, so it must stay
    // sample-exact: no fades and no re-levelling.
    const bool structuralIdentity = arrangement.structuralChange <= 1.0e-9;
    bool previousWasIdentity = true;

    for (size_t eventIndex = 0; eventIndex < arrangement.events.size(); ++eventIndex)
    {
        if ((eventIndex & 15u) == 0u && cancelled (cancel)) return fail ("cancelled");
        const auto& event = arrangement.events[eventIndex];
        const auto expectedBar = static_cast<int> (eventIndex / static_cast<size_t> (slicesPerBar));
        const auto expectedSlot = static_cast<int> (eventIndex % static_cast<size_t> (slicesPerBar));
        if (event.destinationBar != expectedBar || event.destinationSlice != expectedSlot
            || event.rest != (event.sourceSlice < 0)
            || (event.rest && event.sourceSlice != -1)
            || (! event.rest && event.sourceSlice >= plan.sliceCount))
            return fail ("arrangement contains an invalid event reference");
        if (event.rest) continue;
        const auto barStart = static_cast<int64_t> ((static_cast<long double> (event.destinationBar) * plan.loopFrames) / plan.bars);
        const auto nextBarStart = static_cast<int64_t> ((static_cast<long double> (event.destinationBar + 1) * plan.loopFrames) / plan.bars);
        const auto destinationBarFrames = nextBarStart - barStart;
        const auto sourceBar = (event.destinationBar % plan.bars) * slicesPerBar;
        const auto sourceBarStart = plan.sliceMarkers[static_cast<size_t> (sourceBar)];
        const auto sourceBarFrames = plan.sliceMarkers[static_cast<size_t> (sourceBar + slicesPerBar)] - sourceBarStart;
        const auto slotStart = plan.sliceMarkers[static_cast<size_t> (sourceBar + event.destinationSlice)] - sourceBarStart;
        const auto slotEnd = plan.sliceMarkers[static_cast<size_t> (sourceBar + event.destinationSlice + 1)] - sourceBarStart;
        const auto destinationStart = barStart + static_cast<int64_t> ((static_cast<long double> (slotStart) * destinationBarFrames) / sourceBarFrames);
        const auto destinationEnd = barStart + static_cast<int64_t> ((static_cast<long double> (slotEnd) * destinationBarFrames) / sourceBarFrames);
        const auto sourceStart = plan.sliceMarkers[static_cast<size_t> (event.sourceSlice)];
        const auto sourceLength = plan.sliceMarkers[static_cast<size_t> (event.sourceSlice + 1)] - sourceStart;
        const auto destinationLength = destinationEnd - destinationStart;
        if (sourceLength <= 0 || destinationLength <= 0 || destinationStart < 0 || destinationEnd > outputFrames)
            return fail ("arrangement contains an invalid slice duration");

        // An event that keeps the source slot in place and at its own length is
        // a straight copy. Faithful Flow is made of those only, so it stays
        // sample-exact and is not softened by fades or re-levelled.
        const auto expectedSlice = sourceBar + event.destinationSlice;
        const bool identity = event.sourceSlice == expectedSlice
                              && sourceLength == destinationLength
                              && destinationStart == sourceStart;

        // Only a join that actually moves audio needs the anti-click fade.
        if (destinationStart > 0 && ! (identity && previousWasIdentity))
            eventStarts.push_back (destinationStart);

        previousWasIdentity = identity;

        for (int channel = 0; channel < output.numChannels(); ++channel)
        {
            const auto& input = sourceLoop.chans[static_cast<size_t> (channel)];
            auto& target = output.chans[static_cast<size_t> (channel)];
            const auto slice = std::vector<float> (input.begin() + sourceStart,
                                                  input.begin() + sourceStart + sourceLength);

            for (int64_t frame = 0; frame < destinationLength; ++frame)
            {
                const auto position = (static_cast<double> (frame) + 0.5) * static_cast<double> (sourceLength)
                                    / static_cast<double> (destinationLength) - 0.5;
                const auto clamped = std::clamp (position, 0.0, static_cast<double> (sourceLength - 1));
                target[static_cast<size_t> (destinationStart + frame)]
                    = readCubic (slice, sourceLength, clamped);
            }
        }
    }

    // Every event boundary is a join between two slices, so each one gets the
    // same short equal-power fade the other renderers use. Without it the
    // rearranged loop clicks at every slot.
    if (! structuralIdentity)
    {
        if (! eventStarts.empty())
        {
            const auto fadeFrames = std::max<int64_t> (1, static_cast<int64_t> (0.002 * output.sampleRate));
            arrangement::applySpliceFades (output, eventStarts, fadeFrames);
        }

        matchLoudness (output);
    }

    return true;
}

} // namespace vortex::arrangement
