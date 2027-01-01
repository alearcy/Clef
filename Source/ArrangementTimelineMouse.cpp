#include "ArrangementTimeline.h"


namespace composer
{
void Arrangement::Timeline::mouseMove(const juce::MouseEvent& e)
{
    hoverVelocity(e.position);
    updateFadeHover(e.position); // D70: handles and the crossfade chip of the part under the pointer
    if (updateStretchHover(e.position, e.mods)) return; // D71: Control over an edge band
    if (updateSlipHover(e.position, e.mods)) return; // D104: Cmd + Option over a part's body
    if (const auto quick = quickCursorAt(e.position, e.mods)) { setMouseCursor(*quick); return; } // D156
    if (owner.tool == Arrangement::Tool::cut) repaint();
    const bool partEnd = resizingPart.isValid() || trimmingPart.isValid() || (owner.tool != Arrangement::Tool::paint
        && owner.tool != Arrangement::Tool::erase && owner.tool != Arrangement::Tool::cut && owner.tool != Arrangement::Tool::glue
        && (partEndAt(e.position).has_value() || partStartAt(e.position).has_value()) && !inlineAreaAt(e.position));
    if (inLocatorBand(e.position))
    {
        setMouseCursor(locatorBand::cursor(owner.session, locatorRow(e.position), e.position.x,
                                           [this](double beat) { return xOfBeat(beat); }));
        return;
    }
    // D70: the fade handles and, with Option, the fade curves.
    if (owner.tool != Arrangement::Tool::paint && owner.tool != Arrangement::Tool::erase && owner.tool != Arrangement::Tool::cut
        && owner.tool != Arrangement::Tool::glue)
    {
        if (e.mods.isAltDown() && fadeShapeAt(e.position)) { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); return; }
        if (fadeHandleAt(e.position)) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); return; }
    }
    // D76: a cut's crossfade on an audio part: the pointed cut is the shape commands' target; its edges drag.
    if (const auto fade = owner.tool == Arrangement::Tool::select ? compFadeAt(e.position) : std::nullopt)
    {
        focusedCut = std::pair { fade->first.part, fade->first.beat };
        const bool edge = fade->second;
        if (edge != hoverFade.has_value() || (edge && (hoverFade->part != fade->first.part || hoverFade->beat != fade->first.beat)))
        {
            hoverFade = edge ? std::optional<CompFade>(fade->first) : std::nullopt;
            repaint();
        }
        if (edge) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); return; }
    }
    else if (hoverFade) { hoverFade.reset(); repaint(); }
    const bool noteEdge = !partEnd && inlineEdgeAt(e.position);
    if (const auto cut = takeEdgeAt(e.position) < 0 ? compCutAt(e.position) : std::nullopt;
        cut.has_value() != hoverCut.has_value() || (cut && hoverCut && (cut->part != hoverCut->part || cut->beat != hoverCut->beat)))
    {
        hoverCut = cut;
        repaint();
    }
    if (hoverCut) { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); return; }
    // D112: with Select's part zones the pointer shows which half does what. The Range tool keeps its own glyph, and
    // Control-drag the arrow.
    if (owner.tool == Arrangement::Tool::select && !e.mods.isCtrlDown() && !partEnd && !noteEdge && edgeAt(e.position) < 0
        && rangeRow(rowAt(e.position.y)))
    {
        if (rangeGestureAt(e.position, e.mods)) { setMouseCursor(style::toolCursor(style::Icon::range)); return; }
        if (owner.session.partZones() && partAt(e.position)) { setMouseCursor(juce::MouseCursor::DraggingHandCursor); return; }
    }
    setMouseCursor(edgeAt(e.position) >= 0 || laneEdgeAt(e.position) >= 0 || takeEdgeAt(e.position) >= 0 || inlineLaneEdgeAt(e.position) ? juce::MouseCursor::UpDownResizeCursor
                  : noteEdge             ? juce::MouseCursor::LeftRightResizeCursor
                  : inRuler(e.position)  ? (playheadGripAt(e.position.x) ? juce::MouseCursor::PointingHandCursor : style::toolCursor(style::Icon::range)) // D113
                  : partEnd              ? juce::MouseCursor::LeftRightResizeCursor
                  : inTrackColumn(e.position) ? juce::MouseCursor::NormalCursor // the tool's pointer belongs to the sequencer only
                                         : style::toolCursor(owner.currentToolIcon()));
}

std::optional<juce::MouseCursor> Arrangement::Timeline::quickCursorAt(juce::Point<float> position, juce::ModifierKeys mods) const
{
    if (!quickModifier(mods) || mods.isCtrlDown() || mods.isAnyMouseButtonDown() || position.y < bodyTop() || inTrackColumn(position)
        || inRuler(position) || inLocatorBand(position) || edgeAt(position) >= 0 || laneEdgeAt(position) >= 0) return {};
    const auto pencil = [&]() -> std::optional<juce::MouseCursor>
    { return mods.isShiftDown() ? std::nullopt : std::optional(style::toolCursor(style::Icon::draw)); };
    const int r = rowAt(position.y);
    if (r < 0) return {};
    const auto& row = rows[static_cast<size_t>(r)];
    if (row.automationLane())
    {
        const auto context = laneContext(r, position.x);
        return context && automationEditor.quickDraw(owner.session, *context, position, mods) ? pencil() : std::nullopt;
    }
    if (row.takeLane() || row.addLane) return {};
    if (const auto part = inlineAreaAt(position))
    {
        if (inlineNoteAt(*part, position)) return juce::MouseCursor(juce::MouseCursor::CopyingCursor);
        return inlineLayout(*part).notes.contains(position) ? pencil() : std::nullopt;
    }
    if (partAt(position) || partEndAt(position) || partStartAt(position)) return {};
    return row.track >= 0 && owner.session.canAcceptMidiParts(owner.session.trackIdentity(row.track)) ? pencil() : std::nullopt;
}

juce::String Arrangement::Timeline::sampleText(double beat) const
{
    const auto digits = juce::String(timecode::sampleAt(owner.session.secondsAtBeat(beat), owner.session.displaySampleRate()));
    juce::String grouped;
    for (int i = 0; i < digits.length(); ++i)
    {
        if (i > 0 && (digits.length() - i) % 3 == 0) grouped << ' ';
        grouped << digits[i];
    }
    return "sample " + grouped;
}

auto Arrangement::Timeline::bounds(const PartInfo& p) const -> juce::Rectangle<float>
{
    // Parts of a hidden (collapsed) channel keep their model position but render nowhere.
    const int row = rowOfTrack(p.track);
    if (row < 0 || (paintingTopBlock && row >= topEnd)) return { 0, -10000, 0, 0 };
    // D105: edges far outside the axis window are clipped to its neighbourhood, so the rect stays exact in
    // float; anything drawn inside a part is placed from beats (xOfBeatExact), never from a clipped edge.
    const auto left = xOfBeatExact(p.start), right = left + std::max(6.0, p.length * scale);
    const auto l = std::max(left, -farEdge), r = std::min(right, getWidth() + farEdge);
    return { static_cast<float>(l), static_cast<float>(top(row) + 3), static_cast<float>(std::max(0.0, r - l)), height(row) - 6.0f };
}

void Arrangement::Timeline::paint(juce::Graphics& g)
{
    // The rows paint twice (scrolled, then the sticky block): both passes share one set of model lookups.
    paintModel.emplace();
    // A sliced part leaves hundreds of outlines; past that, the ones no longer on screen go.
    if (++outlinePaint; waveformOutlines.size() > 4096)
        std::erase_if(waveformOutlines, [this](const auto& kept) { return kept.second.used + 2 < outlinePaint; });
    const juce::ScopeGuard forget { [this] { paintModel.reset(); } };
    paintRows(g);
    if (filter.isNotEmpty() && shownTracks() == 0)
    {
        const int left = owner.viewport.getViewPositionX();
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::body));
        g.drawText("No tracks match \"" + search.getText().trim() + "\"", left + labelWidth + 16, bodyTop() + 12, 420, 20,
                   juce::Justification::centredLeft, true);
    }
}

juce::Colour Arrangement::Timeline::trackColourAt(int index) const
{
    if (!paintModel) return owner.session.trackColour(owner.session.trackIdentity(index));
    if (paintModel->colours.empty())
    {
        trackAt(0);
        for (const auto& track : paintModel->tracks) paintModel->colours.push_back(owner.session.trackColour(track));
    }
    // An invalid identity is the selected track to the session, as it was before.
    return juce::isPositiveAndBelow(index, static_cast<int>(paintModel->colours.size())) ? paintModel->colours[static_cast<size_t>(index)]
                                                                                          : owner.session.trackColour({});
}

void Arrangement::Timeline::drawCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, bool ellipsis) const
{
    if (text.isEmpty() || !g.clipRegionIntersects(area)) return;
    if (captionGlyphs.size() > 4096) captionGlyphs.clear();
    const auto font = g.getCurrentFont();
    const auto height = static_cast<float>(area.getHeight());
    // UI14: a caption that fits is shaped once per font, text and height, whatever its width: a sticky name
    // changes the width of its area on every scroll step, and a key with the width shaped it again each time.
    const auto fullKey = font.toString() + "\n" + text + "\n" + juce::String(area.getHeight()) + "f";
    auto full = captionGlyphs.find(fullKey);
    if (full == captionGlyphs.end())
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, text, 0.0f, 0.0f);
        const auto width = glyphs.getBoundingBox(0, glyphs.getNumGlyphs(), true).getWidth();
        glyphs.justifyGlyphs(0, glyphs.getNumGlyphs(), 0.0f, 0.0f, width, height, juce::Justification::centredLeft);
        full = captionGlyphs.emplace(fullKey, std::move(glyphs)).first;
        captionWidths[fullKey] = width;
    }
    const auto place = juce::AffineTransform::translation(static_cast<float>(area.getX()), static_cast<float>(area.getY()));
    if (captionWidths[fullKey] <= static_cast<float>(area.getWidth())) { full->second.draw(g, place); return; }
    const auto key = fullKey + juce::String(area.getWidth()) + (ellipsis ? "e" : "");
    auto found = captionGlyphs.find(key);
    if (found == captionGlyphs.end())
    {
        juce::GlyphArrangement glyphs;
        const auto w = static_cast<float>(area.getWidth());
        glyphs.addCurtailedLineOfText(font, text, 0.0f, 0.0f, w, ellipsis);
        glyphs.justifyGlyphs(0, glyphs.getNumGlyphs(), 0.0f, 0.0f, w, height, juce::Justification::centredLeft);
        found = captionGlyphs.emplace(key, std::move(glyphs)).first;
    }
    found->second.draw(g, place);
}

