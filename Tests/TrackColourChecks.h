#pragma once

// D22: track colours inherited by parts. Model state, one-step history, persistence,
// command-side targeting and rendered propagation to headers and parts.

static bool colourCloseTo(juce::Colour a, juce::Colour b)
{
    const auto diff = [](int x, int y) { return x > y ? x - y : y - x; };
    return diff(a.getRed(), b.getRed()) <= 8
        && diff(a.getGreen(), b.getGreen()) <= 8
        && diff(a.getBlue(), b.getBlue()) <= 8;
}

// Random automation lane colours: each open lane its own colour, one undo step.
static void checkRandomLaneColours(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("RandomLaneColours"));
    const auto first = session.trackIdentity(0);
    require(session.addAutomationLane(first, "channel/volume").wasOk() && session.addAutomationLane(first, "channel/pan").wasOk()
        && session.randomiseAutomationLaneColours({ first }).wasOk()
        && !session.automationLaneColour(first, "channel/volume").isTransparent()
        && session.automationLaneColour(first, "channel/volume") != session.automationLaneColour(first, "channel/pan"),
        "Random lane colours give each open lane a distinct colour");
    require(session.undo() && session.automationLaneColour(first, "channel/volume").isTransparent()
        && session.automationLaneColour(first, "channel/pan").isTransparent(), "Random lane colours are one undo step");
}

