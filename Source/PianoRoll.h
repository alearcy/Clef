#pragma once
#include "ComposerTheme.h"
#include "NoteGestures.h"
#include "ZoomScrollBars.h"
#include "AutomationLane.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace composer
{

class PianoRoll : public juce::Component, public juce::DragAndDropTarget
{
public:
    // D06.2: chords dragged from the chord lane. While they hover, ghost notes preview the voicing
    // (the last write settings) at the pointer's grid position, Alt free; the drop hands the chords,
    // moved there in project beats, to the host, which writes them.
    std::function<void(std::vector<chord::Event>)> onChordsDropped;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    const std::vector<chord::Event>& chordDropPreview() const { return chordDrop; }
    bool articulationsShown() const;
    bool articulationsFolded() const;
    bool articulationFocus() const;
    bool canEditArticulations() const;
    bool hasArticulationSelection() const;
    bool canPasteArticulations() const;
    juce::Component* articulationLane() const;
    void articulationCommand(int);
    std::function<void(int)> onArticulationCommand;
    std::function<juce::String(int)> articulationCommandHint;
    // D86 score lane: shown in the lane stack; its commands need an open part.
    bool scoreShown() const;
    bool canUseScore() const;
    void toggleScore();
    bool dynamicsShown() const;
    void toggleDynamicsLane();
    juce::Component* dynamicsLaneComponent() const;
    void toggleScoreTransposed();
    void changeScoreDetail(double delta);
    void applyScoreTiming();
    void editScoreSettings();
    // Notation dynamics of the active part: a mark at the playhead; the mark pressed last can be reversed or deleted.
    void insertScoreDynamic();
    bool hasScoreDynamic(bool hairpinOnly) const;
    void reverseScoreHairpin();
    void deleteScoreDynamic();
    juce::Component* scoreLaneComponent() const;
    // D86 check hook: the written noteheads painted last, in the lane's frame, with their source notes.
    std::vector<std::pair<juce::Rectangle<float>, juce::ValueTree>> scoreHeads() const;
    // D28 controller lanes: the commands act on the focused lane, or the first one.
    int controllerLaneType() const; // the focused lane, else the first: what the lane commands act on
    bool controllerLaneFocused() const { return focusedLane >= 0; } // the lane holds the edit keys, not the notes
    void focusControllerLane(int index);
    // Adding a lane that already exists focuses it instead of creating a second one.
    void focusControllerLaneType(int type);
    // Inline rename of the focused lane, from the command registry or the lane context menu.
    void renameControllerLane();
    // D28 layout facts: the checks and the host use these instead of reaching into the lane components.
    // D28 point selection: the shared copy, paste, duplicate and delete commands act on it.
    bool hasControllerSelection() const;
    bool canPasteControllerPoints() const;
    void selectAllControllerPoints();
    void deleteControllerSelection();
    void copyControllerSelection();
    void pasteControllerPoints();
    void duplicateControllerSelection();
    // D28 follow-up: the curvature of the selected segments of the focused lane, else of its focused
    // segment (the one whose bend handle was pressed). Percent: 0 is straight, positive bows upward.
    bool hasControllerCurveTarget() const;
    double controllerCurvature() const;
    juce::Result setControllerCurvature(double percent);
    juce::Rectangle<int> velocityLaneBounds() const;
    juce::Rectangle<int> keybedBounds() const;
    juce::Rectangle<int> controllerLaneBounds(int index) const;
    int noteAreaHeight() const;
    std::function<void()> onAddControllerLane;
    std::function<void(int)> onControllerLaneMenu;
    // D61.2: the shown part's track's Region lanes stack under the controller lanes. Their menu and the
    // point fields are the arrangement's, so the lane commands act on the same lane.
    std::function<void(const juce::ValueTree& track, const juce::String& key, juce::Point<int> screen)> onRegionLaneMenu;
    std::function<void(const juce::ValueTree& track, const juce::String& key, size_t index, juce::Point<int> screen,
                       const juce::ValueTree& part)> onRegionPointEdit;
    bool hasAutomationSelection() const;
    void deleteAutomationSelection();
    // D61.3: the shared automation clipboard on the focused Region lane (Cut, Copy, Paste at the playhead, Duplicate).
    bool canPasteAutomation() const;
    void automationClipboard(int command);
    juce::Rectangle<int> regionLaneBounds(int index) const;
    // D61.2 check hooks: a Region lane's component and its curve frame, read only.
    juce::Component* regionLane(int index) const;
    automationLane::Frame regionLaneFrame(int index) const;
    // D121: room kept at the left, under the ruler rows, for the host's MIDI functions drawer, so the
    // roll's header stays joined to the track column's.
    void setLeftInset(int);
    int gridTop() const { return noteTop(); }
    int rulerBottom() const { return rulerHeight(); } // where the host's drawer starts
    int keybedRight() const { return columnLeft() + keyWidth; }
    int leftInsetWidth() const { return leftInset; }
    // D121: in the Editor the arrangement's ruler is the only one. Locked, the roll hides its own ruler and
    // draws absolute beat b at x = xOfZero + b × pixelsPerBeat (its own coordinates), as the ruler above
    // does; its horizontal zoom, scroll and fit go to the host, which moves the arrangement's view.
    struct TimelineLock { double pixelsPerBeat = 0, xOfZero = 0; };
    void lockTimeline(std::optional<TimelineLock>);
    bool timelineLocked() const { return timelineLock.has_value(); }
    std::function<void(double factor, int rollX)> onTimelineZoom;
    std::function<void(double pixels)> onTimelineScroll;
    std::function<void(double startBeat, double endBeat, int leadingPixels)> onTimelineFit;
    std::function<std::pair<double, double>()> timelineAxis; // the arrangement's whole width and view
    std::function<void(double)> onTimelineScrollTo;
    // D121: Esc with no gesture and no selection; true when the host used it.
    std::function<bool()> onIdleEscape;
    explicit PianoRoll(ProjectSession&);
    ~PianoRoll() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void setPlayhead(double projectBeat);
    // D143: movePlayhead draws the line, on every display frame; updateAtPlayhead refreshes what depends on the
    // position (lit keys, lane values, the score, the take being recorded), at the status rate. setPlayhead does both.
    void movePlayhead(double projectBeat);
    void updateAtPlayhead(double projectBeat);
    // Follow playhead: scrolls by a page when the playhead leaves the visible time range.
    void revealPlayhead(double projectBeat);
    void resized() override;
    void refresh();
    // The four editing tools, independent from the arrangement's own tool state.
    // D61.3: Shape edits automation lanes only; elsewhere it acts as Select.
    enum class Tool { select, draw, paint, erase, cut, shape, glue };
    // D92: cut the selected notes (all notes crossing it when none) at the playhead.
    void splitAtPlayhead();
    void setTool(Tool);
    Tool currentTool() const { return tool; }
    // The pointer shows the armed tool's own glyph; Select keeps the platform arrow.
    style::Icon currentToolIcon() const;
    void applyToolCursor();
    // D39: the project grid. A Fixed value seeds the proposed length as well; Free and Auto leave
    // the proposal untouched, so zooming in Auto never changes Draw or Paint lengths.
    void setGrid(grid::Setting);
    // The grid value in force at this zoom (Auto resolved), and its step at the part start; 0 = Free.
    int gridValue() const;
    double gridStep() const;
    // D102: the grid value the roll draws now (Auto resolved at the current zoom).
    int gridValueInView() const;
    // D103: the playhead rounded down to the snap grid; and the step cursor's band (none hides it).
    double snapDown(double absoluteBeat) const;
    void setStepCursor(std::optional<double> lengthInBeats);
    // Fired when the grid setting or, in Auto, the zoom changes the value in force.
    std::function<void()> onGridChanged;
    // Explicit Durata: re-seeds the proposal the next inserted note will use.
    void setNoteLength(double beats);
    // Draw keeps its own last length; Paint always uses the explicit Durata seed. Snap/Durata
    // changes reset the Draw memory, while a Paint stroke never touches it.
    double proposedNoteLength() const { return noteLengthFor(tool == Tool::paint); }
    // D49: the arrangement's inline Draw and Paint use the same two lengths.
    double noteLengthFor(bool paint) const { return paint ? noteLength : drawLastLength.value_or(noteLength); }
    // Only a committed Draw insertion (here or inline, D49) becomes the next Draw proposal; Paint never does.
    void rememberDrawLength(double beats);
    // D34: the part's end in part-local beats, including the live resize preview when dragging.
    double partEndInBeats() const;
    bool isPartResizing() const { return partResizePreview.has_value(); }
    // New/open document: forget the insertion override and return to the Durata seed.
    void resetProposedNoteLength();
    // Display-only hover preview for Draw and Paint, or empty when no insertion is proposed.
    std::optional<NoteValue> ghostNote() const { return ghost; }
    // Fired when Snap, Durata or a committed insertion changes the proposed length.
    std::function<void(double)> onProposedLengthChanged;
    // D91: the anchor is a viewport x that keeps its beat; default the left edge.
    void zoom(double factor, std::optional<int> anchorX = {});
    // D91: one row-height step, keeping the pitch at the centre or at the anchor y.
    void zoomRows(bool in, std::optional<int> anchorY = {});
    // D91: lit while pressing the fit again would return to the previous view.
    bool fitActive(bool width) const;
    // Fired after any zoom or scroll, so the host can light its fit buttons.
    std::function<void()> onViewChanged;
    // D48: the edited part fills the width; the selected (else visible) notes' pitch range fills the
    // height. Invoking a fit again with nothing changed in between returns to the view before it.
    void fitWidth();
    void fitActivePart();
    void fitHeight();
    // Velocity of a keybed press at a pointer x across the keybed column: the column reads as a
    // velocity ramp, loudest on its left edge and softest on its right.
    static int keybedVelocity(float x, int width);
    void selectAll();
    void deleteSelection();
    void duplicateSelection();
    // Glue: the selected notes of one pitch in a part become one note (the Glue tool's click glues a note to the
    // next of its pitch). Copy and paste go through the application clipboard; a paste lands at the playhead.
    void glueSelection();
    void glueNoteAt(juce::Point<float> canvasPoint);
    void copySelection();
    void cutSelection();
    void pasteAtPlayhead();
    bool canPasteNotes() const { return session.canPasteNotes(); }
    void addNote();
    std::vector<NoteEdit> selectedNotes() const;
    // D129: the selected notes' abstract articulation.
    void applyArticulation(const juce::String& abstract);
    bool canApplyArticulation() const;
    bool articulationLinked(const juce::String& abstract) const;
    // D49: the note selection is shared with the arrangement's inline parts; it fires onSelectionChanged.
    void setSelectedNotes(std::vector<juce::ValueTree>);
    // D49: numeric velocity entry on the primary (else first) selected note's dot.
    void editVelocity();
    void focusEditor();
    void resumeFocus(); // the keys return to the grid or the articulation lanes, whichever held them last
    void setKeyboardHelp(const juce::String&);
    void cancelGesture();
    std::function<void()> onSelectionChanged, onEdited, onSeek, onLocatorsChanged;
    std::function<void(juce::String)> onStatus;
    // D49: neutral readouts (the velocity under the pointer or being dragged) for the status bar.
    std::function<void(juce::String)> onReadout;
    // D44: right-click on the ruler; the host shows the registry's timeline-row menu there.
    std::function<void(juce::Point<int>)> onRulerMenu;
    // D69: right-click on the note grid with notes selected (a note clicked outside the selection
    // becomes the selection first); the host shows the note commands there.
    std::function<void(juce::Point<int>)> onNoteMenu;
    std::function<bool(const juce::KeyPress&)> onCommandKey;
    // D102: a key the roll handles itself (not a command) is about to act.
    std::function<void()> onUserKey;
    // D46: the open-part column and the part commands. The column shows while more than one part
    // is open, unless the composer hid it.
    bool isPartColumnShown() const;
    bool isPartColumnHidden() const { return partColumnHidden; }
    void togglePartColumn();
    void activatePart(const juce::ValueTree&);
    void goToPart(const juce::ValueTree&); // activates it and brings it into view
    void revealActivePart();
    std::function<void()> onFitActivePart; // fits the shared time axis to the active part
    // +1/-1: the next or previous shown part becomes active.
    void stepActivePart(int direction);
    // Cycles shown, ghost, hidden on the last part touched in the column, else the active part.
    void cyclePartVisibility();
    void showParts(bool onlyActive);
    // Fired after the active part or a visibility changed; the host refreshes the whole window.
    std::function<void()> onPartsChanged;
    // D06.3 harmony. The Selection readout: the selected notes' chord ("Dm9 · ii9"), else the chord of
    // the open part's notes under the playhead; empty under two pitch classes.
    juce::String harmonyReadout() const;
    // Fired when the readout may have changed (selection, playhead, edits).
    std::function<void()> onHarmonyChanged;
    // The view toggles are the session's (saved with the document); these re-read them and repaint.
    void setFold(chord::Fold);
    // The Fold menu button beside the ruler's bars row; the host shows the registry's fold menu.
    juce::TextButton foldButton;
    std::function<void(juce::Component&)> onFoldMenu;
    void syncFoldButton();
    // D155: the note preview switch above the keybed; the host runs the registry command.
    style::TrackStateButton notePreviewButton { style::TrackStateButton::Kind::monitor };
    std::function<void()> onNotePreview;
    void toggleScaleRows();
    void toggleTransposeRow();
    // The rows shown, top to bottom (all 128 with no fold).
    const std::vector<int>& shownPitches() const { return rowPitches; }
    // D06.3 build (⌃-drag up from a note) and strum (⌃⌥-drag on a chord): the ghosts of a build in
    // progress and its ladder caption, for the checks.
    const std::vector<NoteValue>& buildGhosts() const { return built; }
    juce::String buildLadder() const;

private:
    friend struct CommandChecks;
    friend struct ChordChecks;
    friend struct TranspositionChecks; // D78: the Transpose row
    friend struct LibrarySnapshotChecks;
    friend struct TimecodeChecks;
    friend struct MarkerChecks;
    friend struct MultiPartChecks;
    friend struct InlineEditingChecks;
    friend struct FitViewChecks;
    friend struct LocatorChecks;
    friend struct ArticulationLaneChecks;
    friend struct ScoreLaneChecks;
    struct Canvas;
    struct ScrollingViewport;
    struct HiddenNotes;
    struct Keyboard;
    struct Ruler;
    struct Velocity;
    // D28: one component per visible controller lane, plus the header column in the keybed.
    struct Controller;
    struct LaneHeaders;
    struct PartColumn;
    struct Articulations;
    struct ScoreLane;
    std::unique_ptr<ScoreLane> scoreLane;
    int scoreHeight() const;
    struct DynamicsLane;
    std::unique_ptr<DynamicsLane> dynamicsLane;
    int dynamicsHeight() const;
    std::unique_ptr<Articulations> articulations;
    int articulationHeight() const;
    int noteTop() const;
    void leaveArticulations();
    std::unique_ptr<PartColumn> partColumn;
    juce::ValueTree partColumnTarget;
    int partColumnPreferred = 160;
    bool partColumnHidden = false;
    int partColumnWidth() const;
    int leftInset = 0;
    std::optional<TimelineLock> timelineLock;
    int gridPad = 0, lockedViewX = 0; // locked: the grid starts gridPad past the keybed, scrolled to lockedViewX
    int columnLeft() const { return leftInset + partColumnWidth(); } // where the keybed starts
    void partsChanged();
    // The column plus the keybed: where the note grid starts.
    int leftWidth() const;
    enum class Gesture { none, move, resize, resizeStart, draw, paint, erase, cut, marquee, velocity, build, strum, copy };
    // D06.3: the rows shown top to bottom and each pitch's row (-1 when folded away). Rebuilt from the
    // fold, the scales over the editor range and the shown notes, never during a gesture.
    std::vector<int> rowPitches;
    std::array<int, 128> pitchRows {};
    void rebuildRows();
    int rowOf(int pitch) const;
    int rowCount() const { return static_cast<int>(rowPitches.size()); }
    // The pitch whose row is `rows` rows above `pitch`'s (clamped to the shown rows).
    int pitchRowsAbove(int pitch, int rows) const;
    // D06.3 build and strum.
    bool chordModifier(const juce::ModifierKeys&) const;
    // D156: with Select, Cmd (Control when the chord gestures use Cmd) draws on empty grid and copies a dragged note.
    bool quickModifier(const juce::ModifierKeys&) const;
    juce::ValueTree copyPressed; // the note under the press of a copy drag
    bool copyMoved = false;
    bool beginChordGesture(const juce::MouseEvent&);
    void popupNoteMenu(const juce::MouseEvent&);
    void updateBuild(const juce::MouseEvent&);
    void updateStrum(const juce::MouseEvent&);
    // D06.3 follow-up: a chord shaped inside a Draw or Paint stroke (steps, strum), on every drawn root.
    void updateDrawnChord(const juce::MouseEvent&);
    void leaveDrawnChordModifier(const juce::MouseEvent&);
    void refreshDrawnChords();
    int drawSteps = 0, paintPitchShift = 0;
    double drawStrum = 0;
    bool drawStrumUp = true, drawModifierHeld = false;
    std::optional<float> strumRefX;
    NoteValue ladderRoot; // the note the ladder names
    std::vector<NoteValue> built;
    std::vector<int> builtSource; // the source pitch of each ghost, for its interval label
    chord::Scale markScale;       // the scale the keybed marks show (at the playhead)
    int buildSteps = 0;
    bool buildChromatic = false;
    double strumAnchor = 0;
    void paintBuild(juce::Graphics&) const;
    // The chord band in the ruler: the chords over the shown range, cached by refresh().
    std::vector<chord::Event> bandChords;
    static constexpr int chordRowHeight = 16;
    int chordRowTop() const;
    // D06.3 addition (composer, 2026-11-13): the scale row above the chord band, while the project has
    // chords or scale changes.
    bool hasScaleRow() const;
    int scaleRowTop() const;
    // D78 revision (composer, 2026-11-19): the Transpose row, read-only, between the locator band and the
    // articulations, while the project has a transposition (cached by refresh()) and the composer shows it.
    static constexpr int transposeRowHeight = 16;
    bool transposed = false;
    int transposeRowExtent() const { return !timelineLock && transposed && session.chordRollView().transposeRow ? transposeRowHeight : 0; }
    std::vector<NoteEdit> visibleNotes() const;
    double displayLengthInBeats() const;
    // D37: while a preview moves notes left of the part, display them after the new boundary.
    double displayShiftInBeats() const;
    bool isSelected(const juce::ValueTree&) const;
    bool isEraseTarget(const juce::ValueTree&) const;
    // Paint and Erase act on a whole stroke: one transaction when the pointer is released.
    void beginPaint(const juce::MouseEvent&);
    void extendPaint(const juce::MouseEvent&);
    void collectErase(const juce::MouseEvent&, bool begin);
    // D92 scissors: targets are fixed at the press; the stroke collects editor-frame cut beats.
    std::vector<juce::ValueTree> cutTargetsAt(juce::Point<float>) const;
    double cutBeatAt(float x, bool alt) const;
    void beginCut(const juce::MouseEvent&);
    void extendCut(const juce::MouseEvent&);
    void paintCuts(juce::Graphics&, const std::vector<juce::ValueTree>& targets, const std::vector<double>& beats) const;
    void selectionChanged();
    void repaintAll();
    bool handleKey(const juce::KeyPress&);
    // Keybed audition (UI08): a press sounds the key under the pointer through the selected track's
    // instrument, at a velocity that falls from left to right across the keybed column. Display state
    // only: the session injects the live note and nothing enters the model or the history.
    void auditionKeyAt(juce::Point<float> keybedPoint);
    void endAudition();
    // D155: a press in the note area sounds these notes, each on its own part's track, until the gesture ends;
    // the same pitches again leave them sounding.
    void previewNotes(const std::vector<NoteEdit>&);
    void endNotePreview();
    // Pitch under a keybed point: black keys win over the white deck they lie on.
    int keybedPitchAt(juce::Point<float>) const;
    // Hover cue: the pitch row under the pointer in the note area, -1 outside it.
    void setHoverPitch(int pitch);
    int pitchAtRow(float canvasY) const;
    // D06.3: the pitch of the row nearest a canvas y (the top or bottom row beyond the grid).
    int pitchNear(float canvasY) const;
    void commitGesture();
    void report(const juce::Result&);
    // Hover ghost: only Draw/Paint outside a gesture and over empty grid; never mutates the model.
    void updateGhost(juce::Point<float> canvasPoint);
    void clearGhost();
    juce::Rectangle<float> noteBounds(const NoteValue&) const;
    // Colour of the selected part's track; notes and velocity inherit it.
    juce::Colour partTrackColour() const;
    // D46: the editor shows every shown part of the selection in one frame (ProjectSession's editor
    // frame); the active part sits this many beats after its origin.
    double activeOffsetInBeats() const;
    juce::Colour noteColour(const juce::ValueTree& note) const;
    // Velocity and controller lanes edit the active part only; transient notes belong to it.
    bool isActivePartNote(const juce::ValueTree& note) const;
    // Part-local beats snapped to the bar-anchored project grid; Alt (bypass) and Free leave them as is.
    double quantise(double beats, bool bypass = false, grid::Rounding = grid::Rounding::nearest) const;
    // Draw, Paint and the ghost start in the grid cell under the pointer; Free and Alt use 1/960 cells.
    double cellStart(double beats, bool bypass) const;
    void beginDraw(const juce::MouseEvent&);
    // Part-end resize lives in the ruler handle; the model changes only on release.
    void beginPartResize(float rulerX);
    void updatePartResize(float rulerX, bool alt);
    void commitPartResize();
    void cancelPartResize();

    // D28 controller lanes: cached view state, content components and the resize/header overlay.
    int laneStackHeight() const;
    int velocityLaneHeight = 104;
    void rebuildLanes();
    Controller* focusedController() const;
    std::vector<ProjectSession::ControllerLaneView> lanes;
    std::vector<std::unique_ptr<Controller>> laneContent;
    std::vector<juce::Rectangle<int>> laneRects;
    std::unique_ptr<LaneHeaders> laneHeaders;
    int focusedLane = -1;
    struct RegionLane;
    juce::ValueTree regionTrack;
    std::vector<ProjectSession::AutomationLane> regionLanes;
    std::vector<juce::String> regionValues; // the value text each Region header last showed
    std::vector<std::unique_ptr<RegionLane>> regionContent;
    std::vector<juce::Rectangle<int>> regionRects;
    int focusedRegion = -1;
    void focusRegionLane(int index);
    static int regionHeight(const ProjectSession::AutomationLane&);
    // Controller points travel like notes do, relative to their first point.

    std::vector<chord::Event> chordDrop; // project beats; empty outside a chord drag
    ProjectSession& session;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<ScrollingViewport> viewport;
    std::unique_ptr<HiddenNotes> hiddenNotes; // UI11: ticks on the grid's edges for notes scrolled out of view
    std::unique_ptr<ZoomScrollBars> scrollBars;
    std::unique_ptr<Keyboard> keyboard;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<Velocity> velocity;
    std::vector<juce::ValueTree> selection, marqueeBase, eraseTargets, cutTargets;
    std::vector<double> cutBeats;
    // The note whose outline and two resize handles are shown, independent from multi-selection.
    juce::ValueTree primaryNote;
    std::optional<NoteValue> ghost;
    std::vector<NoteEdit> starting, preview;
    // UI13: notes an edit only adds (a command, paste, undo of a delete) fade in over `base`; notes it
    // only removes (delete, erase) fade out over `fast`. A note placed by a drag (draw, paint) is
    // already on screen, and a change that both adds and removes is notes changing place: no fade.
    struct NoteKey
    {
        double start, duration; int pitch; juce::uint32 colour;
        auto operator<=>(const NoteKey&) const = default;
    };
    void trackNotePresence(const std::vector<NoteEdit>&);
    float arrivalOf(const NoteValue&, juce::Colour) const;
    std::vector<NoteKey> shownNotes, arrivingNotes, leavingNotes;
    juce::ValueTree shownNotesPart;
    bool noteFadesHeld = false;
    std::unique_ptr<style::motion::Tween> arrivalFade, leavingFade;
    juce::Point<float> down;
    juce::Rectangle<float> marquee;
    NoteValue anchor;
    Gesture gesture = Gesture::none;
    Tool tool = Tool::select;
    double playheadBeat = 0;
    std::optional<double> updatedBeat; // where updateAtPlayhead last read the harmony
    // Pitches whose key is lit: live input held plus committed notes under a running playhead.
    std::array<bool, 128> sounding {};
    // The key a pointer press is currently holding down, and the pitch row under the pointer.
    int auditionPitch = -1, hoverPitch = -1;
    std::vector<ProjectSession::AuditionNote> previewed; // D155: what the gesture sounds
    // Last painted grid cell, so a paint stroke adds one note per cell crossed.
    double paintCell = -1;
    int paintPitch = -1;
    // Pointer state for the ghost: where it is, whether it is inside, and whether Alt bypasses snap.
    juce::Point<float> pointerInCanvas;
    bool pointerInside = false, pointerAlt = false, pointerDraws = false; // D156: the modifier draws under Select
    // noteLength is the visible Durata seed; drawLastLength is Draw's session-local memory.
    double pixelsPerQuarter = 88, noteLength = 1;
    std::optional<double> stepCursor;
    int rowHeight = 18;
    struct Fit
    {
        double quarter = 0;
        int row = 0;
        juce::Point<int> view;
        int visibleWidth = 0, visibleHeight = 0;
        bool operator==(const Fit&) const = default;
    };
    Fit fitState() const;
    bool restoreFit(bool width);
    // UI13: a command (no pointer anchor) or a fit glides the view to the new zoom over `base`; the
    // zoom itself is set at once, so every reader of the session sees the target.
    void setZoom(double pixelsPerQuarter, int rowHeight, juce::Point<int> view, bool glide = false);
    void showZoom(double pixelsPerQuarter, int rowHeight, juce::Point<int> view);
    std::unique_ptr<style::motion::Tween> zoomGlide;
    Fit zoomFrom, zoomTo;
    int fitCommand = 0; // 1 width, 2 height
    Fit beforeFit, afterFit;
    std::optional<double> drawLastLength;
    std::optional<double> partResizePreview;
    juce::ValueTree partResizeTarget;
    double partResizeDownX = 0, partResizeOriginalLength = 0, partResizeStartInBeats = 0;
    // The left column holds the keybed and the lane headers. It is wide enough for the longest
    // controller name; the keybed keeps its own geometry, right-aligned against the grid.
    int keyWidth = 120;
    static constexpr int keybedWidth = 64, rulerBase = 30, velocityHeight = 104;
    // D44: the ruler grows by one row per timeline row that is on.
    int rulerHeight() const;
    // D45: the marker row under the timeline rows, present while the project has markers.
    static constexpr int markerRowHeight = 16;
    int markerRowTop() const;
    // D90: the locator band (Loop, Punch, Project) closes the ruler.
    int locatorTop() const;
    static constexpr int collapsedLaneHeight = 22;
    // The add affordance is the last strip of the lane stack, below the last lane.
    static constexpr int addLaneRowHeight = 20;
    bool initialScroll = true;
};
}