void Arrangement::Timeline::paintRows(juce::Graphics& g)
{
    // D50: the sticky top block paints over the rows that scroll under it.
    const juce::Rectangle<int> block(0, bodyTop(), getWidth(), topBlockBottom() - bodyTop());
    if (block.isEmpty()) { paintContent(g); return; }
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.excludeClipRegion(block);
        paintContent(g);
    }
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(block);
    const juce::ScopedValueSetter<bool> topOnly(paintingTopBlock, true);
    paintContent(g);
    // A stronger 2-pixel seam marks where the pinned block ends.
    g.setColour(palette::divider.brighter(0.5f));
    g.fillRect(0, block.getBottom() - 2, getWidth(), 2);
}

void Arrangement::Timeline::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (partNameEditor.isVisible() && !finishPartRename()) return;
    // D66 addition: double-clicking a part on a take lane opens that take in the MIDI editor.
    if (const int takeRow = rowAt(e.position.y); takeRow >= 0 && rows[static_cast<size_t>(takeRow)].takeLane()
        && e.position.x >= owner.viewport.getViewPositionX() + labelWidth && takeEdgeAt(e.position) < 0)
    {
        const auto& row = rows[static_cast<size_t>(takeRow)];
        compRow = -1;
        const double beat = beatAt(e.position.x);
        for (const auto& part : partsOn(row.laneOf))
            if (beat >= part.start && beat < part.start + part.length && owner.session.partTakeCount(part.identity) > row.take)
            {
                owner.editTake(part.identity, row.take);
                return;
            }
        return;
    }
    // D77: double-click a gain point to type its level and position.
    if (owner.session.showGainLines())
        if (const auto part = partAt(e.position); part && part->audio && owner.session.canEditGainCurve(part->identity))
            if (const auto point = automationLane::pointAt(owner.session.gainLanePoints(part->identity), gainFrame(*part), e.position))
            {
                owner.editAutomationPoint(owner.session.trackIdentity(part->track), ProjectSession::gainLaneKey, *point, e.getScreenPosition(), part->identity);
                return;
            }
    if (const int laneRow = rowAt(e.position.y); laneRow >= 0 && rows[static_cast<size_t>(laneRow)].automationLane()
        && e.position.x >= owner.viewport.getViewPositionX() + labelWidth)
    {
        if (const auto context = laneContext(laneRow, e.position.x))
            if (const auto point = automationEditor.pointUnder(owner.session, *context, e.position))
                owner.editAutomationPoint(context->track, context->key, *point, e.getScreenPosition(), context->part);
        return;
    }
    if (const auto part = inlineAreaAt(e.position))
    {
        if (const auto dot = velocityDotAt(*part, e.position)) editVelocity(*part, *dot);
        return;
    }
    if (edgeAt(e.position) >= 0) return;
    const auto left = owner.viewport.getViewPositionX();
    const int rowIndex = rowAt(e.position.y);
    const auto* rowData = rowIndex >= 0 ? &rows[static_cast<size_t>(rowIndex)] : nullptr;
    if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu() && rowData != nullptr && rowData->laneOf < 0
        && e.position.x >= left + 4)
    {
        // D149: on the icon (or the glyph it would replace) the double-click opens the picker, not the name.
        if (const auto icon = headerIconArea(rowIndex); icon.expanded(2.0f).contains(e.position)
            && trackIcons::shown(owner.session.applicationSettings(), rowData->isFolder ? trackIcons::folders : trackIcons::headers))
        {
            const auto anchor = localAreaToGlobal(icon.getSmallestIntegerContainer());
            if (rowData->isFolder) owner.iconCommand(command::chooseTrackIcon, owner.session.iconTargets({}, rowData->folderID), anchor);
            else owner.chooseIconFor(owner.session.trackIdentity(rowData->track), anchor);
            return;
        }
        const auto role = rowData->track >= 0 ? owner.session.role(owner.session.trackIdentity(rowData->track))
                                              : ProjectSession::TrackRole::hybrid;
        const auto layout = headerLayout(labelWidth - rowData->depth * indentStep, height(rowIndex),
                                         headerKind(role, rowData->isFolder));
        if (e.position.x < left + 4 + std::max(20, layout.nameRight - 6)
            && e.position.y < top(rowIndex) + layout.line.getBottom())
        {
            if (rowData->isFolder) owner.renameFolder(rowData->folderID);
            else if (rowData->track >= 0) owner.renameTrack(owner.session.trackIdentity(rowData->track));
            return;
        }
    }
    if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()
        && e.position.x >= left + labelWidth)
        for (const auto& part : owner.session.parts())
            if (bounds(part).contains(e.position))
            {
                dragging = false;
                // D46: double-clicking a selected part opens the whole selection with it active. Its first click
                // collapsed the selection on release: the selection it had comes back.
                // On a single track with several MIDI parts, open every MIDI part of that track with the clicked
                // one active so the composer can scroll across them while entry zooms to the clicked part.
                const bool recent = collapsedOn == part.identity && juce::Time::getMillisecondCounterHiRes() - collapsedAt < 1000;
                if (recent && collapsedSelection.size() > 1) owner.session.selectParts(collapsedSelection, part.identity);
                else if (!part.audio)
                {
                    std::vector<juce::ValueTree> trackParts;
                    for (const auto& candidate : owner.session.parts())
                        if (!candidate.audio && candidate.track == part.track) trackParts.push_back(candidate.identity);
                    if (trackParts.size() > 1) owner.session.selectParts(trackParts, part.identity);
                    else if (!owner.session.setActivePart(part.identity)) owner.session.selectPart(part.identity);
                }
                else if (!owner.session.setActivePart(part.identity)) owner.session.selectPart(part.identity);
                collapsedSelection.clear();
                collapsedOn = {};
                // D87: an ARA part opens its plugin's editor; D73: a plain audio part the audio editor.
                if (owner.onOpenEditor) owner.onOpenEditor();
                return;
            }
    // D100: double-click on empty track-column space creates a MIDI track (Cmd+click an audio track).
    if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu() && !e.mods.isCommandDown() && e.getNumberOfClicks() == 2
        && e.position.x >= left && e.position.x < left + labelWidth
        && e.position.y >= bodyTop() && rowAt(e.position.y) < 0)
        owner.apply(owner.session.addTrack());
}

void Arrangement::Timeline::setPlayhead(double beat)
{
    if (beat == playheadBeat) return;
    const auto invalidate = [this](double position)
    {
        const auto x = xOfBeatExact(position);
        if (x >= labelWidth - 4 && x <= getWidth() + 4)
            repaint(juce::Rectangle<float>(static_cast<float>(x - 5), 0, 10, static_cast<float>(getHeight())).getSmallestIntegerContainer());
    };
    invalidate(playheadBeat);
    playheadBeat = beat;
    invalidate(playheadBeat);
}

std::vector<juce::ValueTree> Arrangement::Timeline::rowTracks() const
{
    std::vector<juce::ValueTree> tracks;
    for (const auto& row : rows)
        if (row.track >= 0) tracks.push_back(owner.session.trackIdentity(row.track));
    return tracks;
}

bool Arrangement::Timeline::selectRowTrack(int track, bool extend)
{
    return extend ? owner.session.selectTrackRange(rowTracks(), owner.session.trackIdentity(track)) : owner.session.selectTrack(track);
}

void Arrangement::Timeline::showRow(int row)
{
    const int viewY = owner.viewport.getViewPositionY(), visibleHeight = owner.viewport.getMaximumVisibleHeight();
    if (top(row) < viewY + headerHeight()) owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row) - headerHeight());
    else if (top(row + 1) > viewY + visibleHeight)
        owner.viewport.setViewPosition(owner.viewport.getViewPositionX(), top(row + 1) - visibleHeight);
}

void Arrangement::Timeline::extendTrackSelection(int direction)
{
    const auto tracks = rowTracks();
    const auto at = std::find(tracks.begin(), tracks.end(), owner.session.selectedTrackIdentity());
    if (at == tracks.end()) return;
    const auto next = (at - tracks.begin()) + direction;
    if (!juce::isPositiveAndBelow(static_cast<int>(next), static_cast<int>(tracks.size()))) return;
    const auto identity = tracks[static_cast<size_t>(next)];
    owner.session.selectTrackRange(tracks, identity);
    partKeyboardTarget = false;
    if (owner.onChanged) owner.onChanged();
    for (int row = topEnd; row < pinnedStart; ++row)
        if (rows[static_cast<size_t>(row)].track >= 0 && owner.session.trackIdentity(rows[static_cast<size_t>(row)].track) == identity) { showRow(row); break; }
    repaint();
}

