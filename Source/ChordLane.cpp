#include "ChordLane.h"
#include "AppClipboard.h"
#include "ChordEditor.h"
#include "Commands.h"

namespace composer
{
bool ChordLane::canPaste() const { return !session.engineHost().clipboard->chords.empty(); }
namespace
{
// Local menu actions; registry commands use their own IDs, which never collide with these.
enum Action { addHereAction = 1, scaleHereAction, deleteScaleAction, collapseAction, keyAction = 100, modeAction = 200 };
bool holds(const std::vector<int>& ids, int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }
}

ChordLane::ChordLane(ProjectSession& s, double pixelsPerBeat) : session(s), scale(pixelsPerBeat)
{
    setTitle("Chord track");
    setDescription("The Draw tool drags on empty lane space to draw a chord, as a part is drawn. "
                   "The new chord is the one played on a MIDI input, else the tonic; double-click it to edit. "
                   "Select tool: click a chord to select it, Shift adds; drag to move on the grid, Alt bypasses the grid; "
                   "drag an edge to lengthen or shorten it. Erase removes the chords it crosses. Double-click a chord to edit it. "
                   "The thin row above holds the scale changes: double-click it to add one, right-click a change for key and mode. "
                   "The record button arms the lane: recording then writes the chords played on any MIDI input. Escape cancels a gesture.");
    setWantsKeyboardFocus(true);
    playViaButton.setTitle("Play via");
    playViaButton.setTooltip("The instrument track the chords are heard through");
    playViaButton.setWantsKeyboardFocus(false);
    playViaButton.onClick = [this] { showPlayViaMenu(); };
    addChildComponent(playViaButton);
    startTimerHz(15);
}
ChordLane::~ChordLane()
{
    session.setChordEditorListening(false);
    session.stopChordAudition();
    if (callout) callout->dismiss();
}

void ChordLane::resized() { layoutPlayVia(); }
// The second header line: the Play via menu button, with the scale at the playhead after it.
void ChordLane::layoutPlayVia()
{
    const bool room = !session.chordLaneCollapsed() && totalHeight() >= 40;
    playViaButton.setVisible(room);
    if (!room) return;
    const auto target = session.chordPlayVia();
    playViaButton.setButtonText("Play via: " + (target.isValid() ? session.trackName(target) : juce::String("None")) + juce::String::fromUTF8(" \xe2\x96\xbe"));
    playViaButton.setBounds(viewX + 24, 21, std::min(150, std::max(60, labelWidth - 32)), 18);
}

void ChordLane::beginAudition(const chord::Chord& value)
{
    session.auditionChord(value);
    auditionHeld = true;
    auditionReleaseAt = juce::Time::getMillisecondCounter() + 500;
}

std::vector<chord::Event> ChordLane::chordsToWrite() const
{
    std::vector<chord::Event> chosen;
    const auto all = session.chords();
    for (const auto& c : all) if (holds(selection, c.id)) chosen.push_back(c);
    if (!chosen.empty() || !session.isLooping()) return chosen;
    const auto loop = session.loopRangeInBeats();
    for (const auto& c : all)
        if (c.start < loop.endBeats - chord::epsilon && c.end > loop.startBeats + chord::epsilon) chosen.push_back(c);
    return chosen;
}

bool ChordLane::selectionLocked() const
{
    bool any = false;
    for (const auto& c : session.chords())
        if (holds(selection, c.id)) { if (!c.lockInversion) return false; any = true; }
    return any;
}
void ChordLane::toggleLockSelected()
{
    const bool lock = !selectionLocked();
    std::vector<chord::Event> changed;
    for (auto c : session.chords())
        if (holds(selection, c.id) && c.lockInversion != lock) { c.lockInversion = lock; changed.push_back(c); }
    if (changed.empty()) { if (onError) onError("Select a chord first."); return; }
    commit(session.updateChords(changed, lock ? "Lock chord inversion" : "Unlock chord inversion"));
}

void ChordLane::setPlayVia(const juce::ValueTree& track)
{
    const auto result = session.setChordPlayVia(track);
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); return; }
    layoutPlayVia();
    repaint();
    if (onChanged) onChanged();
}
void ChordLane::showPlayViaMenu()
{
    // None, then every instrument (MIDI) track; the chosen one is ticked.
    juce::PopupMenu menu;
    const auto current = session.chordPlayVia();
    menu.addItem(1, "None", true, !current.isValid());
    std::vector<juce::ValueTree> tracks;
    const auto names = session.trackNames();
    for (int i = 0; i < names.size(); ++i)
        if (const auto track = session.trackIdentity(i); trackKind::isMidi(track)) // D100: chords play through MIDI tracks
        {
            if (tracks.empty()) menu.addSeparator();
            tracks.push_back(track);
            menu.addItem(100 + static_cast<int>(tracks.size()) - 1, names[i], true, track == current);
        }
    juce::Component::SafePointer<ChordLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&playViaButton), [safe, tracks](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        safe->setPlayVia(choice == 1 ? juce::ValueTree() : tracks[static_cast<size_t>(choice - 100)]);
    });
}

