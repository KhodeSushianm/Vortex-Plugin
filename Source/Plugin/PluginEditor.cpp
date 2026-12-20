#include "Plugin/PluginEditor.h"

#include "Core/Arrangement.h"
#include "Core/LoopExporter.h"

#include <algorithm>
#include <cmath>

namespace
{
const juce::Colour kBackground = juce::Colour::fromRGB (14, 15, 18);
const juce::Colour kPanel      = juce::Colour::fromRGB (22, 24, 29);
const juce::Colour kBorder     = juce::Colour::fromRGB (43, 47, 55);
const juce::Colour kText       = juce::Colour::fromRGB (236, 237, 239);
const juce::Colour kMuted      = juce::Colour::fromRGB (154, 160, 170);
const juce::Colour kAccent     = juce::Colour::fromRGB (201, 184, 163);
const juce::Colour kSurface    = juce::Colour::fromRGB (32, 35, 42);
const juce::Colour kSurfaceHi  = juce::Colour::fromRGB (42, 46, 55);
const juce::Colour kWarning    = juce::Colour::fromRGB (214, 168, 106);

constexpr int kWindowWidth = 720;
constexpr int kWindowHeight = 768;
} // namespace

//==============================================================================
/** Runs the offline engine without touching the message thread. */
class VortexEngineJob final : public juce::Thread
{
public:
    using Callback = std::function<void (vortex::engine::EngineResult, bool wasRender)>;
    using StatusCallback = std::function<void (const juce::String&)>;

    VortexEngineJob (vortex::engine::OfflineEngine& engineToUse,
                     vortex::engine::EngineRequest requestToRun,
                     bool renderOnly,
                     vortex::AudioClip cachedSource,
                     vortex::analysis::AnalysisResult cachedAnalysis,
                     std::atomic<float>& progressRef,
                     StatusCallback statusCallback,
                     Callback callback)
        : juce::Thread ("Vortex engine job"),
          engine (engineToUse),
          request (std::move (requestToRun)),
          source (std::move (cachedSource)),
          analysis (std::move (cachedAnalysis)),
          isRender (renderOnly),
          progress (progressRef),
          onStatus (std::move (statusCallback)),
          onFinished (std::move (callback))
    {
    }

    /** Asks the worker to stop; polled between engine stages. */
    void requestCancel()
    {
        signalThreadShouldExit();
    }

    void run() override
    {
        auto reportProgress = [this] (vortex::engine::EngineStage stage, float value, const std::string& message)
        {
            progress.store (value);

            if (onStatus != nullptr)
                onStatus (juce::String (vortex::engine::toString (stage)) + "   -   " + juce::String (message));
        };

        vortex::engine::EngineResult result;

        if (isRender)
        {
            result.source = source;
            result.analysis = analysis;
            result.sourceName = request.inputPath;
            result.decodeMs = 0.0;
            result.analysisMs = 0.0;

            std::string error;
            result.ok = engine.renderFromAnalysis (source, analysis, request, result.plan,
                                                   result.loopAudio, result.warnings, &error,
                                                   reportProgress, &result.variations);

            if (! result.ok)
                result.error = error;
        }
        else
        {
            result = engine.loadAndAnalyze (request, reportProgress);
        }

        if (threadShouldExit())
            return;

        auto callback = onFinished;
        const auto wasRender = isRender;

        juce::MessageManager::callAsync ([callback, result, wasRender]() mutable
        {
            if (callback != nullptr)
                callback (std::move (result), wasRender);
        });
    }

private:
    vortex::engine::OfflineEngine& engine;
    vortex::engine::EngineRequest request;
    vortex::AudioClip source;
    vortex::analysis::AnalysisResult analysis;
    bool isRender = false;
    std::atomic<float>& progress;
    StatusCallback onStatus;
    Callback onFinished;
};

//==============================================================================
void VortexDragTile::setReady (bool shouldBeReady)
{
    if (ready == shouldBeReady)
        return;

    ready = shouldBeReady;
    repaint();
}

void VortexDragTile::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (hovered && ready ? kSurfaceHi : kSurface);
    g.fillRoundedRectangle (bounds, 14.0f);

    g.setColour (ready ? (hovered ? kAccent : kAccent.withAlpha (0.55f)) : kBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 14.0f, 1.0f);

    g.setColour (ready ? (hovered ? kText : kAccent) : kMuted.withAlpha (0.6f));
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText (ready ? "DRAG TO FL STUDIO" : "SLICE FIRST",
                bounds.removeFromTop (bounds.getHeight() * 0.56f),
                juce::Justification::centredBottom, false);

    g.setColour (kMuted);
    g.setFont (juce::Font (juce::FontOptions (12.5f)));
    g.drawText (ready ? "drop on Playlist / Channel Rack"
                      : "the rendered loop arrives here",
                bounds.reduced (10.0f, 6.0f), juce::Justification::centredTop, false);
}

void VortexDragTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! ready)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragging = true;

    if (onDragStart != nullptr)
        onDragStart();

    dragging = false;
}

//==============================================================================
void VortexVariationTile::setLabels (const juce::String& newTitle, const juce::String& newSubtitle)
{
    title = newTitle;
    subtitle = newSubtitle;
    repaint();
}

void VortexVariationTile::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (hovered ? kSurfaceHi : kSurface);
    g.fillRoundedRectangle (bounds, 10.0f);

    g.setColour (hovered ? kAccent : kBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    auto textArea = getLocalBounds().reduced (14, 3);

    g.setColour (hovered ? kText : kAccent);
    g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    g.drawText (title, textArea.removeFromTop (21), juce::Justification::centredLeft, true);

    g.setColour (kMuted);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText (subtitle, textArea, juce::Justification::centredLeft, true);
}

void VortexVariationTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragging = true;

    if (onDragStart != nullptr)
        onDragStart();

    dragging = false;
}

//==============================================================================
VortexAudioProcessorEditor::VortexAudioProcessorEditor (VortexAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      engine (decoder, stretcher)
{
    setOpaque (true);
    setResizable (false, false);
    setSize (kWindowWidth, kWindowHeight);

    titleLabel.setText ("VORTEX", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, kText);
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("melodic sampler   -   offline loop engine", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (subtitleLabel);

    bpmCaption.setText ("HOST TEMPO", juce::dontSendNotification);
    bpmCaption.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    bpmCaption.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (bpmCaption);

    bpmValue.setText ("120.0", juce::dontSendNotification);
    bpmValue.setFont (juce::Font (juce::FontOptions (42.0f, juce::Font::bold)));
    bpmValue.setColour (juce::Label::textColourId, kAccent);
    addAndMakeVisible (bpmValue);

    targetLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
    targetLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (targetLabel);

    analysisLabel.setJustificationType (juce::Justification::topLeft);
    analysisLabel.setFont (juce::Font (juce::FontOptions (13.5f)));
    analysisLabel.setColour (juce::Label::textColourId, kText);
    analysisLabel.setText ("No sample loaded.\nDrop a melodic sample below, or press LOAD SAMPLE.",
                           juce::dontSendNotification);
    addAndMakeVisible (analysisLabel);

    sourceLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    sourceLabel.setColour (juce::Label::textColourId, kMuted);
    sourceLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (sourceLabel);

    loadButton.setColour (juce::TextButton::buttonColourId, kSurface);
    loadButton.setColour (juce::TextButton::buttonOnColourId, kSurfaceHi);
    loadButton.setColour (juce::TextButton::textColourOffId, kText);
    loadButton.setColour (juce::TextButton::textColourOnId, kText);
    loadButton.onClick = [this] { chooseSample(); };
    addAndMakeVisible (loadButton);

    sliceButton.setColour (juce::TextButton::buttonColourId, kAccent.withAlpha (0.85f));
    sliceButton.setColour (juce::TextButton::buttonOnColourId, kAccent);
    sliceButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromRGB (18, 19, 23));
    sliceButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromRGB (18, 19, 23));
    sliceButton.onClick = [this] { beginSlice(); };
    addAndMakeVisible (sliceButton);

    const int barOptions[] { 2, 4, 8 };

    for (int i = 0; i < 3; ++i)
        barsBox.addItem (juce::String (barOptions[i]) + " bars", i + 1);

    barsBox.setSelectedId (2, juce::dontSendNotification);
    barsBox.onChange = [this]
    {
        auto state = processorRef.getSessionState();
        state.bars = barsBox.getSelectedId() == 1 ? 2 : (barsBox.getSelectedId() == 3 ? 8 : 4);
        processorRef.setSessionState (state);

        if (rendered.ok || lastExportedFile.existsAsFile())
            invalidateRender ("Settings changed - press SLICE to render the new loop.");

        updateControls();
    };
    barsBox.setColour (juce::ComboBox::backgroundColourId, kSurface);
    barsBox.setColour (juce::ComboBox::textColourId, kText);
    barsBox.setColour (juce::ComboBox::outlineColourId, kBorder);
    addAndMakeVisible (barsBox);

    const int gridOptions[] { 4, 8, 16 };

    for (int i = 0; i < 3; ++i)
        gridBox.addItem (juce::String (gridOptions[i]) + " / bar", i + 1);

    gridBox.setSelectedId (2, juce::dontSendNotification);
    gridBox.onChange = [this]
    {
        auto state = processorRef.getSessionState();
        state.slicesPerBar = gridBox.getSelectedId() == 1 ? 4 : (gridBox.getSelectedId() == 3 ? 16 : 8);
        processorRef.setSessionState (state);

        if (rendered.ok || lastExportedFile.existsAsFile())
            invalidateRender ("Settings changed - press SLICE to render the new loop.");

        updateControls();
    };
    gridBox.setColour (juce::ComboBox::backgroundColourId, kSurface);
    gridBox.setColour (juce::ComboBox::textColourId, kText);
    gridBox.setColour (juce::ComboBox::outlineColourId, kBorder);
    addAndMakeVisible (gridBox);

    arrangeLabel.setText ("ARRANGEMENT", juce::dontSendNotification);
    arrangeLabel.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    arrangeLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (arrangeLabel);

    styleBox.addItem ("All styles", 1);
    styleBox.addItem ("Straight", 2);
    styleBox.addItem ("Drop", 3);
    styleBox.addItem ("Stutter", 4);
    styleBox.addItem ("Roll", 5);
    styleBox.addItem ("Reverse", 6);
    styleBox.addItem ("Half Time", 7);
    styleBox.setSelectedId (1, juce::dontSendNotification);
    styleBox.onChange = [this]
    {
        auto state = processorRef.getSessionState();
        state.variationStyle = styleBox.getSelectedId() - 1;
        processorRef.setSessionState (state);

        if (rendered.ok || ! exportedVariations.empty())
            invalidateRender ("Style changed - press SLICE or GENERATE to rebuild the variations.");

        updateControls();
    };
    styleBox.setColour (juce::ComboBox::backgroundColourId, kSurface);
    styleBox.setColour (juce::ComboBox::textColourId, kText);
    styleBox.setColour (juce::ComboBox::outlineColourId, kBorder);
    addAndMakeVisible (styleBox);

    for (int semitones = -12; semitones <= 12; ++semitones)
    {
        juce::String label;

        if (semitones == 0)
            label = "No transpose";
        else
            label = (semitones > 0 ? "+" : "") + juce::String (semitones) + " semitones";

        transposeBox.addItem (label, semitones + 13);
    }

    transposeBox.setSelectedId (13, juce::dontSendNotification);
    transposeBox.onChange = [this]
    {
        auto state = processorRef.getSessionState();
        state.transposeSemitones = transposeBox.getSelectedId() - 13;
        processorRef.setSessionState (state);

        if (rendered.ok || ! exportedVariations.empty())
            invalidateRender ("Transpose changed - press SLICE or GENERATE to re-render in the new key.");

        updateControls();
    };
    transposeBox.setColour (juce::ComboBox::backgroundColourId, kSurface);
    transposeBox.setColour (juce::ComboBox::textColourId, kText);
    transposeBox.setColour (juce::ComboBox::outlineColourId, kBorder);
    addAndMakeVisible (transposeBox);

    shuffleButton.setColour (juce::TextButton::buttonColourId, kSurface);
    shuffleButton.setColour (juce::TextButton::buttonOnColourId, kSurfaceHi);
    shuffleButton.setColour (juce::TextButton::textColourOffId, kMuted);
    shuffleButton.setColour (juce::TextButton::textColourOnId, kText);
    shuffleButton.setTooltip ("Next deterministic seed for Drop and Stutter");
    shuffleButton.onClick = [this]
    {
        auto state = processorRef.getSessionState();
        state.variationSeed = state.variationSeed >= 0x7FFFFFFEu ? 1u : state.variationSeed + 1u;
        processorRef.setSessionState (state);

        if (rendered.ok || ! exportedVariations.empty())
            invalidateRender ("Seed changed - press SLICE or GENERATE to rebuild the variations.");

        updateControls();
    };
    addAndMakeVisible (shuffleButton);

    generateButton.setColour (juce::TextButton::buttonColourId, kSurface);
    generateButton.setColour (juce::TextButton::buttonOnColourId, kSurfaceHi);
    generateButton.setColour (juce::TextButton::textColourOffId, kAccent);
    generateButton.setColour (juce::TextButton::textColourOnId, kAccent);
    generateButton.onClick = [this] { beginSlice(); };
    addAndMakeVisible (generateButton);

    progressBar.setPercentageDisplay (false);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, kSurface);
    progressBar.setColour (juce::ProgressBar::foregroundColourId, kAccent.withAlpha (0.8f));
    addAndMakeVisible (progressBar);

    statusLabel.setJustificationType (juce::Justification::topLeft);
    statusLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
    statusLabel.setColour (juce::Label::textColourId, kMuted);
    statusLabel.setText ("Ready.", juce::dontSendNotification);
    addAndMakeVisible (statusLabel);

    dragTile.onDragStart = [this] { startExportDrag(); };
    addAndMakeVisible (dragTile);

    footerLabel.setText ("VST3 instrument   -   JUCE 9.0.7   -   Rubber Band 4.0.0   -   phase 2",
                         juce::dontSendNotification);
    footerLabel.setFont (juce::Font (juce::FontOptions (11.5f)));
    footerLabel.setColour (juce::Label::textColourId, kMuted.withAlpha (0.8f));
    addAndMakeVisible (footerLabel);

    // Restore the session (sample path, bar count, grid) saved with the project.
    const auto state = processorRef.getSessionState();

    if (state.bars == 2)
        barsBox.setSelectedId (1, juce::dontSendNotification);
    else if (state.bars == 8)
        barsBox.setSelectedId (3, juce::dontSendNotification);
    else
        barsBox.setSelectedId (2, juce::dontSendNotification);

    if (state.slicesPerBar == 4)
        gridBox.setSelectedId (1, juce::dontSendNotification);
    else if (state.slicesPerBar == 16)
        gridBox.setSelectedId (3, juce::dontSendNotification);
    else
        gridBox.setSelectedId (2, juce::dontSendNotification);

    styleBox.setSelectedId (juce::jlimit (1, 7, state.variationStyle + 1), juce::dontSendNotification);
    transposeBox.setSelectedId (juce::jlimit (-12, 12, state.transposeSemitones) + 13, juce::dontSendNotification);

    updateControls();

    startTimerHz (10);

    if (state.samplePath.isNotEmpty())
    {
        const juce::File saved (state.samplePath);

        if (saved.existsAsFile())
            beginLoad (saved);
        else
            statusLabel.setText ("Previous sample not found: " + state.samplePath, juce::dontSendNotification);
    }
}

