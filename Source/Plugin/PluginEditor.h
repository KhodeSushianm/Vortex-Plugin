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

/** Dark popup-menu styling matching the Obsidian palette. */
class VortexLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VortexLookAndFeel();
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;
};

/** Raised 3D button used for the primary SLICE action, ghost, mini and round controls. */
class VortexButton : public juce::Button,
                     private juce::Timer
{
public:
    enum class Kind { Primary, Ghost, Mini, Round };
    enum class Icon { None, Slice, Shuffle, Generate, Play, Pause };

    VortexButton (const juce::String& name, Kind kind, Icon icon = Icon::None);
    void setIcon (Icon newIcon);

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void enablementChanged() override;

private:
    void timerCallback() override;
    void startAnimating();

    Kind kind;
    Icon icon;
    float hoverT = 0.0f;
    float pressT = 0.0f;
};

/** Neumorphic readout card; BARS and GRID are click-to-change. */
class VortexStatCard : public juce::Component,
                       private juce::Timer
{
public:
    VortexStatCard (juce::String captionText, bool accentValue, bool canClick);

    void setContent (const juce::String& newValue, const juce::String& newUnit);
    std::function<void()> onClick;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    juce::String caption, value, unit;
    bool accent = false;
    bool clickable = false;
    float hoverT = 0.0f;
    bool pressed = false;
};

/** Round transpose knob with click-to-pick, mouse-wheel nudge and double-click reset. */
class VortexTransposeDial : public juce::Component,
                            private juce::Timer
{
public:
    std::function<void()> onClick;
    std::function<void (int)> onNudge;
    std::function<void()> onReset;

    void setSemitones (int newValue);
    int getSemitones() const noexcept { return semitones; }

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;

    int semitones = 0;
    float hoverT = 0.0f;
    bool pressed = false;
};

/** Recessed waveform well: source peaks, per-bar regions and synced playhead. */
class VortexWaveform : public juce::Component
{
public:
    void setPeaks (std::vector<float> newPeaks);
    void setBarCount (int bars);
    void setPlayhead (float phase);
    void setDropHighlight (bool shouldHighlight);

    void paint (juce::Graphics&) override;

private:
    std::vector<float> peaks;
    int bars = 0;
    float playhead = -1.0f;
    bool dropHighlight = false;
};

/** Toggle chip for the arrangement style (All styles, Straight, Drop, ...). */
class VortexStyleChip : public juce::Button,
                        private juce::Timer
{
public:
    explicit VortexStyleChip (const juce::String& label);

    void setSelected (bool shouldBeSelected);
    bool isSelected() const noexcept { return selected; }

    void paintButton (juce::Graphics&, bool, bool) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    bool selected = false;
    float onT = 0.0f;
    float hoverT = 0.0f;
};

/** Main loop tile: drag to FL Studio, or click to preview/stop the main loop. */
class VortexDragTile : public juce::Component,
                       private juce::Timer
{
public:
    std::function<void()> onDragStart;
    std::function<void()> onClick;

    void setReady (bool shouldBeReady);
    void setPreviewing (bool shouldPreview);

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    bool hovered = false;
    bool ready = false;
    bool previewing = false;
    bool pressed = false;
    bool dragStarted = false;
    float hoverT = 0.0f;
};

/** Variation tile: drag to FL Studio, or click to preview/stop that variation. */
class VortexVariationTile : public juce::Component,
                            private juce::Timer
{
public:
    std::function<void()> onDragStart;
    std::function<void()> onClick;

    void setContent (const juce::String& newTitle, const juce::String& newSubtitle, std::vector<float> newPeaks);
    void setSelected (bool shouldBeSelected);
    void setPlayhead (float phase);

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    juce::String title, subtitle;
    std::vector<float> peaks;
    float playhead = -1.0f;
    bool hovered = false;
    bool selected = false;
    bool pressed = false;
    bool dragStarted = false;
    float hoverT = 0.0f;
    float selectedT = 0.0f;
};

