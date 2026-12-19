#include "Core/Analysis/KeyDetector.h"
#include "Core/Dsp/Fft.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace vortex::analysis
{

namespace
{

const std::array<double, 12> kMajorProfile {
    6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88
};

const std::array<double, 12> kMinorProfile {
    6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17
};

const char* const kNoteNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

double correlation (const std::array<double, 12>& chroma, const std::array<double, 12>& profile, int rotation)
{
    double meanA = 0.0, meanB = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        meanA += chroma[static_cast<size_t> (i)];
        meanB += profile[static_cast<size_t> (i)];
    }

    meanA /= 12.0;
    meanB /= 12.0;

    double num = 0.0, denA = 0.0, denB = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        const auto a = chroma[static_cast<size_t> ((i + rotation) % 12)] - meanA;
        const auto b = profile[static_cast<size_t> (i)] - meanB;
        num += a * b;
        denA += a * a;
        denB += b * b;
    }

    if (denA <= 1.0e-12 || denB <= 1.0e-12)
        return 0.0;

    return num / std::sqrt (denA * denB);
}

int nextPowerOfTwo (int value)
{
    int n = 8;

    while (n < value)
        n <<= 1;

    return n;
}

} // namespace

std::string keyName (int root, bool minor)
{
    if (root < 0 || root > 11)
        return "unknown";

    return std::string (kNoteNames[root]) + (minor ? " minor" : " major");
}

int rootNoteToMidi (int root)
{
    if (root < 0 || root > 11)
        return -1;

    return 60 + root; // C4-based; the octave does not matter for loop metadata
}

std::string KeyResult::name() const
{
    return keyName (root, minor);
}

KeyResult detectKey (const AudioClip& clip, const KeySettings& settings)
{
    KeyResult result;

    if (clip.isEmpty() || clip.sampleRate <= 0.0)
        return result;

    const auto mono = clip.numChannels() == 1 ? clip : toMono (clip);
    const auto* samples = mono.getRead (0);
    const auto frames = mono.numFrames();
    const auto sampleRate = mono.sampleRate;

    const auto fftSize = nextPowerOfTwo (std::max (512, settings.fftSize));
    auto hop = settings.hopSize > 0 ? settings.hopSize : fftSize / 2;
    hop = std::clamp (hop, 1, fftSize);

    if (frames < fftSize)
    {
        // Short one-shots: analyse a single zero-padded frame.
        hop = static_cast<int> (std::max<int64_t> (1, frames / 2));
    }

    const dsp::Fft fft (fftSize);

    if (! fft.isValid())
        return result;

    const auto window = dsp::hannWindow (fftSize);
    const auto bins = fftSize / 2 + 1;

    std::vector<float> magnitudes (static_cast<size_t> (bins), 0.0f);
    std::vector<float> frame (static_cast<size_t> (fftSize), 0.0f);

    std::array<double, 12> chroma {};
    chroma.fill (0.0);

    const auto binHz = sampleRate / static_cast<double> (fftSize);
    const auto lowBin = std::max (1, static_cast<int> (std::floor (settings.minHz / binHz)));
    const auto highBin = std::min (bins - 1, static_cast<int> (std::ceil (settings.maxHz / binHz)));

    int64_t position = 0;

    while (position + fftSize <= frames || position == 0)
    {
        for (int i = 0; i < fftSize; ++i)
        {
            const auto index = position + i;
            frame[static_cast<size_t> (i)] = index < frames ? samples[index] : 0.0f;
        }

        dsp::magnitudeSpectrum (fft, frame.data(), &window, magnitudes);

        for (int bin = lowBin; bin <= highBin; ++bin)
        {
            const auto magnitude = magnitudes[static_cast<size_t> (bin)];

            if (magnitude <= 0.0f)
                continue;

            const auto frequency = bin * binHz;

            if (frequency <= 0.0)
                continue;

            const auto midi = 69.0 + 12.0 * std::log2 (frequency / settings.tuningHz);
            const auto pitchClass = ((static_cast<int> (std::llround (midi)) % 12) + 12) % 12;

            // sqrt keeps the loudest partials from swallowing the chord tones.
            chroma[static_cast<size_t> (pitchClass)] += std::sqrt (static_cast<double> (magnitude));
        }

        if (position + fftSize > frames)
            break;

        position += hop;
    }

    const auto total = std::accumulate (chroma.begin(), chroma.end(), 0.0);

    if (total <= 1.0e-9)
        return result;

    for (auto& value : chroma)
        value /= total;

    for (int i = 0; i < 12; ++i)
        result.chroma[static_cast<size_t> (i)] = static_cast<float> (chroma[static_cast<size_t> (i)]);

    double bestCorr = -2.0;
    int bestRoot = -1;
    bool bestMinor = false;

    for (int root = 0; root < 12; ++root)
    {
        const auto majorCorr = correlation (chroma, kMajorProfile, root);
        const auto minorCorr = correlation (chroma, kMinorProfile, root);

        if (majorCorr > bestCorr)
        {
            bestCorr = majorCorr;
            bestRoot = root;
            bestMinor = false;
        }

        if (minorCorr > bestCorr)
        {
            bestCorr = minorCorr;
            bestRoot = root;
            bestMinor = true;
        }
    }

    // Second best, used to scale the confidence: a clear winner scores much
    // higher than the runner-up.
    double secondCorr = -2.0;

    for (int root = 0; root < 12; ++root)
    {
        for (int mode = 0; mode < 2; ++mode)
        {
            if (root == bestRoot && (mode == 1) == bestMinor)
                continue;

            const auto value = correlation (chroma, mode == 1 ? kMinorProfile : kMajorProfile, root);
            secondCorr = std::max (secondCorr, value);
        }
    }

    result.valid = bestRoot >= 0;
    result.root = bestRoot;
    result.minor = bestMinor;
    result.confidence = std::clamp (0.5 * (bestCorr + 1.0) * std::clamp (1.0 + (bestCorr - secondCorr) * 2.0, 0.0, 1.0),
                                    0.0, 1.0);

    return result;
}

} // namespace vortex::analysis