juce::var ChordLane::dragDescription(const std::vector<int>& ids, double grabOffset)
{
    juce::StringArray parts;
    for (const auto id : ids) parts.add(juce::String(id));
    return "composerChords:" + parts.joinIntoString(",") + "@" + juce::String(grabOffset, 6);
}
double ChordLane::dragGrabOffset(const juce::var& description)
{
    const auto text = description.toString();
    if (!text.startsWith("composerChords:") || !text.contains("@")) return 0;
    const double offset = text.fromLastOccurrenceOf("@", false, false).getDoubleValue();
    return std::isfinite(offset) ? offset : 0;
}
std::vector<int> ChordLane::draggedChords(const juce::var& description)
{
    std::vector<int> ids;
    const auto text = description.toString();
    if (!text.startsWith("composerChords:")) return ids;
    for (const auto& part : juce::StringArray::fromTokens(text.fromFirstOccurrenceOf(":", false, false).upToFirstOccurrenceOf("@", false, false), ",", {}))
        if (const int id = part.getIntValue(); id > 0) ids.push_back(id);
    return ids;
}
std::vector<chord::Event> ChordLane::movedTo(const ProjectSession& session, const std::vector<int>& ids, double beat)
{
    std::vector<chord::Event> moved;
    for (const auto& c : session.chords()) if (holds(ids, c.id)) moved.push_back(c);
    if (moved.empty()) return moved;
    const double delta = std::max(0.0, beat) - moved.front().start;
    for (auto& c : moved) { c.start += delta; c.end += delta; }
    return moved;
}

int ChordLane::totalHeight() const
{
    if (!session.chordLaneShown()) return 0;
    return session.chordLaneCollapsed() ? chord::collapsedHeight : session.chordLaneHeight();
}
juce::Rectangle<int> ChordLane::scaleRow() const
{
    return session.chordLaneCollapsed() ? juce::Rectangle<int>() : juce::Rectangle<int>(viewX + labelWidth, 0, std::max(0, getWidth() - viewX - labelWidth), scaleRowHeight);
}
juce::Rectangle<int> ChordLane::chordRow() const
{
    const int top = session.chordLaneCollapsed() ? 0 : scaleRowHeight;
    return { viewX + labelWidth, top, std::max(0, getWidth() - viewX - labelWidth), std::max(0, totalHeight() - top) };
}
juce::Rectangle<int> ChordLane::armButton() const { return { viewX + labelWidth - 26, 0, 22, std::min(totalHeight(), 20) }; }
juce::Rectangle<int> ChordLane::playedBox() const { return { viewX + labelWidth - 26 - 6 - 72, 2, 72, std::min(totalHeight(), 20) - 4 }; }

void ChordLane::setScale(double pixelsPerBeat)
{
    if (scale == pixelsPerBeat) return;
    scale = pixelsPerBeat;
    repaint();
}
void ChordLane::setView(int width, int x, double offset)
{
    if (labelWidth == width && viewX == x && axisOffset == offset) return;
    labelWidth = width;
    viewX = x;
    axisOffset = offset;
    layoutPlayVia();
    repaint();
}
void ChordLane::setPlayhead(double beat)
{
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    { repaint(juce::Rectangle<float>(xOf(position) - 5, 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer()); };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
}
void ChordLane::setTool(Tool value) { cancelGesture(); tool = value; }
void ChordLane::refresh()
{
    cancelGesture();
    const auto all = session.chords();
    std::erase_if(selection, [&all](int id) { return std::none_of(all.begin(), all.end(), [id](const chord::Event& e) { return e.id == id; }); });
    layoutPlayVia();
    repaint();
}
void ChordLane::select(std::vector<int> ids) { selection = std::move(ids); repaint(); }
juce::ScaledImage ChordLane::dragChip(const juce::String& text)
{
    const auto font = style::font(12.0f);
    const int w = juce::roundToInt(juce::TextLayout::getStringWidth(font, text)) + 16;
    juce::Image chip(juce::Image::ARGB, w, 22, true);
    juce::Graphics cg(chip);
    cg.setColour(palette::field);
    cg.fillRoundedRectangle(chip.getBounds().toFloat(), 2.0f);
    cg.setColour(palette::text);
    cg.setFont(font);
    cg.drawText(text, 8, 0, w - 16, 22, juce::Justification::centredLeft, false);
    return juce::ScaledImage(chip);
}

std::vector<chord::Event> ChordLane::shown() const
{
    if (preview) return *preview;
    // D06.3 follow-up: a take in progress shows its chords as they are heard.
    if (auto recording = session.recordingChordLane()) return *recording;
    return session.chords();
}
bool ChordLane::editorOpen() const { return callout != nullptr; }

// D78: the chord as it sounds (the transposition at its start moves it), spelled by the sounding scale; the numeral
// is relative, so it reads the written chord in the written scale.
juce::String ChordLane::nameOf(const chord::Event& e) const
{
    const int offset = session.transpositionAt(e.start);
    return chord::name(transpose::sounding(e.chord, offset), transpose::sounding(session.scaleAt(e.start), offset));
}
juce::String ChordLane::soundingScaleName(double beat) const
{
    const auto written = session.scaleAt(beat);
    const int offset = session.transpositionAt(beat);
    if (offset == 0) return chord::scaleName(written);
    return chord::scaleName(transpose::sounding(written, offset)) + " (" + chord::scaleName(written) + " " + transpose::offsetText(offset) + ")";
}
juce::String ChordLane::numeralOf(const chord::Event& e) const { return chord::numeral(e.chord, session.scaleAt(e.start)); }

juce::Rectangle<float> ChordLane::boundsOf(const chord::Event& e) const
{
    const auto row = chordRow().toFloat();
    const auto x = xOf(e.start);
    return { x + 1, row.getY() + 2, std::max(3.0f, xOf(e.end) - x - 2), std::max(4.0f, row.getHeight() - 4) };
}
std::optional<chord::Event> ChordLane::chordAt(juce::Point<float> p) const
{
    if (!chordRow().toFloat().contains(p)) return {};
    const auto all = shown();
    for (const auto& e : all)
        if (boundsOf(e).contains(p)) return e;
    // Within reach of an edge counts too, so the resize handles grab right at the chord's ends.
    for (const auto& e : all)
        if (boundsOf(e).expanded(static_cast<float>(edgeGrab), 0).contains(p)) return e;
    return {};
}
std::optional<chord::ScaleEvent> ChordLane::scaleChangeAt(juce::Point<float> p) const
{
    if (!scaleRow().toFloat().contains(p)) return {};
    std::optional<chord::ScaleEvent> found;
    for (const auto& s : session.scaleChanges())
    {
        const auto width = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(float(style::metrics::small))), chord::scaleName(s.scale)) + 10;
        if (p.x >= xOf(s.start) - 3 && p.x <= xOf(s.start) + width) found = s;
    }
    if (found) return found;
    // The C major in force before any change is shown at bar 1: it answers too, with id 0 (not stored yet).
    const auto first = session.scaleChanges();
    if (std::any_of(first.begin(), first.end(), [](const chord::ScaleEvent& s) { return s.start < chord::epsilon; })) return {};
    const auto width = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(float(style::metrics::small))), chord::scaleName({})) + 10;
    if (p.x >= xOf(0.0) - 3 && p.x <= xOf(0.0) + width) return chord::ScaleEvent { 0, 0.0, {} };
    return {};
}

