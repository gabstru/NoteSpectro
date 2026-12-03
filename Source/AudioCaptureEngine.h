#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

struct CapturedAudio
{
    std::vector<float> samples;
    double sampleRate = 44100.0;
    double hostStartTimeSeconds = 0.0;
    bool hasHostStartTime = false;

    double getDurationSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double>(samples.size()) / sampleRate : 0.0;
    }
};

class AudioCaptureEngine : private juce::Thread
{
public:
    using CompletionCallback = std::function<void(CapturedAudio&&)>;

    AudioCaptureEngine();
    ~AudioCaptureEngine() override;

    void startEngine(CompletionCallback callback);
    void stopEngine();

    void prepare(double sampleRate, int maxBlockSize);

    // REAL-TIME SAFE: da chiamare esclusivamente in processBlock
    void processAudioBlock(const juce::AudioBuffer<float>& buffer,
                           bool isTransportActive,
                           double hostTimeSeconds,
                           bool hasHostTime) noexcept;

    bool isRecording() const noexcept { return currentlyRecording.load(std::memory_order_relaxed); }

private:
    struct TransportEvent
    {
        enum class Type : uint8_t { Start, Stop };
        Type type = Type::Stop;
        uint64_t sampleCursor = 0;
        double sampleRate = 44100.0;
        double hostTimeSeconds = 0.0;
        bool hasHostTime = false;
    };

    void run() override;
    void drainAll();
    void pushEvent(TransportEvent::Type type, double hostTimeSeconds, bool hasHostTime) noexcept;
    void handleEvent(const TransportEvent& ev);
    void readAudioFromFifo(int numSamplesToRead);

    static constexpr int kAudioFifoSize = 131072;
    static constexpr int kEventFifoSize = 64;
    static constexpr size_t kMaxCaptureSamples = 48000u * 60u * 5u;

    juce::AbstractFifo audioFifo { kAudioFifoSize };
    std::vector<float> audioRingBuffer;

    juce::AbstractFifo eventFifo { kEventFifoSize };
    std::array<TransportEvent, kEventFifoSize> eventRingBuffer {};

    // Stato Audio Thread
    bool wasActive = false;
    uint64_t samplesPushed = 0;
    double audioThreadSampleRate = 44100.0;
    std::vector<float> monoScratch;

    // Stato Worker Thread
    uint64_t samplesRead = 0;
    bool isCollecting = false;
    std::optional<TransportEvent> pendingEvent;
    CapturedAudio stagingBuffer;
    std::vector<float> drainScratch;
    CompletionCallback onCaptureComplete;

    std::atomic<bool> currentlyRecording { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioCaptureEngine)
};