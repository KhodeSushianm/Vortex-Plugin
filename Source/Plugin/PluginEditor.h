#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "Adapters/JuceFileDecoder.h"
#include "Adapters/RubberBandStretcher.h"
#include "Core/Chops.h"
#include "Core/Fx.h"
#include "Core/OfflineEngine.h"
#include "Plugin/PluginProcessor.h"
#include "Plugin/UI/OnyxTheme.h"

class VortexEngineJob;
class VortexChopsJob;
class VortexBackdrop;
class VortexChromeLayer;
class VortexSurface;

/** Dark Onyx popup-menu styling. */
class VortexLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VortexLookAndFeel();
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

/** Round icon button: 28px preview play/pause toggle or 24px seed shuffle. */
class VortexIconButton : public juce::Button,
                         private juce::Timer
{
public:
    enum class Kind { Preview, Seed };

    VortexIconButton (const juce::String& name, Kind buttonKind);

    /** Expands the visual circle bounds to include the paint margin for glow/shadow. */
    static juce::Rectangle<int> layoutBounds (juce::Rectangle<int> body);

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

    static constexpr int paintMargin = 9;

    bool keyboardFocusVisible = false;
    Kind kind;
    bool playing = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float playT = 0.0f;
    float enabledT = 1.0f;
    float glowPhase = 0.0f;
    double lastTickMs = 0.0;
};

/** Small ghost button ("Load sample") in the display header. */
class VortexGhostButton : public juce::Button,
                          private juce::Timer
{
public:
    explicit VortexGhostButton (const juce::String& text);

    /** Expands the visual button bounds to include the paint margin for shadow/press. */
    static juce::Rectangle<int> layoutBounds (juce::Rectangle<int> body);

    /** Draws the button as the active segment in a two-tab switch. */
    void setSelected (bool shouldBeSelected);
    bool isSelected() const noexcept { return selected; }

    /** Draws the button as a fully rounded pill (used by the pager buttons). */
    void setPill (bool shouldBePill);

    /** Draws the button as a segment inside a segmented control track. */
    void setSegment (bool shouldBeSegment);

    /** Flat style: only the label is painted (used inside the preset pill). */
    void setFlat (bool shouldBeFlat);

    /** Optional glyph drawn beside (or instead of) the text label. */
    enum class Icon { none, dice, undo, redo, gear, chevronLeft, chevronRight, chevronDown, waveReverse };

    /** Sets the glyph. When drawLabel is false the button becomes icon-only. */
    void setIcon (Icon newIcon, bool drawLabel = true);
    Icon getIcon() const noexcept { return icon; }

    /** Fires when the pointer is dragged more than a few pixels (external drags). */
    std::function<void()> onDragStart;

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void enablementChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    static constexpr int horizontalMargin = 1;
    static constexpr int topMargin = 1;
    static constexpr int bottomMargin = 4;

    bool keyboardFocusVisible = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float selectedT = 0.0f;
    float enabledT = 1.0f;
    bool selected = false;
    bool pill = false;
    bool segment = false;
    bool flat = false;
    bool dragBegan = false;
    Icon icon = Icon::none;
    bool drawIconLabel = true;
    double lastTickMs = 0.0;
};

