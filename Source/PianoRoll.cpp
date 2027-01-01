#include "PianoRoll.h"
#include "AppClipboard.h"
#include "ChordLane.h"
#include "VelocityEntry.h"
#include "Playhead.h"
#include "TimelineRows.h"
#include "LocatorBand.h"
#include "MarkerLanes.h"
#include "AutomationLane.h"
#include "AutomationMenu.h"
#include "Commands.h"
#include "PianoRollViews.h"
#include "PianoRollDynamics.h"
#include "PianoRollScore.h"

namespace composer
{
PianoRoll::PianoRoll(ProjectSession& s) : session(s)
{
    // paint() fills the whole area: the arrangement timeline under the Editor is not painted again.
    setOpaque(true);
    rowPitches = chord::foldedPitches(chord::Fold::off, {}, {});
    for (size_t i = 0; i < rowPitches.size(); ++i) pitchRows[(size_t) rowPitches[i]] = static_cast<int>(i);
    canvas = std::make_unique<Canvas>(*this);
    viewport = std::make_unique<ScrollingViewport>(*this);
    hiddenNotes = std::make_unique<HiddenNotes>(*this);
    keyboard = std::make_unique<Keyboard>(*this);
    ruler = std::make_unique<Ruler>(*this);
    velocity = std::make_unique<Velocity>(*this);
    partColumn = std::make_unique<PartColumn>(*this);
    articulations = std::make_unique<Articulations>(*this);
    scoreLane = std::make_unique<ScoreLane>(*this);
    addChildComponent(*scoreLane);
    dynamicsLane = std::make_unique<DynamicsLane>(*this);
    addChildComponent(*dynamicsLane);
    viewport->setViewedComponent(canvas.get(), false);
    foldButton.setTitle("Fold the pitch rows");
    foldButton.onClick = [this] { if (onFoldMenu) onFoldMenu(foldButton); };
    addAndMakeVisible(foldButton);
    scrollBars = std::make_unique<ZoomScrollBars>(*this, *viewport, "piano roll");
    scrollBars->onZoom = [this](bool vertical, double steps, std::optional<juce::Point<int>> anchor)
    {
        if (vertical) zoomRows(steps > 0, anchor ? std::optional<int>(anchor->y) : std::nullopt);
        else zoom(std::pow(1.25, steps), anchor ? std::optional<int>(anchor->x) : std::nullopt);
    };
    for (auto* component : std::vector<juce::Component*> { viewport.get(), hiddenNotes.get(), keyboard.get(), ruler.get(), velocity.get() })
        addAndMakeVisible(component);
    addChildComponent(*partColumn);
    addAndMakeVisible(*articulations);
    notePreviewButton.setTitle("Note preview");
    notePreviewButton.onClick = [this] { if (onNotePreview) onNotePreview(); };
    addAndMakeVisible(notePreviewButton); // over the articulation header's key column
    refresh();
}
PianoRoll::~PianoRoll()
{
    endNotePreview();
    scrollBars.reset();
    viewport->setViewedComponent(nullptr, false);
}

void PianoRoll::paint(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    if (!articulationsShown()) // D155: the row keeps the note preview switch
    {
        g.setColour(palette::surface);
        g.fillRect(columnLeft(), rulerHeight() + transposeRowExtent(), getWidth() - columnLeft(), articulationHeight());
    }
    g.setColour(palette::secondary);
    g.setFont(11.0f);
    g.setOrigin(columnLeft(), 0);
    if (timelineLock) return; // D121: the arrangement's ruler carries the rows
    // D43: the label reports the meter in force where the playhead is, not a fixed 4/4.
    const auto meter = session.timeSignatureAt(session.editorOriginInBeats() + std::max(0.0, playheadBeat));
    for (const auto& row : timelineRows::layout(session.rulerRows(), rulerBase))
        if (row.format == timecode::Format::bars)
            g.drawText(juce::String(meter.numerator) + "/" + juce::String(meter.denominator),
                       0, row.top, keyWidth - 8, row.height, juce::Justification::centredRight);
    timelineRows::paintCaptions(g, session, rulerBase, { 0, 0, keyWidth, rulerHeight() });
    if (scaleRowTop() > markerRowTop())
        g.drawText("Markers", 8, markerRowTop(), keyWidth - 14, markerRowHeight, juce::Justification::centredRight);
    if (hasScaleRow())
        g.drawText("Scale", 8, scaleRowTop(), keyWidth - 14, chordRowHeight, juce::Justification::centredRight);
    if (locatorTop() > chordRowTop())
        g.drawText("Chords", 8, chordRowTop(), keyWidth - 14, chordRowHeight, juce::Justification::centredRight);
    locatorBand::paintCaptions(g, { 0, locatorTop(), keyWidth, locator::bandHeight });
    if (transposeRowExtent() > 0)
        g.drawText("Transpose", 8, rulerHeight(), keyWidth - 14, transposeRowHeight, juce::Justification::centredRight);
    // The velocity and controller headers are painted by LaneHeaders so they share one column.
}

void PianoRoll::setPlayhead(double projectBeat)
{
    movePlayhead(projectBeat);
    updateAtPlayhead(projectBeat);
}
void PianoRoll::updateAtPlayhead(double projectBeat)
{
    const auto beat = projectBeat - session.editorOriginInBeats();
    // Keybed feedback: live-held input, a key the pointer is holding down, plus committed notes under
    // a running playhead.
    auto next = session.liveSoundingPitches();
    {
        const auto auditioned = session.auditionedPitches();
        for (size_t pitch = 0; pitch < next.size(); ++pitch)
            next[pitch] = next[pitch] || auditioned[pitch];
    }
    // The pressed key is the editor's own pointer state, so it stays lit even when the track has
    // nothing to play it through: the light answers the finger, not the instrument.
    if (auditionPitch >= 0) next[(size_t) auditionPitch] = true;
    if (session.isPlaying() || session.isRecording())
        for (const auto& note : session.notes())
            if (note.value.pitch >= 0 && note.value.pitch < 128
                && beat >= note.value.start && beat < note.value.start + note.value.duration)
                next[(size_t) note.value.pitch] = true;
    if (next != sounding)
    {
        sounding = next;
        if (keyboard) keyboard->repaint();
    }
    if (session.isRecording())
    {
        // The take's preview notes only widen the canvas and draw in the note and velocity areas.
        if (std::max(viewport->getMaximumVisibleWidth() + (timelineLock ? lockedViewX : 0),
                     juce::roundToInt(displayLengthInBeats() * pixelsPerQuarter)) != canvas->getWidth()) resized();
        canvas->repaint();
        if (velocity) velocity->repaint();
    }
    // D61.2: a Region header shows the value at the playhead; repaint only when one of those texts changes.
    bool regionChanged = regionValues.size() != regionLanes.size();
    regionValues.resize(regionLanes.size());
    for (size_t i = 0; i < regionLanes.size(); ++i)
        if (auto text = session.automationValueText(regionTrack, regionLanes[i].key, session.automationCurrentValue(regionTrack, regionLanes[i].key)); text != regionValues[i])
        {
            regionValues[i] = std::move(text);
            regionChanged = true;
        }
    if (regionChanged && laneHeaders) laneHeaders->repaint();
    // D06.3: the keybed's scale marks follow the scale at the playhead.
    if (const auto scale = session.scaleAt(projectBeat); scale != markScale) { markScale = scale; if (keyboard) keyboard->repaint(); }
    if (scoreShown()) scoreLane->setSounding(beat);
    if (std::exchange(updatedBeat, beat) != beat && onHarmonyChanged) onHarmonyChanged();
}
void PianoRoll::movePlayhead(double projectBeat)
{
    const auto beat = projectBeat - session.editorOriginInBeats();
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    {
        const auto left = leftWidth();
        const auto x = left + (position + displayShiftInBeats()) * pixelsPerQuarter - viewport->getViewPositionX();
        if (x >= left - 4 && x <= left + viewport->getMaximumVisibleWidth() + 4)
            repaint(juce::Rectangle<float>(static_cast<float>(x - 5), 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer());
    };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
}
void PianoRoll::revealPlayhead(double projectBeat)
{
    const int x = juce::roundToInt((projectBeat - session.editorOriginInBeats() + displayShiftInBeats()) * pixelsPerQuarter);
    const int viewX = viewport->getViewPositionX();
    if (x >= viewX && x < viewX + viewport->getMaximumVisibleWidth() - 8) return;
    if (timelineLock && onTimelineScrollTo) { onTimelineScrollTo(std::max(0, x - 24)); return; }
    viewport->setViewPosition(std::max(0, x - 24), viewport->getViewPositionY());
}
int PianoRoll::pitchAtRow(float canvasY) const
{
    if (!std::isfinite(canvasY) || canvasY < 0.0f || canvasY >= (float) (rowCount() * rowHeight)) return -1;
    return rowPitches[(size_t) juce::jlimit(0, rowCount() - 1, (int) std::floor(canvasY / (float) rowHeight))];
}
void PianoRoll::rebuildRows()
{
    const auto& view = session.chordRollView();
    std::vector<chord::Scale> scales;
    std::vector<int> used;
    if (view.fold != chord::Fold::off)
    {
        // Scale folds keep the tones of every scale in force over the open parts' range.
        const auto from = session.editorOriginInBeats(), to = from + session.editorLengthInBeats();
        scales.push_back(session.scaleAt(from));
        for (const auto& change : session.scaleChanges())
            if (change.start > from + chord::epsilon && change.start < to - chord::epsilon) scales.push_back(change.scale);
        for (const auto& note : session.notes()) used.push_back(note.value.pitch);
    }
    auto next = chord::foldedPitches(view.fold, scales, used);
    if (next == rowPitches) return;
    // The pitch at the top of the view stays there when rows open or close.
    const auto topPitch = rowPitches.empty() || !viewport ? -1 : pitchNear((float) viewport->getViewPositionY());
    rowPitches = std::move(next);
    pitchRows.fill(-1);
    for (size_t i = 0; i < rowPitches.size(); ++i) pitchRows[(size_t) rowPitches[i]] = static_cast<int>(i);
    if (topPitch >= 0 && viewport && canvas)
    {
        canvas->setSize(canvas->getWidth(), std::max(1, rowCount()) * rowHeight);
        viewport->setViewPosition(viewport->getViewPositionX(), rowOf(topPitch) * rowHeight);
    }
}
// A pitch folded away takes the row of the nearest shown pitch below it (else above), so a note moved
// onto it during a drag stays in view until the rows are rebuilt.
int PianoRoll::rowOf(int pitch) const
{
    pitch = juce::jlimit(0, 127, pitch);
    if (rowPitches.empty()) return 127 - pitch;
    for (int p = pitch; p >= 0; --p) if (pitchRows[(size_t) p] >= 0) return pitchRows[(size_t) p];
    for (int p = pitch + 1; p < 128; ++p) if (pitchRows[(size_t) p] >= 0) return pitchRows[(size_t) p];
    return 0;
}
int PianoRoll::pitchRowsAbove(int pitch, int rows) const
{
    if (rows == 0 || rowPitches.empty()) return juce::jlimit(0, 127, pitch + rows);
    return rowPitches[(size_t) juce::jlimit(0, rowCount() - 1, rowOf(pitch) - rows)];
}
void PianoRoll::setFold(chord::Fold fold)
{
    auto view = session.chordRollView();
    syncFoldButton();
    if (view.fold == fold) return;
    view.fold = fold;
    session.setChordRollView(view);
    rebuildRows();
    syncFoldButton();
    resized();
    repaintAll();
}
void PianoRoll::toggleTransposeRow()
{
    auto view = session.chordRollView();
    view.transposeRow = !view.transposeRow;
    session.setChordRollView(view);
    resized();
    repaintAll();
}
void PianoRoll::toggleScaleRows()
{
    auto view = session.chordRollView();
    view.scaleRows = !view.scaleRows;
    session.setChordRollView(view);
    repaintAll();
}
int PianoRoll::pitchNear(float canvasY) const
{
    if (rowPitches.empty() || !std::isfinite(canvasY)) return 60;
    return rowPitches[(size_t) juce::jlimit(0, rowCount() - 1, (int) std::floor(canvasY / (float) rowHeight))];
}
void PianoRoll::setHoverPitch(int pitch)
{
    const auto next = juce::jlimit(-1, 127, pitch);
    if (next == hoverPitch) return;
    hoverPitch = next;
    if (keyboard) keyboard->repaint();
}
int PianoRoll::keybedPitchAt(juce::Point<float> point) const
{
    if (keyboard == nullptr || viewport == nullptr) return -1;
    const auto width = keyboard->getWidth();
    if (width <= 0 || !std::isfinite(point.x) || !std::isfinite(point.y)) return -1;
    // The keybed paints these keys, so the pointer is resolved against the same geometry: the whole
    // column, scrolled by the note area's own offset.
    const juce::Rectangle<int> area(0, -viewport->getViewPositionY(), width, rowCount() * rowHeight);
    if (!area.toFloat().contains(point)) return -1;
    const auto row = pitchAtRow(point.y - (float) area.getY());
    if (row < 0) return -1;
    if (rowCount() != 128) return row; // D06.3: a folded keybed has one key per row
    // Black keys are painted over the deck, so they are hit first; the white key below only answers
    // where the black key does not reach.
    for (int pitch = juce::jmax(0, row - 2); pitch <= juce::jmin(127, row + 2); ++pitch)
    {
        if (!style::isBlackKey(pitch)) continue;
        if (const auto key = style::keybedKeyBounds(area, pitch, 0, 127, rowHeight); key && key->contains(point))
            return pitch;
    }
    for (int pitch = juce::jmax(0, row - 2); pitch <= juce::jmin(127, row + 2); ++pitch)
    {
        if (style::isBlackKey(pitch)) continue;
        if (const auto key = style::keybedKeyBounds(area, pitch, 0, 127, rowHeight); key && key->contains(point))
            return pitch;
    }
    return -1;
}
void PianoRoll::auditionKeyAt(juce::Point<float> keybedPoint)
{
    const auto pitch = keybedPitchAt(keybedPoint);
    if (pitch == auditionPitch) return;
    endAudition();
    if (pitch < 0) return;
    // The key lights from the press itself, so the composer sees the key even when the track has
    // nothing to play it through; the reason is reported in the status bar instead.
    auditionPitch = pitch;
    sounding[(size_t) pitch] = true;
    if (keyboard) keyboard->repaint();
    const auto velocity = keybedVelocity(keybedPoint.x, keyboard != nullptr ? keyboard->getWidth() : 1);
    if (const auto result = session.auditionKeyDown(pitch, velocity); result.failed())
        if (onStatus) onStatus(result.getErrorMessage());
}
int PianoRoll::keybedVelocity(float x, int width)
{
    if (width <= 1 || !std::isfinite(x)) return 127;
    const auto clamped = juce::jlimit(0.0f, (float) (width - 1), x);
    return juce::jlimit(1, 127, juce::roundToInt(juce::jmap(clamped, 0.0f, (float) (width - 1), 127.0f, 1.0f)));
}
void PianoRoll::endAudition()
{
    if (auditionPitch < 0) return;
    const auto pitch = auditionPitch;
    auditionPitch = -1;
    sounding[(size_t) pitch] = false;
    session.auditionKeyUp(pitch);
    if (keyboard) keyboard->repaint();
}
void PianoRoll::previewNotes(const std::vector<NoteEdit>& notes)
{
    std::vector<ProjectSession::AuditionNote> next;
    next.reserve(notes.size());
    for (const auto& note : notes) // a note being drawn has no identity yet: it goes into the active part
        next.push_back({ (note.identity.isValid() ? session.partOfNote(note.identity) : session.selectedPart()).getParent(),
                         note.value.pitch, note.value.velocity });
    if (std::equal(next.begin(), next.end(), previewed.begin(), previewed.end(),
                   [](const auto& a, const auto& b) { return a.pitch == b.pitch && a.track == b.track; })) return;
    previewed = std::move(next);
    session.auditionNotes(previewed);
    updateAtPlayhead(playheadBeat + session.editorOriginInBeats());
}
void PianoRoll::endNotePreview()
{
    if (previewed.empty()) return;
    previewed.clear();
    session.auditionKeyUpAll();
}
bool PianoRoll::isInterestedInDragSource(const SourceDetails& details)
{
    return session.selectedPart().isValid() && !ChordLane::draggedChords(details.description).empty();
}
void PianoRoll::itemDragMove(const SourceDetails& details)
{
    const auto at = details.localPosition.toFloat();
    chordDrop.clear();
    if (at.x >= static_cast<float>(leftWidth()) && session.selectedPart().isValid())
    {
        // The pointer's beat in the editor frame, snapped like a drawn note, then in project beats.
        const double local = (at.x - leftWidth() + viewport->getViewPositionX()) / pixelsPerQuarter - displayShiftInBeats();
        // The chord keeps where it was grabbed, so dragged straight down it lands on its own beat.
        const double grabbed = local - ChordLane::dragGrabOffset(details.description);
        const double beat = session.editorOriginInBeats() + quantise(grabbed, juce::ModifierKeys::currentModifiers.isAltDown());
        chordDrop = ChordLane::movedTo(session, ChordLane::draggedChords(details.description), beat);
    }
    repaint();
}
void PianoRoll::itemDragExit(const SourceDetails&)
{
    chordDrop.clear();
    repaint();
}
void PianoRoll::itemDropped(const SourceDetails& details)
{
    itemDragMove(details);
    auto dropped = std::exchange(chordDrop, {});
    repaint();
    if (!dropped.empty() && onChordsDropped) onChordsDropped(std::move(dropped));
}

void PianoRoll::paintOverChildren(juce::Graphics& g)
{
    // Use the existing resize gutters without changing the note or controller hit areas.
    g.setColour(style::colours::background);
    for (auto rect : laneRects)
        g.fillRect(rect.withY(rect.getY() - style::roll::laneGutterHeight).withHeight(style::roll::laneGutterHeight));
    if (!chordDrop.empty())
    {
        // The ghost of a chord drag: the notes the drop would write, over the grid only.
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(leftWidth(), noteTop(), viewport->getMaximumVisibleWidth(), viewport->getMaximumVisibleHeight());
        const auto origin = session.editorOriginInBeats();
        const auto colour = partTrackColour();
        for (const auto& note : chord::render(chordDrop, session.chordWriteSettings()))
            style::paintNote(g, noteBounds({ note.start - origin, note.length, note.pitch, note.velocity })
                                    .translated(static_cast<float>(leftWidth() - viewport->getViewPositionX()),
                                                static_cast<float>(noteTop() - viewport->getViewPositionY())),
                             colour, style::NoteState::ghost);
    }
    const auto shiftedPlayhead = playheadBeat + displayShiftInBeats();
    if (shiftedPlayhead < 0 || (!timelineLock && playheadBeat > displayLengthInBeats())) return;
    g.reduceClipRegion(ruler->getX(), 0, ruler->getWidth(), getHeight());
    g.excludeClipRegion(scrollBars->horizontalStrip());
    if (scoreShown()) g.excludeClipRegion(scoreLane->toolbarBounds().translated(scoreLane->getX(), scoreLane->getY()));
    const auto x = static_cast<float>(leftWidth() + shiftedPlayhead * pixelsPerQuarter - viewport->getViewPositionX());
    // D103: while step input is on, a translucent accent band one step wide follows the cursor.
    if (stepCursor)
    {
        g.setColour(palette::accent.withAlpha(0.12f));
        g.fillRect(x, static_cast<float>(noteTop()), static_cast<float>(*stepCursor * pixelsPerQuarter),
                   static_cast<float>(getHeight() - noteTop()));
    }
    drawPlayhead(g, x, 0, static_cast<float>(getHeight()), palette::accent);
}

int PianoRoll::markerRowTop() const { return timecode::rulerHeight(session.rulerRows(), rulerBase); }
int PianoRoll::scaleRowTop() const { return markerRowTop() + (session.markers().empty() ? 0 : markerRowHeight); }
bool PianoRoll::hasScaleRow() const { return !bandChords.empty() || !session.scaleChanges().empty(); }
int PianoRoll::chordRowTop() const { return scaleRowTop() + (hasScaleRow() ? chordRowHeight : 0); }
// D06.3: the chord band sits under the marker row while the project has chords.
int PianoRoll::locatorTop() const { return chordRowTop() + (bandChords.empty() ? 0 : chordRowHeight); }
int PianoRoll::rulerHeight() const { return timelineLock ? 0 : locatorTop() + locator::bandHeight; }

void PianoRoll::resized()
{
    keyWidth = articulationsShown() ? std::clamp(articulations->captionWidth, 120, std::max(120, (getWidth() - columnLeft()) / 2)) : 120;
    if (timelineLock)
    {
        // Absolute beat b sits at leftWidth() + (b - origin + shift) × ppq - viewX; the pad and the view
        // together put it where the arrangement's ruler draws it.
        pixelsPerQuarter = timelineLock->pixelsPerBeat;
        const auto d = timelineLock->xOfZero + (session.editorOriginInBeats() - displayShiftInBeats()) * pixelsPerQuarter
                     - (columnLeft() + keyWidth);
        gridPad = std::max(0, juce::roundToInt(d));
        lockedViewX = std::max(0, juce::roundToInt(-d));
    }
    ruler->setVisible(!timelineLock);
    const auto stack = laneStackHeight();
    const auto contentHeight = std::max(1, getHeight() - noteTop() - stack);
    const auto column = columnLeft(), left = leftWidth();
    partColumn->setVisible(partColumnWidth() > 0);
    partColumn->setBounds(leftInset, 0, partColumnWidth(), getHeight());
    scrollBars->layout({ left, noteTop(), getWidth() - left, contentHeight });
    hiddenNotes->setBounds(viewport->getBounds());
    keyboard->setBounds(column, noteTop(), keyWidth, viewport->getMaximumVisibleHeight());
    // D78: the ruler also paints the Transpose row under its locator band.
    ruler->setBounds(left, 0, viewport->getMaximumVisibleWidth(), rulerHeight() + transposeRowExtent());
    // D06.3 follow-up: Fold sits by the keys, in the column beside the ruler's bars row.
    if (!timelineLock) foldButton.setBounds(column + 4, 3, std::min(86, keyWidth - 40), rulerBase - 8); // D121: locked, the host's tool row holds it
    articulations->setBounds(column, rulerHeight() + transposeRowExtent(), keyWidth + viewport->getMaximumVisibleWidth(), articulationHeight());
    notePreviewButton.setBounds(column + 1, articulations->getY(), // its glyph lines up with the lane captions
                                Articulations::headerHeight, Articulations::headerHeight);
    const auto laneWidth = viewport->getMaximumVisibleWidth();
    laneRects.assign(lanes.size(), {});
    int cursor = getHeight() - stack;
    velocity->setBounds(left, cursor, laneWidth, velocityLaneHeight);
    cursor += velocityLaneHeight;
    for (int i = 0; i < static_cast<int>(laneContent.size()); ++i)
    {
        const auto& lane = lanes[(size_t) i];
        const auto height = lane.collapsed ? collapsedLaneHeight : lane.height;
        const auto gutter = style::roll::laneGutterHeight;
        cursor += gutter;
        laneContent[(size_t) i]->setBounds(left, cursor, laneWidth, height);
        laneRects[(size_t) i] = { column, cursor, keyWidth + laneWidth, height };
        cursor += height;
    }
    regionRects.assign(regionContent.size(), {});
    for (size_t i = 0; i < regionContent.size(); ++i)
    {
        const auto height = regionHeight(regionLanes[i]);
        cursor += style::roll::laneGutterHeight;
        regionContent[i]->setBounds(left, cursor, laneWidth, height);
        regionRects[i] = { column, cursor, keyWidth + laneWidth, height };
        cursor += height;
    }
    if (laneHeaders) laneHeaders->setBounds(column, getHeight() - stack, keyWidth, stack);
    dynamicsLane->setVisible(dynamicsShown());
    if (dynamicsShown())
    {
        cursor += style::roll::laneGutterHeight;
        dynamicsLane->setBounds(column, cursor, keyWidth + laneWidth, dynamicsHeight());
        dynamicsLane->toFront(false); // it keeps its own header over the shared column
        cursor += dynamicsHeight();
    }
    scoreLane->setVisible(scoreShown());
    if (scoreShown())
    {
        cursor += style::roll::laneGutterHeight;
        scoreLane->setBounds(column, cursor, keyWidth + laneWidth, scoreHeight());
        scoreLane->toFront(false); // it keeps its own header over the shared column
        scoreLane->resized(); // the toolbar follows keyWidth, which can change under the same bounds
    }
    canvas->setSize(std::max(viewport->getMaximumVisibleWidth() + (timelineLock ? lockedViewX : 0),
                             juce::roundToInt(displayLengthInBeats() * pixelsPerQuarter)), std::max(1, rowCount()) * rowHeight);
    if (timelineLock) viewport->setViewPosition(lockedViewX, viewport->getViewPositionY());
    if (initialScroll && viewport->getHeight() > 0)
    {
        viewport->setViewPosition(0, rowOf(72) * rowHeight);
        initialScroll = false;
    }
}

juce::Rectangle<float> PianoRoll::noteBounds(const NoteValue& v) const
{
    const auto shift = displayShiftInBeats();
    return { static_cast<float>((v.start + shift) * pixelsPerQuarter), static_cast<float>(rowOf(v.pitch) * rowHeight),
             static_cast<float>(std::max(5.0, v.duration * pixelsPerQuarter)), static_cast<float>(rowHeight) };
}
juce::Colour PianoRoll::noteColour(const juce::ValueTree& note) const
{
    // D46: a note keeps its own track's colour; notes of the other open parts are dimmed.
    const auto part = note.isValid() ? session.partOfNote(note) : juce::ValueTree();
    if (!part.isValid() || part == session.selectedPart()) return partTrackColour();
    return session.trackColour(part.getParent()).withMultipliedAlpha(0.7f);
}
juce::Colour PianoRoll::partTrackColour() const
{
    // The part's own track (its parent tree), not a scan of every part: this is asked per painted note.
    const auto track = session.selectedPart().getParent();
    return track.isValid() ? session.trackColour(track) : defaultTrackColour;
}
bool PianoRoll::isActivePartNote(const juce::ValueTree& note) const
{
    return !note.isValid() || session.partOfNote(note) == session.selectedPart();
}
bool PianoRoll::isSelected(const juce::ValueTree& id) const { return std::find(selection.begin(), selection.end(), id) != selection.end(); }
std::vector<NoteEdit> PianoRoll::selectedNotes() const
{
    if (!preview.empty()) return preview;
    auto notes = session.notes();
    std::erase_if(notes, [&](const auto& note) { return !isSelected(note.identity); });
    return notes;
}
void PianoRoll::editVelocity()
{
    const auto selected = selectedNotes();
    const auto it = std::find_if(selected.begin(), selected.end(), [this](const auto& n) { return n.identity == primaryNote; });
    if (!selected.empty() && velocity) velocity->edit(it != selected.end() ? *it : selected.front());
}
void PianoRoll::setSelectedNotes(std::vector<juce::ValueTree> notes)
{
    cancelGesture();
    selection = std::move(notes);
    selectionChanged();
}
std::vector<NoteEdit> PianoRoll::visibleNotes() const
{
    auto result = session.notes();
    // D06.3 follow-up: while a stroke shapes chords, the chords (roots included) draw as the build.
    const bool shaped = !built.empty() && (gesture == Gesture::draw || gesture == Gesture::paint);
    for (const auto& note : preview)
    {
        if (shaped) break;
        // A Paint stroke has many transient notes with no identity. Merging them by identity would
        // collapse the stroke to its last note; only a resize/move preview replaces a real note.
        // D156: a copy draws beside its original.
        if (note.identity.isValid() && gesture != Gesture::copy)
        {
            auto it = std::find_if(result.begin(), result.end(), [&](const auto& existing)
            { return existing.identity == note.identity; });
            if (it != result.end()) { *it = note; continue; }
        }
        result.push_back(note);
    }
    if (const auto recording = session.recordingPreview())
        for (const auto& part : session.parts())
            if (part.identity == session.selectedPart() && part.track == recording->part.track)
                for (auto note : recording->notes)
                {
                    note.value.start += recording->part.start - session.editorOriginInBeats();
                    if (note.value.start + note.value.duration <= 0) continue;
                    if (note.value.start < 0) { note.value.duration += note.value.start; note.value.start = 0; }
                    result.push_back(note);
                }
    return result;
}
double PianoRoll::displayShiftInBeats() const
{
    // D121: locked to the arrangement's ruler, canvas beat 0 is project beat 0 so scrolling left of
    // the first part keeps the viewport and scrollbar anchored to the keybed instead of padding right.
    if (timelineLock) return session.editorOriginInBeats();
    if (preview.empty()) return 0;
    double minimum = 0;
    for (const auto& note : visibleNotes()) minimum = std::min(minimum, note.value.start);
    return minimum < 0 ? -minimum : 0;
}
double PianoRoll::displayLengthInBeats() const
{
    auto length = session.editorLengthInBeats();
    if (partResizePreview) length = std::max(length, activeOffsetInBeats() + *partResizePreview);
    if (!preview.empty() || session.isRecording())
        for (const auto& note : visibleNotes()) length = std::max(length, note.value.start + note.value.duration);
    return length + displayShiftInBeats();
}
void PianoRoll::repaintAll()
{
    repaint();
    if (canvas) canvas->repaint();
    if (hiddenNotes) hiddenNotes->repaint();
    if (keyboard) keyboard->repaint();
    if (ruler) ruler->repaint();
    if (articulations) articulations->repaint();
    if (velocity) velocity->repaint();
    for (auto& lane : laneContent) lane->repaint();
    for (auto& lane : regionContent) lane->repaint();
    if (laneHeaders) laneHeaders->repaint();
    if (dynamicsLane) dynamicsLane->repaint();
    if (scoreLane) scoreLane->repaint();
}
void PianoRoll::selectionChanged()
{
    // A selection always has one primary note for the two resize handles, even after marquee or
    // Cmd+A; removing that note hands the handles to another selected note instead of vanishing.
    if (selection.empty()) primaryNote = {};
    else if (!isSelected(primaryNote)) primaryNote = selection.back();
    canvas->setTitle("Piano roll: " + juce::String(static_cast<int>(selection.size())) + " selected notes");
    repaintAll();
    if (onSelectionChanged) onSelectionChanged();
    if (onHarmonyChanged) onHarmonyChanged();
}
PianoRoll::Controller* PianoRoll::focusedController() const
{
    if (focusedLane < 0 || focusedLane >= static_cast<int>(laneContent.size())) return nullptr;
    return laneContent[(size_t) focusedLane].get();
}
bool PianoRoll::hasControllerSelection() const
{
    const auto* lane = focusedController();
    return lane != nullptr && ! lane->selectedBeats.empty();
}
bool PianoRoll::canPasteControllerPoints() const
{
    const auto& controllerClip = session.engineHost().clipboard->controllerPoints;
    return controllerClip.has_value() && ! controllerClip->points.empty();
}
void PianoRoll::selectAllControllerPoints()
{
    if (auto* lane = focusedController())
    {
        lane->selectedBeats.clear();
        for (const auto& point : lane->committed) lane->selectedBeats.push_back(point.beat);
        lane->repaint();
    }
}
void PianoRoll::deleteControllerSelection()
{
    auto* lane = focusedController();
    if (lane == nullptr || lane->selectedBeats.empty()) return;
    std::vector<controller::Point> kept;
    for (const auto& point : lane->committed)
        if (! lane->isSelected(point.beat)) kept.push_back(point);
    const auto result = session.setControllerPoints(session.selectedPart(), lane->lane.type, kept,
                                                   "Delete controller points");
    lane->selectedBeats.clear();
    refresh();
    report(result);
}
void PianoRoll::copyControllerSelection()
{
    auto* lane = focusedController();
    if (lane == nullptr || lane->selectedBeats.empty()) return;
    std::vector<controller::Point> points;
    for (const auto& point : lane->committed)
        if (lane->isSelected(point.beat)) points.push_back(point);
    if (points.empty()) return;
    const auto first = points.front().beat;
    for (auto& point : points) point.beat -= first;
    session.engineHost().clipboard->controllerPoints = AppClipboard::ControllerPoints { lane->lane.type, points };
    if (onStatus) onStatus(juce::String(points.size()) + " controller points copied");
}
void PianoRoll::pasteControllerPoints()
{
    const auto controllerClip = session.engineHost().clipboard->controllerPoints;
    if (! controllerClip.has_value() || controllerClip->points.empty()) return;
    auto part = session.selectedPart();
    if (! part.isValid()) return;
    const auto type = controllerClip->type;
    // Paste into the lane of that controller; open it when the part has none yet.
    bool hasLane = false;
    for (const auto& lane : session.controllerLanes(part)) if (lane.type == type) hasLane = true;
    if (! hasLane) session.addControllerLane(part, type);
    refresh();
    for (int i = 0; i < static_cast<int>(lanes.size()); ++i) if (lanes[(size_t) i].type == type) focusControllerLane(i);
    auto* lane = focusedController();
    if (lane == nullptr) return;
    // The copied block lands with its first point on the playhead, inside the part.
    const auto playhead = std::max(0.0, session.positionInBeats() - session.selectedPartStartInBeats());
    const auto limit = std::max(0.0, session.lengthInBeats() - 1.0e-6);
    std::vector<controller::Point> stroke;
    for (auto point : controllerClip->points)
    {
        point.beat = juce::jlimit(0.0, limit, playhead + point.beat);
        stroke.push_back(point);
    }
    // Paste replaces the automation it covers; points outside the pasted span stay as they are.
    double firstBeat = std::numeric_limits<double>::max(), lastBeat = 0;
    for (const auto& point : stroke) { firstBeat = std::min(firstBeat, point.beat); lastBeat = std::max(lastBeat, point.beat); }
    std::vector<controller::Point> kept;
    for (const auto& point : lane->committed)
        if (point.beat < firstBeat - 1.0e-6 || point.beat > lastBeat + 1.0e-6) kept.push_back(point);
    auto merged = controller::merge(kept, stroke);
    const auto result = session.setControllerPoints(part, type, merged, "Paste controller points");
    refresh();
    report(result);
    if (result.wasOk())
    {
        auto* pasted = focusedController();
        if (pasted != nullptr)
        {
            pasted->selectedBeats.clear();
            for (const auto& point : stroke) pasted->selectedBeats.push_back(point.beat);
            pasted->repaint();
        }
    }
}
void PianoRoll::duplicateControllerSelection()
{
    auto* lane = focusedController();
    if (lane == nullptr || lane->selectedBeats.empty()) return;
    std::vector<controller::Point> points;
    for (const auto& point : lane->committed)
        if (lane->isSelected(point.beat)) points.push_back(point);
    if (points.empty()) return;
    const auto first = points.front().beat;
    auto last = first;
    for (const auto& point : points) last = std::max(last, point.beat);
    const auto shift = last - first + std::max(1.0 / 64.0, gridStep());
    const auto limit = std::max(0.0, session.lengthInBeats() - 1.0e-6);
    std::vector<controller::Point> stroke;
    for (auto point : points) { point.beat = juce::jlimit(0.0, limit, point.beat + shift); stroke.push_back(point); }
    auto merged = controller::merge(lane->committed, stroke);
    const auto result = session.setControllerPoints(session.selectedPart(), lane->lane.type, merged,
                                                   "Duplicate controller points");
    refresh();
    report(result);
    if (result.wasOk())
    {
        auto* duplicated = focusedController();
        if (duplicated != nullptr)
        {
            duplicated->selectedBeats.clear();
            for (const auto& point : stroke) duplicated->selectedBeats.push_back(point.beat);
            duplicated->repaint();
        }
    }
}
bool PianoRoll::hasControllerCurveTarget() const
{
    const auto* lane = focusedController();
    return lane != nullptr && ! lane->lane.collapsed && ! lane->curveTargets().empty();
}
double PianoRoll::controllerCurvature() const
{
    const auto* lane = focusedController();
    if (lane == nullptr) return 0;
    const auto targets = lane->curveTargets();
    // Tracktion's positive bend sags below the straight join; the percentage reads the other way.
    return targets.empty() ? 0.0 : -lane->committed[targets.front()].curve / curve::maximumBend * 100.0;
}
juce::Result PianoRoll::setControllerCurvature(double percent)
{
    if (! std::isfinite(percent) || percent < -100.0 || percent > 100.0)
        return juce::Result::fail("Curvature must be a number from -100 to 100 percent.");
    auto* lane = focusedController();
    const auto targets = lane != nullptr ? lane->curveTargets() : std::vector<size_t>();
    if (targets.empty()) return juce::Result::fail("Select a controller segment to change its curvature.");
    auto points = lane->committed;
    for (auto i : targets) points[i].curve = -percent / 100.0 * curve::maximumBend;
    const auto result = session.setControllerPoints(session.selectedPart(), lane->lane.type, points,
                                                    std::abs(percent) < 1.0e-9 ? "Reset controller curvature" : "Edit controller curvature");
    refresh();
    return result;
}
void PianoRoll::renameControllerLane()
{
    if (laneHeaders == nullptr) return;
    const auto index = focusedLane >= 0 ? focusedLane : (lanes.empty() ? -1 : 0);
    if (index >= 0) laneHeaders->beginRename (index);
}
int PianoRoll::laneStackHeight() const
{
    int total = velocityLaneHeight + addLaneRowHeight;
    for (const auto& lane : lanes)
        total += style::roll::laneGutterHeight + (lane.collapsed ? collapsedLaneHeight : lane.height);
    for (const auto& lane : regionLanes)
        total += style::roll::laneGutterHeight + regionHeight(lane);
    if (dynamicsShown()) total += style::roll::laneGutterHeight + dynamicsHeight();
    if (scoreShown()) total += style::roll::laneGutterHeight + scoreHeight();
    return total;
}
juce::Rectangle<int> PianoRoll::keybedBounds() const
{
    return keyboard != nullptr ? keyboard->getBounds() : juce::Rectangle<int>();
}
juce::Rectangle<int> PianoRoll::velocityLaneBounds() const
{
    return velocity != nullptr ? velocity->getBounds() : juce::Rectangle<int>();
}
juce::Rectangle<int> PianoRoll::controllerLaneBounds(int index) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(laneContent.size()))
        ? laneContent[(size_t) index]->getBounds() : juce::Rectangle<int>();
}
// The note grid plus its horizontal scroll bar strip (D91), as the viewport alone measured before.
int PianoRoll::noteAreaHeight() const { return viewport != nullptr ? viewport->getHeight() + ZoomScrollBars::thickness : 0; }
int PianoRoll::controllerLaneType() const
{
    if (lanes.empty()) return -1;
    const auto index = juce::jlimit(0, static_cast<int>(lanes.size()) - 1, focusedLane < 0 ? 0 : focusedLane);
    return lanes[(size_t) index].type;
}
void PianoRoll::focusControllerLaneType(int type)
{
    for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
        if (lanes[(size_t) i].type == type) { focusControllerLane(i); return; }
}
void PianoRoll::focusRegionLane(int index)
{
    leaveArticulations();
    focusedLane = -1;
    focusedRegion = juce::jlimit(-1, static_cast<int>(regionLanes.size()) - 1, index);
    repaintAll();
}
int PianoRoll::regionHeight(const ProjectSession::AutomationLane& lane)
{
    return juce::jlimit(style::roll::laneMinimumHeight, style::roll::laneMaximumHeight, lane.height);
}
bool PianoRoll::hasAutomationSelection() const
{
    return juce::isPositiveAndBelow(focusedRegion, static_cast<int>(regionContent.size()))
        && regionContent[(size_t) focusedRegion]->editor.hasSelection();
}
void PianoRoll::deleteAutomationSelection()
{
    if (!hasAutomationSelection()) return;
    const auto result = regionContent[(size_t) focusedRegion]->editor.deleteSelection(session);
    refresh();
    report(result);
}
bool PianoRoll::canPasteAutomation() const
{
    return juce::isPositiveAndBelow(focusedRegion, static_cast<int>(regionContent.size())) && automationLane::Editor::canPaste();
}
void PianoRoll::automationClipboard(int id)
{
    if (!juce::isPositiveAndBelow(focusedRegion, static_cast<int>(regionContent.size()))) return;
    auto& lane = *regionContent[(size_t) focusedRegion];
    auto result = juce::Result::ok();
    if (id == command::copy) lane.editor.copySelection(session);
    else if (id == command::cutSelection) result = lane.editor.cutSelection(session);
    else if (id == command::paste) result = lane.editor.paste(session, std::pair { lane.track, lane.key }, session.positionInBeats());
    else if (id == command::duplicate) result = lane.editor.duplicateSelection(session, gridStep());
    refresh();
    report(result);
}
juce::Component* PianoRoll::regionLane(int index) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(regionContent.size())) ? regionContent[(size_t) index].get() : nullptr;
}
automationLane::Frame PianoRoll::regionLaneFrame(int index) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(regionContent.size())) ? regionContent[(size_t) index]->context().frame : automationLane::Frame {};
}
juce::Rectangle<int> PianoRoll::regionLaneBounds(int index) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(regionContent.size())) ? regionContent[(size_t) index]->getBounds() : juce::Rectangle<int>();
}
void PianoRoll::focusControllerLane(int index)
{
    leaveArticulations();
    if (focusedRegion >= 0) { focusedRegion = -1; repaintAll(); }
    const auto next = juce::jlimit(-1, static_cast<int>(lanes.size()) - 1, index);
    if (next == focusedLane) return;
    focusedLane = next;
    if (laneHeaders) laneHeaders->repaint();
    for (auto& lane : laneContent) lane->repaint();
}
void PianoRoll::rebuildLanes()
{
    const auto current = session.controllerLanes(session.selectedPart());
    auto same = current.size() == lanes.size();
    for (size_t i = 0; same && i < lanes.size(); ++i) same = current[i].type == lanes[i].type;
    lanes = current;
    velocityLaneHeight = session.velocityLaneHeight (session.selectedPart());
    if (! same)
    {
        for (auto& lane : laneContent) removeChildComponent(lane.get());
        laneContent.clear();
        for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
        {
            auto lane = std::make_unique<Controller>(*this, lanes[(size_t) i], i);
            addAndMakeVisible(*lane);
            laneContent.push_back(std::move(lane));
        }
        if (focusedLane >= static_cast<int>(lanes.size())) focusedLane = -1;
    }
    for (size_t i = 0; i < laneContent.size(); ++i)
    {
        laneContent[i]->laneIndex = static_cast<int>(i);
        laneContent[i]->lane = lanes[i];
        laneContent[i]->applyCursor();
    }
    // D61.2: the shown part's track's Region lanes, kept while the same so their editors keep the selection.
    regionTrack = session.selectedPart().isValid() ? session.selectedPart().getParent() : juce::ValueTree();
    std::vector<ProjectSession::AutomationLane> region;
    for (const auto& lane : session.automationLanes(regionTrack)) if (lane.region) region.push_back(lane);
    auto sameRegion = region.size() == regionLanes.size();
    for (size_t i = 0; sameRegion && i < region.size(); ++i) sameRegion = region[i].key == regionLanes[i].key && regionContent[i]->track == regionTrack;
    regionLanes = region;
    if (! sameRegion)
    {
        for (auto& lane : regionContent) removeChildComponent(lane.get());
        regionContent.clear();
        for (const auto& lane : regionLanes)
        {
            auto content = std::make_unique<RegionLane>(*this, regionTrack, lane.key);
            addAndMakeVisible(*content);
            regionContent.push_back(std::move(content));
        }
        if (focusedRegion >= static_cast<int>(regionLanes.size())) focusedRegion = -1;
    }
    for (size_t i = 0; i < regionContent.size(); ++i) { regionContent[i]->index = static_cast<int>(i); regionContent[i]->applyCursor(); }
    if (laneHeaders == nullptr)
    {
        laneHeaders = std::make_unique<LaneHeaders>(*this);
        addAndMakeVisible(*laneHeaders);
    }
    laneHeaders->toFront(false);
}
void PianoRoll::refresh()
{
    endNotePreview();
    // D48: the session owns the zoom, so a reopened document brings its own.
    if (!(zoomGlide && zoomGlide->moving())) // UI13: a glide in flight lands on the session's zoom itself
    {
        pixelsPerQuarter = timelineLock ? timelineLock->pixelsPerBeat : session.viewZoom().rollPixelsPerQuarter; // D121
        rowHeight = session.viewZoom().rollRowHeight;
    }
    setPlayhead(session.positionInBeats());
    preview.clear();
    ghost.reset();
    partResizePreview.reset();
    partResizeTarget = {};
    partResizeStartInBeats = 0;
    gesture = Gesture::none;
    auto notes = session.notes();
    // Another part opens with the keys on its notes, not on the lane last used in the previous one.
    if (shownNotesPart != session.selectedPart()) focusedLane = focusedRegion = -1;
    trackNotePresence(notes);
    std::erase_if(selection, [&](const auto& id)
    {
        return std::none_of(notes.begin(), notes.end(), [&](const auto& note) { return note.identity == id; });
    });
    bandChords = session.chords();
    transposed = !session.transpositions().empty();
    rebuildRows();
    syncFoldButton();
    rebuildLanes();
    articulations->read();
    scoreLane->read();
    for (auto& lane : laneContent) { lane->readModel(); lane->repaint(); }
    if (laneHeaders) laneHeaders->repaint();
    if (partColumn) partColumn->repaint();
    resized();
    selectionChanged();
}
void PianoRoll::trackNotePresence(const std::vector<NoteEdit>& notes)
{
    std::vector<std::pair<juce::ValueTree, juce::Colour>> partColours;
    const auto colourOf = [&](const juce::ValueTree& identity)
    {
        const auto part = identity.isValid() ? session.partOfNote(identity) : juce::ValueTree();
        for (const auto& [known, colour] : partColours) if (known == part) return colour;
        return partColours.emplace_back(part, noteColour(identity)).second;
    };
    std::vector<NoteKey> keys;
    keys.reserve(notes.size());
    for (const auto& n : notes)
        keys.push_back({ n.value.start, n.value.duration, n.value.pitch, colourOf(n.identity).getARGB() });
    std::sort(keys.begin(), keys.end());
    const bool sameView = shownNotesPart.isValid() && shownNotesPart == session.selectedPart();
    if (sameView && !noteFadesHeld && keys != shownNotes)
    {
        std::vector<NoteKey> arriving, leaving;
        std::set_difference(keys.begin(), keys.end(), shownNotes.begin(), shownNotes.end(), std::back_inserter(arriving));
        std::set_difference(shownNotes.begin(), shownNotes.end(), keys.begin(), keys.end(), std::back_inserter(leaving));
        // Thousands of notes at once change instantly; a change that both adds and removes (a move,
        // its undo, a quantise) reads as the same notes changing place, not as new ones.
        if (arriving.empty() != leaving.empty() && arriving.size() + leaving.size() <= 500)
        {
            const auto repaintGrid = [this] { if (canvas) canvas->repaint(); };
            if (!arrivalFade) arrivalFade = std::make_unique<style::motion::Tween>(*this, repaintGrid, 1.0f);
            if (!leavingFade) leavingFade = std::make_unique<style::motion::Tween>(*this, repaintGrid, 0.0f);
            arrivingNotes = std::move(arriving);
            leavingNotes = std::move(leaving);
            arrivalFade->jump(0.0f);
            arrivalFade->set(1.0f, style::motion::base);
            leavingFade->jump(1.0f);
            leavingFade->set(0.0f, style::motion::fast, style::motion::Curve::in);
        }
    }
    noteFadesHeld = false;
    shownNotesPart = session.selectedPart();
    shownNotes = std::move(keys);
}
float PianoRoll::arrivalOf(const NoteValue& v, juce::Colour colour) const
{
    if (!arrivalFade || !arrivalFade->moving()) return 1.0f;
    const NoteKey key { v.start, v.duration, v.pitch, colour.getARGB() };
    return std::binary_search(arrivingNotes.begin(), arrivingNotes.end(), key) ? arrivalFade->value() : 1.0f;
}
style::Icon PianoRoll::currentToolIcon() const
{
    switch (tool)
    {
        case Tool::draw: return style::Icon::draw;
        case Tool::paint: return style::Icon::paint;
        case Tool::erase: return style::Icon::erase;
        case Tool::cut: return style::Icon::scissors;
        case Tool::shape: return style::Icon::shape;
        case Tool::glue: return style::Icon::glue;
        case Tool::select: break;
    }
    return style::Icon::select;
}
void PianoRoll::applyToolCursor()
{
    if (canvas) canvas->setMouseCursor(style::toolCursor(currentToolIcon()));
    // Lane cursors follow the same armed tool.
    if (velocity) velocity->applyCursor();
    if (dynamicsLane) dynamicsLane->applyCursor(dynamicsLane->getMouseXYRelative());
    for (auto& lane : laneContent) lane->applyCursor();
    for (auto& lane : regionContent) lane->applyCursor();
}
void PianoRoll::setTool(Tool value)
{
    cancelGesture();
    tool = value;
    applyToolCursor();
    if (pointerInside) updateGhost(pointerInCanvas);
    selectionChanged();
}
bool PianoRoll::isEraseTarget(const juce::ValueTree& identity) const
{
    return std::find(eraseTargets.begin(), eraseTargets.end(), identity) != eraseTargets.end();
}
void PianoRoll::collectErase(const juce::MouseEvent& e, bool begin)
{
    if (begin)
    {
        eraseTargets.clear();
        gesture = Gesture::erase;
    }
    auto notes = session.notes();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
        if (noteBounds(it->value).contains(e.position) && !isEraseTarget(it->identity))
            eraseTargets.push_back(it->identity);
    if (begin) selectionChanged();
    else repaintAll();
}
std::vector<juce::ValueTree> PianoRoll::cutTargetsAt(juce::Point<float> point) const
{
    const auto notes = session.notes();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
        if (noteBounds(it->value).contains(point))
            return isSelected(it->identity) ? selection : std::vector<juce::ValueTree> { it->identity };
    return {};
}
double PianoRoll::cutBeatAt(float x, bool alt) const
{
    const double beat = x / pixelsPerQuarter - displayShiftInBeats();
    return alt || session.gridSetting().mode == grid::Mode::free ? std::round(beat * 960.0) / 960.0
                                                                  : quantise(beat, false);
}
void PianoRoll::beginCut(const juce::MouseEvent& e)
{
    clearGhost();
    cutTargets = cutTargetsAt(e.position);
    if (cutTargets.empty()) return;
    cutBeats = { cutBeatAt(e.position.x, e.mods.isAltDown()) };
    gesture = Gesture::cut;
    repaintAll();
}
void PianoRoll::extendCut(const juce::MouseEvent& e)
{
    const bool alt = e.mods.isAltDown();
    const auto beat = cutBeatAt(e.position.x, alt);
    const auto last = cutBeats.back();
    const auto add = [this](double value)
    {
        if (cutBeats.size() < 512 && std::none_of(cutBeats.begin(), cutBeats.end(), [&](double b) { return std::abs(b - value) < 1.0e-6; }))
            cutBeats.push_back(value);
    };
    if (alt || session.gridSetting().mode == grid::Mode::free) { if (std::abs(beat - last) * pixelsPerQuarter >= 4.0) add(beat); }
    else
    {
        // Every grid line between the last cut and the pointer, whichever way the stroke goes.
        const auto origin = session.editorOriginInBeats();
        const auto low = std::min(last, beat) + origin, high = std::max(last, beat) + origin;
        for (const auto line : session.gridLines(low, high, pixelsPerQuarter))
            if (line >= low - 1.0e-6 && line <= high + 1.0e-6) add(line - origin);
    }
    repaintAll();
}
void PianoRoll::paintCuts(juce::Graphics& g, const std::vector<juce::ValueTree>& targets, const std::vector<double>& beats) const
{
    g.setColour(palette::accent);
    for (const auto& note : session.notes())
        if (std::find(targets.begin(), targets.end(), note.identity) != targets.end())
        {
            const auto bounds = noteBounds(note.value);
            for (const auto beat : beats)
                if (beat > note.value.start + 1.0e-6 && beat < note.value.start + note.value.duration - 1.0e-6)
                {
                    const auto x = static_cast<float>((beat + displayShiftInBeats()) * pixelsPerQuarter);
                    g.drawLine(x, bounds.getY() - 2, x, bounds.getBottom() + 2, 1.5f);
                }
        }
}
void PianoRoll::splitAtPlayhead()
{
    auto targets = selection;
    if (targets.empty())
        for (const auto& note : session.notes()) targets.push_back(note.identity);
    const auto result = session.splitNotes(targets, { session.positionInBeats() - session.editorOriginInBeats() });
    refresh();
    report(result);
}
void PianoRoll::beginPaint(const juce::MouseEvent& e)
{
    clearGhost();
    const auto start = std::clamp(cellStart(e.position.x / pixelsPerQuarter - displayShiftInBeats(), e.mods.isAltDown()),
                                  0.0, session.editorLengthInBeats() - 1.0 / 960.0);
    const int pitch = pitchNear(e.position.y);
    const auto duration = proposedNoteLength();
    if (duration <= 0) return;
    anchor = { start, duration, pitch, 80 };
    preview = { { {}, anchor } };
    down = e.position;
    selection.clear();
    // Remember the painted cell so a stroke repeats only once per grid step.
    paintCell = start;
    paintPitch = pitch;
    gesture = Gesture::paint;
    selectionChanged();
    previewNotes(preview);
}
void PianoRoll::extendPaint(const juce::MouseEvent& e)
{
    if (gesture != Gesture::paint) return;
    const auto duration = proposedNoteLength();
    if (duration <= 0) return;
    const auto cell = cellStart(e.position.x / pixelsPerQuarter - displayShiftInBeats(), e.mods.isAltDown());
    const auto start = std::clamp(paintStepStart(anchor.start, cell, duration),
                                  0.0, session.editorLengthInBeats() - 1.0 / 960.0);
    // After a chord was shaped, the roots keep the pitch they had where the modifier was let go.
    const int pitch = juce::jlimit(0, 127, pitchNear(e.position.y) - paintPitchShift);
    if (start == paintCell && pitch == paintPitch) return;
    if (preview.size() >= 512) return;
    // Going back over the stroke must not stack a second note on one already painted.
    if (std::any_of(preview.begin(), preview.end(), [&](const auto& n) { return n.value.start == start && n.value.pitch == pitch; }))
        return;
    paintCell = start;
    paintPitch = pitch;
    preview.push_back({ {}, { start, duration, pitch, 80 } });
    selectionChanged();
    endNotePreview(); // the same pitch in the next cell sounds again
    previewNotes({ preview.back() });
}
void PianoRoll::leaveArticulations() { if (articulations) { articulations->focused = false; articulations->repaint(); } }
void PianoRoll::focusEditor() { leaveArticulations(); if (isShowing()) canvas->grabKeyboardFocus(); }
void PianoRoll::resumeFocus()
{
    if (!articulationFocus()) focusEditor();
    else if (articulations->isShowing()) articulations->grabKeyboardFocus();
}
void PianoRoll::setKeyboardHelp(const juce::String& text) { canvas->setDescription(text); }
double PianoRoll::quantise(double value, bool bypass, grid::Rounding rounding) const
{
    if (bypass) return value;
    const auto partStart = session.editorOriginInBeats();
    return session.snapToGrid(value + partStart, pixelsPerQuarter, rounding) - partStart;
}
double PianoRoll::cellStart(double value, bool bypass) const
{
    if (bypass || session.gridSetting().mode == grid::Mode::free) return std::floor(value * 960.0) / 960.0;
    return quantise(value, false, grid::Rounding::down);
}
int PianoRoll::gridValue() const { return session.gridValue(session.editorOriginInBeats(), pixelsPerQuarter); }
double PianoRoll::gridStep() const { return session.gridStep(session.editorOriginInBeats(), pixelsPerQuarter); }
int PianoRoll::gridValueInView() const { return session.gridValue(session.editorOriginInBeats(), pixelsPerQuarter); }
double PianoRoll::snapDown(double beat) const { return session.snapToGrid(beat, pixelsPerQuarter, grid::Rounding::down); }
void PianoRoll::setStepCursor(std::optional<double> length)
{
    if (stepCursor == length) return;
    stepCursor = length;
    repaint();
}
double PianoRoll::activeOffsetInBeats() const { return session.selectedPartStartInBeats() - session.editorOriginInBeats(); }
double PianoRoll::partEndInBeats() const
{
    const auto offset = activeOffsetInBeats();
    if (partResizePreview) return offset + *partResizePreview;
    auto end = offset + session.lengthInBeats();
    if (preview.empty()) return end;
    // D46: only the active part's notes (and new ones, which go into it) push its end.
    const auto active = session.selectedPart();
    for (const auto& note : visibleNotes())
        if (!note.identity.isValid() || session.partOfNote(note.identity) == active)
            end = std::max(end, note.value.start + note.value.duration);
    return end;
}
void PianoRoll::beginPartResize(float rulerX)
{
    cancelGesture();
    const auto length = session.lengthInBeats();
    if (length <= 0 || !session.selectedPart().isValid()) return;
    partResizeTarget = session.selectedPart();
    partResizeOriginalLength = length;
    partResizeStartInBeats = session.selectedPartStartInBeats();
    partResizeDownX = rulerX;
    partResizePreview = length;
    repaintAll();
}
void PianoRoll::updatePartResize(float rulerX, bool alt)
{
    if (!partResizePreview) return;
    const auto delta = (rulerX - partResizeDownX) / pixelsPerQuarter;
    auto length = partResizeOriginalLength + delta;
    length = quantise(activeOffsetInBeats() + length, alt) - activeOffsetInBeats();
    const auto minimum = gridStep() > 0 ? gridStep() : 1.0 / 960.0;
    const auto maximum = std::max(minimum, 1000000.0 - partResizeStartInBeats);
    const auto next = std::clamp(length, minimum, maximum);
    if (std::abs(next - *partResizePreview) < 1.0e-9) return;
    partResizePreview = next;
    resized();
    repaintAll();
}
void PianoRoll::commitPartResize()
{
    if (!partResizePreview) return;
    const auto target = partResizeTarget;
    const auto length = *partResizePreview;
    partResizePreview.reset();
    partResizeTarget = {};
    const auto result = target.isValid()
        ? session.resizePart(target, length)
        : juce::Result::fail("No part selected.");
    report(result);
    refresh();
}
void PianoRoll::cancelPartResize()
{
    if (!partResizePreview) return;
    partResizePreview.reset();
    partResizeTarget = {};
    partResizeStartInBeats = 0;
    resized();
    repaintAll();
}
void PianoRoll::setGrid(grid::Setting setting)
{
    session.setGridSetting(setting);
    if (onGridChanged) onGridChanged();
    if (setting.mode == grid::Mode::fixed)
    {
        noteLength = gridStep();
        drawLastLength.reset();
        if (onProposedLengthChanged) onProposedLengthChanged(noteLength);
    }
    if (pointerInside) updateGhost(pointerInCanvas);
    repaintAll();
}
void PianoRoll::setNoteLength(double beats)
{
    if (!std::isfinite(beats) || beats <= 0) return;
    noteLength = beats;
    drawLastLength.reset();
    if (onProposedLengthChanged) onProposedLengthChanged(noteLength);
    if (pointerInside) updateGhost(pointerInCanvas);
}
void PianoRoll::resetProposedNoteLength()
{
    drawLastLength.reset();
    if (pointerInside) updateGhost(pointerInCanvas);
}
void PianoRoll::rememberDrawLength(double beats)
{
    if (!std::isfinite(beats) || beats <= 0) return;
    drawLastLength = beats;
    if (pointerInside) updateGhost(pointerInCanvas);
}
void PianoRoll::clearGhost()
{
    if (!ghost) return;
    ghost.reset();
    if (canvas) canvas->repaint();
}
void PianoRoll::updateGhost(juce::Point<float> canvasPoint)
{
    std::optional<NoteValue> next;
    const auto insideNoteArea = canvasPoint.x >= 0.0f && canvasPoint.y >= 0.0f
                             && canvasPoint.y < (float) (rowCount() * rowHeight);
    if (pointerInside && insideNoteArea && gesture == Gesture::none
        && (tool == Tool::draw || tool == Tool::paint || pointerDraws))
    {
        const auto start = std::clamp(cellStart(canvasPoint.x / pixelsPerQuarter - displayShiftInBeats(), pointerAlt),
                                      0.0, std::max(0.0, session.editorLengthInBeats() - 1.0 / 960.0));
        const auto pitch = pitchNear(canvasPoint.y);
        // A click over a committed note selects or moves it, so no insertion is being proposed there.
        bool overNote = false;
        for (const auto& note : session.notes())
            if (noteBounds(note.value).contains(canvasPoint)) { overNote = true; break; }
        const auto duration = proposedNoteLength();
        if (!overNote && duration > 0)
            next = NoteValue { start, duration, pitch, 80 };
    }
    if (tool == Tool::cut && canvas) canvas->repaint();
    if (next != ghost)
    {
        ghost = next;
        if (canvas) canvas->repaint();
    }
}
void PianoRoll::beginDraw(const juce::MouseEvent& e)
{
    clearGhost();
    const auto start = std::clamp(cellStart(e.position.x / pixelsPerQuarter - displayShiftInBeats(), e.mods.isAltDown()),
                                  0.0, session.editorLengthInBeats() - 1.0 / 960.0);
    anchor = { start, proposedNoteLength(),
               pitchNear(e.position.y), 80 };
    preview = { { {}, anchor } };
    down = e.position;
    selection.clear();
    gesture = Gesture::draw;
    selectionChanged();
    previewNotes(preview);
}
void PianoRoll::report(const juce::Result& result)
{
    if (result.failed() && onStatus) onStatus(result.getErrorMessage());
    if (result.wasOk() && onEdited) onEdited();
}
void PianoRoll::commitGesture()
{
    endNotePreview(); // before the edit, on the tracks that sounded
    // UI13: what a drag placed is already drawn where it lands; only erase fades its notes out.
    noteFadesHeld = gesture != Gesture::erase && gesture != Gesture::none && gesture != Gesture::marquee;
    auto result = juce::Result::ok();
    bool edited = false;
    std::optional<double> drawInsertedLength;
    if (gesture == Gesture::erase)
    {
        const auto targets = eraseTargets;
        eraseTargets.clear();
        if (!targets.empty())
        {
            result = session.deleteNotes(targets);
            edited = result.wasOk();
            if (edited)
            {
                std::erase_if(selection, [&](const auto& id)
                { return std::find(targets.begin(), targets.end(), id) != targets.end(); });
            }
        }
    }
    else if (gesture == Gesture::cut)
    {
        const auto targets = cutTargets;
        const auto beats = cutBeats;
        cutTargets.clear();
        cutBeats.clear();
        if (!targets.empty() && !beats.empty())
        {
            result = session.splitNotes(targets, beats);
            edited = result.wasOk();
        }
    }
    else if ((gesture == Gesture::paint || gesture == Gesture::draw) && !built.empty())
    {
        // D06.3 follow-up: the drawn or painted chords, strummed or not, in one step.
        result = session.addNotes(built, selection, gesture == Gesture::draw ? "Draw chord" : "Paint chords");
        edited = result.wasOk();
    }
    else if (gesture == Gesture::paint && !preview.empty())
    {
        std::vector<NoteValue> values;
        for (const auto& note : preview) values.push_back(note.value);
        result = session.addNotes(values, selection);
        edited = result.wasOk();
    }
    else if (gesture == Gesture::draw && !preview.empty())
    {
        result = session.addNotes({preview.front().value}, selection);
        edited = result.wasOk();
        if (edited) drawInsertedLength = preview.front().value.duration;
    }
    else if (gesture == Gesture::build)
    {
        // D06.3: the ghosts become notes in one step; the chord stays selected for a strum.
        if (!built.empty())
        {
            std::vector<juce::ValueTree> added;
            result = session.addNotes(built, added, "Build chord");
            edited = result.wasOk();
            if (edited) selection.insert(selection.end(), added.begin(), added.end());
        }
    }
    else if (gesture == Gesture::copy)
    {
        // D156: a click toggles the note; a drag leaves copies, unless it came back to where it started.
        const bool placed = !preview.empty() && !std::equal(preview.begin(), preview.end(), starting.begin(), starting.end(),
            [](const auto& a, const auto& b) { return a.value == b.value; });
        if (!copyMoved)
        {
            if (isSelected(copyPressed)) std::erase(selection, copyPressed);
            else { selection.push_back(copyPressed); primaryNote = copyPressed; }
            noteFadesHeld = false;
            selectionChanged();
        }
        else if (placed)
        {
            result = session.duplicateNotes(preview, selection);
            edited = result.wasOk();
        }
    }
    else if (gesture == Gesture::strum)
    {
        if (!preview.empty())
        {
            result = session.editNotes(preview, "Strum chord");
            edited = result.wasOk();
        }
    }
    else if (!preview.empty() && gesture != Gesture::marquee)
    {
        result = session.editNotes(preview);
        edited = result.wasOk();
    }
    cancelGesture();
    // Only Draw's last inserted note defines the next Draw proposal; Paint always uses Durata.
    if (drawInsertedLength) rememberDrawLength(*drawInsertedLength);
    if (edited || result.failed()) report(result);
}
void PianoRoll::cancelGesture()
{
    endNotePreview();
    cancelPartResize();
    if (ruler) ruler->cancelLocator();
    if (articulations) articulations->cancel();
    const bool active = gesture != Gesture::none || !preview.empty();
    const bool building = !built.empty();
    preview.clear(); starting.clear(); marquee = {}; eraseTargets.clear(); cutTargets.clear(); cutBeats.clear(); gesture = Gesture::none;
    copyPressed = {}; copyMoved = false;
    built.clear(); builtSource.clear(); buildSteps = 0;
    drawSteps = 0; drawStrum = 0; drawStrumUp = true; strumRefX.reset(); paintPitchShift = 0; drawModifierHeld = false;
    if (building && canvas) canvas->repaint();
    clearGhost();
    if (active) selectionChanged();
}
void PianoRoll::setZoom(double quarter, int row, juce::Point<int> view, bool glide)
{
    const auto shown = [this]() -> Fit
    { return { pixelsPerQuarter, rowHeight, viewport->getViewPosition(), viewport->getMaximumVisibleWidth(), viewport->getMaximumVisibleHeight() }; };
    const auto from = shown();
    clearGhost();
    auto zoom = session.viewZoom();
    zoom.rollPixelsPerQuarter = quarter;
    zoom.rollRowHeight = row;
    session.setViewZoom(zoom);
    pixelsPerQuarter = session.viewZoom().rollPixelsPerQuarter;
    rowHeight = session.viewZoom().rollRowHeight;
    resized();
    viewport->setViewPosition(view);
    zoomTo = shown();
    if (glide && style::motion::duration(style::motion::base) > 0 && getPeer() != nullptr && !(from == zoomTo))
    {
        if (!zoomGlide)
            zoomGlide = std::make_unique<style::motion::Tween>(*this, [this]
            {
                const auto p = static_cast<double>(zoomGlide->value());
                showZoom(zoomFrom.quarter + (zoomTo.quarter - zoomFrom.quarter) * p,
                         juce::roundToInt(zoomFrom.row + (zoomTo.row - zoomFrom.row) * p),
                         { juce::roundToInt(zoomFrom.view.x + (zoomTo.view.x - zoomFrom.view.x) * p),
                           juce::roundToInt(zoomFrom.view.y + (zoomTo.view.y - zoomFrom.view.y) * p) });
            });
        zoomFrom = from;
        zoomGlide->jump(0.0f);
        zoomGlide->set(1.0f, style::motion::base);
    }
    else if (zoomGlide) zoomGlide->jump(1.0f);
    if (session.gridSetting().mode == grid::Mode::automatic && onGridChanged) onGridChanged();
    repaintAll();
    if (onViewChanged) onViewChanged();
}
void PianoRoll::showZoom(double quarter, int row, juce::Point<int> view)
{
    pixelsPerQuarter = quarter;
    rowHeight = row;
    resized();
    viewport->setViewPosition(view);
    repaintAll();
}
void PianoRoll::zoom(double factor, std::optional<int> anchorX)
{
    const auto anchor = anchorX.value_or(0);
    if (timelineLock && onTimelineZoom) { onTimelineZoom(factor, anchor + viewport->getX()); return; }
    const auto now = fitState();
    const auto beat = (now.view.x + anchor) / now.quarter;
    const auto quarter = std::clamp(now.quarter * factor, ProjectSession::ViewZoom::minRoll, ProjectSession::ViewZoom::maxRoll);
    setZoom(quarter, now.row, { juce::roundToInt(beat * quarter) - anchor, now.view.y }, !anchorX.has_value());
}
void PianoRoll::zoomRows(bool in, std::optional<int> anchorY)
{
    // Every step moves at least one pixel; the pitch at the centre (or under the pointer) stays put.
    const auto now = fitState();
    const auto row = std::clamp(in ? std::max(now.row + 1, juce::roundToInt(now.row * 1.25))
                                   : std::min(now.row - 1, juce::roundToInt(now.row / 1.25)),
                                ProjectSession::ViewZoom::minRow, ProjectSession::ViewZoom::maxRow);
    if (row == now.row) return;
    const auto anchor = anchorY.value_or(viewport->getMaximumVisibleHeight() / 2);
    const auto pitchY = static_cast<double>(now.view.y + anchor) / now.row;
    setZoom(now.quarter, row, { now.view.x, std::max(0, juce::roundToInt(pitchY * row) - anchor) }, !anchorY.has_value());
}
bool PianoRoll::fitActive(bool width) const { return fitCommand == (width ? 1 : 2) && fitState() == afterFit; }
PianoRoll::Fit PianoRoll::fitState() const
{
    if (zoomGlide && zoomGlide->moving()) return zoomTo;
    return { pixelsPerQuarter, rowHeight, viewport->getViewPosition(), viewport->getMaximumVisibleWidth(), viewport->getMaximumVisibleHeight() };
}
bool PianoRoll::restoreFit(bool width)
{
    if (!fitActive(width)) return false;
    fitCommand = 0;
    setZoom(beforeFit.quarter, beforeFit.row, beforeFit.view, true);
    return true;
}
void PianoRoll::fitWidth()
{
    if (timelineLock && onTimelineFit)
    {
        const auto origin = session.editorOriginInBeats();
        onTimelineFit(origin, origin + session.editorLengthInBeats(), columnLeft() + keyWidth);
        return;
    }
    if (restoreFit(true)) return;
    const auto width = viewport->getMaximumVisibleWidth();
    if (width <= 0 || !(displayLengthInBeats() > 0)) return;
    const auto before = fitState();
    setZoom(width / displayLengthInBeats(), before.row, { 0, before.view.y }, true);
    fitCommand = 1;
    beforeFit = before;
    afterFit = fitState();
    if (onViewChanged) onViewChanged();
}
void PianoRoll::fitActivePart()
{
    const auto start = session.selectedPartStartInBeats();
    const auto length = session.lengthInBeats();
    if (timelineLock && onTimelineFit && length > 0)
    {
        onTimelineFit(start, start + length, columnLeft() + keyWidth);
        return;
    }
    fitWidth();
}
void PianoRoll::fitHeight()
{
    if (restoreFit(false)) return;
    auto notes = selectedNotes();
    if (notes.empty()) notes = visibleNotes();
    if (notes.empty()) return;
    const auto [low, high] = std::minmax_element(notes.begin(), notes.end(),
        [](const auto& a, const auto& b) { return a.value.pitch < b.value.pitch; });
    const auto span = rowOf(low->value.pitch) - rowOf(high->value.pitch) + 1;
    const auto height = viewport->getMaximumVisibleHeight();
    // A range too narrow to fill the area even at the largest row height leaves the view alone.
    if (height <= 0 || height / span > ProjectSession::ViewZoom::maxRow) return;
    const auto before = fitState();
    const auto row = std::max(ProjectSession::ViewZoom::minRow, height / span);
    // Centre the range: the spare pixels split above and below it.
    const auto top = rowOf(high->value.pitch) * row - (height - span * row) / 2;
    setZoom(before.quarter, row, { before.view.x, std::max(0, top) }, true);
    fitCommand = 2;
    beforeFit = before;
    afterFit = fitState();
    if (onViewChanged) onViewChanged();
}
void PianoRoll::selectAll()
{
    cancelGesture(); selection.clear();
    for (const auto& note : session.notes()) selection.push_back(note.identity);
    selectionChanged();
}
void PianoRoll::deleteSelection()
{
    cancelGesture();
    const auto result = session.deleteNotes(selection);
    if (result.wasOk()) selection.clear();
    refresh(); report(result);
}
void PianoRoll::duplicateSelection()
{
    cancelGesture();
    auto notes = selectedNotes();
    if (notes.empty()) return;
    double first = session.editorLengthInBeats(), last = 0;
    for (const auto& note : notes) { first = std::min(first, note.value.start); last = std::max(last, note.value.start + note.value.duration); }
    std::vector<NoteValue> values;
    for (const auto& note : notes) { auto value = note.value; value.start += last - first; values.push_back(value); }
    std::vector<juce::ValueTree> added;
    const auto result = session.addNotes(values, added);
    if (result.wasOk()) selection = std::move(added);
    refresh(); report(result);
}
void PianoRoll::glueSelection()
{
    cancelGesture();
    const auto result = session.glueNotes(selection);
    if (result.wasOk())
    {
        // The survivors are the first note of each glued run; keep those still in the part selected.
        std::vector<juce::ValueTree> survivors;
        for (const auto& note : session.notes())
            if (std::find(selection.begin(), selection.end(), note.identity) != selection.end()) survivors.push_back(note.identity);
        selection = std::move(survivors);
    }
    refresh(); report(result);
}
void PianoRoll::glueNoteAt(juce::Point<float> canvasPoint)
{
    const auto notes = session.notes();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
        if (noteBounds(it->value).contains(canvasPoint))
        {
            // A note of a multi-note selection glues the selection; any other glues to the next note of its pitch.
            if (isSelected(it->identity) && selection.size() > 1) { glueSelection(); return; }
            const auto next = session.nextNoteOfPitch(it->identity);
            if (!next.isValid()) { report(juce::Result::fail("No later note of this pitch to glue to.")); return; }
            const auto result = session.glueNotes({ it->identity, next });
            if (result.wasOk()) selection = { it->identity };
            refresh(); report(result);
            return;
        }
}
void PianoRoll::copySelection()
{
    report(session.copyNotes(selection));
}
void PianoRoll::cutSelection()
{
    const auto copied = session.copyNotes(selection);
    if (copied.failed()) { report(copied); return; }
    cancelGesture();
    const auto result = session.deleteNotes(selection, "Cut notes");
    if (result.wasOk()) selection.clear();
    refresh(); report(result);
}
void PianoRoll::pasteAtPlayhead()
{
    cancelGesture();
    // At the playhead inside the part; a playhead outside it pastes at the part's start.
    auto at = session.positionInBeats() - session.editorOriginInBeats();
    if (at < 0 || at >= session.editorLengthInBeats()) at = 0;
    std::vector<juce::ValueTree> added;
    const auto result = session.pasteNotes(at, added);
    if (result.wasOk()) selection = std::move(added);
    refresh(); report(result);
}
void PianoRoll::addNote()
{
    const auto length = proposedNoteLength();
    if (length <= 0) return;
    const auto start = std::clamp(quantise(viewport->getViewPositionX() / pixelsPerQuarter - displayShiftInBeats()),
                                  0.0, std::max(0.0, session.editorLengthInBeats() - 1.0 / 960.0));
    report(session.addNotes({{ start, length, 60, 80 }}, selection));
    refresh();
}
bool PianoRoll::handleKey(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (onCommandKey && onCommandKey(key)) return true;
    if (onUserKey) onUserKey();
    if (code == juce::KeyPress::escapeKey)
    {
        // D121: Esc cancels a gesture, then clears the note selection; with nothing left to cancel it
        // goes to the host (back to the Sequencer).
        const bool busy = gesture != Gesture::none || !preview.empty() || !built.empty();
        cancelGesture();
        if (busy) return true;
        if (!selection.empty()) { selection.clear(); selectionChanged(); return true; }
        return onIdleEscape && onIdleEscape();
    }
    if (!onCommandKey && key.getModifiers().isCommandDown())
    {
        if (code == 'A') { selectAll(); return true; }
        if (code == 'D') { duplicateSelection(); return true; }
        return false;
    }
    if (!onCommandKey && (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)) { deleteSelection(); return true; }
    if (code == juce::KeyPress::tabKey)
    {
        auto notes = session.notes();
        if (notes.empty()) return false;
        std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b)
        { return a.value.start == b.value.start ? a.value.pitch < b.value.pitch : a.value.start < b.value.start; });
        auto it = std::find_if(notes.begin(), notes.end(), [&](const auto& n) { return isSelected(n.identity); });
        int index = it == notes.end() ? (key.getModifiers().isShiftDown() ? 0 : -1) : static_cast<int>(it - notes.begin());
        index = (index + (key.getModifiers().isShiftDown() ? -1 : 1) + static_cast<int>(notes.size())) % static_cast<int>(notes.size());
        selection = { notes[static_cast<size_t>(index)].identity };
        const auto bounds = noteBounds(notes[static_cast<size_t>(index)].value);
        if (timelineLock && onTimelineScrollTo)
        {
            onTimelineScrollTo(std::max(0.0, static_cast<double>(bounds.getX()) - 40.0));
            viewport->setViewPosition(viewport->getViewPositionX(),
                                      std::max(0, static_cast<int>(bounds.getY()) - viewport->getHeight() / 2));
        }
        else
            viewport->setViewPosition(std::max(0, static_cast<int>(bounds.getX()) - 40),
                                      std::max(0, static_cast<int>(bounds.getY()) - viewport->getHeight() / 2));
        selectionChanged();
        return true;
    }
    if (!onCommandKey && code == 'N') { addNote(); return true; }
    auto notes = selectedNotes();
    if (notes.empty()) return false;
    // D39: Auto nudges by the remembered note length, never by the zoom-dependent grid.
    const auto automatic = session.gridSetting().mode == grid::Mode::automatic;
    const double step = key.getModifiers().isShiftDown() ? 4
                      : automatic ? proposedNoteLength() : (gridStep() > 0 ? gridStep() : 0.25);
    const int pitchStep = key.getModifiers().isShiftDown() ? 12 : 1;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        notes = movedNotes(notes, session.editorLengthInBeats(), code == juce::KeyPress::leftKey ? -step : step, 0,
                           session.editorOriginInBeats());
    else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        notes = movedNotes(notes, session.editorLengthInBeats(), 0, code == juce::KeyPress::upKey ? pitchStep : -pitchStep,
                           session.editorOriginInBeats());
    else return false;
    report(session.editNotes(notes));
    refresh(); return true;
}
void PianoRoll::partsChanged()
{
    if (onPartsChanged) onPartsChanged();
    else refresh();
}
int PianoRoll::partColumnWidth() const
{
    if (partColumnHidden) return 0;
    // D66 addition: editing a take, the column names it even for a single part.
    if (session.editedTake()) return partColumnPreferred;
    const auto parts = session.selectedParts();
    if (parts.size() < 2) return 0;
    // Parts sharing the same track are navigated by scrolling the editor; only multi-track sets show the column.
    const auto firstTrack = parts.front().getParent();
    const bool multiTrack = std::any_of(parts.begin() + 1, parts.end(),
        [&](const juce::ValueTree& p) { return p.getParent() != firstTrack; });
    return multiTrack ? partColumnPreferred : 0;
}
int PianoRoll::leftWidth() const { return columnLeft() + keyWidth + gridPad; }
void PianoRoll::lockTimeline(std::optional<TimelineLock> lock)
{
    const bool changed = lock.has_value() != timelineLock.has_value();
    if (!changed && lock && timelineLock && lock->pixelsPerBeat == timelineLock->pixelsPerBeat && lock->xOfZero == timelineLock->xOfZero) return;
    timelineLock = lock;
    if (changed)
    {
        scrollBars->horizontalAxis = lock ? timelineAxis : nullptr;
        if (lock) scrollBars->onHorizontalScroll = [this](double x) { if (onTimelineScrollTo) onTimelineScrollTo(x); };
        else scrollBars->onHorizontalScroll = nullptr;
        if (!lock) { gridPad = 0; pixelsPerQuarter = session.viewZoom().rollPixelsPerQuarter; }
    }
    resized();
    repaintAll();
}
void PianoRoll::setLeftInset(int inset)
{
    if (inset == leftInset) return;
    leftInset = inset;
    resized();
    repaint();
}
bool PianoRoll::isPartColumnShown() const { return partColumnWidth() > 0; }
void PianoRoll::togglePartColumn()
{
    partColumnHidden = !partColumnHidden;
    resized();
    repaintAll();
}
void PianoRoll::activatePart(const juce::ValueTree& part)
{
    cancelGesture();
    // The open parts' tracks stay selected; only the active one changes.
    auto tracks = session.trackSelectionState();
    if (!session.setActivePart(part)) return;
    tracks.active = session.selectedTrackIdentity();
    if (std::find(tracks.tracks.begin(), tracks.tracks.end(), tracks.active) != tracks.tracks.end()) session.restoreTrackSelection(tracks);
    partColumnTarget = part;
    partsChanged();
}
void PianoRoll::goToPart(const juce::ValueTree& part)
{
    activatePart(part);
    if (session.selectedPart() == part) revealActivePart();
}
// The active part comes into view at the current zoom: its start at the left, its notes in the middle. What is already
// whole in view does not move.
void PianoRoll::revealActivePart()
{
    const auto xOf = [this](double beat) { return juce::roundToInt((beat - session.editorOriginInBeats() + displayShiftInBeats()) * pixelsPerQuarter); };
    const auto start = session.selectedPartStartInBeats();
    const int left = xOf(start), right = xOf(start + session.lengthInBeats()), viewX = viewport->getViewPositionX();
    if (left < viewX || right > viewX + viewport->getMaximumVisibleWidth())
    {
        const int x = std::max(0, left - 24);
        if (timelineLock && onTimelineScrollTo) onTimelineScrollTo(x);
        else viewport->setViewPosition(x, viewport->getViewPositionY());
    }
    int first = std::numeric_limits<int>::max(), last = -1;
    for (const auto& note : session.notes())
        if (isActivePartNote(note.identity))
        {
            first = std::min(first, rowOf(note.value.pitch));
            last = std::max(last, rowOf(note.value.pitch));
        }
    const int viewY = viewport->getViewPositionY(), height = viewport->getMaximumVisibleHeight();
    if (last >= 0 && (first * rowHeight < viewY || (last + 1) * rowHeight > viewY + height))
        viewport->setViewPosition(viewport->getViewPositionX(), std::max(0, ((first + last + 1) * rowHeight - height) / 2));
}
void PianoRoll::stepActivePart(int direction)
{
    std::vector<juce::ValueTree> shown;
    for (const auto& part : session.selectedParts())
        if (session.partVisibility(part) == ProjectSession::PartVisibility::shown) shown.push_back(part);
    if (shown.size() < 2) return;
    const auto at = std::find(shown.begin(), shown.end(), session.selectedPart()) - shown.begin();
    const auto count = static_cast<long>(shown.size());
    goToPart(shown[(size_t) (((at + direction) % count + count) % count)]);
}
void PianoRoll::cyclePartVisibility()
{
    auto target = partColumnTarget;
    if (!session.isPartSelected(target)) target = session.selectedPart();
    if (!target.isValid()) return;
    using V = ProjectSession::PartVisibility;
    const auto current = session.partVisibility(target);
    const auto next = current == V::shown ? V::ghost : current == V::ghost ? V::hidden : V::shown;
    cancelGesture();
    const auto result = session.setPartVisibility(target, next);
    if (result.failed() && onStatus) onStatus(result.getErrorMessage());
    partsChanged();
}
void PianoRoll::showParts(bool onlyActive)
{
    cancelGesture();
    const auto active = session.selectedPart();
    for (const auto& part : session.selectedParts())
        session.setPartVisibility(part, onlyActive && part != active ? ProjectSession::PartVisibility::ghost
                                                                    : ProjectSession::PartVisibility::shown);
    partsChanged();
}
}

