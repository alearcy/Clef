#include "ArrangementTimeline.h"
#include "InstrumentOutputsView.h"


namespace composer
{
void Arrangement::Timeline::paintGrid(juce::Graphics& g, juce::Rectangle<int> area, int gridTop, int gridBottom)
{
    // D61.3 review: the project grid draws here as in the piano roll (`grid` lines, bars in `barLine`), so a
    // snap change shows; a grid finer than 8 px (twice the roll's limit: rows of parts, not notes) is left undrawn
    // but still snaps.
    // From a pixel before the area: a line just left of it rounds onto its first column (see the piano roll).
    const auto fromBeat = std::max(0.0, beatOfX(area.getX() - 1));
    const auto toBeat = beatOfX(area.getRight()) + 1.0;
    // The view decides how the bars thin, never the clip: a partial repaint keeps the same bars shaded.
    const int left = owner.viewport.getViewPositionX();
    const auto visibleBars = owner.session.barsInRange(std::max(0.0, std::min(fromBeat, beatOfX(left))) - 1.0,
        std::max(toBeat, beatOfX(left + owner.viewport.getMaximumVisibleWidth()) + 1.0));
    // Every other bar is shaded, or every other group of bars once the lines thin out.
    const int stride = meter::thinningStride(visibleBars, scale, 28);
    const auto y = static_cast<float>(gridTop), bottom = static_cast<float>(gridBottom);
    g.setColour(style::colours::barShade);
    for (const auto& bar : visibleBars)
    {
        if ((bar.number - 1) / stride % 2 == 0) continue;
        const int x = xPixel(bar.start);
        g.fillRect(x, gridTop, xPixel(bar.start + bar.length) - x, gridBottom - gridTop);
    }
    if (const auto step = owner.session.gridStep(fromBeat, scale); step <= 0 || step * scale >= 14)
    {
        // Grid positions arrive in time order. Reuse the ruler's meter walk.
        auto bar = visibleBars.begin();
        for (const auto beat : owner.session.gridLines(fromBeat, toBeat, scale))
        {
            while (bar != visibleBars.end() && beat >= bar->start + bar->length) ++bar;
            if (bar == visibleBars.end()) break;
            if (bar->length * scale < 28.0) continue; // zoomed out: let the thinned bar lines carry the grid
            const auto pulse = (beat - bar->start) * bar->denominator / 4.0;
            g.setColour(palette::grid.withAlpha(std::abs(pulse - std::round(pulse)) < 1.0e-6 ? 1.0f : 0.45f));
            g.drawVerticalLine(xPixel(beat), y, bottom);
        }
    }
    // D43: bar lines follow the document's meter map; thin to 28 px so minimum zoom stays readable.
    g.setColour(palette::barLine);
    for (const auto& bar : meter::thinned(visibleBars, scale, 28)) g.drawVerticalLine(xPixel(bar.start), y, bottom);
}

void Arrangement::Timeline::paintTimeline(juce::Graphics& g, juce::Rectangle<int> area)
{
    paintGrid(g, area, headerHeight(), getHeight());
    paintAutomationLanes(g, area);
    paintTakeLanes(g, area);
    const auto selection = owner.session.selectedArrangementParts();
    const auto contains = [](const std::vector<juce::ValueTree>& list, const juce::ValueTree& id)
    { return std::find(list.begin(), list.end(), id) != list.end(); };
    // UI09: parts displaced by a move drag lift: they paint last, over one shared shadow.
    const bool lifting = dragging && (previewStart != moving.start || previewTrack != moving.track);
    auto parts = partsNow();
    // D106: a muted part paints first, under the parts that cover it.
    std::stable_partition(parts.begin(), parts.end(), [](const auto& part) { return part.muted; });
    const bool anyMuted = !parts.empty() && parts.front().muted;
    const auto mutedBelow = [&](const PartInfo& over)
    {
        if (!anyMuted || over.muted) return 0;
        return static_cast<int>(std::count_if(parts.begin(), parts.end(), [&](const auto& under)
        { return under.muted && under.track == over.track && under.start >= over.start - 1.0e-6
              && under.start + under.length <= over.start + over.length + 1.0e-6; }));
    };
    const auto isMoving = [&](const auto& part)
    { return dragging && (part.identity == moving.identity || (groupDrag && contains(selection, part.identity))); };
    const auto firstLifted = std::stable_partition(parts.begin(), parts.end(),
                                                   [&](const auto& part) { return !(lifting && isMoving(part)); });
    struct Painted { PartInfo part; juce::Rectangle<float> rect; PartLook look; };
    std::vector<Painted> audioPainted; // D70: their overlaps paint over every part
    struct PaintedUnder { int track; double start, end; juce::Rectangle<float> rect; };
    std::vector<PaintedUnder> paintedUnder; // D152: earlier non-lifted parts that a higher part's cut edge can cast onto
    struct Framed { juce::Rectangle<float> rect; juce::Colour colour; float width; };
    std::vector<Framed> framed; // the selected parts' edges, over their content
    const auto shown = area.toFloat();
    std::map<int, bool> silentLinks; // by track, read once a paint
    const auto linkSilent = [&](int track)
    {
        const auto [found, fresh] = silentLinks.try_emplace(track, false);
        if (fresh)
            if (const auto link = owner.session.trackLink(owner.session.trackIdentity(track)))
                found->second = link->problem.isNotEmpty() || link->silence.isNotEmpty() || link->waiting;
        return found->second;
    };
    // A Cmd-drag copies: the originals stay where they are, drawn faint under the lifted copies.
    if (copyDrag && lifting)
        for (const auto& part : parts)
            if (isMoving(part) && bounds(part).intersects(shown))
            {
                const auto rect = bounds(part).reduced(0.5f);
                g.setColour(trackColourAt(part.track).withAlpha(0.35f));
                g.fillRoundedRectangle(rect, style::metrics::controlRadius);
                g.setColour(trackColourAt(part.track));
                g.drawRoundedRectangle(rect, style::metrics::controlRadius, 1.0f);
            }
    for (auto it = parts.begin(); it != parts.end(); ++it)
    {
        // A part outside the repaint that no gesture moves or reshapes is skipped before it is copied.
        if (it != firstLifted && !isMoving(*it) && !bounds(*it).intersects(shown) && !stretching(it->identity)
            && it->identity != resizingPart && it->identity != trimmingPart)
            continue;
        auto part = *it;
        const bool selected = contains(selection, part.identity) || contains(marqueeHits, part.identity);
        // D46: a group drag previews every selected part by the dragged part's offset.
        if (isMoving(part))
        {
            part.start += previewStart - moving.start;
            part.track += previewTrack - moving.track;
        }
        if (it == firstLifted)
        {
            juce::Path lifted;
            for (auto l = firstLifted; l != parts.end(); ++l)
            {
                auto shifted = *l;
                shifted.start += previewStart - moving.start;
                shifted.track += previewTrack - moving.track;
                lifted.addRoundedRectangle(bounds(shifted), style::metrics::controlRadius);
            }
            style::paintLiftShadow(g, lifted);
        }
        if (resizingPart.isValid() && part.identity == resizingPart) part.length = partResizePreview;
        // D71: a stretched part's notes are drawn from its unstretched length into its stretched bounds.
        const auto unstretchedLength = part.length;
        const bool stretched = stretching(part.identity);
        part = stretchedPart(part);
        if (!bounds(part).intersects(area.toFloat()) && !(trimmingPart.isValid() && part.identity == trimmingPart)) continue;
        // Parts inherit their track's colour, including parts created, recorded, imported,
        // duplicated, pasted or moved onto the track; the default is the palette's first colour.
        // D81: a frozen track's parts are attenuated towards the canvas: locked, their audio is the frozen file.
        // D83: a disabled track's parts are attenuated the same way, and stay editable.
        // D151: so are the parts of a linked track that is silent because of its instrument.
        const auto colour = owner.session.partFrozen(part.identity) || owner.session.trackDisabled(owner.session.trackIdentity(part.track)) || linkSilent(part.track)
                                ? trackColourAt(part.track).interpolatedWith(palette::canvas, 0.58f) : trackColourAt(part.track);
        if (trimmingPart.isValid() && part.identity == trimmingPart)
        {
            // D05: the left trim's preview; the audio being cut away shows at 22 % on the canvas.
            const auto end = part.start + part.length;
            if (trimPreview > part.start) paintTrimmedAway(g, part, colour);
            part.start = trimPreview;
            part.length = end - trimPreview;
        }
        const auto rect = bounds(part);
        // UI13: a part an edit just added fades in, all its layers together.
        const float arrival = owner.partArrival(part);
        struct Layer { juce::Graphics& g; bool on; ~Layer() { if (on) g.endTransparencyLayer(); } } layer { g, arrival < 1.0f };
        if (layer.on) g.beginTransparencyLayer(arrival);
        // D152: a higher non-lifted part casts a soft shadow from its cut edge(s) onto any overlapped lower part,
        // except on an audio edge with an active D70 crossfade (which already marks the overlap).
        if (it < firstLifted && !part.muted)
        {
            const double b0 = part.start, b1 = part.start + part.length;
            const bool crossfadedLeft = part.audio && [&]
            {
                const auto layout = fadeLayout(part, rect);
                return layout && layout->crossfadeOn();
            }();
            for (const auto& under : paintedUnder)
            {
                if (under.track != part.track) continue;
                if (std::min(under.end, b1) <= std::max(under.start, b0) + 1.0e-6) continue;
                if (!crossfadedLeft && under.start < b0 - 1.0e-6 && b0 < under.end - 1.0e-6)
                    style::paintOverlapEdgeShadow(g, under.rect, rect.getX(), true);
                if (under.start < b1 - 1.0e-6 && b1 < under.end - 1.0e-6)
                    style::paintOverlapEdgeShadow(g, under.rect, rect.getRight(), false);
            }
        }
        if (it < firstLifted) paintedUnder.push_back({ part.track, part.start, part.start + part.length, rect });
        // The title band keeps the track colour, selected or not; selection replaces only the content's fill.
        const auto look = partLook(part, rect, colour, selected);
        g.setColour(part.missing ? colour.withAlpha(0.20f) : part.muted ? colour.withAlpha(0.22f) : colour);
        g.fillRoundedRectangle(rect, style::metrics::controlRadius);
        if (selected) paintPartBody(g, rect, look);
        if (look.band && rect.getWidth() > 2.0f)
        {
            g.setColour(part.muted || part.missing ? colour : juce::Colours::black.withAlpha(0.4f));
            g.fillRect(rect.getX(), std::round(rect.getY() + titleBandHeight) - 1.0f, rect.getWidth(), 1.0f);
        }
        if (part.muted && !part.missing)
        {
            // D106: a muted part keeps a dashed outline in its track colour.
            juce::Path outline, dashed;
            outline.addRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius);
            const float dashes[] { 3.0f, 3.0f };
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
            g.setColour(colour);
            g.fillPath(dashed);
        }
        const auto ink = part.missing ? colour : part.muted ? palette::text : foregroundOn(look.body);
        g.setColour(ink);
        if (part.missing)
            g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1);
        if (stretchHover && stretchHover->part == part.identity)
        {
            // D71: the edge band Control would stretch lifts.
            g.setColour(foregroundOn(look.body).withAlpha(0.18f));
            g.fillRect(stretchHover->fromLeft ? rect.withWidth(6.0f) : rect.withLeft(rect.getRight() - 6.0f));
            g.setColour(ink);
        }
        if (isEraseTarget(part.identity))
        {
            // Erase strokes show what will disappear before one undoable commit.
            g.setColour(palette::background.withAlpha(0.6f));
            g.fillRoundedRectangle(rect, style::metrics::controlRadius);
            g.setColour(palette::danger);
            g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1);
            continue;
        }
        // An edge in the track colour holds the pale content off a light canvas; a part of a few pixels keeps its fill.
        if (selected && !part.muted && !part.missing && rect.getWidth() >= 5.0f)
            framed.push_back({ rect, colour.withMultipliedAlpha(arrival), look.band ? 1.0f : 2.0f });
        if (part.audio)
        {
            paintAudioPart(g, part, rect, look);
            if (stretched) paintStretchOrigin(g, *it, rect, foregroundOn(look.body));
            if (const auto below = mutedBelow(part); below > 0) paintMutedBelow(g, rect, below, palette::text);
            audioPainted.push_back({ part, rect, look });
            continue;
        }
        g.setFont(selected ? style::font(11.0f).boldened() : style::font(11.0f));
        const float lead = stickyLead(rect, 7.0f, part.name);
        auto caption = captionArea(rect, lead, look.band);
        if (part.linked)
        {
            // D154: a part that follows its source: a dashed edge, and the link before its name.
            juce::Path outline, dashed;
            outline.addRoundedRectangle(rect.reduced(1.0f), style::metrics::controlRadius);
            const float dashes[] { 5.0f, 3.0f };
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
            g.setColour(look.title.withAlpha(0.75f));
            g.fillPath(dashed);
            if (caption.getWidth() > 24.0f) style::drawIcon(g, style::Icon::chain, caption.removeFromLeft(17.0f).withWidth(12.0f).withSizeKeepingCentre(12.0f, 12.0f), look.title);
            g.setColour(ink);
        }
        if (!captionCoveredByRecording(part.track, caption))
        {
            if (part.muted)
            {
                paintMutedCaption(g, part.name, caption);
                g.setColour(palette::text.withAlpha(selected ? 0.75f : 0.4f));
            }
            else
            {
                g.setColour(look.title);
                g.drawText(part.name, caption.toNearestInt(), juce::Justification::centredLeft);
                g.setColour(ink);
            }
        }
        else if (part.muted)
        {
            g.setColour(palette::text.withAlpha(selected ? 0.75f : 0.4f));
        }
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(rect.toNearestInt());
        const bool slipped = slipping(part.identity); // D104: the notes as the slip moves them
        if (inlinePart(part) && !stretched && !slipped) { paintInline(g, part, look.body); continue; }
        const auto previewArea = previewBounds(rect);
        const auto previewNotes = trimmingPart.isValid() && part.identity == trimmingPart
            ? owner.session.notesForStart(part.identity, part.start)
            : slippedNotes(part.identity);
        for (const auto& mark : notePreview(previewNotes, stretched ? unstretchedLength : part.length, previewArea))
            g.fillRect(mark);
        if (slipped) continue;
        if (!stretched) paintCompMarks(g, part.identity, it->start, rect, foregroundOn(look.body));
        else paintStretchOrigin(g, *it, rect, foregroundOn(look.body));
    }
    for (const auto& painted : audioPainted)
        overBandAndBody(g, painted.rect, painted.look, [&](juce::Colour on)
        { paintOverlap(g, painted.part, painted.rect, painted.part.missing ? painted.look.track : on); });
    for (const auto& edge : framed)
    {
        g.setColour(edge.colour);
        g.drawRoundedRectangle(edge.rect.reduced(edge.width / 2), style::metrics::controlRadius - edge.width / 2, edge.width); // its outer edge follows the part's corner
    }
    // UI13: parts an edit removed fade out where they were.
    if (owner.partLeavingFade && owner.partLeavingFade->moving())
        for (const auto& gone : owner.leavingParts)
        {
            PartInfo shape;
            shape.track = gone.track; shape.start = gone.start; shape.length = gone.length;
            const auto rect = bounds(shape);
            if (!rect.intersects(area.toFloat())) continue;
            g.setColour(trackColourAt(gone.track).withMultipliedAlpha(owner.partLeavingFade->value()));
            g.fillRoundedRectangle(rect, style::metrics::controlRadius);
        }
    paintFolderThumbnails(g, parts, area);
    if (const auto recording = owner.session.recordingPreview())
    {
        const auto rect = bounds(recording->part);
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(rect.toNearestInt());
        g.setColour(palette::selection.withAlpha(0.35f));
        g.fillRoundedRectangle(rect, style::metrics::controlRadius);
        g.setColour(palette::danger);
        g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1);
        const auto previewArea = previewBounds(rect);
        for (const auto& mark : notePreview(recording->notes, recording->part.length, previewArea)) g.fillRect(mark);
        g.setFont(11.0f);
        g.drawText("Recording", rect.reduced(5, 0).removeFromTop(16).toNearestInt(), juce::Justification::centredLeft);
    }
    for (const auto& recording : owner.session.audioRecordingPreviews()) paintAudioRecording(g, recording);
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(static_cast<int>(labelWidth), 0, std::max(0, getWidth() - static_cast<int>(labelWidth)), getHeight());
        paintPendingParts(g);
        paintCuts(g);
        paintGlue(g);
        // D45: every marker crosses the track rows, over the parts; a range also marks its end.
        // The lanes' live preview is drawn, so a line follows the marker while it is dragged.
        paintMarkerLines(g, static_cast<float>(headerHeight()), static_cast<float>(getHeight()));
    }
    paintRange(g); // D112
    if (marqueeArmed && !marqueeRect.isEmpty()) style::paintRangeOverlay(g, marqueeRect, true);
    const int left = owner.viewport.getViewPositionX();
}

