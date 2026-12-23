#pragma once
#include "ComposerTheme.h"
#include "PlayheadMotion.h"
#include "ProjectSession.h"
#include "WaveformDrawing.h"
#include "AutomationLane.h"
#include <set>

namespace composer
{
namespace audioEditor
{
inline juce::String middot() { return juce::String::fromUTF8(" \xc2\xb7 "); }
}
// D73: the lower panel's Editor content for plain (non-ARA) audio parts. One lane per selected part with its
// waveform drawn through its warp map, a Guide toggle and, on the lanes whose transients count, the threshold as
// a dashed pair to drag; the band of those transients (the guides', merged) and the warp markers, editable by
// hand; and the Audio functions drawer (Quantize: Warp or Slice, with D102's parameters and live preview). The
// session owns the data (guide flags and thresholds included); this view keeps the selection, the zoom, the
// focused lane and the drawer's values.
class AudioEditorPanel final : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit AudioEditorPanel(ProjectSession&);
    ~AudioEditorPanel() override;

    // The parts to show, in arrangement order. A new set of parts, or a new active part, focuses `active`: a click
    // in the band and the playhead commands add to the focused part.
    void show(const std::vector<juce::ValueTree>& parts, const juce::ValueTree& active);
    void release();
    const std::vector<juce::ValueTree>& shownParts() const { return parts; }
    juce::ValueTree focus() const { return focusPart; }

    // Registry commands (MainCommands) act through these.
    bool canQuantize() const;
    void quantize();                    // Apply: commits a running preview, else runs with the drawer's values
    bool canAddAtPlayhead() const;
    void addMarkerAtPlayhead();
    void findMarkers();                 // Find markers: detects the shown parts again, hand edits kept
    bool canSliceAtMarkers() const;
    void sliceAtMarkers();
    bool hasMarkers() const { return !marks().empty(); }
    bool hasSelection() const { return !selectedTransients.empty() || !selectedMarkers.empty() || gainEditor.hasSelection(); }
    void deleteSelection();
    void toggleGuide(const juce::ValueTree& part);
    void cancelPreview();

    // The host's status row and the registry's Delete for the panel's selection.
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onDeleteKey;
    // D143: the host moves the playhead on every display frame and scrolls the view under it, both in seconds
    // (the view in pixels along the time axis). onScrolled: the composer scrolled in time by hand.
    void movePlayhead(double seconds);
    ScrollFollow::Axis followAxis(double seconds) const;
    double timeScale() const { return pixelsPerSecond; }
    bool showsTime(double seconds) const; // the shown parts sound there
    void followTo(double x);
    std::function<void()> onScrolled;
    // D75: the Stretch section's Mode menu (the part menu's Stretch Mode rows, bound to the registry).
    std::function<juce::PopupMenu()> stretchModeMenu;
    // D77: the lanes' Gain lines toggle runs the registry's Show Gain Lines in Audio Editor (the editor's own).
    std::function<void()> onToggleGainLines;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

