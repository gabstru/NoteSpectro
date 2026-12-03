#pragma once

#include "PluginProcessor.h"
#include "SpectrogramView.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <set>

class MidiDragExportButton : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    std::function<juce::File()> onPrepareDragFile;
    std::function<void()> onClickSaveFile;

    MidiDragExportButton()
    {
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        const juce::Colour bg = isHovered ? juce::Colour(0xff00c853) : juce::Colour(0xff009640);
        g.setColour(bg);
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(juce::Colour(0xffb9f6ca).withAlpha(0.85f));
        g.drawRoundedRectangle(r, 4.0f, 1.0f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(11.5f).withStyle("Bold"));
        g.drawText("Drag / Save MIDI", getLocalBounds(), juce::Justification::centred, false);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        isHovered = true;
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        isHovered = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        dragTriggered = false;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragTriggered || e.getDistanceFromDragStart() < 5)
            return;

        dragTriggered = true;
        if (onPrepareDragFile)
        {
            const juce::File midiFile = onPrepareDragFile();
            if (midiFile.existsAsFile())
            {
                juce::DragAndDropContainer::performExternalDragDropOfFiles(
                        juce::StringArray { midiFile.getFullPathName() }, false, this);
            }
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!dragTriggered && getLocalBounds().contains(e.getPosition()))
        {
            if (onClickSaveFile)
                onClickSaveFile();
        }
        dragTriggered = false;
    }

private:
    bool isHovered = false;
    bool dragTriggered = false;
};

class NoteSpectroAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::ChangeListener,
                                        private juce::Timer
{
public:
    explicit NoteSpectroAudioProcessorEditor(NoteSpectroAudioProcessor&);
    ~NoteSpectroAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void timerCallback() override;
    void refreshFromProcessor();
    void updatePlayheadFromProcessor();
    void updateListenButtonAppearance();
    void updateGridButtonAppearance();
    void updateFundamentalsButtonAppearance();

    juce::File buildTempMidiFileForDrag() const;
    void launchSaveMidiDialog();

    NoteSpectroAudioProcessor& audioProcessor;

    juce::Label rangeLabel;
    juce::Slider rangeSlider;

    juce::Label contrastLabel;
    juce::Slider contrastSlider;

    juce::TextButton fundamentalsButton;
    juce::TextButton gridButton;
    juce::TextButton listenButton;

    MidiDragExportButton midiExportButton;
    juce::TextButton clearChordButton { "Clear" };

    SpectrogramView spectrogramView;

    std::shared_ptr<const CqtResult> displayedCqt;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::set<int> selectedMidiNotes;
    HoverNoteInfo hoverInfo;
    ChordIdentification chordInfo;

    juce::Rectangle<int> topStatusArea;
    juce::Rectangle<int> chordBarArea;
    juce::Rectangle<int> bottomBarArea;

    bool lastRecordingState = false;
    bool lastAnalyzingState = false;
    bool lastListenState = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteSpectroAudioProcessorEditor)
};