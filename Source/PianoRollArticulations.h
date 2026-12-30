// Included by PianoRoll.cpp after its viewport definition; owns only editor view/gesture state.
struct PianoRoll::Articulations : juce::Component, juce::SettableTooltipClient, private juce::ScrollBar::Listener
{
    explicit Articulations(PianoRoll& p) : owner(p)
    {
        setTitle("Articulation lanes");
        setWantsKeyboardFocus(true);
        addChildComponent(rowScroll);
        rowScroll.setSingleStepSize(rowHeight);
        rowScroll.addListener(this);
        setDescription("Directions of the active part. Draw inserts; Select moves; Erase removes. Snap follows note attacks; Alt bypasses snap. Escape cancels.");
    }
    static constexpr int headerHeight = 24, rowHeight = 20, topPadding = 4, bottomPadding = 8;
    static constexpr int rowTop = headerHeight + topPadding;
    int rowAreaHeight() const { return std::max(0, getHeight() - rowTop - bottomPadding); }
    struct Row { juce::String rack, node, id, name; bool available = true; juce::Colour colour; };
    struct Mark { directions::Direction direction; double start = 0, end = 0; int row = -1; bool explicitStart = false, substituted = false; };
    PianoRoll& owner;
    juce::ScrollBar rowScroll { true };
    juce::ValueTree part;
    std::optional<directions::Part> descriptor;
    std::vector<Row> rows;
    std::vector<directions::Direction> changes;
    std::vector<Mark> marks;
    std::vector<juce::String> selected;
    std::optional<directions::Direction> preview, dragOrigin;
    juce::String dragOriginRow;
    juce::String heading, erasing;
    int focusedRow = 0, scroll = 0, captionScroll = 0, captionWidth = 120;
    bool focused = false, dragging = false;
    double base = 0, downBeat = 0, downSource = 0;