void Arrangement::Timeline::paintContent(juce::Graphics& g)
{
    g.fillAll(palette::canvas);
    const auto area = g.getClipBounds();
    const auto tracks = owner.session.trackNames();
    if (tracks.isEmpty())
    {
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading));
        g.drawFittedText("No tracks yet\nDouble-click the empty track column, add a track from the command search, or import MIDI.",
                         getLocalBounds().reduced(24), juce::Justification::centred, 2);
        return;
    }
    g.setFont(13.0f);
    // Inside the sticky block only pinned rows draw their seams: scrolled rows pass beneath it.
    for (int i = 0; i < (paintingTopBlock ? topEnd : static_cast<int>(rows.size())); ++i)
    {
        const auto& background = rows[static_cast<size_t>(i)];
        if (background.isFolder)
        {
            const auto info = folderOf(background.folderID);
            const auto tint = info.colour.getAlpha() > 0 ? info.colour : palette::accent;
            g.setColour(palette::canvas.interpolatedWith(tint, style::isLightTheme() ? 0.08f : 0.09f));
            g.fillRect(0, top(i), getWidth(), height(i));
        }
        // D59.2: a macro lane is a recessed band (its macros' automation has lanes of its own).
        if (background.macroLane())
        {
            g.setColour(palette::canvas.withAlpha(0.6f));
            g.fillRect(0, top(i), getWidth(), height(i));
        }
        // D61: an automation lane is recessed under its track and opens with its resize gutter;
        // the "+ Lane" gap is the arrangement background. Neither draws a row rule.
        if (background.automationLane())
        {
            g.setColour(style::colours::automationLane);
            g.fillRect(0, top(i), getWidth(), height(i));
            g.setColour(palette::surface);
            g.fillRect(0, top(i), getWidth(), automationLane::gutter);
            continue;
        }
        if (background.addLane)
        {
            g.setColour(palette::background);
            g.fillRect(0, top(i), getWidth(), height(i));
            continue;
        }
        // A selected track's lane: a faint accent wash and accent hairlines, so the selection reads across the timeline.
        if (!background.isFolder && background.track >= 0 && background.laneOf < 0 && !background.takeLane())
        {
            const auto& selectedTracks = owner.session.selectedTrackIdentities();
            if (std::find(selectedTracks.begin(), selectedTracks.end(), trackAt(background.track)) != selectedTracks.end())
            {
                g.setColour(palette::canvas.interpolatedWith(palette::accent, style::isLightTheme() ? 0.07f : 0.09f));
                g.fillRect(0, top(i), getWidth(), height(i));
                g.setColour(palette::accent.withAlpha(0.45f));
                g.fillRect(0, top(i), getWidth(), 1);
                g.fillRect(0, top(i) + height(i) - 1, getWidth(), 1);
            }
        }
        if (background.takeLane())
        {
            g.setColour(style::colours::automationLane);
            g.fillRect(0, top(i), getWidth(), height(i));
            g.setColour(palette::surface);
            g.fillRect(0, top(i), getWidth(), automationLane::gutter);
            continue;
        }
        g.setColour(palette::divider);
        g.drawHorizontalLine(top(i) + height(i), 0, static_cast<float>(getWidth()));
    }
    const int left = owner.viewport.getViewPositionX();
    // The fixed column covers the timeline behind it: a clip inside the column (a header meter, a button)
    // paints no grid and no part.
    if (area.getX() < left || area.getRight() > left + labelWidth) paintTimeline(g, area);
    // Paint after musical content so scrolling parts and the playhead stay behind the fixed column.
    g.setColour(palette::surface);
    g.fillRect(left, 0, labelWidth, getHeight());
    g.setFont(13.0f);
    // D29: a scrolling row's header never shows through the sticky bottom block.
    const auto clipUnderPinned = [this, left](juce::Graphics& graphics, int r)
    {
        if (r >= topEnd && r < pinnedStart && pinnedStart < static_cast<int>(rows.size()))
            graphics.excludeClipRegion({ left, pinnedTop(), labelWidth, pinnedHeight() + 2 });
    };
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        if (paintingTopBlock && r >= topEnd) break;
        const juce::Graphics::ScopedSaveState rowClip(g);
        clipUnderPinned(g, r);
        const auto& row = rows[static_cast<size_t>(r)];
        const int y = top(r), rowHeight = height(r);
        if (y > area.getBottom() + 4 || y + rowHeight < area.getY() - 4) continue; // rows outside the clip
        const int indent = row.depth * indentStep;
        // Children step right as a whole; the gutter left of them carries the folder rails.
        const int x0 = left + indent, width0 = labelWidth - indent;
        if (row.isFolder)
        {
            const auto info = folderOf(row.folderID);
            // D101: a search shows every enclosing folder open, whatever its saved state.
            const bool collapsed = filter.isEmpty() && owner.session.folderCollapsed(row.folderID);
            const bool selectedRow = owner.session.selectedFolder() == row.folderID
                || (row.track >= 0 && std::find(owner.session.selectedTrackIdentities().begin(),
                       owner.session.selectedTrackIdentities().end(),
                       owner.session.trackIdentity(row.track)) != owner.session.selectedTrackIdentities().end());
            const auto folderAccent = info.colour.getAlpha() > 0 ? info.colour : palette::accent;
            // Selected header fills with a clear peacock tint; unselected folders carry a distinct tinted surface.
            g.setColour(selectedRow ? palette::surface.interpolatedWith(style::colours::peacock, style::isLightTheme() ? 0.28f : 0.48f)
                                    : palette::surface.interpolatedWith(folderAccent, style::isLightTheme() ? 0.14f : 0.18f));
            g.fillRect(x0, y, width0, rowHeight);
            g.setColour(folderAccent);
            g.fillRect(x0, y, 4, rowHeight);
            g.setColour(folderAccent.withAlpha(style::isLightTheme() ? 0.42f : 0.35f));
            g.fillRect(x0 + 4, y, std::max(0, width0 - 4), 1);
            // Name line on top, like a track header; the subtitle sits under it, never over it.
            const auto folderLayout = headerLayout(labelWidth - indent, rowHeight, style::HeaderRowKind::folder);
            const bool visualSubtitle = row.track < 0 && rowHeight >= 34;
            const int folderLineY = visualSubtitle && rowHeight < 70 ? y + 3 : y + folderLayout.line.getY();
            const int nameLine = visualSubtitle && rowHeight < 70 ? 20 : folderLayout.line.getHeight();
            const float cx = static_cast<float>(x0 + 11), cy = folderLineY + nameLine * 0.5f;
            // D83: a disabled folder's disclosure and name are drawn `disabled`.
            const bool folderOff = owner.session.folderDisabled(row.folderID) || owner.session.folderDisablingParent(row.folderID).isNotEmpty();
            // Disclosure arrow: collapsed folders hide every member row.
            style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre({ cx, cy }), !collapsed, folderOff ? palette::disabled : palette::text);
            int folderNameX = x0 + 21;
            // D149: the folder's own icon takes the glyph's place and colour.
            const auto folderIcon = headerIconArea(r);
            const juce::Colour folderIconColour = folderOff ? palette::disabled : folderAccent;
            if (!style::drawTrackIcon(g, shownHeaderIcon(r), folderIcon, folderIconColour))
                style::drawIcon(g, style::Icon::folder, folderIcon, folderIconColour);
            folderNameX += static_cast<int>(folderIcon.getWidth()) + 5;
            if (owner.session.folderPinnedTop(row.folderID))
            {
                const float pinGlyph = 11.0f;
                style::drawIcon(g, style::Icon::pin,
                                juce::Rectangle<float>(pinGlyph, pinGlyph)
                                    .withPosition(static_cast<float>(folderNameX), folderLineY + (nameLine - pinGlyph) * 0.5f),
                                folderOff ? palette::disabled : palette::accent);
                folderNameX += static_cast<int>(pinGlyph) + 4;
            }
            const int folderNameRight = x0 + folderLayout.nameRight;
            g.setColour(folderOff ? palette::disabled : palette::text);
            g.setFont(style::font(style::metrics::heading).boldened());
            const int folderNameWidth = std::max(20, folderNameRight - folderNameX);
            g.drawText(shownHeaderName(g, r, info.name, folderNameWidth), folderNameX, folderLineY, folderNameWidth,
                       nameLine, juce::Justification::centredLeft);
            if (visualSubtitle)
            {
                g.setFont(float(style::metrics::small));
                g.setColour(palette::secondary);
                g.drawText("visual folder", x0 + 21, folderLineY + nameLine - 1,
                           std::max(20, labelWidth - 30 - indent), 12, juce::Justification::centredLeft);
                g.setFont(13.0f);
            }
            g.setColour(folderAccent.withAlpha(style::isLightTheme() ? 0.35f : 0.30f));
            g.drawHorizontalLine(y + rowHeight, static_cast<float>(left), static_cast<float>(left + labelWidth));
            continue;
        }
        if (row.automationLane() || row.addLane)
        {
            // D61: the lane header is its own component; the gap keeps the arrangement background.
            if (row.addLane)
            {
                g.setColour(palette::background);
                g.fillRect(x0, y, width0, rowHeight);
                continue;
            }
            // The lane's 4 px gutter separates it from the row above across the header as well,
            // while the owner track's 4 px colour stripe continues uninterrupted through the gutter.
            g.setColour(palette::surface);
            g.fillRect(left, y, labelWidth, automationLane::gutter);
            g.setColour(style::colours::automationHeader);
            g.fillRect(x0, y + automationLane::gutter, width0, rowHeight - automationLane::gutter);
            const auto laneOwner = trackAt(row.laneOf);
            if (trackRole::usesTrackColour(owner.session.role(laneOwner)) || owner.session.trackHasColour(laneOwner))
            {
                g.setColour(trackColourAt(row.laneOf));
                g.fillRect(x0, y, 4, rowHeight);
            }
            else if (row.depth > 0)
            {
                g.setColour(palette::divider);
                g.fillRect(x0, y, 1, rowHeight);
            }
            continue;
        }
        if (row.takeLane())
        {
            // D66: the gutter crosses the header; the header component paints the rest, one step in.
            g.setColour(palette::surface);
            g.fillRect(left, y, labelWidth, automationLane::gutter);
            g.fillRect(x0, y + automationLane::gutter, width0, rowHeight - automationLane::gutter);
            continue;
        }
        if (row.laneOf >= 0)
        {
            // D59.2: the macro lane's header: a recessed band with its caption; the grid paints the cells.
            g.setColour(palette::canvas);
            g.fillRect(x0, y, width0, rowHeight);
            g.setColour(trackColourAt(row.laneOf));
            g.fillRect(x0, y, 3, rowHeight);
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText("MACROS", x0 + 8, y + 3, width0 - 16, laneCaption - 4, juce::Justification::centredLeft, false);
            g.setFont(13.0f);
            g.setColour(palette::divider);
            g.drawHorizontalLine(y + rowHeight, static_cast<float>(left), static_cast<float>(left + labelWidth));
            continue;
        }
        const int track = row.track;
        const auto identity = trackAt(track);
        const auto& selected = owner.session.selectedTrackIdentities();
        const bool rowSelected = std::find(selected.begin(), selected.end(), identity) != selected.end();
        if (rowSelected)
        {
            g.setColour(palette::surface.interpolatedWith(style::colours::peacock, style::isLightTheme() ? 0.22f : 0.45f));
            g.fillRect(x0, y, width0, rowHeight);
        }
        const auto role = owner.session.role(identity);
        // Part tracks always carry their effective track colour (default, folder-inherited or custom)
        // on the 4px header stripe; routing tracks only show a stripe when explicitly coloured.
        if (trackRole::usesTrackColour(role) || owner.session.trackHasColour(identity))
        {
            g.setColour(trackColourAt(track));
            g.fillRect(x0, y, 4, rowHeight);
        }
        else if (row.depth > 0)
        {
            g.setColour(palette::divider);
            g.fillRect(x0, y, 1, rowHeight);
        }
        // The library's selection edge over the tinted header (composer request 2026-12-21: the tint alone was
        // hard to read); the track's lane carries a faint accent wash across the timeline too.
        if (rowSelected) style::paintSelectionEdge(g, { x0, y, width0, rowHeight });
        int nameX = x0 + 10 + arrowRoom(role);
        const auto layout = headerLayout(width0 - keybedWidthFor(row.track), rowHeight, headerKind(role, row.isFolder));
        const int lineY = y + layout.line.getY();
        const int nameLine = layout.line.getHeight();
        auto nameWidth = std::max(20, layout.nameRight - 6) - 4 - arrowRoom(role);
        const bool output = role == ProjectSession::TrackRole::output; // D150: its glyph says so, not a badge
        if (const auto badge = trackRole::label(role); badge.isNotEmpty() && !output)
        {
            // The master badge carries a longer word, so its chip grows instead of clipping.
            g.setFont(float(style::metrics::small));
            const int chipWidth = std::max(26, juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), badge) + 8);
            const juce::Rectangle<int> chip(nameX, lineY + std::max(2, (nameLine - 13) / 2),
                                            chipWidth, 13);
            const auto chipColour = roleColour(role);
            g.setColour(chipColour);
            g.fillRoundedRectangle(chip.toFloat(), 3);
            g.setColour(foregroundOn(chipColour));
            g.drawText(badge, chip, juce::Justification::centred);
            g.setFont(13.0f);
            nameX = chip.getRight() + 4;
            nameWidth = std::max(0, nameWidth - (chipWidth + 4));
        }
        // D66: a track whose record mode differs from Global says so at the end of its name line.
        if (const auto own = owner.session.trackRecordMode(identity); own && rowHeight >= 70 && trackRole::acceptsClips(role))
        {
            const auto word = takes::name(*own);
            g.setFont(float(style::metrics::small));
            const int wordWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), word)) + 2;
            const int capWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), "REC")) + 5;
            const int right = nameX + nameWidth;
            g.setColour(*own == takes::Mode::replace ? palette::danger : *own == takes::Mode::newTake ? palette::accent : palette::secondary);
            g.drawText(word, right - wordWidth, lineY, wordWidth, nameLine, juce::Justification::centredRight, false);
            g.setColour(palette::secondary);
            g.drawText("REC", right - wordWidth - capWidth, lineY, capWidth, nameLine, juce::Justification::centredLeft, false);
            nameWidth = std::max(20, nameWidth - wordWidth - capWidth - 6);
            g.setFont(13.0f);
        }
        // D100: the kind glyph leads a MIDI or audio track's name, in secondary; D149: the track's icon replaces it.
        // D150: an output channel's own glyph, or a warning when its instrument has no such output; an instrument with
        // output channels has the arrow that shows them.
        const auto missing = output ? owner.session.missingOutput(identity) : juce::String();
        // D151: a linked track says what it plays, or why it is silent.
        const auto link = role == ProjectSession::TrackRole::hybrid ? owner.session.trackLink(identity) : std::nullopt;
        const bool lost = link && link->problem.isNotEmpty();
        if (const auto arrow = outputArrowArea(r); !arrow.isEmpty())
            style::drawDisclosure(g, arrow, !filter.isEmpty() || !owner.session.outputsCollapsed(identity, false), palette::text);
        if (role == ProjectSession::TrackRole::hybrid || output)
        {
            const auto icon = headerIconArea(r);
            if (lost) style::drawIcon(g, style::Icon::warning, icon, palette::danger);
            else if (output)
                style::drawIcon(g, missing.isEmpty() ? style::Icon::trackOutput : style::Icon::warning, icon, missing.isEmpty() ? palette::secondary : palette::danger);
            else if (!style::drawTrackIcon(g, shownHeaderIcon(r), icon, palette::secondary))
                style::drawIcon(g, trackKind::isAudio(identity) ? style::Icon::trackAudio : style::Icon::trackMidi, icon, palette::secondary);
            nameX += static_cast<int>(icon.getWidth()) + 6;
            nameWidth = std::max(0, nameWidth - static_cast<int>(icon.getWidth()) - 6);
        }
        // D50: a small pin glyph marks tracks pinned to the top by the user.
        if (!output && owner.session.pinnedTop(identity))
        {
            const float pinGlyph = 11.0f;
            style::drawIcon(g, style::Icon::pin,
                            juce::Rectangle<float>(pinGlyph, pinGlyph).withPosition(static_cast<float>(nameX), lineY + (nameLine - pinGlyph) * 0.5f),
                            palette::accent);
            nameX += static_cast<int>(pinGlyph) + 4;
            nameWidth = std::max(0, nameWidth - static_cast<int>(pinGlyph) - 4);
        }
        // D101: a D54-hidden track shown by the search: the crossed-out eye, a dimmed name and HIDDEN.
        const bool hiddenMatch = owner.session.trackHidden(identity);
        if (hiddenMatch)
        {
            style::drawIcon(g, style::Icon::hidden, juce::Rectangle<float>(14.0f, 14.0f)
                                .withPosition(static_cast<float>(nameX), lineY + (nameLine - 14) * 0.5f), palette::secondary);
            nameX += 18;
            g.setFont(float(style::metrics::small));
            const int wordWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), "HIDDEN")) + 2;
            nameWidth = std::max(0, nameWidth - 18);
            if (nameWidth >= wordWidth + 26)
            {
                nameWidth -= wordWidth + 6;
                g.setColour(palette::secondary);
                g.drawText("HIDDEN", nameX + nameWidth + 6, lineY, wordWidth, nameLine, juce::Justification::centredLeft, false);
            }
            g.setFont(13.0f);
        }
        // The MASTER chip already names the master row, so it carries no track name.
        if (role != ProjectSession::TrackRole::master)
        {
            const auto name = owner.session.trackName(identity);
            const bool showTranspose = role == ProjectSession::TrackRole::hybrid && !owner.session.followsTransposition(identity)
                                    && transpose::anyNonZero(owner.session.transpositions());
            if (showTranspose) nameWidth -= 20;
            // D150: beside the name, the outputs a closed instrument keeps, or the output this channel misses.
            const auto note = missing.isNotEmpty() ? missing : link ? (lost || link->silence.isEmpty() ? link->label() : link->silence)
                : row.outputs > 0 && filter.isEmpty() && owner.session.outputsCollapsed(identity, false) ? outputCountText(row.outputs) : juce::String();
            const int noteWidth = note.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::small), note) + 8;
            // It may run under the automation button, which shows on hover only while the track has no curve.
            if (noteWidth > 0 && owner.session.automatedParameterCount(identity) == 0) nameWidth += 32;
            const bool noted = noteWidth > 0 && nameWidth >= noteWidth + 36;
            if (noted) nameWidth -= noteWidth;
            g.setFont(style::font(style::metrics::heading).boldened());
            const juce::Rectangle<int> nameArea(nameX, lineY, std::max(0, nameWidth), nameLine);
            const auto shown = shownHeaderName(g, r, name, nameArea.getWidth());
            const auto match = trackFilter::spans(name, { shown }, filter).front();
            style::paintMatchHighlight(g, g.getCurrentFont(), shown, match.start, match.length,
                                       nameArea.toFloat(), juce::Justification::centredLeft);
            // D83: a disabled track's name is drawn `disabled`.
            g.setColour(owner.session.trackDisabled(identity) ? palette::disabled : hiddenMatch ? palette::secondary : palette::text);
            g.drawText(shown, nameArea, juce::Justification::centredLeft);
            if (noted)
            {
                const int after = nameX + std::min(nameArea.getWidth(), juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), shown)) + 6;
                g.setFont(style::font(style::metrics::small));
                g.setColour(lost ? palette::danger : palette::secondary);
                g.drawText(note, after, lineY, noteWidth, nameLine, juce::Justification::centredLeft, false);
                g.setFont(style::font(style::metrics::heading).boldened());
            }
            // D78 board 1: a track that plays as written while the project is transposed shows the crossed glyph
            // after its name.
            if (showTranspose)
            {
                const auto after = nameX + std::min(nameArea.getWidth(), juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), shown)) + 6;
                const auto mark = juce::Rectangle<float>(14.0f, 14.0f).withPosition(static_cast<float>(after), lineY + (nameLine - 14) * 0.5f);
                style::drawIcon(g, style::Icon::transpose, mark, palette::secondary);
                g.setColour(palette::danger);
                g.drawLine(mark.getX() + 1, mark.getBottom() - 1, mark.getRight() - 1, mark.getY() + 1, 1.3f);
            }
        }
        g.setColour(palette::divider);
        g.drawHorizontalLine(y + rowHeight, static_cast<float>(left), static_cast<float>(left + labelWidth));
    }
    // Folder rails: recessed tinted gutter + continuous 3-pixel rail per enclosing folder, at that folder's
    // own indent and colour, with a bottom bracket foot on the last visible child so nested groups read clearly.
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (row.depth <= 0 || (paintingTopBlock && r >= topEnd)) continue;
        if (top(r) > area.getBottom() || top(r) + height(r) < area.getY()) continue;
        const juce::Graphics::ScopedSaveState rowClip(g);
        clipUnderPinned(g, r);
        const int nextDepth = (r + 1 < static_cast<int>(rows.size()) && (!paintingTopBlock || r + 1 < topEnd))
            ? rows[static_cast<size_t>(r + 1)].depth : 0;
        auto folder = row.isFolder ? folderOf(row.folderID).parent
                                   : owner.session.trackFolder(owner.session.trackIdentity(row.owner()));
        const auto rail = [&](int level, juce::Colour railColour)
        {
            const int gx = left + level * indentStep;
            g.setColour(palette::canvas.interpolatedWith(railColour, style::isLightTheme() ? 0.11f : 0.14f));
            g.fillRect(gx, top(r), indentStep, height(r));
            g.setColour(railColour);
            g.fillRect(gx, top(r), 3, height(r));
            if (nextDepth <= level)
            {
                g.setColour(railColour.withAlpha(0.75f));
                g.fillRect(gx, top(r) + height(r) - 2, indentStep - 2, 2);
            }
        };
        int level = row.depth - 1;
        // D150: an output channel and its lanes hang from their instrument, in its colour.
        if (!row.isFolder)
            if (const auto instrument = owner.session.outputInstrument(owner.session.trackIdentity(row.owner())); instrument.isValid())
                rail(level--, owner.session.trackColour(instrument));
        for (; level >= 0 && folder.isNotEmpty(); --level, folder = folderOf(folder).parent)
        {
            const auto colour = folderOf(folder).colour;
            rail(level, colour.getAlpha() > 0 ? colour : palette::accent);
        }
    }
    paintInlineKeybeds(g, left);
    paintDragIndicator(g, left);
    paintChordDrop(g, left);
    g.setColour(palette::divider);
    g.drawVerticalLine(left + labelWidth - 1, 0, static_cast<float>(getHeight()));
    if (!paintingTopBlock) paintPinnedBlock(g, left);
}

