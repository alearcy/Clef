#pragma once
// D66 MIDI takes: the comp step function, then the session: record modes, Stop placement of Replace and New take
// (driven without a MIDI device, from parts made as Tracktion records them), comp edits, editing through the comp,
// split, undo/redo and save/reopen.

namespace composer
{
struct TakesChecks
{
    static bool near(double a, double b) { return std::abs(a - b) <= 1.0e-6; }

    static void comp()
    {
        using namespace takes;
        Comp c = normalised({});
        require(at(c, -5) == 0 && at(c, 100) == 0, "D66 a part without sections plays take 0");
        c = with(c, 8, 16, 1);
        require(at(c, 7.99) == 0 && at(c, 8) == 1 && at(c, 15.99) == 1 && at(c, 16) == 0, "D66 a comp range plays its take over [from, to)");
        c = with(c, 12, 20, 2);
        require(at(c, 11) == 1 && at(c, 12) == 2 && at(c, 19) == 2 && at(c, 20) == 0, "D66 a later range overrides the earlier one");
        c = with(c, 0, 100, 0);
        require(c.size() == 1 && c.front().take == 0, "D66 a whole-part range collapses the comp");
        c = with(with(normalised({}), 4, 8, 1), 8, 12, 1);
        require(c.size() == 3 && at(c, 4) == 1 && at(c, 11) == 1 && at(c, 12) == 0, "D66 adjacent ranges of one take merge");
        const auto r = ranges(with(normalised({}), 4, 8, 1), 1, 0, 6);
        require(r.size() == 1 && near(r[0].first, 4) && near(r[0].second, 6), "D66 ranges clip to the part");
    }