    static constexpr int headerHeight = 28, drawerWidth = 232, labelWidth = 112, rulerHeight = 40, bandHeight = 16,
                         handleHeight = 14, minimumLane = 96;

private:
    friend struct PlayheadUIChecks; // D143
    friend struct AudioQuantiseUIChecks;
    friend struct GainCurveUIChecks;
    friend struct StretchModeUIChecks;
    struct Drawer;
    struct Lane
    {
        juce::ValueTree part;
        juce::String track, name, reference;
        juce::Colour colour;
        int trackIndex = -1;
        double start = 0, length = 0, offset = 0, stretch = 1, fileSeconds = 0;
        bool reversed = false, preparing = false, pending = false; // pending: D75, a new copy renders, the previous plays
        float prepared = 0;
        std::vector<audioQuantise::Marker> markers; // the warp map (the markers that pull)
        // The pentagons: the lane's markers (its active transients), or the guides' hits for a lane that follows
        // them; source and the warp seconds each plays at.
        std::vector<audioQuantise::Marker> points;
        juce::AudioThumbnailBase* thumbnail = nullptr;
        // D73 Slice: the other pieces of the same file on the lane's track, drawn with it.
        std::vector<Lane> pieces;
        double warpOf(double partSeconds) const;
        double sourceOf(double partSeconds) const;
        double partOf(double source) const;
    };
    void timerCallback() override;
    void scrollBarMoved(juce::ScrollBar*, double) override;
    // Lanes past the panel's height scroll vertically (wheel, or the bar at the right).
    juce::Rectangle<int> lanesArea() const;
    int lanesHeight() const;
    // Parts on one track share a single row, each at its place on the timeline; parts of several tracks take a
    // row each (with Guide toggles).
    bool sharedRow = false;
    size_t rowCount() const { return sharedRow ? 1 : std::max<size_t>(1, lanes.size()); }
    juce::Rectangle<int> spanBounds(size_t lane) const;
    void clampLaneScroll();
    int laneScroll = 0;
    juce::ScrollBar laneBar { true };
    void reload();
    void describeStretch();
    void fitView();
    juce::Rectangle<int> timeline() const;
    juce::Rectangle<int> laneBounds(size_t lane) const;
    juce::Rectangle<int> bandBounds() const;
    float xOf(double seconds) const;
    double secondsAt(float x) const;
    const Lane* focusLane() const;
    // The lanes whose transients count: the guides, or the focused lane when no part is a guide.
    std::vector<size_t> sourceLanes() const;
    bool countsTransients(size_t lane) const;
    // A lane shows and edits its own markers unless it follows guides (some part shown is a guide, not this one).
    bool ownMarkers(size_t lane) const;
    // The band's marks: the transients of the source lanes, merged in time order.
    struct Mark { size_t lane = 0; double source = 0; bool hand = false; };
    std::vector<Mark> marks() const;
    int laneAt(juce::Point<float>) const;
    std::optional<size_t> transientAt(float x) const;
    // The threshold pair of a lane: its offset from the lane's centre, and the lane under a press near it.
    float thresholdOffset(size_t lane, double db) const;
    std::optional<size_t> thresholdAt(juce::Point<float>) const;
    std::vector<std::unique_ptr<juce::TextButton>> guideButtons; // one per lane, in its label column
    void layoutGuideButtons();
    std::optional<size_t> markerAt(size_t lane, float x) const;
    double snappedSource(const Lane&, float x, bool free) const;
    void previewQuantize();
    ProjectSession::AudioQuantiseRequest request() const;
    void paintLane(juce::Graphics&, const Lane&, juce::Rectangle<int>) const;
    void paintWave(juce::Graphics&, const Lane& piece, const Lane& shown, juce::Rectangle<int> body) const;
    std::optional<Lane> laneFor(const juce::ValueTree& part, const std::vector<PartInfo>& all);
    bool thumbnailsReady() const;
    void paintRuler(juce::Graphics&, juce::Rectangle<int>) const;
    void status(const juce::String&) const;

    ProjectSession& session;
    std::vector<juce::ValueTree> parts;
    juce::ValueTree focusPart, lastActive;
    std::vector<Lane> lanes;
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnailBase>> thumbnails;
    mutable waveform::SampleReaders sampleReaders; // the file's own samples where the overview is too coarse
    double viewStart = 0, pixelsPerSecond = 200;
    bool viewFitted = false;
    std::set<size_t> selectedTransients;      // indices into marks()
    std::set<std::pair<size_t, size_t>> selectedMarkers; // (lane, marker)
    struct Drag
    {
        enum class Kind { transient, marker, threshold } kind = Kind::transient;
        size_t lane = 0, index = 0;
        double fromSource = 0, toSeconds = 0; // toSeconds: project seconds under the pointer; a threshold's dB
        bool moved = false;
        float startX = 0;
    };
    std::optional<Drag> drag;
    bool locating = false; // a press on the rulers moves the playhead (and follows a drag)
    void locate(float x);
    // A transient edit during a preview: the preview steps aside, the edit is its own undo step, the preview is
    // recomputed from the edited transients.
    void editTransients(const std::function<juce::Result()>&);
    // The drawer's Threshold slider: the focused lane when its transients count, else the first that counts. A drag
    // follows live; its release (or a click, key or wheel step) is one undo step from the value before.
    std::optional<size_t> thresholdLane() const;
    void showThreshold(double db);
    void commitThreshold(double from, double to);
    bool wasDetecting = false;
    double playheadSeconds = 0; // where the playhead is drawn; movePlayhead moves it
    std::unique_ptr<Drawer> drawer;
    // D77: every lane shows its part's gain line, edited as the arrangement's (the lane runs in seconds). Select
    // near the line or a point; Cmd-click adds a point, Alt-click on a point removes it; a part without points drags
    // its part gain.
    automationLane::Editor gainEditor;
    std::vector<std::unique_ptr<juce::TextButton>> gainButtons; // D77: one per lane, under Guide at the label column's foot
    struct GainDrag { size_t lane = 0; double startDb = 0, db = 0; float downY = 0; bool moved = false; };
    std::optional<GainDrag> gainDrag;
    juce::Rectangle<int> laneBody(size_t lane) const { return laneBounds(lane).withTrimmedTop(handleHeight).withTrimmedBottom(1); }
    automationLane::Editor::Context gainContext(size_t lane) const;
    std::function<double(double)> gainPositionAt(const Lane&) const; // edit seconds → the line's position
    std::function<float(double)> gainScale(const Lane&) const;        // original-file seconds → relative gain
    void paintGainLine(juce::Graphics&, size_t lane, juce::Rectangle<int> body) const;
    bool pressGain(size_t lane, const juce::MouseEvent&);
};
}
