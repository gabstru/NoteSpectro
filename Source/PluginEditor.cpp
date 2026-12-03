#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace
{
    juce::String sanitizeMidiFileName(const juce::String& rawName)
    {
        juce::String cleaned;
        for (int i = 0; i < rawName.length(); ++i)
        {
            const juce::juce_wchar c = rawName[i];
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                || (c >= '0' && c <= '9') || c == '-' || c == '_')
            {
                cleaned += c;
            }
            else if (c == '#')
            {
                cleaned += "sharp";
            }
            else if (c == '/')
            {
                cleaned += "_over_";
            }
            else if (c == ' ')
            {
                cleaned += "_";
            }
        }

        return cleaned.isNotEmpty() ? cleaned : juce::String("Balaustra_Chord");
    }

    bool writeSelectedNotesMidiFile(const juce::File& targetFile, const std::set<int>& midiNotes)
    {
        if (midiNotes.empty())
            return false;

        constexpr int kTicksPerQuarter = 960;
        constexpr double kChordLengthTicks = 4.0 * static_cast<double>(kTicksPerQuarter); // 1 bar (4 beats)

        juce::MidiMessageSequence seq;
        for (int midiNote : midiNotes)
        {
            const int clamped = std::clamp(midiNote, 0, 127);
            seq.addEvent(juce::MidiMessage::noteOn(1, clamped, static_cast<juce::uint8>(100)), 0.0);
            seq.addEvent(juce::MidiMessage::noteOff(1, clamped, static_cast<juce::uint8>(0)), kChordLengthTicks);
        }

        seq.addEvent(juce::MidiMessage::endOfTrack(), kChordLengthTicks);
        seq.sort();
        seq.updateMatchedPairs();

        juce::MidiFile midiFile;
        midiFile.setTicksPerQuarterNote(kTicksPerQuarter);
        midiFile.addTrack(seq);

        if (targetFile.getParentDirectory() != juce::File())
            targetFile.getParentDirectory().createDirectory();

        if (targetFile.existsAsFile())
            targetFile.deleteFile();

        juce::FileOutputStream stream(targetFile);
        if (!stream.openedOk())
            return false;

        if (!midiFile.writeTo(stream))
            return false;

        stream.flush();
        return true;
    }
} // namespace