void Arrangement::Timeline::selectHeaderRow(juce::Point<float> position, bool extend)
{
    const int row = rowAt(position.y);
    if (row < 0) return;
    const auto& rowData = rows[static_cast<size_t>(row)];
    const int left = owner.viewport.getViewPositionX();
    if (rowData.isFolder)
    {
        // The disclosure triangle toggles the folder; the rest of the row selects it.
        const int triangleX = left + 12 + rowData.depth * indentStep;
        if (position.x <= triangleX + 9)
            owner.session.setFolderCollapsed(rowData.folderID, !owner.session.folderCollapsed(rowData.folderID));
        if (rowData.track >= 0) selectRowTrack(rowData.track, extend);
        else owner.session.clearTrackSelection();
        owner.session.selectFolder(rowData.folderID);
        partKeyboardTarget = false;
        if (isShowing()) grabKeyboardFocus();
        if (owner.onChanged) owner.onChanged();
        repaint();
        return;
    }
    // D150: the arrow opens and closes the instrument's output channels here; the mixer has its own.
    if (outputArrowArea(row).expanded(2.0f).contains(position))
    {
        const auto track = owner.session.trackIdentity(rowData.track);
        owner.session.setOutputsCollapsed(track, false, !owner.session.outputsCollapsed(track, false));
        if (owner.onChanged) owner.onChanged();
        repaint();
        return;
    }
    // A macro lane's header selects the channel it belongs to.
    if (selectRowTrack(rowData.owner(), extend))
    {
        partKeyboardTarget = false;
        if (isShowing()) grabKeyboardFocus();
        if (owner.onChanged) owner.onChanged();
        repaint();
    }
}