/** Floating pill inside the waveform well: auditions the raw input sample. */
class VortexInputButton : public juce::Component,
                          public juce::SettableTooltipClient,
                          private juce::Timer
{
public:
    VortexInputButton();

    /** Expands the visual pill bounds to include the paint margin for glow/shadow. */
    static juce::Rectangle<int> layoutBounds (juce::Rectangle<int> body);

    void setPlaying (bool shouldShowPause);

    std::function<void()> onClick;

    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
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

    static constexpr int paintMargin = 4;

    bool keyboardFocusVisible = false;
    bool playing = false;
    bool hovered = false;
    bool pressed = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float playingT = 0.0f;
    float appearT = 1.0f;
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

    /** Sets the dial diameter in pixels (large FADE/MIX dials, small FX dials). */
    void setDialDiameter (int diameter);

    /** Horizontal slider style for the PITCH / OUTPUT / FX MIX controls. */
    void setHorizontal (bool shouldBeHorizontal);
    bool isHorizontal() const noexcept { return horizontal; }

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

    bool keyboardFocusVisible = false;
    juce::String label, suffix;
    std::vector<int> values;
    int index = 0;
    float animatedIndex = 0.0f;
    bool interactive = true;
    bool pressed = false;
    bool dragging = false;
    bool horizontal = false;
    int dialDiameter = 58;
    float dragStartX = 0.0f;
    float dragStartY = 0.0f;
    float dragStartIndex = 0.0f;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float enabledT = 1.0f;
    double lastTickMs = 0.0;
};

/** The hero block: progress ring + silver SLICE / RE-SLICE disc (scales with its body). */
class VortexHeroButton : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    enum class Look { Disabled, Active, Rendering, Pulse };

    VortexHeroButton();

    /** Expands the visual hero bounds to include the paint margin for halo/shadow. */
    static juce::Rectangle<int> layoutBounds (juce::Rectangle<int> body);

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

    static constexpr int paintMargin = 8;

    bool keyboardFocusVisible = false;
    juce::String label, sub;
    Look look = Look::Disabled;
    float progress = 0.0f;
    float progressShown = 0.0f;
    float spinRadians = 0.0f;
    float pulsePhase = 0.0f;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float enabledT = 1.0f;
    float contentT = 1.0f;
    bool pressed = false;
    double lastTickMs = 0.0;
};

/** Recessed display waveform well: source / loop peaks, regions, slice grid and playhead. */
class VortexWaveView : public juce::Component,
                       private juce::Timer
{
public:
    void setPeaks (std::vector<float> newPeaks);
    void setStructure (int barCount, int totalSlices, int slicesPerBarCount, bool showRegions, bool showGridlines);
    void setShowEmpty (bool shouldShowEmpty);
    void setWaveOpacity (float opacity);
    void setPlayhead (float phase);
    void setDropHighlight (bool shouldHighlight);

    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void timerCallback() override;
    void startAnimating();
    void snapAnimations();

    std::vector<float> peaks;
    std::vector<float> targetPeaks;
    int bars = 0;
    int slices = 0;
    int slicesPerBar = 0;
    bool regions = false;
    bool gridlines = false;
    bool showEmpty = true;
    float emptyAlpha = 1.0f;
    float emptyPhase = 0.0f;
    float waveOpacity = 1.0f;
    float targetWaveOpacity = 1.0f;
    float playhead = -1.0f;
    float targetPlayhead = -1.0f;
    float playheadShown = -1.0f;
    float playheadAlpha = 0.0f;
    bool dropHighlight = false;
    float dropT = 0.0f;
    float gridT = 0.0f;
    double lastTickMs = 0.0;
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

    bool keyboardFocusVisible = false;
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
    float playheadShown = -1.0f;
    float playheadAlpha = 0.0f;
    float contentT = 1.0f;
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

    bool keyboardFocusVisible = false;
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
    float playheadShown = -1.0f;
    float playheadAlpha = 0.0f;
    float contentT = 1.0f;
    double lastTickMs = 0.0;
};