VortexAudioProcessorEditor::~VortexAudioProcessorEditor()
{
    cancelJob();

    for (auto& retired : retiredJobs)
    {
        if (retired != nullptr)
        {
            retired->signalThreadShouldExit();
            retired->stopThread (-1);
        }
    }

    retiredJobs.clear();
}

void VortexAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);

    juce::ColourGradient grad (juce::Colour::fromRGB (26, 29, 36), 0.0f, 0.0f,
                               juce::Colour::fromRGB (11, 12, 15), static_cast<float> (getWidth()),
                               static_cast<float> (getHeight()), false);
    g.setGradientFill (grad);
    g.fillAll();

    const auto panel = getLocalBounds().toFloat().reduced (16.0f);
    g.setColour (kPanel);
    g.fillRoundedRectangle (panel, 18.0f);
    g.setColour (kBorder);
    g.drawRoundedRectangle (panel.reduced (0.5f), 18.0f, 1.0f);

    // Tempo block
    g.setColour (kSurface.withAlpha (0.55f));
    g.fillRoundedRectangle (juce::Rectangle<float> (36.0f, 100.0f, 250.0f, 112.0f), 14.0f);
    g.setColour (kBorder.withAlpha (0.7f));
    g.drawRoundedRectangle (juce::Rectangle<float> (36.5f, 100.5f, 249.0f, 111.0f), 14.0f, 1.0f);

    // Analysis block
    g.setColour (kSurface.withAlpha (0.35f));
    g.fillRoundedRectangle (juce::Rectangle<float> (300.0f, 100.0f, 384.0f, 112.0f), 14.0f);
    g.setColour (kBorder.withAlpha (0.7f));
    g.drawRoundedRectangle (juce::Rectangle<float> (300.5f, 100.5f, 383.0f, 111.0f), 14.0f, 1.0f);

    // Status panel behind the drag tile's right-hand side
    g.setColour (dropHighlight ? kAccent.withAlpha (0.10f) : kSurface.withAlpha (0.3f));
    g.fillRoundedRectangle (juce::Rectangle<float> (380.0f, 306.0f, 304.0f, 132.0f), 14.0f);
    g.setColour (dropHighlight ? kAccent : kBorder.withAlpha (0.8f));
    g.drawRoundedRectangle (juce::Rectangle<float> (380.5f, 306.5f, 303.0f, 131.0f), 14.0f, 1.0f);

    // Arrangement block
    g.setColour (kSurface.withAlpha (0.28f));
    g.fillRoundedRectangle (juce::Rectangle<float> (36.0f, 466.0f, 648.0f, 238.0f), 14.0f);
    g.setColour (kBorder.withAlpha (0.6f));
    g.drawRoundedRectangle (juce::Rectangle<float> (36.5f, 466.5f, 647.0f, 237.0f), 14.0f, 1.0f);

    g.setColour (kBorder.withAlpha (0.6f));
    g.fillRect (36.0f, 452.0f, 648.0f, 1.0f);

    g.setColour (kAccent);
    g.fillEllipse (44.0f, 44.0f, 7.0f, 7.0f);
}