void Arrangement::Timeline::mouseDown(const juce::MouseEvent& e)
{
    if (partNameEditor.isVisible() && !finishPartRename()) return;
    if (nameEditor.isVisible() && !finishRename()) return;
    dragging = scrubbingPlayhead = false;
    noteKeyboardTarget = false;
    laneKeyboardTarget = false;
    const bool inHeader = e.position.x < owner.viewport.getViewPositionX() + labelWidth;
    const int popupRow = rowAt(e.position.y);
    // D81: a click on a frozen part selects its track and says why nothing else happens.
    if (!inHeader && e.position.y >= bodyTop())
        if (const auto locked = frozenPartAt(e.position))
        {
            owner.session.selectTrack(locked->track);
            owner.showFrozenCallout(e.getScreenPosition());
            if (owner.onChanged) owner.onChanged();
            return;
        }
    // D61: the lane's own menu, on its band.
    if (e.mods.isPopupMenu() && popupRow >= 0 && rows[static_cast<size_t>(popupRow)].automationLane() && !inHeader)
    {
        const auto& row = rows[static_cast<size_t>(popupRow)];
        const auto track = owner.session.trackIdentity(row.laneOf);
        focusLane(track, row.automation);
        owner.showAutomationLaneMenu(track, row.automation, e.getScreenPosition());
        return;
    }
    // D66 addition: a take lane's bottom seam resizes that lane.
    if (const int takeEdge = takeEdgeAt(e.position); takeEdge >= 0 && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
    {
        const auto& edgeRow = rows[static_cast<size_t>(takeEdge)];
        resizingTakeTrack = owner.session.trackIdentity(edgeRow.laneOf);
        resizingTakeIndex = edgeRow.take;
        focusTake(resizingTakeTrack, resizingTakeIndex);
        resizeOriginal = resizePreview = owner.session.takeLaneHeight(resizingTakeTrack, resizingTakeIndex);
        resizeDownY = e.position.y;
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        return;
    }
    // D76: a cut crossfade's edge on an audio part sets that cut's own length (one undo step on release).
    if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu() && owner.tool == Arrangement::Tool::select)
        if (const auto fade = compFadeAt(e.position))
        {
            focusedCut = std::pair { fade->first.part, fade->first.beat };
            if (fade->second)
            {
                draggingFade = fade->first;
                fadePreview = fade->first.seconds;
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
                repaint();
                return;
            }
        }
    // D66 addition: a comp cut on a take lane is dragged between its neighbours (one undo step on release).
    if (const auto cut = e.mods.isLeftButtonDown() && !e.mods.isPopupMenu() ? compCutAt(e.position) : std::nullopt)
    {
        focusTake(cut->track, cut->take);
        draggingCut = cut;
        cutPreview = cut->beat;
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        repaint();
        return;
    }
    // D66: a take lane's band: its menu, or with Select a drag that comps the range (one undo step on release).
    focusedTakeIndex = -1;
    if (popupRow >= 0 && rows[static_cast<size_t>(popupRow)].takeLane() && !inHeader)
    {
        const auto& row = rows[static_cast<size_t>(popupRow)];
        focusTake(owner.session.trackIdentity(row.laneOf), row.take);
        if (e.mods.isRightButtonDown()) { owner.showTakeLaneMenu(e.getScreenPosition()); return; }
        focusedTakePart = {};
        for (const auto& part : partsOn(row.laneOf))
            if (const double beat = beatAt(e.position.x); beat >= part.start && beat < part.start + part.length
                && owner.session.partTakeCount(part.identity) > row.take)
                focusedTakePart = part.identity;
        // D76: Cmd-drag slips the take's audio under its part (Cmd-Alt free); the part and the comp stay.
        if (e.mods.isCommandDown() && focusedTakePart.isValid() && owner.session.isAudioTakePart(focusedTakePart))
        {
            takeSlip = TakeSlip { focusedTakePart, popupRow, row.take, beatAt(e.position.x), 0, false };
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            repaint();
            return;
        }
        if (owner.tool == Arrangement::Tool::select)
        {
            compRow = popupRow;
            compAnchor = compEnd = e.mods.isAltDown() ? beatAt(e.position.x) : owner.session.snapToGrid(beatAt(e.position.x), scale);
            repaint();
        }
        return;
    }
    // D71: Control on a part's edge band arms a stretch; released without moving, it opens the part menu.
    if (e.mods.isCtrlDown() && !e.mods.isRightButtonDown() && !inHeader && stretchTool())
        if (const auto hit = stretchEdgeAt(e.position)) { armStretch(hit->first, hit->second, e); return; }
    // D104: Cmd + Option on a part's body arms a slip; released without moving, it toggles the part as Cmd does.
    if (slipModifiers(e.mods) && e.mods.isLeftButtonDown() && !inHeader && stretchTool())
        if (const auto part = slipBodyAt(e.position)) { armSlip(*part, e); return; }
    // D112: on the timeline Control belongs to the gestures; its menus open with the right button only.
    const bool timeline = !inHeader && e.position.y >= bodyTop() && !inRuler(e.position) && !inLocatorBand(e.position);
    if (e.mods.isRightButtonDown() || (e.mods.isPopupMenu() && !timeline))
    {
        const auto row = trackAt(e.position.y);
        // D43: right-clicking the bars row sets the meter of the bar under the pointer; D44: every
        // ruler row also lists the timeline rows.
        // The empty ruler band above the tempo header opens the same rows/markers menu.
        const auto bandY = e.position.y - owner.viewport.getViewPositionY();
        if (inHeader && bandY >= 0 && bandY < rulerHeight())
        {
            partKeyboardTarget = false;
            if (isShowing()) grabKeyboardFocus();
            owner.showMeterMenu(owner.session.positionInBeats(), e.getScreenPosition(), false);
            return;
        }
        if (inRuler(e.position) || inLocatorBand(e.position))
        {
            partKeyboardTarget = false;
            if (isShowing()) grabKeyboardFocus();
            const auto y = juce::roundToInt(e.position.y) - owner.viewport.getViewPositionY();
            bool barsRow = false;
            for (const auto& row : timelineRows::layout(owner.session.rulerRows(), rulerBase))
                barsRow |= row.format == timecode::Format::bars && y >= row.top && y < row.top + row.height;
            owner.showMeterMenu(std::max(0.0, beatOfX(e.position.x)), e.getScreenPosition(), barsRow);
            return;
        }
        if (popupRow >= 0 && inHeader && rows[static_cast<size_t>(popupRow)].isFolder)
        {
            partKeyboardTarget = false;
            if (isShowing()) grabKeyboardFocus();
            owner.showFolderMenu(rows[static_cast<size_t>(popupRow)].folderID, e.getScreenPosition());
            return;
        }
        if (inHeader && e.position.y >= bodyTop())
        {
            const auto names = owner.session.trackNames();
            if (popupRow < 0)
            {
                // D100: empty track-column space offers the creation commands at the pointer.
                partKeyboardTarget = false;
                if (isShowing()) grabKeyboardFocus();
                if (owner.onEmptySpaceMenu) owner.onEmptySpaceMenu(e.getScreenPosition());
            }
            else if (row >= 0 && row < names.size())
            {
                partKeyboardTarget = false;
                if (isShowing()) grabKeyboardFocus();
                owner.showTrackMenu(owner.session.trackIdentity(row), e.getScreenPosition());
            }
        }
        else if (!inHeader && e.position.y >= bodyTop())
        {
            const auto parts = owner.session.parts();
            for (auto it = parts.rbegin(); it != parts.rend(); ++it)
                if (bounds(*it).contains(e.position))
                {
                    partKeyboardTarget = true;
                    if (isShowing()) grabKeyboardFocus();
                    owner.showPartMenu(it->identity, owner.session.trackIdentity(it->track), it->start, e.getScreenPosition());
                    return;
                }
            const auto track = owner.session.trackIdentity(row);
            if (track.isValid())
            {
                partKeyboardTarget = false;
                owner.session.selectTrack(row);
                if (isShowing()) grabKeyboardFocus();
                if (owner.onChanged) owner.onChanged();
                owner.showPartMenu({}, track, std::max(0.0, std::floor(beatOfX(e.position.x))), e.getScreenPosition());
            }
        }
        return;
    }
    if (!e.mods.isLeftButtonDown()) return;
    if (isShowing()) grabKeyboardFocus();
    // D61: a lane's bottom seam resizes it; its band is edited by the armed tool.
    if (const int laneEdge = laneEdgeAt(e.position); laneEdge >= 0)
    {
        const auto& edgeRow = rows[static_cast<size_t>(laneEdge)];
        resizingLaneTrack = owner.session.trackIdentity(edgeRow.laneOf);
        resizingLaneKey = edgeRow.automation;
        resizeOriginal = resizePreview = edgeRow.automationHeight;
        resizeDownY = e.position.y;
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        return;
    }
    if (const int laneRow = rowAt(e.position.y); laneRow >= 0 && rows[static_cast<size_t>(laneRow)].automationLane() && !inHeader)
    {
        const auto& row = rows[static_cast<size_t>(laneRow)];
        focusLane(owner.session.trackIdentity(row.laneOf), row.automation);
        const auto context = laneContext(laneRow, e.position.x);
        // D156: with Select, Cmd draws too.
        const bool quick = quickModifier(e.mods) && (context ? automationEditor.quickDraw(owner.session, *context, e.position, e.mods) : !e.mods.isShiftDown());
        const auto tool = owner.tool == Arrangement::Tool::draw || quick ? automationLane::Editor::Tool::draw
                        : owner.tool == Arrangement::Tool::paint ? automationLane::Editor::Tool::paint
                        : owner.tool == Arrangement::Tool::erase ? automationLane::Editor::Tool::erase
                        : owner.tool == Arrangement::Tool::cut ? automationLane::Editor::Tool::cut
                        : owner.tool == Arrangement::Tool::shape ? automationLane::Editor::Tool::shape
                                                                : automationLane::Editor::Tool::select;
        if (context)
            automationEditor.press(owner.session, *context, tool, e);
        else if (tool == automationLane::Editor::Tool::draw || tool == automationLane::Editor::Tool::paint
                 || tool == automationLane::Editor::Tool::shape)
            owner.apply(juce::Result::fail(noPartMessage(laneRow, e.position.x)));
        else
            automationEditor.clearSelection();
        repaint();
        return;
    }
    if (rowAt(e.position.y) >= 0 && rows[static_cast<size_t>(rowAt(e.position.y))].addLane) return;
    if (const int edge = edgeAt(e.position); edge >= 0)
    {
        partKeyboardTarget = false;
        // A visual folder row resizes its own height; a channel or bus-folder row its channel's.
        const auto& edgeRow = rows[static_cast<size_t>(edge)];
        if (edgeRow.track >= 0)
        {
            resizingTrack = owner.session.trackIdentity(edgeRow.track);
            resizeOriginal = resizePreview = owner.session.trackHeight(resizingTrack);
        }
        else
        {
            resizingFolder = edgeRow.folderID;
            resizeOriginal = resizePreview = owner.session.folderHeight(resizingFolder);
        }
        resizeDownY = e.position.y;
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        return;
    }
    if (inHeader)
    {
        // D100: Cmd+click on empty track-column space creates an audio track.
        if (e.mods.isCommandDown() && e.position.y >= bodyTop() && rowAt(e.position.y) < 0)
        {
            owner.apply(owner.session.addAudioTrack());
            return;
        }
        if (e.position.y >= bodyTop())
        {
            // A plain press on a track already in a multi-track selection keeps the selection, so dragging moves
            // them all; a release without a drag then selects that track alone.
            const int pressed = rowAt(e.position.y);
            const auto& selected = owner.session.selectedTrackIdentities();
            deferredHeaderSelect = !e.mods.isShiftDown() && pressed >= 0 && !outputArrowArea(pressed).expanded(2.0f).contains(e.position) && !rows[static_cast<size_t>(pressed)].isFolder
                && rows[static_cast<size_t>(pressed)].track >= 0 && selected.size() > 1
                && std::find(selected.begin(), selected.end(), owner.session.trackIdentity(rows[static_cast<size_t>(pressed)].track)) != selected.end();
            if (!deferredHeaderSelect) selectHeaderRow(e.position, e.mods.isShiftDown());
            // Selecting ran a refresh, which cancels gestures: arm the drag afterwards.
            const int row = rowAt(e.position.y);
            if (row >= 0 && !rows[static_cast<size_t>(row)].pinned
                && (rows[static_cast<size_t>(row)].isFolder || rows[static_cast<size_t>(row)].track >= 0))
            {
                dragArmed = true;
                dragActive = false;
                draggedTrack = rows[static_cast<size_t>(row)].isFolder ? juce::ValueTree()
                    : owner.session.trackIdentity(rows[static_cast<size_t>(row)].track);
                draggedFolder = rows[static_cast<size_t>(row)].isFolder ? rows[static_cast<size_t>(row)].folderID : juce::String();
                dragDownPoint = e.position;
                updateDropTarget(e.position);
            }
        }
        return;
    }
    if (inLocatorBand(e.position))
    {
        partKeyboardTarget = false;
        locatorGesture = locatorBand::begin(owner.session, locatorRow(e.position), e.position.x, beatAt(e.position.x),
                                            [this](double beat) { return xOfBeat(beat); });
        return;
    }
    if (inRuler(e.position))
    {
        // D113: only the playhead's grip scrubs; elsewhere a drag selects time and a click locates on release.
        if (!playheadGripAt(e.position.x)) { beginTimeline(e); return; }
        scrubbingPlayhead = true;
        scrubTo(e.position.x, true);
        return;
    }
    if (beginGainGesture(e)) return; // D77
    if (owner.tool == Arrangement::Tool::cut && e.position.y >= bodyTop())
    {
        beginCut(e);
        return;
    }
    // D79: a press on a part starts a Glue stroke; elsewhere Glue acts as Select.
    if (owner.tool == Arrangement::Tool::glue && e.position.y >= bodyTop() && !e.mods.isPopupMenu() && partAt(e.position))
    {
        beginGlue(e.position);
        return;
    }
    // D49: an inline part's note area edits notes; its label strip keeps part behaviour below.
    if (const auto part = inlineAreaAt(e.position); part && owner.tool != Arrangement::Tool::range)
    {
        beginNoteGesture(*part, e);
        return;
    }
    if (owner.tool == Arrangement::Tool::erase)
    {
        erasing = true;
        collectErase(e.position, true);
        return;
    }
    if (owner.tool == Arrangement::Tool::paint && e.position.y >= bodyTop())
    {
        beginPaint(e.position);
        repaint();
        return;
    }
    // D70: Option + vertical drag on a fade's curve steps its shape; a corner handle drags a fade.
    if (e.mods.isAltDown())
        if (const auto hit = fadeShapeAt(e.position)) { beginShapeDrag(*hit, e.position.y); return; }
    if (const auto hit = fadeHandleAt(e.position)) { beginFadeDrag(*hit, e.position.x); return; }
    if (const auto start = partStartAt(e.position))
    {
        // D05 + MIDI left-edge trim: the start moves non-destructively while the content stays in place.
        partKeyboardTarget = true;
        owner.session.selectPart(start->identity);
        if (owner.onChanged) owner.onChanged();
        if (start->audio)
        {
            const auto view = audioView(start->identity);
            if (!view) return;
            trimEarliest = owner.session.beatAtSeconds(std::max(0.0, view->startSeconds - view->offsetSeconds));
        }
        else
        {
            trimEarliest = 0.0;
        }
        trimmingPart = start->identity;
        trimOriginal = trimPreview = start->start;
        trimEnd = start->start + start->length;
        trimDownX = e.position.x;
        trimReadout.clear();
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        return;
    }
    if (const auto end = partEndAt(e.position))
    {
        partKeyboardTarget = true;
        owner.session.selectPart(end->identity);
        if (owner.onChanged) owner.onChanged();
        // Selecting refreshed the timeline and cancelled gestures; arm the resize afterwards.
        resizingPart = end->identity;
        partResizeStart = end->start;
        partResizeOriginal = partResizePreview = end->length;
        partResizeDownX = e.position.x;
        partResizeLimits.reset();
        // D05: an audio part's end stays inside its file (and cannot grow while the file is missing).
        if (const auto view = audioView(end->identity))
        {
            const auto fileEnd = view->missing ? view->startSeconds + view->lengthSeconds
                                               : view->startSeconds - view->offsetSeconds + view->sourceSeconds;
            partResizeLimits = std::make_pair(owner.session.beatAtSeconds(view->startSeconds + 0.01) - end->start,
                                              std::max(end->length, owner.session.beatAtSeconds(fileEnd) - end->start));
        }
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        return;
    }
    // D112: after the edge and fade handles, which keep their gestures in every range gesture.
    if (rangeGestureAt(e.position, e.mods)) { beginRange(e); return; }
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        if (bounds(*it).contains(e.position))
        {
            partKeyboardTarget = true;
            // D46: Shift selects the range from the last clicked part. Cmd toggles a part on release without a
            // drag; Cmd-drag copies it (the selection, when it is part of one) to the drop.
            if (e.mods.isShiftDown() && !e.mods.isCommandDown() && rangeAnchor.isValid())
            {
                selectRange(it->identity);
                if (owner.onChanged) owner.onChanged();
                return;
            }
            if (e.mods.isCommandDown())
            {
                moving = *it;
                down = e.position;
                previewStart = moving.start;
                previewTrack = moving.track;
                groupDrag = owner.session.isPartSelected(moving.identity) && owner.session.selectedArrangementParts().size() > 1;
                dragging = copyDrag = true;
                dragMoved = false;
                beginDragAutoRepeat(30);
                return;
            }
            rangeAnchor = it->identity;
            moving = *it;
            down = e.position;
            previewStart = moving.start;
            previewTrack = moving.track;
            // Pressing a part of a multi-selection keeps it for a group drag; a click without a
            // drag collapses the selection to that part on release.
            // With several tracks selected, the parts that start with it on those tracks move along.
            const auto targets = gestureParts(moving, Align::start);
            const bool selected = owner.session.isPartSelected(moving.identity);
            const auto tracks = selectGestureParts(moving, targets);
            if (owner.onChanged) owner.onChanged();
            dragging = true;
            groupDrag = targets.size() > 1;
            collapseReopens = selected;
            draggedTracks = tracks;
            dragMoved = false;
            beginDragAutoRepeat(30);
            return;
        }
    if (e.position.y >= bodyTop())
    {
        partKeyboardTarget = false;
        const auto track = trackAt(e.position.y);
        // Drawing stays on hybrid channels; FX returns and buses never host clips.
        const bool quick = quickModifier(e.mods) && !e.mods.isShiftDown(); // D156
        if ((owner.tool == Arrangement::Tool::draw || quick) && track >= 0 && track < owner.session.trackNames().size()
            && owner.session.canAcceptMidiParts(owner.session.trackIdentity(track)))
        {
            partKeyboardTarget = true;
            owner.apply(owner.session.addPart(track, std::max(0.0, std::floor(beatOfX(e.position.x)))));
        }
        else
        {
            if (owner.session.selectTrack(track) && owner.onChanged) owner.onChanged();
            // D46: with Select, a drag from empty track space draws a part marquee.
            if (owner.tool == Arrangement::Tool::select || owner.tool == Arrangement::Tool::shape)
            {
                marqueeArmed = true;
                marqueeExtend = e.mods.isShiftDown() || e.mods.isCommandDown();
                marqueeDown = e.position;
                marqueeRect = {};
                marqueeHits.clear();
            }
        }
    }
}

