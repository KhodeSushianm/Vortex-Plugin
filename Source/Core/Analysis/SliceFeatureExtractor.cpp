#include "Core/Analysis/SliceFeatureExtractor.h"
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
int validFftSize (int requested)
{
    int size = 8;
    const auto target = std::clamp (requested, 8, 8192);
    while (size < target) size <<= 1;
    return size;
}

double finiteSample (float value)
{
    return std::isfinite (value) ? static_cast<double> (value) : 0.0;
}
}

std::vector<SliceFeatures> extractSliceFeatures (const AudioClip& clip,
                                                 const std::vector<double>& onsetTimes,
                                                 const std::vector<float>& onsetStrengths,
                                                 const SliceFeatureSettings& settings)
{
    std::vector<SliceFeatures> result;
    if (clip.isEmpty() || ! std::isfinite (clip.sampleRate) || clip.sampleRate <= 0.0)
        return result;

    const auto frames = clip.numFrames();
    std::vector<std::pair<int64_t, float>> starts;
    starts.emplace_back (0, 0.0f);

    for (size_t i = 0; i < onsetTimes.size(); ++i)
    {
        const auto time = onsetTimes[i];
        if (! std::isfinite (time) || time <= 0.0 || time >= clip.durationSeconds())
            continue;
        const auto frame = static_cast<int64_t> (std::llround (time * clip.sampleRate));
        if (frame <= 0 || frame >= frames)
            continue;
        const auto strength = i < onsetStrengths.size() && std::isfinite (onsetStrengths[i])
                                  ? std::clamp (onsetStrengths[i], 0.0f, 1.0f) : 0.0f;
        if (starts.back().first == frame)
            starts.back().second = std::max (starts.back().second, strength);
        else if (frame > starts.back().first)
            starts.emplace_back (frame, strength);
    }

    const auto fftSize = validFftSize (settings.fftSize);
    const auto hop = settings.hopSize > 0 ? settings.hopSize : fftSize / 2;
    const dsp::Fft fft (fftSize);
    const auto window = dsp::hannWindow (fftSize);
    const auto bins = fftSize / 2 + 1;
    std::vector<float> frame (static_cast<size_t> (fftSize), 0.0f);
    std::vector<float> magnitudes;

    for (size_t region = 0; region < starts.size(); ++region)
    {
        const auto begin = starts[region].first;
        const auto end = region + 1 < starts.size() ? starts[region + 1].first : frames;
        const auto count = end - begin;
        if (count <= 0) continue;

        SliceFeatures feature;
        feature.startSeconds = static_cast<double> (begin) / clip.sampleRate;
        feature.endSeconds = static_cast<double> (end) / clip.sampleRate;
        feature.durationSeconds = feature.endSeconds - feature.startSeconds;
        feature.transientStrength = starts[region].second;

        double sumSquares = 0.0;
        double crossings = 0.0;
        double sampleCount = 0.0;
        double peak = 0.0;
        double silentSamples = 0.0;
        double previous = 0.0;
        bool havePrevious = false;

        for (int64_t i = begin; i < end; ++i)
        {
            double mono = 0.0;
            for (int channel = 0; channel < clip.numChannels(); ++channel)
                mono += finiteSample (clip.sample (channel, i));
            mono /= static_cast<double> (clip.numChannels());
            peak = std::max (peak, std::abs (mono));
            sumSquares += mono * mono;
            if (havePrevious && ((mono >= 0.0) != (previous >= 0.0))) crossings += 1.0;
            previous = mono;
            havePrevious = true;
            sampleCount += 1.0;
        }

        const auto rms = sampleCount > 0.0 ? std::sqrt (sumSquares / sampleCount) : 0.0;
        const auto silenceGate = peak * std::clamp (static_cast<double> (settings.silenceThreshold), 0.0, 1.0);
        // Silence ratio is measured in short windows to avoid counting individual zero crossings as silence.
        const auto blockSize = std::max<int64_t> (1, static_cast<int64_t> (std::llround (clip.sampleRate * 0.01)));
        int64_t blocks = 0, silentBlocks = 0;
        for (auto block = begin; block < end; block += blockSize)
        {
            const auto blockEnd = std::min (end, block + blockSize);
            double blockPeak = 0.0;
            for (auto i = block; i < blockEnd; ++i)
            {
                double mono = 0.0;
                for (int channel = 0; channel < clip.numChannels(); ++channel)
                    mono += finiteSample (clip.sample (channel, i));
                blockPeak = std::max (blockPeak, std::abs (mono / clip.numChannels()));
            }
            ++blocks;
            if (blockPeak <= silenceGate) ++silentBlocks;
        }
        silentSamples = blocks > 0 ? static_cast<double> (silentBlocks) / blocks : 0.0;

        feature.rmsDb = gainToDb (rms);
        feature.peakDb = gainToDb (peak);
        feature.crestFactor = rms > 0.0 ? peak / rms : 0.0;
        feature.zeroCrossingRate = sampleCount > 1.0 ? crossings / (sampleCount - 1.0) : 0.0;
        feature.silenceRatio = silentSamples;

        std::vector<double> averageMagnitude (static_cast<size_t> (bins), 0.0);
        int spectrumFrames = 0;
        for (auto start = begin; start < end; start += hop)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);
            const auto available = std::min<int64_t> (fftSize, end - start);
            for (int64_t i = 0; i < available; ++i)
            {
                double mono = 0.0;
                for (int channel = 0; channel < clip.numChannels(); ++channel)
                    mono += finiteSample (clip.sample (channel, start + i));
                frame[static_cast<size_t> (i)] = static_cast<float> (mono / clip.numChannels());
            }
            dsp::magnitudeSpectrum (fft, frame.data(), &window, magnitudes);
            for (int bin = 0; bin < bins; ++bin)
                averageMagnitude[static_cast<size_t> (bin)] += magnitudes[static_cast<size_t> (bin)];
            ++spectrumFrames;
            if (start + fftSize >= end) break;
        }

        if (spectrumFrames > 0)
        {
            for (auto& value : averageMagnitude) value /= spectrumFrames;
            const auto binHz = clip.sampleRate / fftSize;
            double total = 0.0, weightedHz = 0.0, low = 0.0, mid = 0.0, high = 0.0;
            for (int bin = 1; bin < bins; ++bin)
            {
                const auto hz = bin * binHz;
                const auto magnitude = averageMagnitude[static_cast<size_t> (bin)];
                const auto power = magnitude * magnitude;
                total += magnitude;
                weightedHz += hz * magnitude;
                if (hz < 160.0) low += power;
                else if (hz < 2000.0) mid += power;
                else high += power;
            }
            if (total > 0.0)
            {
                feature.spectralCentroidHz = weightedHz / total;
                double variance = 0.0;
                for (int bin = 1; bin < bins; ++bin)
                {
                    const auto hz = bin * binHz;
                    const auto delta = hz - feature.spectralCentroidHz;
                    variance += delta * delta * averageMagnitude[static_cast<size_t> (bin)];
                }
                feature.spectralBandwidthHz = std::sqrt (variance / total);
                const auto target = total * std::clamp (settings.rolloffFraction, 0.01, 1.0);
                double cumulative = 0.0;
                for (int bin = 1; bin < bins; ++bin)
                {
                    cumulative += averageMagnitude[static_cast<size_t> (bin)];
                    if (cumulative >= target)
                    {
                        feature.spectralRolloffHz = bin * binHz;
                        break;
                    }
                }
                const auto bandTotal = low + mid + high;
                if (bandTotal > 0.0)
                {
                    feature.lowBandEnergy = low / bandTotal;
                    feature.midBandEnergy = mid / bandTotal;
                    feature.highBandEnergy = high / bandTotal;
                }
            }
        }

        feature.valid = std::isfinite (feature.rmsDb) && std::isfinite (feature.peakDb)
                        && std::isfinite (feature.spectralCentroidHz)
                        && std::isfinite (feature.spectralBandwidthHz)
                        && std::isfinite (feature.spectralRolloffHz)
                        && std::isfinite (feature.zeroCrossingRate)
                        && std::isfinite (feature.silenceRatio);
        result.push_back (feature);
    }
    return result;
}

} // namespace vortex::analysis
