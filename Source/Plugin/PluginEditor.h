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
#include "Plugin/UI/OnyxTheme.h"

class VortexEngineJob;

/** Dark Onyx popup-menu styling. */
class VortexLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VortexLookAndFeel();
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;
};

/** Round icon button: 28px preview play/pause toggle or 24px seed shuffle. */
class VortexIconButton : public juce::Button,
                         private juce::Timer
{
public:
    enum class Kind { Preview, Seed };

    VortexIconButton (const juce::String& name, Kind buttonKind);

    /** Preview button: shows the pause glyph and the "playing" ring. */
    void setPlaying (bool shouldShowPause);

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void enablementChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    Kind kind;
    bool playing = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float glowPhase = 0.0f;
    double lastTickMs = 0.0;
};

/** Small ghost button ("Load sample") in the display header. */
class VortexGhostButton : public juce::Button,
                          private juce::Timer
{
public:
    explicit VortexGhostButton (const juce::String& text);

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void enablementChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    float hoverT = 0.0f;
    float pressT = 0.0f;
    double lastTickMs = 0.0;
};

/** Floating pill inside the waveform well: auditions the raw input sample. */
class VortexInputButton : public juce::Component,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    VortexInputButton();

    void setPlaying (bool shouldShowPause);

    std::function<void()> onClick;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    bool playing = false;
    bool hovered = false;
    bool pressed = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    double lastTickMs = 0.0;
};

/** Onyx rotary knob: drag to rotate, wheel = step, double-click = reset. */
class VortexKnob : public juce::Component,
                   public juce::SettableTooltipClient,
                   private juce::Timer
{
public:
    VortexKnob (juce::String labelText, juce::String suffixText, std::vector<int> valuesToUse);

    static std::vector<int> range (int first, int last);

    void setValue (int newValue);
    int getValue() const noexcept;
    int getMinimumValue() const noexcept { return values.empty() ? 0 : values.front(); }
    int getMaximumValue() const noexcept { return values.empty() ? 0 : values.back(); }
    void setInteractive (bool shouldBeInteractive);
    bool isInteractive() const noexcept { return interactive; }
    void stepForAccessibility (int direction);

    std::function<void (int)> onChange;
    std::function<void()> onReset;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();
    void step (int direction);

    juce::String label, suffix;
    std::vector<int> values;
    int index = 0;
    float animatedIndex = 0.0f;
    bool interactive = true;
    bool pressed = false;
    bool dragging = false;
    float dragStartY = 0.0f;
    float dragStartIndex = 0.0f;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    double lastTickMs = 0.0;
};

/** The 208x208 hero block: progress ring + 166px silver SLICE / RE-SLICE disc. */
class VortexHeroButton : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    enum class Look { Disabled, Active, Rendering, Pulse };

    VortexHeroButton();

    void setContent (const juce::String& labelText, const juce::String& subText);
    void setLook (Look newLook);
    void setProgress (float newProgress);

    std::function<void()> onClick;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();
    bool isAnimated() const noexcept;

    juce::String label, sub;
    Look look = Look::Disabled;
    float progress = 0.0f;
    float progressShown = 0.0f;
    float spinRadians = 0.0f;
    float pulsePhase = 0.0f;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    bool pressed = false;
    double lastTickMs = 0.0;
};

/** Recessed display waveform well: source / loop peaks, regions, slice grid and playhead. */
class VortexWaveView : public juce::Component
{
public:
    void setPeaks (std::vector<float> newPeaks);
    void setStructure (int barCount, int totalSlices, int slicesPerBarCount, bool showRegions, bool showGridlines);
    void setShowEmpty (bool shouldShowEmpty);
    void setWaveOpacity (float opacity);
    void setPlayhead (float phase);
    void setDropHighlight (bool shouldHighlight);

