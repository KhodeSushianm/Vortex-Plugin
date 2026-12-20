#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "Adapters/JuceFileDecoder.h"
#include "Adapters/RubberBandStretcher.h"
#include "Core/OfflineEngine.h"
#include "Plugin/PluginProcessor.h"

class VortexEngineJob;

/** Custom drag tile that starts an OS-level file drag when dragged. */
class VortexDragTile : public juce::Component
{
public:
    std::function<void()> onDragStart;

    void setReady (bool shouldBeReady);
    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovered = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }

private:
    bool hovered = false;
    bool dragging = false;
    bool ready = false;
};

/** Compact, always-draggable row for one exported variation. */
class VortexVariationTile : public juce::Component
{
public:
    std::function<void()> onDragStart;

    void setLabels (const juce::String& newTitle, const juce::String& newSubtitle);
    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovered = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }

private:
    juce::String title;
    juce::String subtitle;
    bool hovered = false;
    bool dragging = false;
};

/**
    Phase 2 editor: import a melodic sample, show what the analyser found, slice
    it into a tempo-matched loop, generate in-key variations and drag either the
    main loop or any variation onto FL Studio's Playlist.

    The visual identity (3D, palette, animation) is Phase 3; this is the working
    control surface for the offline engine.
*/
class VortexAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   public juce::DragAndDropContainer,
                                   public juce::FileDragAndDropTarget,
                                   private juce::Timer
{
public:
    explicit VortexAudioProcessorEditor (VortexAudioProcessor&);
    ~VortexAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;

    void chooseSample();
    void beginLoad (const juce::File& file);
    void beginSlice();
    void onJobFinished (vortex::engine::EngineResult result, bool wasRender, std::uint64_t jobId);
    void cancelJob();
    void reapRetiredJobs();
    void invalidateRender (const juce::String& reason);
    double effectiveTargetBpm() const;

    void updateAnalyserLabels();
    void updateControls();
    void exportRenderedLoop();
    void startExportDrag();
    void clearExportedVariations();
    void rebuildVariationTiles();
    void startVariationDrag (int index);

    juce::String destinationText() const;
    juce::File renderFolder() const;
    juce::String baseNameForFile() const;

    vortex::engine::EngineRequest makeRequest() const;

    VortexAudioProcessor& processorRef;

    vortex::adapters::JuceFileDecoder decoder;
    vortex::adapters::RubberBandClipStretcher stretcher;
    vortex::engine::OfflineEngine engine;

    std::unique_ptr<VortexEngineJob> job;
    std::vector<std::unique_ptr<VortexEngineJob>> retiredJobs; // cancelled, still winding down
    std::uint64_t nextJobId = 0;
    std::uint64_t activeJobId = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    vortex::engine::EngineResult analysed;   // source + analysis, no loop yet
    vortex::engine::EngineResult rendered;   // loop + plan

    std::atomic<float> jobProgress { 0.0f };
    juce::String jobStatus;
    juce::CriticalSection jobStatusLock;

    double progressValue = 0.0;
    bool dropHighlight = false;
    juce::File lastExportedFile;

    struct ExportedVariation
    {
        juce::File file;
        juce::String title;
        juce::String subtitle;
    };

    std::vector<ExportedVariation> exportedVariations;
    std::vector<std::unique_ptr<VortexVariationTile>> variationTiles;

    juce::Label titleLabel, subtitleLabel;
    juce::Label bpmCaption, bpmValue;
    juce::Label targetLabel, sourceLabel;
    juce::Label analysisLabel, statusLabel, footerLabel, arrangeLabel;
    juce::TextButton loadButton { "LOAD SAMPLE" };
    juce::TextButton sliceButton { "SLICE" };
    juce::TextButton shuffleButton { "SHUFFLE" };
    juce::TextButton generateButton { "GENERATE" };
    juce::ComboBox barsBox, gridBox, styleBox, transposeBox;
    juce::ProgressBar progressBar { progressValue };
    VortexDragTile dragTile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessorEditor)
};