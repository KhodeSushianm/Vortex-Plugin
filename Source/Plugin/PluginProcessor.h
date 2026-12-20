#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

/**
    Vortex - melodic sampler / loop generator (VST3 instrument).

    The processor owns host-facing state (tempo, transport, session settings).
    All of the actual import/analyse/slice work lives in the offline engine
    (Core/OfflineEngine.h), which the editor runs on a worker thread.

    Until the synced in-plugin preview arrives in Phase 3 the processor itself
    is silent: it only reads the host transport/tempo for the editor.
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
    };

    SessionState getSessionState() const;
    void setSessionState (const SessionState& state);

    // ---- UI accessors (thread-safe) ----
    double getHostBpm() const noexcept { return hostBpm.load (std::memory_order_relaxed); }
    double getHostSampleRate() const noexcept { return hostSampleRate.load (std::memory_order_relaxed); }
    bool isHostPlaying() const noexcept { return hostPlaying.load (std::memory_order_relaxed); }
    bool hasHostTempo() const noexcept { return hostHasTempo.load (std::memory_order_relaxed); }

private:
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<double> hostSampleRate { 48000.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> hostHasTempo { false };

    mutable juce::CriticalSection stateLock;
    SessionState sessionState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessor)
};