    void paint (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    std::vector<float> peaks;
    int bars = 0;
    int slices = 0;
    int slicesPerBar = 0;
    bool regions = false;
    bool gridlines = false;
    bool showEmpty = true;
    float waveOpacity = 1.0f;
    float playhead = -1.0f;
    bool dropHighlight = false;
};

/** Main loop row: click to preview/stop, drag (>3px) to export into FL Studio. */
class VortexMainRow : public juce::Component,
                      public juce::SettableTooltipClient,
                      private juce::Timer
{
public:
    VortexMainRow();

    void setPeaks (std::vector<float> newPeaks);
    void setTexts (const juce::String& newTitle, const juce::String& newSubtitle);
    void setSelected (bool shouldBeSelected);
    void setPlayhead (float phase);
    void setAppearance (float newOpacity, bool dashedBorder, bool shouldBeInteractive);

    std::function<void()> onDragStart;
    std::function<void()> onClick;
    std::function<void()> onKeyboardExport;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    std::vector<float> peaks;
    juce::String title { "Main loop" };
    juce::String subtitle { "CLICK TO AUDITION · DRAG TO FL STUDIO" };
    float playhead = -1.0f;
    bool selected = false;
    bool interactive = false;
    bool dashed = false;
    float rowOpacity = 1.0f;
    bool hovered = false;
    bool pressed = false;
    bool dragStarted = false;
    float hoverT = 0.0f;
    float selectedT = 0.0f;
    float rowOpacityShown = 1.0f;
    double lastTickMs = 0.0;
};

/** Variation tile: click to preview/stop, drag (>3px) to export into FL Studio. */
class VortexResultTile : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    VortexResultTile();

    void setContent (const juce::String& newTitle, const juce::String& newSubtitle, std::vector<float> newPeaks);
    void setSelected (bool shouldBeSelected);
    void setPlayhead (float phase);
    void setDimmed (bool shouldDim);
    void setInteractive (bool shouldBeInteractive);

    std::function<void()> onDragStart;
    std::function<void()> onClick;
    std::function<void()> onKeyboardExport;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    juce::String title, subtitle;
    std::vector<float> peaks;
    float playhead = -1.0f;
    bool selected = false;
    bool interactive = true;
    bool dimmed = false;
    float dimT = 0.0f;
    bool hovered = false;
    bool pressed = false;
    bool dragStarted = false;
    float hoverT = 0.0f;
    float selectedT = 0.0f;
    double lastTickMs = 0.0;
};