// A new chord is the one played now, else the tonic triad of the scale in force.
chord::Chord ChordLane::defaultChordAt(double beat) const
{
    if (const auto heard = session.playedChord()) return *heard;
    const auto sc = session.scaleAt(beat);
    const auto triads = chord::diatonic(sc, false);
    return triads.empty() ? chord::Chord {} : triads.front();
}

void ChordLane::commit(const juce::Result& result)
{
    if (result.failed()) { if (onError) onError(result.getErrorMessage()); repaint(); return; }
    if (onChanged) onChanged();
    repaint();
}
void ChordLane::cancelGesture()
{
    if (gesture == Gesture::resizeLane) { session.setChordLaneHeight(resizeOriginal); if (onLayout) onLayout(); }
    gesture = Gesture::none;
    const bool hadPreview = preview.has_value();
    preview.reset();
    movedScale.reset();
    erased.clear();
    repaint();
    if (hadPreview && onPreview) onPreview();
}

void ChordLane::timerCallback()
{
    const auto heard = session.playedChord();
    const auto text = heard ? chord::name(*heard, session.scaleAt(playheadBeat)) : juce::String();
    if (text != played) { played = text; repaint(playedBox()); }
    // D06.3 follow-up: the editor's chords are heard while it is open; a take redraws as it grows.
    session.setChordEditorListening(editorOpen());
    if (auto recording = session.recordingChordLane(); recording != recordingShown)
    {
        recordingShown = std::move(recording);
        repaint();
    }
    // A clicked chord sounds while the button is down, and at least half a second.
    if (auditionReleaseAt != 0 && !auditionHeld && juce::Time::getMillisecondCounter() >= auditionReleaseAt)
    {
        auditionReleaseAt = 0;
        session.stopChordAudition();
    }
}

