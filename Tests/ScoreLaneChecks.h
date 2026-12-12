#pragma once
// D86: the score lane's model and gestures.
namespace composer
{
struct ScoreLaneChecks
{
    static void run(const juce::File& directory, const juce::File& images)
    {
        MainComponent main(directory.getChildFile("D86"));
        main.setSize(1440, 900);
        auto& s = main.session;
        auto& roll = main.roll;
        const auto track = s.selectedPart().getParent();
        std::vector<juce::ValueTree> added;
        // A played line: starts and releases off the grid.
        require(s.addNotes({ { 0.04, 0.93, 74, 80 }, { 1.03, 0.46, 76, 80 }, { 1.52, 0.44, 77, 80 }, { 2.05, 1.9, 81, 80 },
                             { 0.02, 1.9, 50, 70 }, { 2.01, 1.95, 45, 70 } }, added).wasOk(), "D86: notes");
        main.showView(MainComponent::CentreView::editor);
        roll.setSize(1440, 780);
        roll.refresh();
        require(!roll.scoreShown() && roll.canUseScore(), "D86: hidden until shown");
        const auto before = values(s);
        const auto undo = s.undoDescription();
        roll.toggleScore();
        roll.setSize(1440, 780); // the window relays out its lower panel
        auto* lane = roll.scoreLaneComponent();
        require(roll.scoreShown() && lane->isVisible() && roll.noteAreaHeight() >= 80, "D86: the lane joins the stack");
        require(s.scoreTracks().size() == 1 && s.scoreTracks().front().notes.size() == added.size(), "D86: one staff per open track");

        roll.changeScoreDetail(-0.5);
        roll.toggleScoreTransposed();
        auto settings = s.scoreSettings(track);
        require(std::abs(settings.display.faithful) < 1.0e-9, "D86: cleaner is kept per track");
        settings.transposition = 2;
        require(s.setScoreSettings(track, settings).wasOk(), "D86: transposition");
        require(s.scoreTracks().front().input.notes.front().pitch != s.notes().front().value.pitch, "D86: transposed writes the part");
        roll.toggleScoreTransposed();
        require(values(s) == before && s.undoDescription() == undo && s.isModified(),
                "D86: display settings change neither the MIDI nor the history");

        // Written notes sit under their source notes, and a click selects the source.
        roll.refresh();
        roll.setSize(1440, 780);
        (void) lane->createComponentSnapshot(lane->getLocalBounds());
        const auto heads = roll.scoreHeads();
        require(heads.size() >= added.size(), "D86: every note has a head");
        const auto originX = [&] { return roll.keyWidth - s.editorOriginInBeats() * roll.pixelsPerQuarter; }; // unscrolled
        for (const auto& [area, note] : heads)
        {
            require(std::find(added.begin(), added.end(), note) != added.end(), "D86: a head names its source");
            if (note == added.front()) // written on the first beat, drawn under it
                require(std::abs(area.getX() - originX()) < 12.0, "D86: written notes sit on the roll's time axis");
        }
        const auto [area, target] = heads.front();
        lane->mouseDown(LocatorChecks::event(*lane, area.getCentre()));
        require(roll.selectedNotes().size() == 1 && roll.selectedNotes().front().identity == target, "D86: a click selects the note");
        lane->mouseDown(LocatorChecks::event(*lane, { (float) (originX() + 6.0 * roll.pixelsPerQuarter), (float) lane->getHeight() - 4.0f }));
        require(std::abs(s.positionInBeats() - 6.0) < 0.05, "D86: a click in a bar moves the playhead");
        if (images.isDirectory())
        {
            juce::FileOutputStream stream(images.getChildFile("score-lane.png"));
            stream.setPosition(0);
            stream.truncate();
            juce::PNGImageFormat().writeImageToStream(roll.createComponentSnapshot(roll.getLocalBounds(), true, 2.0f), stream);
        }

        roll.setSelectedNotes({});
        settings = s.scoreSettings(track);
        settings.display.faithful = 0.5;
        require(s.setScoreSettings(track, settings).wasOk(), "D86: default detail");
        require(s.applyWrittenTiming({}).wasOk(), "D86: apply");
        for (const auto& note : s.notes())
            require(std::abs(note.value.start * 4 - std::round(note.value.start * 4)) < 1.0e-6, "D86: applied starts are the written ones");
        require(s.undo() && values(s) == before, "D86: apply is one undo step");

        // Notation dynamics: the editor's tools, one undo step each, never the MIDI.
        main.showView(MainComponent::CentreView::editor);
        roll.refresh();
        roll.setSize(1440, 780);
        const auto part = s.selectedPart();
        require(!roll.dynamicsShown(), "D86: the dynamics lane is its own, hidden until shown");
        roll.toggleScore();
        roll.toggleDynamicsLane();
        roll.setSize(1440, 780);
        auto* marksLane = roll.dynamicsLaneComponent();
        require(marksLane->isVisible() && !roll.scoreShown(), "D86: dynamics are written without the score");
        const auto strip = [&](double beat) { return juce::Point<float>((float) (originX() + beat * roll.pixelsPerQuarter), 20.0f); };
        roll.setTool(PianoRoll::Tool::draw);
        marksLane->mouseDown(LocatorChecks::event(*marksLane, strip(4.0)));
        marksLane->mouseDrag(drag(*marksLane, strip(4.0), strip(6.0)));
        marksLane->mouseUp(drag(*marksLane, strip(4.0), strip(6.0)));
        require(s.scoreDynamics(part) == std::vector<dynamics::Mark> { { 4.0, 2.0, 0 } }, "D86: a Draw drag writes a crescendo");
        require(roll.hasScoreDynamic(true), "D86: the new hairpin is the one commands act on");
        roll.reverseScoreHairpin();
        require(s.scoreDynamics(part).front().value == 1 && values(s) == before, "D86: reversed, the MIDI untouched");
        require(s.undo() && s.undo() && s.scoreDynamics(part).empty(), "D86: each change is one undo step");
        require(s.setScoreDynamics(part, { { 0.0, 0.0, 3 }, { 1.0, 2.0, 0 } }, "Add dynamics").wasOk(), "D86: marks");
        roll.setTool(PianoRoll::Tool::erase);
        marksLane->mouseDown(LocatorChecks::event(*marksLane, strip(0.2)));
        marksLane->mouseUp(LocatorChecks::event(*marksLane, strip(0.2)));
        require(s.scoreDynamics(part).size() == 1 && s.undo(), "D86: Erase deletes");
        roll.setTool(PianoRoll::Tool::select);
        roll.refresh();
        roll.setSize(1440, 780);
        if (images.isDirectory())
        {
            juce::FileOutputStream stream(images.getChildFile("score-dynamics.png"));
            stream.setPosition(0);
            stream.truncate();
            juce::PNGImageFormat().writeImageToStream(marksLane->createComponentSnapshot(marksLane->getLocalBounds(), true, 2.0f), stream);
        }

        roll.toggleScore();
        const auto file = directory.getChildFile("D86.clefproject");
        require(s.save(file).wasOk(), "D86: save");
        ProjectSession reopened(directory.getChildFile("D86Reopen"));
        require(reopened.open(file).wasOk(), "D86: reopen");
        require(reopened.scoreDynamics(reopened.selectedPart()).size() == 2, "D86: dynamics reopen");
        require(reopened.scoreRollView().shown && reopened.scoreRollView().dynamicsShown
                    && std::abs(reopened.scoreSettings(reopened.selectedPart().getParent()).display.faithful - 0.5) < 1.0e-9
                    && reopened.scoreSettings(reopened.selectedPart().getParent()).transposition == 2,
                "D86: the view and the track settings reopen");
    }

    static juce::MouseEvent drag(juce::Component& target, juce::Point<float> down, juce::Point<float> at)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0, &target, &target,
            juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, true);
    }

    static std::vector<std::tuple<double, double, int>> values(const ProjectSession& s)
    {
        std::vector<std::tuple<double, double, int>> result;
        for (const auto& note : s.notes()) result.emplace_back(note.value.start, note.value.duration, note.value.pitch);
        std::sort(result.begin(), result.end());
        return result;
    }
};
}
