#include "Core/Fx.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vortex::fx
{

namespace
{

constexpr double kPi = 3.14159265358979323846;

double amountUnit (int amount)
{
    return static_cast<double> (std::clamp (amount, kMinAmount, kMaxAmount)) / 100.0;
}

double safeBpm (double bpm)
{
    return (std::isfinite (bpm) && bpm >= 20.0 && bpm <= 300.0) ? bpm : 120.0;
}

/** Topology-preserving state variable filter: stable for any cutoff. */
void applyFilter (AudioClip& clip, double cutoffHz, bool highPass)
{
    const auto sampleRate = clip.sampleRate;

    if (sampleRate <= 0.0 || clip.isEmpty())
        return;

    cutoffHz = std::clamp (cutoffHz, 20.0, sampleRate * 0.45);

    constexpr double q = 0.70710678118654752;
    const double g = std::tan (kPi * cutoffHz / sampleRate);
    const double k = 1.0 / q;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    const auto frames = clip.numFrames();

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        auto* data = clip.getWrite (ch);
        double ic1 = 0.0;
        double ic2 = 0.0;

        for (int64_t i = 0; i < frames; ++i)
        {
            const double x = static_cast<double> (data[i]);
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            data[i] = static_cast<float> (highPass ? x - k * v1 - v2 : v2);
        }
    }
}

void applyBandPass (AudioClip& clip, double cutoffHz)
{
    const auto sampleRate = clip.sampleRate;

    if (sampleRate <= 0.0 || clip.isEmpty())
        return;

    cutoffHz = std::clamp (cutoffHz, 20.0, sampleRate * 0.45);

    constexpr double q = 1.4;
    const double g = std::tan (kPi * cutoffHz / sampleRate);
    const double k = 1.0 / q;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    const auto frames = clip.numFrames();

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        auto* data = clip.getWrite (ch);
        double ic1 = 0.0;
        double ic2 = 0.0;

        for (int64_t i = 0; i < frames; ++i)
        {
            const double x = static_cast<double> (data[i]);
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            data[i] = static_cast<float> (v1 * k);
        }
    }
}

void applyDrive (AudioClip& clip, double amount, int variant)
{
    if (amount <= 0.0)
        return;

    const double pre = std::pow (10.0, 1.6 * amount);
    const double norm = 1.0 / std::tanh (pre);

    for (auto& channel : clip.chans)
    {
        for (auto& sample : channel)
        {
            const double x = static_cast<double> (sample);
            double y = 0.0;

            switch (variant)
            {
                case 1: // Hard
                    y = std::clamp (x * pre, -1.0, 1.0) * 0.9;
                    break;
                case 2: // Fold
                    y = std::sin (x * pre * 1.3);
                    break;
                case 3: // Crush
                {
                    const double driven = std::tanh (x * pre) * norm;
                    const double levels = std::pow (2.0, 8.0 - 5.0 * amount);
                    y = std::round (driven * levels) / levels;
                    break;
                }
                case 4: // Tube
                {
                    const double bias = 0.25;
                    y = (std::tanh (x * pre + bias) - std::tanh (bias))
                      / (std::tanh (pre + bias) - std::tanh (bias) + 1.0e-9);
                    y = std::clamp (y, -1.2, 1.2);
                    break;
                }
                default: // Soft (original)
                    y = std::tanh (x * pre) * norm;
                    break;
            }

            sample = static_cast<float> (y);
        }
    }
}

void applyChorus (AudioClip& clip, double amount, int variant)
{
    const auto sampleRate = clip.sampleRate;

    if (sampleRate <= 0.0 || amount <= 0.0)
        return;

    const auto frames = clip.numFrames();
    double baseSeconds = 0.012;
    double depthSeconds = 0.006 * amount;
    double rateHz = 0.35;
    double wet = 0.7 * amount;
    double dry = 1.0 - 0.35 * amount;
    double feedback = 0.0;

    switch (variant)
    {
        case 1: // Doubler
            baseSeconds = 0.022;
            depthSeconds = 0.002 * amount;
            rateHz = 0.11;
            wet = 0.65 * amount;
            dry = 1.0 - 0.3 * amount;
            break;
        case 2: // Flanger
            baseSeconds = 0.0035;
            depthSeconds = 0.0032 * amount;
            rateHz = 0.22;
            wet = 0.8 * amount;
            dry = 1.0 - 0.45 * amount;
            feedback = 0.42 * amount;
            break;
        case 3: // Phaser (short modulated comb)
            baseSeconds = 0.0018;
            depthSeconds = 0.0022 * amount;
            rateHz = 0.48;
            wet = 0.72 * amount;
            dry = 1.0 - 0.5 * amount;
            feedback = 0.25 * amount;
            break;
        default:
            break;
    }

    const double increment = 2.0 * kPi * rateHz / sampleRate;
    const auto bufferLength = static_cast<int64_t> (std::ceil ((baseSeconds + depthSeconds + 0.01) * sampleRate)) + 8;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        std::vector<double> buffer (static_cast<size_t> (bufferLength), 0.0);
        auto* data = clip.getWrite (ch);
        int64_t write = 0;
        double phase = ch == 0 ? 0.0 : kPi * 0.5;

        for (int64_t i = 0; i < frames; ++i)
        {
            const double x = static_cast<double> (data[i]);
            const double delaySamples = sampleRate
                                      * (baseSeconds + depthSeconds * (0.5 + 0.5 * std::sin (phase)));
            auto readPosition = static_cast<double> (write) - delaySamples;

            while (readPosition < 0.0)
                readPosition += static_cast<double> (bufferLength);

            const auto base = static_cast<int64_t> (std::floor (readPosition));
            const auto next = (base + 1) % bufferLength;
            const auto fraction = readPosition - static_cast<double> (base);
            const auto delayed = buffer[static_cast<size_t> (base % bufferLength)] * (1.0 - fraction)
                               + buffer[static_cast<size_t> (next)] * fraction;

            buffer[static_cast<size_t> (write)] = x + delayed * feedback;
            write = (write + 1) % bufferLength;
            data[i] = static_cast<float> (x * dry + delayed * wet);
            phase += increment;
        }
    }
}

