#pragma once
// Private to PianoRoll.cpp: the views inside the piano roll (canvas, keyboard, ruler, lanes, part column).
#include "PianoRoll.h"
#include "ChordLane.h"
#include "VelocityEntry.h"
#include "Playhead.h"
#include "TimelineRows.h"
#include "LocatorBand.h"
#include "MarkerLanes.h"
#include "AutomationLane.h"
#include "AutomationMenu.h"
#include "Commands.h"

namespace composer
{
namespace
{
juce::String pitchName(int pitch) { return juce::MidiMessage::getMidiNoteName(pitch, true, true, 4); }
}

struct PianoRoll::ScrollingViewport : juce::Viewport
{
    explicit ScrollingViewport(PianoRoll& p) : owner(p) {}
    void visibleAreaChanged(const juce::Rectangle<int>&) override { owner.repaintAll(); if (owner.onViewChanged) owner.onViewChanged(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (owner.scrollBars && owner.scrollBars->wheel(e, wheel)) return;
        if (owner.timelineLock && owner.onTimelineScroll && wheel.deltaX != 0.0f)
        {
            // D121: the time axis belongs to the arrangement; the pitch axis stays here.
            owner.onTimelineScroll(-wheel.deltaX * 224.0);
            auto vertical = wheel;
            vertical.deltaX = 0.0f;
            if (vertical.deltaY != 0.0f) juce::Viewport::mouseWheelMove(e, vertical);
            return;
        }
        juce::Viewport::mouseWheelMove(e, wheel);
    }
    PianoRoll& owner;
};

struct PianoRoll::Canvas : juce::Component
{
    explicit Canvas(PianoRoll& p) : owner(p)
    {
        setWantsKeyboardFocus(true);
        setTitle("Piano roll");
        setDescription("N adds a note. Tab cycles notes. Arrows move the selection. Delete removes. Shift extends the selection.");
        setMouseCursor(style::toolCursor(owner.currentToolIcon()));
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }
    void paint(juce::Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        // Rows carry the pitch class: thanks to the kit, a white key's row is the lighter surface and a
        // black key's row stays on the canvas. The keybed is a piano, so the rows cannot follow its key
        // edges; this tint is what tells the composer which key a row belongs to.
        if (owner.rowCount() == 128) style::paintPitchRows(g, { 0, 0, getWidth(), 128 * owner.rowHeight }, 0, 127, owner.rowHeight);
        else style::paintPitchRows(g, { 0, 0, getWidth(), owner.rowCount() * owner.rowHeight }, owner.rowPitches, owner.rowHeight);
        // D43: bar lines come from the document's meter map and from the part's position in it, so
        // 3/4, 6/8 and a meter change inside one part all land where the ruler says they do.
        const auto partStart = owner.session.editorOriginInBeats();
        const auto shift = owner.displayShiftInBeats();
        const auto project = [partStart, shift](double canvasBeat) { return canvasBeat - shift + partStart; };
        const auto canvas = [partStart, shift](double projectBeat) { return projectBeat + shift - partStart; };
        // D06.3: rows outside the scale in force, segment by segment along the scale changes: a faint
        // red tint and a 3-pixel red edge at the segment's visible left (revised 2026-11-13, option C).
        if (owner.session.chordRollView().scaleRows)
        {
            std::vector<std::pair<double, chord::Scale>> segments { { 0.0, owner.session.scaleAt(0.0) } };
            for (const auto& change : owner.session.scaleChanges())
                if (change.start > chord::epsilon) segments.push_back({ change.start, change.scale });
            const int firstRow = std::max(0, clip.getY() / owner.rowHeight);
            const int lastRow = std::min(owner.rowCount() - 1, clip.getBottom() / owner.rowHeight);
            const auto tint = style::colours::outOfScale.withAlpha(0.05f);
            const auto visibleLeft = (float) owner.viewport->getViewPositionX();
            for (size_t i = 0; i < segments.size(); ++i)
            {
                const auto start = std::max(visibleLeft, (float) (canvas(segments[i].first) * owner.pixelsPerQuarter));
                const auto end = i + 1 < segments.size() ? (float) (canvas(segments[i + 1].first) * owner.pixelsPerQuarter) : (float) getWidth();
                const auto left = std::max((float) clip.getX(), start);
                const auto right = std::min((float) clip.getRight(), end);
                if (right <= left) continue;
                const auto edgeRight = std::min(right, std::min(end, start + 3.0f));
                for (int row = firstRow; row <= lastRow; ++row)
                    if (!chord::inScale(segments[i].second, owner.rowPitches[(size_t) row]))
                    {
                        const auto y = (float) (row * owner.rowHeight);
                        g.setColour(tint);
                        g.fillRect(left, y, right - left, (float) owner.rowHeight);
                        if (edgeRight > left)
                        {
                            g.setColour(style::colours::outOfScale);
                            g.fillRect(left, y + 1.0f, edgeRight - left, (float) owner.rowHeight - 2.0f);
                        }
                    }
            }
        }
        // D39: grid lines restart at every bar; a grid finer than 4 px is left undrawn but still snaps.
        const auto step = owner.gridStep();
        if (step <= 0 || step * owner.pixelsPerQuarter >= 4)
        {
            g.setColour(palette::rollGrid);
            const auto lastBeat = owner.timelineLock
                ? (clip.getRight() / owner.pixelsPerQuarter + 1.0)
                : std::min(owner.displayLengthInBeats(), clip.getRight() / owner.pixelsPerQuarter + 1.0);
            // From a pixel before the clip: a line just left of it rounds onto its first column, which a playhead
            // strip would otherwise repaint without the line.
            for (const auto beat : owner.session.gridLines(project(std::max(0.0, (clip.getX() - 1) / owner.pixelsPerQuarter)),
                                                           project(lastBeat), owner.pixelsPerQuarter))
                g.drawVerticalLine(juce::roundToInt(canvas(beat) * owner.pixelsPerQuarter),
                                   static_cast<float>(clip.getY()), static_cast<float>(clip.getBottom()));
        }
        const auto bars = meter::thinned(owner.session.barsInRange(project(clip.getX() / owner.pixelsPerQuarter) - 1.0,
                                                                   project(clip.getRight() / owner.pixelsPerQuarter) + 1.0),
                                         owner.pixelsPerQuarter, 24);
        g.setColour(palette::rollBarLine);
        for (const auto& bar : bars)
            g.drawVerticalLine(juce::roundToInt(canvas(bar.start) * owner.pixelsPerQuarter),
                               static_cast<float>(clip.getY()), static_cast<float>(clip.getBottom()));
        // D45: every marker is a thin line across the grid; the ruler names it.
        for (const auto& m : owner.session.markers())
        {
            g.setColour(MarkerLanes::colourOf(owner.session, m).withAlpha(0.8f));
            g.drawVerticalLine(juce::roundToInt(canvas(m.start) * owner.pixelsPerQuarter),
                               static_cast<float>(clip.getY()), static_cast<float>(clip.getBottom()));
        }
        // D34: the part boundary stays visible beyond the last bar line, and turns accent while
        // the ruler handle is being dragged.
        const auto partEndX = static_cast<float>((owner.partEndInBeats() + shift) * owner.pixelsPerQuarter);
        if (partEndX >= static_cast<float>(clip.getX()) && partEndX <= static_cast<float>(clip.getRight()))
        {
            g.setColour(owner.isPartResizing() ? palette::accent : palette::barLine);
            g.drawVerticalLine(juce::roundToInt(partEndX), static_cast<float>(clip.getY()),
                               static_cast<float>(clip.getBottom()));
        }
        // D46: ghost parts are dimmed, read-only reference under the editable notes.
        for (const auto& note : owner.session.ghostNotes())
        {
            const auto bounds = owner.noteBounds(note.value).reduced(0.5f, 1.0f);
            if (!bounds.intersects(clip.toFloat())) continue;
            g.setColour(owner.session.trackColour(owner.session.partOfNote(note.identity).getParent()).withAlpha(0.22f));
            g.fillRoundedRectangle(bounds, style::metrics::controlRadius);
        }
        auto notes = owner.visibleNotes();
        const auto partColour = owner.partTrackColour();
        // UI09: notes displaced by a move drag lift: they paint last, over one shared shadow.
        const bool lifting = owner.gesture == Gesture::move && owner.preview.size() == owner.starting.size()
            && !std::equal(owner.preview.begin(), owner.preview.end(), owner.starting.begin(),
                           [](const auto& a, const auto& b) { return a.value.start == b.value.start && a.value.pitch == b.value.pitch; });
        const auto isLifted = [&](const NoteEdit& note)
        {
            return lifting && note.identity.isValid() && std::any_of(owner.preview.begin(), owner.preview.end(),
                                                                     [&](const auto& p) { return p.identity == note.identity; });
        };
        // D156: the copies of a drag follow the notes of the parts; they alone are outlined and lifted.
        const bool copying = owner.gesture == Gesture::copy;
        const auto firstLifted = copying ? notes.end() - static_cast<std::ptrdiff_t>(std::min(notes.size(), owner.preview.size()))
                                         : std::stable_partition(notes.begin(), notes.end(), [&](const auto& n) { return !isLifted(n); });
        // D59.3b: the range of each note's track (its first Range Guard), looked up once per track.
        std::vector<std::pair<juce::ValueTree, std::optional<std::pair<int, int>>>> ranges;
        const auto outOfRange = [&](const auto& note)
        {
            const auto part = note.identity.isValid() ? owner.session.partOfNote(note.identity) : owner.session.selectedPart();
            const auto track = part.isValid() ? part.getParent() : juce::ValueTree();
            auto found = std::find_if(ranges.begin(), ranges.end(), [&](const auto& entry) { return entry.first == track; });
            if (found == ranges.end()) found = ranges.insert(ranges.end(), { track, track.isValid() ? owner.session.instrumentRange(track) : std::nullopt });
            return found->second && (note.value.pitch < found->second->first || note.value.pitch > found->second->second);
        };
        // A note's colour is its part's: looked up once per part a paint shows, never per note.
        std::vector<std::pair<juce::ValueTree, juce::Colour>> partColours;
        const auto colourOf = [&](const juce::ValueTree& identity)
        {
            const auto part = identity.isValid() ? owner.session.partOfNote(identity) : juce::ValueTree();
            for (const auto& [known, colour] : partColours) if (known == part) return colour;
            return partColours.emplace_back(part, owner.noteColour(identity)).second;
        };
        for (auto it = notes.begin(); it != notes.end(); ++it)
        {
            const auto& note = *it;
            if (it == firstLifted)
            {
                juce::Path lifted;
                for (auto l = firstLifted; l != notes.end(); ++l)
                    lifted.addRoundedRectangle(owner.noteBounds(l->value).reduced(0.5f, 1.0f), style::metrics::controlRadius);
                style::paintLiftShadow(g, lifted);
            }
            auto bounds = owner.noteBounds(note.value).reduced(0.5f, 1.0f);
            if (!bounds.intersects(clip.toFloat())) continue;
            const auto noteColour = colourOf(note.identity);
            // UI13: a note an edit just added grows in from 60 % as it fades in.
            const float arrival = owner.arrivalOf(note.value, noteColour);
            struct Layer { juce::Graphics& g; bool on; ~Layer() { if (on) g.endTransparencyLayer(); } } layer { g, arrival < 1.0f };
            if (layer.on)
            {
                g.beginTransparencyLayer(arrival);
                bounds = bounds.withSizeKeepingCentre(bounds.getWidth() * (0.6f + 0.4f * arrival), bounds.getHeight() * (0.6f + 0.4f * arrival));
            }
            // Every note keeps its part's track colour; selected and transient notes add a white
            // outline (composer, 2026-11-13: no red selection). Only the primary selected note carries
            // the two handles.
            const bool selected = note.identity.isValid() && (copying ? it >= firstLifted : owner.isSelected(note.identity));
            const bool primary = selected && note.identity == owner.primaryNote;
            if (note.identity.isValid() && owner.isEraseTarget(note.identity))
            {
                // Erase shows the notes that the stroke will remove once the pointer is released.
                g.setColour(noteColour.withAlpha(0.3f));
                g.fillRoundedRectangle(bounds, style::metrics::controlRadius);
                g.setColour(palette::danger);
                g.drawRoundedRectangle(bounds, style::metrics::controlRadius, 1.0f);
                continue;
            }
            const bool outlined = !note.identity.isValid() || selected;
            auto fill = noteColour;
            // D66 addition: a note of the edited take that the comp does not play is dimmed (selected: 50 %).
            if (note.identity.isValid() && !owner.session.notePlays(note.identity)) fill = fill.withMultipliedAlpha(selected ? 0.5f : 0.35f);
            const auto fg = foregroundOn(fill.isOpaque() ? fill : palette::surface.interpolatedWith(fill.withAlpha(1.0f), fill.getFloatAlpha()));
            g.setColour(fill);
            g.fillRoundedRectangle(bounds, style::metrics::controlRadius);
            if (outlined)
            {
                g.setColour(style::colours::capLight);
                g.drawRoundedRectangle(bounds.reduced(0.75f), style::metrics::controlRadius, 1.5f);
            }
            if (outOfRange(note))
            {
                // Outside the instrument's range (Range Guard): a dashed danger edge over the fill.
                juce::Path edge, dashed;
                edge.addRoundedRectangle(bounds.reduced(0.75f), style::metrics::controlRadius);
                const float dashes[] { 3.0f, 2.0f };
                juce::PathStrokeType(1.5f).createDashedStroke(dashed, edge, dashes, 2);
                g.setColour(palette::danger);
                g.fillPath(dashed);
            }
            if (bounds.getWidth() > 30)
            {
                g.setColour(fg);
                g.setFont(11.0f);
                g.drawText(pitchName(note.value.pitch), bounds.reduced(4, 0), juce::Justification::centredLeft, false);
            }
            if (primary)
            {
                // Both ends promise the same gesture: move the edge, keep the opposite one fixed.
                g.setColour(fg.withAlpha(0.9f));
                g.fillRect(bounds.getX() + 2.5f, bounds.getY() + 3, 1.5f, bounds.getHeight() - 6);
                g.fillRect(bounds.getRight() - 4, bounds.getY() + 3, 1.5f, bounds.getHeight() - 6);
            }
        }
        // UI13: notes an edit removed fade out and shrink where they were.
        if (owner.leavingFade && owner.leavingFade->moving())
        {
            const float left = owner.leavingFade->value();
            for (const auto& gone : owner.leavingNotes)
            {
                auto bounds = owner.noteBounds({ gone.start, gone.duration, gone.pitch, 0 }).reduced(0.5f, 1.0f);
                if (!bounds.intersects(clip.toFloat())) continue;
                bounds = bounds.withSizeKeepingCentre(bounds.getWidth() * (0.6f + 0.4f * left), bounds.getHeight() * (0.6f + 0.4f * left));
                g.setColour(juce::Colour(gone.colour).withMultipliedAlpha(left));
                g.fillRoundedRectangle(bounds, style::metrics::controlRadius);
            }
        }
        if (owner.ghost)
        {
            auto bounds = owner.noteBounds(*owner.ghost).reduced(0.5f, 1.0f);
            if (bounds.intersects(clip.toFloat()))
                style::paintNote(g, bounds, partColour, style::NoteState::ghost,
                                 pitchName(owner.ghost->pitch));
        }
        owner.paintBuild(g);
        if (notes.empty() && !owner.ghost)
        {
            const auto area = owner.viewport->getViewArea().reduced(12);
            const auto title = style::font(style::metrics::heading).boldened();
            const juce::String hint = "Write the first note";
            if (area.getWidth() >= juce::GlyphArrangement::getStringWidthInt(title, hint) && area.getHeight() >= 24)
            {
                const bool details = area.getWidth() >= 220 && area.getHeight() >= 64;
                auto block = area.withSizeKeepingCentre(area.getWidth(), details ? 60 : 24);
                g.setColour(palette::text);
                g.setFont(title);
                g.drawText(hint, block.removeFromTop(24), juce::Justification::centred);
                if (details)
                {
                    g.setColour(palette::secondary);
                    g.setFont(style::font());
                    g.drawFittedText("Click the grid to insert a note. Drag to move or lengthen it.", block,
                                     juce::Justification::centred, 2, 1.0f);
                }
            }
        }
        if (owner.tool == Tool::cut)
        {
            if (owner.gesture == Gesture::cut) owner.paintCuts(g, owner.cutTargets, owner.cutBeats);
            else if (owner.pointerInside && owner.gesture == Gesture::none)
                owner.paintCuts(g, owner.cutTargetsAt(owner.pointerInCanvas),
                                { owner.cutBeatAt(owner.pointerInCanvas.x, owner.pointerAlt) });
        }
        if (owner.gesture == Gesture::marquee)
        {
            composer::style::paintRangeOverlay(g, owner.marquee, true);
        }
        if (hasKeyboardFocus(false))
        {
            g.setColour(palette::accent);
            g.drawRect(owner.viewport->getViewArea().reduced(1), 1);
        }
    }
    void focusGained(juce::Component::FocusChangeType) override { owner.leaveArticulations(); repaint(); }
    void focusLost(juce::Component::FocusChangeType) override { repaint(); }
    bool keyPressed(const juce::KeyPress& key) override { return owner.handleKey(key); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.focusRegionLane(-1); // a press on the notes takes the edit keys back from any lane
        // D06.3: ⌃ (the setting's modifier) on a note builds a chord, with ⌥ strums one. On macOS a
        // Control-click is also a popup-menu click, so this is decided first.
        if (owner.chordModifier(e.mods) && owner.beginChordGesture(e)) { grabKeyboardFocus(); return; }
        // With Draw or Paint a modified press on empty grid starts the stroke: the chord follows in the drag.
        const bool quick = owner.quickModifier(e.mods) && e.mods.isLeftButtonDown(); // D156
        const bool chordStroke = owner.chordModifier(e.mods) && (owner.tool == Tool::draw || owner.tool == Tool::paint);
        if (e.mods.isPopupMenu() && !chordStroke && !quick) { owner.popupNoteMenu(e); return; }
        if (isShowing()) grabKeyboardFocus();
        owner.cancelGesture();
        owner.down = e.position;
        if (owner.tool == Tool::erase)
        {
            owner.collectErase(e, true);
            return;
        }
        if (owner.tool == Tool::cut)
        {
            owner.beginCut(e);
            return;
        }
        if (owner.tool == Tool::glue)
        {
            owner.glueNoteAt(e.position);
            return;
        }
        auto notes = owner.session.notes();
        for (auto it = notes.rbegin(); it != notes.rend(); ++it)
        {
            const auto bounds = owner.noteBounds(it->value);
            if (!bounds.contains(e.position)) continue;
            // D46: a note of another shown part hands it the active role; the selection survives.
            if (const auto part = owner.session.partOfNote(it->identity); part.isValid() && part != owner.session.selectedPart())
            {
                const auto kept = owner.selection;
                const auto primary = owner.primaryNote;
                owner.activatePart(part);
                owner.selection = kept;
                owner.primaryNote = primary;
            }
            if (quick)
            {
                // D156: a drag copies the note, or the selection it belongs to; a click toggles it on release.
                const bool selected = owner.isSelected(it->identity);
                owner.anchor = it->value;
                owner.copyPressed = it->identity;
                owner.starting = selected ? owner.selectedNotes() : std::vector<NoteEdit> { *it };
                owner.gesture = Gesture::copy;
                setMouseCursor(juce::MouseCursor::CopyingCursor);
                owner.clearGhost();
                if (!selected) owner.previewNotes(owner.starting);
                return;
            }
            if (e.mods.isShiftDown() && owner.isSelected(it->identity))
            {
                std::erase(owner.selection, it->identity);
                if (owner.primaryNote == it->identity) owner.primaryNote = {};
                owner.selectionChanged();
                return;
            }
            if (!owner.isSelected(it->identity))
            {
                if (!e.mods.isShiftDown()) owner.selection.clear();
                owner.selection.push_back(it->identity);
            }
            owner.anchor = it->value;
            owner.primaryNote = it->identity;
            owner.starting = owner.selectedNotes();
            const auto handle = std::min(7.0f, bounds.getWidth() * 0.4f);
            if (e.position.x <= bounds.getX() + handle) owner.gesture = Gesture::resizeStart;
            else if (e.position.x >= bounds.getRight() - handle) owner.gesture = Gesture::resize;
            else owner.gesture = Gesture::move;
            owner.selectionChanged();
            owner.previewNotes(owner.starting);
            return;
        }
        if (owner.tool == Tool::paint && !e.mods.isShiftDown())
            owner.beginPaint(e);
        else if ((owner.tool == Tool::draw || quick) && !e.mods.isShiftDown())
        {
            setMouseCursor(style::toolCursor(style::Icon::draw));
            owner.beginDraw(e);
        }
        else
        {
            owner.marqueeBase = e.mods.isShiftDown() ? owner.selection : std::vector<juce::ValueTree>{};
            owner.selection = owner.marqueeBase;
            owner.marquee = {};
            owner.gesture = Gesture::marquee;
            owner.selectionChanged();
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (owner.gesture == Gesture::marquee) owner.beginDraw(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        owner.setHoverPitch(owner.pitchAtRow(e.position.y));
        if (owner.gesture == Gesture::erase) { owner.collectErase(e, false); return; }
        // D06.3 follow-up: inside a Draw or Paint stroke the modifier shapes a chord on the drawn note(s).
        if ((owner.gesture == Gesture::draw || owner.gesture == Gesture::paint) && owner.chordModifier(e.mods))
        { owner.updateDrawnChord(e); return; }
        owner.leaveDrawnChordModifier(e);
        if (owner.gesture == Gesture::paint) { owner.extendPaint(e); owner.refreshDrawnChords(); return; }
        if (owner.gesture == Gesture::cut) { owner.extendCut(e); return; }
        if (owner.gesture == Gesture::build) { owner.updateBuild(e); return; }
        if (owner.gesture == Gesture::strum) { owner.updateStrum(e); return; }
        const auto dx = (e.position.x - owner.down.x) / owner.pixelsPerQuarter;
        switch (owner.gesture)
        {
            case Gesture::copy:
                if (!owner.copyMoved && e.position.getDistanceFrom(owner.down) <= 2.0f) return;
                owner.copyMoved = true;
                [[fallthrough]];
            case Gesture::move:
                owner.preview = movedNotes(owner.starting, owner.session.editorLengthInBeats(),
                    owner.quantise(owner.anchor.start + dx, e.mods.isAltDown()) - owner.anchor.start,
                    owner.pitchRowsAbove(owner.anchor.pitch, juce::roundToInt((owner.down.y - e.position.y) / owner.rowHeight)) - owner.anchor.pitch,
                    owner.session.editorOriginInBeats());
                owner.previewNotes(owner.preview);
                break;
            case Gesture::resize:
                owner.preview = resizedNotes(owner.starting, owner.session.editorLengthInBeats(),
                    owner.quantise(owner.anchor.start + owner.anchor.duration + dx, e.mods.isAltDown())
                        - owner.anchor.start - owner.anchor.duration);
                break;
            case Gesture::resizeStart:
                owner.preview = resizedNotesFromStart(owner.starting, owner.session.editorLengthInBeats(),
                    owner.quantise(owner.anchor.start + dx, e.mods.isAltDown()) - owner.anchor.start,
                    owner.session.editorOriginInBeats());
                break;
            case Gesture::draw:
                owner.preview.front().value.duration = std::clamp(
                    owner.quantise(e.position.x / owner.pixelsPerQuarter - owner.displayShiftInBeats(), e.mods.isAltDown()) - owner.anchor.start,
                    1.0 / 960.0, owner.session.editorLengthInBeats() - owner.anchor.start);
                owner.refreshDrawnChords();
                break;
            case Gesture::marquee:
                owner.marquee = juce::Rectangle<float>(owner.down, e.position);
                owner.selection = owner.marqueeBase;
                for (const auto& note : owner.session.notes())
                    if (owner.noteBounds(note.value).intersects(owner.marquee) && !owner.isSelected(note.identity))
                        owner.selection.push_back(note.identity);
                break;
            default: return;
        }
        owner.selectionChanged();
        auto point = e.getEventRelativeTo(owner.viewport.get()).position;
        owner.viewport->autoScroll(juce::roundToInt(point.x), juce::roundToInt(point.y), 20, 8);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        owner.commitGesture();
        hover(e.position, e.mods.withoutMouseButtons());
    }
    void mouseExit(const juce::MouseEvent& e) override
    {
        owner.pointerInside = false;
        owner.pointerAlt = e.mods.isAltDown();
        owner.clearGhost();
        owner.setHoverPitch(-1);
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        owner.pointerInside = true;
        owner.setHoverPitch(owner.pitchAtRow(e.position.y));
        hover(e.position, e.mods);
    }
    // D156: the modifier shows what it will do as soon as it is held, without waiting for the pointer to move.
    void modifierKeysChanged(const juce::ModifierKeys& mods) override
    {
        if (owner.pointerInside && owner.gesture == Gesture::none) hover(owner.pointerInCanvas, mods);
        juce::Component::modifierKeysChanged(mods);
    }
    void hover(juce::Point<float> position, juce::ModifierKeys mods)
    {
        const bool quick = owner.quickModifier(mods);
        owner.pointerInCanvas = position;
        owner.pointerAlt = mods.isAltDown();
        owner.pointerDraws = quick && !mods.isShiftDown();
        owner.updateGhost(position);
        bool resize = false, over = false;
        for (const auto& note : owner.session.notes())
        {
            const auto bounds = owner.noteBounds(note.value);
            if (!bounds.contains(position)) continue;
            over = true;
            const auto handle = std::min(7.0f, bounds.getWidth() * 0.4f);
            resize |= position.x <= bounds.getX() + handle
                   || position.x >= bounds.getRight() - handle;
        }
        if (quick && (over || owner.pointerDraws))
        {
            setMouseCursor(over ? juce::MouseCursor(juce::MouseCursor::CopyingCursor) : style::toolCursor(style::Icon::draw));
            return;
        }
        // The armed tool owns the pointer; either resize handle still wins, except for Erase, which
        // removes the note it is over instead of resizing it.
        resize = resize && owner.tool != Tool::erase && owner.tool != Tool::cut;
        setMouseCursor(resize ? juce::MouseCursor::LeftRightResizeCursor
                              : style::toolCursor(owner.currentToolIcon()));
    }
    PianoRoll& owner;
};

// UI11: a note scrolled out of view leaves a 3-pixel tick on that edge of the grid, in its track colour: at the
// note's x and length on the top and bottom edges, at its pitch row on the left and right. Display only: it
// never takes a click. A note out of view on both axes, and a note Fold hides, leave no tick.
struct PianoRoll::HiddenNotes : juce::Component
{
    explicit HiddenNotes(PianoRoll& p) : owner(p) { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics& g) override
    {
        if (!owner.viewport) return;
        constexpr float thickness = 3.0f;
        const auto view = owner.viewport->getViewArea().toFloat();
        const auto width = static_cast<float>(getWidth()), height = static_cast<float>(getHeight());
        g.setColour(owner.partTrackColour());
        for (const auto& note : owner.visibleNotes())
        {
            if (owner.pitchRows[static_cast<size_t>(juce::jlimit(0, 127, note.value.pitch))] < 0) continue;
            const auto b = owner.noteBounds(note.value);
            const bool above = b.getBottom() <= view.getY(), below = b.getY() >= view.getBottom();
            const bool before = b.getRight() <= view.getX(), after = b.getX() >= view.getRight();
            if ((above || below) && !(before || after))
            {
                const auto left = std::max(b.getX(), view.getX()) - view.getX(), right = std::min(b.getRight(), view.getRight()) - view.getX();
                g.fillRoundedRectangle(left, above ? 0.0f : height - thickness, right - left, thickness, 1.0f);
            }
            else if (before != after && !(above || below))
            {
                const auto top = std::max(b.getY(), view.getY()) - view.getY(), bottom = std::min(b.getBottom(), view.getBottom()) - view.getY();
                g.fillRoundedRectangle(before ? 0.0f : width - thickness, top, thickness, bottom - top, 1.0f);
            }
        }
    }
    PianoRoll& owner;
};

struct PianoRoll::Keyboard : juce::Component
{
    explicit Keyboard(PianoRoll& p) : owner(p)
    {
        setTitle("MIDI pitches");
        setDescription("Click a key to hear it on the selected track. Louder on the left, softer on the right.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void paint(juce::Graphics& g) override
    {
        // Piano-key keybed from the shared kit. A key whose pitch is sounding keeps its key
        // geometry and takes the part's track colour, so live input and playback read alike; the
        // pitch under the pointer gets its own weaker cue.
        const auto area = juce::Rectangle<int>(0, -owner.viewport->getViewPositionY(), getWidth(),
                                              owner.rowCount() * owner.rowHeight);
        if (owner.rowCount() == 128)
            composer::style::paintKeybed(g, area, 0, 127, owner.rowHeight, owner.sounding, owner.partTrackColour(),
                                         owner.hoverPitch);
        else
            composer::style::paintKeyRows(g, area, owner.rowPitches, owner.rowHeight, owner.sounding, owner.partTrackColour(),
                                          owner.hoverPitch);
        // D06.3: every in-scale key carries a mark: the scale in force at the playhead.
        if (owner.session.chordRollView().scaleRows)
        {
            const auto scale = owner.session.scaleAt(owner.session.editorOriginInBeats() + std::max(0.0, owner.playheadBeat));
            for (int row = 0; row < owner.rowCount(); ++row)
                if (chord::inScale(scale, owner.rowPitches[(size_t) row]))
                    style::paintScaleMark(g, { area.getX(), area.getY() + row * owner.rowHeight, area.getWidth(), owner.rowHeight });
        }
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu()) return;
        held = true;
        owner.auditionKeyAt(e.position);
    }
    // Dragging across the keys retriggers the key it crosses, like a glissando; dragging off the keys
    // releases the note so nothing can hang.
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (held) owner.auditionKeyAt(e.position);
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        held = false;
        owner.endAudition();
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        if (held) owner.endAudition();
    }
    // The wheel over the keys scrolls the pitch rows (and ⌘-zooms) like the grid, never sideways.
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        auto vertical = wheel;
        if (!e.mods.isCommandDown()) vertical.deltaX = 0.0f; // ⌘⇧ zoom may arrive as a horizontal delta
        owner.viewport->mouseWheelMove(e.getEventRelativeTo(owner.viewport.get()), vertical);
    }
    PianoRoll& owner;
    bool held = false;
};

struct PianoRoll::Ruler : juce::Component
{
    explicit Ruler(PianoRoll& p) : owner(p)
    {
        setTitle("Bars and grid; the current bar is written left of the ruler");
        setDescription("Click or drag to move the playhead. Drag the part end handle to resize the part. "
                       "In the Loop and Punch rows drag to draw a range, its body to move it and an edge to resize it; "
                       "in the Project row drag the start or end. Alt bypasses the grid; Escape cancels.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    bool nearPartEnd(float x) const
    {
        if (owner.session.editorLengthInBeats() <= 0) return false;
        const auto end = static_cast<float>((owner.partEndInBeats() + owner.displayShiftInBeats()) * owner.pixelsPerQuarter
                                          - owner.viewport->getViewPositionX());
        return end >= -3.0f && end <= static_cast<float>(getWidth()) + 3.0f && std::abs(x - end) <= 6.0f;
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (owner.onRulerMenu) owner.onRulerMenu(e.getScreenPosition()); return; }
        if (!e.mods.isLeftButtonDown()) return;
        scrubbing = false;
        // D90: the locator band is the ruler's bottom; it never scrubs.
        if (const int y = juce::roundToInt(e.position.y) - owner.locatorTop(); y >= 0)
        {
            locatorGesture = locatorBand::begin(owner.session, y, e.position.x, beatAt(e.position.x), xOf());
            return;
        }
        if (nearPartEnd(e.position.x)) { owner.beginPartResize(e.position.x); return; }
        // D45: a marker label locates to its marker; the markers themselves are edited in the arrangement.
        // D06.3: a chord in the chord band locates to its start the same way.
        // A drag carries it into the grid, written as notes (D06.3 follow-up).
        if (const int y = juce::roundToInt(e.position.y) - owner.chordRowTop(); y >= 0 && y < owner.locatorTop() - owner.chordRowTop())
            if (const auto pressed = chord::at(owner.bandChords, beatAt(e.position.x)))
            {
                bandPress = pressed;
                bandDown = e.position;
                return;
            }
        for (const auto& [box, beat] : markerLabels)
            if (box.contains(e.position))
            {
                const auto result = owner.session.seek(beat);
                if (result.failed()) { if (owner.onStatus) owner.onStatus(result.getErrorMessage()); }
                else if (owner.onSeek) owner.onSeek();
                return;
            }
        scrubbing = true;
        scrubTo(e.position.x, true);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (bandPress)
        {
            if (e.position.getDistanceFrom(bandDown) < 5.0f) return;
            const auto pressed = *std::exchange(bandPress, std::nullopt);
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                container->startDragging(ChordLane::dragDescription({ pressed.id }, beatAt(bandDown.x) - pressed.start), this,
                                         ChordLane::dragChip(chord::name(pressed.chord, owner.session.scaleAt(pressed.start))), false);
            return;
        }
        if (locatorGesture)
        {
            locatorBand::update(*locatorGesture, beatAt(e.position.x), [this, alt = e.mods.isAltDown()](double beat)
            { return alt ? beat : owner.session.snapToGrid(beat, owner.pixelsPerQuarter); });
            repaint();
            return;
        }
        if (owner.isPartResizing()) { owner.updatePartResize(e.position.x, e.mods.isAltDown()); return; }
        if (scrubbing) scrubTo(e.position.x, false);
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (bandPress)
        {
            const auto pressed = *std::exchange(bandPress, std::nullopt);
            const auto result = owner.session.seek(pressed.start);
            if (result.failed()) { if (owner.onStatus) owner.onStatus(result.getErrorMessage()); }
            else if (owner.onSeek) owner.onSeek();
            return;
        }
        if (locatorGesture)
        {
            const auto gesture = *locatorGesture;
            locatorGesture.reset();
            repaint();
            if (gesture.moved) owner.report(locatorBand::commit(owner.session, gesture));
            if (owner.onLocatorsChanged) owner.onLocatorsChanged();
            return;
        }
        if (owner.isPartResizing()) { owner.commitPartResize(); return; }
        scrubbing = false;
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        if (const int y = juce::roundToInt(e.position.y) - owner.locatorTop(); y >= 0)
        {
            setMouseCursor(locatorBand::cursor(owner.session, y, e.position.x, xOf()));
            return;
        }
        setMouseCursor(nearPartEnd(e.position.x) ? juce::MouseCursor::LeftRightResizeCursor
                                                 : juce::MouseCursor::PointingHandCursor);
    }
    // D90: project beats on this ruler; the canvas is the selected part's local time.
    double canvasOffset() const { return owner.displayShiftInBeats() - owner.session.editorOriginInBeats(); }
    double beatAt(float x) const
    {
        return std::max(0.0, (x + owner.viewport->getViewPositionX()) / owner.pixelsPerQuarter - canvasOffset());
    }
    locatorBand::XOf xOf() const
    {
        return [this](double beat)
        { return static_cast<float>((beat + canvasOffset()) * owner.pixelsPerQuarter - owner.viewport->getViewPositionX()); };
    }
    void cancelLocator() { if (locatorGesture) { locatorGesture.reset(); repaint(); } }
    std::optional<locatorBand::Gesture> locatorGesture;
    void scrubTo(float x, bool press)
    {
        const auto localBeat = std::clamp((x + owner.viewport->getViewPositionX()) / owner.pixelsPerQuarter,
                                          0.0, owner.session.editorLengthInBeats());
        const auto result = press ? owner.session.seekInSelectedPart(localBeat)
                                 : owner.session.scrubInSelectedPart(localBeat);
        if (result.failed()) { if (owner.onStatus) owner.onStatus(result.getErrorMessage()); }
        else if (owner.onSeek) owner.onSeek();
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        const auto offset = owner.viewport->getViewPositionX();
        const auto partStart = owner.session.editorOriginInBeats();
        const auto shift = owner.displayShiftInBeats();
        const auto project = [partStart, shift](double canvasBeat) { return canvasBeat - shift + partStart; };
        const auto canvas = [partStart, shift](double projectBeat) { return projectBeat + shift - partStart; };
        const auto changes = owner.session.timeSignatures();
        // D43: bar numbers follow the meter map; a bar that starts a change also shows that meter.
        const auto bars = meter::thinned(owner.session.barsInRange(project(offset / owner.pixelsPerQuarter) - 1.0,
                                                                   project((offset + getWidth()) / owner.pixelsPerQuarter) + 1.0),
                                         owner.pixelsPerQuarter, 40);
        g.setColour(palette::secondary);
        g.setFont(13.0f);
        for (const auto& row : timelineRows::layout(owner.session.rulerRows(), rulerBase))
        {
            if (row.format != timecode::Format::bars) continue;
            for (const auto& bar : bars)
            {
                const int x = juce::roundToInt(canvas(bar.start) * owner.pixelsPerQuarter) - offset;
                const bool startsChange = std::any_of(changes.begin(), changes.end(), [&bar](const meter::Change& change)
                { return std::abs(change.startBeat - bar.start) < 1.0e-6; });
                auto label = juce::String(bar.number);
                if (startsChange) label += "  " + juce::String(bar.numerator) + "/" + juce::String(bar.denominator);
                g.drawText(label, x + 7, row.top, 90, row.height, juce::Justification::centredLeft);
                g.drawVerticalLine(x, static_cast<float>(row.top + row.height * 2 / 3), static_cast<float>(row.top + row.height));
            }
        }
        // D44: the time rows label the same instants as the arrangement, in project time.
        timelineRows::paintExtraRows(g, owner.session, rulerBase, getLocalBounds(),
                                     std::max(0.0, project(offset / owner.pixelsPerQuarter)),
                                     project((offset + getWidth()) / owner.pixelsPerQuarter),
                                     [&](double projectBeat) { return static_cast<float>(canvas(projectBeat) * owner.pixelsPerQuarter - offset); });
        // D66 addition: editing a take, a 3-pixel accent strip under the timeline rows marks where the comp plays it.
        if (const auto take = owner.session.editedTake())
        {
            g.setColour(palette::accent.withAlpha(0.7f));
            for (const auto& [a, b] : owner.session.takeRanges(owner.session.selectedPart(), *take))
            {
                const auto x = static_cast<float>(canvas(a) * owner.pixelsPerQuarter - offset);
                g.fillRect(x, static_cast<float>(owner.markerRowTop() - 3), static_cast<float>((b - a) * owner.pixelsPerQuarter), 3.0f);
            }
        }
        // D45: marker labels have their own row under the timeline rows, ranges a band along its bottom.
        markerLabels.clear();
        const auto rowTop = static_cast<float>(owner.markerRowTop());
        if (!owner.session.markers().empty())
        {
            g.setColour(palette::divider);
            g.drawHorizontalLine(owner.markerRowTop(), 0, static_cast<float>(getWidth()));
        }
        g.setFont(11.0f);
        for (const auto& m : owner.session.markers())
        {
            const auto colour = MarkerLanes::colourOf(owner.session, m);
            const auto x = static_cast<float>(canvas(m.start) * owner.pixelsPerQuarter - offset);
            if (m.range)
            {
                const auto right = static_cast<float>(canvas(m.end) * owner.pixelsPerQuarter - offset);
                g.setColour(colour.withAlpha(0.6f));
                g.fillRect(x, rowTop + PianoRoll::markerRowHeight - 3, std::max(1.0f, right - x), 3.0f);
            }
            const auto text = juce::String(m.id) + "  " + m.name;
            const juce::Rectangle<float> box(x, rowTop + 1, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 8, 12);
            if (box.getRight() < 0 || box.getX() > getWidth()) continue;
            g.setColour(colour);
            g.fillRect(box);
            g.setColour(foregroundOn(colour));
            g.drawText(text, box.reduced(4, 0), juce::Justification::centredLeft, false);
            markerLabels.push_back({ box, m.start });
        }
        // The scale row above the chord band (2026-11-13): the scale in force from each change, read-only.
        if (owner.hasScaleRow())
        {
            const auto top = static_cast<float>(owner.scaleRowTop());
            g.setColour(palette::globalLane);
            g.fillRect(0.0f, top, static_cast<float>(getWidth()), static_cast<float>(PianoRoll::chordRowHeight));
            std::vector<std::pair<double, chord::Scale>> segments { { 0.0, owner.session.scaleAt(0.0) } };
            for (const auto& change : owner.session.scaleChanges())
                if (change.start > chord::epsilon) segments.push_back({ change.start, change.scale });
            g.setFont(style::font(style::metrics::small));
            for (size_t i = 0; i < segments.size(); ++i)
            {
                const auto left = static_cast<float>(canvas(segments[i].first) * owner.pixelsPerQuarter - offset);
                const auto right = i + 1 < segments.size() ? static_cast<float>(canvas(segments[i + 1].first) * owner.pixelsPerQuarter - offset)
                                                           : static_cast<float>(getWidth());
                if (right < 0 || left > getWidth()) continue;
                const juce::Rectangle<float> box(left, top, std::max(2.0f, right - left - 1.0f), static_cast<float>(PianoRoll::chordRowHeight));
                g.setColour(palette::accent);
                g.fillRect(box.withWidth(2.0f));
                g.setColour(palette::secondary);
                g.drawText(chord::scaleName(segments[i].second), box.withTrimmedLeft(5.0f), juce::Justification::centredLeft, true);
            }
        }
        // D06.3: the chord band, read-only like the markers: name and numeral over each chord's range.
        if (!owner.bandChords.empty())
        {
            const auto top = static_cast<float>(owner.chordRowTop());
            g.setColour(palette::globalLane);
            g.fillRect(0.0f, top, static_cast<float>(getWidth()), static_cast<float>(PianoRoll::chordRowHeight));
            g.setFont(style::font(style::metrics::small));
            for (const auto& c : owner.bandChords)
            {
                const auto left = static_cast<float>(canvas(c.start) * owner.pixelsPerQuarter - offset);
                const auto right = static_cast<float>(canvas(c.end) * owner.pixelsPerQuarter - offset);
                if (right < 0 || left > getWidth()) continue;
                const juce::Rectangle<float> box(left, top, std::max(2.0f, right - left - 1.0f), static_cast<float>(PianoRoll::chordRowHeight));
                g.setColour(palette::field);
                g.fillRect(box);
                g.setColour(palette::accent);
                g.fillRect(box.withWidth(2.0f));
                const auto scale = owner.session.scaleAt(c.start);
                auto text = chord::name(c.chord, scale);
                if (const auto numeral = chord::numeral(c.chord, scale); numeral.isNotEmpty())
                    text << juce::String::fromUTF8(" · ") << numeral;
                g.setColour(palette::text);
                g.drawText(text, box.withTrimmedLeft(5.0f), juce::Justification::centredLeft, true);
            }
        }
        locatorBand::paint(g, owner.session, { 0, owner.locatorTop(), getWidth(), locator::bandHeight }, xOf(), locatorGesture);
        // D78 revision: the Transpose row. Notes stay at their written pitch; the row says what the open part's
        // track sounds: the offset and sounding key from each change, tinted as the arrangement's lane.
        if (owner.transposeRowExtent() > 0)
        {
            const auto top = static_cast<float>(owner.rulerHeight());
            const auto height = static_cast<float>(PianoRoll::transposeRowHeight);
            g.setColour(palette::globalLane);
            g.fillRect(0.0f, top, static_cast<float>(getWidth()), height);
            g.setFont(style::font(style::metrics::small));
            const auto track = owner.session.selectedPart().getParent();
            if (track.isValid() && !owner.session.followsTransposition(track))
            {
                g.setColour(palette::secondary);
                g.drawText("Plays as written", juce::Rectangle<float>(5.0f, top, 200.0f, height), juce::Justification::centredLeft, true);
            }
            else
            {
                const auto events = owner.session.transpositions();
                std::vector<transpose::Event> segments { { 0, 0.0, 0 } };
                for (const auto& e : events)
                    if (e.start > chord::epsilon) segments.push_back(e);
                    else segments.front().semitones = e.semitones;
                for (size_t i = 0; i < segments.size(); ++i)
                {
                    const auto left = static_cast<float>(canvas(segments[i].start) * owner.pixelsPerQuarter - offset);
                    const auto right = i + 1 < segments.size() ? static_cast<float>(canvas(segments[i + 1].start) * owner.pixelsPerQuarter - offset)
                                                               : static_cast<float>(getWidth());
                    if (right < 0 || left > getWidth()) continue;
                    const juce::Rectangle<float> box(left, top, std::max(2.0f, right - left - 1.0f), height);
                    const int semitones = segments[i].semitones;
                    if (semitones != 0)
                    {
                        g.setColour((semitones > 0 ? palette::accent : palette::midi).withAlpha(0.08f));
                        g.fillRect(box);
                    }
                    if (i > 0 || semitones != 0)
                    {
                        g.setColour(palette::accent);
                        g.fillRect(box.withWidth(2.0f));
                    }
                    const auto scale = transpose::sounding(owner.session.scaleAt(segments[i].start), semitones);
                    g.setColour(palette::secondary);
                    g.drawText(transpose::offsetText(semitones) + juce::String::fromUTF8(" \xc2\xb7 ") + chord::scaleName(scale),
                               box.withTrimmedLeft(5.0f), juce::Justification::centredLeft, true);
                }
            }
        }
        // The part end is the only ruler object that is not the playhead: one line plus a grip.
        if (owner.session.editorLengthInBeats() > 0)
        {
            const auto end = static_cast<float>((owner.partEndInBeats() + owner.displayShiftInBeats()) * owner.pixelsPerQuarter - offset);
            if (end >= 0.0f && end <= static_cast<float>(getWidth()))
            {
                g.setColour(owner.isPartResizing() ? palette::accent : palette::barLine);
                g.fillRect(end - 1.0f, 0.0f, 2.0f, static_cast<float>(getHeight()));
                g.setColour(owner.isPartResizing() ? palette::accent : palette::secondary);
                g.fillRoundedRectangle(end - 4.0f, 5.0f, 8.0f, 7.0f, 2.0f);
            }
        }
    }
    PianoRoll& owner;
    bool scrubbing = false;
    std::vector<std::pair<juce::Rectangle<float>, double>> markerLabels;
    std::optional<chord::Event> bandPress; // a chord pressed in the chord band, until it is dragged or released
    juce::Point<float> bandDown;
};

struct PianoRoll::Velocity : juce::Component
{
    explicit Velocity(PianoRoll& p) : owner(p)
    {
        setTitle("Note velocity. Drag a dot to change it; double-click to type the value.");
        addChildComponent(field);
        field.onCommit = [this](int value) { apply(value); };
        field.onClose = [this] { owner.focusEditor(); };
        applyCursor();
    }
    void applyCursor() { setMouseCursor(style::toolCursor(owner.currentToolIcon())); }
    float xOf(const NoteValue& n) const { return static_cast<float>((n.start + owner.displayShiftInBeats()) * owner.pixelsPerQuarter - owner.viewport->getViewPositionX()); }
    static constexpr float verticalInset = 6.0f;
    float usableHeight() const { return std::max(1.0f, getHeight() - 2.0f * verticalInset); }
    float yOf(int value) const { return (getHeight() - verticalInset) - usableHeight() * (value - 1) / 126.0f; }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(style::colours::automationLane); // the same darker ground as the controller lanes
        g.setColour(palette::divider);
        g.drawHorizontalLine(getHeight() / 2, 0, static_cast<float>(getWidth()));
        const auto partColour = owner.partTrackColour();
        std::optional<std::pair<juce::Point<float>, int>> bubble;
        // Only the stems the repainted area crosses (a stem and its dot span x - 2 to x + 5); the pointed dot always
        // counts, since its bubble is wider than its stem.
        const auto clip = g.getClipBounds().toFloat();
        for (const auto& note : owner.visibleNotes())
        {
            const float x = xOf(note.value);
            if ((x + 5 < clip.getX() || x - 2 > clip.getRight()) && !(shown.isValid() && note.identity == shown)) continue;
            if (!owner.isActivePartNote(note.identity)) continue;
            const float y = yOf(note.value.velocity);
            const auto selected = owner.isSelected(note.identity);
            const float alpha = owner.session.notePlays(note.identity) ? 1.0f : 0.35f;
            g.setColour(partColour.withMultipliedAlpha(alpha));
            g.fillRect(x, y, 3.0f, static_cast<float>(getHeight()) - y);
            g.setColour(selected ? foregroundOn(partColour).withMultipliedAlpha(alpha) : partColour.withAlpha(0.85f * alpha));
            g.fillEllipse(x - 2, y - 3, 7, 7);
            if (note.identity.isValid() && note.identity == shown) bubble = std::pair { juce::Point<float>(x + 1.5f, y), note.value.velocity };
        }
        // D49: the value of the dot under the pointer, or of the dot being dragged.
        if (bubble && !field.isVisible()) velocity::paintBubble(g, bubble->first, bubble->second, getLocalBounds().toFloat());
    }
    std::optional<NoteEdit> dotAt(juce::Point<float> position, float best = 18) const
    {
        std::optional<NoteEdit> found;
        for (const auto& note : owner.session.notes())
        {
            if (!owner.isActivePartNote(note.identity)) continue;
            if (const auto d = position.getDistanceFrom({ xOf(note.value), yOf(note.value.velocity) }); d < best) { best = d; found = note; }
        }
        return found;
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const auto dot = dotAt(e.position, 8);
        const auto id = dot ? dot->identity : juce::ValueTree();
        if (id == shown) return;
        shown = id;
        if (dot && owner.onReadout) owner.onReadout(velocity::readout({}, { *dot }));
        repaint();
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        if (owner.gesture == Gesture::velocity || !shown.isValid()) return;
        shown = {};
        repaint();
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        owner.focusEditor();
        owner.focusRegionLane(-1);
        owner.cancelGesture();
        const auto found = dotAt(e.position);
        if (!found) return;
        if (!owner.isSelected(found->identity)) owner.selection = { found->identity };
        owner.starting = owner.selectedNotes();
        owner.down = e.position;
        owner.gesture = Gesture::velocity;
        shown = found->identity;
        owner.selectionChanged();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (owner.gesture != Gesture::velocity) return;
        int low = 127, high = 1;
        for (const auto& note : owner.starting) { low = std::min(low, note.value.velocity); high = std::max(high, note.value.velocity); }
        const int delta = std::clamp(juce::roundToInt((owner.down.y - e.position.y) * 126.0f / usableHeight()), 1 - low, 127 - high);
        owner.preview = owner.starting;
        for (auto& note : owner.preview) note.value.velocity += delta;
        if (owner.onReadout) owner.onReadout(velocity::readout(owner.starting, owner.preview));
        owner.selectionChanged();
    }
    void mouseUp(const juce::MouseEvent&) override { owner.commitGesture(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (const auto found = dotAt(e.position)) edit(*found);
    }
    // Opens the field on a dot: it writes the selection when the note is part of it, else that note.
    void edit(const NoteEdit& note)
    {
        owner.cancelGesture();
        editing = velocity::targets(owner.selectedNotes(), note);
        owner.selection.clear();
        for (const auto& n : editing) owner.selection.push_back(n.identity);
        owner.selectionChanged();
        shown = {};
        field.open({ xOf(note.value) + 1.5f, std::clamp(yOf(note.value.velocity), 10.0f, getHeight() - 10.0f) }, note.value.velocity);
    }
    void apply(int value)
    {
        const auto targets = velocity::withVelocity(editing, value);
        editing.clear();
        owner.report(owner.session.editNotes(targets));
        owner.refresh();
    }
    PianoRoll& owner;
    velocity::Field field;
    std::vector<NoteEdit> editing;
    juce::ValueTree shown;
};

// D28: one lane per controller. Values are read from and written to the part's MidiList; the lane
// itself only paints and gestures. A whole stroke is committed on release as one Tracktion transaction,
// and the Select tool turns points into a selection the shared copy/paste/delete commands understand.
struct PianoRoll::Controller : juce::Component
{
    Controller(PianoRoll& p, ProjectSession::ControllerLaneView v, int index)
        : owner(p), lane(v), laneIndex(index)
    { setTitle(controller::name(v.type) + " controller lane"); applyCursor(); }

