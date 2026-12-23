#include "Core/Fx.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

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

void applyDrive (AudioClip& clip, double amount)
{
    if (amount <= 0.0)
        return;

    const double pre = std::pow (10.0, 1.6 * amount);
    const double norm = 1.0 / std::tanh (pre);

    for (auto& channel : clip.chans)
        for (auto& sample : channel)
            sample = static_cast<float> (std::tanh (static_cast<double> (sample) * pre) * norm);
}

void applyChorus (AudioClip& clip, double amount)
{
    const auto sampleRate = clip.sampleRate;

    if (sampleRate <= 0.0 || amount <= 0.0)
        return;

    const auto frames = clip.numFrames();
    constexpr double rateHz = 0.35;
    const double increment = 2.0 * kPi * rateHz / sampleRate;
    const double baseSeconds = 0.012;
    const double depthSeconds = 0.006 * amount;
    const double wet = 0.7 * amount;
    const double dry = 1.0 - 0.35 * amount;
    const auto bufferLength = static_cast<int64_t> (std::ceil (0.030 * sampleRate)) + 4;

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

            buffer[static_cast<size_t> (write)] = x;
            write = (write + 1) % bufferLength;
            data[i] = static_cast<float> (x * dry + delayed * wet);
            phase += increment;
        }
    }
}

void applyDelay (AudioClip& clip, double amount, double bpm)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    // Eighth note at the loop tempo.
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
}

/** Four damped combs into two allpasses: a small Schroeder reverb. */
void applyReverb (AudioClip& clip, double amount)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    constexpr double combMs[4] { 29.7, 37.1, 41.1, 43.7 };
    constexpr double allpassMs[2] { 5.0, 1.7 };
    constexpr double feedback = 0.72;
    constexpr double damping = 0.28;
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
            combLines[static_cast<size_t> (c)].assign (static_cast<size_t> (lengthFor (combMs[c])), 0.0);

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

void applyGate (AudioClip& clip, double amount, double bpm)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const double period = sampleRate * 60.0 / safeBpm (bpm) / 4.0;   // sixteenth note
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

/** Retriggers the first sixteenth of every beat four times over the beat. */
void applyStutter (AudioClip& clip, double amount, double bpm)
{
    const auto sampleRate = clip.sampleRate;
    const auto frames = clip.numFrames();

    if (sampleRate <= 0.0 || frames <= 0 || amount <= 0.0)
        return;

    const auto dry = clip;
    auto stuttered = clip;
    const auto beat = static_cast<int64_t> (std::llround (sampleRate * 60.0 / safeBpm (bpm)));
    const auto chunk = std::max<int64_t> (1, beat / 4);
    const auto fade = std::max<int64_t> (1, std::min<int64_t> (static_cast<int64_t> (std::llround (0.003 * sampleRate)),
                                                             std::max<int64_t> (1, chunk / 4)));
    const auto channels = clip.numChannels();

    for (int64_t start = 0; start < frames; start += beat)
    {
        for (int repeat = 1; repeat < 4; ++repeat)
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
    }

    return "lowpass";
}

std::vector<FxKind> allFxKinds()
{
    return { FxKind::LowPass, FxKind::HighPass, FxKind::Drive, FxKind::Chorus,
             FxKind::Delay, FxKind::Reverb, FxKind::Gate, FxKind::Stutter };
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

std::vector<FxSlot> defaultChain()
{
    std::vector<FxSlot> slots (static_cast<size_t> (kMaxSlots));

    for (size_t i = 0; i < slots.size(); ++i)
        slots[i].kind = allFxKinds()[i % allFxKinds().size()];

    return slots;
}

namespace
{

FxSlot makeSlot (FxKind kind, int amount)
{
    FxSlot slot;
    slot.kind = kind;
    slot.amount = amount;
    slot.enabled = true;
    return slot;
}

} // namespace

std::vector<FxPreset> fxPresets()
{
    return {
        { "Off", { } },
        { "Lo-Fi Tape", { makeSlot (FxKind::LowPass, 55), makeSlot (FxKind::Drive, 30),
                           makeSlot (FxKind::Chorus, 25) } },
        { "Dub Echo", { makeSlot (FxKind::HighPass, 35), makeSlot (FxKind::Delay, 65),
                         makeSlot (FxKind::Reverb, 45) } },
        { "Stutter Gate", { makeSlot (FxKind::Gate, 55), makeSlot (FxKind::Delay, 40) } },
        { "Wide Chorus", { makeSlot (FxKind::Chorus, 70), makeSlot (FxKind::Reverb, 35) } },
        { "Telephone", { makeSlot (FxKind::HighPass, 70), makeSlot (FxKind::LowPass, 30),
                          makeSlot (FxKind::Drive, 40) } }
    };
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
        return fail ("the effect rack holds at most six slots");

    for (const auto& slot : chain.slots)
        if (slot.amount < kMinAmount || slot.amount > kMaxAmount)
            return fail ("effect amount must be between 0 and 100");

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
                applyDrive (result, amount);
                break;

            case FxKind::Chorus:
                applyChorus (result, amount);
                break;

            case FxKind::Delay:
                applyDelay (result, amount, bpm);
                break;

            case FxKind::Reverb:
                applyReverb (result, amount);
                break;

            case FxKind::Gate:
                applyGate (result, amount, bpm);
                break;

            case FxKind::Stutter:
                applyStutter (result, amount, bpm);
                break;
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

} // namespace vortex::fx