/**
    One numbered chop tile in the 3x2 Chops grid: left-drag places the chop in
    another slot, a right click opens Reverse / Pitch / Repeat / Mute /
    Duplicate / Clear / Reset.
*/
class VortexChopTile : public juce::Component,
                       public juce::SettableTooltipClient,
                       private juce::Timer
{
public:
    VortexChopTile();

    /** `newTail` replaces the small "S01" label (effect slots use it). */
    void setContent (int newNumber,
                     int newSourceSlice,
                     const juce::String& newDetail,
                     std::vector<float> newPeaks,
                     bool newMuted,
                     juce::String newTail = {});

    /** Switches the tile to an FX card: power LED, effect name, mode pill,
        amount meter and tone marker. */
    void setFxSlot (int newNumber,
                    const juce::String& effectName,
                    const juce::String& modeName,
                    int newAmount,
                    int newTone,
                    bool active,
                    bool previewing = false);
    void setDragState (bool isDragSource, bool isDropTarget);
    void setInteractive (bool shouldBeInteractive);
    void setDimmed (bool shouldDim);
    void setHomeBounds (juce::Rectangle<int> newHomeBounds);
    void animateSwapFrom (juce::Point<int> offset, float durationSeconds = 0.24f);
    bool isSwapAnimating() const noexcept { return swapT < 1.0f; }

    std::function<void (juce::Point<int>)> onContextMenu;
    std::function<void()> onClick;
    std::function<void (juce::Point<int>)> onDragStart;
    std::function<void (juce::Point<int>)> onDragMove;
    std::function<void (juce::Point<int>)> onDragEnd;
    std::function<void (int)> onScroll;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained (juce::Component::FocusChangeType) override;
    void focusLost (juce::Component::FocusChangeType) override;

private:
    void timerCallback() override;
    void startAnimating();

    bool keyboardFocusVisible = false;
    int number = 0;
    int sourceSlice = 0;
    juce::String tailText;
    juce::String detail;
    bool fxCard = false;
    juce::String fxEffect;
    juce::String fxMode;
    int fxAmount = 50;
    int fxTone = 100;
    bool fxEnabled = false;
    bool fxDragging = false;
    std::vector<float> peaks;
    bool muted = false;
    bool interactive = true;
    bool dimmed = false;
    bool hovered = false;
    bool pressed = false;
    bool dragging = false;
    bool dragSource = false;
    bool dropTarget = false;
    float hoverT = 0.0f;
    float pressT = 0.0f;
    float dimT = 0.0f;
    float dragT = 0.0f;
    float flashT = 0.0f;
    float contentT = 1.0f;
    juce::Rectangle<int> homeBounds;
    juce::Point<float> swapOffsetFrom;
    float swapT = 1.0f;
    float swapDuration = 0.24f;
    double lastTickMs = 0.0;
};

/** Centered Onyx preset browser: MORE / FAVOURITES / OVERWRITE, ADD and DELETE. */
class VortexPresetBrowser : public juce::Component
{
public:
    enum class Scope { Chops, Fx };
    enum class Tab { More, Favourites, Overwrite };

    struct Row
    {
        juce::String name;
        juce::String description;
        bool user = false;
        int index = -1;
        bool favourite = false;
    };

    VortexPresetBrowser();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void open (Scope newScope);
    void close();
    bool isOpen() const noexcept { return isVisible(); }
    void setRows (std::vector<Row> newRows);
    void setNotice (const juce::String& text, bool warning);
    void clearNotice();
    Scope getScope() const noexcept { return scope; }
    Tab getTab() const noexcept { return tab; }
    const std::vector<Row>& getRows() const noexcept { return rows; }
    const Row* getSelectedRow() const;

    std::function<void()> onClose;
    std::function<void()> onRefresh;
    std::function<void()> onLoad;
    std::function<void()> onToggleFavourite;
    std::function<void (const juce::String&)> onAdd;
    std::function<void (const juce::String&)> onOverwrite;
    std::function<void()> onDelete;

private:
    static constexpr int visibleRows = 8;
    static constexpr int rowHeight = 32;
    static constexpr int rowGap = 2;

    juce::Rectangle<int> rowsArea() const;
    int rowAt (juce::Point<int> position) const;
    bool starAt (juce::Point<int> position) const;
    juce::String suggestedName() const;
    void switchScope (Scope newScope);
    void switchTab (Tab newTab);
    void refresh();
    void updateActionState();

