#pragma once

#include "PluginProcessor.h"
#include "SpectrogramView.h"

#include <juce_gui_basics/juce_gui_basics.h>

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

    NoteSpectroAudioProcessor& audioProcessor;

    juce::Label rangeLabel;
    juce::Slider rangeSlider;

    juce::Label contrastLabel;
    juce::Slider contrastSlider;

    juce::TextButton fundamentalsButton;
    juce::TextButton gridButton;
    juce::TextButton listenButton;
    juce::TextButton clearChordButton { "Clear" };

    SpectrogramView spectrogramView;

    std::shared_ptr<const CqtResult> displayedCqt;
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