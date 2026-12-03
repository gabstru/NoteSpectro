#include "SpectrogramView.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
    bool isBlackKey(int pitchClass) noexcept
    {
        switch (pitchClass)
        {
            case 1:
            case 3:
            case 6:
            case 8:
            case 10:
                return true;
            default:
                return false;
        }
    }

    juce::String midiNoteToShortName(int midiNote)
    {
        static constexpr std::array<const char*, 12> kNames {{
                                                                     "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
                                                             }};
        const int pc = ((midiNote % 12) + 12) % 12;
        const int octave = (midiNote / 12) - 1;
        return juce::String(kNames[static_cast<size_t>(pc)]) + juce::String(octave);
    }

    juce::String midiNoteToDetailedName(int midiNote)
    {
        static constexpr std::array<const char*, 12> kSharpNames {{
                                                                          "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
                                                                  }};
        static constexpr std::array<const char*, 12> kFlatNames {{
                                                                         "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"
                                                                 }};
        const int pc = ((midiNote % 12) + 12) % 12;
        const int octave = (midiNote / 12) - 1;

        if (isBlackKey(pc))
        {
            return juce::String(kSharpNames[static_cast<size_t>(pc)]) + juce::String(octave)
                   + " (" + juce::String(kFlatNames[static_cast<size_t>(pc)]) + juce::String(octave) + ")";
        }

        return juce::String(kSharpNames[static_cast<size_t>(pc)]) + juce::String(octave);
    }

    struct ColourStop
    {
        float pos;
        uint8_t r;
        uint8_t g;
        uint8_t b;
    };

    template <size_t N>
    juce::Colour samplePalette(const std::array<ColourStop, N>& stops, float t) noexcept
    {
        const float clamped = std::clamp(t, 0.0f, 1.0f);
        for (size_t i = 0; i + 1 < N; ++i)
        {
            const auto& a = stops[i];
            const auto& b = stops[i + 1];
            if (clamped <= b.pos)
            {
                const float u = (clamped - a.pos) / (b.pos - a.pos);
                const auto lerpU8 = [u](uint8_t c0, uint8_t c1) -> juce::uint8
                {
                    const float val = static_cast<float>(c0)
                                      + u * (static_cast<float>(c1) - static_cast<float>(c0));
                    return static_cast<juce::uint8>(std::clamp(std::lround(val), 0L, 255L));
                };
                return juce::Colour::fromRGB(lerpU8(a.r, b.r), lerpU8(a.g, b.g), lerpU8(a.b, b.b));
            }
        }

        const auto& last = stops.back();
        return juce::Colour::fromRGB(last.r, last.g, last.b);
    }

    juce::Colour infernoColour(float t) noexcept
    {
        static constexpr std::array<ColourStop, 6> kStops {{
                                                                   { 0.00f,   8,   9,  16 },
                                                                   { 0.22f,  46,  17,  96 },
                                                                   { 0.46f, 140,  41, 129 },
                                                                   { 0.68f, 222,  73, 104 },
                                                                   { 0.86f, 254, 159, 109 },
                                                                   { 1.00f, 252, 253, 191 }
                                                           }};
        return samplePalette(kStops, t);
    }

    juce::Colour fundamentalOverlayColour(float t) noexcept
    {
        static constexpr std::array<ColourStop, 4> kStops {{
                                                                   { 0.00f,   8,  68,  76 },
                                                                   { 0.38f,   0, 188, 212 },
                                                                   { 0.76f,  77, 255, 226 },
                                                                   { 1.00f, 224, 255, 252 }
                                                           }};
        return samplePalette(kStops, t);
    }

    double chooseNiceTimeStep(double visibleDuration, int pixelWidth) noexcept
    {
        if (visibleDuration <= 0.0 || pixelWidth <= 0)
            return 1.0;

        static constexpr std::array<double, 13> kCandidates {{
                                                                     0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0
                                                             }};

        const double minSpacingPx = 68.0;
        const double rawStep = visibleDuration * (minSpacingPx / static_cast<double>(pixelWidth));

        for (double step : kCandidates)
        {
            if (step >= rawStep)
                return step;
        }

        return kCandidates.back();
    }
} // namespace

SpectrogramView::SpectrogramView()
{
    setOpaque(true);
}

void SpectrogramView::restoreSession(std::shared_ptr<const CqtResult> result,
                                     float rangeDb,
                                     float gamma,
                                     bool showGrid,
                                     bool showFundamentals,
                                     const std::set<int>& restoredPinnedNotes,
                                     bool useCustomViewport,
                                     double minSemi,
                                     double maxSemi,
                                     double minTime,
                                     double maxTime)
{
    cqt = std::move(result);
    dynamicRangeDb = std::clamp(rangeDb, 20.0f, 90.0f);
    contrastGamma = std::clamp(gamma, 0.5f, 3.0f);
    gridVisible = showGrid;
    fundamentalsOverlayEnabled = showFundamentals;
    pinnedNotes = restoredPinnedNotes;

    lastSingleClickMidi = -1;
    playheadVisible = false;
    playheadPlaying = false;
    playheadTimeSeconds = 0.0;

    rebuildSpectrogramImage();

    if (useCustomViewport)
    {
        viewMinSemi = minSemi;
        viewMaxSemi = maxSemi;
        viewMinTime = minTime;
        viewMaxTime = maxTime;
    }
    else
    {
        viewMinSemi = 0.0;
        viewMaxSemi = getTotalSemitones();
        viewMinTime = 0.0;
        viewMaxTime = getTotalDuration();
    }

    clampViewBounds();
    clearHover();
    repaint();
}