void Arrangement::Timeline::paintFolderThumbnails(juce::Graphics& g, const std::vector<PartInfo>& parts, juce::Rectangle<int> clip)
{
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const auto& row = rows[static_cast<size_t>(r)];
        if (!row.isFolder || (paintingTopBlock && r >= topEnd)) continue;
        const juce::Rectangle<float> stripe(static_cast<float>(labelWidth), top(r) + 3.0f,
            static_cast<float>(getWidth() - labelWidth), height(r) - 6.0f);
        if (!stripe.intersects(clip.toFloat())) continue;
        const auto members = owner.session.folderTracksDeep(row.folderID);
        const int count = static_cast<int>(members.size());
        if (count == 0) continue;
        const int bands = std::clamp(static_cast<int>(stripe.getHeight() / 3.0f), 1, count);
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(stripe.getSmallestIntegerContainer());
        for (const auto& part : parts)
        {
            const auto member = std::find(members.begin(), members.end(), trackAt(part.track));
            if (member == members.end()) continue;
            style::FolderPart thumb { part.start, part.length,
                static_cast<int>(member - members.begin()) * bands / count, trackColourAt(part.track) };
            const auto rect = style::folderPartBounds(stripe, thumb, 0, stripe.getWidth() / scale, bands);
            if (!rect || !rect->intersects(clip.toFloat())) continue;
            // Segments only: notes stay in the member rows.
            g.setColour(thumb.colour.withMultipliedAlpha(0.45f));
            g.fillRect(*rect);
        }
    }
}

