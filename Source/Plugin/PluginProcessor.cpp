#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"

#include <cmath>
#include <cstdint>

VortexAudioProcessor::VortexAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void VortexAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    hostSampleRate.store (sampleRate, std::memory_order_relaxed);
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
    buffer.clear(); // silent until the Phase 3 synced preview exists

    bool playing = false;
    bool haveBpm = false;
    double bpm = 120.0;

    if (auto* playHeadPtr = getPlayHead())
    {
        if (const auto pos = playHeadPtr->getPosition())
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
        }
    }

    hostPlaying.store (playing && haveBpm, std::memory_order_relaxed);
    hostHasTempo.store (haveBpm, std::memory_order_relaxed);

    if (haveBpm)
        hostBpm.store (bpm, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* VortexAudioProcessor::createEditor()
{
    return new VortexAudioProcessorEditor (*this);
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
    xml.setAttribute ("version", 3);
    xml.setAttribute ("samplePath", state.samplePath);
    xml.setAttribute ("bars", state.bars);
    xml.setAttribute ("slicesPerBar", state.slicesPerBar);
    xml.setAttribute ("manualSourceBpm", state.manualSourceBpm);
    xml.setAttribute ("transposeSemitones", state.transposeSemitones);
    xml.setAttribute ("variationStyle", state.variationStyle);
    xml.setAttribute ("variationSeed", static_cast<int> (state.variationSeed));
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

    const int savedBars = xml->getIntAttribute ("bars", 4);
    state.bars = (savedBars == 1 || savedBars == 2 || savedBars == 4 || savedBars == 8 || savedBars == 16)
                     ? savedBars
                     : 4;

    const int savedSlices = xml->getIntAttribute ("slicesPerBar", 8);
    state.slicesPerBar = (savedSlices == 2 || savedSlices == 4 || savedSlices == 8 || savedSlices == 16)
                             ? savedSlices
                             : 8;

    state.manualSourceBpm = juce::jlimit (0.0, 300.0, xml->getDoubleAttribute ("manualSourceBpm", 0.0));
    state.transposeSemitones = juce::jlimit (-24, 24, xml->getIntAttribute ("transposeSemitones", 0));
    state.variationStyle = juce::jlimit (0, 6, xml->getIntAttribute ("variationStyle", 0));

    const int savedSeed = xml->getIntAttribute ("variationSeed", 1);
    state.variationSeed = savedSeed <= 0 ? 1u : static_cast<std::uint32_t> (savedSeed);

    setSessionState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VortexAudioProcessor();
}