    ProjectSession::ControllerLaneView lane;
    PianoRoll& owner;
    int laneIndex = 0;
    std::vector<controller::Point> committed, working;
    std::optional<int> inherited;
    std::vector<double> selectedBeats;
    // Moving a selection drags every selected point by the same time and value offset.
    bool movingPoints = false;
    juce::Point<float> moveDown;
    std::vector<controller::Point> moveStart;
    std::vector<double> moveSelected, moveResultBeats;
    bool gestureActive = false, marqueeActive = false, marqueeExtends = false;
    double lastBeat = 0;
    int lastValue = 0;
    juce::Point<float> downPosition;
    juce::Rectangle<float> marquee;
    // D28 follow-up: Select drags a segment's bend handle; the segment pressed last stays focused for the
    // curvature commands (its first point's beat), and a segment between two selected points is selected.
    std::optional<double> focusedSegment;
    bool bending = false;
    size_t bendIndex = 0;
    std::vector<controller::Point> bendStart;

    double scrollX() const { return owner.viewport ? static_cast<double>(owner.viewport->getViewPositionX()) : 0.0; }
    int maximum() const { return controller::maximumValue(lane.type); }
    // D46: points are in the active part's local time; the lane scrolls in the editor frame.
    double offset() const { return owner.activeOffsetInBeats() + owner.displayShiftInBeats(); }
    double beatAt(float x) const { return (x + scrollX()) / std::max(1.0, owner.pixelsPerQuarter) - offset(); }
    float xForBeat(double beat) const { return static_cast<float>((beat + offset()) * owner.pixelsPerQuarter - scrollX()); }
    double quantise(double beat, bool alt) const { return owner.quantise(beat + owner.activeOffsetInBeats(), alt) - owner.activeOffsetInBeats(); }
    float yForValue(int value) const
    {
        const auto inset = std::min(6.0f, static_cast<float>(getHeight()) * 0.25f);
        return juce::jmap(1.0f - static_cast<float>(value) / static_cast<float>(maximum()), inset, getHeight() - inset);
    }
    int valueAt(float y) const
    {
        const auto inset = std::min(6.0f, static_cast<float>(getHeight()) * 0.25f);
        const auto fraction = 1.0f - juce::jlimit(0.0f, 1.0f, (y - inset) / std::max(1.0f, getHeight() - 2.0f * inset));
        return juce::jlimit(0, maximum(), juce::roundToInt(fraction * maximum()));
    }
    bool isSelected(double beat) const { return isSelectedIn(selectedBeats, beat); }
    double viewStart() const { return scrollX() / std::max(1.0, owner.pixelsPerQuarter) - offset(); }
    double viewLength() const { return getWidth() / std::max(1.0, owner.pixelsPerQuarter); }
    // The kit's own mapping, so handles are hit where they are painted.
    juce::Point<float> lanePosition(double beat, double value) const
    {
        return style::controllerLanePosition(getLocalBounds(), beat, static_cast<float>(value / maximum()), viewStart(), viewLength());
    }
    bool segmentSelected(const std::vector<controller::Point>& points, size_t i) const
    {
        return i + 1 < points.size() && isSelected(points[i].beat) && isSelected(points[i + 1].beat);
    }
    // A segment too short on screen or too flat to bend shows no handle, as on automation lanes.
    bool showsHandle(const std::vector<controller::Point>& points, size_t i) const
    {
        return ! lane.collapsed && i + 1 < points.size() && controller::bendable(lane.type, points[i], points[i + 1])
            && lanePosition(points[i + 1].beat, 0).x - lanePosition(points[i].beat, 0).x >= 18.0f;
    }
    juce::Point<float> handlePosition(const std::vector<controller::Point>& points, size_t i) const
    {
        const auto [beat, value] = curve::middle(controller::segment(points[i], points[i + 1]));
        return lanePosition(beat, value);
    }
    std::optional<size_t> hitHandle(juce::Point<float> position) const
    {
        for (size_t i = 0; i + 1 < committed.size(); ++i)
            if (showsHandle(committed, i) && handlePosition(committed, i).getDistanceFrom(position) <= 6.0f) return i;
        return std::nullopt;
    }
    bool isFocusedSegment(size_t i) const { return focusedSegment && i < committed.size() && std::abs(committed[i].beat - *focusedSegment) <= 1.0e-6; }
    // The curvature commands act on every selected segment, else on the focused one.
    std::vector<size_t> curveTargets() const
    {
        std::vector<size_t> targets;
        for (size_t i = 0; i + 1 < committed.size(); ++i)
            if (controller::bendable(lane.type, committed[i], committed[i + 1]) && segmentSelected(committed, i)) targets.push_back(i);
        if (targets.empty())
            for (size_t i = 0; i + 1 < committed.size(); ++i)
                if (isFocusedSegment(i) && controller::bendable(lane.type, committed[i], committed[i + 1])) targets.push_back(i);
        return targets;
    }
    void bendTo(float y)
    {
        // The bend whose handle sits closest to the pointer, like an automation bend.
        auto candidate = bendStart;
        auto best = bendStart[bendIndex].curve;
        auto bestDistance = std::numeric_limits<float>::max();
        for (int step = -20; step <= 20; ++step)
        {
            candidate[bendIndex].curve = curve::maximumBend * step / 20.0;
            const auto distance = std::abs(handlePosition(candidate, bendIndex).y - y);
            if (distance < bestDistance) { bestDistance = distance; best = candidate[bendIndex].curve; }
        }
        working = bendStart;
        working[bendIndex].curve = best;
        if (segmentSelected(bendStart, bendIndex))
            for (size_t i = 0; i + 1 < working.size(); ++i)
                if (segmentSelected(bendStart, i) && controller::bendable(lane.type, working[i], working[i + 1])) working[i].curve = best;
        gestureActive = std::abs(best - bendStart[bendIndex].curve) > 1.0e-9 || gestureActive;
        repaint();
    }
    static bool isSelectedIn(const std::vector<double>& beats, double beat)
    {
        return std::any_of(beats.begin(), beats.end(),
                           [beat](double selected) { return std::abs(selected - beat) <= 1.0e-6; });
    }
    void applyCursor(juce::Point<float> position = {}, juce::ModifierKeys mods = {})
    {
        setMouseCursor(style::toolCursor(quickDraw(position, mods) ? style::Icon::draw : owner.currentToolIcon()));
    }
    // D156: with Select, Cmd off every point draws.
    bool quickDraw(juce::Point<float> position, juce::ModifierKeys mods) const
    {
        return owner.tool == Tool::select && mods.isCommandDown() && !mods.isShiftDown() && !lane.collapsed && hitPoint(position) < 0;
    }
    void modifierKeysChanged(const juce::ModifierKeys& mods) override
    {
        if (!mods.isAnyMouseButtonDown()) applyCursor(getMouseXYRelative().toFloat(), mods);
        juce::Component::modifierKeysChanged(mods);
    }
    void readModel()
    {
        const auto part = owner.session.selectedPart();
        committed = owner.session.controllerPoints(part, lane.type);
        inherited = owner.session.inheritedControllerValue(part, lane.type);
        working = committed;
    }
    std::vector<style::ControllerPoint> displayPoints() const
    {
        std::vector<style::ControllerPoint> points;
        const auto& source = gestureActive ? working : committed;
        points.reserve(source.size());
        for (size_t i = 0; i < source.size(); ++i)
        {
            const auto& point = source[i];
            style::ControllerPoint shown { point.beat, static_cast<float>(point.value) / static_cast<float>(maximum()),
                                           gestureActive && ! bending ? false : isSelected(point.beat) };
            if (i + 1 < source.size() && controller::bendable(lane.type, point, source[i + 1]))
                if (const auto bent = controller::segment(point, source[i + 1]); bent.curved)
                {
                    shown.controlBeat = bent.xb;
                    shown.controlValue = static_cast<float>(bent.yb / maximum());
                }
            points.push_back(shown);
        }
        return points;
    }
    std::vector<style::ControllerBendHandle> displayHandles() const
    {
        std::vector<style::ControllerBendHandle> handles;
        const auto& source = gestureActive ? working : committed;
        for (size_t i = 0; i + 1 < source.size(); ++i)
            if (showsHandle(source, i))
            {
                const auto [beat, value] = curve::middle(controller::segment(source[i], source[i + 1]));
                const bool focused = focusedSegment && std::abs(source[i].beat - *focusedSegment) <= 1.0e-6;
                handles.push_back({ beat, static_cast<float>(value / maximum()), segmentSelected(source, i) || focused });
            }
        return handles;
    }
    int hitPoint(juce::Point<float> position) const
    {
        int best = -1;
        auto distance = 9.0f;
        for (int i = 0; i < static_cast<int>(committed.size()); ++i)
        {
            const juce::Point<float> at(xForBeat(committed[(size_t) i].beat), yForValue(committed[(size_t) i].value));
            const auto candidate = position.getDistanceFrom(at);
            if (candidate < distance) { distance = candidate; best = i; }
        }
        return best;
    }
    void paint(juce::Graphics& g) override
    {
        const auto colour = owner.partTrackColour();
        style::ControllerLaneStyle laneStyle;
        laneStyle.name = controller::name(lane.type);
        laneStyle.colour = colour;
        laneStyle.ccNumber = controller::isControllerNumber(lane.type) ? lane.type : 0;
        laneStyle.shape = controller::isSwitch(lane.type) ? style::ControllerShape::steps
                                                          : style::ControllerShape::continuous;
        const auto points = displayPoints();
        const auto ppq = std::max(1.0, owner.pixelsPerQuarter);
        // A collapsed lane keeps an overview of its curve instead of an empty strip.
        const auto handles = displayHandles();
        style::paintControllerLane(g, getLocalBounds(), points, laneStyle, scrollX() / ppq - offset(), getWidth() / ppq, handles);
        if (inherited && ! lane.collapsed)
        {
            const auto y = yForValue(*inherited);
            g.setColour(colour.withAlpha(0.45f));
            g.drawHorizontalLine(juce::roundToInt(y), 0.0f, static_cast<float>(getWidth()));
            g.setFont(float(style::metrics::small));
            g.drawText("PRE " + juce::String(*inherited), 4, juce::roundToInt(y) - 13, 80, 12,
                       juce::Justification::centredLeft);
        }
        if (marqueeActive && ! marquee.isEmpty())
        {
            g.setColour(palette::accent.withAlpha(0.25f));
            g.fillRect(marquee);
            g.setColour(palette::accent);
            g.drawRect(marquee, 1.0f);
        }
        if (owner.focusedLane == laneIndex)
        {
            g.setColour(palette::accent.withAlpha(0.7f));
            g.drawRect(getLocalBounds(), 1);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override { applyCursor(e.position, e.mods); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            owner.focusControllerLane(laneIndex);
            if (const auto handle = hitHandle(e.position)) { focusedSegment = committed[*handle].beat; repaint(); }
            if (owner.onControllerLaneMenu) owner.onControllerLaneMenu(laneIndex);
            return;
        }
        owner.focusEditor();
        owner.focusControllerLane(laneIndex);
        if (lane.collapsed) return;
        if ((owner.tool == Tool::select || owner.tool == Tool::shape) && !quickDraw(e.position, e.mods))
        {
            const auto index = hitPoint(e.position);
            const auto extend = e.mods.isShiftDown() || e.mods.isCommandDown();
            if (index >= 0)
            {
                const auto beat = committed[(size_t) index].beat;
                if (extend)
                {
                    if (isSelected(beat))
                        std::erase_if(selectedBeats, [beat](double selected) { return std::abs(selected - beat) <= 1.0e-6; });
                    else
                        selectedBeats.push_back(beat);
                    marqueeActive = false;
                    repaint();
                    return;
                }
                // A plain click selects the point and arms a move, so it can be dragged right away.
                if (! isSelected(beat)) selectedBeats = { beat };
                marqueeActive = false;
                movingPoints = true;
                moveDown = e.position;
                moveStart = committed;
                moveSelected = selectedBeats;
                working = committed;
                moveResultBeats = selectedBeats;
                repaint();
                return;
            }
            if (const auto handle = hitHandle(e.position); handle && owner.tool == Tool::select)
            {
                // A press focuses the segment; a vertical drag bends it (every selected segment with it).
                focusedSegment = committed[*handle].beat;
                bending = true;
                bendIndex = *handle;
                bendStart = committed;
                working = committed;
                marqueeActive = false;
                repaint();
                return;
            }
            if (! extend) selectedBeats.clear();
            focusedSegment.reset();
            marqueeExtends = extend;
            marqueeActive = true;
            downPosition = e.position;
            marquee = {};
            repaint();
            return;
        }
        gestureActive = true;
        working = committed;
        selectedBeats.clear();
        if (owner.tool == Tool::erase) { eraseAt(e.position); return; }
        lastBeat = quantise(beatAt(e.position.x), e.mods.isAltDown());
        lastValue = valueAt(e.position.y);
        appendAt(e.position, e.mods.isAltDown());
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (marqueeActive)
        {
            marquee = juce::Rectangle<float>(downPosition, e.position).getSmallestIntegerContainer().toFloat();
            repaint();
            return;
        }
        if (bending) { bendTo(e.position.y); return; }
        if (movingPoints)
        {
            const auto alt = e.mods.isAltDown();
            // A delta keeps whole grid steps; only positions are anchored to bars.
            auto beatDelta = (e.position.x - moveDown.x) / std::max(1.0, owner.pixelsPerQuarter);
            if (const auto step = owner.gridStep(); step > 0 && !alt) beatDelta = std::round(beatDelta / step) * step;
            auto valueDelta = static_cast<double>((moveDown.y - e.position.y) / std::max(1.0f, getHeight() - 10.0f) * maximum());
            double lowest = std::numeric_limits<double>::max(), highest = 0;
            int lowValue = maximum(), highValue = 0;
            for (const auto& point : moveStart)
                if (isSelectedIn(moveSelected, point.beat))
                {
                    lowest = std::min(lowest, point.beat);
                    highest = std::max(highest, point.beat);
                    lowValue = std::min(lowValue, point.value);
                    highValue = std::max(highValue, point.value);
                }
            if (highest < lowest) { movingPoints = false; return; }
            const auto limit = std::max(0.0, owner.session.lengthInBeats() - 1.0e-6);
            beatDelta = juce::jlimit(-lowest, std::max(-lowest, limit - highest), beatDelta);
            valueDelta = juce::jlimit(-static_cast<double>(lowValue), static_cast<double>(maximum() - highValue), valueDelta);
            gestureActive = true;
            working.clear();
            std::vector<double> movedBeats;
            for (const auto& point : moveStart)
            {
                if (! isSelectedIn(moveSelected, point.beat)) continue;
                auto moved = point;
                moved.beat = juce::jlimit(0.0, limit, point.beat + beatDelta);
                moved.value = juce::jlimit(0, maximum(), point.value + juce::roundToInt(valueDelta));
                working.push_back(moved);
                movedBeats.push_back(moved.beat);
            }
            // A moved point overwrites whatever was already on its beat.
            for (const auto& point : moveStart)
                if (! isSelectedIn(moveSelected, point.beat) && ! isSelectedIn(movedBeats, point.beat))
                    working.push_back(point);
            std::sort(working.begin(), working.end(),
                      [](const controller::Point& a, const controller::Point& b) { return a.beat < b.beat; });
            selectedBeats = movedBeats;
            moveResultBeats = movedBeats;
            repaint();
            return;
        }
        if (! gestureActive) return;
        if (owner.tool == Tool::erase) { eraseAt(e.position); return; }
        appendAt(e.position, e.mods.isAltDown());
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (marqueeActive)
        {
            marqueeActive = false;
            if (! marquee.isEmpty())
            {
                if (! marqueeExtends) selectedBeats.clear();
                for (const auto& point : committed)
                    if (marquee.contains(xForBeat(point.beat), yForValue(point.value)) && ! isSelected(point.beat))
                        selectedBeats.push_back(point.beat);
            }
            marquee = {};
            repaint();
            return;
        }
        if (bending)
        {
            bending = false;
            if (! gestureActive) { repaint(); return; }
            gestureActive = false;
            const auto result = owner.session.setControllerPoints(owner.session.selectedPart(), lane.type, working, "Bend controller curve");
            owner.refresh();
            repaint();
            owner.report(result);
            return;
        }
        if (movingPoints)
        {
            movingPoints = false;
            if (! gestureActive) return;
            gestureActive = false;
            const auto result = owner.session.setControllerPoints(owner.session.selectedPart(), lane.type,
                                                                  working, "Move controller points");
            owner.refresh();
            // The refreshed lane drops the selection, so restore it on the moved beats.
            for (int i = 0; i < static_cast<int>(owner.laneContent.size()); ++i)
                if (owner.laneContent[(size_t) i].get() == this)
                {
                    owner.focusControllerLane(i);
                    selectedBeats = moveResultBeats;
                }
            repaint();
            owner.report(result);
            return;
        }
        if (! gestureActive) return;
        gestureActive = false;
        const auto part = owner.session.selectedPart();
        const auto result = owner.tool == Tool::erase
            ? owner.session.setControllerPoints(part, lane.type, working, "Erase controller data")
            : owner.session.setControllerPoints(part, lane.type, working, "Draw controller lane");
        owner.refresh();
        owner.report(result);
    }
    void eraseAt(juce::Point<float> position)
    {
        const auto beat = beatAt(position.x);
        const auto before = working.size();
        const auto tolerance = 5.0 / std::max(1.0, owner.pixelsPerQuarter);
        std::erase_if(working, [&](const controller::Point& point) { return std::abs(point.beat - beat) <= tolerance; });
        if (working.size() != before) repaint();
    }
    void appendAt(juce::Point<float> position, bool alt)
    {
        const auto beat = juce::jlimit(0.0, std::max(0.0, owner.session.lengthInBeats() - 1.0e-6),
                                       quantise(beatAt(position.x), alt));
        auto value = valueAt(position.y);
        if (controller::isSwitch(lane.type)) value = value >= controller::switchThreshold(lane.type) ? maximum() : 0;
        // Fill between the previous sample and this one so a stroke is a curve, not a dotted line.
        const auto gridStep = owner.gridStep();
        const auto step = gridStep > 0 && ! alt ? gridStep : 1.0 / 64.0;
        std::vector<controller::Point> stroke;
        const auto from = std::min(lastBeat, beat), to = std::max(lastBeat, beat);
        int samples = 0;
        for (auto current = from; current <= to + 1.0e-9 && samples < 512; current += step, ++samples)
        {
            const auto fraction = to - from > 0 ? (current - from) / (to - from) : 1.0;
            const auto interpolated = beat >= lastBeat ? juce::roundToInt(lastValue + (value - lastValue) * fraction)
                                                      : juce::roundToInt(value + (lastValue - value) * fraction);
            stroke.push_back({ current, interpolated });
        }
        stroke.push_back({ beat, value });
        working = controller::merge(working, stroke);
        lastBeat = beat;
        lastValue = value;
        repaint();
    }
};

// D61.2: one Region lane of the shown part's track: the arrangement lane's editor and painting, in the
// roll's frame (part-local beats, the roll's zoom and scroll), confined to the part.
struct PianoRoll::RegionLane : juce::Component
{
    RegionLane(PianoRoll& p, const juce::ValueTree& t, const juce::String& k) : owner(p), track(t), key(k)
    { setTitle("Region automation lane"); applyCursor(); }
    PianoRoll& owner;
    juce::ValueTree track;
    juce::String key;
    int index = 0;
    automationLane::Editor editor;