void SpectrogramView::setDynamicRangeDb(float rangeDb)
{
    const float clamped = std::clamp(rangeDb, 20.0f, 90.0f);
    if (std::abs(clamped - dynamicRangeDb) < 0.05f)
        return;

    dynamicRangeDb = clamped;
    rebuildSpectrogramImage();
    repaint();
}

void SpectrogramView::setContrastGamma(float gamma)
{
    const float clamped = std::clamp(gamma, 0.5f, 3.0f);
    if (std::abs(clamped - contrastGamma) < 0.01f)
        return;

    contrastGamma = clamped;
    rebuildSpectrogramImage();
    repaint();
}

void SpectrogramView::setGridVisible(bool shouldShow)
{
    if (gridVisible == shouldShow)
        return;

    gridVisible = shouldShow;
    repaint();
}

void SpectrogramView::setFundamentalsOverlayEnabled(bool enabled)
{
    if (fundamentalsOverlayEnabled == enabled)
        return;

    fundamentalsOverlayEnabled = enabled;
    rebuildSpectrogramImage();

    if (currentHover.valid && specArea.toFloat().contains(hoverPos))
        updateHoverFromPoint(hoverPos);
    else
        repaint();
}

void SpectrogramView::setPlayheadState(bool visible, double relativeTimeSeconds, bool isPlaying)
{
    const bool changed = (visible != playheadVisible)
                         || (isPlaying != playheadPlaying)
                         || (visible && std::abs(relativeTimeSeconds - playheadTimeSeconds) > 1.0e-4);

    if (!changed)
        return;

    playheadVisible = visible;
    playheadPlaying = isPlaying;
    playheadTimeSeconds = relativeTimeSeconds;

    repaint(rulerArea);
    repaint(specArea);
}

void SpectrogramView::resetZoom()
{
    viewMinSemi = 0.0;
    viewMaxSemi = getTotalSemitones();
    viewMinTime = 0.0;
    viewMaxTime = getTotalDuration();
    clampViewBounds();
    notifyViewportChanged(false);
    repaint();
}

void SpectrogramView::notifyChordSelectionChanged()
{
    if (onChordSelectionChanged)
        onChordSelectionChanged(ChordIdentifier::identify(pinnedNotes), pinnedNotes);
}

void SpectrogramView::notifyViewportChanged(bool hasCustomViewport)
{
    if (onViewportChanged)
        onViewportChanged(hasCustomViewport, viewMinSemi, viewMaxSemi, viewMinTime, viewMaxTime);
}

void SpectrogramView::clearPinnedNotes()
{
    if (pinnedNotes.empty())
        return;

    pinnedNotes.clear();
    lastSingleClickMidi = -1;
    notifyChordSelectionChanged();
    repaint();
}

void SpectrogramView::togglePinnedNote(int midiNote)
{
    if (auto it = pinnedNotes.find(midiNote); it != pinnedNotes.end())
        pinnedNotes.erase(it);
    else
        pinnedNotes.insert(midiNote);

    notifyChordSelectionChanged();
    repaint();
}

double SpectrogramView::getTotalSemitones() const noexcept
{
    return (cqt && cqt->isValid()) ? static_cast<double>(cqt->numOctaves * 12) : 84.0;
}

double SpectrogramView::getTotalDuration() const noexcept
{
    return (cqt && cqt->isValid() && cqt->durationSeconds > 0.0) ? cqt->durationSeconds : 1.0;
}

void SpectrogramView::clampViewBounds()
{
    const double totalSemi = getTotalSemitones();
    const double semiSpan = std::clamp(viewMaxSemi - viewMinSemi,
                                       std::min(kMinVisibleSemitones, totalSemi),
                                       totalSemi);
    viewMinSemi = std::clamp(viewMinSemi, 0.0, totalSemi - semiSpan);
    viewMaxSemi = viewMinSemi + semiSpan;

    const double totalDur = getTotalDuration();
    const double timeSpan = std::clamp(viewMaxTime - viewMinTime,
                                       std::min(kMinVisibleSeconds, totalDur),
                                       totalDur);
    viewMinTime = std::clamp(viewMinTime, 0.0, totalDur - timeSpan);
    viewMaxTime = viewMinTime + timeSpan;
}

float SpectrogramView::semiToY(double semi) const noexcept
{
    const double span = std::max(1.0e-6, viewMaxSemi - viewMinSemi);
    const double norm = (semi - viewMinSemi) / span;
    return static_cast<float>(static_cast<double>(specArea.getBottom())
                              - norm * static_cast<double>(specArea.getHeight()));
}

