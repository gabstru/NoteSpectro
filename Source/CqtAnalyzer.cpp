#include "CqtAnalyzer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kTwoPi = 2.0 * kPi;

    bool configsEqual(const CqtConfig& a, const CqtConfig& b) noexcept
    {
        return a.minMidiNote == b.minMidiNote
               && a.numOctaves == b.numOctaves
               && a.binsPerSemitone == b.binsPerSemitone
               && std::abs(a.qualityFactor - b.qualityFactor) < 1.0e-9
               && std::abs(a.tuningHz - b.tuningHz) < 1.0e-9;
    }

    double midiToHz(double midiNote, double tuningHz) noexcept
    {
        return tuningHz * std::pow(2.0, (midiNote - 69.0) / 12.0);
    }
} // namespace

CqtAnalyzer::CqtAnalyzer()
{
    buildAntiAliasingFilter();
}

void CqtAnalyzer::buildAntiAliasingFilter()
{
    constexpr double fc = 0.19;

    firCoeffs.resize(static_cast<size_t>(kFirTaps), 0.0f);
    double sum = 0.0;

    for (int k = 0; k < kFirTaps; ++k)
    {
        const int m = k - kFirHalf;
        const double sinc = (m == 0)
                            ? (2.0 * fc)
                            : (std::sin(kTwoPi * fc * static_cast<double>(m)) / (kPi * static_cast<double>(m)));

        const double ratio = static_cast<double>(k) / static_cast<double>(kFirTaps - 1);
        const double blackman = 0.42
                                - 0.5 * std::cos(kTwoPi * ratio)
                                + 0.08 * std::cos(2.0 * kTwoPi * ratio);

        const double coeff = sinc * blackman;
        firCoeffs[static_cast<size_t>(k)] = static_cast<float>(coeff);
        sum += coeff;
    }

    if (sum > 0.0)
    {
        const float invSum = static_cast<float>(1.0 / sum);
        for (float& c : firCoeffs)
            c *= invSum;
    }
}

std::vector<float> CqtAnalyzer::downsampleBy2(const std::vector<float>& input) const
{
    const int inLen = static_cast<int>(input.size());
    if (inLen == 0)
        return {};

    const int outLen = (inLen + 1) / 2;
    std::vector<float> output(static_cast<size_t>(outLen), 0.0f);

    const float* inPtr = input.data();
    const float* firPtr = firCoeffs.data();

    for (int n = 0; n < outLen; ++n)
    {
        const int center = 2 * n;
        float acc = 0.0f;

        if (center >= kFirHalf && center + kFirHalf < inLen)
        {
            const float* src = inPtr + (center - kFirHalf);
            for (int k = 0; k < kFirTaps; ++k)
                acc += src[k] * firPtr[k];
        }
        else
        {
            for (int k = 0; k < kFirTaps; ++k)
            {
                const int idx = center + (k - kFirHalf);
                if (idx >= 0 && idx < inLen)
                    acc += inPtr[idx] * firPtr[k];
            }
        }

        output[static_cast<size_t>(n)] = acc;
    }

    return output;
}