    double offset() const { return owner.activeOffsetInBeats() + owner.displayShiftInBeats(); }
    double scrollX() const { return owner.viewport ? static_cast<double>(owner.viewport->getViewPositionX()) : 0.0; }
    bool steps() const { const auto target = owner.session.automationTarget(track, key); return target && target->discrete; }
    automationLane::Editor::Context context() const
    {
        const auto ppq = std::max(1.0, owner.pixelsPerQuarter);
        automationLane::Frame frame { getLocalBounds().toFloat().reduced(0.0f, static_cast<float>(automationLane::padding)),
                                      static_cast<float>(offset() * ppq - scrollX()), ppq };
        automationLane::Editor::Context c { track, key, frame, steps(),
            [this](double beat) { return owner.quantise(beat + owner.activeOffsetInBeats()) - owner.activeOffsetInBeats(); }, {} };
        if (const auto step = owner.gridStep(); step > 0)
            c.gridLines = [this, step](double from, double to)
            {
                std::vector<double> lines;
                auto line = owner.quantise(from + owner.activeOffsetInBeats()) - owner.activeOffsetInBeats();
                if (line < from) line += step;
                for (; line <= to + 1.0e-9 && lines.size() < 4096; line += step) lines.push_back(line);
                return lines;
            };
        c.part = owner.session.selectedPart();
        c.lowest = 0.0;
        c.highest = owner.partEndInBeats();
        std::tie(c.period, c.periodName) = automationLane::shapePeriod(owner.session, owner.session.selectedPartStartInBeats(), ppq);
        return c;
    }
    void applyCursor(juce::Point<float> position = {}, juce::ModifierKeys mods = {})
    {
        setMouseCursor(style::toolCursor(quickDraw(position, mods) ? style::Icon::draw : owner.currentToolIcon()));
    }
    bool quickDraw(juce::Point<float> position, juce::ModifierKeys mods) const // D156
    { return owner.tool == Tool::select && editor.quickDraw(owner.session, context(), position, mods); }
    void modifierKeysChanged(const juce::ModifierKeys& mods) override
    {
        if (!editor.active()) applyCursor(getMouseXYRelative().toFloat(), mods);
        juce::Component::modifierKeysChanged(mods);
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(style::colours::automationLane);
        const auto c = context();
        const auto left = c.frame.x(0.0), right = c.frame.x(c.highest);
        // Outside the part no Region point can live: the board's darker band.
        g.setColour(style::colours::automationOutside);
        if (left > 0.0f) g.fillRect(0.0f, 0.0f, left, static_cast<float>(getHeight()));
        if (right < static_cast<float>(getWidth())) g.fillRect(right, 0.0f, static_cast<float>(getWidth()) - right, static_cast<float>(getHeight()));
        const auto points = editor.pointsFor(owner.session, track, key, c.part);
        {
            const juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(juce::Rectangle<float>(left, 0.0f, std::max(0.0f, right - left), static_cast<float>(getHeight())).getSmallestIntegerContainer());
            if (points.empty() && !editor.shapeFor(track, key, c.part)) automationLane::paintEmpty(g, { c.frame.band.withX(std::max(0.0f, left)), c.frame.originX, c.frame.pixelsPerBeat },
                                                           "No Region automation yet: draw with the Draw or Paint tool");
            else if (!points.empty())
            {
                automationLane::Look look;
                const auto custom = owner.session.automationLaneColour(track, key);
                look.colour = custom.isTransparent() ? owner.session.trackColour(track) : custom;
                look.steps = c.steps;
                look.read = owner.session.automationLaneRead(track, key) && owner.session.automationRead();
                look.selected = editor.selectionFor(track, key, c.part);
                look.doomed = editor.doomedFor(track, key, c.part);
                automationLane::paint(g, points, c.frame, look);
            }
            if (const auto preview = editor.shapeFor(track, key, c.part)) automationLane::paintShape(g, preview->points, c.frame, c.steps, preview->readout);
        }
        if (const auto area = editor.marquee()) style::paintRangeOverlay(g, *area, true);
        if (owner.focusedRegion == index)
        {
            g.setColour(palette::accent.withAlpha(0.7f));
            g.drawRect(getLocalBounds(), 1);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override { applyCursor(e.position, e.mods); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.focusRegionLane(index);
        if (e.mods.isPopupMenu())
        {
            if (owner.onRegionLaneMenu) owner.onRegionLaneMenu(track, key, e.getScreenPosition());
            return;
        }
        owner.focusEditor();
        using T = automationLane::Editor::Tool;
        const auto tool = owner.tool == Tool::draw || quickDraw(e.position, e.mods) ? T::draw : owner.tool == Tool::paint ? T::paint
                        : owner.tool == Tool::erase ? T::erase : owner.tool == Tool::cut ? T::cut
                        : owner.tool == Tool::shape ? T::shape : T::select;
        editor.press(owner.session, context(), tool, e);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!editor.active()) return;
        editor.drag(e);
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (!editor.active()) return;
        const auto result = editor.release(owner.session);
        owner.refresh();
        owner.report(result);
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const auto c = context();
        if (const auto point = editor.pointUnder(owner.session, c, e.position); point && owner.onRegionPointEdit)
            owner.onRegionPointEdit(track, key, *point, e.getScreenPosition(), c.part);
    }
};

// Headers live in the left column, one per lane, with the add affordance as the last strip of the
// stack. A lane is resized by its top border, exactly like a track header: the boundary follows the
// pointer, so dragging up makes it taller and down makes it smaller. A lane is renamed inline by
// double-clicking its name, and Tab moves to the next lane while editing.
struct PianoRoll::LaneHeaders : juce::Component
{
    explicit LaneHeaders(PianoRoll& p) : owner(p), nameEditor(*this)
    {
        setTitle("Controller lane headers");
        addChildComponent(nameEditor);
    }
    static constexpr int edge = 3;
    juce::Rectangle<int> addBounds(int height) const
    { return { 0, height - PianoRoll::addLaneRowHeight, owner.keyWidth, PianoRoll::addLaneRowHeight }; }
    juce::Rectangle<int> headerRect(int index) const
    {
        const auto rect = owner.laneRects[(size_t) index];
        return { 0, rect.getY() - getY(), owner.keyWidth, rect.getHeight() };
    }
    juce::Rectangle<int> velocityRect() const { return { 0, 0, owner.keyWidth, owner.velocityLaneHeight }; }
    // The grab band is the top border of a lane: the gutter above it plus its first pixels.
    juce::Rectangle<int> topBorder(int index) const
    {
        const auto rect = headerRect (index);
        return { 0, rect.getY() - style::roll::laneGutterHeight, owner.keyWidth,
                 style::roll::laneGutterHeight + edge };
    }
    juce::Rectangle<int> velocityTopBorder() const { return { 0, 0, owner.keyWidth, edge }; }
    int laneAtBorder (juce::Point<int> point) const noexcept
    {
        if (velocityTopBorder().contains (point)) return -2;
        for (int i = 0; i < static_cast<int>(owner.laneRects.size()); ++i)
            if (topBorder (i).contains (point)) return i;
        return -3;
    }
    juce::String displayName (int index) const
    {
        const auto& lane = owner.lanes[(size_t) index];
        const auto base = lane.name.isNotEmpty() ? lane.name : controller::name (lane.type);
        return controller::isControllerNumber (lane.type) ? base + " CC" + juce::String (lane.type) : base;
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::canvas);
        g.setColour(style::colours::automationHeader); // the same dark header as the controller lanes
        g.fillRect(velocityRect());
        g.setColour(style::colours::divider);
        g.fillRect(velocityRect().removeFromRight(1));
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText("Velocity", 6, 4, owner.keyWidth - 36, 16, juce::Justification::centredLeft);
        // D49: the lane's range, aligned with Velocity::yOf(127) and yOf(1) (6 px inset from top/bottom).
        if (owner.velocityLaneHeight >= 34)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            g.drawText("127", 6, 0, owner.keyWidth - 10, 12, juce::Justification::centredRight);
            g.drawText("1", 6, owner.velocityLaneHeight - 12, owner.keyWidth - 10, 12, juce::Justification::centredRight);
            g.setFont(11.0f);
        }
        for (int i = 0; i < static_cast<int>(owner.laneRects.size()); ++i)
        {
            const auto rect = headerRect(i);
            if (rect.getBottom() <= 0 || rect.getY() >= getHeight()) continue;
            const auto& lane = owner.lanes[(size_t) i];
            style::paintLaneHeader(g, rect, displayName (i), juce::String (controller::maximumValue (lane.type)), "0",
                                   lane.collapsed, owner.focusedLane == i, true, owner.partTrackColour());
        }
        for (int i = 0; i < static_cast<int>(owner.regionRects.size()); ++i)
            paintRegionHeader (g, i);
        const auto add = addBounds (getHeight());
        g.setColour(palette::secondary);
        g.setFont(float(style::metrics::small));
        g.drawText("+ Add lane", add.reduced (6, 0), juce::Justification::centredLeft);
    }
    // D61.2, the board: name, REGION and the value at the playhead; ✕ hides the lane (its curve plays on).
    juce::Rectangle<int> regionHeaderRect (int index) const
    {
        const auto rect = owner.regionRects[(size_t) index];
        return { 0, rect.getY() - getY(), owner.keyWidth, rect.getHeight() };
    }
    void paintRegionHeader (juce::Graphics& g, int index)
    {
        const auto rect = regionHeaderRect (index);
        if (rect.getBottom() <= 0 || rect.getY() >= getHeight()) return;
        const auto& lane = owner.regionLanes[(size_t) index];
        g.setColour (style::colours::automationHeader);
        g.fillRect (rect);
        g.setColour (owner.partTrackColour());
        g.fillRect (rect.getX(), rect.getY(), 2, rect.getHeight());
        const auto layout = style::layoutLaneHeader (rect, true);
        style::drawIcon (g, style::Icon::close, layout.remove.toFloat().reduced (2.0f), palette::secondary);
        const auto target = owner.session.automationTarget (owner.regionTrack, lane.key);
        auto text = rect.reduced (6, 4).withTrimmedRight (style::roll::laneHeaderButton + 4);
        g.setColour (palette::text);
        g.setFont (style::font (style::metrics::small));
        g.drawFittedText (target ? automationMenu::displayName (*target) : lane.key, text.removeFromTop (13), juce::Justification::centredLeft, 1);
        if (rect.getHeight() >= 34)
        {
            g.setColour (palette::accent);
            g.setFont (style::font (style::metrics::small));
            g.drawText ("REGION", text.removeFromTop (12), juce::Justification::centredLeft, false);
        }
        if (rect.getHeight() >= 46)
        {
            g.setColour (palette::secondary);
            g.drawText (owner.session.automationValueText (owner.regionTrack, lane.key,
                                                           owner.session.automationCurrentValue (owner.regionTrack, lane.key)),
                        text.removeFromTop (12), juce::Justification::centredLeft, false);
        }
        if (owner.focusedRegion == index)
        {
            g.setColour (palette::accent.withAlpha (0.7f));
            g.drawRect (rect, 1);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor (laneAtBorder (e.getPosition()) != -3 ? juce::MouseCursor::UpDownResizeCursor
                                                             : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        // D28 follow-up: the lane header answers the context menu too, so right-clicking the lane
        // where its name is reads the same menu as right-clicking the curve.
        for (int i = 0; i < static_cast<int>(owner.regionRects.size()); ++i)
            if (regionHeaderRect (i).contains (e.getPosition()))
            {
                const auto track = owner.regionTrack;
                const auto key = owner.regionLanes[(size_t) i].key;
                owner.focusRegionLane (i);
                if (e.mods.isPopupMenu()) { if (owner.onRegionLaneMenu) owner.onRegionLaneMenu (track, key, e.getScreenPosition()); }
                else if (style::layoutLaneHeader (regionHeaderRect (i), true).remove.contains (e.getPosition()))
                {
                    owner.report (owner.session.hideAutomationLane (track, key));
                    owner.refresh();
                }
                return;
            }
        if (e.mods.isPopupMenu())
        {
            for (int i = 0; i < static_cast<int>(owner.laneRects.size()); ++i)
                if (headerRect (i).contains (e.getPosition()))
                {
                    owner.focusControllerLane (i);
                    if (owner.onControllerLaneMenu) owner.onControllerLaneMenu (i);
                    return;
                }
            return;
        }
        down = e.position;
        resizing = -3;
        pressed = -3;
        pressedAdd = false;
        if (const auto at = laneAtBorder (e.getPosition()); at != -3)
        {
            resizing = at;
            resizeStartHeight = at == -2 ? owner.velocityLaneHeight : owner.lanes[(size_t) at].height;
            resizeDownY = e.getScreenY();
            return;
        }
        if (addBounds (getHeight()).contains (e.getPosition())) { pressedAdd = true; return; }
        for (int i = 0; i < static_cast<int>(owner.laneRects.size()); ++i)
            if (headerRect (i).contains (e.getPosition())) { pressed = i; return; }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizing == -3) return;
        // The top boundary snaps to the five track height presets: up is taller, down is smaller.
        const auto height = trackHeight::nearest (resizeStartHeight + resizeDownY - e.getScreenY());
        if (resizing == -2) owner.velocityLaneHeight = height;
        else owner.lanes[(size_t) resizing].height = height;
        owner.resized();
        owner.repaintAll();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (resizing != -3)
        {
            const auto lane = resizing;
            resizing = -3;
            const auto part = owner.session.selectedPart();
            if (lane == -2)
                owner.report (owner.session.setVelocityLaneHeight (part, owner.velocityLaneHeight));
            else
                owner.report (owner.session.setControllerLaneHeight (part, owner.lanes[(size_t) lane].type,
                                                                     owner.lanes[(size_t) lane].height));
            owner.refresh();
            return;
        }
        if (pressedAdd)
        {
            pressedAdd = false;
            if (owner.onAddControllerLane) owner.onAddControllerLane();
            return;
        }
        if (pressed < 0) return;
        const auto index = pressed;
        pressed = -3;
        owner.focusControllerLane (index);
        // Only the chevron collapses; the name just focuses (and a double-click renames it).
        const auto rects = style::layoutLaneHeader (headerRect (index), true);
        if (rects.remove.contains (down.toInt()))
        {
            owner.report (owner.session.removeControllerLane (owner.session.selectedPart(),
                                                              owner.lanes[(size_t) index].type));
            owner.refresh();
            return;
        }
        if (rects.collapse.contains (down.toInt())) { collapsePressed (index); return; }
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        for (int i = 0; i < static_cast<int>(owner.laneRects.size()); ++i)
            if (headerRect (i).contains (e.getPosition())) { beginRename (i); return; }
    }
    void collapsePressed (int index)
    {
        const auto& lane = owner.lanes[(size_t) index];
        owner.report (owner.session.setControllerLaneCollapsed (owner.session.selectedPart(), lane.type,
                                                                ! lane.collapsed));
        owner.refresh();
    }
    void beginRename (int index)
    {
        if (! juce::isPositiveAndBelow (index, static_cast<int>(owner.lanes.size()))) return;
        renameIndex = index;
        nameEditor.setText (displayName (index), false);
        const auto rect = nameArea (index);
        nameEditor.setBounds (rect);
        nameEditor.setVisible (true);
        nameEditor.toFront (false);
        if (isShowing()) nameEditor.grabKeyboardFocus();
        nameEditor.selectAll();
    }
    void closeRename()
    {
        renameIndex = -1;
        const auto focused = nameEditor.hasKeyboardFocus (true);
        nameEditor.setVisible (false);
        if (focused && isShowing()) grabKeyboardFocus();
    }
    bool finishRename (int direction = 0)
    {
        if (! juce::isPositiveAndBelow (renameIndex, static_cast<int>(owner.lanes.size()))) { closeRename(); return true; }
        const auto type = owner.lanes[(size_t) renameIndex].type;
        const auto result = owner.session.renameControllerLane (owner.session.selectedPart(), type, nameEditor.getText());
        if (result.failed())
        {
            nameEditor.setDescription (result.getErrorMessage());
            if (owner.onStatus) owner.onStatus (result.getErrorMessage());
            return false;
        }
        const auto next = direction != 0 ? renameIndex + direction : -1;
        owner.refresh();
        closeRename();
        if (juce::isPositiveAndBelow (next, static_cast<int>(owner.lanes.size()))) beginRename (next);
        return true;
    }
    juce::Rectangle<int> nameArea (int index) const
    {
        const auto header = headerRect (index);
        const auto rects = style::layoutLaneHeader (header, false);
        return rects.name.expanded (0, 2).getIntersection (header);
    }

    struct NameEditor : juce::TextEditor
    {
        explicit NameEditor (LaneHeaders& h) : headers (h)
        {
            setTitle ("Controller lane name");
            setFont (juce::Font (juce::FontOptions (11.0f)));
            setMultiLine (false);
            setSelectAllWhenFocused (true);
            setIndents (3, 0);
            setBorder (juce::BorderSize<int> (1));
            setColour (backgroundColourId, palette::field);
            setColour (textColourId, palette::text);
            setColour (focusedOutlineColourId, palette::accent);
            setColour (highlightColourId, palette::content);
            setColour (highlightedTextColourId, juce::Colours::white);
            setDescription ("Enter commits; Escape cancels; Tab edits the next lane.");
        }
        void focusLost (juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost (cause);
            if (isVisible()) headers.finishRename();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key.getKeyCode() == juce::KeyPress::escapeKey) { headers.closeRename(); return true; }
            if (key.getKeyCode() == juce::KeyPress::returnKey) { headers.finishRename(); return true; }
            if (key.getKeyCode() == juce::KeyPress::tabKey)
            { headers.finishRename (key.getModifiers().isShiftDown() ? -1 : 1); return true; }
            return juce::TextEditor::keyPressed (key);
        }
        LaneHeaders& headers;
    };