void VortexAudioProcessorEditor::resized()
{
    titleLabel.setBounds (60, 30, 300, 40);
    subtitleLabel.setBounds (62, 68, 420, 18);

    bpmCaption.setBounds (50, 108, 200, 16);
    bpmValue.setBounds (50, 126, 220, 52);
    targetLabel.setBounds (50, 178, 226, 26);

    analysisLabel.setBounds (316, 112, 352, 74);
    sourceLabel.setBounds (316, 182, 352, 22);

    loadButton.setBounds (36, 232, 150, 38);
    barsBox.setBounds (196, 232, 118, 38);
    gridBox.setBounds (324, 232, 118, 38);
    sliceButton.setBounds (452, 232, 232, 38);

    progressBar.setBounds (36, 282, 648, 8);

    dragTile.setBounds (36, 306, 328, 132);
    statusLabel.setBounds (392, 316, 280, 112);

    arrangeLabel.setBounds (50, 476, 620, 16);
    styleBox.setBounds (50, 498, 190, 34);
    transposeBox.setBounds (250, 498, 170, 34);
    shuffleButton.setBounds (430, 498, 100, 34);
    generateButton.setBounds (540, 498, 130, 34);

    constexpr int tileWidth = 316;
    constexpr int tileHeight = 44;
    constexpr int tileGapX = 16;
    constexpr int tileGapY = 8;

    for (size_t i = 0; i < variationTiles.size(); ++i)
    {
        const auto col = static_cast<int> (i % 2);
        const auto row = static_cast<int> (i / 2);
        const auto x = 50 + col * (tileWidth + tileGapX);
        const auto y = 544 + row * (tileHeight + tileGapY);
        variationTiles[i]->setBounds (x, y, tileWidth, tileHeight);
    }

    footerLabel.setBounds (36, 726, 648, 20);
}
//==============================================================================
vortex::engine::EngineRequest VortexAudioProcessorEditor::makeRequest() const
{
    const auto state = processorRef.getSessionState();

    vortex::engine::EngineRequest request;
    request.inputPath = state.samplePath.toStdString();
    request.loopSettings.bars = state.bars;
    request.loopSettings.beatsPerBar = 4;
    request.loopSettings.slicesPerBar = state.slicesPerBar;

    request.loopSettings.targetBpm = effectiveTargetBpm();
    request.loopSettings.transposeSemitones = state.transposeSemitones;
    request.manualSourceBpm = state.manualSourceBpm;

    request.variationSeed = state.variationSeed;
    request.variationStyles.clear();

    if (state.variationStyle >= 1 && state.variationStyle <= 6)
        request.variationStyles.push_back (static_cast<vortex::arrangement::VariationStyle> (state.variationStyle - 1));

    return request;
}

