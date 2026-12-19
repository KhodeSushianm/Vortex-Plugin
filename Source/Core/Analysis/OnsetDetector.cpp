#include "Core/Analysis/OnsetDetector.h"
#include "Core/Dsp/Fft.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace vortex::analysis
{

namespace
{

float medianOf (std::vector<float> scratch)
{
    if (scratch.empty())
        return 0.0f;

    const auto mid = scratch.size() / 2;
    std::nth_element (scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t> (mid), scratch.end());
    return scratch[mid];
}

int nextPowerOfTwo (int value)
{
    int n = 8;

    while (n < value)
        n <<= 1;

    return n;
}

} // namespace

OnsetResult detectOnsets (const AudioClip& clip, const OnsetSettings& settings)
{
    OnsetResult result;

    if (clip.isEmpty() || clip.sampleRate <= 0.0)
        return result;

    const auto mono = clip.numChannels() == 1 ? clip : toMono (clip);
    const auto* samples = mono.getRead (0);
    const auto frames = mono.numFrames();
    const auto sampleRate = mono.sampleRate;

    // 1024 samples at 44.1/48 kHz gives ~21-23 ms analysis windows, which is the
    // usual sweet spot for melodic material.
    auto fftSize = settings.fftSize;

    if (sampleRate < 32000.0)
        fftSize = std::max (256, fftSize / 2);

    fftSize = nextPowerOfTwo (fftSize);

    const auto hop = settings.hopSize > 0 ? settings.hopSize : fftSize / 4;

    if (hop <= 0 || frames < fftSize)
        return result;

    const dsp::Fft fft (fftSize);

    if (! fft.isValid())
        return result;

    const auto window = dsp::hannWindow (fftSize);
    const auto bins = fftSize / 2 + 1;

    std::vector<float> magnitudes (static_cast<size_t> (bins), 0.0f);
    std::vector<float> previous (static_cast<size_t> (bins), 0.0f);
    std::vector<float> frame (static_cast<size_t> (fftSize), 0.0f);

    std::vector<float> flux;
    flux.reserve (static_cast<size_t> (frames / hop + 1));

    const auto numHops = (frames - fftSize) / hop + 1;

    for (int64_t h = 0; h < numHops; ++h)
    {
        const auto start = h * hop;

        for (int i = 0; i < fftSize; ++i)
            frame[static_cast<size_t> (i)] = samples[start + i];

        dsp::magnitudeSpectrum (fft, frame.data(), &window, magnitudes);

        double sum = 0.0;

        for (int bin = 2; bin < bins; ++bin) // skip DC and the lowest bin
        {
            const auto current = std::log1p (settings.logCompression * magnitudes[static_cast<size_t> (bin)]);
            const auto delta = current - previous[static_cast<size_t> (bin)];

            if (delta > 0.0)
                sum += delta;

            previous[static_cast<size_t> (bin)] = current;
        }

        flux.push_back (static_cast<float> (sum));
    }

    if (flux.empty())
        return result;

    // Normalise so the threshold settings are level independent.
    const auto peak = *std::max_element (flux.begin(), flux.end());

    if (peak <= 0.0f)
        return result;

    for (auto& value : flux)
        value /= peak;

    result.envelope = flux;
    result.hopSeconds = static_cast<double> (hop) / sampleRate;
    result.fftSizeSeconds = static_cast<double> (fftSize) / sampleRate;

    const auto frameCount = static_cast<int> (flux.size());
    const auto windowHalf = std::max (2, settings.medianWindow);
    const auto minGapFrames = std::max<int64_t> (1, static_cast<int64_t> (std::llround (settings.minGapSeconds / result.hopSeconds)));

    std::vector<float> neighbourhood;
    std::vector<std::pair<int, float>> candidates;

    for (int i = 0; i < frameCount; ++i)
    {
        const auto centre = flux[static_cast<size_t> (i)];

        // Local maximum over a 3-frame neighbourhood.
        const auto before = i > 0 ? flux[static_cast<size_t> (i - 1)] : 0.0f;
        const auto after = i + 1 < frameCount ? flux[static_cast<size_t> (i + 1)] : 0.0f;

        if (centre < before || centre <= after)
            continue;

        neighbourhood.clear();

        for (int j = std::max (0, i - windowHalf); j <= std::min (frameCount - 1, i + windowHalf); ++j)
            if (j != i)
                neighbourhood.push_back (flux[static_cast<size_t> (j)]);

        const auto threshold = medianOf (neighbourhood) * 1.6f + settings.thresholdDelta;

        if (centre > threshold)
            candidates.emplace_back (i, centre);
    }

    int64_t lastAcceptedIndex = 0;
    bool haveAccepted = false;

    for (const auto& [index, strength] : candidates)
    {
        if (haveAccepted && index - lastAcceptedIndex < minGapFrames)
        {
            // Keep the stronger of two onsets that are too close together.
            if (! result.strengths.empty() && strength > result.strengths.back())
            {
                result.strengths.back() = strength;
                result.times.back() = (static_cast<double> (index) * hop + fftSize * 0.5) / sampleRate;
                lastAcceptedIndex = index;
                haveAccepted = true;
            }

            continue;
        }

        result.times.push_back ((static_cast<double> (index) * hop + fftSize * 0.5) / sampleRate);
        result.strengths.push_back (strength);
        lastAcceptedIndex = index;
        haveAccepted = true;
    }

    // Refine each onset to the first sample that clearly rises out of the local
    // floor: gives sample-level accuracy for clicky/plucked material, which the
    // transient snapping in TimeMap relies on.
    for (size_t i = 0; i < result.times.size(); ++i)
    {
        const auto approx = result.times[i];
        const auto searchStart = std::max<int64_t> (0, static_cast<int64_t> (std::llround ((approx - result.hopSeconds) * sampleRate)));
        const auto searchEnd = std::min<int64_t> (frames, static_cast<int64_t> (std::llround ((approx + result.hopSeconds) * sampleRate)));

        float localPeak = 0.0f;

        for (auto s = searchStart; s < searchEnd; ++s)
            localPeak = std::max (localPeak, std::abs (samples[s]));

        if (localPeak <= 0.0f)
            continue;

        const auto gate = localPeak * 0.25f;

        for (auto s = searchStart; s < searchEnd; ++s)
        {
            if (std::abs (samples[s]) >= gate)
            {
                result.times[i] = static_cast<double> (s) / sampleRate;
                break;
            }
        }
    }

    if (! result.strengths.empty())
    {
        const auto strongest = *std::max_element (result.strengths.begin(), result.strengths.end());

        if (strongest > 0.0f)
            for (auto& s : result.strengths)
                s /= strongest;
    }

    result.valid = ! result.times.empty();
    return result;
}

} // namespace vortex::analysis