static void checkTrackColours(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("TrackColours"));
    const auto first = session.trackIdentity(0);
    require(session.addTrack().wasOk(), "Second colour target");
    const auto second = session.trackIdentity(1);
    require(defaultTrackColour == composer::style::colours::tracks[0],
        "The default track colour mirrors the first kit palette colour");
    require(!session.trackHasCustomColour(first) && session.trackColour(first) == defaultTrackColour
        && !session.trackHasCustomColour(second), "Missing colour uses the established default");
    const juce::Colour blue(0xff3a6ea5), pale(0xffe2d3a6);
    require(session.setTrackColour(first, blue).wasOk() && session.trackHasCustomColour(first)
        && session.trackColour(first) == blue && !session.trackHasCustomColour(second)
        && session.trackColour(second) == defaultTrackColour, "One track keeps its colour independently");
    require(session.setTrackColour(second, pale).wasOk() && session.trackColour(second) == pale
        && session.trackColour(first) == blue, "Light colour applies independently");
    require(session.setTrackColour(first, juce::Colour(0x80ff0000)).failed()
        && session.trackColour(first) == blue && session.trackHasCustomColour(first),
        "Transparent picker values are rejected before mutating");
    // An accepted value, a repeated identical value and a second accepted value are exactly
    // two undo steps; the identical repeat never writes another transaction.
    require(session.setTrackColour(first, blue).wasOk(), "Repeat of the current colour is accepted without writing");
    require(session.undo() && session.trackColour(second) == defaultTrackColour
        && session.trackColour(first) == blue, "One step unwinds the second colour");
    require(session.undo() && session.trackColour(first) == defaultTrackColour
        && session.trackColour(second) == defaultTrackColour, "Second step unwinds the first colour; the repeat added none");
    require(session.redo() && session.trackColour(first) == blue, "Redo restores the first colour");
    require(session.redo() && session.trackColour(second) == pale, "Redo restores the second colour");
    require(!session.canRedo(), "Two accepted changes are exactly the two redo steps");
    require(session.resetTrackColour(first).wasOk() && !session.trackHasCustomColour(first)
        && session.trackColour(first) == defaultTrackColour, "Reset returns to the established default");
    require(session.undo() && session.trackColour(first) == blue && session.trackColour(second) == pale,
        "Reset is one undoable transaction");
    require(session.setTrackColour({}, blue).failed() && session.setTrackColour({}, juce::Colour(0xff000000)).failed(),
        "Invalids/stale identities never redirect");
    // Random colours: every target gets its own opaque colour, all in one undo step.
    require(session.randomiseTrackColours({ first, second }).wasOk() && session.trackHasCustomColour(first)
        && session.trackHasCustomColour(second) && session.trackColour(first) != session.trackColour(second)
        && session.trackColour(first).isOpaque(), "Random colours give each selected track a distinct colour");
    require(session.undo() && session.trackColour(first) == blue && session.trackColour(second) == pale,
        "Random track colours are one undo step");
    require(session.randomiseTrackColours({}).failed(), "Random colours need a track");

    // Rendered propagation: headers and parts draw their track colour.
    require(session.setTrackHeight(first, 76).wasOk() && session.setTrackHeight(second, 76).wasOk(), "Colour sample heights");
    require(session.addPart(0, 0).wasOk(), "Part on coloured first track");
    const auto part1 = session.selectedPart();
    require(session.addPart(1, 30).wasOk(), "Part on coloured second track");
    const auto part2 = session.selectedPart();
    require(part1.isValid() && part2.isValid() && part1 != part2, "Parts exist on each coloured track");

    Arrangement arrangement(session);
    arrangement.setSize(1600, 420);
    arrangement.refresh();
    juce::Viewport* viewport = nullptr;
    for (auto* child : arrangement.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) viewport = v;
    require(viewport != nullptr, "Colour render viewport");
    auto* timeline = viewport->getViewedComponent();
    const auto sample = [&](const juce::Rectangle<int>& timelineRect) -> juce::Colour
    {
        const auto area = arrangement.getLocalArea(timeline, timelineRect);
        const auto image = arrangement.createComponentSnapshot(area);
        return image.getPixelAt(area.getWidth() / 2, area.getHeight() / 2);
    };
    // Timeline geometry comes from the live column width: 24px ruler, 18px/beat, +4 part inset.
    const int column = arrangement.trackColumnWidth();
    const auto partX = [column](double beat) { return column + juce::roundToInt(beat * 18) + 4; };
    const int tempoRow = session.tempoTrackHeight() + style::trackBandHeight; // D42: the tempo row sits under the ruler, then the band seam
    const auto headerStrip = [&](int row) { return sample(juce::Rectangle<int>(2, 24 + locator::bandHeight + tempoRow + row * 76 + 30, 2, 2)); };
    const int rowTop = 24 + locator::bandHeight + tempoRow;
    const auto row0 = juce::Rectangle<int>(partX(0), rowTop - 25, 30, 60), row1 = juce::Rectangle<int>(partX(30), rowTop + 71, 30, 60);
    require(colourCloseTo(headerStrip(0), blue) && colourCloseTo(headerStrip(1), pale),
        "Header strips show each track's colour");
    require(colourCloseTo(sample(row0), blue), "Part fill uses its track colour");
    // part2 was created last and is selected: its title keeps the track colour, its content takes the selection tone.
    const auto title = [&](int row) { return juce::Rectangle<int>(partX(30) + 150, 24 + locator::bandHeight + tempoRow + row * 76 + 6, 30, 6); };
    const auto selectedFill = composer::style::colours::selectedPart;
    require(colourCloseTo(sample(title(1)), pale) && colourCloseTo(sample(row1), selectedFill),
        "A selected part keeps its track colour in the title and takes the selection tone in its content");
    require(session.movePart(part2, 0, 30).wasOk(), "Move part to coloured destination");
    arrangement.refresh();
    require(colourCloseTo(sample(juce::Rectangle<int>(partX(30), rowTop - 5, 30, 60)), selectedFill)
            && colourCloseTo(sample(title(0)), blue),
        "A moved part adopts the destination track's colour and keeps its selection cue");
    require(session.undo(), "Undo part move");
    arrangement.refresh();
    require(colourCloseTo(sample(title(1)), pale), "Undo re-adopts the original colour");
    require(colourCloseTo(sample(row0), blue), "Unselected part stays plain after the move round trip");
    require(session.resetTrackColour(first).wasOk(), "Reset first header for default look");
    require(session.selectTrack(1), "Leave the reset row unselected for the default pan");
    arrangement.refresh();
    const auto resetHeader = headerStrip(0), resetPart = sample(row0);
    require(colourCloseTo(resetHeader, defaultTrackColour), "Reset header shows the default track colour stripe");
    require(colourCloseTo(resetPart, defaultTrackColour), "Reset part uses default");
    require(session.undo() && session.trackColour(first) == blue, "Rendered reset undoes");
    const auto image = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
    juce::MemoryOutputStream output;
    require(juce::PNGImageFormat().writeImageToStream(image, output)
        && juce::File("/tmp/d22-colours.png").replaceWithData(output.getData(), output.getDataSize()),
        "Render track colours");

    // Persistence and legacy fallback.
    const auto file = directory.getChildFile("TrackColours.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "Colour save/reopen");
    require(session.trackColour(session.trackIdentity(0)) == blue
        && session.trackColour(session.trackIdentity(1)) == pale
        && session.trackHasCustomColour(session.trackIdentity(0)), "Per-track colours persist");
    const auto stale = first;
    require(session.setTrackColour(stale, blue).failed(), "Stale identity never redirects after reopen");
    require(session.resetTrackColour(session.trackIdentity(1)).wasOk(), "Reset second before legacy save");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "Explicit reset round trip");
    require(session.trackColour(session.trackIdentity(0)) == blue
        && !session.trackHasCustomColour(session.trackIdentity(1))
        && session.trackColour(session.trackIdentity(1)) == defaultTrackColour,
        "Missing/invalid stored colours reopen with the established default");

    // The track context menu offers both actions for one track and disables them for a group.
    session.selectTrack(0);
    arrangement.refresh();
    const auto single = ArrangementChecks::trackMenu(arrangement, session.trackIdentity(0));
    int colourID = 0, resetID = 0;
    bool colourEnabled = false, resetEnabled = false, renameEnabled = false;
    juce::String colourText, resetText;
    for (juce::PopupMenu::MenuItemIterator it(single, true); it.next();)
    {
        const auto& item = it.getItem();
        if (item.itemID == command::chooseTrackColour)
        { colourID = item.itemID; colourEnabled = item.isEnabled; colourText = item.text; }
        else if (item.itemID == command::resetTrackColour)
        { resetID = item.itemID; resetEnabled = item.isEnabled; resetText = item.text; }
        else if (item.itemID == 1) renameEnabled = item.isEnabled;
    }
    require(colourID == command::chooseTrackColour && resetID == command::resetTrackColour
        && colourText.contains("Colour") && resetText.contains("Colour")
        && colourEnabled && resetEnabled && renameEnabled, "Track menu offers colour actions for one track");
    require(session.selectTrack(1, true), "Extend selection to a group");
    arrangement.refresh();
    const auto grouped = ArrangementChecks::trackMenu(arrangement, session.trackIdentity(0));
    for (juce::PopupMenu::MenuItemIterator it(grouped, true); it.next();)
    {
        const auto& item = it.getItem();
        if (item.itemID == command::chooseTrackColour || item.itemID == command::resetTrackColour)
            require(item.isEnabled && item.text.contains("Colours"), "Colour actions apply to a group selection");
    }

    // D22 follow-up: piano-roll notes and velocity inherit the selected part's track colour.
    {
        ProjectSession rollSession(directory.getChildFile("TrackColourRoll"));
        require(rollSession.addPart(0, 0).wasOk(), "Part for editor colouring");
        std::vector<juce::ValueTree> added;
        require(rollSession.addNotes({{1.0, 1.0, 60, 100}}, added).wasOk() && added.size() == 1, "Editor colour note");
        PianoRoll roll(rollSession);
        roll.setSize(900, 520);
        roll.refresh();
        juce::Viewport* rollViewport = nullptr;
        for (auto* child : roll.getChildren()) if (auto* v = dynamic_cast<juce::Viewport*>(child)) rollViewport = v;
        require(rollViewport != nullptr, "Piano roll viewport");
        auto* canvas = rollViewport->getViewedComponent();
        const auto sampleCanvas = [&](int canvasX, int canvasY) -> juce::Colour
        {
            const auto area = roll.getLocalArea(canvas, juce::Rectangle<int>(canvasX, canvasY, 2, 2));
            const auto image = roll.createComponentSnapshot(area);
            return image.getPixelAt(1, 1);
        };
        // The lane column is wide enough for its headers; canvas-relative coordinates are unchanged.
        // Sample the note body above both resize handles and outside the pitch label: the left
        // handle starts at y+3, the text sits on the vertical middle. D32 made both edges resizable.
        const int noteX = 90, noteY = (127 - 60) * 18 + 2;
        require(colourCloseTo(sampleCanvas(noteX, noteY), defaultTrackColour),
            "Editor note uses the established green for a default-colour track");
        require(rollSession.setTrackColour(rollSession.trackIdentity(0), blue).wasOk(), "Colour the editor track");
        roll.refresh();
        require(colourCloseTo(sampleCanvas(noteX, noteY), blue), "Editor note fill follows its track colour");
        const auto centre = juce::Point<float>(88.0f, static_cast<float>((127 - 60) * 18));
        const auto click = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), centre,
            juce::ModifierKeys(), 1.0f, 0, 0, 0, 0, canvas, canvas, juce::Time::getCurrentTime(),
            centre, juce::Time::getCurrentTime(), 1, false);
        static_cast<juce::Component*>(canvas)->mouseDown(click);
        require(colourCloseTo(sampleCanvas(noteX + 30, noteY - 2), composer::style::colours::capLight) // the note's top pixel row, past its rounded corner
                    && colourCloseTo(sampleCanvas(noteX + 30, noteY + 7), blue), // past the handle and the label
            "Selected editor notes keep their track colour inside a white outline (composer, 2026-11-13)");
        // Velocity opens the lane stack; bars draw at note.start*88 - viewX inside that lane.
        const auto velocityBounds = roll.velocityLaneBounds();
        const int velocityX = velocityBounds.getX() + 88 - rollViewport->getViewPositionX();
        const auto velocityArea = juce::Rectangle<int>(velocityX, velocityBounds.getY() + velocityBounds.getHeight() - 8, 2, 2);
        const auto velocityImage = roll.createComponentSnapshot(velocityArea);
        require(colourCloseTo(velocityImage.getPixelAt(1, 1), blue),
            "Velocity keeps the track colour; selection is shown on its handle");
        const auto rollImage = roll.createComponentSnapshot(roll.getLocalBounds());
        juce::MemoryOutputStream rollOutput;
        require(juce::PNGImageFormat().writeImageToStream(rollImage, rollOutput)
            && juce::File("/tmp/d22-roll-colours.png").replaceWithData(rollOutput.getData(), rollOutput.getDataSize()),
            "Render piano-roll track colours");
    }
}

