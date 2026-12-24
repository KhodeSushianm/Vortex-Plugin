#include "Plugin/PluginProcessor.h"
#include "Plugin/PluginEditor.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

VortexAudioProcessor::VortexAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false))
{
}

void VortexAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    hostSampleRate.store (sampleRate, std::memory_order_relaxed);
    previewPlayer.prepare (sampleRate);

    const auto capacity = juce::jmax (1, static_cast<int> (std::ceil (sampleRate * kMaxRecordSeconds)));
    recordingLeft.assign (static_cast<size_t> (capacity), 0.0f);
    recordingRight.assign (static_cast<size_t> (capacity), 0.0f);
    recordingCapacity.store (capacity, std::memory_order_relaxed);
    recordingWriteFrame.store (0, std::memory_order_relaxed);
    recordingArmed.store (false, std::memory_order_relaxed);
    recordingActive.store (false, std::memory_order_relaxed);
    recordingSampleRate.store (sampleRate, std::memory_order_relaxed);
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
    // The sidechain input is optional: hosts that do not route audio to it keep
    // a disabled input bus, and the instrument still loads. Only the one
    // sidechain bus exists, so any layout with more inputs is rejected.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()
        || layouts.inputBuses.size() > 1)
        return false;

    if (layouts.inputBuses.isEmpty())
        return true;

    const auto sidechain = layouts.inputBuses.getReference (0);
    return sidechain.isDisabled()
        || sidechain == juce::AudioChannelSet::mono()
        || sidechain == juce::AudioChannelSet::stereo();
}

void VortexAudioProcessor::armRecording() noexcept
{
    recordingWriteFrame.store (0, std::memory_order_relaxed);
    recordingActive.store (false, std::memory_order_relaxed);
    recordingArmed.store (true, std::memory_order_release);
}

void VortexAudioProcessor::disarmRecording() noexcept
{
    recordingArmed.store (false, std::memory_order_release);
}

