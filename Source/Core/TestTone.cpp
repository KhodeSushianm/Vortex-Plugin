#include "Core/TestTone.h"
#include "Core/TempoMath.h"

#include <cmath>

namespace vortex::audio
{

juce::AudioBuffer<float> renderClickLoop (int bars, double bpm, double sampleRate, int beatsPerBar)
{
    const auto total = static_cast<int> (tempo::totalSamplesForBars (bars, bpm, sampleRate, beatsPerBar));

    juce::AudioBuffer<float> buffer (2, std::max (1, total));
    buffer.clear();

    const double beatLen = tempo::samplesPerBeat (bpm, sampleRate);

    if (beatLen <= 0.0)
        return buffer;

    const int clickLen = static_cast<int> (sampleRate * 0.09);
    const double decay = std::exp (-1.0 / (0.022 * sampleRate));

    for (int beat = 0; beat < bars * beatsPerBar; ++beat)
    {
        const int start = static_cast<int> (std::llround (beat * beatLen));

        if (start >= buffer.getNumSamples())
            break;

        const bool accent = (beat % beatsPerBar) == 0;
        const double freq = accent ? 1174.66 : 880.0;
        double phase = 0.0;
        double env = 1.0;

        for (int i = 0; i < clickLen && (start + i) < buffer.getNumSamples(); ++i)
        {
            const float s = static_cast<float> (0.38 * env * std::sin (phase));

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.addSample (ch, start + i, s);

            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            env *= decay;
        }
    }

    return buffer;
}

} // namespace vortex::audio