void CqtAnalyzer::ensurePrepared(double sampleRate, const CqtConfig& config)
{
    if (isPrepared
        && std::abs(preparedSampleRate - sampleRate) < 1.0e-6
        && configsEqual(preparedConfig, config))
    {
        return;
    }

    const int binsPerOctave = 12 * config.binsPerSemitone;
    const int topOctaveStartMidi = config.minMidiNote + (config.numOctaves - 1) * 12;
    const double centerOffset = 0.5 * static_cast<double>(config.binsPerSemitone - 1);

    const double lowestTopMidi = static_cast<double>(topOctaveStartMidi)
                                 - centerOffset / static_cast<double>(config.binsPerSemitone);
    const double lowestTopFreq = midiToHz(lowestTopMidi, config.tuningHz);
    const int maxWinLen = static_cast<int>(std::ceil(config.qualityFactor * sampleRate / lowestTopFreq));

    int order = 8;
    while ((1 << order) < maxWinLen)
        ++order;

    fftOrder = order;
    fftSize = 1 << fftOrder;
    fft = std::make_unique<juce::dsp::FFT>(fftOrder);

    topOctaveKernel.clear();
    topOctaveKernel.resize(static_cast<size_t>(binsPerOctave));

    std::vector<std::complex<float>> timeKernel(static_cast<size_t>(fftSize));
    std::vector<std::complex<float>> freqKernel(static_cast<size_t>(fftSize));

    const double halfN = 0.5 * static_cast<double>(fftSize);
    const float invN = 1.0f / static_cast<float>(fftSize);

    for (int b = 0; b < binsPerOctave; ++b)
    {
        const double midi = static_cast<double>(topOctaveStartMidi)
                            + (static_cast<double>(b) - centerOffset)
                              / static_cast<double>(config.binsPerSemitone);
        const double freqHz = midiToHz(midi, config.tuningHz);
        const int winLen = std::clamp(
                static_cast<int>(std::lround(config.qualityFactor * sampleRate / freqHz)),
                4,
                fftSize);

        std::fill(timeKernel.begin(), timeKernel.end(), std::complex<float>(0.0f, 0.0f));

        const int startIdx = (fftSize - winLen) / 2;

        double windowSum = 0.0;
        for (int i = 0; i < winLen; ++i)
        {
            const double w = 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(winLen)));
            windowSum += w;
        }

        const double norm = (windowSum > 0.0) ? (2.0 / windowSum) : 0.0;
        const double omega = kTwoPi * freqHz / sampleRate;

        for (int i = 0; i < winLen; ++i)
        {
            const int n = startIdx + i;
            const double w = 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(winLen)));
            const double amp = w * norm;
            const double phase = omega * (static_cast<double>(n) - halfN);

            timeKernel[static_cast<size_t>(n)] = std::complex<float>(
                    static_cast<float>(amp * std::cos(phase)),
                    static_cast<float>(amp * std::sin(phase)));
        }

        fft->perform(timeKernel.data(), freqKernel.data(), false);

        float maxMag = 0.0f;
        for (const auto& c : freqKernel)
            maxMag = std::max(maxMag, std::abs(c));

        const float threshold = maxMag * 0.001f;
        auto& row = topOctaveKernel[static_cast<size_t>(b)];
        row.reserve(32);

        for (int m = 0; m < fftSize; ++m)
        {
            const auto& c = freqKernel[static_cast<size_t>(m)];
            if (std::abs(c) >= threshold)
            {
                const std::complex<float> val = std::conj(c) * invN;
                row.push_back(SparseEntry { m, val.real(), val.imag() });
            }
        }
    }

    preparedSampleRate = sampleRate;
    preparedConfig = config;
    isPrepared = true;
}