void ChordLane::paint(juce::Graphics& g)
{
    const int laneX = viewX + labelWidth, height = totalHeight();
    g.setColour(palette::globalLane);
    g.fillRect(laneX, 0, std::max(0, getWidth() - laneX), height);
    for (const auto& bar : meter::thinned(session.barsInRange(beatOf(static_cast<float>(laneX)) - 1.0, beatOf(static_cast<float>(getWidth())) + 1.0), scale, 28))
    {
        g.setColour(palette::grid);
        g.drawVerticalLine(juce::roundToInt(xOf(bar.start)), 0.0f, static_cast<float>(height));
    }
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(laneX, 0, std::max(0, getWidth() - laneX), height);
        // The scale row: an accent edge and the sounding scale's name at each scale change and, D78, at each
        // transposition change; C major from bar 1 without any.
        if (const auto row = scaleRow(); !row.isEmpty())
        {
            auto changes = session.scaleChanges();
            if (movedScale)
                for (auto& s : changes) if (s.id == movedScale->id) s = *movedScale;
            std::vector<double> starts { 0.0 };
            for (const auto& s : changes) starts.push_back(s.start);
            for (const auto& t : session.transpositions()) starts.push_back(t.start);
            std::sort(starts.begin(), starts.end());
            starts.erase(std::unique(starts.begin(), starts.end(), [](double a, double b) { return std::abs(a - b) < chord::epsilon; }), starts.end());
            g.setFont(float(style::metrics::small));
            for (const auto start : starts)
            {
                const bool scaleChange = std::any_of(changes.begin(), changes.end(), [start](const chord::ScaleEvent& s) { return std::abs(s.start - start) < chord::epsilon; });
                const bool transposition = start > chord::epsilon && session.transpositionAt(start) != session.transpositionAt(start - 1.0e-3);
                if (start > chord::epsilon && !scaleChange && !transposition) continue;
                const auto x = xOf(start);
                if (scaleChange || transposition)
                {
                    g.setColour(palette::accent);
                    g.fillRect(x, static_cast<float>(row.getY() + 2), 2.0f, static_cast<float>(row.getHeight() - 3));
                }
                // A moved scale change shows its own scale at its new place.
                juce::String label = soundingScaleName(start);
                if (movedScale && std::abs(movedScale->start - start) < chord::epsilon)
                {
                    const int offset = session.transpositionAt(start);
                    label = chord::scaleName(transpose::sounding(movedScale->scale, offset));
                }
                g.setColour(palette::secondary);
                g.drawText(label, juce::roundToInt(x) + 5, row.getY(), 260, row.getHeight(), juce::Justification::centredLeft);
            }
        }
        auto events = shown();
        for (const auto& e : events)
        {
            const auto box = boundsOf(e);
            const bool ghost = e.id == 0;
            const bool selected = !ghost && holds(selection, e.id);
            const bool doomed = holds(erased, e.id);
            g.setColour(ghost ? palette::field.withAlpha(0.5f) : selected ? palette::selection : palette::field);
            g.fillRoundedRectangle(box, 2);
            if (ghost || selected || doomed)
            {
                g.setColour(doomed ? palette::danger : ghost ? palette::accent : palette::text);
                g.drawRoundedRectangle(box.reduced(0.5f), 2, doomed ? 1.5f : 1.0f);
            }
            if (selected)
            {
                // The edge handles: drag them to lengthen or shorten the chord, as a part.
                g.setColour(palette::text);
                g.fillRect(box.withWidth(3));
                g.fillRect(box.withLeft(box.getRight() - 3));
            }
            const auto label = box.reduced(5, 2);
            g.setColour(palette::text);
            g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
            g.drawText(nameOf(e), label.withHeight(15), juce::Justification::centredLeft, true);
            if (label.getHeight() >= 26)
            {
                g.setColour(selected ? palette::text : palette::secondary);
                g.setFont(float(style::metrics::small));
                // A locked inversion says so beside the numeral.
                auto second = numeralOf(e);
                if (e.lockInversion) second = (second.isEmpty() ? juce::String() : second + juce::String::fromUTF8(" \xc2\xb7 ")) + "locked";
                g.drawText(second, label.withTrimmedTop(15).withHeight(12), juce::Justification::centredLeft, true);
            }
        }
    }
    // Header in the track column, painted last so chords never show through it.
    style::paintGlobalHeader(g, { viewX, 0, labelWidth, height }, style::Icon::chord, "Chords");
    const float cx = static_cast<float>(viewX + 12), cy = std::min(height, 20) * 0.5f;
    style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre({ cx, cy }), !session.chordLaneCollapsed(), hasKeyboardFocus(true) ? palette::accent : palette::text);
    // The Played display: the chord on any MIDI input, spelled by the scale at the playhead.
    const auto box = playedBox();
    g.setColour(palette::canvas);
    g.fillRoundedRectangle(box.toFloat(), 2);
    g.setColour(palette::accent);
    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
    g.drawText(played, box, juce::Justification::centred, true);
    g.setColour(palette::secondary);
    g.setFont(float(style::metrics::small));
    g.drawText("Played", box.getX() - 44, box.getY(), 40, box.getHeight(), juce::Justification::centredRight);
    style::drawIcon(g, style::Icon::record, armButton().toFloat().withSizeKeepingCentre(12, 12),
                    session.chordLaneArmed() ? palette::danger : palette::secondary);
    if (!session.chordLaneCollapsed() && height >= 38)
    {
        g.setColour(palette::secondary);
        g.setFont(float(style::metrics::small));
        // After the Play via button: the scale in force at the playhead.
        const int x = playViaButton.isVisible() ? playViaButton.getRight() + 8 : viewX + 24;
        g.drawText(soundingScaleName(playheadBeat), x, 22, std::max(0, viewX + labelWidth - 8 - x), 16,
                   juce::Justification::centredLeft, true);
    }
    g.setColour(palette::divider);
    g.drawHorizontalLine(height - 1, static_cast<float>(viewX), static_cast<float>(getWidth()));
    g.drawVerticalLine(viewX + labelWidth - 1, 0.0f, static_cast<float>(height));
}

void ChordLane::mouseMove(const juce::MouseEvent& e)
{
    auto cursor = !inHeader(e.position) ? toolCursor : juce::MouseCursor(juce::MouseCursor::NormalCursor);
    if (!session.chordLaneCollapsed() && e.position.y >= totalHeight() - 4) cursor = juce::MouseCursor::UpDownResizeCursor;
    else if (!inHeader(e.position) && tool != Tool::erase)
    {
        if (const auto hit = chordAt(e.position))
            cursor = std::abs(e.position.x - xOf(hit->start)) <= edgeGrab || std::abs(e.position.x - xOf(hit->end)) <= edgeGrab
                ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor;
        else if (const auto change = scaleChangeAt(e.position); change && change->id != 0) cursor = juce::MouseCursor::DraggingHandCursor;
    }
    setMouseCursor(cursor);
}