    VortexGhostButton closeButton { "Close" };
    VortexGhostButton scopeChopsButton { "Chop presets" };
    VortexGhostButton scopeFxButton { "FX presets" };
    VortexGhostButton moreButton { "More" };
    VortexGhostButton favouritesButton { "Favourites" };
    VortexGhostButton overwriteTabButton { "Overwrite" };
    VortexGhostButton addButton { "Add" };
    VortexGhostButton overwriteButton { "Overwrite" };
    VortexGhostButton deleteButton { "Delete" };
    VortexGhostButton loadButton { "Load" };
    juce::TextEditor nameEditor;

    std::vector<Row> rows;
    Scope scope = Scope::Chops;
    Tab tab = Tab::More;
    int selected = -1;
    int hover = -1;
    int scroll = 0;
    juce::String notice;
    bool noticeWarning = false;
};

/**
    Phase 3b editor - "Onyx" 980x680 redesign + synced in-plugin preview.

    Import a melodic sample, read the analysis, slice it into a tempo-matched
    loop plus six seeded in-key variations, audition any of them through the
    synced preview, and drag the main loop or a variation straight onto FL
    Studio's Playlist.
*/
class VortexAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   public juce::DragAndDropContainer,
                                   public juce::FileDragAndDropTarget,
                                   public juce::SettableTooltipClient,
                                   private juce::Timer
{
public:
    explicit VortexAudioProcessorEditor (VortexAudioProcessor&);
    ~VortexAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    friend class VortexChromeLayer;
    friend class VortexSurface;

    /** Positions every control inside the fixed 980 x 680 design surface. */
    void layoutSurface();

    enum class ViewState { Empty, Analysed, Rendering, Stale, Ready };

    void timerCallback() override;

    void chooseSample();
    void beginLoad (const juce::File& file, bool preserveChops = false);
    void beginSlice();
    void beginRenderChops();
    void onJobFinished (vortex::engine::EngineResult result, bool wasRender, std::uint64_t jobId);
    void onChopsFinished (vortex::AudioClip audio, const juce::String& error, std::uint64_t jobId);
    void cancelJob();
    void cancelJobFromUi();
    void cancelChopsJob();
    void reapRetiredJobs();
    void reapRetiredChopsJobs();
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

    // Chops mode
    void setChopsMode (bool enabled);
    void setArrangementMode (bool enabled);
    void setFxMode (bool enabled);
    void showFxMenu (int slot, juce::Point<int> screenPos);
    void commitFxSlot (int slotIndex, const vortex::fx::FxSlot& slot, const juce::String& status);
    void syncChopsFromRender();
    void persistChopsState();
    void rebuildChopPeaks();
    void resetChopEdits();
    void clearChopsFinalOutput();
    bool writeChopsFinalFile (std::string* error = nullptr);
    bool ensureChopsFinalFile();
    void updateChopTiles();
    void toggleChopReverse (int localSlot);
    void paintChopsPager (juce::Graphics&) const;
    void paintChopRows (juce::Graphics&) const;
    bool isChopSwapAnimating() const;
    int chopPageCount() const;
    void setChopPage (int page);
    void turnChopPage (int delta);
    int chopSlotAtScreen (juce::Point<int> screenPos) const;
    void beginChopDrag (int slot);
    void updateChopDrag (int slot, juce::Point<int> screenPos);
    void endChopDrag (int slot, juce::Point<int> screenPos);
    void showChopMenu (int slot, juce::Point<int> screenPos);
    void commitChopEdit (int slot, const vortex::chops::ChopEdit& edit, const juce::String& status);
    void pushChopUndo();
    void undoChopEdit();
    void redoChopEdit();
    void toggleReduceMotion();
    void showPresetMenu();
    bool applyFxPreset (int index);
    bool applyUserFxPreset (int index);
    bool applyUserChopPreset (int index);
    bool applyFxSlots (const std::vector<vortex::fx::FxSlot>& slots, const juce::String& label, int builtInIndex = -1);
    void refreshPresetBrowser();
    void loadPresetBrowserSelection();
    void togglePresetBrowserFavourite();
    void addUserPresetFromCurrent (const juce::String& name);
    void overwriteUserPresetFromCurrent();
    void deleteSelectedUserPreset();
    void openPresetBrowser (bool fxScope);
    void showGenerateMenu();
    void applyGenerateStyle (vortex::chops::ChopStyle style);
    bool applyChopPreset (int index);
    void applyChopLengthMode (int mode);
    void persistFxGlobalState();
    void applyFxToggle (int which, bool on);
    void toggleFxSlotEnabled (int localSlot);
    void adjustFxSlotAmount (int localSlot, int direction);
    void beginFxAmountDrag (int localSlot, juce::Point<int> screenPos);
    void updateFxAmountDrag (int localSlot, juce::Point<int> screenPos);
    void endFxAmountDrag (int localSlot, juce::Point<int> screenPos);
    void resetFxAmountDrag();
    void applyMasterFilter (double hpHz, double lpHz);
    vortex::fx::FxMasterSettings makeFxMasterSettings() const;

    void applyBars (int bars);
    void applyGrid (int slicesPerBar);
    void applyTranspose (int semitones);
    void nudgeTranspose (int delta);
    void shuffleSeed();
    void shuffleChopPad();
    void onInputClicked();

    // DAW input recording (sidechain bus)
    void showLoadMenu();
    void startRecording();
    void stopRecordingAndLoad();
    void finishRecording();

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

    // Helpers for the painted chrome (rendered by the chrome layer above the
    // animated backdrop, below the interactive child controls).
    void paintChrome (juce::Graphics&) const;
    void paintTopBar (juce::Graphics&) const;
    void paintDisplay (juce::Graphics&) const;
    void paintGridHeader (juce::Graphics&) const;
    void paintGridEmptyNote (juce::Graphics&) const;
    void paintRightColumn (juce::Graphics&) const;
    void paintFooter (juce::Graphics&) const;
    juce::Rectangle<int> loadButtonBounds() const;
    juce::Rectangle<int> seedButtonBounds() const;
    float sourceBpmX() const;

    VortexAudioProcessor& processorRef;

    vortex::adapters::JuceFileDecoder decoder;
    vortex::adapters::RubberBandClipStretcher stretcher;
    vortex::engine::OfflineEngine engine;

    std::unique_ptr<VortexEngineJob> job;
    std::vector<std::unique_ptr<VortexEngineJob>> retiredJobs; // cancelled, still winding down
    std::uint64_t nextJobId = 0;
    std::uint64_t activeJobId = 0;
    std::unique_ptr<VortexChopsJob> chopsJob;
    std::vector<std::unique_ptr<VortexChopsJob>> retiredChopsJobs;
    std::uint64_t nextChopsJobId = 0;
    std::uint64_t activeChopsJobId = 0;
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
    std::shared_ptr<const vortex::AudioClip> chopsFinalClip;
    std::shared_ptr<const vortex::AudioClip> sourcePreviewClip;
    std::vector<float> sourceWavePeaks;
    std::vector<float> renderedWavePeaks;
    std::vector<float> renderedMainRowPeaks;
    std::vector<float> chopsFinalPeaks;

    // Chops state (message thread only).
    bool chopsMode = false;
    bool arrangementMode = false;
    bool fxMode = false;
    std::vector<vortex::fx::FxSlot> fxSlots;
    bool chopsRendering = false;
    bool chopsOutputReady = false;
    bool recordingStopPending = false;
    int recordingSeenFrames = -1;
    int chopsPage = 0;
    int chopDragSource = -1;
    int chopDragTarget = -1;
    juce::Image chopDragGhost;
    juce::Point<int> chopDragCursor;
    int fxAmountDragSlot = -1;
    int fxAmountDragStartX = 0;
    int fxAmountDragStartAmount = 0;
    int fxAmountDragPreview = -1;
    int chopUiRevision = 0;
    int lastChopUiRevision = -1;
    std::vector<vortex::chops::ChopEdit> chopEdits;
    std::vector<std::vector<vortex::chops::ChopEdit>> chopUndoStack;
    std::vector<std::vector<vortex::chops::ChopEdit>> chopRedoStack;
    std::vector<std::vector<float>> chopPeaks;
    juce::File chopsFinalFile;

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
    std::unique_ptr<VortexSurface> surface;
    std::unique_ptr<VortexBackdrop> backdrop;
    std::unique_ptr<VortexChromeLayer> chromeLayer;
    float ledPhase = 0.0f;
    float ledGlowT = 0.0f;
    float chromeTextT = 1.0f;
    double lastLedTickMs = 0.0;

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
    VortexGhostButton variationsTab { "Variations" };
    VortexGhostButton arrangementsTab { "Arrange" };
    VortexGhostButton chopsTab { "CHOPS" };
    VortexGhostButton fxTab { "FX" };
    VortexGhostButton chopPrevButton { "<" };
    VortexGhostButton chopNextButton { ">" };
    VortexGhostButton generateButton { "Generate" };
    VortexGhostButton undoButton { "Undo" };
    VortexGhostButton redoButton { "Redo" };
    VortexGhostButton presetButton { "Preset" };
    VortexGhostButton settingsButton { "Settings" };
    VortexGhostButton bypassButton { "Bypass" };
    VortexPresetBrowser presetBrowser;
    VortexGhostButton exportTile { "Drag to export" };

    // Bottom strip controls. FADE is the splice fade of the chop render, PITCH
    // mirrors the transpose, MIX scales the effect rack depth and OUTPUT is the
    // plugin output level.
    VortexKnob fadeKnob { "Fade", "ms", { 0, 1, 2, 3, 5, 8, 10, 15, 20 } };
    VortexKnob pitchKnob { "Pitch", "st", VortexKnob::range (-12, 12) };
    VortexKnob mixKnob { "Mix", "%", { 0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 } };
    VortexKnob outputKnob { "Output", "dB", VortexKnob::range (-24, 6) };
    VortexKnob masterHpKnob { "HP", "Hz", { 20, 30, 40, 50, 60, 80, 100, 150, 200, 300, 400, 600, 800, 1000, 2000, 4000 } };
    VortexKnob masterLpKnob { "LP", "Hz", { 1000, 1500, 2000, 3000, 4000, 6000, 8000, 10000, 12000, 14000, 16000, 18000, 20000 } };
    VortexKnob transientKnob { "Sens", "%", { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 } };

    // Chop length switch: 1/4 Bar .. 4 Bars and Transient.
    VortexGhostButton lengthQuarterButton { "1/4 Bar" };
    VortexGhostButton lengthHalfButton { "1/2 Bar" };
    VortexGhostButton lengthBarButton { "1 Bar" };
    VortexGhostButton lengthTwoBarsButton { "2 Bars" };
    VortexGhostButton lengthFourBarsButton { "4 Bars" };
    VortexGhostButton lengthTransientButton { "Transient" };

    // FX page header toggles.
    VortexGhostButton fxBypassButton { "Bypass All FX" };
    VortexGhostButton fxCollapseButton { "Collapse Unused" };
    VortexGhostButton fxOnlyButton { "FX Only" };
    VortexGhostButton fxTailButton { "Include FX Tail" };

    int chopLengthMode = -1;
    int transientSensitivity = 50;
    bool fxBypassAll = false;
    bool fxCollapseUnused = false;
    bool fxOnly = false;
    bool includeFxTail = false;
    double masterHpHz = 20.0;
    double masterLpHz = 20000.0;

    double chopFadeMs = 3.0;
    int fxMixPercent = 100;
    int outputDb = 0;
    std::vector<std::unique_ptr<VortexResultTile>> variationTiles;
    std::vector<std::unique_ptr<VortexChopTile>> chopTiles;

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