bool Arrangement::Timeline::keyPressed(const juce::KeyPress& key)
{
    // Native text keys must not become part/track commands.
    if (nameEditor.isVisible() || partNameEditor.isVisible()) return false;
    if (noteGesture != NoteGesture::none)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) cancelNoteGesture();
        return true; // Do not let editing shortcuts mutate the project mid-gesture.
    }
    if (resizingPart.isValid() || stretchDrag || slipDrag)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey))
        {
            cancel();
            owner.refresh(); // discard a widened preview and restore the timeline geometry
        }
        return true; // Do not let editing shortcuts mutate the project mid-gesture.
    }
    if (resizingTrack.isValid() || resizingFolder.isNotEmpty() || locatorGesture)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) cancel();
        return true; // Do not let editing shortcuts mutate the project mid-gesture.
    }
    if (automationEditor.active() || resizingLaneTrack.isValid() || resizingTakeTrack.isValid() || draggingCut || draggingFade || takeSlip)
    {
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) { cancel(); repaint(); }
        return true;
    }
    // D61: Delete removes the selected automation points before any track or part command sees it.
    if (automationEditor.hasSelection() && (key == juce::KeyPress(juce::KeyPress::deleteKey) || key == juce::KeyPress(juce::KeyPress::backspaceKey)))
    {
        owner.apply(automationEditor.deleteSelection(owner.session));
        owner.refresh();
        return true;
    }
    if (key == juce::KeyPress(juce::KeyPress::escapeKey) && (owner.session.rangeSelection() || owner.session.timelineSelection() || timelineDrag))
    {
        rangeDrag.reset();
        timelineDrag.reset(); // D113
        owner.session.clearRange();
        if (owner.onChanged) owner.onChanged();
        repaint();
        return true;
    }
    if (key == juce::KeyPress(juce::KeyPress::escapeKey))
    {
        if (marqueeArmed) { cancel(); return true; }
        if (clearPartSelection()) return true;
    }
    if (owner.onCommandKey && owner.onCommandKey(key, partKeyboardTarget)) return true;
    const int code = key.getKeyCode();
    if (partKeyboardTarget && noteKeyboardTarget
        && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey
            || code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
    {
        const auto selection = noteSelection();
        if (!selection.empty())
        {
            std::vector<NoteEdit> selected;
            PartInfo targetPart = notePart;
            if (targetPart.identity.isValid() && inlinePart(targetPart))
                for (const auto& n : inlineNotesOf(targetPart))
                    if (contains(selection, n.identity)) selected.push_back(n);
            if (selected.empty())
                for (const auto& part : owner.session.parts())
                {
                    if (!inlinePart(part)) continue;
                    std::vector<NoteEdit> found;
                    for (const auto& n : inlineNotesOf(part))
                        if (contains(selection, n.identity)) found.push_back(n);
                    if (!found.empty()) { targetPart = part; selected = std::move(found); break; }
                }
            if (!selected.empty())
            {
                notePart = targetPart;
                const double grid = owner.session.gridStep(targetPart.start + selected.front().value.start, scale);
                const double step = key.getModifiers().isShiftDown() ? 4.0 : (grid > 0.0 ? grid : 0.25);
                const int pitchStep = key.getModifiers().isShiftDown() ? 12 : 1;
                if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
                    selected = movedNotes(selected, targetPart.length, code == juce::KeyPress::leftKey ? -step : step, 0, targetPart.start);
                else
                    selected = movedNotes(selected, targetPart.length, 0, code == juce::KeyPress::upKey ? pitchStep : -pitchStep, targetPart.start);
                owner.apply(owner.session.editNotes(toFrame(std::move(selected))));
                owner.refresh();
                return true;
            }
        }
    }
    if (owner.onCommandKey) return false;
    for (int action = 1; action <= 5; ++action)
    {
        const bool alternateDelete = action == 4 && key == juce::KeyPress(juce::KeyPress::deleteKey);
        if (key != partShortcut(action) && !alternateDelete) continue;
        if (action == 4 && !partKeyboardTarget)
        {
            owner.confirmDeleteTracks(owner.session.selectedTrackIdentities());
            return true;
        }
        if (action != 5 && (!partKeyboardTarget || !owner.session.activeArrangementPart().isValid())) return false;
        if (action == 5 && (!owner.session.canPastePart() || !owner.session.selectedTrackIdentity().isValid())) return false;
        cancel();
        owner.performPartAction(action, owner.session.activeArrangementPart(), owner.session.selectedTrackIdentity(),
                                owner.session.positionInBeats());
        if (action == 3 || action == 5) partKeyboardTarget = true;
        return true;
    }
    return false;
}