void CqtAnalyzer::computeFundamentalMap(CqtResult& result, const AbortCheck& shouldAbort) const
{
    const int numFrames = result.numFrames;
    const int numBins = result.numBins;
    const int bps = result.binsPerSemitone;
    const int bpo = result.binsPerOctave;

    const size_t totalSize = static_cast<size_t>(numFrames) * static_cast<size_t>(numBins);
    result.fundamentalDb.assign(totalSize, -120.0f);

    if (numFrames <= 0 || numBins <= 2 || bps <= 0 || bpo <= 0)
        return;

    static constexpr int kNumHarmonics = 10;
    static constexpr int kMaxVoicesPerFrame = 8;

    static constexpr std::array<float, kNumHarmonics> kSalWeights {{
                                                                           1.00f, 0.72f, 0.54f, 0.42f, 0.34f, 0.27f, 0.22f, 0.18f, 0.14f, 0.11f
                                                                   }};
    static constexpr std::array<float, kNumHarmonics> kMaxHarmRatio {{
                                                                             1.00f, 1.00f, 0.80f, 0.65f, 0.52f, 0.42f, 0.34f, 0.28f, 0.23f, 0.19f
                                                                     }};

    std::array<float, kNumHarmonics> exactOffsets {};
    std::array<int, kNumHarmonics> roundedOffsets {};
    float totalSalWeight = 0.0f;

    for (int h = 0; h < kNumHarmonics; ++h)
    {
        const double exact = static_cast<double>(bpo) * std::log2(static_cast<double>(h + 1));
        exactOffsets[static_cast<size_t>(h)] = static_cast<float>(exact);
        roundedOffsets[static_cast<size_t>(h)] = static_cast<int>(std::lround(exact));
        totalSalWeight += kSalWeights[static_cast<size_t>(h)];
    }

    const float globalPeakAmp = std::pow(10.0f, std::max(result.peakDb, -100.0f) * 0.05f);
    const float silenceFloorAmp = globalPeakAmp * 0.0056234f; // -45 dB dal picco globale
    const float globalVoiceFloor = globalPeakAmp * 0.01f;     // -40 dB dal picco globale

    const int totalSemis = std::max(1, numBins / bps);
    std::vector<float> residual(static_cast<size_t>(numBins), 0.0f);
    std::vector<uint8_t> usedSemi(static_cast<size_t>(totalSemis), 0u);
    std::vector<float> rawFundAmp(totalSize, 0.0f);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        if ((frame & 63) == 0 && shouldAbort && shouldAbort())
            return;

        const float* frameDb = result.magnitudesDb.data()
                               + static_cast<size_t>(frame) * static_cast<size_t>(numBins);

        float frameMaxAmp = 0.0f;
        for (int b = 0; b < numBins; ++b)
        {
            const float db = frameDb[b];
            const float amp = (db > -119.5f) ? std::pow(10.0f, db * 0.05f) : 0.0f;
            residual[static_cast<size_t>(b)] = amp;
            if (amp > frameMaxAmp)
                frameMaxAmp = amp;
        }

        if (frameMaxAmp < silenceFloorAmp)
            continue;

        const float absFloor = std::max(globalVoiceFloor, frameMaxAmp * 0.1f); // -20 dB dal picco del frame
        std::fill(usedSemi.begin(), usedSemi.end(), 0u);

        float* outFrameAmp = rawFundAmp.data()
                             + static_cast<size_t>(frame) * static_cast<size_t>(numBins);
        float firstVoiceAmp = 0.0f;

        for (int voice = 0; voice < kMaxVoicesPerFrame; ++voice)
        {
            float bestScore = 0.0f;
            int bestBin = -1;

            for (int b = 1; b < numBins - 1; ++b)
            {
                const float r1 = residual[static_cast<size_t>(b)];
                if (r1 < absFloor)
                    continue;

                if (r1 < residual[static_cast<size_t>(b - 1)]
                    || r1 < residual[static_cast<size_t>(b + 1)])
                {
                    continue;
                }

                const int semi = b / bps;
                if (semi >= totalSemis || usedSemi[static_cast<size_t>(semi)] != 0u)
                    continue;

                float score = r1 * kSalWeights[0];
                float availW = kSalWeights[0];
                const float subHarmCap = 1.30f * r1;

                for (int h = 1; h < kNumHarmonics; ++h)
                {
                    const int hb = b + roundedOffsets[static_cast<size_t>(h)];
                    if (hb >= numBins)
                        break;

                    const int lo = std::max(0, hb - 1);
                    const int hi = std::min(numBins - 1, hb + 1);
                    float rh = residual[static_cast<size_t>(lo)];
                    for (int k = lo + 1; k <= hi; ++k)
                        rh = std::max(rh, residual[static_cast<size_t>(k)]);

                    score += kSalWeights[static_cast<size_t>(h)] * std::min(rh, subHarmCap);
                    availW += kSalWeights[static_cast<size_t>(h)];
                }

                const float normFactor = 0.45f + 0.55f * (availW / totalSalWeight);
                score /= normFactor;

                if (score > bestScore)
                {
                    bestScore = score;
                    bestBin = b;
                }
            }

            if (bestBin < 0)
                break;

            const float r1 = residual[static_cast<size_t>(bestBin)];
            if (voice == 0)
                firstVoiceAmp = r1;
            else if (r1 < firstVoiceAmp * 0.28f)
                break;

            const int semi = bestBin / bps;
            if (semi < totalSemis)
                usedSemi[static_cast<size_t>(semi)] = 1u;

            // Scrive la banda stretta della fondamentale (3 bin attorno al picco)
            for (int d = -1; d <= 1; ++d)
            {
                const int idx = bestBin + d;
                if (idx >= 0 && idx < numBins)
                {
                    const float df = static_cast<float>(d);
                    const float w = std::exp(-0.5f * (df * df) / (0.85f * 0.85f));
                    outFrameAmp[idx] = std::max(outFrameAmp[idx], r1 * w);
                }
            }

            // Osserva h2 e h3 per calibrare il tetto adattivo della 2a armonica
            auto peakAround = [&](int centerBin) -> float
            {
                if (centerBin >= numBins)
                    return 0.0f;
                const int lo = std::max(0, centerBin - 1);
                const int hi = std::min(numBins - 1, centerBin + 1);
                float bestVal = residual[static_cast<size_t>(lo)];
                for (int k = lo + 1; k <= hi; ++k)
                    bestVal = std::max(bestVal, residual[static_cast<size_t>(k)]);
                return bestVal;
            };

            const float obsH2 = peakAround(bestBin + roundedOffsets[1]);
            const float obsH3 = peakAround(bestBin + roundedOffsets[2]);

            float h2Cap = std::min(r1 * 1.05f, 0.45f * r1 + 0.85f * obsH3);
            if (obsH3 >= 0.55f * r1)
                h2Cap = std::max(h2Cap, std::min(obsH2, 1.05f * r1));

            // Sottrae il lobo della fondamentale dal residuo
            for (int d = -3; d <= 3; ++d)
            {
                const int idx = bestBin + d;
                if (idx >= 0 && idx < numBins)
                {
                    const float df = static_cast<float>(d);
                    const float lobeW = std::exp(-0.5f * (df * df) / (1.15f * 1.15f));
                    residual[static_cast<size_t>(idx)] = std::max(
                            0.0f, residual[static_cast<size_t>(idx)] - r1 * lobeW * 1.05f);
                }
            }

            // Sottrazione energetica delle armoniche superiori (preserva note reali sovrapposte)
            for (int h = 1; h < kNumHarmonics; ++h)
            {
                const float exactHb = static_cast<float>(bestBin) + exactOffsets[static_cast<size_t>(h)];
                const int centerHb = static_cast<int>(std::lround(exactHb));
                if (centerHb >= numBins)
                    break;

                const float rh = peakAround(centerHb);
                const float cap = (h == 1) ? h2Cap : (r1 * kMaxHarmRatio[static_cast<size_t>(h)]);
                const float removeAmp = std::min(rh, cap);

                if (removeAmp <= 1.0e-7f)
                    continue;

                for (int d = -3; d <= 3; ++d)
                {
                    const int idx = centerHb + d;
                    if (idx >= 0 && idx < numBins)
                    {
                        const float dist = static_cast<float>(idx) - exactHb;
                        const float lobeW = std::exp(-0.5f * (dist * dist) / (1.10f * 1.10f));
                        const float rem = removeAmp * lobeW * 1.02f;
                        const float cur = residual[static_cast<size_t>(idx)];
                        const float diffSq = cur * cur - rem * rem;
                        residual[static_cast<size_t>(idx)] = (diffSq > 0.0f) ? std::sqrt(diffSq) : 0.0f;
                    }
                }
            }
        }
    }

    // Leggera lisciatura temporale a 3 frame [0.2, 0.6, 0.2] per evitare flickering su 1 frame
    for (int frame = 0; frame < numFrames; ++frame)
    {
        const int prevF = std::max(0, frame - 1);
        const int nextF = std::min(numFrames - 1, frame + 1);

        const float* pPrev = rawFundAmp.data() + static_cast<size_t>(prevF) * static_cast<size_t>(numBins);
        const float* pCur  = rawFundAmp.data() + static_cast<size_t>(frame) * static_cast<size_t>(numBins);
        const float* pNext = rawFundAmp.data() + static_cast<size_t>(nextF) * static_cast<size_t>(numBins);
        float* pOutDb      = result.fundamentalDb.data() + static_cast<size_t>(frame) * static_cast<size_t>(numBins);

        for (int b = 0; b < numBins; ++b)
        {
            const float smoothed = 0.2f * pPrev[b] + 0.6f * pCur[b] + 0.2f * pNext[b];
            pOutDb[b] = 20.0f * std::log10(std::max(smoothed, 1.0e-6f));
        }
    }
}