void ChordLane::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing()) grabKeyboardFocus();
    cancelGesture();
    down = last = e.position;
    if (!session.chordLaneCollapsed() && e.position.y >= totalHeight() - 4 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
    {
        gesture = Gesture::resizeLane;
        resizeOriginal = session.chordLaneHeight();
        return;
    }
    if (inHeader(e.position))
    {
        if (e.mods.isPopupMenu()) showHeaderMenu(e.getScreenPosition());
        else if (armButton().contains(e.getPosition())) toggleArm();
        else if (e.position.x < viewX + 22) toggleCollapsed();
        repaint();
        return;
    }
    original = session.chords();
    // The unstored C major only has a menu: otherwise it is empty row (Draw adds a change there).
    if (const auto change = scaleChangeAt(e.position); change && (change->id != 0 || e.mods.isPopupMenu()))
    {
        if (e.mods.isPopupMenu()) { showScaleMenu(*change, e.getScreenPosition()); return; }
        if (tool == Tool::erase) { commit(session.removeScaleChanges({ change->id })); return; }
        if (e.mods.isLeftButtonDown()) { gesture = Gesture::moveScale; movedScale = change; }
        return;
    }
    if (scaleRow().toFloat().contains(e.position))
    {
        const auto beat = snap(beatOf(e.position.x), e.mods.isAltDown());
        if (e.mods.isPopupMenu()) { showEmptyMenu(beat, e.getScreenPosition()); return; }
        // The Draw tool adds a change where it clicks, carrying the scale in force there.
        if (tool == Tool::draw && e.mods.isLeftButtonDown()) commit(session.addScaleChange(beat, session.scaleAt(beat)));
        return;
    }
    const auto hit = chordAt(e.position);
    if (e.mods.isPopupMenu())
    {
        if (hit)
        {
            if (!holds(selection, hit->id)) selection = { hit->id };
            repaint();
            showChordMenu(hit->start, e.getScreenPosition());
        }
        else showEmptyMenu(snap(beatOf(e.position.x), false), e.getScreenPosition());
        return;
    }
    if (!e.mods.isLeftButtonDown()) return;
    if (tool == Tool::erase) { gesture = Gesture::erase; mouseDrag(e); return; }
    if (!hit)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        if (tool == Tool::draw) gesture = Gesture::create;
        repaint();
        return;
    }
    const bool selected = holds(selection, hit->id);
    if (e.mods.isShiftDown() && selected) { std::erase(selection, hit->id); repaint(); return; }
    if (!selected)
    {
        if (!e.mods.isShiftDown()) selection.clear();
        selection.push_back(hit->id);
    }
    grabbed = hit->id;
    beginAudition(hit->chord);
    gesture = Gesture::move;
    if (std::abs(e.position.x - xOf(hit->start)) <= edgeGrab) gesture = Gesture::resizeStart;
    else if (std::abs(e.position.x - xOf(hit->end)) <= edgeGrab) gesture = Gesture::resizeEnd;
    repaint();
}