juce::File VortexAudioProcessorEditor::renderFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Vortex")
        .getChildFile ("Renders");
}

juce::String VortexAudioProcessorEditor::baseNameForFile() const
{
    if (analysed.ok)
    {
        const juce::File source (juce::String (analysed.sourceName));
        return source.getFileNameWithoutExtension();
    }

    return "Vortex Loop";
}

juce::String VortexAudioProcessorEditor::destinationText() const
{
    const auto state = processorRef.getSessionState();
    const auto bpm = effectiveTargetBpm();

    return juce::String (state.bars) + " bars   -   " + juce::String (state.slicesPerBar)
         + " slices/bar   -   target " + juce::String (bpm, 1) + " BPM";
}

//==============================================================================
void VortexAudioProcessorEditor::timerCallback()
{
    reapRetiredJobs();

    const auto bpm = processorRef.getHostBpm();
    bpmValue.setText (juce::String (bpm, 1), juce::dontSendNotification);
    targetLabel.setText (destinationText(), juce::dontSendNotification);

    progressValue = static_cast<double> (jobProgress.load());
    progressBar.repaint();

    if (job != nullptr)
    {
        const juce::ScopedLock lock (jobStatusLock);
        statusLabel.setText (jobStatus, juce::dontSendNotification);
    }
    else if (rendered.ok && std::abs (effectiveTargetBpm() - rendered.plan.targetBpm) > 0.01)
    {
        // The host tempo moved after the loop was rendered: the exported WAV no
        // longer matches the session, so do not let it be dragged by mistake.
        invalidateRender ("Host tempo changed - press SLICE to re-render at the new tempo.");
    }
}