/** Variant delays: 0 is the original eighth-note mono echo (bit-exact). */
void applyDelay (AudioClip& clip, double amount, double bpm, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    if (variant == 0)
    {
        const double delaySeconds = std::clamp (30.0 / safeBpm (bpm), 0.02, 2.0);
        const auto delaySamples = std::clamp<int64_t> (static_cast<int64_t> (std::llround (delaySeconds * sampleRate)),
                                                       1, frames);
        const double feedback = 0.45 * amount;
        const double wet = 0.55 * amount;
        const double dry = 1.0 - 0.5 * amount;

        for (int ch = 0; ch < clip.numChannels(); ++ch)
        {
            std::vector<double> buffer (static_cast<size_t> (delaySamples), 0.0);
            auto* data = clip.getWrite (ch);
            int64_t read = 0;

            for (int64_t i = 0; i < frames; ++i)
            {
                const double x = static_cast<double> (data[i]);
                const double delayed = buffer[static_cast<size_t> (read)];
                buffer[static_cast<size_t> (read)] = x + delayed * feedback;
                read = (read + 1) % delaySamples;
                data[i] = static_cast<float> (x * dry + delayed * wet);
            }
        }

        return;
    }

    const double beatSeconds = 60.0 / safeBpm (bpm);
    double delaySeconds = beatSeconds * 0.75;

    if (variant == 1)
        delaySeconds = beatSeconds * 0.5;

    const auto delaySamples = std::clamp<int64_t> (static_cast<int64_t> (std::llround (delaySeconds * sampleRate)),
                                                   1, frames);
    const double feedback = (variant == 3 ? 0.32 : 0.48) * amount;
    const double wet = 0.55 * amount;
    const double dry = 1.0 - 0.5 * amount;
    const auto channels = clip.numChannels();
    const auto dryClip = clip;

    std::vector<std::vector<double>> buffers (static_cast<size_t> (channels),
                                              std::vector<double> (static_cast<size_t> (delaySamples), 0.0));
    std::vector<int64_t> readIndex (static_cast<size_t> (channels), 0);

    for (int64_t i = 0; i < frames; ++i)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const int sourceChannel = channels > 1 ? (variant == 1 ? 1 - ch : ch) : ch;
            const double x = static_cast<double> (dryClip.getRead (sourceChannel)[i]);
            auto& buffer = buffers[static_cast<size_t> (ch)];
            auto& read = readIndex[static_cast<size_t> (ch)];
            const double delayed = buffer[static_cast<size_t> (read)];

            if (variant == 1 && channels > 1)
            {
                // Ping-pong: feed the other channel's line.
                const auto other = static_cast<size_t> (1 - ch);
                buffer[static_cast<size_t> (read)] = x + delayed * feedback;
                buffers[other][static_cast<size_t> (readIndex[other])] += x * 0.0;
                read = (read + 1) % delaySamples;
            }
            else if (variant == 3)
            {
                // Reverse-tap delay: echoes read the input window backwards.
                const double rev = static_cast<double> (dryClip.getRead (sourceChannel)[frames - 1 - i]);
                buffer[static_cast<size_t> (read)] = rev + delayed * feedback;
                read = (read + 1) % delaySamples;
            }
            else
            {
                buffer[static_cast<size_t> (read)] = x + delayed * feedback;
                read = (read + 1) % delaySamples;
            }

            clip.getWrite (ch)[i] = static_cast<float> (dryClip.getRead (ch)[i] * dry + delayed * wet);
        }
    }
}