NoteSpectroAudioProcessorEditor::NoteSpectroAudioProcessorEditor(NoteSpectroAudioProcessor& p)
        : AudioProcessorEditor(&p), audioProcessor(p)
{
    const auto savedState = audioProcessor.getUiState();
    lastListenState = audioProcessor.isListenEnabled();

    // Range slider (dB)
    rangeLabel.setText("Range", juce::dontSendNotification);
    rangeLabel.setFont(juce::FontOptions(12.0f));
    rangeLabel.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    rangeLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(rangeLabel);

    rangeSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    rangeSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    rangeSlider.setRange(25.0, 80.0, 1.0);
    rangeSlider.setValue(static_cast<double>(savedState.dynamicRangeDb), juce::dontSendNotification);
    rangeSlider.setTooltip("Dynamic range (dB): lower to hide weak harmonics and noise");
    rangeSlider.onValueChange = [this]
    {
        const float val = static_cast<float>(rangeSlider.getValue());
        audioProcessor.setDynamicRangeDb(val);
        spectrogramView.setDynamicRangeDb(val);
    };
    addAndMakeVisible(rangeSlider);

    // Contrast slider (Gamma)
    contrastLabel.setText("Contrast", juce::dontSendNotification);
    contrastLabel.setFont(juce::FontOptions(12.0f));
    contrastLabel.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    contrastLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(contrastLabel);

    contrastSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    contrastSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    contrastSlider.setRange(0.6, 2.6, 0.05);
    contrastSlider.setValue(static_cast<double>(savedState.contrastGamma), juce::dontSendNotification);
    contrastSlider.setTooltip("Visual contrast: raise to highlight only the strongest notes");
    contrastSlider.onValueChange = [this]
    {
        const float val = static_cast<float>(contrastSlider.getValue());
        audioProcessor.setContrastGamma(val);
        spectrogramView.setContrastGamma(val);
    };
    addAndMakeVisible(contrastSlider);

    // Fundamentals overlay toggle
    fundamentalsButton.setClickingTogglesState(true);
    fundamentalsButton.setToggleState(savedState.fundamentalsEnabled, juce::dontSendNotification);
    fundamentalsButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff00838f));
    fundamentalsButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    fundamentalsButton.setTooltip("Highlight likely fundamental notes in cyan while dimming harmonics");
    fundamentalsButton.onClick = [this]
    {
        const bool on = fundamentalsButton.getToggleState();
        audioProcessor.setFundamentalsEnabled(on);
        spectrogramView.setFundamentalsOverlayEnabled(on);
        updateFundamentalsButtonAppearance();
        repaint(bottomBarArea);
    };
    updateFundamentalsButtonAppearance();
    addAndMakeVisible(fundamentalsButton);

    // Grid toggle
    gridButton.setClickingTogglesState(true);
    gridButton.setToggleState(savedState.gridVisible, juce::dontSendNotification);
    gridButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3949ab));
    gridButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    gridButton.onClick = [this]
    {
        const bool on = gridButton.getToggleState();
        audioProcessor.setGridVisible(on);
        spectrogramView.setGridVisible(on);
        updateGridButtonAppearance();
    };
    updateGridButtonAppearance();
    addAndMakeVisible(gridButton);

    // Listen toggle
    listenButton.setClickingTogglesState(true);
    listenButton.setToggleState(lastListenState, juce::dontSendNotification);
    listenButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff2e7d32));
    listenButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff3a3f4b));
    listenButton.setTooltip("ON: capture next DAW Play/Stop (auto-switches OFF after capture) - OFF: frozen + DAW playhead");
    listenButton.onClick = [this]
    {
        const bool on = listenButton.getToggleState();
        lastListenState = on;
        audioProcessor.setListenEnabled(on);
        updateListenButtonAppearance();
        updatePlayheadFromProcessor();
        repaint();
    };
    updateListenButtonAppearance();
    addAndMakeVisible(listenButton);

    // Drag / Save MIDI button (fixed slot inside CHORD bar)
    midiExportButton.setTooltip("Drag onto a DAW MIDI track, or click to save a .mid file");
    midiExportButton.onPrepareDragFile = [this] { return buildTempMidiFileForDrag(); };
    midiExportButton.onClickSaveFile = [this] { launchSaveMidiDialog(); };
    addChildComponent(midiExportButton);

    // Clear button (fixed slot inside CHORD bar)
    clearChordButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c313c));
    clearChordButton.setTooltip("Clear all selected rows (or right-click on spectrogram)");
    clearChordButton.onClick = [this] { spectrogramView.clearPinnedNotes(); };
    addChildComponent(clearChordButton);

    // Spectrogram view callbacks
    spectrogramView.setHoverCallback([this](const HoverNoteInfo& info)
                                     {
                                         hoverInfo = info;
                                         repaint(bottomBarArea);
                                     });

    spectrogramView.setChordSelectionCallback([this](const ChordIdentification& chord,
                                                     const std::set<int>& notes)
                                              {
                                                  selectedMidiNotes = notes;
                                                  audioProcessor.setPinnedNotes(notes);
                                                  chordInfo = chord;

                                                  const bool hasSel = chordInfo.hasSelection();
                                                  midiExportButton.setVisible(hasSel);
                                                  clearChordButton.setVisible(hasSel);

                                                  repaint(chordBarArea);
                                              });

    spectrogramView.setViewportCallback([this](bool hasCustom,
                                               double minSemi,
                                               double maxSemi,
                                               double minTime,
                                               double maxTime)
                                        {
                                            audioProcessor.setViewportState(hasCustom, minSemi, maxSemi, minTime, maxTime);
                                        });

    addAndMakeVisible(spectrogramView);

    refreshFromProcessor();

    setResizable(true, true);
    setResizeLimits(840, 460, 2600, 1500);
    setSize(savedState.editorWidth, savedState.editorHeight);

    audioProcessor.addChangeListener(this);
    startTimerHz(60);
}