// ---- D06.3: harmony in the piano roll -------------------------------------------------------------

namespace composer
{
juce::String PianoRoll::harmonyReadout() const
{
    std::vector<int> pitches;
    double at = playheadBeat;
    if (const auto chosen = selectedNotes(); !chosen.empty())
    {
        at = chosen.front().value.start;
        for (const auto& note : chosen) { pitches.push_back(note.value.pitch); at = std::min(at, note.value.start); }
    }
    else
        for (const auto& note : session.notes())
            if (isActivePartNote(note.identity) && playheadBeat >= note.value.start - chord::epsilon
                && playheadBeat < note.value.start + note.value.duration - chord::epsilon)
                pitches.push_back(note.value.pitch);
    const auto found = chord::recognise(pitches);
    if (!found) return {};
    const auto scale = session.scaleAt(session.editorOriginInBeats() + at);
    auto text = chord::name(*found, scale);
    if (const auto numeral = chord::numeral(*found, scale); numeral.isNotEmpty()) text << juce::String::fromUTF8(" · ") << numeral;
    return text;
}

bool PianoRoll::chordModifier(const juce::ModifierKeys& mods) const
{
    return mods.isLeftButtonDown() && (session.chordGesturesUseCommand() ? mods.isCommandDown() : mods.isCtrlDown());
}

bool PianoRoll::quickModifier(const juce::ModifierKeys& mods) const
{
    return tool == Tool::select && (session.chordGesturesUseCommand() ? mods.isCtrlDown() : mods.isCommandDown());
}

void PianoRoll::popupNoteMenu(const juce::MouseEvent& e)
{
    // The event is the note grid's own, the frame noteBounds draws in.
    const auto notes = session.notes();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
    {
        if (!noteBounds(it->value).contains(e.position)) continue;
        if (!isSelected(it->identity))
        {
            if (const auto part = session.partOfNote(it->identity); part.isValid() && part != session.selectedPart()) activatePart(part);
            selection = { it->identity };
            primaryNote = it->identity;
            selectionChanged();
        }
        break;
    }
    if (!selection.empty() && onNoteMenu) onNoteMenu(e.getScreenPosition());
}
bool PianoRoll::beginChordGesture(const juce::MouseEvent& e)
{
    if (tool == Tool::erase || tool == Tool::cut || tool == Tool::glue) return false;
    const auto notes = session.notes();
    auto pressed = notes.rend();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
        if (noteBounds(it->value).contains(e.position)) { pressed = it; break; }
    if (pressed == notes.rend()) return false;
    cancelGesture();
    // New notes go into the active part: a note of another open part makes it active first.
    if (const auto part = session.partOfNote(pressed->identity); part.isValid() && part != session.selectedPart())
    {
        const auto kept = selection;
        activatePart(part);
        selection = kept;
    }
    down = e.position;
    anchor = pressed->value;
    const auto inActivePart = [this](std::vector<NoteEdit> list)
    {
        std::erase_if(list, [this](const NoteEdit& n) { return !isActivePartNote(n.identity); });
        return list;
    };
    if (e.mods.isAltDown())
    {
        // A strum acts on the selected chord when the pressed note belongs to it, else on the notes
        // of the active part that start with the pressed note.
        std::vector<NoteEdit> chordNotes;
        if (isSelected(pressed->identity) && selection.size() >= 2) chordNotes = inActivePart(selectedNotes());
        else
            for (const auto& note : notes)
                if (isActivePartNote(note.identity) && std::abs(note.value.start - anchor.start) < chord::epsilon) chordNotes.push_back(note);
        if (chordNotes.size() < 2)
        {
            if (onStatus) onStatus("A strum needs a chord: two or more notes.");
            return true;
        }
        selection.clear();
        strumAnchor = chordNotes.front().value.start;
        for (const auto& note : chordNotes) { selection.push_back(note.identity); strumAnchor = std::min(strumAnchor, note.value.start); }
        primaryNote = pressed->identity;
        starting = chordNotes;
        gesture = Gesture::strum;
        selectionChanged();
        return true;
    }
    if (!isSelected(pressed->identity)) selection = { pressed->identity };
    primaryNote = pressed->identity;
    starting = inActivePart(selectedNotes());
    gesture = Gesture::build;
    selectionChanged();
    return true;
}

void PianoRoll::updateBuild(const juce::MouseEvent& e)
{
    ladderRoot = anchor;
    buildChromatic = e.mods.isShiftDown();
    const auto origin = session.editorOriginInBeats();
    const auto pointer = e.position.y < 0 ? 127 : pitchNear(e.position.y);
    buildSteps = chord::stepsReaching(anchor.pitch, pointer, session.scaleAt(origin + anchor.start), buildChromatic);
    built.clear();
    builtSource.clear();
    const auto existing = session.notes();
    for (const auto& source : starting)
        for (const auto pitch : chord::stackTones(source.value.pitch, buildSteps, session.scaleAt(origin + source.value.start), buildChromatic))
        {
            const auto same = [&](const NoteValue& v) { return v.pitch == pitch && std::abs(v.start - source.value.start) < chord::epsilon; };
            if (std::any_of(existing.begin(), existing.end(), [&](const NoteEdit& n) { return same(n.value); })
                || std::any_of(built.begin(), built.end(), same))
                continue;
            built.push_back({ source.value.start, source.value.duration, pitch, source.value.velocity });
            builtSource.push_back(source.value.pitch);
        }
    if (onReadout) onReadout(buildLadder());
    canvas->repaint();
}

juce::String PianoRoll::buildLadder() const
{
    if (gesture != Gesture::build && gesture != Gesture::draw && gesture != Gesture::paint) return {};
    if (buildSteps <= 0) return {};
    const auto scale = session.scaleAt(session.editorOriginInBeats() + ladderRoot.start);
    const auto tones = chord::stackTones(ladderRoot.pitch, buildSteps, scale, buildChromatic);
    if (tones.empty()) return {};
    std::vector<int> all { ladderRoot.pitch };
    all.insert(all.end(), tones.begin(), tones.end());
    juce::String text = buildChromatic ? chord::intervalName(tones.back() - ladderRoot.pitch) : chord::stepName(static_cast<int>(tones.size()));
    if (const auto found = chord::recognise(all))
    {
        text << juce::String::fromUTF8(" · ") << chord::name(*found, scale);
        if (const auto numeral = chord::numeral(*found, scale); numeral.isNotEmpty()) text << juce::String::fromUTF8(" · ") << numeral;
    }
    return text;
}

void PianoRoll::updateStrum(const juce::MouseEvent& e)
{
    if (starting.size() < 2) return;
    const auto dx = (e.position.x - down.x) / pixelsPerQuarter;
    const auto offset = std::abs(dx) / static_cast<double>(starting.size() - 1);
    std::vector<chord::StrumNote> notes;
    for (const auto& note : starting) notes.push_back({ note.value.start, note.value.start + note.value.duration, note.value.pitch });
    const auto starts = chord::strumStarts(notes, strumAnchor, offset, dx >= 0, 1.0 / 960.0);
    preview = starting;
    for (size_t i = 0; i < preview.size(); ++i)
    {
        preview[i].value.start = starts[i];
        preview[i].value.duration = notes[i].end - starts[i];
    }
    const auto origin = session.editorOriginInBeats();
    const auto ms = (session.secondsAtBeat(origin + strumAnchor + offset) - session.secondsAtBeat(origin + strumAnchor)) * 1000.0;
    if (onReadout) onReadout(juce::String(dx >= 0 ? "Up-strum: " : "Down-strum: ") + juce::String(juce::roundToInt(ms)) + " ms per note");
    selectionChanged();
}

void PianoRoll::paintBuild(juce::Graphics& g) const
{
    if (gesture != Gesture::build && built.empty()) return;
    g.setFont(style::font(style::metrics::small));
    for (size_t i = 0; i < built.size(); ++i)
    {
        const auto bounds = noteBounds(built[i]).reduced(0.5f, 1.0f);
        if (built[i].pitch == builtSource[i])
        {
            // A drawn root: the stroke's own transient note (track colour, white outline).
            g.setColour(partTrackColour());
            g.fillRoundedRectangle(bounds, style::metrics::controlRadius);
            g.setColour(style::colours::capLight);
            g.drawRoundedRectangle(bounds.reduced(0.75f), style::metrics::controlRadius, 1.5f);
            continue;
        }
        g.setColour(palette::accent);
        g.drawRoundedRectangle(bounds, style::metrics::controlRadius, 1.0f);
        g.drawText(chord::intervalName(built[i].pitch - builtSource[i]) + juce::String::fromUTF8(" · ") + style::pitchName(built[i].pitch),
                   juce::Rectangle<float>(bounds.getRight() + 6, bounds.getY() - 2, 90, bounds.getHeight() + 4),
                   juce::Justification::centredLeft, false);
    }
    // The ladder: each diatonic step with its chord, the one reached lit; chromatic, the interval reached.
    const auto scale = session.scaleAt(session.editorOriginInBeats() + ladderRoot.start);
    std::vector<juce::String> rows;
    int lit = -1;
    if (buildChromatic) { rows.push_back(buildLadder().isEmpty() ? juce::String("Drag up") : buildLadder()); lit = buildSteps > 0 ? 0 : -1; }
    else
        for (int step = 1; step <= chord::maximumDiatonicSteps; ++step)
        {
            const auto tones = chord::stackTones(ladderRoot.pitch, step, scale, false);
            if ((int) tones.size() < step) break;
            std::vector<int> all { ladderRoot.pitch };
            all.insert(all.end(), tones.begin(), tones.end());
            juce::String text = chord::stepName(step);
            if (const auto found = chord::recognise(all))
            {
                text << juce::String::fromUTF8(" · ") << chord::name(*found, scale);
                if (const auto numeral = chord::numeral(*found, scale); step == buildSteps && numeral.isNotEmpty())
                    text << juce::String::fromUTF8(" · ") << numeral;
            }
            rows.push_back(text);
            if (step == buildSteps) lit = step - 1;
        }
    const auto view = viewport->getViewArea();
    auto box = juce::Rectangle<int>(view.getRight() - 222, view.getY() + 10, 210, 16 + (int) rows.size() * 20);
    g.setColour(palette::background.withAlpha(0.9f));
    g.fillRoundedRectangle(box.toFloat(), 2.0f);
    g.setColour(palette::secondary);
    g.drawText(buildChromatic ? juce::String::fromUTF8("DRAG UP · semitones") : juce::String::fromUTF8("DRAG UP · thirds in ") + chord::scaleName(scale),
               box.removeFromTop(16).reduced(6, 0), juce::Justification::centredLeft, true);
    g.setFont(style::font(11.0f));
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto row = box.removeFromTop(20).reduced(4, 1);
        if (i == lit) { g.setColour(palette::content); g.fillRoundedRectangle(row.toFloat(), 2.0f); }
        g.setColour(i == lit ? palette::text : palette::secondary);
        g.drawText(rows[(size_t) i], row.reduced(4, 0), juce::Justification::centredLeft, true);
    }
}
}

