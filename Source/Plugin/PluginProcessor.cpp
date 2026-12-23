#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

VortexAudioProcessor::VortexAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void VortexAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    hostSampleRate.store (sampleRate, std::memory_order_relaxed);
    previewPlayer.prepare (sampleRate);
    previewPhase.store (-1.0f, std::memory_order_relaxed);
    previewAudible.store (false, std::memory_order_relaxed);
}

void VortexAudioProcessor::releaseResources()
{
    hostPlaying.store (false, std::memory_order_relaxed);
    previewPlayer.reset();
    previewPhase.store (-1.0f, std::memory_order_relaxed);
    previewAudible.store (false, std::memory_order_relaxed);
}

bool VortexAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet().isDisabled();
}

void VortexAudioProcessor::installPreviewClip (const vortex::AudioClip* clip, std::uint64_t generation) noexcept
{
    // Publish the pointer before the generation: the audio thread reads the
    // generation with acquire ordering and only then loads the clip pointer.
    previewIncomingClip.store (clip, std::memory_order_relaxed);
    previewIncomingGeneration.store (generation, std::memory_order_release);
}

void VortexAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    midiMessages.clear();

    const auto bufferChannelCount = buffer.getNumChannels();
    const auto bufferNumSamples = buffer.getNumSamples();

    // The preview player zero-fills every channel it renders (up to two) at
    // the start of each block, so clearing those here would double the memset
    // on the audio thread for the common stereo case. Hosts that provide more
    // channels than the preview writes are cleared explicitly instead.
    constexpr int previewChannels = 2;

    if (bufferChannelCount > previewChannels)
        for (int channel = previewChannels; channel < bufferChannelCount; ++channel)
            buffer.clear (channel, 0, bufferNumSamples);

    bool playing = false;
    bool haveBpm = false;
    bool hasPpq = false;
    bool hasTimeSamples = false;
    double bpm = 120.0;
    double ppq = 0.0;
    double timeSamples = 0.0;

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

            if (const auto ppqOpt = pos->getPpqPosition())
            {
                if (std::isfinite (*ppqOpt))
                {
                    ppq = *ppqOpt;
                    hasPpq = true;
                }
            }

            if (const auto samplesOpt = pos->getTimeInSamples())
            {
                timeSamples = static_cast<double> (*samplesOpt);
                hasTimeSamples = true;
            }
        }
    }

    hostPlaying.store (playing && haveBpm, std::memory_order_relaxed);
    hostHasTempo.store (haveBpm, std::memory_order_relaxed);

    if (haveBpm)
        hostBpm.store (bpm, std::memory_order_relaxed);

    // Lock-free pick-up of a clip published by the editor.
    const auto incomingGeneration = previewIncomingGeneration.load (std::memory_order_acquire);

    if (incomingGeneration != previewActiveGeneration)
    {
        previewActiveClip = previewIncomingClip.load (std::memory_order_relaxed);
        previewActiveGeneration = incomingGeneration;
    }

    vortex::preview::HostTransport transport;
    transport.playing = playing;
    transport.hasBpm = haveBpm;
    transport.bpm = bpm;
    transport.hasPpq = hasPpq;
    transport.ppq = ppq;
    transport.hasTimeSamples = hasTimeSamples;
    transport.timeSamples = timeSamples;

    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = std::min (2, buffer.getNumChannels());

    float* outputs[2] = { nullptr, nullptr };

    if (numChannels > 0)
        outputs[0] = buffer.getWritePointer (0);

    if (numChannels > 1)
        outputs[1] = buffer.getWritePointer (1);

    const auto renderInfo = previewPlayer.render (previewActiveClip,
                                                  transport,
                                                  previewEnabled.load (std::memory_order_relaxed),
                                                  outputs,
                                                  numChannels,
                                                  numSamples);

    previewPhase.store (renderInfo.audible ? renderInfo.phase : -1.0f, std::memory_order_relaxed);
    previewAudible.store (renderInfo.audible, std::memory_order_relaxed);

    // Tell the editor this generation is no longer referenced by the audio thread.
    previewAckedGeneration.store (previewActiveGeneration, std::memory_order_release);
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
    xml.setAttribute ("version", 5);
    xml.setAttribute ("samplePath", state.samplePath);
    xml.setAttribute ("bars", state.bars);
    xml.setAttribute ("slicesPerBar", state.slicesPerBar);
    xml.setAttribute ("manualSourceBpm", state.manualSourceBpm);
    xml.setAttribute ("transposeSemitones", state.transposeSemitones);
    xml.setAttribute ("variationStyle", state.variationStyle);
    xml.setAttribute ("variationSeed", static_cast<int> (state.variationSeed));
    xml.setAttribute ("renderFolderPath", state.renderFolderPath);
    xml.setAttribute ("reduceMotion", state.reduceMotion);
    xml.setAttribute ("chopsMode", state.chopsMode);
    xml.setAttribute ("chopBars", state.chopBars);
    xml.setAttribute ("chopSlicesPerBar", state.chopSlicesPerBar);
    xml.setAttribute ("chopTransposeSemitones", state.chopTransposeSemitones);
    xml.setAttribute ("chopSourceBpm", state.chopSourceBpm);
    xml.setAttribute ("chopTargetBpm", state.chopTargetBpm);
    xml.setAttribute ("fxMode", state.fxMode);

    if (! state.fxSlots.empty())
    {
        auto* fxXml = xml.createNewChildElement ("Fx");

        for (const auto& slot : state.fxSlots)
        {
            auto* slotXml = fxXml->createNewChildElement ("Slot");
            slotXml->setAttribute ("kind", vortex::fx::fxKindKey (slot.kind));
            slotXml->setAttribute ("amount", slot.amount);
            slotXml->setAttribute ("enabled", slot.enabled ? 1 : 0);
        }
    }

    if (! state.chopEdits.empty())
    {
        auto* chopsXml = xml.createNewChildElement ("Chops");

        for (const auto& edit : state.chopEdits)
        {
            auto* chopXml = chopsXml->createNewChildElement ("Chop");
            chopXml->setAttribute ("slice", edit.sliceIndex);
            chopXml->setAttribute ("pitch", edit.pitchSemitones);
            chopXml->setAttribute ("repeat", edit.repeat);
            chopXml->setAttribute ("reverse", edit.reverse ? 1 : 0);
            chopXml->setAttribute ("muted", edit.muted ? 1 : 0);
        }
    }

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

    const double savedManualBpm = xml->getDoubleAttribute ("manualSourceBpm", 0.0);
    state.manualSourceBpm = vortex::tempo::isValidSourceBpm (savedManualBpm) ? savedManualBpm : 0.0;
    state.transposeSemitones = juce::jlimit (-24, 24, xml->getIntAttribute ("transposeSemitones", 0));
    state.variationStyle = juce::jlimit (0, 6, xml->getIntAttribute ("variationStyle", 0));

    const int savedSeed = xml->getIntAttribute ("variationSeed", 1);
    state.variationSeed = savedSeed <= 0 ? 1u : static_cast<std::uint32_t> (savedSeed);

    const auto savedFolderPath = xml->getStringAttribute ("renderFolderPath");
    state.renderFolderPath = (savedFolderPath.isNotEmpty() && juce::File::isAbsolutePath (savedFolderPath))
                                 ? juce::File (savedFolderPath).getFullPathName()
                                 : juce::String();
    state.reduceMotion = xml->getBoolAttribute ("reduceMotion", false);

    // Chops state (version 4+). Older sessions simply have no chops data and
    // load with Chops mode off and default chops once the loop is rendered.
    state.chopsMode = xml->getBoolAttribute ("chopsMode", false);

    const int savedChopBars = xml->getIntAttribute ("chopBars", 0);
    state.chopBars = (savedChopBars == 1 || savedChopBars == 2 || savedChopBars == 4
                      || savedChopBars == 8 || savedChopBars == 16)
                         ? savedChopBars
                         : 0;

    const int savedChopSlices = xml->getIntAttribute ("chopSlicesPerBar", 0);
    state.chopSlicesPerBar = (savedChopSlices == 2 || savedChopSlices == 4
                              || savedChopSlices == 8 || savedChopSlices == 16)
                                 ? savedChopSlices
                                 : 0;

    state.chopTransposeSemitones = juce::jlimit (-24, 24, xml->getIntAttribute ("chopTransposeSemitones", 0));

    const double savedChopSourceBpm = xml->getDoubleAttribute ("chopSourceBpm", 0.0);
    const double savedChopTargetBpm = xml->getDoubleAttribute ("chopTargetBpm", 0.0);
    state.chopSourceBpm = (std::isfinite (savedChopSourceBpm) && savedChopSourceBpm >= 0.0 && savedChopSourceBpm <= 1000.0)
                              ? savedChopSourceBpm
                              : 0.0;
    state.chopTargetBpm = (std::isfinite (savedChopTargetBpm) && savedChopTargetBpm >= 0.0 && savedChopTargetBpm <= 1000.0)
                              ? savedChopTargetBpm
                              : 0.0;

    state.fxMode = xml->getIntAttribute ("fxMode", 0) != 0;

    if (const auto* fxXml = xml->getChildByName ("Fx"))
    {
        for (int i = 0; i < fxXml->getNumChildElements()
                        && static_cast<int> (state.fxSlots.size()) < vortex::fx::kMaxSlots; ++i)
        {
            const auto* slotXml = fxXml->getChildElement (i);

            if (slotXml == nullptr || ! slotXml->hasTagName ("Slot"))
                continue;

            vortex::fx::FxSlot slot;

            if (! vortex::fx::fxKindFromKey (slotXml->getStringAttribute ("kind").toStdString(), slot.kind))
                continue;

            slot.amount = juce::jlimit (vortex::fx::kMinAmount, vortex::fx::kMaxAmount,
                                        slotXml->getIntAttribute ("amount", 50));
            slot.enabled = slotXml->getIntAttribute ("enabled", 0) != 0;
            state.fxSlots.push_back (slot);
        }
    }

    if (const auto* chopsXml = xml->getChildByName ("Chops"))
    {
        for (int i = 0; i < chopsXml->getNumChildElements() && state.chopEdits.size() < 256; ++i)
        {
            const auto* chopXml = chopsXml->getChildElement (i);

            if (chopXml == nullptr || ! chopXml->hasTagName ("Chop") || ! chopXml->hasAttribute ("slice"))
                continue;

            vortex::chops::ChopEdit edit;
            // -1 stores an empty slot; the range above the slice count is
            // rejected later by validateChops against the rendered plan.
            edit.sliceIndex = juce::jmax (vortex::chops::kEmptySlice,
                                          chopXml->getIntAttribute ("slice", vortex::chops::kEmptySlice));

            edit.pitchSemitones = juce::jlimit (vortex::chops::kMinPitchSemitones,
                                                vortex::chops::kMaxPitchSemitones,
                                                chopXml->getIntAttribute ("pitch", 0));
            edit.repeat = juce::jlimit (1, vortex::chops::kMaxRepeat,
                                        chopXml->getIntAttribute ("repeat", 1));
            edit.reverse = chopXml->getIntAttribute ("reverse", 0) != 0;
            edit.muted = chopXml->getIntAttribute ("muted", 0) != 0;
            state.chopEdits.push_back (edit);
        }
    }

    setSessionState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VortexAudioProcessor();
}