void Arrangement::Timeline::paintRuler(juce::Graphics& g)
{
    const int left = owner.viewport.getViewPositionX();
    const int band = rulerHeight();
    g.setColour(palette::globalLane);
    g.fillRect(left, 0, getWidth() - left, band);
    const auto fromBeat = std::max(0.0, beatOfX(left + labelWidth) - 1.0);
    const auto toBeat = beatOfX(left + owner.viewport.getMaximumVisibleWidth()) + 1.0;
    const auto changes = owner.session.timeSignatures();
    for (const auto& row : timelineRows::layout(owner.session.rulerRows(), rulerBase))
    {
        if (row.format != timecode::Format::bars) continue;
        g.setFont(13.0f);
        for (const auto& bar : meter::thinned(owner.session.barsInRange(fromBeat, toBeat), scale, 40))
        {
            const int x = xPixel(bar.start);
            if (x < left + labelWidth) continue;
            g.setColour(palette::grid);
            g.drawVerticalLine(x, static_cast<float>(row.top), static_cast<float>(row.top + row.height));
            g.setColour(palette::secondary);
            const bool startsChange = std::any_of(changes.begin(), changes.end(), [&bar](const meter::Change& change)
            { return std::abs(change.startBeat - bar.start) < 1.0e-6; });
            auto label = juce::String(bar.number);
            if (startsChange) label += "  " + juce::String(bar.numerator) + "/" + juce::String(bar.denominator);
            g.drawText(label, x + 4, row.top, 90, row.height, juce::Justification::centredLeft);
        }
        // D105: when a beat is wide enough, beats, then sixteenths and ticks, label the row between the bars
        // ("24.3", "24.3.240"), in the position format of the Bars clock; ticks are the finest.
        const double steps[] { 1.0, 0.5, 0.25, 0.125, 60.0 / 960, 30.0 / 960, 10.0 / 960, 5.0 / 960, 2.0 / 960, 1.0 / 960 };
        constexpr double minPixels = 92;
        if (scale < minPixels) continue;
        double step = steps[0];
        for (const auto candidate : steps) if (candidate * scale >= minPixels) step = candidate;
        g.setFont(11.0f);
        for (auto i = static_cast<std::int64_t>(std::ceil(fromBeat / step - 1.0e-9)); static_cast<double>(i) * step <= toBeat; ++i)
        {
            const auto beat = static_cast<double>(i) * step;
            meter::Bar bar;
            if (meter::barAt(changes, beat, bar) && std::abs(beat - bar.start) < 1.0e-9) continue; // a bar's own label
            const auto x = xOfBeatExact(beat);
            if (x < left + labelWidth || x > left + owner.viewport.getMaximumVisibleWidth()) continue;
            auto label = owner.session.formatPosition(timecode::Format::bars, beat);
            if (step >= 0.25 && label.endsWith(".000")) label = label.dropLastCharacters(4);
            g.setColour(palette::grid);
            g.drawVerticalLine(juce::roundToInt(x), static_cast<float>(row.top + row.height / 2), static_cast<float>(row.top + row.height));
            g.setColour(palette::secondary);
            g.drawText(label, juce::roundToInt(x) + 3, row.top, 90, row.height, juce::Justification::centredLeft);
        }
    }
    paintRangeRuler(g); // D112
    // D44: Timecode, Time and Samples stack under the first row with their names in the header column.
    timelineRows::paintExtraRows(g, owner.session, rulerBase, { left + labelWidth, 0, std::max(0, getWidth() - left - labelWidth), band },
                                 fromBeat, toBeat, [this](double beat) { return static_cast<float>(xOfBeatExact(beat)); });
    timelineRows::paintCaptions(g, owner.session, rulerBase, { left, 0, labelWidth, band });
    locatorBand::paint(g, owner.session, { left + labelWidth, rowsHeight(), std::max(0, getWidth() - left - labelWidth), locator::bandHeight },
                       [this](double beat) { return xOfBeat(beat); }, locatorGesture);
    locatorBand::paintCaptions(g, { left, rowsHeight(), labelWidth, locator::bandHeight });
}

