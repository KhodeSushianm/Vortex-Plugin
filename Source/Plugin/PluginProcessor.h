#pragma once

#include "Core/AudioClip.h"
#include "Core/Chops.h"
#include "Core/Fx.h"
#include "Core/PreviewPlayback.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>
#include <vector>

/**
    Vortex - melodic sampler / loop generator (VST3 instrument).

    The processor owns host-facing state (tempo, transport, session settings) and
    the synced in-plugin preview. All import/analyse/slice work lives in the
    offline engine (Core/OfflineEngine.h), which the editor runs on a worker
    thread; the editor publishes immutable rendered clips for auditioning.

    Preview handshake (lock-free, allocation-free on the audio thread):
      - The editor keeps ownership of every published AudioClip and writes the
        raw pointer first, then a monotonically increasing generation with
        release ordering (installPreviewClip).
      - processBlock() reads the generation with acquire ordering, picks up the
        new pointer when it changed, renders with Core/PreviewPlayback, and
        echoes the generation back (acknowledged generation) at the end of the
        block. The editor only frees retired clips whose generation has been
        acknowledged, so the audio thread never touches freed memory.
*/
class VortexAudioProcessor : public juce::AudioProcessor
{
public:
    VortexAudioProcessor();
    ~VortexAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Vortex"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** Settings the editor persists with the project. */
    struct SessionState
    {
        juce::String samplePath;
        int bars = 4;
        int slicesPerBar = 8;
        double manualSourceBpm = 0.0;
        int transposeSemitones = 0;   // -24..+24
        int variationStyle = 0;       // 0 = all styles, 1..6 = a specific style
        std::uint32_t variationSeed = 1;
        juce::String renderFolderPath; // empty = Documents/Vortex/Renders
        bool reduceMotion = false;      // stop the animated backdrop

        // Chops mode: the switch state plus the edited chop list. The signature
        // ties edits to the plan that produced them so a stale list is reset.
        bool chopsMode = false;
        std::vector<vortex::chops::ChopEdit> chopEdits;
        int chopBars = 0;
        int chopSlicesPerBar = 0;
        int chopTransposeSemitones = 0;
        double chopSourceBpm = 0.0;
        double chopTargetBpm = 0.0;

        // Effect rack applied to the rendered chop loop.
        bool fxMode = false;
        std::vector<vortex::fx::FxSlot> fxSlots;
        int fxPresetIndex = 0;
        // Preset browser: favourite names (per scope) and user-saved presets.
        struct UserFxPreset
        {
            juce::String name;
            std::vector<vortex::fx::FxSlot> slots;
        };
        struct UserChopPreset
        {
            juce::String name;
            std::vector<vortex::chops::ChopEdit> edits;
        };
        juce::StringArray favouriteFxPresets;
        juce::StringArray favouriteChopPresets;
        std::vector<UserFxPreset> userFxPresets;
        std::vector<UserChopPreset> userChopPresets;
        bool fxBypassAll = false;
        bool fxCollapseUnused = false;
        bool fxOnly = false;
        bool includeFxTail = false;
        double masterHpHz = 20.0;
        double masterLpHz = 20000.0;

        // Chop length: -1 keeps the Grid knob, 0..4 are 1/4 bar .. 4 bars and
        // 5 is transient slicing driven by transientSensitivity (0..100).
        int chopLengthMode = -1;
        int transientSensitivity = 50;

        // Strip settings shown in the bottom bar.
        double chopFadeMs = 3.0;
        int fxMixPercent = 100;
        float outputGain = 1.0f;
    };

    SessionState getSessionState() const;
    void setSessionState (const SessionState& state);

    // ---- UI accessors (thread-safe) ----
    double getHostBpm() const noexcept { return hostBpm.load (std::memory_order_relaxed); }
    double getHostSampleRate() const noexcept { return hostSampleRate.load (std::memory_order_relaxed); }
    bool isHostPlaying() const noexcept { return hostPlaying.load (std::memory_order_relaxed); }
    bool hasHostTempo() const noexcept { return hostHasTempo.load (std::memory_order_relaxed); }

    // ---- Synced preview hosting ----
    /** Publishes a rendered clip (may be null) owned by the caller until the generation is acknowledged. */
    void installPreviewClip (const vortex::AudioClip* clip, std::uint64_t generation) noexcept;
    std::uint64_t getAcknowledgedPreviewGeneration() const noexcept
    {
        return previewAckedGeneration.load (std::memory_order_acquire);
    }

    // ---- DAW input capture (sidechain bus) ----
    /** Starts a new take from the sidechain input. Safe to call from the message thread. */
    void armRecording() noexcept;
    /** Stops the take. The audio thread may finish one block before it stops writing. */
    void disarmRecording() noexcept;
    bool isRecordingArmed() const noexcept { return recordingArmed.load (std::memory_order_relaxed); }
    bool isRecordingActive() const noexcept { return recordingActive.load (std::memory_order_acquire); }
    int getRecordingFrames() const noexcept { return recordingWriteFrame.load (std::memory_order_relaxed); }
    int getRecordingCapacityFrames() const noexcept { return recordingCapacity.load (std::memory_order_relaxed); }
    /** Copies a stopped take. Returns false when no audio was captured. */
    bool copyRecording (vortex::AudioClip& output) const;

    /** Output level of the whole plugin, 0..4 (linear gain). */
    void setOutputGain (float gain) noexcept
    {
        outputGain.store (juce::jlimit (0.0f, 4.0f, gain), std::memory_order_relaxed);
    }
    float getOutputGain() const noexcept { return outputGain.load (std::memory_order_relaxed); }

    /** Arms or stops the preview; stopping fades out over ~8 ms while keeping the clip installed. */
    void setPreviewEnabled (bool shouldPlay) noexcept { previewEnabled.store (shouldPlay, std::memory_order_relaxed); }
    bool isPreviewEnabled() const noexcept { return previewEnabled.load (std::memory_order_relaxed); }
    bool isPreviewAudible() const noexcept { return previewAudible.load (std::memory_order_relaxed); }
    float getPreviewPhase() const noexcept { return previewPhase.load (std::memory_order_relaxed); }

private:
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<double> hostSampleRate { 48000.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> hostHasTempo { false };

    // Preview handshake (see class comment).
    std::atomic<const vortex::AudioClip*> previewIncomingClip { nullptr };
    std::atomic<std::uint64_t> previewIncomingGeneration { 0 };
    std::atomic<std::uint64_t> previewAckedGeneration { 0 };
    std::atomic<bool> previewEnabled { false };
    std::atomic<bool> previewAudible { false };
    std::atomic<float> previewPhase { -1.0f };
    std::atomic<float> outputGain { 1.0f };

    // DAW input capture. The audio thread only writes into a buffer that was
    // allocated in prepareToPlay; the editor copies it after the take stops.
    static constexpr int kMaxRecordSeconds = 60;
    std::vector<float> recordingLeft;
    std::vector<float> recordingRight;
    std::atomic<int> recordingCapacity { 0 };
    std::atomic<int> recordingWriteFrame { 0 };
    std::atomic<bool> recordingArmed { false };
    std::atomic<bool> recordingActive { false };
    std::atomic<double> recordingSampleRate { 48000.0 };

    // Audio-thread-only preview state.
    vortex::preview::PreviewPlayer previewPlayer;
    const vortex::AudioClip* previewActiveClip = nullptr;
    std::uint64_t previewActiveGeneration = 0;

    mutable juce::CriticalSection stateLock;
    SessionState sessionState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessor)
};