/** Four damped combs into two allpasses: a small Schroeder reverb. */
void applyReverb (AudioClip& clip, double amount, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    constexpr double baseCombMs[4] { 29.7, 37.1, 41.1, 43.7 };
    constexpr double allpassMs[2] { 5.0, 1.7 };
    double combScale = 1.0;
    double feedback = 0.72;
    double damping = 0.28;

    switch (variant)
    {
        case 1: // Room
            combScale = 0.58;
            feedback = 0.62;
            damping = 0.36;
            break;
        case 2: // Plate
            combScale = 0.82;
            feedback = 0.78;
            damping = 0.17;
            break;
        case 3: // Shimmer
            combScale = 1.28;
            feedback = 0.81;
            damping = 0.22;
            break;
        default: // Hall (original)
            break;
    }

    constexpr double allpassGain = 0.5;
    const double wet = 0.6 * amount;
    const double dry = 1.0 - 0.5 * amount;

    auto lengthFor = [sampleRate, frames] (double milliseconds)
    {
        const auto wanted = static_cast<int64_t> (std::llround (milliseconds * 0.001 * sampleRate));
        return std::clamp<int64_t> (wanted, 1, std::max<int64_t> (1, frames / 8));
    };

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        auto* data = clip.getWrite (ch);
        std::vector<std::vector<double>> combLines (4);
        std::vector<int64_t> combIndex (4, 0);
        std::vector<double> combFilter (4, 0.0);

        for (int c = 0; c < 4; ++c)
            combLines[static_cast<size_t> (c)].assign (static_cast<size_t> (lengthFor (baseCombMs[c] * combScale)), 0.0);

        std::vector<std::vector<double>> allpassLines (2);

        for (int a = 0; a < 2; ++a)
            allpassLines[static_cast<size_t> (a)].assign (static_cast<size_t> (lengthFor (allpassMs[a])), 0.0);

        std::vector<int64_t> allpassIndex (2, 0);

        for (int64_t i = 0; i < frames; ++i)
        {
            const double x = static_cast<double> (data[i]);
            double sum = 0.0;

            for (int c = 0; c < 4; ++c)
            {
                auto& line = combLines[static_cast<size_t> (c)];
                auto& index = combIndex[static_cast<size_t> (c)];
                const auto length = static_cast<int64_t> (line.size());
                const double delayed = line[static_cast<size_t> (index)];
                combFilter[static_cast<size_t> (c)] = delayed * (1.0 - damping)
                                                    + combFilter[static_cast<size_t> (c)] * damping;
                line[static_cast<size_t> (index)] = x + combFilter[static_cast<size_t> (c)] * feedback;
                index = (index + 1) % length;
                sum += delayed;
            }

            sum *= 0.25;

            for (int a = 0; a < 2; ++a)
            {
                auto& line = allpassLines[static_cast<size_t> (a)];
                auto& index = allpassIndex[static_cast<size_t> (a)];
                const auto length = static_cast<int64_t> (line.size());
                const double delayed = line[static_cast<size_t> (index)];
                const double output = -sum + delayed;
                line[static_cast<size_t> (index)] = sum + delayed * allpassGain;
                index = (index + 1) % length;
                sum = output;
            }

            data[i] = static_cast<float> (x * dry + sum * wet);
        }
    }
}

void applyGate (AudioClip& clip, double amount, double bpm, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    // Variant 0 is the original sixteenth-note gate; 1 is 1/8, 2 is 1/32.
    const double division = variant == 1 ? 2.0 : (variant == 2 ? 8.0 : 4.0);
    const double period = sampleRate * 60.0 / safeBpm (bpm) / division;
    const double openFraction = 0.6;
    const double closedGain = 1.0 - amount;
    const double smoothing = 1.0 - std::exp (-1.0 / (0.004 * sampleRate));
    const auto channels = clip.numChannels();

    for (int ch = 0; ch < channels; ++ch)
    {
        auto* data = clip.getWrite (ch);
        double gain = 1.0;
        double position = 0.0;

        for (int64_t i = 0; i < frames; ++i)
        {
            const double target = (position < period * openFraction) ? 1.0 : closedGain;
            gain += (target - gain) * smoothing;
            data[i] = static_cast<float> (static_cast<double> (data[i]) * gain);

            position += 1.0;

            if (position >= period)
                position -= period;
        }
    }
}

/** Retriggers the first slice of every beat; variant picks the division. */
void applyStutter (AudioClip& clip, double amount, double bpm, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    auto stuttered = clip;
    const auto beat = static_cast<int64_t> (std::llround (sampleRate * 60.0 / safeBpm (bpm)));
    const int division = variant == 1 ? 2 : (variant == 2 ? 8 : (variant == 3 ? 16 : 4));
    const auto chunk = std::max<int64_t> (1, beat / division);
    const int copies = std::max (1, division);
    const auto fade = std::max<int64_t> (1, std::min<int64_t> (static_cast<int64_t> (std::llround (0.003 * sampleRate)),
                                                             std::max<int64_t> (1, chunk / 4)));
    const auto channels = clip.numChannels();

    for (int64_t start = 0; start < frames; start += beat)
    {
        for (int repeat = 1; repeat < copies; ++repeat)
        {
            const auto destination = start + static_cast<int64_t> (repeat) * chunk;

            if (destination + chunk > frames)
                break;

            for (int ch = 0; ch < channels; ++ch)
            {
                const auto* src = dry.getRead (ch) + start;
                auto* dst = stuttered.getWrite (ch) + destination;
                std::copy_n (src, chunk, dst);
            }

            fadeRangeIn (stuttered, destination, fade);
            fadeRangeOut (stuttered, destination + chunk - fade, fade);
        }
    }

    const double wet = amount;

    for (int ch = 0; ch < channels; ++ch)
    {
        const auto* dryData = dry.getRead (ch);
        const auto* wetData = stuttered.getRead (ch);
        auto* data = clip.getWrite (ch);

        for (int64_t i = 0; i < frames; ++i)
            data[i] = static_cast<float> (dryData[i] * (1.0 - 0.5 * wet) + wetData[i] * wet);
    }
}

void applyHalftime (AudioClip& clip, double amount, double bpm, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    const double beat = sampleRate * 60.0 / safeBpm (bpm);
    const double factor = variant == 1 ? 4.0 : 2.0;
    const auto blockLength = std::max<int64_t> (1, static_cast<int64_t> (std::llround (beat * factor)));
    const double wet = amount;
    const double dryGain = 1.0 - 0.55 * amount;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        const auto* dryData = dry.getRead (ch);
        auto* data = clip.getWrite (ch);

        for (int64_t i = 0; i < frames; ++i)
        {
            const auto blockStart = (i / blockLength) * blockLength;
            const double offset = static_cast<double> (i - blockStart) / factor;
            const double position = static_cast<double> (blockStart) + offset;
            const auto index = static_cast<int64_t> (position);
            const double fraction = position - static_cast<double> (index);
            const double a = index >= 0 && index < frames ? static_cast<double> (dryData[index]) : 0.0;
            const double b = index + 1 >= 0 && index + 1 < frames ? static_cast<double> (dryData[index + 1]) : a;
            const double slowed = a + (b - a) * fraction;
            data[i] = static_cast<float> (dryData[i] * dryGain + slowed * wet);
        }
    }
}