double SpectrogramView::yToSemi(float y) const noexcept
{
    const double height = std::max(1.0, static_cast<double>(specArea.getHeight()));
    const double norm = (static_cast<double>(specArea.getBottom()) - static_cast<double>(y)) / height;
    return viewMinSemi + norm * (viewMaxSemi - viewMinSemi);
}

float SpectrogramView::timeToX(double timeSec) const noexcept
{
    const double span = std::max(1.0e-6, viewMaxTime - viewMinTime);
    const double norm = (timeSec - viewMinTime) / span;
    return static_cast<float>(static_cast<double>(specArea.getX())
                              + norm * static_cast<double>(specArea.getWidth()));
}

double SpectrogramView::xToTime(float x) const noexcept
{
    const double width = std::max(1.0, static_cast<double>(specArea.getWidth()));
    const double norm = (static_cast<double>(x) - static_cast<double>(specArea.getX())) / width;
    return viewMinTime + norm * (viewMaxTime - viewMinTime);
}

void SpectrogramView::zoomVerticalAround(double anchorSemi, double factor)
{
    const double totalSemi = getTotalSemitones();
    const double oldSpan = viewMaxSemi - viewMinSemi;
    const double newSpan = std::clamp(oldSpan * factor,
                                      std::min(kMinVisibleSemitones, totalSemi),
                                      totalSemi);
    const double ratio = (oldSpan > 1.0e-6) ? ((anchorSemi - viewMinSemi) / oldSpan) : 0.5;

    viewMinSemi = anchorSemi - ratio * newSpan;
    viewMaxSemi = viewMinSemi + newSpan;
    clampViewBounds();
}

void SpectrogramView::zoomHorizontalAround(double anchorTime, double factor)
{
    const double totalDur = getTotalDuration();
    const double oldSpan = viewMaxTime - viewMinTime;
    const double newSpan = std::clamp(oldSpan * factor,
                                      std::min(kMinVisibleSeconds, totalDur),
                                      totalDur);
    const double ratio = (oldSpan > 1.0e-6) ? ((anchorTime - viewMinTime) / oldSpan) : 0.5;

    viewMinTime = anchorTime - ratio * newSpan;
    viewMaxTime = viewMinTime + newSpan;
    clampViewBounds();
}

void SpectrogramView::rebuildSpectrogramImage()
{
    spectrogramImage = {};

    if (!cqt || !cqt->isValid())
        return;

    const auto& data = *cqt;
    const int width = data.numFrames;
    const int height = data.numBins;

    spectrogramImage = juce::Image(juce::Image::RGB, width, height, false);
    juce::Image::BitmapData bitmap(spectrogramImage, juce::Image::BitmapData::writeOnly);

    const float topDb = std::max(data.peakDb, -60.0f);
    const float floorDb = topDb - dynamicRangeDb;
    const float invRange = 1.0f / std::max(dynamicRangeDb, 1.0f);
    const float fundGamma = std::max(0.55f, contrastGamma * 0.78f);

    const bool useOverlay = fundamentalsOverlayEnabled
                            && (data.fundamentalDb.size() == data.magnitudesDb.size());

    for (int y = 0; y < height; ++y)
    {
        const int bin = (height - 1) - y;
        for (int x = 0; x < width; ++x)
        {
            const float db = data.getDb(x, bin);
            const float norm = std::clamp((db - floorDb) * invRange, 0.0f, 1.0f);
            const float shaped = std::pow(norm, contrastGamma);

            juce::Colour finalCol = infernoColour(shaped);

            if (useOverlay)
            {
                finalCol = finalCol.withMultipliedBrightness(0.45f);

                const float fDb = data.getFundamentalDb(x, bin);
                if (fDb > floorDb)
                {
                    const float fNorm = std::clamp((fDb - floorDb) * invRange, 0.0f, 1.0f);
                    const float fShaped = std::pow(fNorm, fundGamma);
                    const float alpha = std::clamp(fShaped * 1.25f, 0.0f, 1.0f);
                    finalCol = finalCol.interpolatedWith(fundamentalOverlayColour(fShaped), alpha);
                }
            }

            bitmap.setPixelColour(x, y, finalCol);
        }
    }
}

void SpectrogramView::resized()
{
    auto area = getLocalBounds();
    auto topStrip = area.removeFromTop(kRulerHeight);
    topStrip.removeFromLeft(kPianoWidth);
    rulerArea = topStrip;

    pianoArea = area.removeFromLeft(kPianoWidth);
    specArea = area;
}

void SpectrogramView::clearHover()
{
    hoverPos = { -1.0f, -1.0f };
    if (currentHover.valid)
    {
        currentHover = {};
        if (onHoverChanged)
            onHoverChanged(currentHover);
    }
}