void ChordLane::mouseDrag(const juce::MouseEvent& e)
{
    const bool bypass = e.mods.isAltDown();
    const auto grabbedChord = [this]() -> std::optional<chord::Event>
    {
        for (const auto& c : original) if (c.id == grabbed) return c;
        return {};
    };
    switch (gesture)
    {
        case Gesture::resizeLane:
            session.setChordLaneHeight(resizeOriginal + juce::roundToInt(e.position.y - down.y));
            if (onLayout) onLayout();
            return;
        case Gesture::create:
        {
            // The ghost (id 0) shows the chord the release will draw: the dragged range, or one grid step.
            const auto from = snap(beatOf(std::min(down.x, e.position.x)), bypass);
            auto to = snap(beatOf(std::max(down.x, e.position.x)), bypass);
            if (to <= from + chord::epsilon) to = from + std::max(1.0e-3, session.gridStep(from, scale));
            auto shownChords = chord::place(original, { { 0, from, to, defaultChordAt(from) } });
            preview = shownChords;
            break;
        }
        case Gesture::move:
        {
            const auto g = grabbedChord();
            if (!g) return;
            // Past the lane's lower edge the move becomes a drag: onto a track (the write dialog) or
            // into the piano roll (written at once). The lane itself stays as it was.
            if (e.position.y > totalHeight() + dragOutDistance)
                if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                {
                    std::vector<int> ids;
                    juce::StringArray names;
                    double first = 0;
                    for (const auto& c : original)
                        if (holds(selection, c.id)) { if (ids.empty()) first = c.start; ids.push_back(c.id); names.add(nameOf(c)); }
                    // Where the pointer grabbed the dragged chords, measured from the earliest one.
                    const double grabOffset = beatOf(down.x) - first;
                    cancelGesture();
                    container->startDragging(dragDescription(ids, grabOffset), this,
                                             dragChip(names.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "))), false);
                    return;
                }
            auto delta = snap(g->start + (e.position.x - down.x) / scale, bypass) - g->start;
            for (const auto& c : original)
                if (holds(selection, c.id)) delta = std::max(delta, -c.start);
            std::vector<chord::Event> moved;
            for (auto c : original)
                if (holds(selection, c.id)) { c.start += delta; c.end += delta; moved.push_back(c); }
            preview = chord::place(original, moved);
            break;
        }
        case Gesture::resizeStart: case Gesture::resizeEnd:
        {
            auto g = grabbedChord();
            if (!g) return;
            const auto beat = snap(beatOf(e.position.x), bypass);
            const auto minimum = std::max(1.0e-3, session.gridStep(beat, scale));
            if (gesture == Gesture::resizeStart) g->start = std::clamp(beat, 0.0, g->end - minimum);
            else g->end = std::max(beat, g->start + minimum);
            preview = chord::place(original, { *g });
            break;
        }
        case Gesture::moveScale:
            // The change keeps the offset at which it was grabbed.
            if (movedScale)
                for (const auto& s : session.scaleChanges())
                    if (s.id == movedScale->id) movedScale->start = snap(s.start + (e.position.x - down.x) / scale, bypass);
            break;
        case Gesture::erase:
        {
            const juce::Line<float> path(last, e.position);
            for (const auto& c : original)
                if (boundsOf(c).intersects(path) && !holds(erased, c.id)) erased.push_back(c.id);
            break;
        }
        case Gesture::none: return;
    }
    last = e.position;
    repaint();
    if (preview && onPreview) onPreview();
}

void ChordLane::mouseUp(const juce::MouseEvent& e)
{
    auditionHeld = false;
    const auto finished = std::exchange(gesture, Gesture::none);
    const auto shownChords = preview;
    const auto doomed = std::exchange(erased, {});
    const auto scaleMove = std::exchange(movedScale, std::nullopt);
    preview.reset();
    switch (finished)
    {
        case Gesture::create:
        {
            const auto from = snap(beatOf(std::min(down.x, e.position.x)), e.mods.isAltDown());
            auto to = snap(beatOf(std::max(down.x, e.position.x)), e.mods.isAltDown());
            if (to <= from + chord::epsilon) to = from + std::max(1.0e-3, session.gridStep(from, scale));
            addChordAt(from, to);
            break;
        }
        case Gesture::move: case Gesture::resizeStart: case Gesture::resizeEnd:
        {
            if (!shownChords) break;
            std::vector<chord::Event> changed;
            for (const auto& c : *shownChords)
                if (holds(selection, c.id) && std::find(original.begin(), original.end(), c) == original.end()) changed.push_back(c);
            if (!changed.empty()) commit(session.updateChords(changed, finished == Gesture::move ? "Move chords" : "Resize chord"));
            break;
        }
        case Gesture::moveScale:
            if (scaleMove)
                for (const auto& s : session.scaleChanges())
                    if (s.id == scaleMove->id && std::abs(s.start - scaleMove->start) > chord::epsilon) commit(session.updateScaleChange(*scaleMove));
            break;
        case Gesture::erase:
            if (!doomed.empty())
            {
                std::erase_if(selection, [&doomed](int id) { return holds(doomed, id); });
                commit(session.removeChords(doomed));
            }
            break;
        case Gesture::resizeLane: case Gesture::none: break;
    }
    repaint();
    if (shownChords && onPreview) onPreview();
}

void ChordLane::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (inHeader(e.position)) return;
    if (const auto change = scaleChangeAt(e.position)) { showScaleMenu(*change, e.getScreenPosition()); return; }
    if (scaleRow().toFloat().contains(e.position))
    {
        const auto beat = snap(beatOf(e.position.x), e.mods.isAltDown());
        commit(session.addScaleChange(beat, session.scaleAt(beat)));
        return;
    }
    if (const auto hit = chordAt(e.position))
    {
        cancelGesture();
        selection = { hit->id };
        openEditor(hit->id);
    }
}

bool ChordLane::keyPressed(const juce::KeyPress& key)
{
    if (gesture != Gesture::none)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) cancelGesture();
        return true; // no command mutates the chords mid-gesture
    }
    return onCommandKey && onCommandKey(key);
}

void ChordLane::launchEditor(const chord::Chord& initial, double start, juce::String heading,
                             std::function<void(const chord::Chord&)> commitChord)
{
    if (callout) callout->dismiss();
    auto editor = std::make_unique<ChordEditor>(session, initial, session.scaleAt(start), std::move(heading));
    juce::Component::SafePointer<ChordLane> safe(this);
    editor->onCommit = [safe, commitChord](const chord::Chord& c) { if (safe) commitChord(c); };
    editor->onCancel = [safe] { if (safe) safe->repaint(); };
    auto* raw = editor.get();
    const auto x = juce::roundToInt(xOf(start));
    const auto anchor = localAreaToGlobal(juce::Rectangle<int>(std::clamp(x, viewX + labelWidth, std::max(viewX + labelWidth, getWidth() - 20)),
                                                               chordRow().getY(), 40, chordRow().getHeight()));
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(editor), anchor, nullptr);
    box.setLookAndFeel(&getLookAndFeel());
    callout = &box;
    raw->grabKeyboardFocus();
}

