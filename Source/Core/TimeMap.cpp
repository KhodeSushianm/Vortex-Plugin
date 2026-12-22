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
    return slicesPerBar == 2 || slicesPerBar == 4 || slicesPerBar == 8 || slicesPerBar == 16;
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

    if (! isSupportedGrid (settings.slicesPerBar))
    {
        plan.error = "slice grid must be 2, 4, 8 or 16 per bar";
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
    plan.slicesPerBar = settings.slicesPerBar;
    plan.sliceCount = settings.bars * settings.slicesPerBar;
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

    // --- slice grid ---------------------------------------------------------
    const auto sliceLen = static_cast<double> (plan.loopFrames) / static_cast<double> (plan.sliceCount);

    if (sliceLen < 8.0)
        plan.warnings.push_back ("slice grid is very fine for this sample rate");

    plan.sliceMarkers.reserve (static_cast<size_t> (plan.sliceCount + 1));
    plan.sourceSliceStarts.reserve (static_cast<size_t> (plan.sliceCount + 1));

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

    for (int k = 0; k <= plan.sliceCount; ++k)
    {
        const auto marker = k == plan.sliceCount
                                ? plan.loopFrames
                                : static_cast<int64_t> (std::llround (sliceLen * static_cast<double> (k)));

        plan.sliceMarkers.push_back (marker);
    }

    // --- transient snapping -------------------------------------------------
    if (settings.quantizeSlices && onsetTimes != nullptr && ! onsetTimes->empty() && plan.sliceCount > 1)
    {
        const auto tolerance = settings.quantizeToleranceMs * 0.001 * source.sampleRate;
        const auto minSpacing = std::max<int64_t> (1, static_cast<int64_t> (0.008 * source.sampleRate));

        // Onsets live in the source domain; map them into the loop domain once.
        std::vector<double> loopOnsets;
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

        for (int k = 1; k < plan.sliceCount; ++k)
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