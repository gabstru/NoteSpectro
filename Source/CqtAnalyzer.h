#pragma once

#include <juce_dsp/juce_dsp.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

struct CqtConfig
{
    int minMidiNote = 24;        // C1 (32.703 Hz)
    int numOctaves = 7;          // C1 -> B7 (84 semitoni)
    int binsPerSemitone = 3;     // 36 bin per ottava
    double qualityFactor = 25.0;
    double tuningHz = 440.0;
};

struct CqtResult
{
    double sampleRate = 44100.0;
    double durationSeconds = 0.0;
    double computeTimeMs = 0.0;
    double captureStartTimeSeconds = 0.0;
    bool hasCaptureStartTime = false;

    int hopSizeSamples = 512;
    int numFrames = 0;
    int numBins = 0;
    int binsPerSemitone = 3;
    int binsPerOctave = 36;
    int minMidiNote = 24;
    int numOctaves = 7;
    double tuningHz = 440.0;

    // Layout frame-major: [frame * numBins + bin]
    std::vector<float> magnitudesDb;
    std::vector<float> fundamentalDb;
    float peakDb = -120.0f;

    bool isValid() const noexcept
    {
        return numFrames > 0 && numBins > 0
               && magnitudesDb.size() == static_cast<size_t>(numFrames) * static_cast<size_t>(numBins);
    }

    float getDb(int frame, int bin) const noexcept
    {
        return magnitudesDb[static_cast<size_t>(frame) * static_cast<size_t>(numBins)
                            + static_cast<size_t>(bin)];
    }

    float getFundamentalDb(int frame, int bin) const noexcept
    {
        if (fundamentalDb.size() != magnitudesDb.size())
            return -120.0f;

        return fundamentalDb[static_cast<size_t>(frame) * static_cast<size_t>(numBins)
                             + static_cast<size_t>(bin)];
    }

    double binToMidiNote(int bin) const noexcept
    {
        const double centerOffset = 0.5 * static_cast<double>(binsPerSemitone - 1);
        return static_cast<double>(minMidiNote)
               + (static_cast<double>(bin) - centerOffset) / static_cast<double>(binsPerSemitone);
    }

    double frameToSeconds(int frame) const noexcept
    {
        return sampleRate > 0.0
               ? (static_cast<double>(frame) * static_cast<double>(hopSizeSamples)) / sampleRate
               : 0.0;
    }
};

class CqtAnalyzer
{
public:
    using AbortCheck = std::function<bool()>;

    CqtAnalyzer();

    CqtResult analyze(const std::vector<float>& monoSamples,
                      double sampleRate,
                      const CqtConfig& config = {},
                      const AbortCheck& shouldAbort = nullptr);

private:
    struct SparseEntry
    {
        int fftBin = 0;
        float re = 0.0f;
        float im = 0.0f;
    };

    void ensurePrepared(double sampleRate, const CqtConfig& config);
    void buildAntiAliasingFilter();
    std::vector<float> downsampleBy2(const std::vector<float>& input) const;
    void computeFundamentalMap(CqtResult& result, const AbortCheck& shouldAbort) const;

    static constexpr int kFirTaps = 63;
    static constexpr int kFirHalf = (kFirTaps - 1) / 2;

    std::vector<float> firCoeffs;

    bool isPrepared = false;
    double preparedSampleRate = 0.0;
    CqtConfig preparedConfig {};
    int fftOrder = 0;
    int fftSize = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<std::vector<SparseEntry>> topOctaveKernel;
};