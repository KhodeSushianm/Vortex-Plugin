#include "Plugin/PluginEditor.h"

#include "Core/WavExport.h"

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
} // namespace

//==============================================================================
void VortexDragTile::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (hovered ? kSurfaceHi : kSurface);
    g.fillRoundedRectangle (bounds, 14.0f);

    g.setColour (hovered ? kAccent.withAlpha (0.85f) : kBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 14.0f, 1.0f);

    g.setColour (hovered ? kText : kAccent);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText ("DRAG TO FL STUDIO", bounds.removeFromTop (bounds.getHeight() * 0.56f),
                juce::Justification::centredBottom, false);

    g.setColour (kMuted);
    g.setFont (juce::Font (juce::FontOptions (12.5f)));
    g.drawText ("drop on Playlist / Channel Rack", bounds.reduced (10.0f, 6.0f),
                juce::Justification::centredTop, false);
}

void VortexDragTile::mouseDrag (const juce::MouseEvent& e)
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
    : AudioProcessorEditor (&p), processorRef (p)
{
    setOpaque (true);
    setResizable (false, false);
    setSize (640, 420);

    titleLabel.setText ("VORTEX", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, kText);
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("melodic sampler  ·  phase 0 spike", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (subtitleLabel);

    bpmCaption.setText ("HOST TEMPO", juce::dontSendNotification);
    bpmCaption.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    bpmCaption.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (bpmCaption);

    bpmValue.setText ("120.0", juce::dontSendNotification);
    bpmValue.setFont (juce::Font (juce::FontOptions (44.0f, juce::Font::bold)));
    bpmValue.setColour (juce::Label::textColourId, kAccent);
    addAndMakeVisible (bpmValue);

    transportLabel.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
    transportLabel.setJustificationType (juce::Justification::centredRight);
    transportLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (transportLabel);

    sampleRateLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
    sampleRateLabel.setJustificationType (juce::Justification::centredRight);
    sampleRateLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (sampleRateLabel);

    renderButton.setColour (juce::TextButton::buttonColourId, kSurface);
    renderButton.setColour (juce::TextButton::buttonOnColourId, kSurfaceHi);
    renderButton.setColour (juce::TextButton::textColourOffId, kText);
    renderButton.setColour (juce::TextButton::textColourOnId, kText);
    renderButton.onClick = [this]
    {
        renderTestWav (2);
    };
    addAndMakeVisible (renderButton);

    dragTile.onDragStart = [this]
    {
        startExportDrag();
    };
    addAndMakeVisible (dragTile);

    dropLabel.setText ("Drop a melodic sample here (incoming drag-and-drop test)", juce::dontSendNotification);
    dropLabel.setJustificationType (juce::Justification::centred);
    dropLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    dropLabel.setColour (juce::Label::textColourId, kMuted);
    dropLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (dropLabel);

    footerLabel.setText ("VST3 instrument  ·  JUCE 9.0.7  ·  Rubber Band 4.0.0", juce::dontSendNotification);
    footerLabel.setJustificationType (juce::Justification::centredLeft);
    footerLabel.setFont (juce::Font (juce::FontOptions (11.5f)));
    footerLabel.setColour (juce::Label::textColourId, kMuted.withAlpha (0.8f));
    addAndMakeVisible (footerLabel);

    startTimerHz (10);
    timerCallback();
}

void VortexAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);

    juce::ColourGradient grad (juce::Colour::fromRGB (26, 29, 36), 0.0f, 0.0f,
                               juce::Colour::fromRGB (11, 12, 15), static_cast<float> (getWidth()),
                               static_cast<float> (getHeight()), false);
    g.setGradientFill (grad);
    g.fillAll();

    // Outer panel
    const auto panel = getLocalBounds().toFloat().reduced (16.0f);
    g.setColour (kPanel);
    g.fillRoundedRectangle (panel, 18.0f);
    g.setColour (kBorder);
    g.drawRoundedRectangle (panel.reduced (0.5f), 18.0f, 1.0f);

    // BPM block backdrop
    const auto bpmArea = juce::Rectangle<float> (36.0f, 92.0f, 240.0f, 92.0f);
    g.setColour (kSurface.withAlpha (0.55f));
    g.fillRoundedRectangle (bpmArea, 14.0f);
    g.setColour (kBorder.withAlpha (0.7f));
    g.drawRoundedRectangle (bpmArea.reduced (0.5f), 14.0f, 1.0f);

    // Drop zone
    const auto dropArea = juce::Rectangle<float> (36.0f, 316.0f, 568.0f, 52.0f);
    g.setColour (dropHighlight ? kAccent.withAlpha (0.16f) : kSurface.withAlpha (0.35f));
    g.fillRoundedRectangle (dropArea, 12.0f);
    g.setColour (dropHighlight ? kAccent : kBorder.withAlpha (0.8f));
    g.drawRoundedRectangle (dropArea.reduced (0.5f), 12.0f, 1.0f);

    // Divider
    g.setColour (kBorder.withAlpha (0.6f));
    g.fillRect (36.0f, 372.0f, 568.0f, 1.0f);

    // Small accent dot
    g.setColour (kAccent);
    g.fillEllipse (44.0f, 46.0f, 7.0f, 7.0f);
}