bool VortexAudioProcessor::copyRecording (vortex::AudioClip& output) const
{
    const auto frames = recordingWriteFrame.load (std::memory_order_acquire);
    const auto rate = recordingSampleRate.load (std::memory_order_relaxed);

    if (recordingActive.load (std::memory_order_acquire) || frames <= 0 || rate <= 0.0)
        return false;

    if (frames > static_cast<int> (recordingLeft.size()))
        return false;

    output = vortex::AudioClip::silent (2, frames, rate);

    for (int64_t i = 0; i < frames; ++i)
    {
        output.getWrite (0)[i] = recordingLeft[static_cast<size_t> (i)];
        output.getWrite (1)[i] = recordingRight[static_cast<size_t> (i)];
    }

    return true;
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

    // The process buffer holds the input buses first and the output buses after
    // them. The sidechain bus is optional, so always address the output bus by
    // index instead of assuming that channels 0 and 1 are the output.
    auto outputBus = getBusBuffer (buffer, false, 0);
    const auto bufferNumSamples = buffer.getNumSamples();

    // The preview player zero-fills every channel it renders (up to two) at
    // the start of each block, so clearing those here would double the memset
    // on the audio thread for the common stereo case. Hosts that provide more
    // channels than the preview writes are cleared explicitly instead.
    constexpr int previewChannels = 2;

    if (outputBus.getNumChannels() > previewChannels)
        for (int channel = previewChannels; channel < outputBus.getNumChannels(); ++channel)
            outputBus.clear (channel, 0, bufferNumSamples);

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

    // Capture the sidechain input into the take buffer. The buffer is allocated
    // in prepareToPlay, so this block never allocates.
    if (recordingArmed.load (std::memory_order_acquire))
    {
        recordingActive.store (true, std::memory_order_release);

        const auto input = getBusBuffer (buffer, true, 0);
        const int writeFrame = recordingWriteFrame.load (std::memory_order_relaxed);
        const int capacity = recordingCapacity.load (std::memory_order_relaxed);
        const int frames = input.getNumChannels() > 0
                               ? juce::jmin (input.getNumSamples(), capacity - writeFrame)
                               : 0;

        if (frames > 0)
        {
            const float* left = input.getReadPointer (0);
            const float* right = input.getNumChannels() > 1 ? input.getReadPointer (1) : left;
            auto* destinationL = recordingLeft.data() + writeFrame;
            auto* destinationR = recordingRight.data() + writeFrame;

            for (int i = 0; i < frames; ++i)
            {
                destinationL[i] = left[i];
                destinationR[i] = right[i];
            }

            recordingWriteFrame.store (writeFrame + frames, std::memory_order_release);

            if (writeFrame + frames >= capacity)
                recordingArmed.store (false, std::memory_order_release);
        }

        recordingActive.store (false, std::memory_order_release);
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

    const auto numSamples = outputBus.getNumSamples();
    const auto numChannels = std::min (2, outputBus.getNumChannels());

    float* outputs[2] = { nullptr, nullptr };

    if (numChannels > 0)
        outputs[0] = outputBus.getWritePointer (0);

    if (numChannels > 1)
        outputs[1] = outputBus.getWritePointer (1);

    const auto renderInfo = previewPlayer.render (previewActiveClip,
                                                  transport,
                                                  previewEnabled.load (std::memory_order_relaxed),
                                                  outputs,
                                                  numChannels,
                                                  numSamples);

    // Strip output level from the bottom bar. A unity gain skips the multiply.
    const float gain = outputGain.load (std::memory_order_relaxed);

    if (std::abs (gain - 1.0f) > 0.0001f)
        for (int channel = 0; channel < numChannels; ++channel)
            if (outputs[channel] != nullptr)
                juce::FloatVectorOperations::multiply (outputs[channel], gain, numSamples);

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
    {
        const juce::ScopedLock lock (stateLock);
        sessionState = state;
    }

    setOutputGain (state.outputGain);
}

void VortexAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto state = getSessionState();

    juce::XmlElement xml ("VortexState");
    xml.setAttribute ("version", 10);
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
    xml.setAttribute ("fxPresetIndex", state.fxPresetIndex);
    xml.setAttribute ("chopFadeMs", state.chopFadeMs);
    xml.setAttribute ("fxMixPercent", state.fxMixPercent);
    xml.setAttribute ("outputGain", static_cast<double> (state.outputGain));
    xml.setAttribute ("chopLengthMode", state.chopLengthMode);
    xml.setAttribute ("transientSensitivity", state.transientSensitivity);
    xml.setAttribute ("fxBypassAll", state.fxBypassAll);
    xml.setAttribute ("fxCollapseUnused", state.fxCollapseUnused);
    xml.setAttribute ("fxOnly", state.fxOnly);
    xml.setAttribute ("includeFxTail", state.includeFxTail);
    xml.setAttribute ("masterHpHz", state.masterHpHz);
    xml.setAttribute ("masterLpHz", state.masterLpHz);

    if (! state.fxSlots.empty())
    {
        auto* fxXml = xml.createNewChildElement ("Fx");

        for (const auto& slot : state.fxSlots)
        {
            auto* slotXml = fxXml->createNewChildElement ("Slot");
            slotXml->setAttribute ("kind", vortex::fx::fxKindKey (slot.kind));
            slotXml->setAttribute ("amount", slot.amount);
            slotXml->setAttribute ("variant", slot.variant);
            slotXml->setAttribute ("tone", slot.tone);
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

    // Preset browser favourites and user presets (version 9), plus per-slot
    // Tone on every effect slot (version 10).
    if (! state.favouriteFxPresets.isEmpty() || ! state.favouriteChopPresets.isEmpty())
    {
        auto* favouritesXml = xml.createNewChildElement ("Favourites");

        for (const auto& name : state.favouriteFxPresets)
        {
            auto* favXml = favouritesXml->createNewChildElement ("Fx");
            favXml->setAttribute ("name", name);
        }

        for (const auto& name : state.favouriteChopPresets)
        {
            auto* favXml = favouritesXml->createNewChildElement ("Chop");
            favXml->setAttribute ("name", name);
        }
    }

    if (! state.userFxPresets.empty())
    {
        auto* presetsXml = xml.createNewChildElement ("UserFxPresets");

        for (const auto& preset : state.userFxPresets)
        {
            auto* presetXml = presetsXml->createNewChildElement ("Preset");
            presetXml->setAttribute ("name", preset.name);

            for (const auto& slot : preset.slots)
            {
                auto* slotXml = presetXml->createNewChildElement ("Slot");
                slotXml->setAttribute ("kind", vortex::fx::fxKindKey (slot.kind));
                slotXml->setAttribute ("amount", slot.amount);
                slotXml->setAttribute ("variant", slot.variant);
                slotXml->setAttribute ("tone", slot.tone);
                slotXml->setAttribute ("enabled", slot.enabled ? 1 : 0);
            }
        }
    }

    if (! state.userChopPresets.empty())
    {
        auto* presetsXml = xml.createNewChildElement ("UserChopPresets");

        for (const auto& preset : state.userChopPresets)
        {
            auto* presetXml = presetsXml->createNewChildElement ("Preset");
            presetXml->setAttribute ("name", preset.name);

            for (const auto& edit : preset.edits)
            {
                auto* chopXml = presetXml->createNewChildElement ("Chop");
                chopXml->setAttribute ("slice", edit.sliceIndex);
                chopXml->setAttribute ("pitch", edit.pitchSemitones);
                chopXml->setAttribute ("repeat", edit.repeat);
                chopXml->setAttribute ("reverse", edit.reverse ? 1 : 0);
                chopXml->setAttribute ("muted", edit.muted ? 1 : 0);
            }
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
    state.slicesPerBar = (savedSlices == 1 || savedSlices == 2 || savedSlices == 4
                          || savedSlices == 8 || savedSlices == 16)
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
    state.chopSlicesPerBar = (savedChopSlices == 1 || savedChopSlices == 2 || savedChopSlices == 4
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
            slot.variant = juce::jlimit (0, std::max (0, vortex::fx::fxVariantCount (slot.kind) - 1),
                                         slotXml->getIntAttribute ("variant", 0));
            slot.tone = juce::jlimit (vortex::fx::kMinTone, vortex::fx::kMaxTone,
                                      slotXml->getIntAttribute ("tone", vortex::fx::kMaxTone));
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

    // Preset browser favourites and user presets (version 9+).
    if (const auto* favouritesXml = xml->getChildByName ("Favourites"))
    {
        for (int i = 0; i < favouritesXml->getNumChildElements(); ++i)
        {
            const auto* favXml = favouritesXml->getChildElement (i);

            if (favXml == nullptr)
                continue;

            const auto name = favXml->getStringAttribute ("name").trim().substring (0, 60);

            if (name.isEmpty())
                continue;

            if (favXml->hasTagName ("Fx"))
            {
                if (! state.favouriteFxPresets.contains (name) && state.favouriteFxPresets.size() < 256)
                    state.favouriteFxPresets.add (name);
            }
            else if (favXml->hasTagName ("Chop"))
            {
                if (! state.favouriteChopPresets.contains (name) && state.favouriteChopPresets.size() < 256)
                    state.favouriteChopPresets.add (name);
            }
        }
    }

    if (const auto* presetsXml = xml->getChildByName ("UserFxPresets"))
    {
        for (int i = 0; i < presetsXml->getNumChildElements()
                        && static_cast<int> (state.userFxPresets.size()) < 64; ++i)
        {
            const auto* presetXml = presetsXml->getChildElement (i);

            if (presetXml == nullptr || ! presetXml->hasTagName ("Preset"))
                continue;

            SessionState::UserFxPreset preset;
            preset.name = presetXml->getStringAttribute ("name").trim().substring (0, 60);

            if (preset.name.isEmpty())
                continue;

            for (int s = 0; s < presetXml->getNumChildElements()
                            && static_cast<int> (preset.slots.size()) < vortex::fx::kMaxSlots; ++s)
            {
                const auto* slotXml = presetXml->getChildElement (s);

                if (slotXml == nullptr || ! slotXml->hasTagName ("Slot"))
                    continue;

                vortex::fx::FxSlot slot;

                if (! vortex::fx::fxKindFromKey (slotXml->getStringAttribute ("kind").toStdString(), slot.kind))
                    continue;

                slot.amount = juce::jlimit (vortex::fx::kMinAmount, vortex::fx::kMaxAmount,
                                            slotXml->getIntAttribute ("amount", 50));
                slot.variant = juce::jlimit (0, std::max (0, vortex::fx::fxVariantCount (slot.kind) - 1),
                                             slotXml->getIntAttribute ("variant", 0));
                slot.tone = juce::jlimit (vortex::fx::kMinTone, vortex::fx::kMaxTone,
                                          slotXml->getIntAttribute ("tone", vortex::fx::kMaxTone));
                slot.enabled = slotXml->getIntAttribute ("enabled", 0) != 0;
                preset.slots.push_back (slot);
            }

            if (! preset.slots.empty())
            {
                vortex::fx::FxChain chain;
                chain.slots = preset.slots;

                if (vortex::fx::validateChain (chain))
                    state.userFxPresets.push_back (std::move (preset));
            }
        }
    }

    if (const auto* presetsXml = xml->getChildByName ("UserChopPresets"))
    {
        for (int i = 0; i < presetsXml->getNumChildElements()
                        && static_cast<int> (state.userChopPresets.size()) < 64; ++i)
        {
            const auto* presetXml = presetsXml->getChildElement (i);

            if (presetXml == nullptr || ! presetXml->hasTagName ("Preset"))
                continue;

            SessionState::UserChopPreset preset;
            preset.name = presetXml->getStringAttribute ("name").trim().substring (0, 60);

            if (preset.name.isEmpty())
                continue;

            for (int c = 0; c < presetXml->getNumChildElements()
                            && preset.edits.size() < 256; ++c)
            {
                const auto* chopXml = presetXml->getChildElement (c);

                if (chopXml == nullptr || ! chopXml->hasTagName ("Chop"))
                    continue;

                vortex::chops::ChopEdit edit;
                edit.sliceIndex = juce::jmax (vortex::chops::kEmptySlice,
                                              chopXml->getIntAttribute ("slice", vortex::chops::kEmptySlice));
                edit.pitchSemitones = juce::jlimit (vortex::chops::kMinPitchSemitones,
                                                    vortex::chops::kMaxPitchSemitones,
                                                    chopXml->getIntAttribute ("pitch", 0));
                edit.repeat = juce::jlimit (1, vortex::chops::kMaxRepeat,
                                            chopXml->getIntAttribute ("repeat", 1));
                edit.reverse = chopXml->getIntAttribute ("reverse", 0) != 0;
                edit.muted = chopXml->getIntAttribute ("muted", 0) != 0;
                preset.edits.push_back (edit);
            }

            if (! preset.edits.empty())
                state.userChopPresets.push_back (std::move (preset));
        }
    }

    // Strip settings (version 6+), extended with fade and FX mix in version 7.
    const double savedPreset = static_cast<double> (xml->getIntAttribute ("fxPresetIndex", 0));
    const int maxFxPresetIndex = std::max (0, static_cast<int> (vortex::fx::fxPresets().size()) - 1);
    state.fxPresetIndex = juce::jlimit (-1, maxFxPresetIndex, static_cast<int> (savedPreset));
    const double savedFade = xml->getDoubleAttribute ("chopFadeMs", 3.0);
    state.chopFadeMs = (std::isfinite (savedFade) && savedFade >= 0.0 && savedFade <= 20.0) ? savedFade : 3.0;
    state.fxMixPercent = juce::jlimit (0, 100, xml->getIntAttribute ("fxMixPercent", 100));
    state.outputGain = static_cast<float> (juce::jlimit (0.0, 4.0, xml->getDoubleAttribute ("outputGain", 1.0)));

    // Version 8: chop length/transient slicing and FX global controls.
    state.chopLengthMode = juce::jlimit (-1, 5, xml->getIntAttribute ("chopLengthMode", -1));
    state.transientSensitivity = juce::jlimit (0, 100, xml->getIntAttribute ("transientSensitivity", 50));
    state.fxBypassAll = xml->getBoolAttribute ("fxBypassAll", false);
    state.fxCollapseUnused = xml->getBoolAttribute ("fxCollapseUnused", false);
    state.fxOnly = xml->getBoolAttribute ("fxOnly", false);
    state.includeFxTail = xml->getBoolAttribute ("includeFxTail", false);

    const double savedHp = xml->getDoubleAttribute ("masterHpHz", 20.0);
    const double savedLp = xml->getDoubleAttribute ("masterLpHz", 20000.0);
    state.masterHpHz = (std::isfinite (savedHp) && savedHp >= 20.0 && savedHp <= 20000.0) ? savedHp : 20.0;
    state.masterLpHz = (std::isfinite (savedLp) && savedLp >= 100.0 && savedLp <= 20000.0) ? savedLp : 20000.0;

    if (state.masterHpHz >= state.masterLpHz)
    {
        state.masterHpHz = 20.0;
        state.masterLpHz = 20000.0;
    }

    setSessionState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VortexAudioProcessor();
}