NoteSpectroAudioProcessorEditor::~NoteSpectroAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.removeChangeListener(this);
}

void NoteSpectroAudioProcessorEditor::updateListenButtonAppearance()
{
    const bool enabled = listenButton.getToggleState();
    listenButton.setButtonText(enabled ? "Listen: ON" : "Listen: OFF");
}

void NoteSpectroAudioProcessorEditor::updateGridButtonAppearance()
{
    const bool visible = gridButton.getToggleState();
    gridButton.setButtonText(visible ? "Grid: ON" : "Grid: OFF");
}

void NoteSpectroAudioProcessorEditor::updateFundamentalsButtonAppearance()
{
    const bool enabled = fundamentalsButton.getToggleState();
    fundamentalsButton.setButtonText(enabled ? "Fundamentals: ON" : "Fundamentals: OFF");
}

juce::File NoteSpectroAudioProcessorEditor::buildTempMidiFileForDrag() const
{
    if (selectedMidiNotes.empty())
        return {};

    const juce::String baseName = sanitizeMidiFileName(
            chordInfo.primaryName.isNotEmpty() ? chordInfo.primaryName : juce::String("Balaustra_Chord"));

    const juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("Balaustra_MIDI");
    tempDir.createDirectory();

    const juce::File outFile = tempDir.getChildFile(baseName + ".mid");
    if (!writeSelectedNotesMidiFile(outFile, selectedMidiNotes))
        return {};

    return outFile;
}

void NoteSpectroAudioProcessorEditor::launchSaveMidiDialog()
{
    if (selectedMidiNotes.empty())
        return;

    const auto notesCopy = selectedMidiNotes;
    const juce::String baseName = sanitizeMidiFileName(
            chordInfo.primaryName.isNotEmpty() ? chordInfo.primaryName : juce::String("Balaustra_Chord"));

    const juce::File defaultFile = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
            .getChildFile(baseName + ".mid");

    fileChooser = std::make_unique<juce::FileChooser>("Export Chord MIDI", defaultFile, "*.mid");
    const int flags = juce::FileBrowserComponent::saveMode
                      | juce::FileBrowserComponent::canSelectFiles
                      | juce::FileBrowserComponent::warnAboutOverwriting;

    fileChooser->launchAsync(flags, [notesCopy](const juce::FileChooser& fc)
    {
        juce::File target = fc.getResult();
        if (target == juce::File())
            return;

        if (!target.hasFileExtension(".mid"))
            target = target.withFileExtension(".mid");

        writeSelectedNotesMidiFile(target, notesCopy);
    });
}

void NoteSpectroAudioProcessorEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    refreshFromProcessor();
}

void NoteSpectroAudioProcessorEditor::updatePlayheadFromProcessor()
{
    if (!displayedCqt || !displayedCqt->isValid()
        || !displayedCqt->hasCaptureStartTime
        || audioProcessor.isListenEnabled()
        || audioProcessor.isRecording())
    {
        spectrogramView.setPlayheadState(false, 0.0, false);
        return;
    }

    const auto host = audioProcessor.getHostPlayheadState();
    if (!host.hasTime)
    {
        spectrogramView.setPlayheadState(false, 0.0, false);
        return;
    }

    const double relTime = host.timeSeconds - displayedCqt->captureStartTimeSeconds;
    const bool inRange = (relTime >= 0.0 && relTime <= displayedCqt->durationSeconds);
    spectrogramView.setPlayheadState(inRange, relTime, host.isPlaying);
}

