#include "Core/TimeMap.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <cmath>

namespace vortex::loop
{

namespace
{

bool isSupportedBars (int bars)
{
    return bars == 1 || bars == 2 || bars == 4 || bars == 8 || bars == 16;
}

bool isSupportedGrid (int slicesPerBar)
{
    return slicesPerBar == 1 || slicesPerBar == 2 || slicesPerBar == 4 || slicesPerBar == 8 || slicesPerBar == 16;
}

std::string formatSeconds (double seconds)
{
    return std::to_string (static_cast<int> (std::lround (seconds * 1000.0))) + " ms";
}

} // namespace

int LoopPlan::sliceAt (int64_t loopFrame) const
{
    if (sliceMarkers.size() < 2 || loopFrame < 0 || loopFrame >= loopFrames)
        return -1;

    const auto upper = std::upper_bound (sliceMarkers.begin(), sliceMarkers.end(), loopFrame);
    const auto index = static_cast<int> (std::distance (sliceMarkers.begin(), upper)) - 1;
    return std::clamp (index, 0, static_cast<int> (sliceMarkers.size()) - 2);
}

LoopPlan makeLoopPlan (const AudioClip& source,
                       double sourceBpm,
                       const LoopSettings& settings,
                       const std::vector<double>* onsetTimes)
{
    LoopPlan plan;

    if (source.isEmpty() || source.sampleRate <= 0.0)
    {
        plan.error = "source is empty";
        return plan;
    }

    if (! std::isfinite (sourceBpm) || sourceBpm <= 0.0)
    {
        plan.error = "invalid source tempo";
        return plan;
    }

    if (! std::isfinite (settings.targetBpm) || settings.targetBpm < 20.0 || settings.targetBpm > 300.0)
    {
        plan.error = "target tempo must be between 20 and 300 BPM";
        return plan;
    }

    if (! isSupportedBars (settings.bars))
    {
        plan.error = "loop length must be 1, 2, 4, 8 or 16 bars";
        return plan;
    }

    if (settings.chopLength == ChopLength::Grid && ! isSupportedGrid (settings.slicesPerBar))
    {
        plan.error = "slice grid must be 1, 2, 4, 8 or 16 per bar";
        return plan;
    }

    if (! std::isfinite (settings.transientSensitivity)
        || settings.transientSensitivity < 0.0 || settings.transientSensitivity > 100.0)
    {
        plan.error = "transient sensitivity must be between 0 and 100";
        return plan;
    }

    if (settings.beatsPerBar < 1 || settings.beatsPerBar > 16)
    {
        plan.error = "invalid beats per bar";
        return plan;
    }

    if (settings.transposeSemitones < -24 || settings.transposeSemitones > 24)
    {
        plan.error = "transposition must be between -24 and +24 semitones";
        return plan;
    }

    plan.sourceBpm = sourceBpm;
    plan.targetBpm = settings.targetBpm;
    plan.bars = settings.bars;
    plan.beatsPerBar = settings.beatsPerBar;
    plan.chopLength = settings.chopLength;
    plan.transientSensitivity = settings.transientSensitivity;
    plan.pitchSemitones = settings.transposeSemitones;
    plan.sourceFrames = source.numFrames();
    plan.sourceSeconds = source.durationSeconds();

    plan.loopFrames = tempo::totalSamplesForBars (plan.bars, plan.targetBpm, source.sampleRate, plan.beatsPerBar);
    plan.loopSeconds = static_cast<double> (plan.loopFrames) / source.sampleRate;

    if (plan.loopFrames <= 0)
    {
        plan.error = "loop length rounds to zero samples";
        return plan;
    }

    auto ratio = tempo::stretchRatioForTempos (sourceBpm, settings.targetBpm);
    const auto requestedRatio = ratio;

    ratio = std::clamp (ratio, settings.minTimeRatio, settings.maxTimeRatio);

    if (std::abs (ratio - requestedRatio) > 1.0e-9)
        plan.warnings.push_back ("tempo change of " + std::to_string (requestedRatio) + "x clamped to "
                                 + std::to_string (ratio) + "x to protect audio quality");

    plan.timeRatio = ratio;

    // The stretcher maps input -> output with `output = input * timeRatio`, so the
    // amount of source material required to fill the loop is loopFrames / ratio.
    plan.sourceFramesNeeded = std::max<int64_t> (1, static_cast<int64_t> (std::llround (static_cast<double> (plan.loopFrames) / ratio)));
    plan.tiled = plan.sourceFramesNeeded > plan.sourceFrames;

    if (plan.tiled)
    {
        plan.warnings.push_back ("source is shorter than the requested loop; it will be tiled ("
                                 + formatSeconds (plan.sourceSeconds) + " of material)");

        if (plan.sourceSeconds < 0.25)
            plan.warnings.push_back ("source is very short; tiling may sound repetitive");
    }

    // --- musical start ------------------------------------------------------
    // Begin the loop on the first hit when it sits inside the first beat. A
    // pickup or a loose head otherwise moves the downbeat off the loop point.
    if (settings.quantizeSlices && onsetTimes != nullptr && ! onsetTimes->empty())
    {
        const auto beatSeconds = 60.0 / sourceBpm;
        double firstOnset = 0.0;

        for (const auto t : *onsetTimes)
            if (t > 0.005 && (firstOnset <= 0.0 || t < firstOnset))
                firstOnset = t;

        if (firstOnset > 0.0 && firstOnset <= beatSeconds)
            plan.sourceStartFrame = std::clamp<int64_t> (static_cast<int64_t> (std::llround (firstOnset * source.sampleRate)),
                                                         0, source.numFrames() - 1);
    }

    // --- transients mapped into the loop domain -----------------------------
    std::vector<double> loopOnsets;

    if (onsetTimes != nullptr && ! onsetTimes->empty())
    {
        loopOnsets.reserve (onsetTimes->size());

        const auto startOffsetSeconds = static_cast<double> (plan.sourceStartFrame) / source.sampleRate;

        for (const auto t : *onsetTimes)
        {
            const auto relative = t - startOffsetSeconds;

            if (relative <= 0.0)
                continue;

            const auto loopPos = relative * source.sampleRate / ratio;

            if (loopPos > 0.0 && loopPos < static_cast<double> (plan.loopFrames))
                loopOnsets.push_back (loopPos);
        }

        std::sort (loopOnsets.begin(), loopOnsets.end());

        for (const auto position : loopOnsets)
            plan.loopOnsets.push_back (static_cast<int64_t> (std::llround (position)));
    }

    // --- slice grid ---------------------------------------------------------
    int slicesPerBar = settings.slicesPerBar;
    int sliceCount = 0;
    bool variableSlices = false;

    switch (settings.chopLength)
    {
        case ChopLength::Grid:
            sliceCount = plan.bars * slicesPerBar;
            break;

        case ChopLength::QuarterBar:
            slicesPerBar = std::max (1, plan.beatsPerBar);
            sliceCount = plan.bars * slicesPerBar;
            break;

        case ChopLength::HalfBar:
            slicesPerBar = std::max (1, plan.beatsPerBar / 2);
            sliceCount = plan.bars * slicesPerBar;
            break;

        case ChopLength::Bar:
            slicesPerBar = 1;
            sliceCount = plan.bars;
            break;

        case ChopLength::TwoBars:
            slicesPerBar = 1;
            sliceCount = std::max (1, plan.bars / 2);
            variableSlices = sliceCount != plan.bars * slicesPerBar;
            break;

        case ChopLength::FourBars:
            slicesPerBar = 1;
            sliceCount = std::max (1, plan.bars / 4);
            variableSlices = sliceCount != plan.bars * slicesPerBar;
            break;

        case ChopLength::Transient:
            sliceCount = 0;
            break;
    }

    if (settings.chopLength == ChopLength::Transient)
    {
        plan.sliceMarkers.push_back (0);

        if (! plan.loopOnsets.empty())
        {
            const double beatFrames = source.sampleRate * 60.0 / plan.targetBpm;
            const double sensitivity = std::clamp (settings.transientSensitivity / 100.0, 0.0, 1.0);
            const auto minSpacing = std::max<int64_t> (1, static_cast<int64_t> (std::llround (
                beatFrames * (0.5 - 0.4375 * sensitivity))));
            constexpr size_t maxSlices = 128;

            for (const auto onset : plan.loopOnsets)
            {
                if (plan.sliceMarkers.size() >= maxSlices)
                    break;

                const auto last = plan.sliceMarkers.back();

                if (onset >= last + minSpacing && onset <= plan.loopFrames - minSpacing)
                    plan.sliceMarkers.push_back (onset);
            }
        }

        if (plan.sliceMarkers.size() < 2)
        {
            // No usable transients: fall back to the regular grid.
            slicesPerBar = isSupportedGrid (settings.slicesPerBar) ? settings.slicesPerBar : 4;
            sliceCount = plan.bars * slicesPerBar;
            variableSlices = false;
            plan.sliceMarkers.clear();
            const auto sliceLen = static_cast<double> (plan.loopFrames) / static_cast<double> (sliceCount);

            for (int k = 0; k <= sliceCount; ++k)
                plan.sliceMarkers.push_back (k == sliceCount ? plan.loopFrames
                                                             : static_cast<int64_t> (std::llround (sliceLen * static_cast<double> (k))));
        }
        else
        {
            if (plan.sliceMarkers.back() != plan.loopFrames)
                plan.sliceMarkers.push_back (plan.loopFrames);

            sliceCount = static_cast<int> (plan.sliceMarkers.size()) - 1;
            slicesPerBar = std::max (1, sliceCount / std::max (1, plan.bars));
            variableSlices = true;
        }
    }
    else
    {
        const auto sliceLen = static_cast<double> (plan.loopFrames) / static_cast<double> (sliceCount);

        if (sliceLen < 8.0)
            plan.warnings.push_back ("slice grid is very fine for this sample rate");

        plan.sliceMarkers.reserve (static_cast<size_t> (sliceCount + 1));

        for (int k = 0; k <= sliceCount; ++k)
        {
            const auto marker = k == sliceCount
                                    ? plan.loopFrames
                                    : static_cast<int64_t> (std::llround (sliceLen * static_cast<double> (k)));

            plan.sliceMarkers.push_back (marker);
        }

        // --- transient snapping ---------------------------------------------
        if (settings.quantizeSlices && ! loopOnsets.empty() && sliceCount > 1)
        {
            const auto tolerance = settings.quantizeToleranceMs * 0.001 * source.sampleRate;
            const auto minSpacing = std::max<int64_t> (1, static_cast<int64_t> (0.008 * source.sampleRate));

            for (int k = 1; k < sliceCount; ++k)
            {
                const auto original = plan.sliceMarkers[static_cast<size_t> (k)];

                double nearest = 0.0;
                double nearestDistance = tolerance + 1.0;

                for (const auto position : loopOnsets)
                {
                    const auto distance = std::abs (position - static_cast<double> (original));

                    if (distance < nearestDistance)
                    {
                        nearestDistance = distance;
                        nearest = position;
                    }
                }

                if (nearestDistance > tolerance)
                    continue;

                const auto snapped = static_cast<int64_t> (std::llround (nearest));
                const auto previous = plan.sliceMarkers[static_cast<size_t> (k - 1)] + minSpacing;

                if (snapped >= previous && snapped <= plan.loopFrames - minSpacing)
                {
                    plan.sliceMarkers[static_cast<size_t> (k)] = snapped;
                    ++plan.snappedSliceCount;
                }
            }
        }
    }

    plan.slicesPerBar = slicesPerBar;
    plan.sliceCount = sliceCount;
    plan.variableSlices = variableSlices;
    plan.sourceSliceStarts.reserve (static_cast<size_t> (plan.sliceCount + 1));

    // Monotonic safety: never let rounding or snapping reorder the grid.
    for (int k = 1; k <= plan.sliceCount; ++k)
        plan.sliceMarkers[static_cast<size_t> (k)] = std::max (plan.sliceMarkers[static_cast<size_t> (k)],
                                                               plan.sliceMarkers[static_cast<size_t> (k - 1)]);

    plan.sliceMarkers.back() = plan.loopFrames;

    for (const auto marker : plan.sliceMarkers)
        plan.sourceSliceStarts.push_back (static_cast<int64_t> (std::llround (static_cast<double> (marker) / ratio)));

    plan.valid = true;
    return plan;
}

} // namespace vortex::loop