void Arrangement::Timeline::mouseDrag(const juce::MouseEvent& e)
{
    if (rangeDrag) { dragRange(e); return; } // D112
    if (timelineDrag) { dragTimeline(e); return; } // D113
    if (stretchDrag) { dragStretch(e); return; } // D71
    if (slipDrag) { dragSlip(e); return; } // D104
    if (gainDrag) { dragGain(e); return; } // D77
    if (automationEditor.active()) { automationEditor.drag(e); repaint(); return; }
    if (compRow >= 0)
    {
        compEnd = e.mods.isAltDown() ? beatAt(e.position.x) : owner.session.snapToGrid(beatAt(e.position.x), scale);
        repaint();
        return;
    }
    if (draggingFade)
    {
        // D76: the crossfade stays centred on its cut, so the dragged edge sets half of it; whole ms, Alt free.
        const double at = owner.session.secondsAtBeat(draggingFade->beat);
        double length = std::clamp(2.0 * std::abs(owner.session.secondsAtBeat(beatAt(e.position.x)) - at), 0.0, audioTakes::maximumFade);
        if (!e.mods.isAltDown()) length = std::round(length * 1000.0) / 1000.0;
        fadePreview = length;
        repaint();
        return;
    }
    if (takeSlip)
    {
        const double beat = beatOfX(e.position.x);
        takeSlip->snapped = !e.mods.isAltDown();
        takeSlip->beats = takeSlip->snapped ? owner.session.snapToGrid(std::max(0.0, beat), scale) - owner.session.snapToGrid(takeSlip->downBeat, scale)
                                            : beat - takeSlip->downBeat;
        repaint();
        return;
    }
    if (draggingCut)
    {
        // Snapped (Alt: free); the narrowed section keeps at least one grid step (Alt: one tick).
        const double beat = beatAt(e.position.x);
        const double step = e.mods.isAltDown() ? 1.0 / 960.0 : std::max(1.0 / 960.0, owner.session.gridStep(beat, scale));
        const double wanted = e.mods.isAltDown() ? beat : owner.session.snapToGrid(beat, scale);
        if (draggingCut->low + step <= draggingCut->high - step)
            cutPreview = std::clamp(wanted, draggingCut->low + step, draggingCut->high - step);
        repaint();
        return;
    }
    if (resizingLaneTrack.isValid())
    {
        resizePreview = trackHeight::nearest(resizeOriginal + juce::roundToInt(e.position.y - resizeDownY));
        updateHeight();
        return;
    }
    if (resizingTakeTrack.isValid())
    {
        resizePreview = std::clamp(resizeOriginal + juce::roundToInt(e.position.y - resizeDownY), trackHeight::minimum, trackHeight::maximum);
        updateHeight();
        return;
    }
    if (noteGesture != NoteGesture::none) { dragNoteGesture(e); return; }
    if (erasing) { collectErase(e.position, false); return; }
    if (cutting) { extendCut(e); return; }
    if (gluing) { extendGlue(e.position); return; }
    if (painting) { extendPaint(e.position.x); return; }
    if (locatorGesture)
    {
        // D39 snap at the sequencer scale; Alt bypasses it.
        locatorBand::update(*locatorGesture, beatAt(e.position.x), [this, alt = e.mods.isAltDown()](double beat)
        { return alt ? beat : owner.session.snapToGrid(beat, scale); });
        lane.repaint();
        return;
    }
    if (fadeDrag || shapeDrag) { dragFade(e); return; } // D70
    if (trimmingPart.isValid())
    {
        if (const auto view = audioView(trimmingPart))
        {
            auto start = snapAudio(trimOriginal + (e.position.x - trimDownX) / scale, e.mods.isAltDown());
            trimPreview = std::clamp(start, std::min(trimEarliest, trimOriginal), std::max(trimEarliest, trimEnd - 1.0 / 960.0));
            // The peacock readout: the new start and the offset into the file.
            const auto seconds = owner.session.secondsAtBeat(trimPreview);
            trimReadout = "Start " + clockText(seconds) + juce::String::fromUTF8(" · offset +")
                        + juce::String(std::max(0.0, view->offsetSeconds + seconds - view->startSeconds), 3) + " s";
            if (atSampleDepth(trimPreview)) // D105: the start to a tenth of a millisecond, and its sample
                trimReadout = "Start " + clockText(seconds, 4) + juce::String::fromUTF8(" · ") + sampleText(trimPreview) + juce::String::fromUTF8(" · offset +")
                            + juce::String(std::max(0.0, view->offsetSeconds + seconds - view->startSeconds), 4) + " s";
        }
        else
        {
            auto start = trimOriginal + (e.position.x - trimDownX) / scale;
            if (!e.mods.isAltDown()) start = owner.session.snapToGrid(start, scale);
            trimPreview = std::clamp(start, trimEarliest, std::max(trimEarliest, trimEnd - 1.0 / 960.0));
            trimReadout = "Start " + owner.session.formatPosition(timecode::Format::bars, trimPreview)
                        + juce::String::fromUTF8(" · ") + barsLength(trimPreview, trimEnd - trimPreview);
        }
        repaint();
        return;
    }
    if (resizingPart.isValid())
    {
        const auto minimumEnd = partResizeStart + (partResizeLimits ? partResizeLimits->first : 1.0);
        const auto maximumEnd = std::max(minimumEnd, partResizeLimits ? partResizeStart + partResizeLimits->second : 1000000.0);
        auto end = partResizeStart + partResizeOriginal + (e.position.x - partResizeDownX) / scale;
        // D39: the project grid at the sequencer scale; Alt bypasses it. D105: whole samples for audio at sample depth.
        if (owner.session.isAudioPart(resizingPart)) end = snapAudio(end, e.mods.isAltDown());
        else if (!e.mods.isAltDown()) end = owner.session.snapToGrid(end, scale);
        end = std::clamp(end, minimumEnd, maximumEnd);
        partResizePreview = end - partResizeStart;
        if (const auto needed = end + 16 / scale; needed > axisEnd) { axisEnd = needed; owner.layoutAxis(owner.horizontalView()); }
        repaint();
        return;
    }
    if (dragArmed)
    {
        if (!dragActive && std::abs(e.position.y - dragDownPoint.y) < 4
            && std::abs(e.position.x - dragDownPoint.x) < 6) return;
        if (!std::exchange(dragActive, true)) beginDragAutoRepeat(30); // keeps scrolling while the pointer rests at an edge
        updateDropTarget(scrollTrackDrag(e.position));
        repaint();
        return;
    }
    if (scrubbingPlayhead)
    {
        scrubTo(e.position.x, false);
        return;
    }
    if (resizingTrack.isValid() || resizingFolder.isNotEmpty())
    {
        // The edge snaps to the nearest preset height while it is dragged.
        resizePreview = trackHeight::nearest(resizeOriginal + juce::roundToInt(e.position.y - resizeDownY));
        updateHeight();
        return;
    }
    if (marqueeArmed)
    {
        marqueeRect = juce::Rectangle<float>(marqueeDown, e.position);
        marqueeHits.clear();
        for (const auto& part : owner.session.parts())
            if (bounds(part).intersects(marqueeRect)) marqueeHits.push_back(part.identity);
        repaint();
        return;
    }
    if (!dragging) return;
    if (e.position.getDistanceFrom(down) > 2.0f) dragMoved = true;
    // A click that has not moved leaves the part exactly where it was: nothing snaps to the grid until a real drag.
    if (!dragMoved) return;
    const auto start = moving.start + (e.position.x - down.x) / scale;
    // A group stops where its earliest part reaches the project start.
    double groupStart = moving.start;
    if (groupDrag)
        for (const auto& part : owner.session.parts())
            if (owner.session.isPartSelected(part.identity)) groupStart = std::min(groupStart, part.start);
    const auto landed = moving.audio ? snapAudio(start, e.mods.isAltDown()) : e.mods.isAltDown() ? start : owner.session.snapToGrid(start, scale);
    previewStart = std::max(moving.start - groupStart, landed);
    previewTrack = e.position.y < bodyTop() ? 0 : trackAt(e.position.y);
    // A part can only land on a musical channel: the pinned block is not a clip lane.
    if (previewTrack < 0) previewTrack = std::max(0, owner.session.musicalTrackCount() - 1);
    // Auto-scroll horizontally (and vertically) when dragging a part toward or past the viewport edges.
    if (dragMoved)
    {
        const int viewX = owner.viewport.getViewPositionX();
        const int viewY = owner.viewport.getViewPositionY();
        const int visibleW = owner.viewport.getMaximumVisibleWidth();
        const int visibleH = owner.viewport.getMaximumVisibleHeight();
        const float relX = e.position.x - static_cast<float>(viewX);
        const float relY = e.position.y - static_cast<float>(viewY);
        constexpr float edgeMargin = 36.0f;
        int nextX = viewX, nextY = viewY;
        if (relX > static_cast<float>(visibleW) - edgeMargin)
        {
            const int step = std::clamp(juce::roundToInt((relX - (static_cast<float>(visibleW) - edgeMargin)) * 0.45f) + 6, 6, 48);
            nextX = viewX + step;
            const double needed = beatOfX(static_cast<float>(nextX + visibleW)) + 16.0 / scale;
            if (needed > axisEnd)
            {
                axisEnd = needed;
                owner.layoutAxis(static_cast<double>(nextX) + axisOffset);
                nextX = owner.viewport.getViewPositionX();
            }
        }
        else if (relX < static_cast<float>(labelWidth) + edgeMargin && viewX > 0)
        {
            const int step = std::clamp(juce::roundToInt((static_cast<float>(labelWidth) + edgeMargin - relX) * 0.45f) + 6, 6, 48);
            nextX = std::max(0, viewX - step);
        }
        if (relY > static_cast<float>(visibleH) - 28.0f)
            nextY = std::min(std::max(0, getHeight() - visibleH), viewY + 14);
        else if (relY < static_cast<float>(headerHeight()) + 28.0f && viewY > 0)
            nextY = std::max(0, viewY - 14);
        if (nextX != owner.viewport.getViewPositionX() || nextY != owner.viewport.getViewPositionY())
            owner.viewport.setViewPosition(nextX, nextY);
    }
    repaint();
}