void applyResample (AudioClip& clip, double amount, int variant)
{
    const auto frames = clip.numFrames();

    if (frames <= 0 || amount <= 0.0)
        return;

    if (variant == 0)
    {
        const double hold = 1.0 + amount * 15.0;
        const auto dry = clip;

        for (int ch = 0; ch < clip.numChannels(); ++ch)
        {
            const auto* source = dry.getRead (ch);
            auto* data = clip.getWrite (ch);

            for (int64_t i = 0; i < frames; ++i)
            {
                const auto index = static_cast<int64_t> (std::floor (static_cast<double> (i) / hold)) * static_cast<int64_t> (hold);
                data[i] = source[std::clamp<int64_t> (index, 0, frames - 1)];
            }
        }

        return;
    }

    const double bits = std::clamp (16.0 - 12.0 * amount, 4.0, 16.0);
    const double levels = std::pow (2.0, bits);

    for (auto& channel : clip.chans)
        for (auto& sample : channel)
            sample = static_cast<float> (std::round (static_cast<double> (sample) * levels) / levels);
}

void applyMovement (AudioClip& clip, double amount, int variant)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    const bool vinyl = variant == 1;
    const double baseSeconds = vinyl ? 0.010 : 0.006;
    const double wowDepth = (vinyl ? 0.0035 : 0.0025) * amount;
    const double flutterDepth = (vinyl ? 0.0008 : 0.0006) * amount;
    const double driftDepth = (vinyl ? 0.002 : 0.0012) * amount;
    const auto bufferLength = static_cast<int64_t> (std::ceil ((baseSeconds + wowDepth + flutterDepth + driftDepth + 0.02) * sampleRate)) + 8;
    const double wet = 0.72 * amount;
    const double dryGain = 1.0 - 0.38 * amount;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        std::vector<double> delayLine (static_cast<size_t> (bufferLength), 0.0);
        const auto* source = dry.getRead (ch);
        auto* data = clip.getWrite (ch);
        int64_t write = 0;
        std::uint32_t noiseState = 0x9E3779B9u ^ static_cast<std::uint32_t> (ch * 977);

        for (int64_t i = 0; i < frames; ++i)
        {
            const double t = static_cast<double> (i) / sampleRate;
            const double wow = std::sin (2.0 * kPi * 0.62 * t + ch * 0.7);
            const double flutter = std::sin (2.0 * kPi * 6.1 * t + ch * 1.3);
            const double drift = std::sin (2.0 * kPi * 0.11 * t);
            const double delaySeconds = baseSeconds
                                      + wow * wowDepth
                                      + flutter * flutterDepth
                                      + drift * driftDepth;
            const double delaySamples = std::clamp (delaySeconds * sampleRate, 1.0,
                                                    static_cast<double> (bufferLength - 2));
            double readPosition = static_cast<double> (write) - delaySamples;

            while (readPosition < 0.0)
                readPosition += static_cast<double> (bufferLength);

            const auto base = static_cast<int64_t> (std::floor (readPosition));
            const auto next = (base + 1) % bufferLength;
            const double fraction = readPosition - static_cast<double> (base);
            const double delayed = delayLine[static_cast<size_t> (base % bufferLength)] * (1.0 - fraction)
                                 + delayLine[static_cast<size_t> (next)] * fraction;
            const double x = static_cast<double> (source[i]);
            delayLine[static_cast<size_t> (write)] = x;
            write = (write + 1) % bufferLength;

            double y = x * dryGain + delayed * wet;

            if (vinyl)
            {
                noiseState = noiseState * 1664525u + 1013904223u;
                const double noise = (static_cast<double> (noiseState >> 8) / 8388608.0 - 1.0);
                y += noise * 0.012 * amount;
            }

            data[i] = static_cast<float> (y);
        }
    }
}

void applyFilterMode (AudioClip& clip, double amount, int variant)
{
    if (amount <= 0.0)
        return;

    if (variant == 1)
    {
        applyBandPass (clip, 250.0 * std::pow (24.0, amount));
        return;
    }

    const bool highPass = variant == 2;
    const double cutoff = highPass
                              ? 20.0 * std::pow (200.0, amount)
                              : 18000.0 * std::pow (200.0 / 18000.0, amount);
    // 24 dB/oct slope: two cascaded state-variable stages.
    applyFilter (clip, cutoff, highPass);
    applyFilter (clip, cutoff, highPass);
}

void applyTapeStop (AudioClip& clip, double amount)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    const double rampFraction = 0.08 + 0.32 * amount;
    const auto rampStart = static_cast<double> (frames) * (1.0 - rampFraction);
    double position = 0.0;
    double rate = 1.0;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        const auto* source = dry.getRead (ch);
        auto* data = clip.getWrite (ch);
        position = 0.0;

        for (int64_t i = 0; i < frames; ++i)
        {
            if (static_cast<double> (i) < rampStart)
            {
                data[i] = source[i];
                position = static_cast<double> (i);
                continue;
            }

            const double t = (static_cast<double> (i) - rampStart) / std::max (1.0, static_cast<double> (frames) - rampStart);
            rate = std::max (0.0, 1.0 - t);
            rate = rate * rate; // musical deceleration
            position += rate;

            const auto index = static_cast<int64_t> (std::floor (position));
            const double fraction = position - static_cast<double> (index);
            const double a = index >= 0 && index < frames ? static_cast<double> (source[index]) : 0.0;
            const double b = index + 1 >= 0 && index + 1 < frames ? static_cast<double> (source[index + 1]) : 0.0;
            const double edge = std::min (1.0, (1.0 - t) * 12.0);
            data[i] = static_cast<float> ((a + (b - a) * fraction) * edge);
        }
    }
}