    bool shown() const { return part.getProperty("composerArticulationsShown", true); }
    bool folded() const { return part["composerArticulationsFolded"]; }
    bool editable() const { return descriptor && std::any_of(rows.begin(), rows.end(), [](const auto& r) { return r.available; }); }
    int height() const
    {
        if (!shown()) return 0;
        if (folded()) return headerHeight;
        if (rows.empty()) return headerHeight + style::metrics::controlHeight;
        // At most 80 px of rows until the composer drags the bottom edge; the notes keep at least 80 px.
        const auto available = owner.getHeight() - owner.rulerHeight() - owner.laneStackHeight()
            - headerHeight - topPadding - bottomPadding - 80;
        const int all = (int) rows.size() * rowHeight;
        const int chosen = part.isValid() && (int) part["composerArticulationsHeight"] > 0 ? (int) part["composerArticulationsHeight"] : 80;
        return rowTop + bottomPadding + std::clamp(std::min(chosen, all), rowHeight, std::max(rowHeight, available));
    }
    // The bottom edge of the block is a drag handle for its height (kept with the part, like the lane scroll).
    static constexpr int gripHeight = 6;
    bool onGrip(float y) const { return !folded() && !rows.empty() && y >= getHeight() - gripHeight; }
    bool resizing = false;
    int resizeStartY = 0, resizeStartArea = 0;
    void setAreaHeight(int area)
    {
        if (!part.isValid()) return;
        part.setProperty("composerArticulationsHeight", std::clamp(area, rowHeight, std::max(rowHeight, (int) rows.size() * rowHeight)), nullptr);
        owner.resized();
        scroll = juce::jlimit(0, std::max(0, (int) rows.size() * rowHeight - rowAreaHeight()), scroll);
        saveView(); resized(); owner.repaint();
    }
    int rowAt(float y) const
    {
        if (folded() || y < rowTop || y >= getHeight() - bottomPadding) return -1;
        const int row = ((int) y - rowTop + scroll) / rowHeight;
        return juce::isPositiveAndBelow(row, (int) rows.size()) ? row : -1;
    }
    float x(double project) const
    { return (float) (owner.keyWidth + (project - owner.session.editorOriginInBeats() + owner.displayShiftInBeats()) * owner.pixelsPerQuarter - owner.viewport->getViewPositionX()); }
    double project(float position, bool alt) const
    { return snap(owner.session.editorOriginInBeats() - owner.displayShiftInBeats() + (position - owner.keyWidth + owner.viewport->getViewPositionX()) / owner.pixelsPerQuarter, alt); }
    double snap(double beat, bool bypass) const
    {
        if (bypass || !descriptor) return beat;
        std::optional<double> nearest;
        const auto lead = descriptor->start - base;
        for (const auto& note : owner.session.notes(part))
        {
            const auto seqStart = note.value.start + lead;
            auto attack = base + seqStart;
            if (descriptor->loopLength > 0)
            {
                const auto length = descriptor->loopLength;
                if (seqStart < descriptor->loopStart || seqStart >= descriptor->loopStart + length) continue;
                attack -= descriptor->loopStart;
                const auto first = std::ceil((descriptor->start - attack) / length);
                const auto last = std::ceil((descriptor->end - attack) / length) - 1;
                if (first > last) continue;
                attack += std::clamp(std::floor((beat - attack) / length + 0.5), first, last) * length;
            }
            if (attack < descriptor->start || attack >= descriptor->end) continue;
            if (!nearest || std::abs(attack - beat) < std::abs(*nearest - beat)
                || (std::abs(attack - beat) == std::abs(*nearest - beat) && attack < *nearest)) nearest = attack;
        }
        return nearest.value_or(beat);
    }
    double source(double projectBeat) const
    {
        if (!descriptor) return 0;
        const auto relative = projectBeat - base;
        return descriptor->loopLength > 0 ? descriptor->loopStart + relative - std::floor(relative / descriptor->loopLength) * descriptor->loopLength : relative;
    }
    void revealRow()
    {
        const auto visible = std::max(rowHeight, rowAreaHeight());
        scroll = juce::jlimit(std::max(0, (focusedRow + 1) * rowHeight - visible), focusedRow * rowHeight, scroll);
        saveView();
    }
    void saveView()
    {
        if (part.isValid()) part.setProperty("composerArticulationsScroll", scroll, nullptr);
        rowScroll.setCurrentRangeStart(scroll, juce::dontSendNotification);
    }
    void scrollBarMoved(juce::ScrollBar*, double position) override
    { scroll = juce::roundToInt(position); saveView(); repaint(); }
    void resized() override
    {
        const auto body = rowAreaHeight();
        rowScroll.setBounds(getWidth() - 8, rowTop, 8, body);
        rowScroll.setRangeLimits(0, (double) rows.size() * rowHeight, juce::dontSendNotification);
        rowScroll.setCurrentRange(scroll, body, juce::dontSendNotification);
        rowScroll.setVisible(!folded() && (int) rows.size() * rowHeight > body);
    }
    void read()
    {
        const auto active = owner.session.selectedPart();
        if (part != active)
        {
            cancel(); selected.clear(); focused = false; focusedRow = 0; captionScroll = 0;
            part = active; scroll = (int) part["composerArticulationsScroll"];
        }
        descriptor = owner.session.articulationPart(part);
        base = owner.session.articulationSourceOrigin(part);
        changes = owner.session.articulationDirections(part);
        rows.clear(); marks.clear(); heading = "Articulations";
        int initial = 0;
        for (const auto& rack : owner.session.racks(part.getParent()))
            for (const auto& node : rack.nodes)
                if (node.type == rackNode::articulationType)
                {
                    heading = rack.name + juce::String::fromUTF8(" · ") + node.name;
                    initial = owner.session.rackConfiguredArticulation(rack.id, node.id);
                    for (const auto& output : node.outputs) if (output.midi && output.via.isNotEmpty())
                        rows.push_back({ rack.id, node.id, output.via, output.name, true, owner.session.articulationColour(rack.id, node.id, output.via) });
                }
        for (const auto& d : changes) if (!d.available && std::none_of(rows.begin(), rows.end(), [&](const auto& r) { return !r.available && r.id == d.row; }))
            rows.push_back({ d.rack, d.node, d.row, juce::String::fromUTF8("Unavailable · ") + d.row, false });
        std::erase_if(selected, [&](const auto& id) { return std::none_of(changes.begin(), changes.end(), [&](const auto& d) { return d.id == id; }); });
        focusedRow = juce::jlimit(0, std::max(0, (int) rows.size() - 1), focusedRow);
        captionWidth = 120;
        const auto font = style::font(style::metrics::small);
        for (const auto& r : rows) captionWidth = std::max(captionWidth, (int) std::ceil(juce::GlyphArrangement::getStringWidth(font, r.name)) + 16);
        if (descriptor)
        {
            std::vector<directions::Span> spans;
            owner.session.compiledArticulationSpans(spans);
            for (const auto& span : spans) if (span.part == part)
            {
                const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.id == span.row && r.available == span.available; });
                if (row == rows.end()) continue;
                auto change = std::find_if(changes.begin(), changes.end(), [&](const auto& d)
                { return d.playsRow == span.row && d.available == span.available && std::abs(source(span.start) - d.beat) < 1.0e-7; });
                marks.push_back({ change != changes.end() ? *change : directions::Direction {}, span.start, span.end,
                    (int) (row - rows.begin()), change != changes.end(), span.substituted });
            }
            if (spans.empty() || std::none_of(spans.begin(), spans.end(), [&](const auto& s) { return s.part == part; }))
                if (!rows.empty() && rows.front().available)
                    marks.push_back({ {}, descriptor->start, descriptor->end, juce::jlimit(0, (int) rows.size() - 1, initial), false });
        }
        scroll = juce::jlimit(0, std::max(0, (int) rows.size() * rowHeight - std::max(rowHeight, height() - rowTop - bottomPadding)), scroll);
        setVisible(shown()); resized(); repaint();
    }
    void cancel() { dragging = false; preview.reset(); erasing.clear(); repaint(); }
    void focus()
    {
        focused = true; owner.focusedLane = owner.focusedRegion = -1;
        if (isShowing() && !hasKeyboardFocus(false)) grabKeyboardFocus();
        repaint(); if (owner.onSelectionChanged) owner.onSelectionChanged();
    }
    bool isSelected(const juce::String& id) const { return std::find(selected.begin(), selected.end(), id) != selected.end(); }
    const Mark* hit(juce::Point<float> point) const
    {
        const auto row = rowAt(point.y);
        for (const auto& mark : marks) if (mark.row == row && mark.explicitStart && point.x >= x(mark.start) - 4 && point.x < x(mark.end)) return &mark;
        return nullptr;
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::canvas);
        g.setColour(palette::surface); g.fillRect(0, 0, getWidth(), headerHeight);
        style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre({ owner.keyWidth + 10.0f, 12.0f }), !folded(), palette::secondary);
        g.setColour(palette::text); g.setFont(style::font(11));
        g.drawText(heading, owner.keyWidth + 24, 0, std::max(0, getWidth() - owner.keyWidth - 32), headerHeight, juce::Justification::centredLeft);
        if (folded()) return;
        if (rows.empty())
        {
            g.setColour(palette::secondary); g.setFont(style::font(style::metrics::small));
            g.drawText("No Articulation Split on this track", getLocalBounds().withTrimmedTop(headerHeight)
                       .withTrimmedLeft(owner.keyWidth + 8), juce::Justification::centredLeft);
            return;
        }
        // Grip: a short rule on the bottom edge, drag to resize the block.
        g.setColour(palette::divider);
        g.fillRect(getWidth() / 2 - 12, getHeight() - 3, 24, 2);
        juce::Graphics::ScopedSaveState body(g);
        g.reduceClipRegion(0, rowTop, getWidth(), rowAreaHeight());
        g.setColour(palette::surface); g.fillRect(0, rowTop, owner.keyWidth, rowAreaHeight());
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto y = rowTop + i * rowHeight - scroll;
            if (y + rowHeight <= rowTop || y >= getHeight() - bottomPadding) continue;
            if (i % 2) { g.setColour(palette::field.withAlpha(0.45f)); g.fillRect(owner.keyWidth, y, getWidth() - owner.keyWidth, rowHeight); }
            juce::Graphics::ScopedSaveState caption(g);
            g.reduceClipRegion(0, y, owner.keyWidth - 6, rowHeight);
            g.setFont(style::font(style::metrics::small)); g.setColour(!rows[(size_t) i].available ? palette::danger : focused && focusedRow == i ? palette::accent : palette::secondary);
            const auto width = (int) std::ceil(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::small), rows[(size_t) i].name));
            g.drawText(rows[(size_t) i].name, std::max(4, owner.keyWidth - width - 8) - captionScroll, y, width, rowHeight, juce::Justification::centredLeft, false);
        }
        g.reduceClipRegion(owner.keyWidth, rowTop, getWidth() - owner.keyWidth, rowAreaHeight());
        g.setColour(palette::rollGrid);
        const auto start = owner.session.editorOriginInBeats() - owner.displayShiftInBeats() + owner.viewport->getViewPositionX() / owner.pixelsPerQuarter;
        const auto end = start + (getWidth() - owner.keyWidth) / owner.pixelsPerQuarter;
        if (owner.gridStep() * owner.pixelsPerQuarter >= 4)
            for (auto beat : owner.session.gridLines(start, end, owner.pixelsPerQuarter))
                g.drawVerticalLine(juce::roundToInt(x(beat)), (float) rowTop, (float) (getHeight() - bottomPadding));
        for (const auto& mark : marks)
        {
            const auto y = rowTop + mark.row * rowHeight - scroll;
            const bool chosen = isSelected(mark.direction.id) && mark.explicitStart;
            // D129: an articulation the split lacks draws like an unavailable one.
            const auto colour = rows[(size_t) mark.row].available && !mark.substituted ? rows[(size_t) mark.row].colour : palette::danger;
            const juce::Rectangle<float> rect(x(mark.start), (float) y + 1, std::max(1.0f, x(mark.end) - x(mark.start)), rowHeight - 2.0f);
            g.setColour(chosen ? palette::selection : colour.withAlpha(mark.explicitStart ? 0.85f : 0.24f)); g.fillRect(rect);
            if (chosen) { g.setColour(palette::accent); g.drawRect(rect, 1); }
            if (mark.explicitStart) { g.setColour(palette::accent); g.fillRect(rect.withWidth(2)); }
        }
        if (preview)
        {
            // Preview is a start grip only; the model still owns derived ends until mouse-up.
            const auto period = descriptor->loopLength;
            double beat = base + preview->beat - (period > 0 ? descriptor->loopStart : 0);
            if (period > 0) beat += std::ceil((start - beat) / period) * period;
            for (int n = 0; n < 4096 && beat < end; ++n)
            {
                g.setColour(palette::accent); g.fillRect(x(beat), (float) (rowTop + focusedRow * rowHeight - scroll), 2.0f, (float) rowHeight);
                if (period <= 0) break;
                beat += period;
            }
        }
    }
    void invoke(int id) { if (owner.onArticulationCommand) owner.onArticulationCommand(id); else command(id); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        owner.cancelGesture(); focus();
        if (onGrip(e.position.y)) { resizing = true; resizeStartY = e.getScreenY(); resizeStartArea = rowAreaHeight(); return; }
        if (e.y < headerHeight) { invoke(command::articulationFold); return; }
        const auto row = rowAt(e.position.y);
        if (row < 0) return;
        focusedRow = row;
        if (e.x < owner.keyWidth) { repaint(); return; }
        if (!descriptor || project(e.position.x, true) < descriptor->start || project(e.position.x, true) >= descriptor->end) return;
        const auto* found = hit(e.position);
        if (owner.tool == Tool::erase)
        { if (found) { erasing = found->direction.id; dragging = true; } return; }
        if (owner.tool == Tool::draw || owner.tool == Tool::paint)
        {
            if (!rows[(size_t) row].available) return;
            const auto& r = rows[(size_t) row];
            preview = directions::Direction { {}, source(project(e.position.x, e.mods.isAltDown())), r.rack, r.node, r.id };
            dragOrigin.reset(); dragOriginRow.clear();
        }
        else if (found)
        {
            if (e.mods.isShiftDown()) { if (isSelected(found->direction.id)) std::erase(selected, found->direction.id); else selected.push_back(found->direction.id); }
            else selected = { found->direction.id };
            if (found->direction.available)
            { preview = found->direction; dragOrigin = preview; dragOriginRow = rows[(size_t) found->row].id; }
        }
        else selected.clear();
        dragging = preview.has_value(); downBeat = project(e.position.x, true); downSource = preview ? preview->beat : 0;
        if (owner.tool == Tool::draw || owner.tool == Tool::paint) downSource = source(downBeat);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizing) { setAreaHeight(resizeStartArea + e.getScreenY() - resizeStartY); return; }
        if (!dragging || !preview) return;
        const int row = rowAt(e.position.y);
        if (row < 0 || !rows[(size_t) row].available) return;
        const auto& r = rows[(size_t) row];
        const auto unsnapped = project(e.position.x, true) + downSource - source(downBeat);
        const auto at = snap(unsnapped, e.mods.isAltDown());
        if (at < descriptor->start || at >= descriptor->end) return;
        // Back on its own row a direction keeps what it was made with; another row retargets it.
        if (dragOrigin && r.id == dragOriginRow) preview = dragOrigin;
        else retarget(*preview, r);
        preview->beat = source(at); focusedRow = row;
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (resizing) { resizing = false; return; }
        if (!dragging) return;
        auto proposal = preview; const auto remove = erasing; cancel();
        juce::String id;
        const auto result = remove.isNotEmpty() ? owner.session.deleteArticulationDirections(part, { remove })
            : proposal ? owner.session.setArticulationDirection(part, *proposal, &id) : juce::Result::ok();
        if (result.wasOk() && id.isNotEmpty()) selected = { id };
        owner.refresh(); owner.report(result);
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const auto row = rowAt(e.position.y);
        const auto hint = owner.articulationCommandHint ? owner.articulationCommandHint(e.y < headerHeight ? command::articulationFold : command::articulationInsert) : juce::String();
        if (const auto* found = hit(e.position); found != nullptr && found->substituted && row >= 0)
        {
            const auto& name = found->direction.abstract;
            const auto library = owner.session.articulationLibraryLink(rows[(size_t) row].rack, rows[(size_t) row].node);
            setTooltip("No " + name.substring(0, 1).toUpperCase() + name.substring(1) + " in "
                       + (library ? library->name : juce::String("this Articulation Split")) + ": playing " + rows[(size_t) row].name);
        }
        else setTooltip((row >= 0 ? rows[(size_t) row].name + juce::String::fromUTF8(" · ") : juce::String()) + hint
            + (e.x < owner.keyWidth && captionWidth > owner.keyWidth ? juce::String::fromUTF8(" · Scroll horizontally to read the full caption") : juce::String()));
        setMouseCursor(onGrip(e.position.y) ? juce::MouseCursor::UpDownResizeCursor
                       : e.y < headerHeight || e.x < owner.keyWidth ? juce::MouseCursor::NormalCursor : style::toolCursor(owner.currentToolIcon()));
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.x < owner.keyWidth && (wheel.deltaX != 0 || e.mods.isShiftDown()))
            captionScroll = juce::jlimit(0, std::max(0, captionWidth - owner.keyWidth), captionScroll - juce::roundToInt((wheel.deltaX != 0 ? wheel.deltaX : wheel.deltaY) * 120));
        else { scroll = juce::jlimit(0, std::max(0, (int) rows.size() * rowHeight - rowAreaHeight()), scroll - juce::roundToInt(wheel.deltaY * 80)); saveView(); }
        repaint();
    }
    void focusGained(juce::Component::FocusChangeType) override { focus(); }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey) { cancel(); return true; }
        return owner.onCommandKey && owner.onCommandKey(key);
    }
    static void retarget(directions::Direction& d, const Row& row)
    {
        d.rack = row.rack; d.node = row.node; d.row = row.id;
        d.nodeToken.clear(); d.rowToken.clear(); d.abstract.clear();
    }
    void commit(std::vector<directions::Direction> proposal)
    {
        juce::StringArray ids;
        const auto result = owner.session.editArticulationDirections(part, std::move(proposal), {}, &ids);
        if (result.wasOk()) { selected.clear(); for (const auto& id : ids) selected.push_back(id); }
        owner.refresh(); owner.report(result);
    }
    void command(int id)
    {
        if (id == command::articulationShow || id == command::articulationFold || id == command::articulationFocus)
        {
            cancel();
            if (id == command::articulationShow) part.setProperty("composerArticulationsShown", !shown(), nullptr);
            if (id == command::articulationFold) part.setProperty("composerArticulationsFolded", !folded(), nullptr);
            if (id == command::articulationFocus)
            { part.setProperty("composerArticulationsShown", true, nullptr); part.setProperty("composerArticulationsFolded", false, nullptr); }
            read(); owner.resized(); owner.repaintAll();
            if (id == command::articulationFocus) { focus(); revealRow(); }
            return;
        }
        if (id == command::selectAll) { selected.clear(); for (const auto& d : changes) selected.push_back(d.id); repaint(); return; }
        if (id == command::articulationNextRow || id == command::articulationPreviousRow)
        { focusedRow = juce::jlimit(0, std::max(0, (int) rows.size() - 1), focusedRow + (id == command::articulationNextRow ? 1 : -1)); revealRow(); repaint(); return; }
        if (id == command::articulationNext || id == command::articulationPrevious)
        {
            if (changes.empty()) return;
            int at = -1; for (int n = 0; n < (int) changes.size(); ++n) if (isSelected(changes[(size_t) n].id)) { at = n; break; }
            at = (at + (id == command::articulationNext ? 1 : (int) changes.size() - 1) + (int) changes.size()) % (int) changes.size();
            selected = { changes[(size_t) at].id };
            for (int i = 0; i < (int) rows.size(); ++i) if (rows[(size_t) i].id == changes[(size_t) at].playsRow && rows[(size_t) i].available == changes[(size_t) at].available) focusedRow = i;
            revealRow(); repaint(); return;
        }
        if (id == command::copy || id == command::cutSelection || id == command::duplicate)
        {
            auto& clipboard = owner.session.engineHost().clipboard->articulations;
            clipboard.clear(); for (const auto& d : changes) if (isSelected(d.id)) clipboard.push_back(d);
            if (id == command::copy) return;
        }
        if (id == command::deleteSelection || id == command::cutSelection)
        { const auto result = owner.session.deleteArticulationDirections(part, selected); owner.refresh(); owner.report(result); return; }
        if (!editable()) return;
        if (id == command::articulationInsert)
        {
            const auto& r = rows[(size_t) focusedRow]; if (!r.available) return;
            commit({ { {}, source(owner.session.positionInBeats()), r.rack, r.node, r.id } }); return;
        }
        if (id == command::paste || id == command::duplicate)
        {
            const auto& clipboard = owner.session.engineHost().clipboard->articulations;
            if (clipboard.empty()) return;
            auto proposal = clipboard;
            const auto step = std::max(1.0 / 960.0, owner.gridStep());
            const auto first = proposal.front().beat;
            const auto at = id == command::duplicate ? proposal.back().beat + step : source(owner.session.positionInBeats());
            for (auto& d : proposal) { d.id.clear(); d.beat += at - first; }
            commit(std::move(proposal)); return;
        }
        std::vector<directions::Direction> proposal;
        for (auto d : changes) if (isSelected(d.id))
        {
            if (id == command::articulationMoveLeft || id == command::articulationMoveRight)
                d.beat += (id == command::articulationMoveLeft ? -1 : 1) * std::max(1.0 / 960.0, owner.gridStep());
            if (id == command::articulationMoveUp || id == command::articulationMoveDown)
            {
                const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.id == d.playsRow && r.available == d.available; });
                if (row == rows.end()) return;
                const auto next = (int) (row - rows.begin()) + (id == command::articulationMoveUp ? -1 : 1);
                if (!juce::isPositiveAndBelow(next, (int) rows.size()) || !rows[(size_t) next].available) return;
                retarget(d, rows[(size_t) next]); focusedRow = next;
            }
            proposal.push_back(d);
        }
        if (!proposal.empty()) commit(std::move(proposal));
    }
};

