#include "AudioCaptureEngine.h"

#include <algorithm>
#include <cstring>

AudioCaptureEngine::AudioCaptureEngine()
        : juce::Thread("NoteSpectroCaptureWorker"),
          audioRingBuffer(static_cast<size_t>(kAudioFifoSize), 0.0f),
          monoScratch(2048, 0.0f),
          drainScratch(8192, 0.0f)
{
}

AudioCaptureEngine::~AudioCaptureEngine()
{
    stopEngine();
}

void AudioCaptureEngine::startEngine(CompletionCallback callback)
{
    stopEngine();
    onCaptureComplete = std::move(callback);
    startThread(juce::Thread::Priority::normal);
}

void AudioCaptureEngine::stopEngine()
{
    stopThread(2000);
}

void AudioCaptureEngine::prepare(double sampleRate, int maxBlockSize)
{
    audioThreadSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    const size_t requiredSize = static_cast<size_t>(std::max(maxBlockSize, 512));
    if (monoScratch.size() < requiredSize)
        monoScratch.resize(requiredSize, 0.0f);
}

void AudioCaptureEngine::pushEvent(TransportEvent::Type type,
                                   double hostTimeSeconds,
                                   bool hasHostTime) noexcept
{
    if (eventFifo.getFreeSpace() <= 0)
        return;

    const auto scope = eventFifo.write(1);
    if (scope.blockSize1 > 0)
    {
        eventRingBuffer[static_cast<size_t>(scope.startIndex1)] = TransportEvent {
                type,
                samplesPushed,
                audioThreadSampleRate,
                hostTimeSeconds,
                hasHostTime
        };
    }
}

void AudioCaptureEngine::processAudioBlock(const juce::AudioBuffer<float>& buffer,
                                           bool isTransportActive,
                                           double hostTimeSeconds,
                                           bool hasHostTime) noexcept
{
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    if (!wasActive && isTransportActive)
    {
        pushEvent(TransportEvent::Type::Start, hostTimeSeconds, hasHostTime);
        wasActive = true;
        currentlyRecording.store(true, std::memory_order_relaxed);
    }

    if (isTransportActive && numChannels > 0 && numSamples > 0)
    {
        const float channelGain = 1.0f / static_cast<float>(numChannels);
        const int scratchCapacity = static_cast<int>(monoScratch.size());

        int offset = 0;
        while (offset < numSamples)
        {
            const int chunkSize = std::min(numSamples - offset, scratchCapacity);

            const float* ch0 = buffer.getReadPointer(0, offset);
            for (int i = 0; i < chunkSize; ++i)
                monoScratch[static_cast<size_t>(i)] = ch0[i] * channelGain;

            for (int ch = 1; ch < numChannels; ++ch)
            {
                const float* chPtr = buffer.getReadPointer(ch, offset);
                for (int i = 0; i < chunkSize; ++i)
                    monoScratch[static_cast<size_t>(i)] += chPtr[i] * channelGain;
            }

            const int toWrite = std::min(chunkSize, audioFifo.getFreeSpace());
            if (toWrite > 0)
            {
                const auto scope = audioFifo.write(toWrite);
                if (scope.blockSize1 > 0)
                {
                    std::memcpy(audioRingBuffer.data() + scope.startIndex1,
                                monoScratch.data(),
                                static_cast<size_t>(scope.blockSize1) * sizeof(float));
                }
                if (scope.blockSize2 > 0)
                {
                    std::memcpy(audioRingBuffer.data() + scope.startIndex2,
                                monoScratch.data() + scope.blockSize1,
                                static_cast<size_t>(scope.blockSize2) * sizeof(float));
                }

                samplesPushed += static_cast<uint64_t>(scope.blockSize1 + scope.blockSize2);
            }

            offset += chunkSize;
        }
    }

    if (wasActive && !isTransportActive)
    {
        pushEvent(TransportEvent::Type::Stop, hostTimeSeconds, hasHostTime);
        wasActive = false;
        currentlyRecording.store(false, std::memory_order_relaxed);
    }
}