void VortexAudioProcessorEditor::resized()
{
    titleLabel.setBounds (60, 34, 260, 40);
    subtitleLabel.setBounds (62, 70, 320, 18);

    bpmCaption.setBounds (50, 100, 200, 16);
    bpmValue.setBounds (50, 118, 220, 56);

    transportLabel.setBounds (300, 104, 304, 22);
    sampleRateLabel.setBounds (300, 132, 304, 20);

    renderButton.setBounds (44, 214, 240, 44);
    dragTile.setBounds (300, 200, 296, 112);

    dropLabel.setBounds (36, 316, 568, 52);
    footerLabel.setBounds (44, 380, 552, 20);
}

void VortexAudioProcessorEditor::timerCallback()
{
    const double bpm = processorRef.getHostBpm();
    const double sr = processorRef.getHostSampleRate();
    const bool playing = processorRef.isHostPlaying();

    bpmValue.setText (juce::String (bpm, 1), juce::dontSendNotification);

    transportLabel.setText (playing ? "HOST TRANSPORT: PLAYING" : "HOST TRANSPORT: STOPPED",
                            juce::dontSendNotification);
    transportLabel.setColour (juce::Label::textColourId, playing ? kAccent : kMuted);

    juce::String info;
    info << "Sample rate: " << juce::String (sr, 0) << " Hz";

    if (! processorRef.hasHostTempo())
        info << "  ·  host tempo fallback 120";

    sampleRateLabel.setText (info, juce::dontSendNotification);
}

juce::File VortexAudioProcessorEditor::buildRenderFile (int bars) const
{
    const juce::String name = "Vortex_Test_" + juce::String (processorRef.getHostBpm(), 1)
                            + "bpm_" + juce::String (bars) + "bars.wav";

    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Vortex")
        .getChildFile ("Renders")
        .getChildFile (name);
}

bool VortexAudioProcessorEditor::renderTestWav (int bars)
{
    const auto buffer = processorRef.renderTestLoop (bars);
    const auto file = buildRenderFile (bars);

    const bool ok = vortex::io::writeWav24 (file, buffer, processorRef.getHostSampleRate());

    if (ok)
    {
        lastExportedFile = file;
        dropLabel.setText ("Rendered: " + file.getFullPathName(), juce::dontSendNotification);
        dropLabel.setTooltip (file.getFullPathName());
    }
    else
    {
        dropLabel.setText ("Render failed — could not write WAV", juce::dontSendNotification);
    }

    return ok;
}

void VortexAudioProcessorEditor::startExportDrag()
{
    if (! renderTestWav (2))
        return;

    performExternalDragDropOfFiles ({ lastExportedFile.getFullPathName() },
                                    false,
                                    &dragTile,
                                    [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this)]
                                    {
                                        if (safe != nullptr)
                                            safe->dropLabel.setText ("Drag finished", juce::dontSendNotification);
                                    });
}

bool VortexAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! files.isEmpty();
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
    dropLabel.setText ("Dropped: " + dropped.getFileName()
                           + "  (" + juce::String (dropped.getSize() / 1024) + " KB)",
                       juce::dontSendNotification);
    dropLabel.setTooltip (dropped.getFullPathName());
}