void VortexAudioProcessorEditor::chooseSample()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a melodic sample",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fileChooser)
                          {
                              if (safe == nullptr)
                                  return;

                              const auto file = fileChooser.getResult();

                              if (file.existsAsFile())
                                  safe->beginLoad (file);
                          });
}

void VortexAudioProcessorEditor::beginLoad (const juce::File& file)
{
    cancelJob();

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    auto state = processorRef.getSessionState();
    state.samplePath = file.getFullPathName();
    processorRef.setSessionState (state);

    analysed = {};
    rendered = {};
    lastExportedFile = juce::File();
    clearExportedVariations();
    dragTile.setReady (false);
    jobProgress.store (0.0f);
    progressValue = 0.0;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Reading " + file.getFileName();
    }

    statusLabel.setText ("Reading " + file.getFileName() + "...", juce::dontSendNotification);

    auto statusCallback = [this] (const juce::String& text)
    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = text;
    };

    auto finished = [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this), jobId]
                    (vortex::engine::EngineResult result, bool wasRender)
    {
        if (safe != nullptr)
            safe->onJobFinished (std::move (result), wasRender, jobId);
    };

    job = std::make_unique<VortexEngineJob> (engine,
                                             makeRequest(),
                                             false,
                                             vortex::AudioClip {},
                                             vortex::analysis::AnalysisResult {},
                                             jobProgress,
                                             std::move (statusCallback),
                                             std::move (finished));

    job->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::beginSlice()
{
    if (job != nullptr || ! analysed.ok)
        return;

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    rendered = {};
    lastExportedFile = juce::File();
    clearExportedVariations();
    dragTile.setReady (false);
    jobProgress.store (0.0f);
    progressValue = 0.0;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Preparing the slice";
    }

    auto statusCallback = [this] (const juce::String& text)
    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = text;
    };

    auto finished = [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this), jobId]
                    (vortex::engine::EngineResult result, bool wasRender)
    {
        if (safe != nullptr)
            safe->onJobFinished (std::move (result), wasRender, jobId);
    };

    job = std::make_unique<VortexEngineJob> (engine,
                                             makeRequest(),
                                             true,
                                             analysed.source,
                                             analysed.analysis,
                                             jobProgress,
                                             std::move (statusCallback),
                                             std::move (finished));

    job->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::onJobFinished (vortex::engine::EngineResult result, bool wasRender, std::uint64_t jobId)
{
    // A late callback from a cancelled/superseded job must never touch the
    // current job or its results; otherwise it could stop the new worker and
    // leave the editor stuck in the busy state forever.
    if (jobId == 0 || jobId != activeJobId || job == nullptr)
        return;

    activeJobId = 0;
    job->signalThreadShouldExit();
    job->stopThread (2000);

    if (! job->isThreadRunning())
        job.reset();
    else
        retiredJobs.push_back (std::move (job)); // never destroy a running thread

    jobProgress.store (result.ok ? 1.0f : 0.0f);
    progressValue = result.ok ? 1.0 : 0.0;

    if (! result.ok)
    {
        statusLabel.setText ("Failed: " + juce::String (result.error), juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, kWarning);
        dragTile.setReady (false);
        updateControls();
        return;
    }

    if (wasRender)
    {
        rendered = std::move (result);
        exportRenderedLoop();
    }
    else
    {
        analysed = std::move (result);
        updateAnalyserLabels();

        statusLabel.setColour (juce::Label::textColourId, kMuted);
        statusLabel.setText ("Analysed " + juce::String (analysed.sourceName)
                                 + "\nTempo, key and transients found - press SLICE.",
                             juce::dontSendNotification);

        if (! analysed.warnings.empty())
            statusLabel.setText ("Note: " + juce::String (analysed.warnings.front()) + "\nPress SLICE.",
                                 juce::dontSendNotification);
    }

    updateControls();
}

void VortexAudioProcessorEditor::cancelJob()
{
    activeJobId = 0;

    if (job == nullptr)
        return;

    // Do not block the message thread waiting for Rubber Band: retire the job
    // and let reapRetiredJobs() destroy it once the worker has wound down. Its
    // late callback is ignored because activeJobId no longer matches.
    job->requestCancel();
    retiredJobs.push_back (std::move (job));
    jobProgress.store (0.0f);
}