void AudioCaptureEngine::run()
{
    while (!threadShouldExit())
    {
        drainAll();
        wait(15);
    }
}

void AudioCaptureEngine::handleEvent(const TransportEvent& ev)
{
    if (ev.type == TransportEvent::Type::Start)
    {
        stagingBuffer.samples.clear();
        stagingBuffer.samples.reserve(static_cast<size_t>(ev.sampleRate * 10.0));
        stagingBuffer.sampleRate = ev.sampleRate;
        stagingBuffer.hostStartTimeSeconds = ev.hostTimeSeconds;
        stagingBuffer.hasHostStartTime = ev.hasHostTime;
        isCollecting = true;
    }
    else if (ev.type == TransportEvent::Type::Stop)
    {
        if (isCollecting && !stagingBuffer.samples.empty())
        {
            CapturedAudio completed = std::move(stagingBuffer);
            stagingBuffer = {};
            isCollecting = false;

            if (onCaptureComplete)
                onCaptureComplete(std::move(completed));
        }
        else
        {
            isCollecting = false;
        }
    }
}

void AudioCaptureEngine::readAudioFromFifo(int numSamplesToRead)
{
    if (numSamplesToRead <= 0)
        return;

    const auto scope = audioFifo.read(numSamplesToRead);
    const int totalRead = scope.blockSize1 + scope.blockSize2;
    if (totalRead <= 0)
        return;

    if (scope.blockSize1 > 0)
    {
        std::memcpy(drainScratch.data(),
                    audioRingBuffer.data() + scope.startIndex1,
                    static_cast<size_t>(scope.blockSize1) * sizeof(float));
    }
    if (scope.blockSize2 > 0)
    {
        std::memcpy(drainScratch.data() + scope.blockSize1,
                    audioRingBuffer.data() + scope.startIndex2,
                    static_cast<size_t>(scope.blockSize2) * sizeof(float));
    }

    if (isCollecting && stagingBuffer.samples.size() < kMaxCaptureSamples)
    {
        const size_t remainingCap = kMaxCaptureSamples - stagingBuffer.samples.size();
        const size_t toAppend = std::min(static_cast<size_t>(totalRead), remainingCap);
        stagingBuffer.samples.insert(stagingBuffer.samples.end(),
                                     drainScratch.begin(),
                                     drainScratch.begin() + static_cast<std::ptrdiff_t>(toAppend));
    }

    samplesRead += static_cast<uint64_t>(totalRead);
}

void AudioCaptureEngine::drainAll()
{
    while (!threadShouldExit())
    {
        if (!pendingEvent.has_value() && eventFifo.getNumReady() > 0)
        {
            const auto scope = eventFifo.read(1);
            if (scope.blockSize1 > 0)
                pendingEvent = eventRingBuffer[static_cast<size_t>(scope.startIndex1)];
        }

        const int availableAudio = audioFifo.getNumReady();

        if (pendingEvent.has_value())
        {
            if (samplesRead >= pendingEvent->sampleCursor)
            {
                const TransportEvent ev = *pendingEvent;
                pendingEvent.reset();
                handleEvent(ev);
                continue;
            }

            const uint64_t samplesUntilEvent = pendingEvent->sampleCursor - samplesRead;
            const uint64_t maxChunk = std::min<uint64_t>(
                    static_cast<uint64_t>(availableAudio),
                    std::min<uint64_t>(samplesUntilEvent, static_cast<uint64_t>(drainScratch.size())));

            if (maxChunk == 0)
                break;

            readAudioFromFifo(static_cast<int>(maxChunk));
        }
        else
        {
            if (availableAudio == 0)
                break;

            const int toRead = std::min(availableAudio, static_cast<int>(drainScratch.size()));
            readAudioFromFifo(toRead);
        }
    }
}