void NoteSpectroAudioProcessorEditor::timerCallback()
{
    const bool recordingNow = audioProcessor.isRecording();
    const bool analyzingNow = audioProcessor.isAnalyzing();
    const bool listenNow = audioProcessor.isListenEnabled();

    bool needsTopRepaint = false;

    if (listenNow != lastListenState)
    {
        lastListenState = listenNow;
        listenButton.setToggleState(listenNow, juce::dontSendNotification);
        updateListenButtonAppearance();
        needsTopRepaint = true;
    }

    if (recordingNow != lastRecordingState || analyzingNow != lastAnalyzingState)
    {
        lastRecordingState = recordingNow;
        lastAnalyzingState = analyzingNow;
        needsTopRepaint = true;
    }

    if (needsTopRepaint)
        repaint(topStatusArea);

    updatePlayheadFromProcessor();
}

void NoteSpectroAudioProcessorEditor::refreshFromProcessor()
{
    displayedCqt = audioProcessor.getLatestCqt();
    const auto state = audioProcessor.getUiState();
    selectedMidiNotes = state.pinnedNotes;

    rangeSlider.setValue(static_cast<double>(state.dynamicRangeDb), juce::dontSendNotification);
    contrastSlider.setValue(static_cast<double>(state.contrastGamma), juce::dontSendNotification);

    gridButton.setToggleState(state.gridVisible, juce::dontSendNotification);
    updateGridButtonAppearance();

    fundamentalsButton.setToggleState(state.fundamentalsEnabled, juce::dontSendNotification);
    updateFundamentalsButtonAppearance();

    lastListenState = audioProcessor.isListenEnabled();
    listenButton.setToggleState(lastListenState, juce::dontSendNotification);
    updateListenButtonAppearance();

    spectrogramView.restoreSession(displayedCqt,
                                   state.dynamicRangeDb,
                                   state.contrastGamma,
                                   state.gridVisible,
                                   state.fundamentalsEnabled,
                                   state.pinnedNotes,
                                   state.hasCustomViewport,
                                   state.viewMinSemi,
                                   state.viewMaxSemi,
                                   state.viewMinTime,
                                   state.viewMaxTime);

    chordInfo = spectrogramView.getCurrentChordInfo();
    const bool hasSel = chordInfo.hasSelection();
    midiExportButton.setVisible(hasSel);
    clearChordButton.setVisible(hasSel);

    updatePlayheadFromProcessor();
    repaint();
}

void NoteSpectroAudioProcessorEditor::resized()
{
    if (getWidth() >= 840 && getHeight() >= 460)
        audioProcessor.setEditorSize(getWidth(), getHeight());

    auto bounds = getLocalBounds().reduced(10);

    auto topBar = bounds.removeFromTop(30);
    listenButton.setBounds(topBar.removeFromRight(96));
    topBar.removeFromRight(6);
    gridButton.setBounds(topBar.removeFromRight(78));
    topBar.removeFromRight(6);
    fundamentalsButton.setBounds(topBar.removeFromRight(136));
    topBar.removeFromRight(10);

    contrastSlider.setBounds(topBar.removeFromRight(72));
    contrastLabel.setBounds(topBar.removeFromRight(56));
    topBar.removeFromRight(6);

    rangeSlider.setBounds(topBar.removeFromRight(72));
    rangeLabel.setBounds(topBar.removeFromRight(42));
    topBar.removeFromRight(8);

    topStatusArea = topBar;

    bounds.removeFromTop(8);
    bottomBarArea = bounds.removeFromBottom(24);
    bounds.removeFromBottom(6);

    // Barra CHORD sempre riservata con altezza fissa -> zero resize dello spettrogramma
    chordBarArea = bounds.removeFromBottom(32);
    auto innerChord = chordBarArea.reduced(6, 4);
    clearChordButton.setBounds(innerChord.removeFromRight(58));
    innerChord.removeFromRight(6);
    midiExportButton.setBounds(innerChord.removeFromRight(118));
    bounds.removeFromBottom(6);

    spectrogramView.setBounds(bounds);
}

void NoteSpectroAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff14161a));

    // --- Top bar: Status LED + analysis info + @bucaaa tag ---
    const bool recording = audioProcessor.isRecording();
    const bool analyzing = audioProcessor.isAnalyzing();
    const bool listening = audioProcessor.isListenEnabled();

    juce::Colour dotColour = listening ? juce::Colours::mediumseagreen : juce::Colours::grey;
    if (recording)
        dotColour = juce::Colours::orangered;
    else if (analyzing)
        dotColour = juce::Colours::gold;

    g.setColour(dotColour);
    g.fillEllipse(static_cast<float>(topStatusArea.getX()),
                  static_cast<float>(topStatusArea.getCentreY() - 5),
                  10.0f, 10.0f);

    juce::String statusText;
    if (recording)
    {
        statusText = "LISTENING... Press STOP to analyze";
    }
    else if (analyzing)
    {
        statusText = "ANALYZING CQT...";
    }
    else if (displayedCqt && displayedCqt->isValid())
    {
        const juce::String prefix = listening ? "" : "[FROZEN]  ";
        statusText = prefix + juce::String::formatted(
                "%.2f s  |  CQT %.1f ms",
                displayedCqt->durationSeconds,
                displayedCqt->computeTimeMs);
    }
    else if (!listening)
    {
        statusText = "Frozen (OFF)  |  Enable 'Listen' to capture";
    }
    else
    {
        statusText = "Ready  |  Press PLAY then STOP in your DAW";
    }

    const auto statusArea = topStatusArea.withTrimmedLeft(18);
    const juce::Font statusFont(juce::FontOptions(13.5f));
    const juce::Font tagFont(juce::FontOptions(16.5f).withStyle("Bold"));
    const juce::String tagText = "@bucaaa";

    const int tagWidth = static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(tagFont, tagText))) + 4;
    const int tagGap = 14;
    const int maxStatusWidth = std::max(0, statusArea.getWidth() - tagWidth - tagGap);
    const int measuredStatusWidth = static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(statusFont, statusText)));
    const int drawnStatusWidth = std::min(measuredStatusWidth, maxStatusWidth);

    g.setColour(juce::Colours::white.withAlpha(0.9f));
    g.setFont(statusFont);
    g.drawText(statusText,
               statusArea.withWidth(drawnStatusWidth),
               juce::Justification::centredLeft, true);

    if (statusArea.getWidth() >= tagWidth + tagGap)
    {
        const auto tagArea = statusArea.withTrimmedLeft(drawnStatusWidth + tagGap)
                .withWidth(tagWidth);
        g.setColour(juce::Colours::white);
        g.setFont(tagFont);
        g.drawText(tagText, tagArea, juce::Justification::centredLeft, false);
    }

    // --- Fixed Chord Bar (sempre visibile, zero resize dello spettrogramma) ---
    if (chordInfo.hasSelection())
    {
        g.setColour(juce::Colour(0xff182320));
        g.fillRoundedRectangle(chordBarArea.toFloat(), 5.0f);
        g.setColour(juce::Colour(0xff00e676).withAlpha(0.65f));
        g.drawRoundedRectangle(chordBarArea.toFloat(), 5.0f, 1.0f);

        auto content = chordBarArea.reduced(10, 0);
        content.removeFromRight(192);

        g.setColour(juce::Colour(0xff00e676).withAlpha(0.85f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("CHORD", content.removeFromLeft(54), juce::Justification::centredLeft, false);

        const juce::Font chordFont(juce::FontOptions(16.0f).withStyle("Bold"));
        g.setFont(chordFont);
        const int primaryW = std::min(220,
                                      static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(chordFont, chordInfo.primaryName))) + 10);

        g.setColour(juce::Colour(0xffb9f6ca));
        g.drawText(chordInfo.primaryName, content.removeFromLeft(primaryW),
                   juce::Justification::centredLeft, true);

        if (chordInfo.alternatives.isNotEmpty())
        {
            const juce::String altText = "(alt: " + chordInfo.alternatives + ")";
            const juce::Font altFont(juce::FontOptions(12.0f));
            g.setFont(altFont);
            const int altW = std::min(220,
                                      static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(altFont, altText))) + 12);

            g.setColour(juce::Colours::white.withAlpha(0.62f));
            g.drawText(altText, content.removeFromLeft(altW),
                       juce::Justification::centredLeft, true);
        }

        const juce::String voicesText = "Notes (" + juce::String(chordInfo.noteCount)
                                        + "):  " + chordInfo.notesSummary;
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(voicesText, content.withTrimmedLeft(8),
                   juce::Justification::centredRight, true);
    }
    else
    {
        g.setColour(juce::Colour(0xff1a1d24));
        g.fillRoundedRectangle(chordBarArea.toFloat(), 5.0f);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawRoundedRectangle(chordBarArea.toFloat(), 5.0f, 1.0f);

        auto content = chordBarArea.reduced(10, 0);
        g.setColour(juce::Colours::white.withAlpha(0.32f));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("CHORD", content.removeFromLeft(54), juce::Justification::centredLeft, false);

        g.setColour(juce::Colours::white.withAlpha(0.42f));
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("Click notes on the grid or keyboard to detect a chord and export MIDI",
                   content, juce::Justification::centredLeft, true);
    }

    // --- Bottom bar: Live note inspector + frame peaks/fundamentals ---
    g.setColour(juce::Colour(0xff1a1d24));
    g.fillRoundedRectangle(bottomBarArea.toFloat(), 4.0f);

    auto innerBottom = bottomBarArea.reduced(8, 0);
    g.setFont(juce::FontOptions(12.0f));

    if (hoverInfo.valid)
    {
        const juce::String centsStr = (hoverInfo.centsOffset >= 0)
                                      ? ("+" + juce::String(hoverInfo.centsOffset) + " ct")
                                      : (juce::String(hoverInfo.centsOffset) + " ct");

        const juce::String leftText = juce::String::formatted(
                "%s  (%s  |  %.1f Hz)  -  t = %.2f s  -  %.1f dB",
                hoverInfo.noteName.toRawUTF8(),
                centsStr.toRawUTF8(),
                hoverInfo.freqHz,
                hoverInfo.timeSeconds,
                hoverInfo.magnitudeDb);

        auto rightPart = innerBottom.removeFromRight(innerBottom.getWidth() / 2);

        g.setColour(juce::Colour(0xffffb74d));
        g.drawText(leftText, innerBottom, juce::Justification::centredLeft, true);

        const juce::String peaksPrefix = spectrogramView.isFundamentalsOverlayEnabled()
                                         ? "Fundamentals:  "
                                         : "Frame peaks:  ";
        const juce::Colour peaksColour = spectrogramView.isFundamentalsOverlayEnabled()
                                         ? juce::Colour(0xff4dffe2)
                                         : juce::Colours::white.withAlpha(0.85f);

        g.setColour(peaksColour);
        g.drawText(peaksPrefix + hoverInfo.framePeaksSummary,
                   rightPart, juce::Justification::centredRight, true);
    }
    else
    {
        g.setColour(juce::Colours::white.withAlpha(0.5f));
        g.drawText("Click: select note - Right-click: clear - Drag: pan - Wheel: scroll - Alt+Wheel: zoom notes - Cmd/Ctrl+Wheel: zoom time - Double-click: reset",
                   innerBottom, juce::Justification::centredLeft, true);
    }
}