juce::String SpectrogramView::computeFramePeaksSummary(int frame) const
{
    if (!cqt || !cqt->isValid())
        return {};

    const int safeFrame = std::clamp(frame, 0, cqt->numFrames - 1);
    const int totalSemis = cqt->numOctaves * 12;
    const int bps = cqt->binsPerSemitone;
    const bool useFund = fundamentalsOverlayEnabled
                         && (cqt->fundamentalDb.size() == cqt->magnitudesDb.size());

    std::vector<float> semiDb(static_cast<size_t>(totalSemis), -120.0f);
    float framePeak = -120.0f;

    for (int s = 0; s < totalSemis; ++s)
    {
        float best = -120.0f;
        const int baseBin = s * bps;
        for (int offset = 0; offset < bps; ++offset)
        {
            const float val = useFund ? cqt->getFundamentalDb(safeFrame, baseBin + offset)
                                      : cqt->getDb(safeFrame, baseBin + offset);
            best = std::max(best, val);
        }

        semiDb[static_cast<size_t>(s)] = best;
        framePeak = std::max(framePeak, best);
    }

    const float globalFloor = std::max(cqt->peakDb, -60.0f) - dynamicRangeDb * 0.85f;
    const float threshold = std::max(framePeak - (useFund ? 16.0f : 18.0f), globalFloor);

    struct PeakCandidate
    {
        int semiIndex = 0;
        float db = -120.0f;
    };

    std::vector<PeakCandidate> peaks;
    peaks.reserve(16);

    for (int s = 0; s < totalSemis; ++s)
    {
        const float cur = semiDb[static_cast<size_t>(s)];
        if (cur < threshold)
            continue;

        const float prev = (s > 0) ? semiDb[static_cast<size_t>(s - 1)] : -120.0f;
        const float next = (s + 1 < totalSemis) ? semiDb[static_cast<size_t>(s + 1)] : -120.0f;

        if (cur >= prev && cur >= next)
            peaks.push_back(PeakCandidate { s, cur });
    }

    if (peaks.empty())
        return "-";

    const size_t maxCount = useFund ? 8u : 6u;
    std::sort(peaks.begin(), peaks.end(), [](const PeakCandidate& a, const PeakCandidate& b)
    {
        return a.db > b.db;
    });

    if (peaks.size() > maxCount)
        peaks.resize(maxCount);

    std::sort(peaks.begin(), peaks.end(), [](const PeakCandidate& a, const PeakCandidate& b)
    {
        return a.semiIndex < b.semiIndex;
    });

    juce::StringArray names;
    for (const auto& p : peaks)
        names.add(midiNoteToShortName(cqt->minMidiNote + p.semiIndex));

    return names.joinIntoString(" - ");
}

void SpectrogramView::updateHoverFromPoint(juce::Point<float> pos)
{
    if (!cqt || !cqt->isValid() || !specArea.toFloat().contains(pos))
    {
        clearHover();
        repaint();
        return;
    }

    hoverPos = pos;

    const double semiFloat = yToSemi(pos.y);
    const double timeSec = xToTime(pos.x);

    const int totalSemis = cqt->numOctaves * 12;
    const int semiIndex = std::clamp(static_cast<int>(std::floor(semiFloat)), 0, totalSemis - 1);
    const int midiNote = cqt->minMidiNote + semiIndex;

    const double exactMidi = static_cast<double>(cqt->minMidiNote) + semiFloat - 0.5;
    const int cents = static_cast<int>(std::lround((exactMidi - static_cast<double>(midiNote)) * 100.0));
    const double freqHz = cqt->tuningHz * std::pow(2.0, (exactMidi - 69.0) / 12.0);

    const double frameFloat = (timeSec / std::max(cqt->durationSeconds, 1.0e-6))
                              * static_cast<double>(cqt->numFrames);
    const int frame = std::clamp(static_cast<int>(std::floor(frameFloat)), 0, cqt->numFrames - 1);

    const int bin = std::clamp(
            static_cast<int>(std::floor(semiFloat * static_cast<double>(cqt->binsPerSemitone))),
            0,
            cqt->numBins - 1);

    currentHover.valid = true;
    currentHover.midiNote = midiNote;
    currentHover.centsOffset = cents;
    currentHover.freqHz = freqHz;
    currentHover.timeSeconds = std::clamp(timeSec, 0.0, cqt->durationSeconds);
    currentHover.magnitudeDb = cqt->getDb(frame, bin);
    currentHover.noteName = midiNoteToDetailedName(midiNote);
    currentHover.framePeaksSummary = computeFramePeaksSummary(frame);

    if (onHoverChanged)
        onHoverChanged(currentHover);

    repaint();
}

void SpectrogramView::mouseMove(const juce::MouseEvent& e)
{
    updateHoverFromPoint(e.position);
}

void SpectrogramView::mouseExit(const juce::MouseEvent&)
{
    clearHover();
    lastSingleClickMidi = -1;
    repaint();
}

void SpectrogramView::mouseDown(const juce::MouseEvent& e)
{
    if (!cqt || !cqt->isValid())
        return;

    const auto pos = e.getPosition();

    if (e.mods.isPopupMenu())
    {
        if (specArea.contains(pos) || pianoArea.contains(pos))
            clearPinnedNotes();
        return;
    }

    if (e.mods.isLeftButtonDown())
    {
        hasDragged = false;
        dragStartPos = e.position;

        if (specArea.contains(pos))
        {
            isPanning = true;
            clickCandidate = true;
            dragStartMinSemi = viewMinSemi;
            dragStartMaxSemi = viewMaxSemi;
            dragStartMinTime = viewMinTime;
            dragStartMaxTime = viewMaxTime;
        }
        else if (pianoArea.contains(pos))
        {
            isPanning = false;
            clickCandidate = true;
        }
        else
        {
            isPanning = false;
            clickCandidate = false;
            lastSingleClickMidi = -1;
        }
    }
}