void applyFreeze (AudioClip& clip, double amount, double bpm)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    const auto beat = static_cast<int64_t> (std::llround (sampleRate * 60.0 / safeBpm (bpm)));
    const auto grain = std::max<int64_t> (1, beat / 8);
    const double wet = amount;
    const double dryGain = 1.0 - 0.5 * amount;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        const auto* source = dry.getRead (ch);
        auto* data = clip.getWrite (ch);

        for (int64_t i = 0; i < frames; ++i)
        {
            const auto beatStart = (i / std::max<int64_t> (1, beat)) * std::max<int64_t> (1, beat);
            const auto position = beatStart + ((i - beatStart) % grain);
            const auto index = std::clamp<int64_t> (position, 0, frames - 1);
            // Short fades at grain edges keep the frozen grain click-free.
            const auto inGrain = (i - beatStart) % grain;
            const auto edge = std::min<int64_t> (inGrain, grain - 1 - inGrain);
            const double fade = std::min (1.0, static_cast<double> (edge) / std::max (1.0, static_cast<double> (grain) * 0.08));
            const double frozen = static_cast<double> (source[index]) * fade;
            data[i] = static_cast<float> (source[i] * dryGain + frozen * wet);
        }
    }
}

} // namespace

const char* fxName (FxKind kind)
{
    switch (kind)
    {
        case FxKind::LowPass:  return "Low Pass";
        case FxKind::HighPass: return "High Pass";
        case FxKind::Drive:    return "Drive";
        case FxKind::Chorus:   return "Chorus";
        case FxKind::Delay:    return "Delay";
        case FxKind::Reverb:   return "Reverb";
        case FxKind::Gate:     return "Gate";
        case FxKind::Stutter:  return "Stutter";
        case FxKind::Halftime: return "Halftime";
        case FxKind::Resample: return "Resample";
        case FxKind::Movement: return "Movement";
        case FxKind::Filter:   return "Filter";
        case FxKind::TapeStop: return "Tape Stop";
        case FxKind::Freeze:   return "Freeze";
    }

    return "Effect";
}

const char* fxShortName (FxKind kind)
{
    switch (kind)
    {
        case FxKind::LowPass:  return "LP";
        case FxKind::HighPass: return "HP";
        case FxKind::Drive:    return "DRV";
        case FxKind::Chorus:   return "CHO";
        case FxKind::Delay:    return "DLY";
        case FxKind::Reverb:   return "REV";
        case FxKind::Gate:     return "GATE";
        case FxKind::Stutter:  return "STUT";
        case FxKind::Halftime: return "HALF";
        case FxKind::Resample: return "RSMP";
        case FxKind::Movement: return "MOVE";
        case FxKind::Filter:   return "FILT";
        case FxKind::TapeStop: return "STOP";
        case FxKind::Freeze:   return "FRZ";
    }

    return "FX";
}

const char* fxKindKey (FxKind kind)
{
    switch (kind)
    {
        case FxKind::LowPass:  return "lowpass";
        case FxKind::HighPass: return "highpass";
        case FxKind::Drive:    return "drive";
        case FxKind::Chorus:   return "chorus";
        case FxKind::Delay:    return "delay";
        case FxKind::Reverb:   return "reverb";
        case FxKind::Gate:     return "gate";
        case FxKind::Stutter:  return "stutter";
        case FxKind::Halftime: return "halftime";
        case FxKind::Resample: return "resample";
        case FxKind::Movement: return "movement";
        case FxKind::Filter:   return "filter";
        case FxKind::TapeStop: return "tapestop";
        case FxKind::Freeze:   return "freeze";
    }

    return "lowpass";
}

std::vector<FxKind> allFxKinds()
{
    return { FxKind::Halftime, FxKind::Resample, FxKind::Movement, FxKind::Drive,
             FxKind::Chorus, FxKind::Delay, FxKind::Reverb, FxKind::Stutter,
             FxKind::TapeStop, FxKind::Freeze, FxKind::Gate, FxKind::Filter,
             FxKind::LowPass, FxKind::HighPass };
}

bool fxKindFromKey (const std::string& key, FxKind& kind)
{
    for (const auto candidate : allFxKinds())
    {
        if (key == fxKindKey (candidate))
        {
            kind = candidate;
            return true;
        }
    }

    return false;
}

int fxVariantCount (FxKind kind)
{
    switch (kind)
    {
        case FxKind::Drive:    return 5;
        case FxKind::Chorus:   return 4;
        case FxKind::Delay:    return 4;
        case FxKind::Reverb:   return 4;
        case FxKind::Stutter:  return 4;
        case FxKind::Halftime: return 2;
        case FxKind::Resample: return 2;
        case FxKind::Movement: return 2;
        case FxKind::Filter:   return 3;
        case FxKind::Gate:     return 3;
        case FxKind::LowPass:
        case FxKind::HighPass:
        case FxKind::TapeStop:
        case FxKind::Freeze:
            return 1;
    }

    return 1;
}