namespace composer
{
void PianoRoll::syncFoldButton()
{
    static const char* names[] { "Off", "Scale", "Used" };
    foldButton.setButtonText(juce::String("Fold: ") + names[static_cast<int>(session.chordRollView().fold)] + juce::String::fromUTF8(" \xe2\x96\xbe"));
}
}

namespace composer
{
// D06.3 follow-up: Draw and Paint shape chords on their own notes. ⌃ (the setting's modifier) dragged
// up stacks steps on the drawn note (⇧ by semitone), ⌃⌥ dragged sideways strums; let go and Paint
// carries the same chord along the stroke, Draw lengthens it.
void PianoRoll::updateDrawnChord(const juce::MouseEvent& e)
{
    if (preview.empty()) return;
    drawModifierHeld = true;
    const auto& root = gesture == Gesture::draw ? preview.front().value : preview.back().value;
    ladderRoot = root;
    const auto origin = session.editorOriginInBeats();
    if (e.mods.isAltDown())
    {
        if (!strumRefX) strumRefX = e.position.x;
        const auto dx = (e.position.x - *strumRefX) / pixelsPerQuarter;
        drawStrumUp = dx >= 0;
        drawStrum = drawSteps > 0 ? std::abs(dx) / drawSteps : 0.0;
        const auto ms = (session.secondsAtBeat(origin + root.start + drawStrum) - session.secondsAtBeat(origin + root.start)) * 1000.0;
        if (onReadout) onReadout(juce::String(drawStrumUp ? "Up-strum: " : "Down-strum: ") + juce::String(juce::roundToInt(ms)) + " ms per note");
    }
    else
    {
        strumRefX.reset();
        buildChromatic = e.mods.isShiftDown();
        const auto pointer = e.position.y < 0 ? 127 : pitchNear(e.position.y);
        drawSteps = chord::stepsReaching(root.pitch, pointer, session.scaleAt(origin + root.start), buildChromatic);
    }
    buildSteps = drawSteps;
    refreshDrawnChords();
    if (!e.mods.isAltDown() && onReadout) onReadout(buildLadder());
}

void PianoRoll::leaveDrawnChordModifier(const juce::MouseEvent& e)
{
    if (!drawModifierHeld) return;
    drawModifierHeld = false;
    strumRefX.reset();
    // Paint goes on from the last root's pitch, wherever the pointer stands after shaping the chord.
    if (gesture == Gesture::paint && !preview.empty()) paintPitchShift = pitchNear(e.position.y) - preview.back().value.pitch;
}

void PianoRoll::refreshDrawnChords()
{
    built.clear();
    builtSource.clear();
    if ((gesture != Gesture::draw && gesture != Gesture::paint) || drawSteps <= 0) { if (canvas) canvas->repaint(); return; }
    const auto origin = session.editorOriginInBeats();
    for (const auto& note : preview)
    {
        const auto& root = note.value;
        std::vector<chord::StrumNote> chordNotes { { root.start, root.start + root.duration, root.pitch } };
        for (const auto pitch : chord::stackTones(root.pitch, drawSteps, session.scaleAt(origin + root.start), buildChromatic))
            chordNotes.push_back({ root.start, root.start + root.duration, pitch });
        auto starts = chord::strumStarts(chordNotes, root.start, drawStrum, drawStrumUp, 1.0 / 960.0);
        for (size_t i = 0; i < chordNotes.size(); ++i)
        {
            built.push_back({ starts[i], chordNotes[i].end - starts[i], chordNotes[i].pitch, root.velocity });
            builtSource.push_back(root.pitch);
        }
    }
    if (canvas) canvas->repaint();
}
}