// Every part has a title band in its track colour; selecting one part or several turns only the content into one tone.
namespace composer
{
struct PartSelectionChecks
{
    static void run(const juce::File& directory, const juce::File& renders)
    {
        ProjectSession session(directory.getChildFile("PartSelection"));
        const std::vector<std::pair<juce::String, juce::Colour>> tracks {
            { "Cello", juce::Colour(0xffa5570f) }, { "String Ensemble", juce::Colour(0xffa5570f) }, { "Accordion", juce::Colour(0xff2e7d6e) },
            { "Basses", juce::Colour(0xff1b2340) }, { "Celli", juce::Colour(0xffa5570f) }, { "Guide", juce::Colour(0xffa9d934) },
            { "Low row", juce::Colour(0xffa5570f) } };
        std::vector<juce::ValueTree> parts;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            const auto index = static_cast<int>(i);
            require(i == 0 || session.addTrack().wasOk(), "Part selection: track");
            require(session.setTrackColour(session.trackIdentity(index), tracks[i].second).wasOk(), "Part selection: colour");
            require(session.addPart(index, 4).wasOk(), "Part selection: part");
            parts.push_back(session.selectedPart());
            require(session.renamePart(parts.back(), tracks[i].first).wasOk(), "Part selection: name");
            std::vector<juce::ValueTree> added;
            std::vector<NoteValue> notes;
            for (int n = 0; n < 13; ++n) notes.push_back({ n * 1.1, 0.8, 55 + (n * 5) % 17, 90 });
            require(session.addNotes(notes, added).wasOk(), "Part selection: notes");
        }
        require(session.setPartsMuted({ parts[4] }, true).wasOk(), "Part selection: mute");
        require(session.setTrackHeight(session.trackIdentity(6), trackHeight::minimum).wasOk(), "Part selection: low row");
        Arrangement arrangement(session);
        arrangement.setSize(1000, 960);
        const auto previous = composer::style::currentTheme();
        for (const auto theme : { composer::style::Theme::dark, composer::style::Theme::light, composer::style::Theme::grey })
        {
            composer::style::setTheme(theme);
            for (const auto& selected : { std::vector<juce::ValueTree> { parts[1] }, parts })
            {
                require(session.selectParts(selected), "Part selection: select");
                arrangement.refresh();
                const auto image = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
                if (renders != juce::File())
                {
                    renders.createDirectory();
                    juce::FileOutputStream out(renders.getChildFile("part-selection-" + juce::String(selected.size() == 1 ? "one-" : "all-")
                                                                    + composer::style::themeKey(theme) + ".png"));
                    out.setPosition(0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream(arrangement.createComponentSnapshot(arrangement.getLocalBounds(), true, 2.0f), out);
                }
                {
                    // "Cello" has no descender: the space above its capital equals the space down to the line.
                    const auto all = session.parts();
                    const auto cello = *std::find_if(all.begin(), all.end(), [&](const auto& part) { return part.identity == parts[0]; });
                    const auto rect = arrangement.getLocalArea(&arrangement.timelineView(), arrangement.partBounds(cello).toNearestInt());
                    const auto band = arrangement.createComponentSnapshot(rect.withHeight(15).withTrimmedLeft(4).withWidth(40), true, 2.0f);
                    int first = -1, last = -1;
                    for (int y = 0; y < band.getHeight(); ++y)
                        for (int x = 0; x < band.getWidth(); ++x)
                            if (band.getPixelAt(x, y).getPerceivedBrightness() > 0.8f) { if (first < 0) first = y; last = y; break; }
                    require(first > 0 && std::abs(first - (band.getHeight() - 1 - last)) <= 3, "Part selection: the name is centred in its title band");
                }
                for (const auto& part : session.parts())
                {
                    const auto at = std::find(parts.begin(), parts.end(), part.identity);
                    if (at == parts.end()) continue;
                    const auto rect = arrangement.getLocalArea(&arrangement.timelineView(), arrangement.partBounds(part).toNearestInt());
                    const auto track = tracks[(size_t) (at - parts.begin())].second;
                    const bool on = std::find(selected.begin(), selected.end(), part.identity) != selected.end();
                    const auto body = image.getPixelAt(rect.getRight() - 5, rect.getBottom() - 4);
                    const auto title = image.getPixelAt(rect.getRight() - 12, rect.getY() + 7);
                    if (part.muted)
                        require(on == colourCloseTo(body, composer::style::colours::selectedPartMuted), "Part selection: a muted part takes the quieter tone");
                    else
                    {
                        const auto tone = composer::style::colours::selectedPart;
                        if (!colourCloseTo(body, on ? tone : track)) std::cerr << part.name << " " << body.toString() << " " << rect.toString() << std::endl;
                        require(colourCloseTo(body, on ? tone : track), "Part selection: only a selected part's content changes tone");
                        require(colourCloseTo(title, on && rect.getHeight() < 28 ? tone : track),
                                "Part selection: the title keeps the track colour; a low row turns whole");
                    }
                }
            }
        }
        // The grid shades every other bar, and the pinned footer continues the same bars, subdivisions and shading.
        for (const auto theme : { composer::style::Theme::dark, composer::style::Theme::light, composer::style::Theme::grey })
        {
            composer::style::setTheme(theme);
            session.clearPartSelection();
            session.setGridSetting({ grid::Mode::fixed, 4 }); // beats show at 18 px
            for (const double zoom : { 18.0, 4.0 })
            {
                arrangement.restoreView(zoom, 0.0);
                arrangement.refresh();
                const auto image = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
                const auto& timeline = arrangement.timelineView();
                const auto column = arrangement.getLocalArea(&timeline, juce::Rectangle<int>(arrangement.trackColumnWidth(), 0, 1, 1)).getX();
                const int footer = arrangement.getHeight() - 30; // the master's row
                const auto all = session.parts();
                const auto guide = *std::find_if(all.begin(), all.end(), [&](const auto& part) { return part.identity == parts[5]; });
                const int above = arrangement.getLocalArea(&timeline, arrangement.partBounds(guide).toNearestInt()).getBottom() - 6;
                if (renders != juce::File())
                {
                    juce::FileOutputStream out(renders.getChildFile("alternate-bars-" + juce::String((int) zoom) + "-" + composer::style::themeKey(theme) + ".png"));
                    out.setPosition(0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream(image, out);
                }
                // Beats past the parts, which end at 20; at 4 px a beat the lines stand two bars apart.
                const int group = zoom * 4 < 28 ? 2 : 1;
                const auto same = [](juce::Colour a, juce::Colour b)
                { return std::abs(a.getRed() - b.getRed()) <= 2 && std::abs(a.getGreen() - b.getGreen()) <= 2 && std::abs(a.getBlue() - b.getBlue()) <= 2; };
                for (int bar = 5; bar < 9; ++bar)
                {
                    const int x = column + juce::roundToInt((bar * 4 + 0.6) * zoom);
                    const bool shaded = bar / group % 2 == 1;
                    const auto canvas = composer::style::colours::canvas;
                    const auto expected = shaded ? canvas.overlaidWith(composer::style::colours::barShade) : canvas;
                    require(same(image.getPixelAt(x, footer), expected), "Alternate bars: the footer shades every other bar");
                }
                int different = 0, lines = 0;
                for (int x = column + juce::roundToInt(24 * zoom); x < std::min(arrangement.getWidth() - 40, column + juce::roundToInt(40 * zoom)); ++x)
                    if (!same(image.getPixelAt(x, footer), image.getPixelAt(x, above))) ++different;
                    else if (!same(image.getPixelAt(x, footer), image.getPixelAt(x + 1, footer))) ++lines;
                require(zoom < 18.0 || lines > 12, "Alternate bars: the footer draws the beats, not only the bars");
                require(different == 0, "Alternate bars: the footer's grid matches the grid above it");
            }
        }
        composer::style::setTheme(previous);
    }
};
}