void PianoRoll::applyArticulation(const juce::String& abstract)
{
    cancelGesture();
    const auto result = session.applyArticulation(session.selectedPart(), selection, abstract);
    refresh();
    report(result);
}
bool PianoRoll::canApplyArticulation() const { return articulations && articulations->editable() && !selection.empty(); }
bool PianoRoll::articulationLinked(const juce::String& abstract) const
{
    if (!articulations) return false;
    int index = 0;
    for (const auto& row : articulations->rows)
        if (row.available && session.articulationRowLink(row.rack, row.node, index++) == abstract) return true;
    return false;
}
bool PianoRoll::articulationsShown() const { return articulations && articulations->shown(); }
bool PianoRoll::articulationsFolded() const { return articulations && articulations->folded(); }
bool PianoRoll::articulationFocus() const { return articulations && articulations->focused && articulationsShown() && !articulationsFolded(); }
bool PianoRoll::canEditArticulations() const { return articulations && articulations->editable(); }
bool PianoRoll::hasArticulationSelection() const { return articulationFocus() && !articulations->selected.empty(); }
bool PianoRoll::canPasteArticulations() const { return articulationFocus() && !session.engineHost().clipboard->articulations.empty() && canEditArticulations(); }
void PianoRoll::articulationCommand(int id) { articulations->command(id); }
int PianoRoll::articulationHeight() const { return articulations ? std::max(Articulations::headerHeight, articulations->height()) : 0; }
int PianoRoll::noteTop() const { return rulerHeight() + transposeRowExtent() + articulationHeight(); }
juce::Component* PianoRoll::articulationLane() const { return articulations.get(); }