void VortexAudioProcessorEditor::reapRetiredJobs()
{
    for (auto it = retiredJobs.begin(); it != retiredJobs.end();)
    {
        if (it->get() == nullptr || ! (*it)->isThreadRunning())
            it = retiredJobs.erase (it);
        else
            ++it;
    }
}

void VortexAudioProcessorEditor::invalidateRender (const juce::String& reason)
{
    rendered = {};
    lastExportedFile = juce::File();
    clearExportedVariations();
    dragTile.setReady (false);

    if (analysed.ok && reason.isNotEmpty())
    {
        statusLabel.setColour (juce::Label::textColourId, kMuted);
        statusLabel.setText (reason, juce::dontSendNotification);
    }

    updateControls();
}

double VortexAudioProcessorEditor::effectiveTargetBpm() const
{
    const auto hostBpm = processorRef.getHostBpm();
    return (hostBpm >= 20.0 && hostBpm <= 300.0) ? hostBpm : 120.0;
}

void VortexAudioProcessorEditor::updateAnalyserLabels()
{
    if (! analysed.ok)
    {
        analysisLabel.setText ("No sample loaded.\nDrop a melodic sample below, or press LOAD SAMPLE.",
                               juce::dontSendNotification);
        sourceLabel.setText ({}, juce::dontSendNotification);
        return;
    }

    const auto& a = analysed.analysis;

    juce::String text;
    text << "TEMPO   " << juce::String (a.bpm, 1) << " BPM";

    if (a.bpmDetected)
        text << "   (" << juce::String (juce::roundToInt (a.bpmConfidence * 100.0)) << "% match)";
    else
        text << "   (fallback)";

    text << "\nKEY        " << juce::String (a.key.valid ? a.key.name() : "unknown");

    if (a.key.valid)
        text << "   (" << juce::String (juce::roundToInt (a.key.confidence * 100.0)) << "%)";

    text << "\nLENGTH  " << juce::String (a.durationSeconds, 2) << " s    -    PEAK   "
         << juce::String (a.peakDb, 1) << " dBFS"
         << "\nONSETS  " << juce::String (a.onsetCount) << "    -    "
         << juce::String (a.sampleRate / 1000.0, 1) << " kHz";

    analysisLabel.setText (text, juce::dontSendNotification);

    sourceLabel.setText (juce::String (analysed.sourceName) + "   -   " + juce::String (analysed.sourceFormat),
                         juce::dontSendNotification);
}

void VortexAudioProcessorEditor::updateControls()
{
    const bool busy = job != nullptr;
    const bool haveSample = analysed.ok;
    const auto state = processorRef.getSessionState();

    loadButton.setEnabled (! busy);
    barsBox.setEnabled (! busy);
    gridBox.setEnabled (! busy);
    styleBox.setEnabled (! busy);
    transposeBox.setEnabled (! busy);
    shuffleButton.setEnabled (! busy);
    sliceButton.setEnabled (! busy && haveSample);
    sliceButton.setButtonText (busy ? "WORKING..." : "SLICE");
    generateButton.setEnabled (! busy && haveSample);
    generateButton.setButtonText (busy ? "WORKING..." : "GENERATE");

    juce::String arrangement;
    arrangement << "ARRANGEMENT   -   seed " << juce::String (static_cast<int> (state.variationSeed));

    if (state.transposeSemitones != 0)
        arrangement << "   -   transpose " << (state.transposeSemitones > 0 ? "+" : "")
                    << juce::String (state.transposeSemitones) << " st";

    arrangeLabel.setText (arrangement, juce::dontSendNotification);

    dragTile.setReady (rendered.ok && lastExportedFile.existsAsFile());
}