void SpectrogramView::mouseDrag(const juce::MouseEvent& e)
{
    if (!isPanning || !cqt || !cqt->isValid())
        return;

    if (!hasDragged && e.position.getDistanceFrom(dragStartPos) >= 4.0f)
    {
        hasDragged = true;
        lastSingleClickMidi = -1;
    }

    if (!hasDragged)
        return;

    const double dx = static_cast<double>(e.position.x - dragStartPos.x);
    const double dy = static_cast<double>(e.position.y - dragStartPos.y);

    const double timeSpan = dragStartMaxTime - dragStartMinTime;
    const double semiSpan = dragStartMaxSemi - dragStartMinSemi;

    const double deltaTime = -(dx / std::max(1.0, static_cast<double>(specArea.getWidth()))) * timeSpan;
    const double deltaSemi = (dy / std::max(1.0, static_cast<double>(specArea.getHeight()))) * semiSpan;

    viewMinTime = dragStartMinTime + deltaTime;
    viewMaxTime = dragStartMaxTime + deltaTime;
    viewMinSemi = dragStartMinSemi + deltaSemi;
    viewMaxSemi = dragStartMaxSemi + deltaSemi;
    clampViewBounds();
    notifyViewportChanged(true);

    updateHoverFromPoint(e.position);
}

void SpectrogramView::mouseUp(const juce::MouseEvent& e)
{
    const bool shouldToggle = clickCandidate && !hasDragged && !e.mods.isPopupMenu();
    isPanning = false;
    clickCandidate = false;
    hasDragged = false;

    if (!shouldToggle || !cqt || !cqt->isValid())
        return;

    if (e.getNumberOfClicks() != 1)
        return;

    if (specArea.toFloat().contains(e.position) || pianoArea.toFloat().contains(e.position))
    {
        const int totalSemis = cqt->numOctaves * 12;
        const int semiIndex = std::clamp(static_cast<int>(std::floor(yToSemi(e.position.y))),
                                         0, totalSemis - 1);
        const int midiNote = cqt->minMidiNote + semiIndex;

        togglePinnedNote(midiNote);
        lastSingleClickMidi = midiNote;
        lastSingleClickTimeMs = juce::Time::getMillisecondCounter();
    }
}

void SpectrogramView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    const juce::uint32 elapsedMs = juce::Time::getMillisecondCounter() - lastSingleClickTimeMs;
    if (lastSingleClickMidi >= 0 && elapsedMs < 650u)
    {
        togglePinnedNote(lastSingleClickMidi);
        lastSingleClickMidi = -1;
    }

    resetZoom();
}

void SpectrogramView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!cqt || !cqt->isValid())
        return;

    const double deltaY = static_cast<double>(wheel.deltaY);
    const double deltaX = static_cast<double>(wheel.deltaX);

    if (e.mods.isAltDown())
    {
        const double anchorSemi = specArea.contains(e.getPosition())
                                  ? yToSemi(e.position.y)
                                  : 0.5 * (viewMinSemi + viewMaxSemi);
        const double zoomFactor = std::pow(0.75, deltaY * 3.0);
        zoomVerticalAround(anchorSemi, zoomFactor);
    }
    else if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double anchorTime = specArea.contains(e.getPosition())
                                  ? xToTime(e.position.x)
                                  : 0.5 * (viewMinTime + viewMaxTime);
        const double zoomFactor = std::pow(0.75, deltaY * 3.0);
        zoomHorizontalAround(anchorTime, zoomFactor);
    }
    else if (e.mods.isShiftDown())
    {
        const double span = viewMaxTime - viewMinTime;
        const double shift = -deltaY * span * 0.25;
        viewMinTime += shift;
        viewMaxTime += shift;
        clampViewBounds();
    }
    else
    {
        if (std::abs(deltaY) > 1.0e-5)
        {
            const double semiSpan = viewMaxSemi - viewMinSemi;
            const double shiftSemi = deltaY * semiSpan * 0.25;
            viewMinSemi += shiftSemi;
            viewMaxSemi += shiftSemi;
        }
        if (std::abs(deltaX) > 1.0e-5)
        {
            const double timeSpan = viewMaxTime - viewMinTime;
            const double shiftTime = -deltaX * timeSpan * 0.25;
            viewMinTime += shiftTime;
            viewMaxTime += shiftTime;
        }
        clampViewBounds();
    }

    notifyViewportChanged(true);
    updateHoverFromPoint(e.position);
}