void ChordLane::openEditor(int chordId)
{
    const auto found = session.chordById(chordId);
    if (!found) { if (onError) onError("Select a chord first."); return; }
    const auto bar = session.barsInRange(found->start, found->start + 1.0e-3);
    juce::Component::SafePointer<ChordLane> safe(this);
    launchEditor(found->chord, found->start, "Chord" + (bar.empty() ? juce::String() : juce::String::fromUTF8(" · bar ") + juce::String(bar.front().number)),
                 [safe, chordId](const chord::Chord& c)
                 {
                     if (!safe) return;
                     if (auto e = safe->session.chordById(chordId); e && e->chord != c)
                     {
                         e->chord = c;
                         safe->commit(safe->session.updateChords({ *e }, "Edit chord"));
                     }
                 });
}

// A drawn chord is written at once and selected; the editor opens only when asked (double-click,
// Edit Chord…), never on its own.
void ChordLane::addChordAt(double start, double end)
{
    int id = 0;
    const auto result = session.addChord(start, end, defaultChordAt(start), &id);
    if (result.wasOk()) selection = { id };
    commit(result);
}

void ChordLane::addMenuItem(juce::PopupMenu& menu, int id, const juce::String& text, bool enabled, bool ticked) const
{
    juce::PopupMenu::Item item(text);
    item.itemID = id;
    item.isEnabled = enabled;
    item.isTicked = ticked;
    if (id >= command::palette && commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
    menu.addItem(item);
}

void ChordLane::showChordMenu(double chordStart, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, command::editChord, juce::String::fromUTF8("Edit Chord…"), selection.size() == 1);
    addMenuItem(menu, command::writeChordsToTrack, juce::String::fromUTF8("Write Chords to Track…"));
    addMenuItem(menu, command::lockChordInversion, "Lock Inversion", true, selectionLocked());
    addMenuItem(menu, scaleHereAction, "Add Scale Change Here");
    menu.addSeparator();
    addMenuItem(menu, command::copy, "Copy");
    addMenuItem(menu, command::cutSelection, "Cut");
    addMenuItem(menu, command::duplicate, "Duplicate");
    menu.addSeparator();
    addMenuItem(menu, command::deleteChord, selection.size() == 1 ? "Delete Chord" : "Delete Chords");
    juce::Component::SafePointer<ChordLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, chordStart](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        // On a chord the change starts exactly at the chord's attack, wherever the menu was opened.
        if (choice == scaleHereAction) safe->commit(safe->session.addScaleChange(chordStart, safe->session.scaleAt(chordStart)));
        else if (safe->onCommand) safe->onCommand(choice);
    });
}

void ChordLane::showEmptyMenu(double beat, juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, addHereAction, "Add Chord Here");
    addMenuItem(menu, scaleHereAction, "Add Scale Change Here");
    if (canPaste()) addMenuItem(menu, command::paste, "Paste at Playhead");
    juce::Component::SafePointer<ChordLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, beat](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        if (choice == addHereAction)
            safe->addChordAt(beat, beat + std::max(1.0e-3, meter::barLength(safe->session.timeSignatureAt(beat))));
        else if (choice == scaleHereAction) safe->commit(safe->session.addScaleChange(beat, safe->session.scaleAt(beat)));
        else if (safe->onCommand) safe->onCommand(choice);
    });
}

void ChordLane::showScaleMenu(const chord::ScaleEvent& change, juce::Point<int> screen)
{
    juce::PopupMenu keys, modes, menu;
    for (int pc = 0; pc < 12; ++pc)
        keys.addItem(keyAction + pc, chord::noteName(pc, chord::Scale { pc, change.scale.mode }), true, change.scale.key == pc);
    for (int m = 0; m < chord::modeCount; ++m)
        modes.addItem(modeAction + m, chord::modeName(static_cast<chord::Mode>(m)), true, static_cast<int>(change.scale.mode) == m);
    menu.addSectionHeader(chord::scaleName(change.scale));
    menu.addSubMenu("Key", keys);
    menu.addSubMenu("Mode", modes);
    menu.addSeparator();
    addMenuItem(menu, deleteScaleAction, "Delete Scale Change", change.id != 0);
    juce::Component::SafePointer<ChordLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe, change](int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto changed = change;
        if (choice == deleteScaleAction) { safe->commit(safe->session.removeScaleChanges({ change.id })); return; }
        if (choice >= modeAction) changed.scale.mode = static_cast<chord::Mode>(choice - modeAction);
        else if (choice >= keyAction) changed.scale.key = choice - keyAction;
        safe->commit(change.id != 0 ? safe->session.updateScaleChange(changed)
                                    : safe->session.addScaleChange(changed.start, changed.scale));
    });
}