const char* fxVariantName (FxKind kind, int variant)
{
    variant = std::clamp (variant, 0, std::max (0, fxVariantCount (kind) - 1));

    switch (kind)
    {
        case FxKind::Drive:
        {
            static constexpr const char* names[] { "Soft", "Hard", "Fold", "Crush", "Tube" };
            return names[variant % 5];
        }
        case FxKind::Chorus:
        {
            static constexpr const char* names[] { "Ensemble", "Doubler", "Flanger", "Phaser" };
            return names[variant % 4];
        }
        case FxKind::Delay:
        {
            static constexpr const char* names[] { "Stereo", "Ping Pong", "Dotted", "Reverse" };
            return names[variant % 4];
        }
        case FxKind::Reverb:
        {
            static constexpr const char* names[] { "Hall", "Room", "Plate", "Shimmer" };
            return names[variant % 4];
        }
        case FxKind::Stutter:
        {
            static constexpr const char* names[] { "1/16", "1/8", "1/32", "1/64" };
            return names[variant % 4];
        }
        case FxKind::Halftime:
        {
            static constexpr const char* names[] { "2x", "4x" };
            return names[variant % 2];
        }
        case FxKind::Resample:
        {
            static constexpr const char* names[] { "Pre", "Post" };
            return names[variant % 2];
        }
        case FxKind::Movement:
        {
            static constexpr const char* names[] { "Tape", "Vinyl" };
            return names[variant % 2];
        }
        case FxKind::Filter:
        {
            static constexpr const char* names[] { "LP", "BP", "HP" };
            return names[variant % 3];
        }
        case FxKind::Gate:
        {
            static constexpr const char* names[] { "1/16", "1/8", "1/32" };
            return names[variant % 3];
        }
        default:
            return "Std";
    }
}

std::vector<FxSlot> defaultChain()
{
    std::vector<FxSlot> slots (static_cast<size_t> (kMaxSlots));
    const auto kinds = allFxKinds();

    for (size_t i = 0; i < slots.size(); ++i)
        slots[i].kind = kinds[i % kinds.size()];

    return slots;
}

namespace
{

FxSlot makeSlot (FxKind kind, int amount, int variant = 0)
{
    FxSlot slot;
    slot.kind = kind;
    slot.amount = amount;
    slot.variant = std::clamp (variant, 0, std::max (0, fxVariantCount (kind) - 1));
    slot.enabled = true;
    return slot;
}

struct PresetRecipe
{
    const char* name;
    std::vector<FxSlot> slots;
};

} // namespace