CqtResult CqtAnalyzer::analyze(const std::vector<float>& monoSamples,
                               double sampleRate,
                               const CqtConfig& config,
                               const AbortCheck& shouldAbort)
{
    const auto startClock = std::chrono::steady_clock::now();

    CqtResult result;
    result.sampleRate = sampleRate;
    result.binsPerSemitone = config.binsPerSemitone;
    result.binsPerOctave = 12 * config.binsPerSemitone;
    result.minMidiNote = config.minMidiNote;
    result.numOctaves = config.numOctaves;
    result.numBins = config.numOctaves * result.binsPerOctave;
    result.tuningHz = config.tuningHz;

    if (monoSamples.empty() || sampleRate <= 0.0 || config.numOctaves <= 0 || config.binsPerSemitone <= 0)
        return result;

    result.durationSeconds = static_cast<double>(monoSamples.size()) / sampleRate;

    ensurePrepared(sampleRate, config);

    const int minDivisor = 1 << std::max(0, config.numOctaves - 1);
    const int targetHop = static_cast<int>(std::lround(sampleRate * 0.0115));
    const int baseHop = std::max(minDivisor, ((targetHop + minDivisor / 2) / minDivisor) * minDivisor);
    result.hopSizeSamples = baseHop;

    const int numFrames = std::max(1, static_cast<int>((monoSamples.size() + static_cast<size_t>(baseHop) - 1)
                                                       / static_cast<size_t>(baseHop)));
    result.numFrames = numFrames;
    result.magnitudesDb.assign(static_cast<size_t>(numFrames) * static_cast<size_t>(result.numBins), -120.0f);

    std::vector<std::complex<float>> fftIn(static_cast<size_t>(fftSize));
    std::vector<std::complex<float>> fftOut(static_cast<size_t>(fftSize));

    std::vector<float> currentSignal = monoSamples;
    const int halfFft = fftSize / 2;
    float globalPeakDb = -120.0f;

    for (int octStep = 0; octStep < config.numOctaves; ++octStep)
    {
        if (shouldAbort && shouldAbort())
            return {};

        const int octaveIndex = (config.numOctaves - 1) - octStep;
        const int binBase = octaveIndex * result.binsPerOctave;
        const int hopAtOctave = baseHop >> octStep;
        const int sigLen = static_cast<int>(currentSignal.size());
        const float* sigPtr = currentSignal.data();

        for (int frame = 0; frame < numFrames; ++frame)
        {
            if ((frame & 63) == 0 && shouldAbort && shouldAbort())
                return {};

            const int center = frame * hopAtOctave;
            const int startSample = center - halfFft;

            if (startSample >= 0 && startSample + fftSize <= sigLen)
            {
                const float* src = sigPtr + startSample;
                for (int i = 0; i < fftSize; ++i)
                    fftIn[static_cast<size_t>(i)] = std::complex<float>(src[i], 0.0f);
            }
            else
            {
                for (int i = 0; i < fftSize; ++i)
                {
                    const int idx = startSample + i;
                    const float s = (idx >= 0 && idx < sigLen) ? sigPtr[idx] : 0.0f;
                    fftIn[static_cast<size_t>(i)] = std::complex<float>(s, 0.0f);
                }
            }

            fft->perform(fftIn.data(), fftOut.data(), false);

            float* frameOut = result.magnitudesDb.data()
                              + static_cast<size_t>(frame) * static_cast<size_t>(result.numBins)
                              + static_cast<size_t>(binBase);

            for (int localBin = 0; localBin < result.binsPerOctave; ++localBin)
            {
                float sumRe = 0.0f;
                float sumIm = 0.0f;

                for (const auto& entry : topOctaveKernel[static_cast<size_t>(localBin)])
                {
                    const auto& x = fftOut[static_cast<size_t>(entry.fftBin)];
                    sumRe += x.real() * entry.re - x.imag() * entry.im;
                    sumIm += x.real() * entry.im + x.imag() * entry.re;
                }

                const float mag = std::sqrt(sumRe * sumRe + sumIm * sumIm);
                const float db = 20.0f * std::log10(std::max(mag, 1.0e-6f));
                frameOut[localBin] = db;

                if (db > globalPeakDb)
                    globalPeakDb = db;
            }
        }

        if (octStep + 1 < config.numOctaves)
            currentSignal = downsampleBy2(currentSignal);
    }

    result.peakDb = globalPeakDb;

    // Estrazione leggera delle probabili fondamentali (Cancellazione Armonica Iterativa)
    computeFundamentalMap(result, shouldAbort);

    if (shouldAbort && shouldAbort())
        return {};

    const auto endClock = std::chrono::steady_clock::now();
    result.computeTimeMs = std::chrono::duration<double, std::milli>(endClock - startClock).count();

    return result;
}