/**
    Phase 3 editor - "Obsidian" redesign + synced in-plugin preview.

    Import a melodic sample, read the analysis, slice it into a tempo-matched
    4-bar loop, generate seeded in-key variations, audition any of them through
    the synced preview, and drag either the main loop or a variation straight
    onto FL Studio's Playlist.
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

    void setStatus (const juce::String& text, bool isWarning = false);
    void refreshStatusFromJob();
    void updateReadouts();
    void updateWaveformRegions();
    void updateControls();
    void exportRenderedLoop();
    void startExportDrag();
    void clearExportedVariations();
    void rebuildVariationTiles();
    void startVariationDrag (int index);

    void showBarsMenu();
    void showGridMenu();
    void showTransposeMenu();
    void applyBars (int bars);
    void applyGrid (int slicesPerBar);
    void applyStyle (int style);
    void applyTranspose (int semitones);
    void nudgeTranspose (int delta);
    void shuffleSeed();

    // Synced preview
    std::shared_ptr<const vortex::AudioClip> previewClipForSelection (int selection) const;
    void applyPreviewClip (int selection);
    void publishPreview (const std::shared_ptr<const vortex::AudioClip>& clip);
    void reapRetiredPreviews();
    void stopPreviewAndClearClip();
    void selectPreview (int selection, bool startPlaying);
    void setPreviewOn (bool shouldPlay);
    void onTileClicked (int selection);
    void updatePreviewVisuals();
    void updatePlayheads (float phase);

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

    juce::String statusText;
    bool statusWarning = false;
    float lastProgressPainted = -1.0f;
    float lastPreviewPhase = -2.0f;

    bool dropHighlight = false;
    juce::File lastExportedFile;

    struct ExportedVariation
    {
        juce::File file;
        juce::String title;
        juce::String subtitle;
        std::shared_ptr<const vortex::AudioClip> previewClip;
        std::vector<float> peaks;
    };

    std::vector<ExportedVariation> exportedVariations;
    std::shared_ptr<const vortex::AudioClip> mainPreviewClip;

    // Preview ownership: the editor keeps every clip alive until the audio
    // thread has acknowledged a generation that no longer references it.
    std::shared_ptr<const vortex::AudioClip> installedPreviewClip;
    std::uint64_t installedPreviewGeneration = 0;
    std::uint64_t nextPreviewGeneration = 0;
    struct RetiredPreview
    {
        std::uint64_t generation = 0;
        std::shared_ptr<const vortex::AudioClip> clip;
    };
    std::vector<RetiredPreview> retiredPreviews;
    int previewSelection = -1;   // -1 = main loop, >= 0 = variation index
    bool previewOn = false;
    int previewSwitchToken = 0;

    VortexLookAndFeel lookAndFeel;

    VortexWaveform waveform;
    VortexStatCard tempoCard { "TEMPO", true, false };
    VortexStatCard keyCard { "KEY", false, false };
    VortexStatCard barsCard { "BARS", false, true };
    VortexStatCard gridCard { "GRID", false, true };
    VortexTransposeDial transposeDial;
    VortexButton loadButton { "LOAD SAMPLE", VortexButton::Kind::Ghost };
    VortexButton sliceButton { "SLICE", VortexButton::Kind::Primary, VortexButton::Icon::Slice };
    VortexButton shuffleButton { "SHUFFLE", VortexButton::Kind::Mini, VortexButton::Icon::Shuffle };
    VortexButton generateButton { "GENERATE", VortexButton::Kind::Mini, VortexButton::Icon::Generate };
    VortexButton previewButton { "PREVIEW", VortexButton::Kind::Round, VortexButton::Icon::Play };
    std::vector<std::unique_ptr<VortexStyleChip>> styleChips;
    VortexDragTile dragTile;
    std::vector<std::unique_ptr<VortexVariationTile>> variationTiles;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessorEditor)
};