std::vector<FxPreset> fxPresets()
{
    std::vector<FxPreset> presets;
    presets.push_back ({ "Off", {} });

    const std::vector<PresetRecipe> recipes {
        { "Tape Garden", { makeSlot (FxKind::Movement, 44, 0), makeSlot (FxKind::Drive, 22, 0),
                           makeSlot (FxKind::Chorus, 34, 0), makeSlot (FxKind::Reverb, 30, 0) } },
        { "Pink Cloud", { makeSlot (FxKind::Chorus, 48, 0), makeSlot (FxKind::Reverb, 62, 3),
                          makeSlot (FxKind::Delay, 32, 2) } },
        { "Dub Chamber", { makeSlot (FxKind::Delay, 62, 1), makeSlot (FxKind::Reverb, 58, 0),
                           makeSlot (FxKind::Filter, 28, 2) } },
        { "Broken Radio", { makeSlot (FxKind::Resample, 55, 1), makeSlot (FxKind::Filter, 64, 1),
                            makeSlot (FxKind::Drive, 38, 1), makeSlot (FxKind::Gate, 24, 1) } },
        { "Sunset Drive", { makeSlot (FxKind::Drive, 46, 4), makeSlot (FxKind::Chorus, 30, 1),
                            makeSlot (FxKind::Delay, 28, 0) } },
        { "Deep End", { makeSlot (FxKind::Halftime, 55, 0), makeSlot (FxKind::Reverb, 54, 0),
                        makeSlot (FxKind::Filter, 34, 0) } },
        { "Glass Hall", { makeSlot (FxKind::Reverb, 72, 2), makeSlot (FxKind::Chorus, 28, 3),
                          makeSlot (FxKind::Movement, 22, 0) } },
        { "Slap Back", { makeSlot (FxKind::Delay, 48, 0), makeSlot (FxKind::Drive, 20, 0) } },
        { "Reverse Motion", { makeSlot (FxKind::Delay, 55, 3), makeSlot (FxKind::Reverb, 44, 3),
                              makeSlot (FxKind::Movement, 30, 1) } },
        { "Old Cassette", { makeSlot (FxKind::Movement, 62, 0), makeSlot (FxKind::Filter, 38, 0),
                            makeSlot (FxKind::Resample, 30, 0), makeSlot (FxKind::Drive, 26, 0) } },
        { "Night Swim", { makeSlot (FxKind::Freeze, 35), makeSlot (FxKind::Reverb, 65, 2),
                          makeSlot (FxKind::Filter, 30, 2) } },
        { "Filter Sweep", { makeSlot (FxKind::Filter, 66, 0), makeSlot (FxKind::Chorus, 22, 0) } },
        { "Halftime Hero", { makeSlot (FxKind::Halftime, 66, 0), makeSlot (FxKind::TapeStop, 46),
                             makeSlot (FxKind::Reverb, 32, 1) } },
        { "Slow Motion", { makeSlot (FxKind::Halftime, 72, 1), makeSlot (FxKind::Movement, 36, 0),
                           makeSlot (FxKind::Filter, 26, 0) } },
        { "Bit Crusher", { makeSlot (FxKind::Resample, 70, 1), makeSlot (FxKind::Resample, 40, 0),
                           makeSlot (FxKind::Drive, 32, 3) } },
        { "Vinyl Room", { makeSlot (FxKind::Movement, 58, 1), makeSlot (FxKind::Reverb, 34, 1),
                          makeSlot (FxKind::Filter, 30, 1) } },
        { "Wide Awake", { makeSlot (FxKind::Chorus, 55, 1), makeSlot (FxKind::Delay, 42, 1),
                          makeSlot (FxKind::Drive, 18, 0) } },
        { "Stutter Step", { makeSlot (FxKind::Stutter, 56, 0), makeSlot (FxKind::Gate, 36, 0),
                            makeSlot (FxKind::Delay, 30, 1), makeSlot (FxKind::Reverb, 26, 1) } },
        { "Chorus Bloom", { makeSlot (FxKind::Chorus, 58, 2), makeSlot (FxKind::Reverb, 44, 0),
                            makeSlot (FxKind::Filter, 22, 1) } },
        { "Echo Chamber", { makeSlot (FxKind::Delay, 64, 2), makeSlot (FxKind::Delay, 36, 0),
                            makeSlot (FxKind::Reverb, 40, 1) } },
        { "Dusty Rhodes", { makeSlot (FxKind::Movement, 48, 2), makeSlot (FxKind::Drive, 34, 2),
                            makeSlot (FxKind::Reverb, 28, 1), makeSlot (FxKind::Filter, 24, 0) } },
        { "Low Ceiling", { makeSlot (FxKind::LowPass, 52, 0), makeSlot (FxKind::Drive, 30, 1),
                           makeSlot (FxKind::Reverb, 22, 0) } },
        { "High Wire", { makeSlot (FxKind::HighPass, 46, 0), makeSlot (FxKind::Delay, 38, 1),
                         makeSlot (FxKind::Chorus, 26, 0) } },
        { "Frozen Glass", { makeSlot (FxKind::Freeze, 48, 0), makeSlot (FxKind::Reverb, 58, 3),
                            makeSlot (FxKind::Filter, 28, 2) } },
        { "Tape Stop Club", { makeSlot (FxKind::TapeStop, 52, 0), makeSlot (FxKind::Halftime, 40, 0),
                              makeSlot (FxKind::Reverb, 30, 0) } },
        { "Shimmer Steps", { makeSlot (FxKind::Stutter, 42, 0), makeSlot (FxKind::Chorus, 34, 1),
                             makeSlot (FxKind::Reverb, 48, 2), makeSlot (FxKind::Delay, 30, 2) } }
    };

    const std::vector<const char*> suffixes {
        "", " Deep", " Wide", " Dark", " Bright", " Soft", " Heavy", " Dub", " Air", " Tape", " Live", " Lo"
    };
    const int deltas[] { 0, 8, 14, -10, 10, -18, 18, 6, -6, 12, -14, -22 };

    for (const auto& recipe : recipes)
    {
        for (size_t v = 0; v < suffixes.size(); ++v)
        {
            FxPreset preset;
            preset.name = std::string (recipe.name) + suffixes[v];
            preset.slots.reserve (static_cast<size_t> (kMaxSlots));

            for (size_t i = 0; i < recipe.slots.size(); ++i)
            {
                auto slot = recipe.slots[i];
                slot.amount = std::clamp (slot.amount + deltas[v], kMinAmount + 5, kMaxAmount - 3);
                // Rotate variants on the later slots so every suffix colours differently.
                const int count = fxVariantCount (slot.kind);

                if (i > 0 && count > 1)
                    slot.variant = (slot.variant + static_cast<int> (v)) % count;

                preset.slots.push_back (slot);
            }

            while (static_cast<int> (preset.slots.size()) < kMaxSlots)
                preset.slots.push_back (FxSlot {});

            presets.push_back (std::move (preset));
        }
    }

    return presets;
}

std::vector<FxSlot> fxPresetSlots (int index)
{
    const auto presets = fxPresets();

    if (index < 0 || index >= static_cast<int> (presets.size()))
        return defaultChain();

    auto slots = presets[static_cast<size_t> (index)].slots;
    slots.resize (static_cast<size_t> (kMaxSlots));
    return slots;
}

bool validateChain (const FxChain& chain, std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (static_cast<int> (chain.slots.size()) > kMaxSlots)
        return fail ("the effect rack holds at most eight slots");

    for (const auto& slot : chain.slots)
    {
        if (slot.amount < kMinAmount || slot.amount > kMaxAmount)
            return fail ("effect amount must be between 0 and 100");

        if (slot.variant < 0 || slot.variant >= fxVariantCount (slot.kind))
            return fail ("effect variant is out of range");

        if (slot.tone < kMinTone || slot.tone > kMaxTone)
            return fail ("effect tone must be between 0 and 100");
    }

    return true;
}

bool anyEnabled (const FxChain& chain)
{
    return std::any_of (chain.slots.begin(), chain.slots.end(),
                        [] (const FxSlot& slot) { return slot.enabled; });
}

