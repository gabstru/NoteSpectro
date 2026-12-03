#pragma once

#include "AudioCaptureEngine.h"
#include "CqtAnalyzer.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <set>

struct HostPlayheadState
{
    bool isPlaying = false;
    bool hasTime = false;
    double timeSeconds = 0.0;
};

struct PluginUiState
{
    float dynamicRangeDb = 55.0f;
    float contrastGamma = 1.3f;
    bool gridVisible = true;
    bool fundamentalsEnabled = true;

    std::set<int> pinnedNotes;

    bool hasCustomViewport = false;
    double viewMinSemi = 0.0;
    double viewMaxSemi = 84.0;
    double viewMinTime = 0.0;
    double viewMaxTime = 1.0;

    int editorWidth = 1160;
    int editorHeight = 680;
};

class NoteSpectroAudioProcessor : public juce::AudioProcessor,
                                  public juce::ChangeBroadcaster
{
public:
    NoteSpectroAudioProcessor();
    ~NoteSpectroAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    std::shared_ptr<const CqtResult> getLatestCqt() const;
    bool isRecording() const noexcept { return captureEngine.isRecording(); }
    bool isAnalyzing() const noexcept { return analyzing.load(std::memory_order_relaxed); }
    HostPlayheadState getHostPlayheadState() const noexcept;

    void setListenEnabled(bool enabled) noexcept
    {
        listenEnabled.store(enabled, std::memory_order_relaxed);
    }
    bool isListenEnabled() const noexcept
    {
        return listenEnabled.load(std::memory_order_relaxed);
    }

    // Persistenza stato UI tra chiusura e riapertura della finestra
    PluginUiState getUiState() const;
    void setDynamicRangeDb(float rangeDb);
    void setContrastGamma(float gamma);
    void setGridVisible(bool visible);
    void setFundamentalsEnabled(bool enabled);
    void setPinnedNotes(const std::set<int>& notes);
    void setViewportState(bool hasCustom, double minSemi, double maxSemi, double minTime, double maxTime);
    void setEditorSize(int width, int height);

private:
    void handleCaptureComplete(CapturedAudio&& captured);

    mutable std::mutex resultMutex;
    std::shared_ptr<const CqtResult> latestCqt;

    mutable std::mutex uiStateMutex;
    PluginUiState uiState;

    std::atomic<bool> listenEnabled { true };
    std::atomic<bool> analyzing { false };
    std::atomic<bool> shuttingDown { false };

    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> hostHasTime { false };
    std::atomic<double> hostTimeSeconds { 0.0 };

    // Usato solo sull'audio thread per disattivare Listen appena finisce la cattura
    bool hasCapturedSamplesInTake = false;

    CqtAnalyzer cqtAnalyzer;
    AudioCaptureEngine captureEngine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteSpectroAudioProcessor)
};