void Arrangement::Timeline::mouseUp(const juce::MouseEvent& e)
{
    if (rangeDrag) { finishRange(); return; } // D112
    if (timelineDrag) { finishTimeline(e); return; } // D113
    if (stretchDrag) { finishStretch(); return; } // D71
    if (slipDrag) { finishSlip(); return; } // D104
    if (draggingFade)
    {
        const auto fade = *draggingFade;
        draggingFade.reset();
        if (std::abs(fadePreview - fade.seconds) > 1.0e-9)
        {
            const auto result = owner.session.setCompCrossfade(fade.part, fade.beat, fadePreview);
            owner.apply(result);
            if (result.wasOk() && owner.onReadout) owner.onReadout("Comp crossfade " + juce::String(juce::roundToInt(fadePreview * 1000.0)) + " ms");
            owner.refresh();
        }
        repaint();
        return;
    }
    if (takeSlip)
    {
        const auto slip = *takeSlip;
        takeSlip.reset();
        if (std::abs(slip.beats) > 1.0e-9)
        {
            const double seconds = owner.session.secondsAtBeat(slip.downBeat + slip.beats) - owner.session.secondsAtBeat(slip.downBeat);
            owner.apply(owner.session.slipTake(slip.part, slip.take, seconds));
            owner.refresh();
        }
        repaint();
        return;
    }
    if (draggingCut)
    {
        const auto cut = *draggingCut;
        const double to = cutPreview;
        draggingCut.reset();
        hoverCut.reset();
        if (std::abs(to - cut.beat) > 1.0e-9)
        {
            const auto result = owner.session.moveCompBoundary(cut.part, cut.beat, to);
            owner.apply(result);
            if (result.wasOk() && owner.onReadout) owner.onReadout("Comp cut moved to " + owner.session.formatPosition(timecode::Format::bars, to));
            owner.refresh();
        }
        repaint();
        return;
    }
    if (compRow >= 0)
    {
        const auto row = rows[static_cast<size_t>(std::min(compRow, static_cast<int>(rows.size()) - 1))];
        const double a = std::min(compAnchor, compEnd), b = std::max(compAnchor, compEnd);
        compRow = -1;
        if (row.takeLane() && b > a)
        {
            const auto track = owner.session.trackIdentity(row.laneOf);
            const auto result = owner.session.compTake(track, row.take, a, b);
            owner.apply(result);
            if (result.wasOk() && owner.onReadout)
                owner.onReadout("Comp take: " + owner.session.takeLaneName(owner.session.trackIdentity(row.laneOf), row.take) + " on "
                                + owner.session.formatPosition(timecode::Format::bars, a) + juce::String::fromUTF8("\xe2\x80\x93")
                                + owner.session.formatPosition(timecode::Format::bars, b));
            owner.refresh();
        }
        repaint();
        return;
    }
    if (gainDrag)
    {
        gainDrag.reset();
        setMouseCursor(juce::MouseCursor::NormalCursor);
        owner.refresh();
        return;
    }
    if (automationEditor.active())
    {
        const auto result = automationEditor.release(owner.session);
        owner.apply(result);
        owner.refresh();
        return;
    }
    if (resizingLaneTrack.isValid())
    {
        const auto track = resizingLaneTrack;
        const auto key = resizingLaneKey;
        const int value = resizePreview;
        resizingLaneTrack = {};
        resizingLaneKey.clear();
        owner.apply(owner.session.setAutomationLaneHeight(track, key, value));
        updateHeight();
        setMouseCursor(style::toolCursor(owner.currentToolIcon()));
        return;
    }
    if (resizingTakeTrack.isValid())
    {
        const auto track = resizingTakeTrack;
        const int take = resizingTakeIndex, value = resizePreview;
        resizingTakeTrack = {};
        resizingTakeIndex = -1;
        owner.apply(owner.session.setTakeLaneHeight(track, take, value));
        updateHeight();
        setMouseCursor(style::toolCursor(owner.currentToolIcon()));
        return;
    }
    if (noteGesture != NoteGesture::none) { commitNoteGesture(); pointAgain(e.position, e.mods.withoutMouseButtons()); return; }
    if (locatorGesture)
    {
        const auto gesture = *locatorGesture;
        locatorGesture.reset();
        lane.repaint();
        if (gesture.moved) owner.apply(locatorBand::commit(owner.session, gesture));
        return;
    }
    if (cutting)
    {
        const auto targets = cutTargets;
        const auto beats = cutBeats;
        cancelCut();
        owner.cutParts(targets, beats);
        return;
    }
    if (gluing)
    {
        const auto targets = glueTargets();
        cancelGlue();
        if (owner.onGlue && owner.session.glueGroups(targets).size() > 0) owner.onGlue(targets);
        return;
    }
    if (erasing || painting)
    {
        const auto erased = eraseTargets;
        const auto painted = paintPreview;
        erasing = painting = false;
        eraseTargets.clear();
        paintPreview.clear();
        repaint();
        if (!erased.empty()) owner.apply(owner.session.deleteParts(erased));
        else if (!painted.empty()) owner.apply(owner.session.addParts(painted));
        return;
    }
    if (fadeDrag || shapeDrag) { endFadeGesture(); return; } // D70
    if (trimmingPart.isValid())
    {
        const auto target = std::exchange(trimmingPart, {});
        const auto start = trimPreview;
        repaint();
        if (std::abs(start - trimOriginal) > 1.0e-9) owner.apply(owner.session.trimPartStart(target, start));
        return;
    }
    if (resizingPart.isValid())
    {
        const auto target = resizingPart;
        const auto length = partResizePreview;
        resizingPart = {};
        repaint();
        const auto result = owner.session.resizePart(target, length);
        owner.apply(result);
        if (result.failed()) owner.refresh(); // restore the preview width after a blocked trim
        return;
    }
    if (dragArmed)
    {
        const bool dragged = dragActive;
        finishTrackDrag();
        if (std::exchange(deferredHeaderSelect, false) && !dragged) selectHeaderRow(dragDownPoint, false);
        return;
    }
    deferredHeaderSelect = false;
    scrubbingPlayhead = false;
    if (resizingTrack.isValid() || resizingFolder.isNotEmpty())
    {
        const auto target = resizingTrack;
        const auto folder = resizingFolder;
        const int value = resizePreview;
        resizingTrack = {};
        resizingFolder.clear();
        owner.apply(folder.isNotEmpty() ? owner.session.setFolderHeight(folder, value) : owner.session.setTrackHeight(target, value));
        updateHeight();
        setMouseCursor(style::toolCursor(owner.currentToolIcon()));
        return;
    }
    if (marqueeArmed)
    {
        marqueeArmed = false;
        const auto hits = marqueeHits;
        marqueeHits.clear();
        marqueeRect = {};
        repaint();
        if (hits.empty())
        {
            // Empty space deselects the parts; Shift adds to the selection, so it keeps it.
            if (!marqueeExtend) clearPartSelection();
            return;
        }
        auto selection = marqueeExtend ? owner.session.selectedArrangementParts() : std::vector<juce::ValueTree>{};
        for (const auto& hit : hits)
            if (std::find(selection.begin(), selection.end(), hit) == selection.end()) selection.push_back(hit);
        owner.session.selectParts(selection, marqueeExtend ? owner.session.selectedPart() : hits.front());
        partKeyboardTarget = true;
        if (owner.onChanged) owner.onChanged();
        return;
    }
    if (!dragging) return;
    dragging = false;
    beginDragAutoRepeat(0);
    if (std::exchange(copyDrag, false))
    {
        const bool group = std::exchange(groupDrag, false);
        if (!dragMoved)
        {
            togglePart(moving.identity);
            if (owner.onChanged) owner.onChanged();
        }
        else owner.apply(owner.session.copyParts(group ? owner.session.selectedArrangementParts() : std::vector<juce::ValueTree> { moving.identity },
                                                 previewTrack - moving.track, previewStart - moving.start));
        repaint();
        return;
    }
    const bool group = std::exchange(groupDrag, false);
    const auto tracks = std::exchange(draggedTracks, std::nullopt);
    if (dragMoved)
    {
        const auto result = group ? owner.session.moveParts(owner.session.selectedArrangementParts(), previewTrack - moving.track,
                                                            previewStart - moving.start)
                                  : owner.session.movePart(moving.identity, previewTrack, previewStart);
        // The move selected one track; the parts of a sideways one are still on the selected tracks.
        if (tracks && previewTrack == moving.track) owner.session.restoreTrackSelection(*tracks);
        owner.apply(result);
    }
    else if (group || tracks)
    {
        if (group && collapseReopens)
        {
            collapsedSelection = owner.session.selectedArrangementParts();
            collapsedOn = moving.identity;
            collapsedAt = juce::Time::getMillisecondCounterHiRes();
        }
        owner.session.selectPart(moving.identity);
        if (owner.onChanged) owner.onChanged();
    }
    repaint();
}

bool Arrangement::Timeline::clearPartSelection()
{
    if (owner.session.selectedArrangementParts().empty()) return false;
    owner.session.clearPartSelection();
    partKeyboardTarget = false;
    if (owner.onChanged) owner.onChanged();
    repaint();
    return true;
}

void Arrangement::Timeline::cancel()
{
    beginDragAutoRepeat(0);
    automationEditor.cancel();
    gainDrag.reset();
    if (rangeDrag) { rangeDrag.reset(); repaint(); } // D112
    if (timelineDrag) { timelineDrag.reset(); repaint(); } // D113
    if (compRow >= 0) { compRow = -1; repaint(); }
    if (draggingCut) { draggingCut.reset(); repaint(); }
    if (draggingFade || takeSlip) { draggingFade.reset(); takeSlip.reset(); repaint(); } // D76
    if (resizingLaneTrack.isValid()) { resizingLaneTrack = {}; resizingLaneKey.clear(); updateHeight(); }
    if (resizingTakeTrack.isValid()) { resizingTakeTrack = {}; resizingTakeIndex = -1; updateHeight(); }
    cancelNoteGesture();
    abortStatePaint();
    erasing = painting = false;
    eraseTargets.clear();
    paintPreview.clear();
    cancelCut();
    cancelGlue();
    dragArmed = dragActive = false;
    draggedTrack = {};
    draggedFolder.clear();
    dropRow = dropIntoFolderRow = -1;
    dropDepth = 0;
    dropBeforeFolder.clear();
    dragging = scrubbingPlayhead = groupDrag = copyDrag = false;
    draggedTracks.reset();
    if (marqueeArmed) { marqueeArmed = false; marqueeHits.clear(); marqueeRect = {}; repaint(); }
    if (locatorGesture) { locatorGesture.reset(); lane.repaint(); }
    resizingPart = {};
    partResizePreview = 0;
    if (trimmingPart.isValid()) { trimmingPart = {}; repaint(); } // D05
    if (fadeDrag || shapeDrag) { fadeDrag.reset(); shapeDrag.reset(); repaint(); } // D70
    if (stretchDrag || stretchHover) { stretchDrag.reset(); stretchHover.reset(); repaint(); } // D71
    if (slipDrag) { slipDrag.reset(); repaint(); } // D104
    slipHover = false;
    if (resizingTrack.isValid() || resizingFolder.isNotEmpty())
    {
        resizingTrack = {};
        resizingFolder.clear();
        updateHeight();
        setMouseCursor(style::toolCursor(owner.currentToolIcon()));
    }
}