bool processChain (const AudioClip& input,
                   const FxChain& chain,
                   double bpm,
                   AudioClip& output,
                   std::string* error,
                   const std::atomic<bool>* cancel)
{
    auto fail = [&output, error] (const std::string& message)
    {
        output = {};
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

    if (input.isEmpty() || input.sampleRate <= 0.0)
        return fail ("cannot process an empty loop");

    if (! validateChain (chain, error))
    {
        output = {};
        return false;
    }

    AudioClip result = input;

    for (const auto& slot : chain.slots)
    {
        if (cancelled())
            return fail ("cancelled");

        if (! slot.enabled)
            continue;

        const auto amount = amountUnit (slot.amount);

        switch (slot.kind)
        {
            case FxKind::LowPass:
                applyFilter (result, 12000.0 * std::pow (500.0 / 12000.0, amount), false);
                break;

            case FxKind::HighPass:
                applyFilter (result, 60.0 * std::pow (6000.0 / 60.0, amount), true);
                break;

            case FxKind::Drive:
                applyDrive (result, amount, slot.variant);
                break;

            case FxKind::Chorus:
                applyChorus (result, amount, slot.variant);
                break;

            case FxKind::Delay:
                applyDelay (result, amount, bpm, slot.variant);
                break;

            case FxKind::Reverb:
                applyReverb (result, amount, slot.variant);
                break;

            case FxKind::Gate:
                applyGate (result, amount, bpm, slot.variant);
                break;

            case FxKind::Stutter:
                applyStutter (result, amount, bpm, slot.variant);
                break;

            case FxKind::Halftime:
                applyHalftime (result, amount, bpm, slot.variant);
                break;

            case FxKind::Resample:
                applyResample (result, amount, slot.variant);
                break;

            case FxKind::Movement:
                applyMovement (result, amount, slot.variant);
                break;

            case FxKind::Filter:
                applyFilterMode (result, amount, slot.variant);
                break;

            case FxKind::TapeStop:
                applyTapeStop (result, amount);
                break;

            case FxKind::Freeze:
                applyFreeze (result, amount, bpm);
                break;
        }

        // Per-slot Tone: a post-effect low-pass that is fully open at 100, so
        // default/new slots keep bit-identical processing.
        if (slot.tone < kMaxTone)
        {
            const double t = static_cast<double> (slot.tone - kMinTone)
                             / static_cast<double> (kMaxTone - kMinTone);
            const double cutoff = 400.0 * std::pow (18000.0 / 400.0, t);
            applyFilter (result, cutoff, false);
        }
    }

    if (cancelled())
        return fail ("cancelled");

    for (const auto& channel : result.chans)
        for (const auto sample : channel)
            if (! std::isfinite (sample))
                return fail ("the effect rack produced invalid samples");

    output = std::move (result);
    return true;
}

bool processRack (const AudioClip& input,
                  const FxChain& chain,
                  double bpm,
                  const FxMasterSettings& settings,
                  AudioClip& output,
                  std::string* error,
                  const std::atomic<bool>* cancel)
{
    auto fail = [&output, error] (const std::string& message)
    {
        output = {};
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

    if (input.isEmpty() || input.sampleRate <= 0.0)
        return fail ("cannot process an empty loop");

    if (! std::isfinite (settings.highPassHz) || ! std::isfinite (settings.lowPassHz)
        || settings.highPassHz < 20.0 || settings.highPassHz > 20000.0
        || settings.lowPassHz < 100.0 || settings.lowPassHz > 20000.0)
        return fail ("master filter frequencies are out of range");

    if (settings.highPassHz >= settings.lowPassHz)
        return fail ("master high-pass must sit below the low-pass");

    if (! std::isfinite (settings.tailSeconds) || settings.tailSeconds < 0.0 || settings.tailSeconds > 10.0)
        return fail ("FX tail must be between 0 and 10 seconds");

    if (settings.mixPercent < 0 || settings.mixPercent > 100)
        return fail ("FX mix must be between 0 and 100");

    AudioClip source = input;

    if (! settings.bypassAll && settings.includeTail && settings.tailSeconds > 0.0)
    {
        const auto tailFrames = static_cast<int64_t> (std::llround (settings.tailSeconds * input.sampleRate));
        resizeTo (source, source.numFrames() + tailFrames);
    }

    AudioClip processed = source;

    if (settings.bypassAll)
    {
        output = std::move (processed);
        return true;
    }

    auto effective = chain;

    if (settings.mixPercent < 100)
    {
        for (auto& slot : effective.slots)
            slot.amount = std::clamp (static_cast<int> (std::lround (slot.amount * (settings.mixPercent / 100.0))),
                                      kMinAmount, kMaxAmount);
    }

    if (anyEnabled (effective))
    {
        if (! processChain (source, effective, bpm, processed, error, cancel))
        {
            output = {};
            return false;
        }

        if (settings.fxOnly)
        {
            for (int ch = 0; ch < processed.numChannels(); ++ch)
            {
                auto* wet = processed.getWrite (ch);
                const auto* dry = source.getRead (ch);

                for (int64_t i = 0; i < processed.numFrames(); ++i)
                    wet[i] = static_cast<float> (wet[i] - dry[i]);
            }
        }
    }
    else if (settings.fxOnly)
    {
        processed = AudioClip::silent (source.numChannels(), source.numFrames(), source.sampleRate);
    }
    else
    {
        processed = source;
    }

    if (settings.highPassHz > 20.001)
    {
        applyFilter (processed, settings.highPassHz, true);
        applyFilter (processed, settings.highPassHz, true);
    }

    if (settings.lowPassHz < 19999.999)
    {
        applyFilter (processed, settings.lowPassHz, false);
        applyFilter (processed, settings.lowPassHz, false);
    }

    if (cancelled())
        return fail ("cancelled");

    for (const auto& channel : processed.chans)
        for (const auto sample : channel)
            if (! std::isfinite (sample))
                return fail ("the effect rack produced invalid samples");

    output = std::move (processed);
    return true;
}

} // namespace vortex::fx