void SpectrogramView::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    if (!cqt || !cqt->isValid() || scaleFactor <= 0.0f)
        return;

    const double factor = 1.0 / static_cast<double>(scaleFactor);

    if (e.mods.isAltDown())
    {
        const double anchorSemi = specArea.contains(e.getPosition())
                                  ? yToSemi(e.position.y)
                                  : 0.5 * (viewMinSemi + viewMaxSemi);
        zoomVerticalAround(anchorSemi, factor);
    }
    else
    {
        const double anchorTime = specArea.contains(e.getPosition())
                                  ? xToTime(e.position.x)
                                  : 0.5 * (viewMinTime + viewMaxTime);
        zoomHorizontalAround(anchorTime, factor);
    }

    notifyViewportChanged(true);
    updateHoverFromPoint(e.position);
}

void SpectrogramView::paintTimeRuler(juce::Graphics& g) const
{
    g.setColour(juce::Colour(0xff1a1d24));
    g.fillRect(0, 0, getWidth(), kRulerHeight);

    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.drawHorizontalLine(kRulerHeight - 1, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(kPianoWidth - 1, 0.0f, static_cast<float>(kRulerHeight));

    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(juce::FontOptions(10.5f));
    g.drawText("NOTE", 0, 0, kPianoWidth - 2, kRulerHeight, juce::Justification::centred);

    if (!cqt || !cqt->isValid() || rulerArea.getWidth() <= 0)
        return;

    const double visibleDur = viewMaxTime - viewMinTime;
    const double step = chooseNiceTimeStep(visibleDur, rulerArea.getWidth());
    const double firstTick = std::ceil(viewMinTime / step) * step;

    g.saveState();
    g.reduceClipRegion(rulerArea);
    g.setFont(juce::FontOptions(10.5f));

    for (double t = firstTick; t <= viewMaxTime + step * 0.01; t += step)
    {
        const float x = timeToX(t);
        const int xi = static_cast<int>(std::lround(x));

        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawVerticalLine(xi, static_cast<float>(rulerArea.getBottom() - 6),
                           static_cast<float>(rulerArea.getBottom()));

        const juce::String label = (step < 0.1)
                                   ? juce::String::formatted("%.2fs", t)
                                   : ((step < 1.0) ? juce::String::formatted("%.1fs", t)
                                                   : juce::String::formatted("%.0fs", t));

        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawText(label, xi + 3, rulerArea.getY() + 1, 44, rulerArea.getHeight() - 4,
                   juce::Justification::centredLeft);
    }

    if (playheadVisible && playheadTimeSeconds >= 0.0 && playheadTimeSeconds <= getTotalDuration())
    {
        const float px = timeToX(playheadTimeSeconds);
        juce::Path head;
        head.addTriangle(px - 5.0f, static_cast<float>(rulerArea.getBottom() - 8),
                         px + 5.0f, static_cast<float>(rulerArea.getBottom() - 8),
                         px,        static_cast<float>(rulerArea.getBottom() - 1));

        g.setColour(playheadPlaying ? juce::Colours::white : juce::Colours::white.withAlpha(0.55f));
        g.fillPath(head);
    }

    g.restoreState();
}

void SpectrogramView::paintPianoKeyboard(juce::Graphics& g) const
{
    g.saveState();
    g.reduceClipRegion(pianoArea);

    g.setColour(juce::Colour(0xff181b21));
    g.fillRect(pianoArea);

    const int minMidi = (cqt && cqt->isValid()) ? cqt->minMidiNote : 24;
    const int totalSemis = static_cast<int>(std::lround(getTotalSemitones()));
    const int firstSemi = std::max(0, static_cast<int>(std::floor(viewMinSemi)));
    const int lastSemi = std::min(totalSemis - 1, static_cast<int>(std::ceil(viewMaxSemi)));

    const float pxPerSemi = static_cast<float>(specArea.getHeight())
                            / static_cast<float>(std::max(1.0, viewMaxSemi - viewMinSemi));

    const float fontSize = std::clamp(pxPerSemi * 0.72f, 8.5f, 12.5f);
    g.setFont(juce::FontOptions(fontSize));

    for (int s = firstSemi; s <= lastSemi; ++s)
    {
        const int midi = minMidi + s;
        const int pc = ((midi % 12) + 12) % 12;
        const bool black = isBlackKey(pc);
        const bool isC = (pc == 0);
        const bool isPinned = (pinnedNotes.find(midi) != pinnedNotes.end());
        const bool isHovered = currentHover.valid && (currentHover.midiNote == midi);

        const float yTop = semiToY(static_cast<double>(s + 1));
        const float yBot = semiToY(static_cast<double>(s));
        const float rowH = std::max(1.0f, yBot - yTop);

        const juce::Rectangle<float> keyRect(static_cast<float>(pianoArea.getX()),
                                             yTop,
                                             static_cast<float>(pianoArea.getWidth() - 1),
                                             rowH);

        if (black)
        {
            juce::Colour bgCol = juce::Colour(0xffd8dce3);
            if (isPinned)
                bgCol = isHovered ? juce::Colour(0xff69f0ae) : juce::Colour(0xff00e676);
            else if (isHovered)
                bgCol = juce::Colour(0xffffb74d);

            g.setColour(bgCol);
            g.fillRect(keyRect);

            const float blackW = keyRect.getWidth() * 0.66f;
            const juce::Rectangle<float> blackRect(keyRect.getX(), keyRect.getY(), blackW, rowH);

            juce::Colour blackCol = juce::Colour(0xff1e222a);
            if (isPinned)
                blackCol = isHovered ? juce::Colour(0xff00c853) : juce::Colour(0xff009640);
            else if (isHovered)
                blackCol = juce::Colour(0xffe65100);

            g.setColour(blackCol);
            g.fillRect(blackRect);
        }
        else
        {
            juce::Colour whiteKeyCol = isC ? juce::Colour(0xffeef2f7) : juce::Colour(0xffd8dce3);
            if (isPinned)
                whiteKeyCol = isHovered ? juce::Colour(0xff69f0ae) : juce::Colour(0xff00e676);
            else if (isHovered)
                whiteKeyCol = juce::Colour(0xffffb74d);

            g.setColour(whiteKeyCol);
            g.fillRect(keyRect);
        }

        g.setColour(isC ? juce::Colour(0xff525a6a) : juce::Colour(0xff9aa2b1).withAlpha(0.55f));
        g.drawHorizontalLine(static_cast<int>(std::lround(yBot)),
                             keyRect.getX(), keyRect.getRight());

        const bool showLabel = isC || isPinned || isHovered
                               || (pxPerSemi >= 11.5f && !black)
                               || (pxPerSemi >= 15.0f && black);
        if (showLabel && rowH >= 6.5f)
        {
            const juce::String name = midiNoteToShortName(midi);
            if (black)
            {
                g.setColour(juce::Colours::white.withAlpha(0.95f));
                g.drawText(name,
                           static_cast<int>(keyRect.getX()) + 3,
                           static_cast<int>(std::lround(yTop)),
                           static_cast<int>(keyRect.getWidth() * 0.64f) - 4,
                           std::max(10, static_cast<int>(std::lround(rowH))),
                           juce::Justification::centredLeft,
                           false);
            }
            else
            {
                g.setColour((isC || isPinned) ? juce::Colour(0xff0c1116) : juce::Colour(0xff2c323d));
                g.drawText(name,
                           static_cast<int>(keyRect.getX()) + 4,
                           static_cast<int>(std::lround(yTop)),
                           static_cast<int>(keyRect.getWidth()) - 8,
                           std::max(10, static_cast<int>(std::lround(rowH))),
                           juce::Justification::centredRight,
                           false);
            }
        }
    }

    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.drawVerticalLine(pianoArea.getRight() - 1,
                       static_cast<float>(pianoArea.getY()),
                       static_cast<float>(pianoArea.getBottom()));

    g.restoreState();
}

void SpectrogramView::paintSpectrogramAndGrid(juce::Graphics& g) const
{
    g.saveState();
    g.reduceClipRegion(specArea);

    g.setColour(juce::Colour(0xff080910));
    g.fillRect(specArea);

    if (!cqt || !cqt->isValid() || !spectrogramImage.isValid())
    {
        g.setColour(juce::Colours::white.withAlpha(0.38f));
        g.setFont(juce::FontOptions(14.0f));
        g.drawText("Press PLAY then STOP in your DAW to analyze audio",
                   specArea, juce::Justification::centred);
        g.restoreState();
        return;
    }

    const double totalSemis = getTotalSemitones();
    const double totalDur = getTotalDuration();

    const float destLeft = timeToX(0.0);
    const float destRight = timeToX(totalDur);
    const float destTop = semiToY(totalSemis);
    const float destBot = semiToY(0.0);

    const float scaleX = (destRight - destLeft) / static_cast<float>(spectrogramImage.getWidth());
    const float scaleY = (destBot - destTop) / static_cast<float>(spectrogramImage.getHeight());

    const auto transform = juce::AffineTransform::scale(scaleX, scaleY)
            .translated(destLeft, destTop);

    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImageTransformed(spectrogramImage, transform, false);

    if (gridVisible)
    {
        const int minMidi = cqt->minMidiNote;
        const int totalSemisInt = static_cast<int>(std::lround(totalSemis));
        const int firstSemi = std::max(0, static_cast<int>(std::floor(viewMinSemi)));
        const int lastSemi = std::min(totalSemisInt - 1, static_cast<int>(std::ceil(viewMaxSemi)));

        const float specLeft = static_cast<float>(specArea.getX());
        const float specRight = static_cast<float>(specArea.getRight());
        const float specWidth = static_cast<float>(specArea.getWidth());

        for (int s = firstSemi; s <= lastSemi; ++s)
        {
            const int midi = minMidi + s;
            const int pc = ((midi % 12) + 12) % 12;
            const bool black = isBlackKey(pc);

            const float yTop = semiToY(static_cast<double>(s + 1));
            const float yBot = semiToY(static_cast<double>(s));
            const float rowH = std::max(1.0f, yBot - yTop);

            if (black)
            {
                g.setColour(juce::Colours::black.withAlpha(0.24f));
                g.fillRect(specLeft, yTop, specWidth, rowH);
            }

            float alpha = 0.14f;
            if (pc == 0)
                alpha = 0.42f;
            else if (pc == 5)
                alpha = 0.24f;

            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.drawHorizontalLine(static_cast<int>(std::lround(yBot)), specLeft, specRight);
        }

        const double visibleDur = viewMaxTime - viewMinTime;
        const double step = chooseNiceTimeStep(visibleDur, specArea.getWidth());
        const double firstTick = std::ceil(viewMinTime / step) * step;

        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (double t = firstTick; t <= viewMaxTime + step * 0.01; t += step)
        {
            const int xi = static_cast<int>(std::lround(timeToX(t)));
            g.drawVerticalLine(xi, static_cast<float>(specArea.getY()),
                               static_cast<float>(specArea.getBottom()));
        }
    }

    if (!pinnedNotes.empty())
    {
        const float specLeft = static_cast<float>(specArea.getX());
        const float specRight = static_cast<float>(specArea.getRight());
        const float specWidth = static_cast<float>(specArea.getWidth());

        for (int midi : pinnedNotes)
        {
            const int semiIndex = midi - cqt->minMidiNote;
            if (static_cast<double>(semiIndex + 1) < viewMinSemi
                || static_cast<double>(semiIndex) > viewMaxSemi)
            {
                continue;
            }

            const float yTop = semiToY(static_cast<double>(semiIndex + 1));
            const float yBot = semiToY(static_cast<double>(semiIndex));

            g.setColour(juce::Colour(0xff00e676).withAlpha(0.18f));
            g.fillRect(specLeft, yTop, specWidth, std::max(1.0f, yBot - yTop));

            g.setColour(juce::Colour(0xff00e676).withAlpha(0.85f));
            g.drawHorizontalLine(static_cast<int>(std::lround(yTop)), specLeft, specRight);
            g.drawHorizontalLine(static_cast<int>(std::lround(yBot)), specLeft, specRight);
        }
    }

    if (playheadVisible && playheadTimeSeconds >= 0.0 && playheadTimeSeconds <= totalDur)
    {
        const float px = timeToX(playheadTimeSeconds);
        const float topY = static_cast<float>(specArea.getY());
        const float botY = static_cast<float>(specArea.getBottom());

        g.setColour(juce::Colours::black.withAlpha(playheadPlaying ? 0.55f : 0.3f));
        g.fillRect(px - 2.0f, topY, 4.0f, botY - topY);

        g.setColour(playheadPlaying ? juce::Colours::white : juce::Colours::white.withAlpha(0.55f));
        g.fillRect(px - 0.75f, topY, 1.5f, botY - topY);
    }

    if (currentHover.valid)
    {
        const int semiIndex = currentHover.midiNote - cqt->minMidiNote;
        const float yTop = semiToY(static_cast<double>(semiIndex + 1));
        const float yBot = semiToY(static_cast<double>(semiIndex));

        g.setColour(juce::Colour(0xffffb74d).withAlpha(0.14f));
        g.fillRect(static_cast<float>(specArea.getX()),
                   yTop,
                   static_cast<float>(specArea.getWidth()),
                   std::max(1.0f, yBot - yTop));

        g.setColour(juce::Colour(0xffffb74d).withAlpha(0.55f));
        g.drawHorizontalLine(static_cast<int>(std::lround(yTop)),
                             static_cast<float>(specArea.getX()),
                             static_cast<float>(specArea.getRight()));
        g.drawHorizontalLine(static_cast<int>(std::lround(yBot)),
                             static_cast<float>(specArea.getX()),
                             static_cast<float>(specArea.getRight()));

        const int hx = static_cast<int>(std::lround(hoverPos.x));
        g.setColour(juce::Colours::white.withAlpha(0.45f));
        g.drawVerticalLine(hx, static_cast<float>(specArea.getY()),
                           static_cast<float>(specArea.getBottom()));

        const juce::String tipText = currentHover.noteName + "  |  "
                                     + juce::String::formatted("%.2fs", currentHover.timeSeconds);
        const int tipW = 148;
        const int tipH = 22;
        int tipX = hx + 12;
        int tipY = static_cast<int>(std::lround(hoverPos.y)) - tipH - 8;

        if (tipX + tipW > specArea.getRight() - 6)
            tipX = hx - tipW - 12;
        if (tipY < specArea.getY() + 6)
            tipY = static_cast<int>(std::lround(hoverPos.y)) + 12;

        const juce::Rectangle<float> tipRect(static_cast<float>(tipX),
                                             static_cast<float>(tipY),
                                             static_cast<float>(tipW),
                                             static_cast<float>(tipH));

        g.setColour(juce::Colour(0xe612151c));
        g.fillRoundedRectangle(tipRect, 4.0f);
        g.setColour(juce::Colour(0xffffb74d).withAlpha(0.75f));
        g.drawRoundedRectangle(tipRect, 4.0f, 1.0f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(tipText, tipRect.toNearestInt(), juce::Justification::centred);
    }

    g.restoreState();
}

void SpectrogramView::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff14161a));
    paintTimeRuler(g);
    paintPianoKeyboard(g);
    paintSpectrogramAndGrid(g);

    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.drawRect(getLocalBounds(), 1);
}