void Arrangement::Timeline::paintMarkerLines(juce::Graphics& g, float top, float bottom)
{
    for (const auto& m : markers.shown())
    {
        if (m.id == 0) continue; // the ghost of a marker being created
        const auto colour = MarkerLanes::colourOf(owner.session, m);
        g.setColour(colour.withAlpha(0.85f));
        g.drawVerticalLine(xPixel(m.start), top, bottom);
        if (!m.range) continue;
        g.setColour(colour.withAlpha(0.45f));
        g.drawVerticalLine(xPixel(m.end), top, bottom);
    }
}

void Arrangement::Timeline::paintPinnedBlock(juce::Graphics& g, int left)
{
    const int count = static_cast<int>(rows.size());
    if (pinnedStart >= count) return;
    const int y = pinnedTop(), band = pinnedHeight();
    const int laneX = left + labelWidth;
    const int laneWidth = std::max(0, getWidth() - laneX);
    // A stronger rule separates the pinned footer from the scrolling music above it.
    g.setColour(palette::divider);
    g.drawHorizontalLine(y - 1, 0, static_cast<float>(getWidth()));
    // The grid and the markers stay in the lane: a bar scrolled left of it never crosses the pinned headers.
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(laneX, y, laneWidth, band);
    g.setColour(palette::canvas);
    g.fillRect(laneX, y, laneWidth, band);
    // The footer continues the grid above it: the same bars, subdivisions and shading.
    paintGrid(g, g.getClipBounds(), y, y + band);
    for (int r = pinnedStart; r < count; ++r)
    {
        g.setColour(palette::divider);
        g.drawHorizontalLine(top(r + 1), static_cast<float>(laneX), static_cast<float>(getWidth()));
    }
    paintMarkerLines(g, static_cast<float>(y), static_cast<float>(y + band));
}
}