void Arrangement::Timeline::updateDropTarget(juce::Point<float> point)
{
    const auto folderDepth = [this](juce::String id)
    {
        int depth = 0;
        for (auto parent = folderOf(id).parent; parent.isNotEmpty(); parent = folderOf(parent).parent) ++depth;
        return depth;
    };
    const auto isDescendantOf = [this](const juce::String& candidate, const juce::String& ancestor)
    {
        if (ancestor.isEmpty() || candidate.isEmpty()) return false;
        if (candidate == ancestor) return true;
        for (auto p = folderOf(candidate).parent; p.isNotEmpty(); p = folderOf(p).parent)
            if (p == ancestor) return true;
        return false;
    };
    const auto isSelfOrDescendant = [&](const juce::String& candidate)
    {
        return draggedFolder.isNotEmpty() && isDescendantOf(candidate, draggedFolder);
    };
    const auto rowFolder = [this](int r)
    {
        const auto& item = rows[static_cast<size_t>(r)];
        return item.isFolder ? item.folderID : owner.session.trackFolder(owner.session.trackIdentity(item.owner()));
    };
    const auto trackIndexOfIdentity = [this](const juce::ValueTree& identity)
    {
        const int count = owner.session.trackNames().size();
        for (int i = 0; i < count; ++i)
            if (owner.session.trackIdentity(i) == identity) return i;
        return -1;
    };
    const auto firstTrackIndexFrom = [&](int startRow)
    {
        for (int i = startRow; i < pinnedStart; ++i)
        {
            const auto& item = rows[static_cast<size_t>(i)];
            if (!item.isFolder && item.track >= 0) return item.track;
            if (item.isFolder)
            {
                const auto deep = owner.session.folderTracksDeep(item.folderID);
                if (!deep.empty())
                    if (const int idx = trackIndexOfIdentity(deep.front()); idx >= 0) return idx;
                if (const auto anchor = folderOf(item.folderID).beforeTrack; anchor.isNotEmpty())
                {
                    const int count = owner.session.trackNames().size();
                    for (int t = 0; t < count; ++t)
                        if (owner.session.trackIdentity(t)[tracktion::IDs::id].toString() == anchor) return t;
                }
            }
        }
        return owner.session.trackNames().size();
    };
    const auto afterCollapsedFolderTrackIndex = [&](const juce::String& folderID, int fallbackRow)
    {
        const auto deep = owner.session.folderTracksDeep(folderID);
        int highest = -1;
        for (const auto& state : deep)
            highest = std::max(highest, trackIndexOfIdentity(state));
        if (highest >= 0) return highest + 1;
        return firstTrackIndexFrom(fallbackRow);
    };

    const int row = rowAt(point.y);
    // Dropping on the central band of a folder header targets the folder directly ("Into <Folder>").
    if (!browserDrop && row >= 0 && row < pinnedStart && rows[static_cast<size_t>(row)].isFolder
        && !isSelfOrDescendant(rows[static_cast<size_t>(row)].folderID))
    {
        const float relY = (point.y - static_cast<float>(top(row))) / std::max(1.0f, static_cast<float>(height(row)));
        if (relY >= 0.25f && relY <= 0.75f)
        {
            const auto targetFolder = rows[static_cast<size_t>(row)].folderID;
            dropIntoFolderRow = row;
            dropRow = row + 1;
            dropFolder = targetFolder;
            dropDepth = rows[static_cast<size_t>(row)].depth + 1;
            dropBeforeFolder.clear();
            dropTrackIndex = afterCollapsedFolderTrackIndex(targetFolder, row + 1);
            return;
        }
    }

    dropIntoFolderRow = -1;
    int insertion = row < 0 ? (point.y < bodyTop() ? 0 : pinnedStart)
        : (point.y < top(row) + height(row) * 0.5f ? row : row + 1);
    // Pinned channels keep their block order, so a musical channel can never be dropped inside it.
    insertion = std::min(insertion, pinnedStart);
    dropRow = insertion;

    const float relX = point.x - static_cast<float>(owner.viewport.getViewPositionX());
    juce::String folder;
    if (insertion > 0)
    {
        const auto aboveFolder = rowFolder(insertion - 1);
        const auto belowFolder = insertion < pinnedStart ? rowFolder(insertion) : juce::String();
        const auto belowParent = insertion < pinnedStart
            ? (rows[static_cast<size_t>(insertion)].isFolder
                ? folderOf(rows[static_cast<size_t>(insertion)].folderID).parent
                : belowFolder)
            : juce::String();
        if (aboveFolder.isNotEmpty())
        {
            const bool insideSameFolder = belowFolder.isNotEmpty()
                && (belowFolder == aboveFolder || isDescendantOf(belowFolder, aboveFolder));
            if (insideSameFolder)
            {
                folder = aboveFolder;
            }
            else if (row != insertion - 1 || (!browserDrop && rows[static_cast<size_t>(insertion - 1)].isFolder))
            {
                // Past the folder's last row (into empty space, onto a following row, or onto the
                // bottom strip of a collapsed/empty folder header): place after/outside the folder.
                folder = row != insertion - 1 ? belowParent : folderOf(aboveFolder).parent;
            }
            else
            {
                // On the bottom half of a folder's last child: cursor indented to the right stays
                // inside the folder; pulled to the left places after/outside it.
                const float insideThreshold = static_cast<float>((folderDepth(aboveFolder) + 1) * indentStep + 14);
                if (relX >= insideThreshold)
                    folder = aboveFolder;
                else
                    folder = relX < 14.0f ? juce::String() : folderOf(aboveFolder).parent;
            }
        }
    }
    while (isSelfOrDescendant(folder))
        folder = folderOf(folder).parent;

    dropFolder = folder;
    dropDepth = folder.isEmpty() ? 0 : folderDepth(folder) + 1;
    dropBeforeFolder = insertion < pinnedStart && rows[static_cast<size_t>(insertion)].isFolder
        ? rows[static_cast<size_t>(insertion)].folderID : juce::String();

    int trackIndex = firstTrackIndexFrom(insertion);
    if (insertion > 0 && rows[static_cast<size_t>(insertion - 1)].isFolder)
    {
        const auto& prev = rows[static_cast<size_t>(insertion - 1)];
        if (owner.session.folderCollapsed(prev.folderID) && folder != prev.folderID && !isDescendantOf(folder, prev.folderID))
            trackIndex = afterCollapsedFolderTrackIndex(prev.folderID, insertion);
    }
    dropTrackIndex = trackIndex;
}

void Arrangement::Timeline::updateChordDrop(const std::vector<int>& ids, juce::Point<float> at, double grabOffset)
{
    chordDrop.clear();
    chordDropRow = -1;
    const int row = rowAt(at.y);
    if (row < 0 || rows[static_cast<size_t>(row)].track < 0 || at.x < owner.viewport.getViewPositionX() + labelWidth) return;
    // D100: chords become notes on MIDI tracks only.
    if (!trackKind::isMidi(owner.session.trackIdentity(rows[static_cast<size_t>(row)].track))) return;
    const bool free = juce::ModifierKeys::currentModifiers.isAltDown();
    // The chords keep the place the pointer holds them at: dragged straight down, the ghost
    // sits exactly under the chord's own segment.
    const auto beat = std::max(0.0, beatAt(at.x) - grabOffset);
    chordDrop = ChordLane::movedTo(owner.session, ids, free ? beat : std::max(0.0, owner.session.snapToGrid(beat, scale)));
    if (!chordDrop.empty()) chordDropRow = row;
}

void Arrangement::Timeline::paintChordDrop(juce::Graphics& g, int left)
{
    if (chordDropRow < 0 || chordDrop.empty()) return;
    const auto [from, to] = chord::span(chordDrop);
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(left + labelWidth, bodyTop(), std::max(0, getWidth() - left - labelWidth), std::max(0, getHeight() - bodyTop()));
    const juce::Rectangle<float> box(xOfBeat(from), static_cast<float>(top(chordDropRow) + 3),
                                     std::max(4.0f, xOfBeat(to) - xOfBeat(from)), static_cast<float>(std::max(6, height(chordDropRow) - 6)));
    const auto colour = owner.session.trackColour(owner.session.trackIdentity(rows[static_cast<size_t>(chordDropRow)].track));
    g.setColour(colour.withAlpha(0.35f));
    g.fillRoundedRectangle(box, style::metrics::controlRadius);
    juce::Path outline;
    outline.addRoundedRectangle(box.reduced(0.5f), style::metrics::controlRadius);
    const float dashes[] { 4.0f, 3.0f };
    juce::Path dashed;
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(colour);
    g.fillPath(dashed);
    juce::StringArray names;
    for (const auto& c : chordDrop) names.add(chord::name(c.chord, owner.session.scaleAt(c.start)));
    g.setColour(palette::text);
    g.setFont(float(style::metrics::small));
    g.drawText("Drop: " + names.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 ")), box.reduced(5, 2).withHeight(12), juce::Justification::centredLeft, true);
}

void Arrangement::Timeline::itemDragMove(const SourceDetails& details)
{
    if (const auto files = AudioFileList::filesFor(details.description); !files.isEmpty())
    {
        if (audioDrop.files != files) prepareAudioDrop(files);
        updateAudioDrop(details.localPosition.toFloat(), juce::ModifierKeys::currentModifiers.isAltDown());
        return;
    }
    if (const auto ids = ChordLane::draggedChords(details.description); !ids.empty())
    {
        updateChordDrop(ids, details.localPosition.toFloat(), ChordLane::dragGrabOffset(details.description));
        repaint();
        return;
    }
    const auto plugin = PluginList::pluginFor(details.description);
    const bool rack = PresetList::isPresetDrag(details.description);
    const auto at = details.localPosition.toFloat();
    browserTarget = {};
    browserTargetRow = -1;
    const int row = rowAt(at.y);
    const int left = owner.viewport.getViewPositionX();
    if ((plugin || rack) && row >= 0 && rows[static_cast<size_t>(row)].track >= 0 && at.x >= left && at.x < left + labelWidth
        && at.y > top(row) + 6 && at.y < top(row) + height(row) - 6)
    {
        browserTargetRow = row;
        browserTarget = owner.session.trackIdentity(rows[static_cast<size_t>(row)].track);
        // D100: an instrument over an audio track shows no target; the drop reports why it is refused.
        const bool instrument = plugin ? plugin->isInstrument : PresetList::dragIsInstrument(details.description);
        if (instrument && trackKind::isAudio(browserTarget)) browserTargetRow = -1;
    }
    browserDrop = true;
    if (browserTarget.isValid() || (plugin && !plugin->isInstrument)) dropRow = -1;
    else updateDropTarget(at);
    repaint();
}

void Arrangement::Timeline::itemDropped(const SourceDetails& details)
{
    if (const auto files = AudioFileList::filesFor(details.description); !files.isEmpty())
    {
        prepareAudioDrop(files);
        updateAudioDrop(details.localPosition.toFloat(), juce::ModifierKeys::currentModifiers.isAltDown());
        dropAudio();
        return;
    }
    itemDragMove(details);
    if (!ChordLane::draggedChords(details.description).empty())
    {
        const auto dropped = std::exchange(chordDrop, {});
        const int row = std::exchange(chordDropRow, -1);
        repaint();
        if (row >= 0 && !dropped.empty())
            owner.writeChords(owner.session.trackIdentity(rows[static_cast<size_t>(row)].track), dropped, {}, true);
        return;
    }
    const auto target = browserTarget;
    const int row = dropRow, index = dropTrackIndex;
    const auto folder = dropFolder;
    browserDrop = false;
    dropRow = browserTargetRow = -1;
    repaint();
    if (const auto plugin = PluginList::pluginFor(details.description))
    {
        // An effect is a normal insert; an instrument takes the Plugin slot or makes a track.
        if (target.isValid() && plugin->isInstrument) { if (owner.onInstrumentDropped) owner.onInstrumentDropped(target, *plugin); }
        else if (target.isValid()) owner.apply(owner.session.loadEffect(*plugin, target));
        else if (row >= 0) owner.apply(owner.session.addInstrumentTrack(*plugin, index, folder));
        return;
    }
    // A rack template or preset: on a channel it goes into its chain, anywhere else it makes a track.
    if (PresetList::isPresetDrag(details.description))
    {
        juce::String name;
        const auto preset = PresetList::presetFor(details.description, &name);
        if ((target.isValid() || row >= 0) && owner.onRackPresetDropped) owner.onRackPresetDropped(preset, name, target, index, folder);
        return;
    }
    if (row >= 0 && owner.onTrackPresetDropped) owner.onTrackPresetDropped(PresetList::presetFor(details.description), index, folder);
}
}