    PianoRoll& owner;
    NameEditor nameEditor;
    juce::Point<float> down;
    int pressed = -3, resizing = -3, resizeStartHeight = 0, resizeDownY = 0, renameIndex = -1;
    bool pressedAdd = false;
};

// D46: the open parts, one row each, at the left of the keybed. A row click makes that part active;
// the visibility mark cycles shown, ghost and hidden; the right edge resizes the column.
struct PianoRoll::PartColumn : juce::Component
{
    explicit PartColumn(PianoRoll& p) : owner(p)
    {
        setTitle("Open parts");
        setDescription("Click a part to make it active. Click its visibility mark to cycle shown, ghost and hidden.");
    }
    static constexpr int rowHeight = 26, markWidth = 22, edge = 4;
    int headerHeight() const { return std::max(owner.rulerHeight(), owner.rulerBase); }
    int rowAt(float y) const { return y < headerHeight() ? -1 : static_cast<int>((y - headerHeight()) / rowHeight); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setColour(palette::secondary);
        g.setFont(11.0f);
        g.drawText("Parts", 8, 0, getWidth() - 16, owner.rulerBase, juce::Justification::centredLeft);
        const auto parts = owner.session.selectedParts();
        const auto active = owner.session.selectedPart();
        for (int i = 0; i < static_cast<int>(parts.size()); ++i)
        {
            const auto& part = parts[(size_t) i];
            const juce::Rectangle<int> row(0, headerHeight() + i * rowHeight, getWidth() - edge, rowHeight);
            const auto colour = owner.session.trackColour(part.getParent());
            const auto visibility = owner.session.partVisibility(part);
            if (part == active)
            {
                g.setColour(palette::selection.withAlpha(0.35f));
                g.fillRect(row);
            }
            g.setColour(colour);
            g.fillRect(row.getX(), row.getY() + 3, 3, row.getHeight() - 6);
            // Visibility mark: filled when shown, a ring for a ghost, a dash when hidden.
            const auto mark = juce::Rectangle<float>(static_cast<float>(row.getX() + 9), row.getCentreY() - 4.0f, 8.0f, 8.0f);
            g.setColour(visibility == ProjectSession::PartVisibility::hidden ? palette::secondary : colour);
            if (visibility == ProjectSession::PartVisibility::shown) g.fillEllipse(mark);
            else if (visibility == ProjectSession::PartVisibility::ghost) g.drawEllipse(mark, 1.5f);
            else g.fillRect(mark.withSizeKeepingCentre(8.0f, 1.5f));
            auto text = row.withTrimmedLeft(markWidth + 4).reduced(2, 0);
            g.setColour(visibility == ProjectSession::PartVisibility::shown ? palette::text : palette::secondary);
            g.setFont(12.0f);
            g.drawText(owner.session.partName(part), text.removeFromTop(rowHeight / 2 + 2), juce::Justification::bottomLeft, true);
            // D66 addition: the edited take replaces the track name, in accent.
            const auto take = part == active ? owner.session.editedTake() : std::nullopt;
            g.setColour(take ? palette::accent : palette::secondary);
            g.setFont(take ? juce::Font(juce::FontOptions(float(style::metrics::small))).boldened() : juce::Font(juce::FontOptions(float(style::metrics::small))));
            const auto takeName = take ? owner.session.takeLaneName(part.getParent(), *take) : juce::String();
            const auto number = take ? "Take " + juce::String(*take + 1) : juce::String();
            g.drawText(take ? (takeName == number ? number : number + juce::String::fromUTF8(" \xc2\xb7 ") + takeName)
                            : owner.session.trackName(part.getParent()),
                       text, juce::Justification::topLeft, true);
        }
        g.setColour(palette::divider);
        g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(e.x >= getWidth() - edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        resizeFrom = -1;
        if (e.x >= getWidth() - edge) { resizeFrom = owner.partColumnPreferred; return; }
        const auto parts = owner.session.selectedParts();
        const auto index = rowAt(e.position.y);
        if (!juce::isPositiveAndBelow(index, static_cast<int>(parts.size()))) return;
        const auto& part = parts[(size_t) index];
        owner.partColumnTarget = part;
        if (e.x < markWidth + 4) owner.cyclePartVisibility();
        else owner.activatePart(part);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizeFrom < 0) return;
        owner.partColumnPreferred = juce::jlimit(100, 320, resizeFrom + e.getDistanceFromDragStartX());
        owner.resized();
        owner.repaintAll();
    }
    PianoRoll& owner;
    int resizeFrom = -1;
};

#include "PianoRollArticulations.h"
}
