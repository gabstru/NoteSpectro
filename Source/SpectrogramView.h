#pragma once

#include "ChordIdentifier.h"
#include "CqtAnalyzer.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <set>
#include <vector>

struct HoverNoteInfo
{
    bool valid = false;
    int midiNote = 0;
    int centsOffset = 0;
    double freqHz = 0.0;
    double timeSeconds = 0.0;
    float magnitudeDb = -120.0f;
    juce::String noteName;
    juce::String framePeaksSummary;
};

class SpectrogramView : public juce::Component
{
public:
    using HoverCallback = std::function<void(const HoverNoteInfo&)>;
    using ChordSelectionCallback = std::function<void(const ChordIdentification&, const std::set<int>&)>;
    using ViewportCallback = std::function<void(bool hasCustomViewport,
                                                double minSemi,
                                                double maxSemi,
                                                double minTime,
                                                double maxTime)>;

    SpectrogramView();

    void restoreSession(std::shared_ptr<const CqtResult> result,
                        float rangeDb,
                        float gamma,
                        bool showGrid,
                        bool showFundamentals,
                        const std::set<int>& restoredPinnedNotes,
                        bool useCustomViewport,
                        double minSemi,
                        double maxSemi,
                        double minTime,
                        double maxTime);

    void setDynamicRangeDb(float rangeDb);
    void setContrastGamma(float gamma);
    void setGridVisible(bool shouldShow);
    void setFundamentalsOverlayEnabled(bool enabled);
    bool isFundamentalsOverlayEnabled() const noexcept { return fundamentalsOverlayEnabled; }
    void setPlayheadState(bool visible, double relativeTimeSeconds, bool isPlaying);
    void resetZoom();
    void clearPinnedNotes();

    ChordIdentification getCurrentChordInfo() const { return ChordIdentifier::identify(pinnedNotes); }

    void setHoverCallback(HoverCallback cb) { onHoverChanged = std::move(cb); }
    void setChordSelectionCallback(ChordSelectionCallback cb) { onChordSelectionChanged = std::move(cb); }
    void setViewportCallback(ViewportCallback cb) { onViewportChanged = std::move(cb); }

    void paint(juce::Graphics&) override;
    void resized() override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

private:
    static constexpr int kPianoWidth = 56;
    static constexpr int kRulerHeight = 22;
    static constexpr double kMinVisibleSemitones = 8.0;
    static constexpr double kMinVisibleSeconds = 0.15;

    void rebuildSpectrogramImage();
    void clampViewBounds();
    void updateHoverFromPoint(juce::Point<float> pos);
    void clearHover();
    void togglePinnedNote(int midiNote);
    void notifyChordSelectionChanged();
    void notifyViewportChanged(bool hasCustomViewport);

    double getTotalSemitones() const noexcept;
    double getTotalDuration() const noexcept;
    float semiToY(double semi) const noexcept;
    double yToSemi(float y) const noexcept;
    float timeToX(double timeSec) const noexcept;
    double xToTime(float x) const noexcept;

    void zoomVerticalAround(double anchorSemi, double factor);
    void zoomHorizontalAround(double anchorTime, double factor);

    void paintTimeRuler(juce::Graphics& g) const;
    void paintPianoKeyboard(juce::Graphics& g) const;
    void paintSpectrogramAndGrid(juce::Graphics& g) const;

    juce::String computeFramePeaksSummary(int frame) const;

    std::shared_ptr<const CqtResult> cqt;
    juce::Image spectrogramImage;

    float dynamicRangeDb = 55.0f;
    float contrastGamma = 1.3f;
    bool gridVisible = true;
    bool fundamentalsOverlayEnabled = true;

    bool playheadVisible = false;
    bool playheadPlaying = false;
    double playheadTimeSeconds = 0.0;

    std::set<int> pinnedNotes;

    double viewMinSemi = 0.0;
    double viewMaxSemi = 84.0;
    double viewMinTime = 0.0;
    double viewMaxTime = 1.0;

    juce::Rectangle<int> rulerArea;
    juce::Rectangle<int> pianoArea;
    juce::Rectangle<int> specArea;

    bool isPanning = false;
    bool clickCandidate = false;
    bool hasDragged = false;
    int lastSingleClickMidi = -1;
    juce::uint32 lastSingleClickTimeMs = 0;

    juce::Point<float> dragStartPos;
    double dragStartMinSemi = 0.0;
    double dragStartMaxSemi = 84.0;
    double dragStartMinTime = 0.0;
    double dragStartMaxTime = 1.0;

    juce::Point<float> hoverPos { -1.0f, -1.0f };
    HoverNoteInfo currentHover;
    HoverCallback onHoverChanged;
    ChordSelectionCallback onChordSelectionChanged;
    ViewportCallback onViewportChanged;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrogramView)
};