/**
    Phase 3b editor - "Onyx" 900x620 redesign + synced in-plugin preview.

    Import a melodic sample, read the analysis, slice it into a tempo-matched
    loop plus six seeded in-key variations, audition any of them through the
    synced preview, and drag the main loop or a variation straight onto FL
    Studio's Playlist.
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
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    enum class ViewState { Empty, Analysed, Rendering, Stale, Ready };

    void timerCallback() override;

    void chooseSample();
    void beginLoad (const juce::File& file);
    void beginSlice();
    void onJobFinished (vortex::engine::EngineResult result, bool wasRender, std::uint64_t jobId);
    void cancelJob();
    void cancelJobFromUi();
    void reapRetiredJobs();
    void invalidateRender (const juce::String& reason);
    double effectiveTargetBpm() const;

    void setStatus (const juce::String& text, bool isWarning = false);
    void togglePreview();

    ViewState viewState() const;
    void applyStateToUi();
    void updateWaveDisplay();
    void updateReadouts();
    void updateControls();
    juce::String statusLabel() const;
    juce::String keyRootText() const;
    juce::String keyUnitText() const;
    juce::String seedHex() const;
    juce::String heroCaptionText() const;
    void exportRenderedLoop();
    bool exportVariationFile (int index);
    void revealExportedLoop();
    void revealExportedVariation (int index);
    void startExportDrag();
    void clearExportedVariations();
    void rebuildVariationTiles();
    void startVariationDrag (int index);

    void applyBars (int bars);
    void applyGrid (int slicesPerBar);
    void applyTranspose (int semitones);
    void nudgeTranspose (int delta);
    void shuffleSeed();
    void onInputClicked();

    // Synced preview
    static constexpr int noSelection = -3;
    static constexpr int sourceSelection = -2;
    std::shared_ptr<const vortex::AudioClip> previewClipForSelection (int selection) const;
    bool hasAnyPreviewClip() const;
    void applyPreviewClip (int selection);
    void publishPreview (const std::shared_ptr<const vortex::AudioClip>& clip);
    void reapRetiredPreviews();
    void stopPreviewAndClearClip();
    void selectPreview (int selection, bool startPlaying);
    void setPreviewOn (bool shouldPlay);
    void onTileClicked (int selection);
    void updatePreviewVisuals();
    void updatePlayheads (float phase);

    juce::File defaultRenderFolder() const;
    juce::File renderFolder() const;
    void showRenderFolderMenu();
    void chooseRenderFolder();
    void setRenderFolder (const juce::File& folder);
    void applyManualSourceBpm (double bpm);
    void refreshSourceBpmEditor (bool force = false);
    void commitSourceBpmEditor();
    juce::String baseNameForFile() const;
    vortex::engine::EngineRequest makeRequest() const;

    // Helpers for the painted chrome.
    void paintBackground (juce::Graphics&) const;
    void paintTopBar (juce::Graphics&) const;
    void paintDisplay (juce::Graphics&) const;
    void paintGridEmptyNote (juce::Graphics&) const;
    void paintRightColumn (juce::Graphics&) const;
    void paintFooter (juce::Graphics&) const;
    juce::Rectangle<int> loadButtonBounds() const;
    juce::Rectangle<int> seedButtonBounds() const;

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
    vortex::engine::EngineResult rendered;   // loop + plan + variations
    bool renderStale = false;                // settings changed since the last render

    std::atomic<float> jobProgress { 0.0f };
    juce::String jobStatus;
    juce::CriticalSection jobStatusLock;

    juce::String statusText;
    bool statusWarning = false;
    juce::String renderNotice;

    // Display caches for the stale presentation of the last render.
    std::vector<float> lastRenderedPeaks;
    std::vector<float> lastRenderedMainPeaks;
    int lastRenderedBars = 0;
    int lastRenderedSlicesPerBar = 0;

    bool dropHighlight = false;
    juce::File lastExportedFile;
    juce::String pendingLoadName;
    int waveRevision = 0;
    int lastWaveRevision = -1;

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
    std::shared_ptr<const vortex::AudioClip> sourcePreviewClip;
    std::vector<float> sourceWavePeaks;
    std::vector<float> renderedWavePeaks;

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
    int previewSelection = noSelection; // -3 = none, -2 = input source, -1 = main loop, >= 0 = variation index
    bool previewOn = false;
    int previewSwitchToken = 0;

    VortexLookAndFeel lookAndFeel;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    VortexWaveView waveView;
    VortexInputButton inputButton;
    VortexGhostButton loadButton { "Load sample" };
    VortexIconButton previewButton { "Preview", VortexIconButton::Kind::Preview };
    VortexHeroButton heroButton;
    VortexKnob barsKnob { "Bars", "", { 2, 4, 8, 16 } };
    VortexKnob gridKnob { "Grid", "/bar", { 2, 4, 8, 16 } };
    VortexKnob transposeKnob { "Transpose", "st", VortexKnob::range (-12, 12) };
    VortexIconButton seedButton { "Shuffle seed", VortexIconButton::Kind::Seed };
    VortexMainRow mainRow;
    juce::TextEditor sourceBpmEditor;
    VortexGhostButton renderFolderButton { "Renders" };
    std::vector<std::unique_ptr<VortexResultTile>> variationTiles;

    // View state cache (message thread only).
    ViewState currentState = ViewState::Empty;
    float heroProgress = 0.0f;
    int heroPercent = -1;
    float lastPreviewPhase = -2.0f;
    juce::String lastStatusKey;

    // Cheap change-detection caches for the 30 Hz timer readouts.
    int lastTopBarBpmTenths = -1;
    int lastTopBarWaveRevision = -1;
    std::uint64_t lastUiSig = 0;
    int timerTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessorEditor)
};
