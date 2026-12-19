#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include "Plugin/PluginProcessor.h"

/** Custom drag tile that starts an OS-level file drag when dragged. */
class VortexDragTile : public juce::Component
{
public:
    std::function<void()> onDragStart;

    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hovered = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }

private:
    bool hovered = false;
    bool dragging = false;
};

/**
    Phase 0 spike editor: verifies host tempo readout, live click sync and
    external drag-and-drop of a rendered WAV onto FL Studio's Playlist.
    The full visual identity arrives in Phase 3.
*/
class VortexAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   public juce::DragAndDropContainer,
                                   public juce::FileDragAndDropTarget,
                                   private juce::Timer
{
public:
    explicit VortexAudioProcessorEditor (VortexAudioProcessor&);
    ~VortexAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    juce::File buildRenderFile (int bars) const;
    bool renderTestWav (int bars);
    void startExportDrag();

    VortexAudioProcessor& processorRef;

    juce::Label titleLabel, subtitleLabel;
    juce::Label bpmCaption, bpmValue;
    juce::Label transportLabel, sampleRateLabel;
    juce::Label dropLabel, footerLabel;
    juce::TextButton renderButton { "Render 2-bar test WAV" };
    VortexDragTile dragTile;

    juce::File lastExportedFile;
    bool dropHighlight = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexAudioProcessorEditor)
};
