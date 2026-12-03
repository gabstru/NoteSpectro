#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>

NoteSpectroAudioProcessor::NoteSpectroAudioProcessor()
        : AudioProcessor(BusesProperties()
                                 .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                 .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    captureEngine.startEngine([this](CapturedAudio&& captured)
                              {
                                  handleCaptureComplete(std::move(captured));
                              });
}

NoteSpectroAudioProcessor::~NoteSpectroAudioProcessor()
{
    shuttingDown.store(true, std::memory_order_relaxed);
    captureEngine.stopEngine();
}

void NoteSpectroAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    hasCapturedSamplesInTake = false;
    captureEngine.prepare(sampleRate, samplesPerBlock);
}

void NoteSpectroAudioProcessor::releaseResources()
{
}

bool NoteSpectroAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    return mainOut == mainIn;
}

void NoteSpectroAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                             juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    bool isHostPlaying = false;
    bool hasTime = false;
    double currentTimeSec = 0.0;

    if (auto* playHead = getPlayHead())
    {
        if (const auto pos = playHead->getPosition())
        {
            isHostPlaying = pos->getIsPlaying();

            if (const auto tSec = pos->getTimeInSeconds())
            {
                currentTimeSec = *tSec;
                hasTime = true;
            }
            else if (const auto tSamp = pos->getTimeInSamples())
            {
                const double sr = getSampleRate();
                if (sr > 0.0)
                {
                    currentTimeSec = static_cast<double>(*tSamp) / sr;
                    hasTime = true;
                }
            }
        }
    }

    hostPlaying.store(isHostPlaying, std::memory_order_relaxed);
    hostHasTime.store(hasTime, std::memory_order_relaxed);
    if (hasTime)
        hostTimeSeconds.store(currentTimeSec, std::memory_order_relaxed);

    const bool shouldRecord = isHostPlaying && listenEnabled.load(std::memory_order_relaxed);
    if (shouldRecord && buffer.getNumSamples() > 0)
        hasCapturedSamplesInTake = true;

    captureEngine.processAudioBlock(buffer, shouldRecord, currentTimeSec, hasTime);

    // Auto-disarm: appena termina una cattura (Play -> Stop) mette Listen su OFF
    if (hasCapturedSamplesInTake && !shouldRecord)
    {
        hasCapturedSamplesInTake = false;
        listenEnabled.store(false, std::memory_order_relaxed);
    }
}

HostPlayheadState NoteSpectroAudioProcessor::getHostPlayheadState() const noexcept
{
    return HostPlayheadState {
            hostPlaying.load(std::memory_order_relaxed),
            hostHasTime.load(std::memory_order_relaxed),
            hostTimeSeconds.load(std::memory_order_relaxed)
    };
}

void NoteSpectroAudioProcessor::handleCaptureComplete(CapturedAudio&& captured)
{
    // Assicura Listen: OFF dopo la cattura
    listenEnabled.store(false, std::memory_order_relaxed);
    analyzing.store(true, std::memory_order_relaxed);

    CqtConfig config;
    auto cqt = cqtAnalyzer.analyze(
            captured.samples,
            captured.sampleRate,
            config,
            [this] { return shuttingDown.load(std::memory_order_relaxed); });

    analyzing.store(false, std::memory_order_relaxed);

    if (!cqt.isValid() || shuttingDown.load(std::memory_order_relaxed))
        return;

    cqt.captureStartTimeSeconds = captured.hostStartTimeSeconds;
    cqt.hasCaptureStartTime = captured.hasHostStartTime;

    auto shared = std::make_shared<CqtResult>(std::move(cqt));

    {
        const std::lock_guard<std::mutex> lock(resultMutex);
        latestCqt = std::move(shared);
    }

    // Nuova cattura -> pulisce selezione note e zoom del passaggio precedente
    {
        const std::lock_guard<std::mutex> lock(uiStateMutex);
        uiState.pinnedNotes.clear();
        uiState.hasCustomViewport = false;
    }

    sendChangeMessage();
}

std::shared_ptr<const CqtResult> NoteSpectroAudioProcessor::getLatestCqt() const
{
    const std::lock_guard<std::mutex> lock(resultMutex);
    return latestCqt;
}

PluginUiState NoteSpectroAudioProcessor::getUiState() const
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    return uiState;
}

void NoteSpectroAudioProcessor::setDynamicRangeDb(float rangeDb)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.dynamicRangeDb = std::clamp(rangeDb, 25.0f, 80.0f);
}

void NoteSpectroAudioProcessor::setContrastGamma(float gamma)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.contrastGamma = std::clamp(gamma, 0.6f, 2.6f);
}

void NoteSpectroAudioProcessor::setGridVisible(bool visible)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.gridVisible = visible;
}

void NoteSpectroAudioProcessor::setFundamentalsEnabled(bool enabled)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.fundamentalsEnabled = enabled;
}

void NoteSpectroAudioProcessor::setPinnedNotes(const std::set<int>& notes)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.pinnedNotes = notes;
}

void NoteSpectroAudioProcessor::setViewportState(bool hasCustom,
                                                 double minSemi,
                                                 double maxSemi,
                                                 double minTime,
                                                 double maxTime)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.hasCustomViewport = hasCustom;
    uiState.viewMinSemi = minSemi;
    uiState.viewMaxSemi = maxSemi;
    uiState.viewMinTime = minTime;
    uiState.viewMaxTime = maxTime;
}

void NoteSpectroAudioProcessor::setEditorSize(int width, int height)
{
    const std::lock_guard<std::mutex> lock(uiStateMutex);
    uiState.editorWidth = std::clamp(width, 840, 2600);
    uiState.editorHeight = std::clamp(height, 460, 1500);
}

void NoteSpectroAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree state("NoteSpectroState");
    {
        const std::lock_guard<std::mutex> lock(uiStateMutex);
        state.setProperty("dynamicRangeDb", static_cast<double>(uiState.dynamicRangeDb), nullptr);
        state.setProperty("contrastGamma", static_cast<double>(uiState.contrastGamma), nullptr);
        state.setProperty("gridVisible", uiState.gridVisible, nullptr);
        state.setProperty("fundamentalsEnabled", uiState.fundamentalsEnabled, nullptr);
        state.setProperty("editorWidth", uiState.editorWidth, nullptr);
        state.setProperty("editorHeight", uiState.editorHeight, nullptr);
    }

    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void NoteSpectroAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        const auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid() && state.hasType("NoteSpectroState"))
        {
            const std::lock_guard<std::mutex> lock(uiStateMutex);
            uiState.dynamicRangeDb = std::clamp(
                    static_cast<float>(static_cast<double>(state.getProperty("dynamicRangeDb", 55.0))),
                    25.0f, 80.0f);
            uiState.contrastGamma = std::clamp(
                    static_cast<float>(static_cast<double>(state.getProperty("contrastGamma", 1.3))),
                    0.6f, 2.6f);
            uiState.gridVisible = static_cast<bool>(state.getProperty("gridVisible", true));
            uiState.fundamentalsEnabled = static_cast<bool>(state.getProperty("fundamentalsEnabled", true));
            uiState.editorWidth = std::clamp(static_cast<int>(state.getProperty("editorWidth", 1160)), 840, 2600);
            uiState.editorHeight = std::clamp(static_cast<int>(state.getProperty("editorHeight", 680)), 460, 1500);
        }
        sendChangeMessage();
    }
}

juce::AudioProcessorEditor* NoteSpectroAudioProcessor::createEditor()
{
    return new NoteSpectroAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NoteSpectroAudioProcessor();
}