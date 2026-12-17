#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// D42: the global tempo row under the arrangement ruler. The timeline keeps it at the top of the
// visible area; it also paints the ruler band the timeline hands it, so both stay above scrolled track
// headers, and lets ruler clicks fall through to the timeline. Every edit is one whole-map write on
// mouse up, so a gesture is one undo step.
class TempoLane final : public juce::Component
{
public:
    enum class Tool { select, draw, erase };
    TempoLane(ProjectSession&, double pixelsPerBeat, int rulerHeight);
    static constexpr int collapsedHeight = 20;
    // The tempo row alone, without the ruler band above it.
    int laneHeight() const;
    // D105: axisOffset is the arrangement axis window's left edge in whole-arrangement pixels.
    void setView(int labelWidth, int viewX, double axisOffset = 0);
    // D48: the arrangement's horizontal zoom.
    void setScale(double pixelsPerBeat);
    void setPlayhead(double beat);
    void setTool(Tool);
    // The arrangement's armed-tool pointer, shown over the lane area like over the track rows.
    void setToolCursor(juce::MouseCursor cursor) { toolCursor = std::move(cursor); }
    // Re-read the map after an outside change: cancels gestures and drops stale selection.
    void refresh();
    bool hasSelection() const { return !selection.empty(); }
    bool editing() const { return editor.isVisible(); }
    // Registry actions; the commands route here while the row has focus.
    void insertAtPlayhead();
    void editSelected();
    void toggleRamp();
    void deleteSelection();
    void toggleCollapsed();
    std::function<void(juce::Graphics&)> paintRuler;
    std::function<void()> onChanged, onLayout;
    std::function<void(juce::String)> onError;
    std::function<bool(const juce::KeyPress&)> onCommandKey;
    std::function<juce::String(int)> commandShortcut;
    const std::vector<double>& selectedBeats() const { return selection; }

    void paint(juce::Graphics&) override;
    bool hitTest(int x, int y) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    friend struct TempoLaneChecks;
    using Point = tempo::Point;
    enum class Gesture { none, pending, move, marquee, draw, line, erase, resize };
    struct Editor : juce::TextEditor
    {
        explicit Editor(TempoLane&);
        void focusLost(FocusChangeType) override;
        bool keyPressed(const juce::KeyPress&) override;
        TempoLane& lane;
    };
    std::vector<Point> shown() const;
    tempo::Range range() const;
    juce::Rectangle<float> curveArea() const;
    float xOf(double beat) const { return static_cast<float>(labelWidth + beat * scale - axisOffset); }
    double beatOf(float x) const { return std::max(0.0, (x - labelWidth + axisOffset) / scale); }
    float yOf(double bpm) const;
    double bpmOf(float y) const;
    double snap(double beat, bool bypass) const;
    double strokeStep(double beat, bool fine) const;
    int pointAt(juce::Point<float>) const;
    bool inHeader(juce::Point<float> p) const { return p.x < viewX + labelWidth; }
    void commit(const std::vector<Point>&, const juce::String& undoName);
    void cancelGesture();
    void addStroke(juce::Point<float>, bool fine);
    void collectErase(juce::Point<float>);
    void showMenu(juce::Point<float>, juce::Point<int> screen);
    void showHeaderMenu(juce::Point<int> screen);
    void openEditor(double beat);
    void finishEdit(bool commitValue);
    void paintCurve(juce::Graphics&, const std::vector<Point>&, juce::Rectangle<float>, tempo::Range, bool points);

    ProjectSession& session;
    double scale;
    const int rulerBase;
    // D44: the ruler band above the row grows with the timeline rows that are on.
    // D90: plus the locator band at the ruler's bottom.
    int rulerHeight() const { return timecode::rulerHeight(session.rulerRows(), rulerBase) + locator::bandHeight; }
    int labelWidth = 260, viewX = 0;
    double axisOffset = 0;
    double playheadBeat = 0;
    Tool tool = Tool::select;
    juce::MouseCursor toolCursor;
    std::vector<double> selection;
    std::optional<double> hoveredBeat; // the point under the pointer: its tempo shows beside it
    std::vector<Point> painted;
    Gesture gesture = Gesture::none;
    juce::Point<float> down, last;
    std::vector<Point> original;
    std::optional<std::vector<Point>> preview;
    std::optional<tempo::Range> frozen;
    std::vector<double> grabbed, erased;
    std::map<double, double> stroke;
    double grabbedBeat = 0, grabbedBpm = 0;
    int resizeOriginal = 64;
    juce::String label;
    Editor editor { *this };
    double editedBeat = 0;
};
}