void VortexAudioProcessorEditor::exportRenderedLoop()
{
    exportedVariations.clear();
    rebuildVariationTiles();

    vortex::io::ExportSettings settings;
    settings.directory = renderFolder().getFullPathName().toStdString();
    settings.baseName = baseNameForFile().toStdString();
    settings.writeSlices = false;

    vortex::io::ExportResult exportResult;
    std::string error;

    if (! vortex::io::exportLoop (rendered.loopAudio, rendered.plan, rendered.analysis.key,
                                  settings, exportResult, &error))
    {
        statusLabel.setColour (juce::Label::textColourId, kWarning);
        statusLabel.setText ("Loop rendered, but the WAV could not be written:\n" + juce::String (error),
                             juce::dontSendNotification);
        dragTile.setReady (false);
        return;
    }

    lastExportedFile = juce::File (juce::String (exportResult.loopPath));
    dragTile.setReady (true);

    const auto& plan = rendered.plan;

    for (const auto& variation : rendered.variations)
    {
        auto variationSettings = settings;
        variationSettings.variantSuffix = vortex::arrangement::variationStyleKey (variation.spec.style);

        vortex::io::ExportResult variationResult;
        std::string variationError;

        if (! vortex::io::exportLoop (variation.audio, plan, rendered.analysis.key,
                                      variationSettings, variationResult, &variationError))
            continue;

        juce::String subtitle = "drag to FL Studio";

        if (plan.targetKeyRoot >= 0 && plan.targetKeyRoot <= 11)
            subtitle = "drag to FL   -   " + juce::String (vortex::analysis::keyName (plan.targetKeyRoot,
                                                                                      rendered.analysis.key.minor));

        exportedVariations.push_back ({ juce::File (juce::String (variationResult.loopPath)),
                                        juce::String (vortex::arrangement::variationStyleName (variation.spec.style)),
                                        subtitle });
    }

    rebuildVariationTiles();

    juce::String text;
    text << "Loop ready: " << juce::String (plan.bars) << " bars at "
         << juce::String (plan.targetBpm, 1) << " BPM   -   "
         << juce::String (plan.sliceCount) << " slices"
         << "\nStretch " << juce::String (plan.timeRatio, 3) << "x";

    if (plan.tiled)
        text << "   -   source tiled";

    if (plan.pitchSemitones != 0)
        text << "\nTranspose " << (plan.pitchSemitones > 0 ? "+" : "")
             << juce::String (plan.pitchSemitones) << " st";

    if (! exportedVariations.empty())
        text << "\n" << juce::String (static_cast<int> (exportedVariations.size()))
             << " variations ready below - drag any tile.";

    if (! rendered.warnings.empty())
        text << "\nNote: " << juce::String (rendered.warnings.front());

    statusLabel.setColour (juce::Label::textColourId, kMuted);
    statusLabel.setText (text, juce::dontSendNotification);
}

void VortexAudioProcessorEditor::clearExportedVariations()
{
    exportedVariations.clear();
    variationTiles.clear();
}

void VortexAudioProcessorEditor::rebuildVariationTiles()
{
    variationTiles.clear();

    for (size_t i = 0; i < exportedVariations.size(); ++i)
    {
        auto tile = std::make_unique<VortexVariationTile>();
        tile->setLabels (exportedVariations[i].title, exportedVariations[i].subtitle);
        tile->onDragStart = [this, i] { startVariationDrag (static_cast<int> (i)); };
        addAndMakeVisible (*tile);
        variationTiles.push_back (std::move (tile));
    }

    resized();
}

void VortexAudioProcessorEditor::startVariationDrag (int index)
{
    if (index < 0 || static_cast<size_t> (index) >= exportedVariations.size())
        return;

    const auto& file = exportedVariations[static_cast<size_t> (index)].file;

    if (! file.existsAsFile())
        return;

    auto* source = index < static_cast<int> (variationTiles.size())
                       ? variationTiles[static_cast<size_t> (index)].get()
                       : nullptr;

    performExternalDragDropOfFiles ({ file.getFullPathName() }, false, source,
                                    [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this)]
                                    {
                                        if (safe != nullptr)
                                            safe->statusLabel.setText ("Variation drag finished - keep the file wherever you dropped it.",
                                                                       juce::dontSendNotification);
                                    });
}

void VortexAudioProcessorEditor::startExportDrag()
{
    if (! lastExportedFile.existsAsFile())
    {
        if (! rendered.ok)
            return;

        exportRenderedLoop();
    }

    if (! lastExportedFile.existsAsFile())
        return;

    performExternalDragDropOfFiles ({ lastExportedFile.getFullPathName() }, false, &dragTile,
                                    [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this)]
                                    {
                                        if (safe != nullptr)
                                            safe->statusLabel.setText ("Drag finished - keep the file wherever you dropped it.",
                                                                       juce::dontSendNotification);
                                    });
}

bool VortexAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.size() != 1)
        return false;

    const auto extension = juce::File (files[0]).getFileExtension().toLowerCase();
    return extension == ".wav" || extension == ".aif" || extension == ".aiff"
        || extension == ".flac" || extension == ".mp3" || extension == ".ogg";
}

void VortexAudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dropHighlight = true;
    repaint();
}

void VortexAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    dropHighlight = false;
    repaint();
}

void VortexAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    repaint();

    if (files.isEmpty())
        return;

    const juce::File dropped (files[0]);

    if (dropped.existsAsFile())
        beginLoad (dropped);
}