    // A part on the track as Tracktion leaves it after a take: notes (pitch, project beat, length) per pass.
    static te::MidiClip* recorded(ProjectSession& s, te::AudioTrack& track, double from, double to,
                                  const std::vector<std::vector<std::tuple<int, double, double>>>& passes)
    {
        auto made = te::insertMIDIClip(track, "Rec", s.edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition::fromBeats(from), te::BeatPosition::fromBeats(to) }));
        require(made != nullptr, "D66 recorded part");
        for (size_t i = 0; i < passes.size(); ++i)
        {
            if (i == 0)
            {
                for (auto [p, b, l] : passes[0]) made->getSequence().addNote(p, te::BeatPosition::fromBeats(b - from), te::BeatDuration::fromBeats(l), 90, 0, nullptr);
                continue;
            }
            juce::MidiMessageSequence ms;
            for (auto [p, b, l] : passes[i])
            {
                const double on = s.edit->tempoSequence.toTime(te::BeatPosition::fromBeats(b)).inSeconds();
                const double off = s.edit->tempoSequence.toTime(te::BeatPosition::fromBeats(b + l)).inSeconds();
                ms.addEvent(juce::MidiMessage::noteOn(1, p, (juce::uint8) 90), on);
                ms.addEvent(juce::MidiMessage::noteOff(1, p), off);
            }
            ms.updateMatchedPairs();
            made->addTake(ms, te::MidiList::NoteAutomationType::none);
        }
        return made.get();
    }
    static std::vector<juce::ValueTree> snapshot(te::AudioTrack& track)
    {
        std::vector<juce::ValueTree> result;
        for (auto* item : track.getClips()) result.push_back(item->state);
        return result;
    }
    static std::vector<te::MidiClip*> partsOf(te::AudioTrack& track)
    {
        std::vector<te::MidiClip*> result;
        for (auto* item : track.getClips()) if (auto* m = dynamic_cast<te::MidiClip*>(item)) result.push_back(m);
        return result;
    }
    // Playing pitches with their project beats, sorted.
    static std::vector<std::pair<int, double>> playing(te::MidiClip& part)
    {
        std::vector<std::pair<int, double>> result;
        const double origin = part.getContentStartBeat().inBeats();
        for (auto* n : part.getSequence().getNotes()) result.emplace_back(n->getNoteNumber(), origin + n->getStartBeat().inBeats());
        std::sort(result.begin(), result.end(), [](auto& a, auto& b) { return a.second < b.second; });
        return result;
    }
    static std::vector<int> pitches(te::MidiClip& part)
    {
        std::vector<int> result;
        for (auto [p, b] : playing(part)) result.push_back(p);
        return result;
    }
    static te::AudioTrack& emptyTrack(ProjectSession& s)
    {
        auto& track = *channelTracks(*s.edit)[0];
        for (auto* item : juce::Array<te::Clip*>(track.getClips())) item->removeFromParent();
        s.setActiveTrack(track.state);
        return track;
    }
    // Take 0 of bars 1-4: C D E F on beats 0, 4, 8, 12.
    static te::MidiClip& basePart(ProjectSession& s, te::AudioTrack& track)
    {
        auto made = te::insertMIDIClip(track, "Theme", s.edit->tempoSequence.toTime(te::BeatRange { te::BeatPosition(), te::BeatPosition::fromBeats(16) }));
        for (auto [p, b] : std::vector<std::pair<int, double>> { { 60, 0 }, { 62, 4 }, { 64, 8 }, { 65, 12 } })
            made->getSequence().addNote(p, te::BeatPosition::fromBeats(b), te::BeatDuration::fromBeats(2), 80, 0, nullptr);
        return *made;
    }

    static void modes(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("TakesModes"));
        const auto track = channelTracks(*s.edit)[0]->state;
        require(s.recordMode() == takes::Mode::merge && !s.trackRecordMode(track), "D66 defaults: global Merge, track Global");
        require(s.setRecordMode(takes::Mode::replace).wasOk() && s.effectiveRecordMode(track) == takes::Mode::replace, "D66 a Global track follows the global mode");
        require(s.setTrackRecordMode(track, takes::Mode::newTake).wasOk() && s.effectiveRecordMode(track) == takes::Mode::newTake, "D66 the track mode wins");
        require(s.undo() && s.effectiveRecordMode(track) == takes::Mode::replace && s.redo() && s.effectiveRecordMode(track) == takes::Mode::newTake,
                "D66 mode changes are undoable");
        const auto file = directory.getChildFile("modes.composer");
        require(s.save(file).wasOk(), "D66 save modes");
        ProjectSession reopened(directory.getChildFile("TakesModes2"));
        require(reopened.open(file).wasOk(), "D66 reopen modes");
        const auto again = channelTracks(*reopened.edit)[0]->state;
        require(reopened.recordMode() == takes::Mode::replace && reopened.trackRecordMode(again) == takes::Mode::newTake, "D66 modes persist");
        require(reopened.setTrackRecordMode(again, std::nullopt).wasOk() && reopened.effectiveRecordMode(again) == takes::Mode::replace,
                "D66 back to Global follows the global mode");
    }

    static void newTake(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("TakesNew"));
        auto& track = emptyTrack(s);
        auto& part = basePart(s, track);
        auto& history = s.edit->getUndoManager();
        // New take over beats 4-12 (a recording of E5 G5 there, as Tracktion leaves it in its own part).
        history.beginNewTransaction("Record MIDI");
        auto before = snapshot(track);
        recorded(s, track, 4, 12, { { { 76, 4.5, 1 }, { 79, 8.5, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        require(partsOf(track).size() == 1 && takes::count(part.state) == 2, "D66 New take adds take 2 to the part under it");
        require(pitches(part) == std::vector<int> { 60, 76, 79, 65 }, "D66 the new take plays over its recorded range");
        require(s.partTakeCount(part.state) == 2 && s.trackTakeCount(track.state) == 2, "D66 take counts");
        const auto lane0 = s.takeNotes(part.state, 0);
        require(lane0.size() == 4 && std::count_if(lane0.begin(), lane0.end(), [](auto& n) { return n.playing; }) == 2, "D66 take 1 keeps its parked notes");
        require(s.takeRanges(part.state, 1).size() == 1 && near(s.takeRanges(part.state, 1)[0].first, 4) && near(s.takeRanges(part.state, 1)[0].second, 12),
                "D66 take 2 plays 4-12");
        require(s.undo() && takes::count(part.state) == 0 && pitches(part) == std::vector<int> { 60, 62, 64, 65 } && partsOf(track).size() == 1,
                "D66 undo removes the take in one step");
        require(s.redo() && takes::count(part.state) == 2 && pitches(part) == std::vector<int> { 60, 76, 79, 65 }, "D66 redo restores it");

        // Comp by selection: take 1 back on beats 8-12. The boundary note follows its attack.
        require(s.compTake(track.state, 0, 8, 12).wasOk() && pitches(part) == std::vector<int> { 60, 76, 64, 65 }, "D66 comp a range");
        // Edit through the comp: E (take 1, beat 8) moves to beat 9: still take 1 and kept after re-comping.
        s.selectPart(part.state);
        for (const auto& n : s.notes(part.state))
            if (n.value.pitch == 64) { auto v = n.value; v.start = 9; require(s.editNotes({ { n.identity, v } }).wasOk(), "D66 edit a comp note"); }
        require(s.useWholeTake({ part.state }, 1).wasOk() && pitches(part) == std::vector<int> { 76, 79 }, "D66 use whole take 2");
        require(s.useWholeTake({ part.state }, 0).wasOk() && playing(part)[2] == std::pair<int, double> { 64, 9.0 }, "D66 the edit stayed in take 1");
        // A drawn note goes to the take playing at its attack.
        require(s.compTake(track.state, 1, 4, 8).wasOk(), "D66 comp take 2 on 4-8");
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 6, 1, 72, 80 } }, added).wasOk(), "D66 draw a note in take 2's section");
        require(s.useWholeTake({ part.state }, 0).wasOk() && pitches(part) == std::vector<int> { 60, 62, 64, 65 }, "D66 the drawn note is not take 1's");
        require(s.useWholeTake({ part.state }, 1).wasOk() && pitches(part) == std::vector<int> { 76, 72, 79 }, "D66 the drawn note is take 2's");

        // Split keeps takes per piece, and their positions.
        require(s.useWholeTake({ part.state }, 0).wasOk() && s.splitParts({ part.state }, { 8 }, false).wasOk(), "D66 split a part with takes");
        auto pieces = partsOf(track);
        require(pieces.size() == 2 && takes::count(pieces[0]->state) == 2 && takes::count(pieces[1]->state) == 2, "D66 both pieces keep the takes");
        require(s.useWholeTake({ pieces[1]->state }, 1).wasOk() && pitches(*pieces[1]) == std::vector<int> { 79 }
                && near(playing(*pieces[1])[0].second, 8.5), "D66 the right piece's take 2 keeps its position");
        require(s.undo() && s.undo() && partsOf(track).size() == 1, "D66 undo the split");

        // Delete and flatten.
        auto* whole = partsOf(track).front();
        require(s.deleteTake({ whole->state }, 0).wasOk() && takes::count(whole->state) == 0 && pitches(*whole) == std::vector<int> { 76, 72, 79 },
                "D66 deleting take 1 of two leaves a normal part with take 2");
        require(s.undo() && takes::count(whole->state) == 2, "D66 undo delete take");
        require(s.compTake(track.state, 1, 4, 8).wasOk() && s.flattenComp({ whole->state }).wasOk() && takes::count(whole->state) == 0
                && pitches(*whole) == std::vector<int> { 60, 76, 72, 64, 65 }, "D66 flatten keeps what plays");
        require(s.undo() && takes::count(whole->state) == 2, "D66 undo flatten");
        // D99: a take added without recording is empty, plays over the whole part and opens the lanes.
        const auto playedBefore = pitches(*whole);
        require(s.newTake({ whole->state }).wasOk() && takes::count(whole->state) == 3 && pitches(*whole).empty()
                && s.takeLanesShown(track.state) && s.takeNotes(whole->state, 2).empty(), "D99 new take is empty and plays");
        require(s.undo() && takes::count(whole->state) == 2 && pitches(*whole) == playedBefore, "D99 undo new take");

        // Take to new track: take 2 as a normal part on a track below.
        const int tracksBefore = channelTracks(*s.edit).size();
        require(s.takeToNewTrack({ whole->state }, 1).wasOk() && channelTracks(*s.edit).size() == tracksBefore + 1, "D66 take to new track");
        auto* copyTrack = channelTracks(*s.edit)[1];
        require(partsOf(*copyTrack).size() == 1 && pitches(*partsOf(*copyTrack).front()) == std::vector<int> { 76, 72, 79 }
                && takes::count(partsOf(*copyTrack).front()->state) == 0, "D66 the new track holds take 2 below its owner");

        // Save/reopen keeps takes, comp and lane visibility.
        s.setTakeLanesShown(track.state, true);
        const auto file = directory.getChildFile("takes.composer");
        require(s.save(file).wasOk(), "D66 save takes");
        ProjectSession reopened(directory.getChildFile("TakesNew2"));
        require(reopened.open(file).wasOk(), "D66 reopen takes");
        auto& again = *channelTracks(*reopened.edit)[0];
        auto* restored = partsOf(again).front();
        require(takes::count(restored->state) == 2 && reopened.takeLanesShown(again.state) && pitches(*restored) == std::vector<int> { 60, 76, 72, 64, 65 },
                "D66 takes, comp and lanes persist");
        require(reopened.useWholeTake({ restored->state }, 1).wasOk() && pitches(*restored) == std::vector<int> { 76, 72, 79 }, "D66 parked notes persist");
    }

    static void placement(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("TakesPlace"));
        auto& track = emptyTrack(s);
        auto& history = s.edit->getUndoManager();
        // On empty space, loop passes: one part, one take per pass, the last playing.
        history.beginNewTransaction("Record MIDI");
        auto before = snapshot(track);
        recorded(s, track, 16, 24, { { { 60, 16, 1 } }, { { 62, 17, 1 } }, { { 64, 18, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        auto parts = partsOf(track);
        require(parts.size() == 1 && takes::count(parts[0]->state) == 3 && pitches(*parts[0]) == std::vector<int> { 64 }, "D66 loop New take: one take per pass");
        // A single pass on empty space is a normal part.
        history.beginNewTransaction("Record MIDI");
        before = snapshot(track);
        recorded(s, track, 40, 44, { { { 67, 40, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        require(partsOf(track).size() == 2 && takes::count(partsOf(track)[1]->state) == 0, "D66 New take on empty space makes a normal part");
        // Across two parts: they join into one.
        history.beginNewTransaction("Record MIDI");
        before = snapshot(track);
        recorded(s, track, 20, 42, { { { 71, 30, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        parts = partsOf(track);
        require(parts.size() == 1 && takes::count(parts[0]->state) == 4, "D66 New take across two parts joins them, keeping takes by index");
        require(pitches(*parts[0]) == std::vector<int> { 64, 71 }, "D66 the joined part plays the new take over the range");
        require(s.useWholeTake({ parts[0]->state }, 0).wasOk() && pitches(*parts[0]) == std::vector<int> { 60, 67 }, "D66 take 1 holds both parts' first takes");
        require(s.undo() && s.undo() && partsOf(track).size() == 2, "D66 undo the joining take in one step");

        // Replace: old notes leave only inside the range; with punch only inside the punch range.
        auto& replaceTrack = emptyTrack(s);
        auto& part = basePart(s, replaceTrack);
        history.beginNewTransaction("Record MIDI");
        before = snapshot(replaceTrack);
        recorded(s, replaceTrack, 4, 12, { { { 77, 5, 1 } } });
        s.applyRecordMode(replaceTrack, takes::Mode::replace, before, std::nullopt);
        require(partsOf(replaceTrack).size() == 1 && pitches(part) == std::vector<int> { 60, 77, 65 }, "D66 Replace removes old notes in the recorded range");
        require(s.undo() && pitches(part) == std::vector<int> { 60, 62, 64, 65 }, "D66 undo Replace");
        history.beginNewTransaction("Record MIDI");
        before = snapshot(replaceTrack);
        recorded(s, replaceTrack, 0, 16, { { { 70, 1, 1 }, { 77, 5, 1 } } });
        s.applyRecordMode(replaceTrack, takes::Mode::replace, before, locator::Range { 4, 8 });
        require(pitches(part) == std::vector<int> { 60, 77, 64, 65 }, "D66 Replace with punch keeps outside the punch range");
        // A pass that captured nothing in the range removes nothing.
        history.beginNewTransaction("Record MIDI");
        before = snapshot(replaceTrack);
        recorded(s, replaceTrack, 0, 16, { { { 70, 13, 1 } } });
        s.applyRecordMode(replaceTrack, takes::Mode::replace, before, locator::Range { 4, 8 });
        require(pitches(part) == std::vector<int> { 60, 77, 64, 65 } && partsOf(replaceTrack).size() == 1, "D66 an empty Replace removes nothing");
        // Loop Replace keeps only the last pass.
        history.beginNewTransaction("Record MIDI");
        before = snapshot(replaceTrack);
        recorded(s, replaceTrack, 0, 16, { { { 50, 1, 1 } }, { { 52, 2, 1 } } });
        s.applyRecordMode(replaceTrack, takes::Mode::replace, before, std::nullopt);
        require(pitches(part) == std::vector<int> { 52 }, "D66 loop Replace keeps the last pass");
    }

    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods, 1, 0, 0, 0, 0,
                                &target, &target, time, point, time, 1, false);
    }
    static void render(juce::Component& component, const juce::String& name)
    {
        const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_D66_RENDERS", {});
        if (folder.isEmpty()) return;
        auto file = juce::File(folder).getChildFile(name + ".png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds(), true, 1.0f), stream);
    }
    // The arrangement: the T chip, the lanes, a header click (whole take) and a Select drag (comp a range).
    static void lanes(const juce::File& directory)
    {
        // The app's typeface: the kit look and feel is the default there.
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        juce::Typeface::clearTypefaceCache();
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        ProjectSession s(directory.getChildFile("TakesUI"));
        auto& track = emptyTrack(s);
        auto& part = basePart(s, track);
        s.edit->getUndoManager().beginNewTransaction("Record MIDI");
        auto before = snapshot(track);
        recorded(s, track, 4, 12, { { { 76, 4.5, 1 }, { 79, 8.5, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        require(s.setTrackHeight(track.state, 76).wasOk() && s.setTrackRecordMode(track.state, takes::Mode::newTake).wasOk(), "D66 UI setup");
        Arrangement arrangement(s);
        arrangement.setSize(1000, 600);
        arrangement.setTrackColumnWidth(380); // UI10.5: T n has its column from 360 px
        arrangement.onChanged = [&] { arrangement.refresh(); };
        arrangement.refresh();
        auto& timeline = arrangement.timelineView();
        auto* chip = arrangement.takesChip(track.state);
        require(chip && chip->isVisible() && chip->getButtonText() == "T 2" && !chip->getToggleState(),
                "D66 UI: the header shows T 2, unlit while the lanes are closed");
        require(arrangement.takeLaneRows().empty(), "D66 UI: lanes start closed");
        require(s.setTrackHeight(track.state, trackHeight::normal).wasOk(), "D66 UI: default height");
        arrangement.refresh();
        require(chip->isVisible() && chip->getRight() <= arrangement.automationChip(track.state)->getX() + 64,
                "D66 UI: the T chip shows at the default track height too");
        render(arrangement, "arrangement-compact-header");
        require(s.setTrackHeight(track.state, 76).wasOk(), "D66 UI: two-line height");
        arrangement.refresh();
        s.setActiveTrack(track.state);
        arrangement.performCommand(command::takeLanes);
        auto rows = arrangement.takeLaneRows();
        require(rows.size() == 2 && chip->getToggleState() && arrangement.takeLaneHeader(track.state, 1) != nullptr, "D66 UI: Show take lanes opens one lane per take");
        require(arrangement.rowHeight(rows[0]) == 44, "D66 UI: a lane is 40 px plus its gutter");
        render(arrangement, "arrangement-takes");
        // The header of Take 2 plays the whole take.
        arrangement.takeLaneHeaderAction(track.state, 1, false);
        require(pitches(part) == std::vector<int> { 76, 79 }, "D66 UI: the lane header plays the whole take");
        // A Select drag on Take 1 over beats 8-12 comps that range back.
        arrangement.setTool(Arrangement::Tool::select);
        rows = arrangement.takeLaneRows();
        const auto at = [&](double beat) { return arrangement.takeLanePoint(rows[0], beat); };
        timeline.mouseDown(event(timeline, at(8.0) + juce::Point<float>(1.0f, 0.0f)));
        for (int i = 1; i <= 4; ++i) timeline.mouseDrag(event(timeline, at(8.0 + i) - juce::Point<float>(1.0f, 0.0f)));
        render(arrangement, "arrangement-comp-drag");
        timeline.mouseUp(event(timeline, at(12.0) - juce::Point<float>(1.0f, 0.0f)));
        require(pitches(part) == std::vector<int> { 76, 64 }, "D66 UI: a Select drag on a lane comps its range, snapped");
        require(arrangement.focusedTakeLane() && arrangement.focusedTakeLane()->second == 0, "D66 UI: the dragged lane is the take commands' target");
        require(s.undo() && pitches(part) == std::vector<int> { 76, 79 }, "D66 UI: the drag is one undo step");
        arrangement.refresh();
        render(arrangement, "arrangement-takes-whole");

        // D66 addition: renaming with Tab along the names, the lane seam, the height commands and a double-click
        // that opens the take in the editor.
        require(s.addTrack().wasOk(), "D66 UI: a second track to Tab into");
        arrangement.refresh();
        arrangement.takeLaneHeaderAction(track.state, 1, true);
        auto* field = arrangement.nameField();
        require(field && field->getText() == "Take 2", "D66 UI: double-clicking a lane's name edits it");
        field->setText("Legato pass", false);
        field->keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
        juce::ValueTree nextTrack;
        for (int i = s.trackNames().size(); --i >= 0;)
            if (const auto t = s.trackIdentity(i); t != track.state && s.role(t) != ProjectSession::TrackRole::master) nextTrack = t;
        field = arrangement.nameField();
        require(s.takeLaneName(track.state, 1) == "Legato pass" && field && field->getText() == s.trackName(nextTrack),
                "D66 UI: Tab commits the take name and edits the next track's");
        field->keyPressed(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
        field = arrangement.nameField();
        require(field && field->getText() == "Legato pass", "D66 UI: Shift-Tab goes back to the take lane");
        field->keyPressed(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
        field->keyPressed(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
        field = arrangement.nameField();
        require(field && field->getText() == s.trackName(track.state), "D66 UI: Shift-Tab passes Take 1 back to the track name");
        field->keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
        field = arrangement.nameField();
        require(field && field->getText() == "Take 1", "D66 UI: Tab from the track name enters its first take lane");
        field->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        require(arrangement.nameField() == nullptr, "D66 UI: Escape closes the name field");
        arrangement.refresh();
        rows = arrangement.takeLaneRows();
        const auto seam = arrangement.takeLaneSeam(rows[0], 2.0);
        timeline.mouseDown(event(timeline, seam));
        timeline.mouseDrag(event(timeline, seam + juce::Point<float>(0.0f, 36.0f)));
        timeline.mouseUp(event(timeline, seam + juce::Point<float>(0.0f, 36.0f)));
        rows = arrangement.takeLaneRows();
        require(s.takeLaneHeight(track.state, 0) == 76 && arrangement.rowHeight(rows[0]) == 80 && s.takeLaneHeight(track.state, 1) == 40,
                "D66 UI: dragging a lane's seam resizes only that lane");
        arrangement.performCommand(command::trackJumbo);
        require(s.takeLaneHeight(track.state, 0) == trackHeight::presets[4] && s.trackHeight(track.state) == 76,
                "D66 UI: the height commands act on the lane pressed last");
        render(arrangement, "arrangement-take-lane-heights");
        require(s.undo() && s.takeLaneHeight(track.state, 0) == 76 && s.undo() && s.takeLaneHeight(track.state, 0) == 40, "D66 UI: each resize is one undo step");
        arrangement.refresh();
        rows = arrangement.takeLaneRows();
        require(s.compTake(track.state, 0, 8, 16).wasOk(), "D66 UI: take 1 plays from beat 8");
        arrangement.refresh();
        rows = arrangement.takeLaneRows();
        // The cut at beat 8, dragged on Take 1's lane: to beat 10, then past the part's end (stops one grid step short).
        timeline.mouseMove(event(timeline, arrangement.takeLanePoint(rows[0], 8.0)));
        require(timeline.getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor, "D66 UI: hovering a comp cut shows the horizontal resize cursor");
        timeline.mouseDown(event(timeline, arrangement.takeLanePoint(rows[0], 8.0)));
        timeline.mouseDrag(event(timeline, arrangement.takeLanePoint(rows[0], 10.0)));
        render(arrangement, "arrangement-comp-cut-drag");
        timeline.mouseUp(event(timeline, arrangement.takeLanePoint(rows[0], 10.0)));
        require(s.compBoundaries(part.state).size() == 1 && near(s.compBoundaries(part.state)[0], 10.0), "D66 UI: dragging a comp cut moves it, snapped");
        timeline.mouseDown(event(timeline, arrangement.takeLanePoint(rows[1], 10.0)));
        timeline.mouseDrag(event(timeline, arrangement.takeLanePoint(rows[1], 30.0)));
        timeline.mouseUp(event(timeline, arrangement.takeLanePoint(rows[1], 30.0)));
        const auto clamped = s.compBoundaries(part.state);
        require(clamped.size() == 1 && clamped[0] < 16.0 && clamped[0] >= 15.0, "D66 UI: the other take's lane drags it too, stopping before the part's end");
        require(s.undo() && s.undo() && near(s.compBoundaries(part.state)[0], 8.0), "D66 UI: each cut drag is one undo step");
        arrangement.refresh();
        timeline.mouseDoubleClick(event(timeline, arrangement.takeLanePoint(rows[0], 6.0)));
        require(s.editedTake() == 0 && s.selectedPart() == part.state, "D66 UI: double-clicking a part on a lane opens that take in the editor");
        auto zoom = s.viewZoom();
        zoom.rollPixelsPerQuarter = 48;
        s.setViewZoom(zoom);
        PianoRoll roll(s);
        roll.setSize(1100, 600);
        roll.refresh();
        require(roll.isPartColumnShown(), "D66 UI: the parts column names the take being edited");
        render(roll, "roll-take");
        s.selectPart(part.state);
        require(!s.editedTake(), "D66 UI: selecting the part returns the editor to the comp");
    }

    // D66 addition: lane names and heights, and editing a take in the editor without changing the comp.
    static void editing(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("TakesEdit"));
        auto& track = emptyTrack(s);
        auto& part = basePart(s, track);
        auto& history = s.edit->getUndoManager();
        history.beginNewTransaction("Record MIDI");
        auto before = snapshot(track);
        recorded(s, track, 4, 12, { { { 76, 4.5, 1 }, { 79, 8.5, 1 } } });
        s.applyRecordMode(track, takes::Mode::newTake, before, std::nullopt);
        require(pitches(part) == std::vector<int> { 60, 76, 79, 65 }, "D66 edit setup: take 2 plays 4-12");
        const auto cuts = s.compBoundaries(part.state);
        require(cuts.size() == 2 && near(cuts[0], 4) && near(cuts[1], 12), "D66 the comp's cuts inside the part");
        require(s.moveCompBoundary(part.state, 12, 8).wasOk() && pitches(part) == std::vector<int> { 60, 76, 64, 65 }
                    && history.getUndoDescription() == "Move comp cut", "D66 moving a cut narrows one take and widens the other");
        require(s.moveCompBoundary(part.state, 4, 9).failed() && s.moveCompBoundary(part.state, 4, 0).failed(),
                "D66 a cut stays between its neighbours and inside the part");
        require(s.undo() && pitches(part) == std::vector<int> { 60, 76, 79, 65 }, "D66 moving a cut is one undo step");

        require(s.takeLaneName(track.state, 1) == "Take 2", "D66 a lane is named Take n by default");
        require(s.renameTakeLane(track.state, 1, "  Legato pass ").wasOk() && s.takeLaneName(track.state, 1) == "Legato pass", "D66 rename a take lane");
        require(s.undo() && s.takeLaneName(track.state, 1) == "Take 2" && s.redo() && s.takeLaneName(track.state, 1) == "Legato pass",
                "D66 renaming is one undo step");
        require(s.renameTakeLane(track.state, 1, " ").wasOk() && s.takeLaneName(track.state, 1) == "Take 2" && s.undo(), "D66 a blank name restores the default");
        require(s.renameTakeLane(track.state, 4, "Ghost").failed(), "D66 no name for a lane the track does not have");
        require(s.takeLaneHeight(track.state, 0) == ProjectSession::takeLaneDefaultHeight, "D66 a lane is 40 px by default");
        require(s.setTakeLaneHeight(track.state, 0, 76).wasOk() && s.takeLaneHeight(track.state, 0) == 76 && s.takeLaneHeight(track.state, 1) == 40,
                "D66 each lane has its own height");
        require(s.setTakeLaneHeight(track.state, 0, 10).failed(), "D66 lane heights stay in the track range");
        const auto file = directory.getChildFile("lanes.composer");
        require(s.save(file).wasOk(), "D66 save lane names and heights");
        {
            ProjectSession reopened(directory.getChildFile("TakesEdit2"));
            require(reopened.open(file).wasOk(), "D66 reopen lane names and heights");
            const auto again = channelTracks(*reopened.edit)[0]->state;
            require(reopened.takeLaneName(again, 1) == "Legato pass" && reopened.takeLaneHeight(again, 0) == 76, "D66 lane names and heights persist");
        }

        // Take 1 in the editor: all four of its notes, the two under take 2's section silent.
        require(s.editTake(part.state, 0).wasOk() && s.editedTake() == 0 && s.selectedPart() == part.state, "D66 open take 1 in the editor");
        const auto sections = takes::comp(part.state);
        const auto noteOf = [&](int pitch)
        {
            for (const auto& n : s.notes()) if (n.value.pitch == pitch) return n;
            return NoteEdit {};
        };
        const auto shown = s.notes();
        require(shown.size() == 4 && std::count_if(shown.begin(), shown.end(), [&](const auto& n) { return !s.notePlays(n.identity); }) == 2,
                "D66 the editor lists every note of the take, two of them outside the comp");
        // A silent note moved into the take's section starts playing; the comp stays.
        auto moved = noteOf(62);
        moved.value.start = 13;
        require(s.editNotes({ moved }).wasOk() && takes::comp(part.state) == sections && pitches(part) == std::vector<int> { 60, 76, 79, 65, 62 }
                    && s.notePlays(moved.identity), "D66 moving a take note into its section makes it play, the comp unchanged");
        // A playing note moved under take 2's section stays in take 1, silent.
        auto silenced = noteOf(65);
        silenced.value.start = 5;
        require(s.editNotes({ silenced }).wasOk() && pitches(part) == std::vector<int> { 60, 76, 79, 62 } && !s.notePlays(silenced.identity)
                    && takes::comp(part.state) == sections, "D66 moving a take note out of its section silences it, still in the take");
        require(history.getUndoDescription() == "Edit notes", "D66 a take edit keeps its usual step name");
        require(s.undo() && pitches(part) == std::vector<int> { 60, 76, 79, 65, 62 } && s.editedTake() == 0, "D66 one undo step restores it");
        // A no-op edit leaves no undo step.
        const auto description = history.getUndoDescription();
        const int actions = history.getNumActionsInCurrentTransaction();
        require(s.editNotes({ noteOf(60) }).wasOk() && history.getUndoDescription() == description && history.getNumActionsInCurrentTransaction() == actions
                    && takes::comp(part.state) == sections, "D66 an unchanged take edit leaves no trace");
        // Drawing under take 2's section adds a silent note to take 1; deleting it removes it.
        std::vector<juce::ValueTree> added;
        require(s.addNotes({ { 6, 1, 72, 80 } }, added).wasOk() && added.size() == 1 && !s.notePlays(added[0])
                    && pitches(part) == std::vector<int> { 60, 76, 79, 65, 62 }, "D66 a note drawn in the take outside its sections is silent");
        const auto takeOne = s.takeNotes(part.state, 0);
        require(std::any_of(takeOne.begin(), takeOne.end(), [](const auto& n) { return n.pitch == 72; })
                    && s.takeNotes(part.state, 1).size() == 2, "D66 the drawn note belongs to take 1 only");
        require(s.deleteNotes({ added[0] }).wasOk() && s.notes().size() == 4, "D66 delete a silent take note");
        // Controller points go into the take too.
        require(s.setControllerPoints(part.state, 1, { { 2.0, 64, 0 }, { 6.0, 100, 0 } }, "Draw CC").wasOk()
                    && s.controllerPoints(part.state, 1).size() == 2 && takes::comp(part.state) == sections, "D66 controller points of the take");
        int takeTwoControls = 0;
        for (const auto& e : takes::eventsOf(part, 1)) takeTwoControls += e.tree.hasType(te::IDs::CONTROL) ? 1 : 0;
        require(takeTwoControls == 0, "D66 the take's controller points do not reach take 2");
        // Growing the part leftward keeps the comp where it was in the project.
        require(s.movePart(part.state, 0, 8).wasOk() && s.editTake(part.state, 0).wasOk(), "D66 move the part, edit take 1 again");
        const auto ranges = s.takeRanges(part.state, 1);
        require(s.addNotes({ { -2, 1, 48, 80 } }, added).wasOk() && near(s.selectedPartStartInBeats(), 6), "D66 a note before the part grows it");
        const auto after = s.takeRanges(part.state, 1);
        require(after.size() == ranges.size() && near(after[0].first, ranges[0].first) && near(after[0].second, ranges[0].second) && s.notePlays(added[0]),
                "D66 growth keeps take 2's section in place and the new note plays in take 1");
        s.selectPart(part.state);
        require(!s.editedTake() && s.notes().size() == pitches(part).size(), "D66 selecting the part returns the editor to the comp");

        // Deleting a take from its lane moves the later names up.
        auto& loopTrack = emptyTrack(s);
        history.beginNewTransaction("Record MIDI");
        before = snapshot(loopTrack);
        recorded(s, loopTrack, 16, 24, { { { 60, 16, 1 } }, { { 62, 17, 1 } }, { { 64, 18, 1 } } });
        s.applyRecordMode(loopTrack, takes::Mode::newTake, before, std::nullopt);
        require(s.renameTakeLane(loopTrack.state, 1, "Second").wasOk() && s.renameTakeLane(loopTrack.state, 2, "Third").wasOk()
                    && s.setTakeLaneHeight(loopTrack.state, 2, 60).wasOk(), "D66 name lanes 2 and 3");
        require(s.deleteTake(s.partsWithTake(loopTrack.state, 1), 1).wasOk() && s.takeLaneName(loopTrack.state, 1) == "Third"
                    && s.takeLaneHeight(loopTrack.state, 1) == 60, "D66 deleting a lane's take moves the later lane names up");
        require(s.undo() && s.takeLaneName(loopTrack.state, 1) == "Second", "D66 undo restores the names");
        require(s.flattenComp(s.partsWithTake(loopTrack.state, 1)).wasOk() && s.takeLaneName(loopTrack.state, 1) == "Take 2",
                "D66 a track left without takes drops its lane names");
    }

    // D79: gluing overlapping parts whose comps play different takes there: what sounded in each still sounds.
    static void glueOverlap(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("TakesGlue"));
        auto& track = emptyTrack(s);
        auto& under = basePart(s, track);
        auto& over = basePart(s, track);
        for (auto* n : juce::Array<te::MidiNote*>(over.getSequence().getNotes())) over.getSequence().removeNote(*n, nullptr);
        juce::ValueTree note(te::IDs::NOTE, { { te::IDs::p, 72 }, { te::IDs::b, 5.0 }, { te::IDs::l, 1.0 }, { te::IDs::v, 90 }, { te::IDs::c, 0 } });
        takes::addTake(over, { note }, 4, 12, nullptr);
        require(pitches(over) == std::vector<int> { 72 } && takes::count(over.state) == 2, "D79 an overlapping part playing its take 2");
        const auto overState = over.state; // the glue removes the clip, and its undo makes a new one from this state
        require(s.glueParts({ under.state, overState }).wasOk() && partsOf(track).size() == 1, "D79 glue the overlapping parts");
        require(pitches(under) == std::vector<int> { 60, 62, 72, 64, 65 } && takes::count(under.state) == 2, "D79 the notes of both parts play");
        require(s.useWholeTake({ under.state }, 0).wasOk() && pitches(under) == std::vector<int> { 60, 62, 64, 65 }, "D79 take 1 keeps its notes");
        require(s.undo() && s.undo() && partsOf(track).size() == 2, "D79 undo restores both parts");
        for (auto* part : partsOf(track))
            require(pitches(*part) == (part->state == overState ? std::vector<int> { 72 } : std::vector<int> { 60, 62, 64, 65 }), "D79 undo restores their notes");
    }

    static void run(const juce::File& directory)
    {
        comp();
        modes(directory);
        newTake(directory);
        glueOverlap(directory);
        placement(directory);
        editing(directory);
        lanes(directory);
    }
};
}
