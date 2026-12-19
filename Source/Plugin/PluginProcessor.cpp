#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"

#include "Core/TestTone.h"

#include <cmath>

VortexAudioProcessor::VortexAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void VortexAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    hostSampleRate.store (sampleRate, std::memory_order_relaxed);
    clickDecay = std::exp (-1.0 / (0.05 * std::max (1.0, sampleRate)));
    lastBeatPos = 0.0;
    lastBeatIndex = -1;
    clickEnv = 0.0;
    clickPhase = 0.0;
    clickFreq = 880.0;
}

void VortexAudioProcessor::releaseResources()
{
    hostPlaying.store (false, std::memory_order_relaxed);
}

bool VortexAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet().isDisabled();
}

void VortexAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    midiMessages.clear();

    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    bool playing = false;
    bool haveBpm = false;
    double bpm = 120.0;
    double ppqStart = 0.0;
    int beatsPerBar = 4;

    if (auto* playHead = getPlayHead())
    {
        if (const auto pos = playHead->getPosition())
        {
            playing = pos->getIsPlaying();

            if (const auto bpmOpt = pos->getBpm())
            {
                if (std::isfinite (*bpmOpt) && *bpmOpt > 1.0 && *bpmOpt < 1000.0)
                {
                    bpm = *bpmOpt;
                    haveBpm = true;
                }
            }

            if (const auto ppqOpt = pos->getPpqPosition())
                ppqStart = *ppqOpt;

            if (const auto tsOpt = pos->getTimeSignature())
                beatsPerBar = juce::jmax (1, tsOpt->numerator);
        }
    }

    const bool wasPlaying = hostPlaying.load (std::memory_order_relaxed);

    hostPlaying.store (playing && haveBpm, std::memory_order_relaxed);
    hostHasTempo.store (haveBpm, std::memory_order_relaxed);

    if (haveBpm)
        hostBpm.store (bpm, std::memory_order_relaxed);

    if (! playing || ! haveBpm)
    {
        lastBeatIndex = -1;
        lastBeatPos = 0.0;
        clickEnv = 0.0;
        clickPhase = 0.0;
        return;
    }

    // Starting the transport mid-bar must not fire a click on the first sample:
    // seed the beat index from the playhead so the first click lands on a beat.
    if (! wasPlaying)
    {
        const auto nearestBeat = std::round (ppqStart);
        lastBeatIndex = std::abs (ppqStart - nearestBeat) < 1.0e-6
                            ? static_cast<int> (nearestBeat) - 1
                            : static_cast<int> (std::floor (ppqStart));
    }

    const double sr = std::max (1.0, hostSampleRate.load (std::memory_order_relaxed));
    const double beatInc = bpm / (60.0 * sr);

    double beatPos = ppqStart;
    int lastIdx = lastBeatIndex;
    double env = clickEnv;
    double phase = clickPhase;
    double freq = clickFreq;

    for (int i = 0; i < numSamples; ++i)
    {
        const int beatIdx = static_cast<int> (std::floor (beatPos));

        if (beatIdx != lastIdx)
        {
            lastIdx = beatIdx;
            env = 1.0;
            phase = 0.0;
            const int inBar = ((beatIdx % beatsPerBar) + beatsPerBar) % beatsPerBar;
            freq = (inBar == 0) ? 1174.66 : 880.0;
        }

        const float s = static_cast<float> (0.35 * env * std::sin (phase));

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.addSample (ch, i, s);

        phase += juce::MathConstants<double>::twoPi * freq / sr;
        env *= clickDecay;
        beatPos += beatInc;
    }

    lastBeatPos = beatPos;
    lastBeatIndex = lastIdx;
    clickEnv = env;
    clickPhase = phase;
    clickFreq = freq;
}

juce::AudioProcessorEditor* VortexAudioProcessor::createEditor()
{
    return new VortexAudioProcessorEditor (*this);
}

juce::AudioBuffer<float> VortexAudioProcessor::renderTestLoop (int bars) const
{
    return vortex::audio::renderClickLoop (bars,
                                           getHostBpm(),
                                           getHostSampleRate(),
                                           4);
}

VortexAudioProcessor::SessionState VortexAudioProcessor::getSessionState() const
{
    const juce::ScopedLock lock (stateLock);
    return sessionState;
}

void VortexAudioProcessor::setSessionState (const SessionState& state)
{
    const juce::ScopedLock lock (stateLock);
    sessionState = state;
}

void VortexAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto state = getSessionState();

    juce::XmlElement xml ("VortexState");
    xml.setAttribute ("version", 2);
    xml.setAttribute ("samplePath", state.samplePath);
    xml.setAttribute ("bars", state.bars);
    xml.setAttribute ("slicesPerBar", state.slicesPerBar);
    xml.setAttribute ("manualSourceBpm", state.manualSourceBpm);
    copyXmlToBinary (xml, destData);
}

void VortexAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));

    if (xml == nullptr || ! xml->hasTagName ("VortexState"))
        return;

    // Version 1 saved the host tempo, which is owned by the DAW - never restore
    // that. Only the plugin's own session settings are persisted.
    SessionState state;
    state.samplePath = xml->getStringAttribute ("samplePath");
    state.bars = juce::jlimit (1, 16, xml->getIntAttribute ("bars", 4));
    state.slicesPerBar = juce::jlimit (2, 16, xml->getIntAttribute ("slicesPerBar", 8));
    state.manualSourceBpm = juce::jlimit (0.0, 300.0, xml->getDoubleAttribute ("manualSourceBpm", 0.0));

    setSessionState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VortexAudioProcessor();
}