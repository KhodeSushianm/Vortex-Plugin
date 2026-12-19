#include "Core/Analysis/TempoEstimator.h"

#include <algorithm>
#include <cmath>

namespace vortex::analysis
{

namespace
{

double median (std::vector<double> values)
{
    if (values.empty())
        return 0.0;

    const auto mid = values.size() / 2;
    std::nth_element (values.begin(), values.begin() + static_cast<std::ptrdiff_t> (mid), values.end());

    double m = values[mid];

    if ((values.size() % 2) == 0 && mid > 0)
        m = 0.5 * (m + *std::max_element (values.begin(), values.begin() + static_cast<std::ptrdiff_t> (mid)));

    return m;
}

// Folds a raw period into the configured tempo range by doubling/halving.
double foldPeriodSeconds (double period, double minBpm, double maxBpm)
{
    if (period <= 0.0)
        return 0.0;

    while (60.0 / period > maxBpm)
        period *= 2.0;

    while (60.0 / period < minBpm)
        period *= 0.5;

    return period;
}

} // namespace

double estimateBpmFromOnsets (const std::vector<double>& onsetTimes, double minBpm, double maxBpm)
{
    if (onsetTimes.size() < 4)
        return 0.0;

    std::vector<double> intervals;
    intervals.reserve (onsetTimes.size() - 1);

    for (size_t i = 1; i < onsetTimes.size(); ++i)
    {
        const auto delta = onsetTimes[i] - onsetTimes[i - 1];

        if (delta > 0.05)
            intervals.push_back (delta);
    }

    if (intervals.empty())
        return 0.0;

    const auto period = foldPeriodSeconds (median (intervals), minBpm, maxBpm);
    const auto bpm = 60.0 / period;

    return (bpm >= minBpm * 0.999 && bpm <= maxBpm * 1.001) ? bpm : 0.0;
}

TempoResult estimateTempo (const OnsetResult& onsets, const TempoSettings& settings)
{
    TempoResult result;

    const auto& envelope = onsets.envelope;
    const auto hop = onsets.hopSeconds;

    if (! onsets.valid || envelope.size() < 8 || hop <= 0.0)
        return result;

    const auto minBpm = std::max (20.0, std::min (settings.minBpm, settings.maxBpm));
    const auto maxBpm = std::max (minBpm + 1.0, std::max (settings.minBpm, settings.maxBpm));

    const auto lagMin = std::max (1, static_cast<int> (std::floor (60.0 / (maxBpm * hop))));
    const auto lagMax = std::min (static_cast<int> (envelope.size()) - 2,
                                  static_cast<int> (std::ceil (60.0 / (minBpm * hop))));

    if (lagMax <= lagMin)
        return result;

    const auto count = static_cast<int> (envelope.size());

    // Remove the envelope mean: the autocorrelation should describe periodicity,
    // not the overall onset density.
    std::vector<double> centred (static_cast<size_t> (count), 0.0);
    double mean = 0.0;

    for (const auto value : envelope)
        mean += value;

    mean /= static_cast<double> (count);

    for (int i = 0; i < count; ++i)
        centred[static_cast<size_t> (i)] = static_cast<double> (envelope[static_cast<size_t> (i)]) - mean;

    const auto autocorr = [&] (int lag)
    {
        double sum = 0.0;
        const auto pairs = count - lag;

        for (int i = 0; i < pairs; ++i)
            sum += centred[static_cast<size_t> (i)] * centred[static_cast<size_t> (i + lag)];

        return pairs > 0 ? sum / static_cast<double> (pairs) : 0.0;
    };

    const auto priorWeight = [&] (double bpm)
    {
        const auto octaves = std::log2 (bpm / std::max (1.0, settings.priorBpm)) / std::max (0.05, settings.priorWidthOctaves);
        return std::exp (-0.5 * octaves * octaves);
    };

    const auto zeroLag = autocorr (0);

    if (zeroLag <= 0.0)
        return result;

    // Raw autocorrelation decides which periodicities exist; the prior only
    // nudges near-equal candidates. Picking the *shortest* strong lag first is
    // what stops a 174 BPM loop being reported as 87 BPM (both lags light up).
    std::vector<double> rawScores (static_cast<size_t> (lagMax + 1), 0.0);
    double bestRaw = 0.0;

    for (int lag = lagMin; lag <= lagMax; ++lag)
    {
        const auto value = std::max (0.0, autocorr (lag));
        rawScores[static_cast<size_t> (lag)] = value;
        bestRaw = std::max (bestRaw, value);
    }

    if (bestRaw <= 0.0)
        return result;

    constexpr double kAcceptRatio = 0.94;   // within 6% of the strongest lag
    double bestScore = -1.0e30;
    int bestLag = 0;

    for (int lag = lagMin; lag <= lagMax; ++lag)
    {
        const auto value = rawScores[static_cast<size_t> (lag)];

        if (value < bestRaw * kAcceptRatio)
            continue;

        const auto bpm = 60.0 / (static_cast<double> (lag) * hop);
        const auto score = value * (0.85 + 0.15 * priorWeight (bpm));

        // Strictly greater keeps the shortest acceptable lag on ties.
        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }

    if (bestLag == 0)
        return result;

    // Parabolic interpolation around the winning lag for sub-frame accuracy.
    double refinedLag = static_cast<double> (bestLag);

    if (bestLag > lagMin && bestLag < lagMax)
    {
        const auto y0 = autocorr (bestLag - 1);
        const auto y1 = autocorr (bestLag);
        const auto y2 = autocorr (bestLag + 1);
        const auto denom = y0 - 2.0 * y1 + y2;

        if (std::abs (denom) > 1.0e-12)
        {
            const auto delta = 0.5 * (y0 - y2) / denom;

            if (std::abs (delta) < 1.0)
                refinedLag += delta;
        }
    }

    // Fractional autocorrelation, used to compare a lag with its octave.
    const auto autocorrAt = [&] (double lag)
    {
        const auto lower = static_cast<int> (std::floor (lag));
        const auto upper = lower + 1;

        if (lower < 1 || upper >= count)
            return 0.0;

        const auto weight = lag - static_cast<double> (lower);
        return autocorr (lower) * (1.0 - weight) + autocorr (upper) * weight;
    };

    // Octave correction: a click train lights up equally at the beat and at two
    // beats, so prefer the *shortest* period that explains the same energy.
    // Without this a 174 BPM loop is reported as 87 BPM.
    const auto referenceScore = std::max (autocorrAt (refinedLag), 1.0e-12);
    auto chosenLag = refinedLag;

    for (auto candidate = refinedLag * 0.5; candidate >= static_cast<double> (lagMin); candidate *= 0.5)
    {
        if (autocorrAt (candidate) >= 0.88 * referenceScore)
        {
            chosenLag = candidate;
            break;
        }
    }

    const auto bpm = 60.0 / (chosenLag * hop);

    if (! std::isfinite (bpm) || bpm <= 0.0)
        return result;

    result.valid = true;
    result.bpm = bpm;
    result.confidence = std::clamp (autocorrAt (chosenLag) / zeroLag, 0.0, 1.0);

    // Half/double-time reading: report whichever sits inside the range.
    if (bpm * 2.0 <= maxBpm)
    {
        result.alternativeBpm = bpm * 2.0;
        result.alternativeIsDouble = true;
    }
    else if (bpm * 0.5 >= minBpm)
    {
        result.alternativeBpm = bpm * 0.5;
        result.alternativeIsDouble = false;
    }

    // Beat phase: slide one period and take the phase with the most onset energy.
    const auto periodFrames = chosenLag;
    const auto steps = std::max (1, static_cast<int> (std::ceil (periodFrames * 4.0)));
    double bestPhase = 0.0;
    double bestPhaseEnergy = -1.0;

    for (int step = 0; step < steps; ++step)
    {
        const auto phase = periodFrames * static_cast<double> (step) / static_cast<double> (steps);
        double energy = 0.0;

        for (double p = phase; p < static_cast<double> (count); p += periodFrames)
        {
            const auto index = static_cast<int> (std::llround (p));

            if (index >= 0 && index < count)
                energy += envelope[static_cast<size_t> (index)];
        }

        if (energy > bestPhaseEnergy)
        {
            bestPhaseEnergy = energy;
            bestPhase = phase;
        }
    }

    result.firstBeatSeconds = bestPhase * hop;

    const auto duration = static_cast<double> (count) * hop;

    for (double t = result.firstBeatSeconds; t < duration; t += refinedLag * hop)
        result.beatTimes.push_back (t);

    if (result.confidence < settings.minConfidence)
    {
        // Still return what we found (the UI shows the confidence), but a very
        // low score is not a reliable tempo.
        result.valid = false;
    }

    return result;
}

} // namespace vortex::analysis