void ChordLane::showHeaderMenu(juce::Point<int> screen)
{
    juce::PopupMenu menu;
    addMenuItem(menu, command::toggleChordLaneArm, "Arm Chord Track", true, session.chordLaneArmed());
    addMenuItem(menu, command::collapseChordLane, "Collapse", true, session.chordLaneCollapsed());
    addMenuItem(menu, command::showChordTrack, "Hide Chord Track");
    menu.addSeparator();
    addMenuItem(menu, command::playChordsViaSelectedTrack, "Play Chords via Selected Track");
    addMenuItem(menu, command::stopChordPlayback, "Stop Chord Playback (Play via None)", session.chordPlayVia().isValid());
    menu.addSeparator();
    addMenuItem(menu, command::addChordAtPlayhead, "Add Chord at Playhead");
    addMenuItem(menu, command::addScaleChangeAtPlayhead, "Add Scale Change at Playhead");
    juce::Component::SafePointer<ChordLane> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screen.x, screen.y, 1, 1 }), [safe](int choice)
    {
        if (safe != nullptr && choice != 0 && safe->onCommand) safe->onCommand(choice);
    });
}

void ChordLane::toggleShown()
{
    session.setChordLaneShown(!session.chordLaneShown());
    if (!session.chordLaneShown()) cancelGesture();
    if (onLayout) onLayout();
    if (onChanged) onChanged();
}
void ChordLane::addAtPlayhead()
{
    if (!session.chordLaneShown()) toggleShown();
    // One bar of the meter in force, trimming what it covers; the chord played now, else the tonic.
    const auto at = std::max(0.0, session.snapToGrid(session.positionInBeats(), scale, grid::Rounding::down));
    int id = 0;
    const auto result = session.addChord(at, at + meter::barLength(session.timeSignatureAt(at)), defaultChordAt(at), &id);
    if (result.wasOk()) selection = { id };
    commit(result);
}
void ChordLane::editSelected()
{
    if (selection.empty()) { if (onError) onError("Select a chord first."); return; }
    if (session.chordLaneCollapsed()) toggleCollapsed();
    openEditor(selection.front());
}
void ChordLane::deleteSelection()
{
    if (selection.empty()) { if (onError) onError("Select a chord first."); return; }
    commit(session.removeChords(std::exchange(selection, {})));
}
void ChordLane::addScaleChangeAtPlayhead()
{
    if (!session.chordLaneShown()) toggleShown();
    const auto at = std::max(0.0, session.snapToGrid(session.positionInBeats(), scale, grid::Rounding::down));
    commit(session.addScaleChange(at, session.scaleAt(at)));
}
void ChordLane::toggleArm()
{
    session.setChordLaneArmed(!session.chordLaneArmed());
    if (onLayout) onLayout(); // arming shows a hidden lane
    repaint();
    if (onChanged) onChanged();
}
void ChordLane::toggleCollapsed()
{
    session.setChordLaneCollapsed(!session.chordLaneCollapsed());
    if (onLayout) onLayout();
    layoutPlayVia();
    repaint();
}
void ChordLane::copySelection(bool cut)
{
    auto& clipboard = session.engineHost().clipboard->chords;
    auto& clipboardLength = session.engineHost().clipboard->chordLength;
    std::vector<chord::Event> chosen;
    for (const auto& c : session.chords()) if (holds(selection, c.id)) chosen.push_back(c);
    if (chosen.empty()) { if (onError) onError("Select a chord first."); return; }
    const auto origin = chosen.front().start;
    clipboard.clear();
    clipboardLength = 0;
    for (auto c : chosen)
    {
        c.start -= origin;
        c.end -= origin;
        clipboardLength = std::max(clipboardLength, c.end);
        clipboard.push_back(c);
    }
    if (cut) deleteSelection();
}
void ChordLane::duplicateSelection()
{
    std::vector<chord::Event> chosen;
    for (const auto& c : session.chords()) if (holds(selection, c.id)) chosen.push_back(c);
    if (chosen.empty()) { if (onError) onError("Select a chord first."); return; }
    // The copies follow the selection's span directly, like duplicated parts.
    const auto start = chosen.front().start;
    double end = start;
    for (const auto& c : chosen) end = std::max(end, c.end);
    std::vector<int> used;
    for (const auto& c : session.chords()) used.push_back(c.id);
    std::vector<chord::Event> copies;
    for (auto c : chosen)
    {
        c.id = chord::firstFreeId(used);
        used.push_back(c.id);
        c.start += end - start;
        c.end += end - start;
        copies.push_back(c);
    }
    const auto result = session.updateChords(copies, "Duplicate chords");
    if (result.wasOk()) { selection.clear(); for (const auto& c : copies) selection.push_back(c.id); }
    commit(result);
}
void ChordLane::pasteAtPlayhead()
{
    const auto& clipboard = session.engineHost().clipboard->chords;
    [[maybe_unused]] const double clipboardLength = session.engineHost().clipboard->chordLength;
    if (clipboard.empty()) { if (onError) onError("Copy a chord first."); return; }
    const auto at = std::max(0.0, session.snapToGrid(session.positionInBeats(), scale, grid::Rounding::down));
    std::vector<int> used;
    for (const auto& c : session.chords()) used.push_back(c.id);
    std::vector<chord::Event> copies;
    for (auto c : clipboard)
    {
        c.id = chord::firstFreeId(used);
        used.push_back(c.id);
        c.start += at;
        c.end += at;
        copies.push_back(c);
    }
    const auto result = session.updateChords(copies, "Paste chords");
    if (result.wasOk()) { selection.clear(); for (const auto& c : copies) selection.push_back(c.id); }
    commit(result);
}
}
