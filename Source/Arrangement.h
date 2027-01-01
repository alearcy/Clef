#pragma once
#include "PianoRoll.h"
#include "Commands.h"
#include "ZoomScrollBars.h"
#include "AutomationLane.h"
#include "AutomationControls.h"
#include "AudioImportViews.h"

namespace composer
{
class AudioProcessView;
class ChordLane;
class TransposeLane;
class ChordWriter;
class Arrangement : public juce::Component
{
public:
    explicit Arrangement(ProjectSession&);
    ~Arrangement() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    // F08: trackControls false leaves the track headers to the caller, which refreshes them once right after.
    void refresh(bool trackControls = true);
    void setPlayhead(double projectBeat);
    // D143: movePlayhead draws the line, on every display frame; updateAtPlayhead refreshes what depends on the
    // position (lane headers, the takes being recorded), at the status rate. setPlayhead does both.
    void movePlayhead(double projectBeat);
    void updateAtPlayhead(double projectBeat);
    // Follow playhead: scrolls by a page when the playhead leaves the visible time range.
    void revealPlayhead(double projectBeat);
    bool isGliding() const;
    bool isBeatVisible(double projectBeat) const;
    std::function<void()> onChanged, onSeek, onOpenEditor;
    std::function<void()> onRulerLocate; // D121: the ruler moved the playhead; an open editor takes the keys back
    std::function<void(juce::String)> onError, onStatus;
    std::function<bool(const juce::KeyPress&, bool partTarget)> onCommandKey;
    std::function<juce::String(int)> commandShortcut;
    std::function<bool(int)> commandEnabled; // registry availability of a command; unset means enabled
    // D75: the selected audio parts' Stretch Mode rows (the part menu's submenu and the audio editor drawer's Mode).
    juce::PopupMenu stretchModeMenu() const;
    std::function<bool()> selectionIsGuide;   // D73: every selected audio part is a guide (ticks Guide Part)
    void showRefusal(juce::Point<int> screen, const juce::String& message); // D81, D82: a call-out at the pointer
    std::function<void(int, const juce::ValueTree&)> onTrackCommand;
    bool groupTracksForNewFolder = false;
    // D59.2: a pinned macro moved in a header.
    std::function<void()> onMacrosChanged;
    // D61: the parameter picker for a channel, anchored to a component (its A chip when null); the chosen
    // parameter's lane opens. The lane last pressed is the target of the lane commands.
    // D61.2: `region` opens (or switches) the chosen lane as a Region lane, as the roll's "+ Add lane" does.
    void showAutomationPicker(const juce::ValueTree& track, juce::Component* anchor = nullptr, bool region = false);
    // D62: a header's mode chip was pressed; the owner shows the mode menu there.
    std::function<void(const juce::ValueTree& track, juce::Component& chip)> onAutomationModeMenu;
    // D123: an audio track header's ARA chip was pressed (the slot's picker or menu, anchored to the chip).
    std::function<void(const juce::ValueTree& track, juce::Component& chip)> onAraMenu;
    // D149: the icon commands act on the selected folder, else on the selected MIDI and audio tracks. The picker hangs
    // from `anchor` (screen coordinates), or from the first target's header.
    std::vector<juce::ValueTree> selectedIconTargets() const;
    void iconCommand(int id, std::vector<juce::ValueTree> targets, std::optional<juce::Rectangle<int>> anchor = {});
    // The picker for the track pressed: every selected track when it is one of them.
    void chooseIconFor(const juce::ValueTree& track, juce::Rectangle<int> anchor);
    juce::Component* openIconPicker() const { return iconPicker.getComponent(); }
    // For checks and the owner: the mode chip in a track's header (null when hidden).
    juce::Button* automationModeChip(const juce::ValueTree& track) const;
    std::optional<std::pair<juce::ValueTree, juce::String>> focusedAutomationLane() const;
    // D66: the take lane pressed last (track, take index), the target of the take commands, and its menu.
    std::optional<std::pair<juce::ValueTree, int>> focusedTakeLane() const;
    // D76: the comp cut of an audio part pressed or pointed at last (part, project beat).
    std::optional<std::pair<juce::ValueTree, double>> focusedCompCut() const;
    void showTakeLaneMenu(juce::Point<int> screen);
    // The picker's choice: opens (or shows) the lane, as a Region lane with region, and focuses it.
    void openAutomationLane(const juce::ValueTree& track, const juce::String& key, bool region = false);
    // D61.3: the last press landed on a lane; the lanes' point selection and clipboard (Cut, Copy, Paste at the
    // playhead into the focused lane, Duplicate). The Shape menu button follows the current shape.
    bool automationKeysTarget() const;
    bool hasAutomationSelection() const;
    bool canPasteAutomation() const;
    void automationClipboard(int command);
    void updateShape();
    // D61.3 review: the project grid in the tool row (MainComponent wires both boxes, as for the editor's).
    juce::ComboBox gridBox, gridFeelBox;
    void syncGrid();
    int gridValue() const;
    void editAutomationPoint(const juce::ValueTree& track, const juce::String& key, size_t index, juce::Point<int> screen,
                             const juce::ValueTree& part = {});
    // The lane's context menu (band or header): reset, delete, read, hide, all registry commands.
    void showAutomationLaneMenu(const juce::ValueTree& track, const juce::String& key, juce::Point<int> screen);
    // The shared colour picker for a lane's curve (lines and points).
    void chooseAutomationLaneColour(const juce::ValueTree& track, const juce::String& key);
    void updateTrackControls();
    // D11 track menu; the D56 mixer opens the same one from a strip's name.
    void showTrackMenu(const juce::ValueTree&, juce::Point<int>);
    // The four editing tools; the same set and order as the piano roll, with independent state.
    // D112: Range, arrangement only, drags a range over parts and gaps.
    // D61.3: Shape edits automation lanes only; elsewhere it acts as Select.
    // D79: Glue drags through parts; each track's crossed parts become one on release (onGlue).
    enum class Tool { select, draw, paint, erase, cut, shape, glue, range };
    // D92: cut the selected parts (the selected track's parts when none) at the playhead.
    void splitAtPlayhead();
    void setTool(Tool);
    Tool currentTool() const { return tool; }
    // The pointer shows the armed tool's own glyph; Select keeps the platform arrow.
    style::Icon currentToolIcon() const;
    int trackColumnWidth() const;
    void setTrackColumnWidth(int);
    // D121: where the selected parts are drawn now (this component's coordinates, inside the visible
    // timeline); empty when none is in view. The editor opens out of them.
    juce::Rectangle<int> selectedPartsBounds() const;
    // D121: the Editor and the FX Racks bring their own tools to the row; the arrangement's hide.
    void setToolRowShown(bool);
    void setEditorLayout(int toolsHeight, int leadingWidth);
    // D121: the Editor locks the roll to the timeline. Where beat 0 is drawn (this component's x), the
    // top of the track rows under the header, the whole axis width, a zoom anchored at a local x, a view
    // showing [start, end) after `leading` pixels, and a call when the scale or the view changes.
    float localXOfBeat(double beat) const;
    int bodyTop() const;
    int rulerBottom() const;
    double axisWidth() const;
    double maxViewX() const;
    void zoomAt(double factor, int localX);
    void showBeats(double start, double end, int leading, bool glide = true,
                   double maxScale = ProjectSession::ViewZoom::maxArrangement);
    void setLeadIn(int pixels);
    void restoreView(double pixelsPerBeat, double view, bool glide = false) { setScale(pixelsPerBeat, view, glide); }
    double viewScale() const { return timelineScale(); }
    double viewX() const { return horizontalView(); }
    double localXOfBeatExact(double beat) const; // localXOfBeat, exact at any zoom
    int timeAreaX() const;                        // D143: the visible time area, right of the track column
    int timeAreaWidth() const;
    // D143: a scroll that follows the playhead; past the content the timeline grows by a page.
    void followTo(double x);
    // True while a refresh, a zoom or its glide moves the view, so the move is not a scroll by hand.
    bool isSettingView() const { return settingView; }
    void scrollViewTo(double x) { scrollHorizontally(x); }
    std::pair<double, double> visibleBeatRange() const;
    void scrollToBeat(double startBeat);
    void showBeatRange(double startBeat, double endBeat);
    std::function<void()> onTimelineViewChanged;
    // D121: the sticky header (ruler, global lanes, track band) changed height, so views placed under it move.
    std::function<void()> onHeaderChanged;
    // D121: the track column changed width, so views placed right of it follow.
    std::function<void()> onTrackColumnWidthChanged;
    void noteHeaderHeight(int height)
    {
        if (height == lastHeaderHeight) return;
        lastHeaderHeight = height;
        // After the current layout pass: the owner lays its views out again.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Arrangement>(this)]
        { if (safe != nullptr && safe->onHeaderChanged) safe->onHeaderChanged(); });
    }
    int lastHeaderHeight = -1;
    bool toolRowShown() const { return toolRow; }
    bool partKeysTarget() const;
    // D49: inline note editing. The MIDI editor owns the note selection; the inline parts read and
    // replace it through these. noteLength gives the Draw (false) or Paint (true) length.
    std::function<std::vector<juce::ValueTree>()> selectedNotes;
    std::function<void(std::vector<juce::ValueTree>)> onSelectNotes;
    std::function<double(bool paint)> noteLength;
    // A committed inline Draw note: its length becomes the next Draw proposal.
    std::function<void(double)> onDrawLength;
    // The Durata seed (shared with the editor), shown in the tool row while a track edits inline.
    std::function<void(double)> onNoteLength;
    void showNoteLength(double beats);
    // D49: neutral readouts for the status bar, and numeric velocity entry on the inline selection.
    std::function<void(juce::String)> onReadout;
    // D79: the owner glues (it asks first for a render of MIDI with audio, and shows the render).
    std::function<void(std::vector<juce::ValueTree>)> onGlue;
    bool editVelocity();
    // The last press landed in an inline part's note area: note commands act on the shared selection.
    bool noteKeysTarget() const;
    void toggleInlineEditing(bool velocityLane);
    void focusTimeline();
    void extendTrackSelection(int direction); // D11: -1 up, 1 down, over the rows shown
    void performCommand(int);
    void updateCommandHints();
    // D05 refinement: the waveform zoom, one drawing scale for every audio part (never a gain). The glyph in
    // the scroll-bar corner opens the call-out; the setter clamps, repaints and updates the glyph.
    void showWaveformZoom();
    // D72 boards 2-3: the Normalise and Strip Silence call-outs on the selected audio parts, hung from the first of
    // them in time. While Strip Silence is open the arrangement previews its pieces on every analysed part.
    void showNormalise();
    void showStripSilence();
    // D77: the gain lines (document view state) and the Part Gain call-out.
    void setShowGainLines(bool);
    void showPartGain();
    bool audioProcessOpen() const { return processBox != nullptr; }
    AudioProcessView* audioProcessView() const;
    // "Cello take 3.wav · Reversed · Stretch 125 % · Gain +4.2 dB"; empty without a badge.
    juce::String audioPartTooltip(const juce::ValueTree& part) const;
    struct StripPreview
    {
        std::vector<std::pair<juce::ValueTree, std::vector<juce::Range<double>>>> parts; // part-local seconds kept
        double thresholdDb = -50;
    };
    const std::optional<StripPreview>& stripSilencePreview() const { return stripPreview; }
    void setWaveformZoom(double factor);
    juce::Button& waveformZoomControl() { return waveformZoomButton; }
    // The open call-out's view, for checks; null when closed.
    WaveformZoomView* waveformZoomView() const;
    // D101: the track band's search (a view filter: never saved or undone) and its "+" creation menu.
    void focusTrackSearch();
    bool trackSearchFocused() const;
    juce::String trackSearchText() const;
    void setTrackSearchText(const juce::String&);
    void showAddTrackMenu();
    void showTrackPresetMenu(); // D110
    std::function<juce::PopupMenu()> trackPresetMenu;
    // D43: the meter menu, on the bar under the pointer or on the bar the playhead is in.
    void showMeterMenu(double beat, juce::Point<int> screenPosition, bool withMeter = true);
    // D44: the registry's timeline-row entries, appended to every ruler menu; chosen IDs go to onCommand.
    std::function<juce::PopupMenu()> rulerRowsMenu;
    std::function<void(int)> onCommand;
    // D87: the audio part menu's "Edit with <plugin>" rows; the id is ProjectSession::AraPlugin::id.
    std::function<void(const juce::String& plugin)> onEditWithAra;
    static constexpr int araPluginAction = 0x7a00; // + the plugin's index in ProjectSession::araPlugins()
    std::function<void(const juce::File&)> onShowInBrowser;
    static constexpr int showInBrowserAction = 0x79ff;
    // D100: a right-click on empty track-column space; the owner shows the creation menu at the point.
    std::function<void(juce::Point<int>)> onEmptySpaceMenu;
    void showMeterMenuAtPlayhead();
    juce::PopupMenu meterMenu(double beat) const;
    // D42: the tempo row's keyboard target and selection, for command context and availability.
    bool tempoKeysTarget() const;
    bool tempoHasSelection() const;
    void focusTempo();
    // D45: the marker lanes' keyboard target and selection; the list window shares the selection.
    bool markerKeysTarget() const;
    bool markerHasSelection() const;
    // D06.1: the chord lane's keyboard target, selection and clipboard.
    bool chordKeysTarget() const;
    bool chordHasSelection() const;
    bool chordCanPaste() const;
    ChordLane& chordLane() const;
    // D78: the Transpose lane under the chord lane.
    bool transposeKeysTarget() const;
    bool transposeHasSelection() const;
    TransposeLane& transposeLane() const;
    // D06.2: chords into a MIDI track. With `dialog` the Write chords to track dialog opens first
    // (the command, a drop on a track); without it the chords are written at once with the last
    // settings (a drop into the piano roll, Stamp chord), into `part` when given. Either way the
    // conflict prompt asks before notes already in the range are touched.
    void writeChords(const juce::ValueTree& track, std::vector<chord::Event> events, const juce::ValueTree& part, bool dialog);
    ChordWriter& chordWriter() const { return *chordWrites; }
    std::vector<int> selectedMarkers() const;
    void selectMarkers(std::vector<int>);
    // The shared colour picker (tracks, marker tracks, markers): OK applies once, Cancel discards.
    void chooseColour(const juce::String& what, juce::Colour initial, std::function<void(juce::Colour)> apply);
    // Read-only row model for accessibility and regression checks: channels and folder
    // headers in presentation order, including hidden rows omitted by folder collapse.
    struct RowInfo { bool isFolder = false; juce::String folder; int track = -1, depth = 0; };
    std::vector<RowInfo> rowInfo() const;
    int rowOfTrackIndex(int track) const;
    // D144: the full name of a header row whose shown name is shortened, else empty.
    juce::String headerNameTooltip(int row) const;
    int rowTop(int row) const;
    int rowHeight(int row) const;
    int rowAt(int y) const;
    // D53: the arrangement track's selected block (0 when none).
    int selectedArrangementBlock() const;
    // Lights the arrangement lane's LIST chip while the playlist panel is open.
    void setPlaylistShown(bool);
    // D94: a track preset dropped between rows (at that index, in that folder) and an instrument dropped on a channel's header.
    std::function<void(const juce::ValueTree& preset, int beforeTrackIndex, const juce::String& folder)> onTrackPresetDropped;
    std::function<void(const juce::ValueTree& track, const juce::PluginDescription&)> onInstrumentDropped;
    // D05: audio files dropped from Finder or the Browser: the first on `track` (invalid: new tracks at the
    // end), at `beat`; and the progress call-out's Cancel.
    std::function<void(const juce::Array<juce::File>&, const juce::ValueTree& track, double beat)> onAudioDropped;
    std::function<void(const juce::Array<juce::File>&, const juce::ValueTree& track, double beat)> onMidiDropped; // D119
    std::function<void()> onCancelImport;
    // D05: follows the session's pending import (parts, progress call-out); the screen area of its first part.
    void updatePendingImport();
    juce::Rectangle<int> importAnchor() const;
    // A rack template or preset: dropped on a channel (valid track) it joins its chain, else it makes a track
    // at that index and folder.
    std::function<void(const juce::ValueTree& preset, const juce::String& name, const juce::ValueTree& track, int beforeTrackIndex, const juce::String& folder)> onRackPresetDropped;
    // D48: horizontal zoom keeping the left edge, and the fits. Invoking a fit again with nothing
    // changed in between returns to the view (and track heights) from before it.
    // D91: the anchor is a viewport x (or y) that keeps its beat (or row); default the left edge.
    void zoom(double factor, std::optional<int> anchorX = {});
    // D91: every track height grows or shrinks by one step, proportions kept, one undo step.
    void zoomTracks(bool in, std::optional<int> anchorY = {});
    void fitWidth();
    void fitHeight();
    bool canFitHeight() const { return !fitHeightRows().empty(); }
    // D91: lit while pressing the fit again would return to the previous view.
    bool fitActive(int command) const;
    // A fit that has ended is no longer kept (call before saving); after opening, the scroll of
    // the kept fits returns so they are lit and toggle back.
    void forgetEndedFits();
    void restoreFitView();
private:
    friend struct ArrangementChecks;
    friend struct DisableUIChecks; // D83: the track and folder menus
    friend struct BrowserChecks;
    friend struct FitViewChecks;
    friend struct ArrangementStateChecks;
    friend struct InlineEditingChecks;
    friend struct AutomationLaneChecks;
    friend struct TakesChecks;
    friend struct ChordChecks; // D06.2: the timeline as a drop target for chords
    friend struct TranspositionChecks; // D78
    friend struct TrackKindChecks; // D100: empty-space gestures and the track menu
    friend struct AudioEditingUIChecks; // D05: drops, trims, pending import and snapshots
    friend struct StretchModeUIChecks; // D75: the Stretch Mode submenus
    friend struct PlayheadUIChecks; // D143
    friend struct AudioFadeUIChecks; // D70: fade handles, gestures, chips and snapshots
    friend struct SelectedTracksUIChecks;
    friend struct AudioTakesUIChecks; // D76: take lanes, cut crossfades and slip
    friend struct AudioQuantiseUIChecks; // D73: the audio part menu rows
    friend struct TimelineSelectionUIChecks; // D113: the ruler gesture and its snapshot
    friend struct RangeSelectionUIChecks; // D112: the range gestures and its snapshot
    friend struct StretchUIChecks; // D71: the Control-drag stretch, its preview, badge and snapshots
    friend struct SlipUIChecks; // D104: the Cmd + Option slip, its ghosts, readout and snapshots
    friend struct SampleZoomChecks; // D105: the axis window, sample drawing and sample snap
    friend struct AraUIChecks; // D87: the ARA rows of the part menu and its actions
    friend struct TrackAraUIChecks; // D123: the Follow Track ARA row
    friend struct AudioProcessUIChecks; // D72: reverse, gain badges, the call-outs, the strip preview and snapshots
    friend struct GainCurveUIChecks; // D77: the gain lines, the Part Gain call-out and snapshots
    friend struct UIPerformanceChecks; // scrolls the view to measure its paints
    friend struct LoadTestChecks; // E08: the same, at project scale
    friend struct PartSelectionChecks; // the title band and the selection tone
    friend struct TrackIconChecks; // D149
    friend struct InstrumentOutputUIChecks; // D150
    friend struct LinkedTrackUIChecks; // D151
    friend struct GlueUIChecks; // D79: the Glue stroke and snapshots
    // D05 check hooks into the timeline: part geometry, the left trim, the drop ghosts and the call-out.
    juce::Rectangle<float> partBounds(const PartInfo&) const;
    bool audioTrimBandAt(juce::Point<float>) const;
    juce::ValueTree trimmingAudioPart() const;
    double audioTrimPreview() const;
    juce::String audioTrimReadout() const;
    struct AudioDropState { bool active = false; juce::ValueTree track; size_t files = 0; double beat = 0; juce::String refusal; };
    AudioDropState audioDropState() const;
    juce::FileDragAndDropTarget& fileDropTarget();
    ImportProgressView& importProgressView() { return importProgress; }
    double timelineScale() const;
    float timelineX(double beat) const;
    // D105: the view's left edge in whole-arrangement pixels (beat b at labelWidth + b × scale), and a scroll to it.
    double horizontalView() const;
    void scrollHorizontally(double wholeArrangementX);
    bool audioThumbnailsReady() const;
    // D70 check hooks: the handle and Option-drag targets under a point, and the dragged fade's length.
    bool fadeHandleAt(juce::Point<float>) const;
    bool fadeShapeAt(juce::Point<float>) const;
    std::optional<double> fadeDragPreview() const;
    // The Option-drag shape chip's bounds, and the crossfade drawn at a part's start now (seconds; 0 for none),
    // a move drag's preview included.
    std::optional<juce::Rectangle<float>> fadeShapeChip() const;
    double crossfadeShown(const juce::ValueTree& part) const;
    // D71 check hooks: whether Control over a point would stretch (and from which edge), the band lifted by a
    // Control hover, and a started stretch's ratio, readout and the bounds it previews for a part.
    std::optional<bool> stretchEdgeAt(juce::Point<float>) const;
    bool stretchHoverShown() const;
    std::optional<double> stretchPreview() const;
    juce::String stretchReadout() const;
    juce::Rectangle<float> stretchedBounds(const PartInfo&) const;
    // D104 check hooks: whether Cmd + Option over a point would slip a part's body, the slip cursor's hover, and a
    // started slip's delta in beats and readout.
    bool slipBodyAt(juce::Point<float>) const;
    bool slipHoverShown() const;
    std::optional<double> slipPreview() const;
    juce::String slipReadout() const;
    // D61 check hooks: the timeline component and its automation geometry, read only.
    juce::Component& timelineView() const;
    int automationRow(const juce::ValueTree& track, const juce::String& key) const;
    bool addLaneRow(int row) const;
    automationLane::Frame automationFrame(int row) const;
    int automationEdgeAt(juce::Point<float>) const;
    AutomationLaneHeader* automationHeader(const juce::ValueTree& track, const juce::String& key) const;
    juce::Button* automationChip(const juce::ValueTree& track) const;
    juce::Button* inlineEditingButton(const juce::ValueTree& track) const;
    void pointAtHeader(int row); // as if the pointer were on that row's header; -1 for none
    std::set<size_t> automationSelection(const juce::ValueTree& track, const juce::String& key) const;
    // D66 check hooks: the take lane rows, the T chip, a lane header and a point on a lane, read only.
    std::vector<int> takeLaneRows() const;
    juce::Button* takesChip(const juce::ValueTree& track) const;
    juce::Button* takeLaneHeader(const juce::ValueTree& track, int take) const;
    juce::Point<float> takeLanePoint(int row, double beat) const;
    // D66 addition: a lane's bottom seam, a lane header's click (or double-click on its name) and the name field.
    juce::Point<float> takeLaneSeam(int row, double beat) const;
    void takeLaneHeaderAction(const juce::ValueTree& track, int take, bool rename) const;
    juce::TextEditor* nameField() const;
    struct Timeline;
    struct ColourDialogWindow;
    // D66: part-menu actions of the Takes submenu (the take index is added to the per-take ones).
    static constexpr int takeActionLanes = 1000, takeActionFlatten = 1001, takeActionUnlink = 1002, takeActionWhole = 1100,
                         takeActionCopy = 1200, takeActionDelete = 1300, takeActionEdit = 1400;
    // D66 addition: shows the part's take in the MIDI editor (the comp is unchanged).
    void editTake(const juce::ValueTree& part, int take);
    juce::PopupMenu partMenu(const juce::ValueTree&) const;
    void addTakesMenu(juce::PopupMenu&, const juce::ValueTree& part) const;
    void showPartMenu(const juce::ValueTree&, const juce::ValueTree& track, double start, juce::Point<int>);
    void performPartAction(int action, const juce::ValueTree&, const juce::ValueTree& track, double start);
    void apply(const juce::Result&);
    void showFrozenCallout(juce::Point<int> screen); // D81
    // Asks Split / Keep whole when notes cross a cut, then cuts in one transaction.
    void cutParts(std::vector<juce::ValueTree> parts, std::vector<double> beats);
    using Fit = ProjectSession::ArrangementFit;
    Fit fitState(bool width, const std::vector<juce::String>& tracks = {}) const;
    // Every channel track by its id, read once for a whole fit (a fit holds every fitted track's id).
    std::map<juce::String, juce::ValueTree> tracksById() const;
    std::vector<int> fitHeightRows() const;
    // UI13: a command (no pointer anchor) or a fit glides the view over `base`; the session holds the
    // target at once.
    void setScale(double pixelsPerBeat, double view, bool glide = false);
    bool settingView = false;
    std::unique_ptr<style::motion::Tween> scaleGlide;
public:
    // UI14: how long the next fit or zoom command glides; the Editor's switch makes it as long as the switch.
    int glideMs = style::motion::base;
private:
    // UI13: parts an edit only adds (paste, duplicate, new) fade in, parts it only removes fade out
    // (`base` in, `fast` out). A change that both adds and removes (a move, its undo, a split) does not.
    struct PartKey
    {
        int track; double start, length;
        auto operator<=>(const PartKey&) const = default;
    };
    void trackPartPresence();
    float partArrival(const PartInfo&) const;
    std::vector<PartKey> shownParts, arrivingParts, leavingParts;
    bool partsSeen = false;
    std::unique_ptr<style::motion::Tween> partArrivalFade, partLeavingFade;
    double glideFromScale = 0, glideFromView = 0, glideToScale = 0, glideToView = 0;
    // D105: sizes the axis window around `view` (whole-arrangement pixels) and scrolls to it.
    void layoutAxis(double view);
    bool layingAxis = false;
    bool restoreFit(int command);
    void addTrackNow();
    void addPartNow();
    juce::PopupMenu heightMenu(const juce::ValueTree&) const;
    void applyHeightCommand(int, const std::vector<juce::ValueTree>& targets);
    juce::PopupMenu trackMenu(const juce::ValueTree&) const;
    juce::PopupMenu folderMenu(const juce::String&) const;
    void showFolderMenu(const juce::String&, juce::Point<int>);
    void renameFolder(const juce::String&);
    void performFolderCommand(int);
    void togglePinTop();
    void showVisibilityMenu();
    void showSavePresetMenu();
    void renameTrack(const juce::ValueTree&);
    void renamePart(const juce::ValueTree&);
    void chooseTrackColour(const juce::ValueTree&);
    void chooseTrackColours(const std::vector<juce::ValueTree>&);
    void confirmColour(const juce::Colour&);
    void cancelColour();
    void confirmDeleteTracks(const std::vector<juce::ValueTree>&);
    // D112 (ArrangementTimelineRange.cpp): the commands that act on a range; false leaves them to the parts.
    bool performRangeCommand(int id);
    bool performTimelineCommand(int id); // D113
    void askRangeNotes(bool crosses, std::function<void(bool cutNotes)>);
    // The channels from the selected one downward, as shown: where a copied range goes.
    std::vector<juce::ValueTree> rangePasteTracks() const;
    void confirmDisconnectAndDelete(const std::vector<juce::ValueTree>&, juce::String);
    ProjectSession& session;
    std::unique_ptr<juce::DialogWindow> colourDialog;
    juce::Component::SafePointer<juce::Component> iconPicker;
    std::unique_ptr<ChordWriter> chordWrites;
    std::function<void(juce::Colour)> colourApply;
    Tool tool = Tool::select;
    style::ToolButton selectButton { style::Icon::select, "Select tool" },
        rangeButton { style::Icon::range, "Range tool" },
        drawButton { style::Icon::draw, "Draw tool" },
        paintButton { style::Icon::paint, "Paint tool" },
        eraseButton { style::Icon::erase, "Erase tool" },
        cutButton { style::Icon::scissors, "Scissors tool" },
        glueButton { style::Icon::glue, "Glue tool" },
        shapeButton { style::Icon::shape, "Shape tool" },
        fitWidthButton { style::Icon::fitWidth, "Fit arrangement width" },
        fitHeightButton { style::Icon::fitHeight, "Fit arrangement height" };
    style::ToolButton waveformZoomButton { style::Icon::trackAudio, "Waveform zoom" };
    // D77: Show Gain Lines in the tool row, lit accent while on.
    style::ToolButton gainLinesButton { style::Icon::gainLine, "Show Gain Lines" };
    juce::Component::SafePointer<juce::CallOutBox> waveformZoomBox, processBox;
    std::optional<StripPreview> stripPreview;
    void launchAudioProcess(std::unique_ptr<juce::Component>, const std::vector<std::pair<juce::ValueTree, audioAnalysis::Region>>&);
    void updateWaveformZoomButton();
    juce::ComboBox noteLengthBox;
    ShapeMenuButton shapeMenu;
    juce::Label snapLabel { {}, "Snap" };
    // D112: what Tab looks for, beside the snap grid.
    juce::Label tabTargetLabel { {}, "Tab to" };
    juce::ComboBox tabTargetBox;
    void updateFitButtons();
    struct ScrollingViewport : juce::Viewport
    {
        std::function<void()> onScroll;
        std::function<bool(const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScroll) onScroll(); }
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        { if (!onWheel || !onWheel(e, wheel)) juce::Viewport::mouseWheelMove(e, wheel); }
    };
    ScrollingViewport viewport;
    std::unique_ptr<Timeline> timeline;
    void layoutTools();
    void layoutTrackColumn();
    int editorToolsHeight = 36, editorLeadingWidth = 0;
    bool toolRow = true;
    // D05: the import call-out, above the timeline (and its ghost rows), hung from the first pending part.
    ImportProgressView importProgress;
    // Declared after the timeline: it listens to it, so it goes first.
    ZoomScrollBars scrollBars { *this, viewport, "arrangement" };
    std::vector<PartInfo> displayed;
    juce::Rectangle<int> recordingArea; // the recording preview's last painted area in the timeline
    style::ScopedDialog deleteConfirmation, folderConfirmation, cutConfirmation;
    bool awaitingTrackDeletion = false, awaitingFolderDecision = false;
    void confirmFolderDecision(const juce::String&, const juce::String& title, const juce::String& message,
                               const juce::String& action, std::function<void(const juce::String&)> apply);
};
}
