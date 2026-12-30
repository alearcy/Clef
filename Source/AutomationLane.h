#pragma once
#include "ProjectSession.h"
#include "CurveSegment.h"
#include <array>
#include <set>

// D61: an automation lane's curve band in the arrangement: geometry, painting and the editing
// gestures of the five tools. The session owns the curve; a gesture edits a working copy of the
// points and commits it once, on release, as one undo step.
namespace composer { struct ProjectTabChecks; }

namespace composer::automationLane
{
using Point = ProjectSession::AutomationPoint;
// The board: a 4 px resize gutter opens each lane; "+ Lane" sits alone in a 28 px gap.
inline constexpr int gutter = 4, addRowHeight = 28, padding = 5;
inline constexpr float pointRadius = 3.5f, hitRadius = 6.0f;
// The bend stays in Tracktion's quadratic range, so the lane draws exactly what plays.
inline constexpr double maximumBend = curve::maximumBend;

struct Frame
{
    juce::Rectangle<float> band; // the curve's area, inside the lane's padding
    double originX = 0;          // x of beat 0 (D105: a double, far off-screen at sample zoom)
    double pixelsPerBeat = 1;
    float x(double beat) const { return static_cast<float>(originX + beat * pixelsPerBeat); }
    double beat(float px) const { return std::max(0.0, (px - originX) / pixelsPerBeat); }
    float y(double value) const { return band.getBottom() - static_cast<float>(juce::jlimit(0.0, 1.0, value)) * band.getHeight(); }
    double value(float py) const { return juce::jlimit(0.0, 1.0, static_cast<double>((band.getBottom() - py) / std::max(1.0f, band.getHeight()))); }
};

// The curve's value at a beat: held before the first and after the last point, steps for a
// discrete parameter, otherwise Tracktion's segment (straight or quadratic bend).
double valueAt(const std::vector<Point>&, double beat, bool steps);
// Segment i (points i and i + 1) is selected when both its points are; it bends with the others.
bool selectedSegment(const std::set<size_t>& selected, size_t segment);
bool bendable(const std::vector<Point>&, size_t segment);
// Where the bend handle of segment i (points i and i + 1) sits: the curve's middle.
juce::Point<float> bendHandle(const std::vector<Point>&, size_t segment, const Frame&);
std::optional<size_t> pointAt(const std::vector<Point>&, const Frame&, juce::Point<float>);
std::optional<size_t> bendAt(const std::vector<Point>&, const Frame&, juce::Point<float>, bool steps);
// The segment whose drawn curve passes near the pointer.
std::optional<size_t> segmentAt(const std::vector<Point>&, const Frame&, juce::Point<float>, bool steps);

struct Look
{
    juce::Colour colour;
    bool steps = false, read = true;
    std::set<size_t> selected;
    // Erase strokes and the Paint preview: the points about to go are drawn in danger.
    std::set<size_t> doomed;
};
// Paints the band (its surface is the caller's): curve, 22 % fill, ringed points, bend handles.
void paint(juce::Graphics&, const std::vector<Point>&, const Frame&, const Look&);
// D61.2: the Track curve where it plays under a Region lane: a dashed `disabled` guide, no fill or points.
void paintGuide(juce::Graphics&, const std::vector<Point>&, const Frame&, bool steps);
// The empty lane's hint, in the band.
void paintEmpty(juce::Graphics&, const Frame&, const juce::String& text);

// Paint: replaces the points inside [from, to] with samples of the stroke.
std::vector<Point> painted(const std::vector<Point>& base, double from, double to, const std::vector<Point>& stroke);
// Points in beat order (stable for equal beats).
std::vector<Point> sorted(std::vector<Point>);

// D61.3 Shape tool. Line runs from the press to the pointer; the others repeat once per period around the
// press value, ±amplitude (a negative amplitude starts downward). Saw ramps straight, Ramp with Tracktion's bend.
enum class Shape { line, ramp, sine, triangle, square, saw };
inline constexpr std::array<const char*, 6> shapeNames { "Line", "Ramp", "Sine", "Triangle", "Square", "Saw" };
// The shape both tool rows and the Shape commands choose (app-wide, not saved).
Shape& currentShape();
std::vector<Point> shaped(Shape, double from, double to, double centre, double amplitude, double period, bool steps);
// Review 2026-11-05: the period follows the grid (value -1) or is a grid value of its own (grid::bar … 16),
// straight or triplet. App-wide like the shape.
struct ShapePeriod { int value = -1; bool triplet = false; };
ShapePeriod& currentShapePeriod();
// The period choices of the Shape menu, in order after "Grid".
inline constexpr std::array<int, 5> shapePeriodValues { grid::bar, 2, 4, 8, 16 };
juce::String shapePeriodName(const ShapePeriod&);
// The period of a shape (the chosen value, else the grid at that position, 1/16 when Free) and its readout name.
std::pair<double, juce::String> shapePeriod(const ProjectSession&, double beat, double pixelsPerBeat);
juce::String shapeReadout(Shape, double length, double period, const juce::String& periodName, double centre, double amplitude);
// The board's preview: dashed accent curve, its two ends, the readout above its end.
void paintShape(juce::Graphics&, const std::vector<Point>&, const Frame&, bool steps, const juce::String& readout);

// The editing gestures on one lane at a time. A press reads the session's points; drags change a
// working copy; release commits it as one undo step. The selection survives the commit. D61.2: with a
// part, the gesture edits that part's Region points (part-local beats, the frame's origin at the part's
// start) and stays inside [lowest, highest].
class Editor
{
public:
    enum class Tool { select, draw, paint, erase, cut, shape };
    struct Context
    {
        juce::ValueTree track;
        juce::String key;
        Frame frame;
        bool steps = false;
        // Grid snap at the arrangement scale, and the grid lines between two beats.
        std::function<double(double)> snap;
        std::function<std::vector<double>(double, double)> gridLines;
        juce::ValueTree part;
        double lowest = 0, highest = std::numeric_limits<double>::max();
        // D61.3: the Shape period (beats) and its name; the lanes a marquee rectangle crosses (this one when unset).
        double period = 1;
        juce::String periodName = "1/4";
        std::function<std::vector<Context>(juce::Rectangle<float>)> lanesIn;
    };
    // One lane's selected points (a part's Region points with part).
    struct Picked { juce::ValueTree track; juce::String key; juce::ValueTree part; std::set<size_t> indices; };
    struct ShapePreview { std::vector<Point> points; juce::String readout; };
    // D156: with Select, Cmd off every point of an automation lane draws; on a point it toggles the point.
    bool quickDraw(const ProjectSession&, const Context&, juce::Point<float>, juce::ModifierKeys) const;
    // True when the press started a gesture on this lane.
    bool press(ProjectSession&, const Context&, Tool, const juce::MouseEvent&);
    void drag(const juce::MouseEvent&);
    // Commits the gesture; ok and nothing written when nothing changed.
    juce::Result release(ProjectSession&);
    void cancel();
    bool active() const { return kind != Kind::none; }
    bool editing(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p = {}) const
    { return active() && t == context.track && k == context.key && p == context.part; }
    // The points to draw for a lane (a part's Region points with p): the working copy while it is edited.
    std::vector<Point> pointsFor(const ProjectSession&, const juce::ValueTree&, const juce::String&, const juce::ValueTree& p = {}) const;
    std::set<size_t> selectionFor(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p = {}) const;
    std::set<size_t> doomedFor(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p = {}) const
    { return editing(t, k, p) ? doomed : std::set<size_t> {}; }
    bool hasSelection() const { return !picked.empty(); }
    const std::vector<Picked>& selection() const { return picked; }
    void clearSelection() { picked.clear(); }
    // Every selected lane's points go in one undo step.
    juce::Result deleteSelection(ProjectSession&, const juce::String& undoName = "Delete automation points");
    // D61.3: the marquee being dragged, and the Shape preview on a lane.
    std::optional<juce::Rectangle<float>> marquee() const;
    std::optional<ShapePreview> shapeFor(const juce::ValueTree& t, const juce::String& k, const juce::ValueTree& p = {}) const;
    // D61.3 clipboard, shared by the arrangement and the roll: the selected points of every lane, in project beats
    // from the earliest one. Paste puts that point on `beat`: one copied lane into `focused` (a lane of the same
    // kind, continuous or stepped) or, with several, each into its own lane; a Region lane takes the points that
    // land in its parts. A paste replaces the points under its span and leaves the pasted points selected.
    // Returns the earliest copied point's project beat.
    double copySelection(const ProjectSession&);
    juce::Result cutSelection(ProjectSession&);
    juce::Result paste(ProjectSession&, std::optional<std::pair<juce::ValueTree, juce::String>> focused, double beat,
                       const juce::String& undoName = "Paste automation points");
    // A copy right after the selection's last point, one grid step on (as controller points duplicate).
    juce::Result duplicateSelection(ProjectSession&, double gridStep);
    static bool canPaste();
    // Double-click: the point under the pointer, for the value and position fields.
    std::optional<size_t> pointUnder(const ProjectSession&, const Context&, juce::Point<float>) const;
    juce::Result setPoint(ProjectSession&, const juce::ValueTree&, const juce::String&, size_t index, double beat, double value,
                          const juce::ValueTree& part = {});
    // The Track curve, or a part's Region curve.
    static std::vector<Point> load(const ProjectSession&, const juce::ValueTree& track, const juce::String& key, const juce::ValueTree& part);
    static juce::Result store(ProjectSession&, const juce::ValueTree& track, const juce::String& key, const juce::ValueTree& part,
                              const std::vector<Point>&, const juce::String& undoName);
private:
    enum class Kind { none, movePoints, bend, segment, paint, draw, erase, idle, marquee, shape };
    Kind kind = Kind::none;
    Context context;
    std::vector<Point> points, original;
    std::set<size_t> doomed, moving;
    std::vector<Picked> picked, base;
    size_t index = 0;
    juce::Point<float> corner;
    ProjectSession* owner = nullptr;
    double shapeFrom = 0, shapeTo = 0, centre = 0, amplitude = 0;
    Shape shape = Shape::sine;
    juce::Point<float> start;
    std::vector<Point> stroke;
    double strokeFrom = 0, strokeTo = 0;
    bool changed = false;
    double bounded(double beat) const { return juce::jlimit(context.lowest, std::max(context.lowest, context.highest), beat); }
    double snapped(double beat, bool alt) const { return bounded(alt || !context.snap ? beat : context.snap(beat)); }
    double stepped(double value) const { return context.steps ? std::round(value) : value; }
    // The context lane's selection; other lanes keep theirs only with keep.
    void select(const std::set<size_t>&, bool keep = false);
    std::vector<Point> shapePoints() const;
    friend struct composer::ProjectTabChecks; // D111
};
}
