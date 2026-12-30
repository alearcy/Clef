#pragma once
#include "OrchestraUIChecks.h"
#include "TranscriptionChecks.h"
// D154 — an audio source: the notes Dettato heard live in the project and follow the part when it is moved, trimmed,
// stretched, reversed and warped; its controls show their result before it is in the project, as one undo step; the
// kept analysis is shared, and asked again when it does not cover the part. The engine is a fake whose decode obeys the
// settings; the real one is covered by the needs-weights check.

namespace composer
{
struct OrchestraAudioChecks
{
    using Engine = transcription::TranscriptionBackend;
    struct Struck { double from, to; int pitch; double strength; bool ghost = false; }; // ghost: the clean-up takes it away
    struct FakeEngine final : Engine
    {
        std::vector<Struck> played;
        std::shared_ptr<std::atomic<int>> passes, decodes;
        int slowMs = 0;
        juce::Result load(const std::atomic<bool>&) override { return juce::Result::ok(); }
        juce::Result analyse(const transcription::Audio& audio, const juce::File&, const std::atomic<bool>&, const std::function<void(float)>& progress,
                             std::shared_ptr<transcription::Analysis>& out) override
        {
            ++*passes;
            auto analysis = std::make_shared<transcriptionChecks::FakeAnalysis>();
            analysis->samples = audio.samples.size();
            out = std::move(analysis);
            progress(1.0f);
            return juce::Result::ok();
        }
        juce::Result decode(const transcription::Analysis&, const transcription::Settings& s, const std::atomic<bool>&, std::vector<transcription::Note>& notes) override
        {
            ++*decodes;
            if (slowMs > 0) juce::Thread::sleep(slowMs);
            notes.clear();
            for (const auto& n : played)
                if (n.strength >= s.onset && !(n.ghost && s.repair) && n.to - n.from >= s.shortestNote) notes.push_back({ n.from, n.to, n.pitch, s.instrument, 0 });
            return juce::Result::ok();
        }
    };
    static juce::File tone(const juce::File& file, double seconds, double softUntil = 0) // softer until then
    {
        constexpr double rate = 48000;
        juce::AudioBuffer<float> audio(1, static_cast<int>(seconds * rate));
        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, (i < softUntil * rate ? 0.06f : 0.3f) * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 220 * i / rate)));
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
        auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "A tone");
        return file;
    }
    static juce::ValueTree import(ProjectSession& s, const juce::File& file, double beat)
    {
        require(s.addAudioTrack().wasOk() && s.importAudio({ file }, s.selectedTrackIdentity(), beat).wasOk(), "Import");
        for (int i = 0; i < 10000 && !s.updateAudioImport(); ++i) juce::Thread::sleep(2);
        const auto part = s.activeArrangementPart();
        require(s.isAudioPart(part), "The audio part");
        return part;
    }
    static bool near(double a, double b) { return std::abs(a - b) < 1.0e-3; }
    static transcription::Note note(double from, double to, int pitch) { return { from, to, pitch, 44, 90 }; }

    // 8 s at 120 BPM: sixteen beats, two a second.
    static void session(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("Audio"));
        Orchestra o(s);
        require(s.newComposition().wasOk() && s.addTrack().wasOk() && s.addTrack().wasOk(), "Tracks");
        const auto midi = channelTracks(*s.edit);
        const auto violins = midi[0]->state, cellos = midi[1]->state;
        midi[0]->setName("Violins I"); midi[1]->setName("Cellos");
        for (const auto& p : s.parts()) require(s.deletePart(p.identity).wasOk(), "Empty tracks");
        const auto source = import(s, tone(directory.getChildFile("Strings.wav"), 8), 8);
        const auto notes = [&](const juce::ValueTree& track)
        {
            std::vector<std::array<double, 3>> result; // pitch, project beat, length
            for (auto* clip : s.channelOf(track)->getClips())
                for (const auto& n : s.notes(clip->state))
                    result.push_back({ static_cast<double>(n.value.pitch), n.value.start + s.edit->tempoSequence.toBeats(clip->getPosition().getStart()).inBeats(), n.value.duration });
            return result;
        };

        require(o.openRefusal(source).isEmpty() && o.open(source).failed() && !o.any(), "An audio part needs what was heard in it");
        const auto region = o.regionOf(source);
        require(region && near(region->fileFrom, 0) && near(region->fileTo, 8) && near(region->stretch, 1) && !region->reversed, "The whole file");
        Orchestra::Hearing heard;
        heard.settings.detectInstruments = false;
        heard.settings.instrument = 44;
        heard.region = *region;
        heard.result.notes = { note(0, 2, 76), note(0, 4, 43), note(2, 4, 74), note(4, 6, 72), note(4, 8, 41), note(6, 8, 71) };
        heard.result.leftOut = { note(1, 1.1, 90) };
        heard.result.dynamics = { { 0, 0, 2 }, { 2, 2, 0 }, { 4, 0, 5 } }; // p, a crescendo, f
        require(o.open(source, &heard).wasOk() && s.edit->getUndoManager().getUndoDescription() == "Orchestrate", "One step");
        const auto& p = o.picture();
        require(p.audio && !p.sourceChanged && near(p.sampleRate, 48000) && !p.warped && p.voices.roles.size() == 2 && p.voices.kept == 6 && p.voices.leftOut == 1
                    && p.notes.size() == 7 && p.notes.back().role == -1 && near(p.notes.back().start, 2), "Two voices, and the note left out");
        require(!p.settings.removeShort && !p.settings.align && !p.settings.merge, "The MIDI clean-ups are off");
        require(o.setRoles(violins, 1u).wasOk() && o.setRoles(cellos, 1u << orchestra::bassRole).wasOk() && s.partMuted(source), "Two players; the audio is muted");
        const auto high = notes(violins);
        require(high.size() == 4 && near(high[0][0], 76) && near(high[0][1], 8) && near(high[0][2], 4) && near(high[1][1], 12) && notes(cellos).size() == 2, "They play the voices at their beats");

        // A correction stays on its note when the source is heard again; the preview is outside the history.
        require(o.setNoteRole({ o.picture().notes[2].note }, orchestra::bassRole).wasOk() && o.picture().voices.byHand == 1 && notes(violins).size() == 3, "D5 goes to the bass");
        const auto step = s.edit->getUndoManager().getUndoDescription();
        auto next = heard;
        next.settings.onset = 0.4;
        next.result.notes = { note(0, 2, 77), note(0, 4, 43), note(2.02, 4, 74), note(4, 8, 41) };
        o.preview(next);
        require(o.previewing() && o.picture().voices.kept == 4 && o.picture().voices.byHand == 1 && near(notes(violins)[0][0], 77) && s.edit->getUndoManager().getUndoDescription() == step
                    && near(o.picture().dettato.onset, 0.4), "The preview plays, without a step");
        o.dropPreview();
        require(!o.previewing() && o.picture().voices.kept == 6 && near(notes(violins)[0][0], 76), "Dropped");
        o.preview(next);
        require(o.keepPreview().wasOk() && !o.previewing() && s.edit->getUndoManager().getUndoDescription() == "Adjust notes" && near(notes(violins)[0][0], 77), "Kept in one step");
        require(s.undo(), "Undo"); o.sync();
        require(o.picture().voices.kept == 6 && near(notes(violins)[0][0], 76) && near(o.picture().dettato.onset, 0.25) && s.redo(), "One undo for the notes and the settings"); o.sync();
        require(near(notes(violins)[0][0], 77) && s.undo(), "Redo"); o.sync();
        o.preview(next);
        require(o.setOctave(violins, 1).wasOk() && !o.previewing() && near(notes(violins)[0][0], 89) && s.undo(), "Another change keeps the preview first"); o.sync();
        require(near(notes(violins)[0][0], 77) && s.undo(), "as a step of its own"); o.sync();
        require(o.clearCorrections().wasOk() && o.picture().voices.byHand == 0 && notes(violins).size() == 4, "Corrections cleared");

        // So does the level, as notation; what the part does to it is in the notation too.
        using Marks = std::vector<dynamics::Mark>;
        const auto marks = [&] { auto all = o.picture().marks; for (auto& m : all) { m.beat = std::round(m.beat * 1000) / 1000; m.length = std::round(m.length * 1000) / 1000; } return all; };
        require(marks() == Marks { { 0, 0, 2 }, { 4, 4, 0 }, { 8, 0, 5 } } && dynamics::read(o.picture().player(violins)->part).size() == 3, "p, a crescendo, f, on every player");

        // The notes follow the part.
        const auto at = [&](size_t index) { return notes(violins)[index]; };
        const auto audioTrack = [&] { for (const auto& each : s.parts()) if (each.identity == source) return each.track; return -1; }();
        require(s.movePart(source, audioTrack, 12).wasOk(), "Moved"); o.sync();
        require(near(at(0)[1], 12) && near(at(1)[1], 16) && s.undo(), "The players move with it"); o.sync();
        require(s.trimPartStart(source, 12).wasOk(), "Trimmed"); o.sync();
        require(notes(violins).size() == 3 && near(at(0)[0], 74) && near(at(0)[1], 12) && notes(cellos).size() == 2 && near(notes(cellos)[0][1], 12) && near(notes(cellos)[0][2], 4),
                "What is trimmed away is not played, the rest stays at its time");
        require(marks() == Marks { { 0, 0, 2 }, { 0, 4, 0 }, { 4, 0, 5 } }, "A crescendo at the start keeps the level it comes from");
        require(s.undo(), "Undo"); o.sync();
        require(notes(violins).size() == 4 && near(at(0)[1], 8), "All back");
        require(s.stretchParts({ source }, 2.0, false).wasOk(), "Stretched"); o.sync();
        require(near(o.regionOf(source)->fileTo, 8) && near(at(1)[1], 16) && near(at(1)[2], 8), "Twice as slow");
        require(s.undo(), "Undo"); o.sync();
        require(s.reverseAudioParts({ source }).wasOk(), "Reversed");
        for (int i = 0; i < 200 && !o.regionOf(source); ++i) juce::Thread::sleep(5);
        o.sync();
        require(near(at(0)[0], 71) && near(at(0)[1], 8) && near(at(3)[0], 76) && near(at(3)[1], 20), "Backwards");
        require(marks() == Marks { { 0, 0, 5 }, { 8, 4, 1 }, { 12, 0, 2 } }, "The crescendo is a diminuendo");
        require(s.undo(), "Undo"); o.sync();
        require(s.setWarpMarkers(source, { { 2.0, 3.0, audioQuantise::MarkerKind::guided } }, "Warp").wasOk(), "Warped"); o.sync();
        require(o.picture().warped && !o.picture().sourceChanged && near(at(1)[0], 74) && near(at(1)[1], 14), "A warped moment takes its notes along");
        require(s.undo(), "Undo"); o.sync();
        require(near(at(1)[1], 12) && s.splitParts({ source }, { 12 }, false).failed(), "It is not cut away from its players");

        // Saved, reopened, released.
        const auto file = directory.getChildFile("Audio.clef");
        require(s.save(file).wasOk(), "Saved");
        {
            ProjectSession again(directory.getChildFile("AudioAgain"));
            Orchestra reopened(again);
            require(again.open(file).wasOk(), "Reopened");
            reopened.sync();
            require(reopened.picture().audio && reopened.picture().voices.kept == 6 && reopened.picture().voices.leftOut == 1 && reopened.picture().dettato.instrument == 44
                        && reopened.picture().linked == 2 && reopened.picture().marks.size() == 3 && !again.canUndo(), "The notes heard are in the project");
        }
        require(s.deletePart(source).wasOk() && notes(violins).size() == 4 && !o.any(), "Without its source the notes stay");
        for (auto* clip : s.channelOf(violins)->getClips()) require(s.partLocked(clip->state).wasOk(), "as ordinary parts");
    }

    // A four-minute ensemble: what a control costs beyond Dettato's decode.
    static void speed(const juce::File& directory)
    {
        ProjectSession s(directory.getChildFile("Speed"));
        Orchestra o(s);
        require(s.newComposition().wasOk(), "A project");
        for (int i = 0; i < 4; ++i) require(s.addTrack().wasOk(), "Tracks");
        const auto source = import(s, tone(directory.getChildFile("Long.wav"), 240), 0);
        Orchestra::Hearing heard;
        heard.region = *o.regionOf(source);
        for (int chord = 0; chord < 480; ++chord)
            for (int v = 0; v < 5; ++v) heard.result.notes.push_back(note(chord * 0.5, chord * 0.5 + 0.5, 80 - v * 9 + chord % 5));
        require(o.open(source, &heard).wasOk(), "Open");
        for (size_t i = 0; i < 5; ++i) require(o.setRoles(channelTracks(*s.edit)[static_cast<int>(i)]->state, 1u << o.picture().voices.roles[i]).wasOk(), "A player");
        for (int i = 0; i < 40; ++i) heard.result.dynamics.push_back({ i * 6.0, 0, 2 + i % 4 });
        const auto library = articulationmap::newTemplate("Speed");
        for (size_t i = 0; i < 5; ++i) require(o.setLibrary({ channelTracks(*s.edit)[static_cast<int>(i)]->state }, &library).wasOk(), "A library");
        for (auto& n : heard.result.notes) n.pitch += 1;
        const auto started = juce::Time::getMillisecondCounterHiRes();
        o.preview(heard);
        const auto kept = o.picture().voices.kept;
        std::cout << "2400 notes over five players with articulations and dynamics: " << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - started) << " ms\n";
        require(kept == 2400, "All there");
    }

    static void store()
    {
        using namespace transcription;
        Store kept;
        const juce::ValueTree a("A"), b("B");
        const audioAnalysis::Region whole { juce::File("/x/one.wav"), 0, 10, 1, false };
        auto analysis = std::make_shared<transcriptionChecks::FakeAnalysis>();
        analysis->samples = 1000;
        Record record;
        record.parts = { { b, whole, analysis, {}, {} }, { a, whole, analysis, {}, {} } };
        record.midiParts = { juce::ValueTree("M") };
        const auto first = kept.add(record);
        auto trimmed = whole;
        trimmed.fileFrom = 2;
        const auto id = kept.orchestraRecord(a, trimmed);
        require(id != 0 && id != first && kept.find(id)->orchestra && kept.find(id)->parts.size() == 1 && kept.find(id)->parts[0].audio == a && kept.orchestraRecord(a, whole) == id,
                "The orchestra has its own record of what was heard");
        require(kept.bytes() == 4000, "The analysis they share counts once");
        auto longer = whole, other = whole, moved = whole;
        longer.fileTo = 12;
        other.file = juce::File("/x/two.wav");
        moved.file = juce::File("/y/one.wav");
        require(kept.orchestraRecord(a, longer) == 0 && kept.hearing(a, other) == nullptr && kept.hearing(juce::ValueTree("C"), whole) == nullptr && kept.hearing(a, moved) != nullptr,
                "More of the file, another file or another part was not heard");
        Record again;
        again.orchestra = true;
        again.parts = { { a, longer, analysis, {}, {} } };
        const auto newer = kept.add(again);
        require(kept.find(id) == nullptr && kept.orchestraRecord(a, whole) == newer, "One orchestra record for a part");
    }

    // Expression & Output: a library for a family, the options, and what the panel says.
    static void expression(MainComponent& main, OrchestraView& view, const juce::File& directory, const juce::File& renders)
    {
        auto& s = main.session;
        const auto folder = directory.getChildFile("Maps");
        folder.createDirectory();
        articulationmap::LibraryStore store(folder);
        for (const char* name : { "CSS Strings", "CSW Woodwinds" })
        {
            auto map = articulationmap::newTemplate(name);
            map.gain.present = true;
            map.gain.offsetsDb[static_cast<size_t>(articulationmap::Articulation::spiccato)] = 6.0;
            require(folder.getChildFile(juce::String(name) + ".json").replaceWithText(articulationmap::serialise(map)), "A library");
        }
        view.libraries = [&store] { return &store; };
        const char* players[] { "Violins I", "Violins II", "Violas", "Cellos", "Basses" };
        for (int i = 0; i < 5; ++i) OrchestraUIChecks::give(view, i + 1, players[i]);
        OrchestraUIChecks::give(view, 1, "Flute");
        require(main.orchestra.setOctave(OrchestraUIChecks::track(view, "Flute"), 1).wasOk(), "The flute above");
        juce::ValueTree solo;
        require(main.orchestra.addTrack("Violin", solo).wasOk() && main.orchestra.setRoles(solo, 1u).wasOk(), "A new soloist");
        main.refresh();
        const auto pictured = [&]() -> const Orchestra::Picture& { return main.orchestra.picture(); };
        const auto line = [&](const juce::String& name) { for (const auto& l : pictured().libraries) if (l.name == name) return l; throw std::runtime_error("No line for " + name.toStdString()); };
        require(pictured().libraries.size() == 3 && line("Strings").tracks.size() == 5 && line("Strings").folder && line("Woodwinds").tracks.size() == 1 && !line("Violin").folder
                    && line("Strings").library.isEmpty(), "A line for each family and one for the soloist");
        const auto choose = [&](const juce::String& of, const juce::String& library)
        {
            const auto menu = view.libraryMenu(line(of));
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) if (it.getItem().text == library) { it.getItem().action(); return; }
            throw std::runtime_error("Not in the menu: " + library.toStdString());
        };
        choose("Strings", "CSS Strings");
        choose("Woodwinds", "CSW Woodwinds");
        require(line("Strings").library == "CSS Strings" && line("Woodwinds").library == "CSW Woodwinds" && line("Violin").library.isEmpty()
                    && s.undoDescription() == "Articulation library", "The family has its library, in one step");
        const auto* violins = pictured().player(OrchestraUIChecks::track(view, "Violins I"));
        using A = articulationmap::Articulation;
        require(violins->articulations[static_cast<size_t>(A::spiccato)] == 8 && violins->articulations[static_cast<size_t>(A::legato)] > 8, "Its quick notes are spiccato, the slurred ones legato");
        require(pictured().marks.size() >= 2 && pictured().marks.front().value < pictured().marks.back().value && pictured().levelsDiffer, "The level heard is notation");
        const auto part = violins->part;
        require(!s.controllerPoints(part, 1).empty() && !s.controllerPoints(part, 7).empty(), "written as CC1 and CC7");
        juce::Component* output = nullptr;
        for (auto* panel : view.getChildren()) if (panel->getTitle() == "Expression and output") output = panel;
        const auto tick = [&](const juce::String& title) -> juce::Button&
        {
            for (auto* c : output->getChildren()) if (c->getTitle() == title) return dynamic_cast<juce::Button&>(*c);
            throw std::runtime_error("No option " + title.toStdString());
        };
        OrchestraUIChecks::click(*OrchestraUIChecks::row(view, "Violins I").row, { 60, 15 });
        s.moveTransport(32);
        main.refresh();
        OrchestraUIChecks::snapshot(main, renders, "orchestra-audio.png");
        OrchestraUIChecks::snapshot(view, renders, "orchestra-audio-view.png");
        tick("Dynamics").onClick();
        require(!tick("Level match (CC7)").isEnabled() && !tick("Level match (CC7)").getToggleState() && s.controllerPoints(part, 1).empty() && s.controllerPoints(part, 7).empty(), "Level match needs Dynamics");
        main.undo();
        require(tick("Level match (CC7)").getToggleState() && !s.controllerPoints(part, 7).empty(), "One undo");
        tick("Classify articulations").onClick();
        require(s.articulationDirections(part).empty() && pictured().player(OrchestraUIChecks::track(view, "Violins I"))->articulations[static_cast<size_t>(A::spiccato)] == 0, "Notes only");
        main.undo();
        choose("Strings", "No map");
        require(line("Strings").library.isEmpty() && s.articulationDirections(part).empty(), "No map: notes only");
        main.undo();
        require(line("Strings").library == "CSS Strings" && !s.articulationDirections(part).empty(), "Back");
        // Rows made by hand are asked about first.
        const auto rack = s.instrumentRack(OrchestraUIChecks::track(view, "Basses"));
        const auto split = RackMidiChecks::node(*s.rack(rack), rackNode::articulationType)->id;
        require(s.setRackNodeText(rack, split, "name1", "Mine").wasOk(), "A row by hand"); main.refresh();
        choose("Strings", "CSW Woodwinds");
        require(style::Dialog::frontmost() != nullptr && line("Strings").library == "CSS Strings", "It asks");
        require(view.libraryDialog.get()->answer(0) && line("Strings").library == "CSS Strings", "Cancel keeps them");
    }

    static void ui(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("OrchestraAudioUI"));
        main.setSize(1440, 900);
        const auto sketch = OrchestraUIChecks::fixture(main);
        auto& s = main.session;
        const auto passes = std::make_shared<std::atomic<int>>(0), decodes = std::make_shared<std::atomic<int>>(0);
        // The mockup's eight bars of five voices at 120 BPM, 16 s, with ghosts and faint notes.
        std::vector<Struck> played;
        for (const auto& n : s.notes(sketch))
        {
            const bool tiny = n.value.duration < 0.1;
            if (n.value.start == 16.0 && n.value.pitch == 77) // a bar begins with quick notes
            {
                for (int i = 0; i < 8; ++i) played.push_back({ 8 + i * 0.125, 8.1 + i * 0.125, 77 - i % 2, 0.9 });
                continue;
            }
            played.push_back({ n.value.start / 2, (n.value.start + (tiny ? 0.3 : n.value.duration)) / 2, tiny ? n.value.pitch + 26 : n.value.pitch, tiny ? 0.2 : 0.9, false });
        }
        played.push_back({ 3.1, 3.6, 88, 0.9, true });
        played.push_back({ 9.1, 9.7, 86, 0.9, true });
        const auto voices = played.size() - 7;
        int slow = 0;
        main.transcriptions->engine = [&]
        {
            auto engine = std::make_unique<FakeEngine>();
            engine->played = played; engine->passes = passes; engine->decodes = decodes; engine->slowMs = slow;
            return engine;
        };
        require(s.deletePart(sketch).wasOk(), "The sketch makes room");
        const auto source = import(s, tone(directory.getChildFile("Suno_Other_Strings.wav"), 16, 8), 32);
        main.inspectorVisible = false;
        main.refresh();
        auto& view = *main.orchestraView;
        using View = MainComponent::CentreView;
        const auto pump = [&](const std::function<bool()>& until)
        {
            for (int i = 0; i < 1000 && !until(); ++i) { main.transcriptionStrip->poll(); juce::MessageManager::getInstance()->runDispatchLoopUntil(5); }
            require(until(), "It happens in time");
        };
        const auto child = [&](const juce::String& title) -> juce::Component&
        {
            for (auto* panel : view.getChildren())
                if (panel->getTitle() == "Source and clean-up")
                    for (auto* c : panel->getChildren())
                        if (c->getTitle() == title || (dynamic_cast<juce::Button*>(c) != nullptr && dynamic_cast<juce::Button*>(c)->getButtonText() == title)) return *c;
            throw std::runtime_error("No " + title.toStdString());
        };
        const auto bar = [&](const char* name) -> style::ValueBar& { return dynamic_cast<style::ValueBar&>(child(name)); };

        // The question, then the pass, then the view.
        require(main.commands.enabled(command::orchestrate) && main.commands.invoke(command::orchestrate) && style::Dialog::frontmost() != nullptr && !main.orchestra.any(),
                "Orchestrate… on audio asks what it is");
        if (renders != juce::File()) OrchestraUIChecks::snapshot(*style::Dialog::frontmost(), renders, "orchestra-audio-question.png");
        const auto tracks = s.trackNames().size();
        require(main.transcriptionDialog.get()->answer(1), "Transcribe");
        require(main.transcriptionStrip->running() && !main.commands.enabled(command::orchestrate), "The strip shows the transcription");
        pump([&] { return !main.transcriptionStrip->running(); });
        require(main.centreView() == View::orchestra && main.orchestra.picture().audio && *passes == 1 && s.trackNames().size() == tracks, "The view opens with it, and no track is added");
        require(view.voiceCount() == 5 && main.orchestra.picture().voices.kept == static_cast<int>(voices) && main.orchestra.picture().voices.leftOut == 2, "Five voices; the clean-up's ghosts are listed");
        require(main.analysisKept() && !main.commands.enabled(command::orchestraTranscribeAgain) && bar("Sensitivity").isEnabled(), "The controls work on the kept analysis");
        const char* players[] { "Violins I", "Violins II", "Violas", "Cellos", "Basses" };
        for (int i = 0; i < 5; ++i) OrchestraUIChecks::give(view, i + 1, players[i]);
        s.moveTransport(32);
        main.refresh();

        // A drag shows the notes while it moves and is one step.
        const auto lastStep = [&] { return s.edit->getUndoManager().getUndoDescription(); };
        const auto before = lastStep();
        auto& sensitivity = bar("Sensitivity");
        require(sensitivity.valueText() == "50 %" && bar("Shortest note").valueText() == "Off", "Dettato's own values");
        const auto x = [&](double part) { return juce::Point<float>(static_cast<float>(sensitivity.getWidth() * part), 13); };
        const auto down = x(0.5);
        sensitivity.mouseDown(OrchestraUIChecks::event(sensitivity, down, down, 0, false));
        sensitivity.mouseDrag(OrchestraUIChecks::event(sensitivity, x(0.8), down, 0, true));
        pump([&] { return main.orchestra.picture().voices.kept > static_cast<int>(voices); });
        require(lastStep() == before && main.orchestra.previewing(), "The new notes show during the drag");
        sensitivity.mouseDrag(OrchestraUIChecks::event(sensitivity, x(0.9), down, 0, true));
        sensitivity.mouseUp(OrchestraUIChecks::event(sensitivity, x(0.9), down, 0, true));
        pump([&] { return !main.hearing.has_value(); });
        require(lastStep() == "Adjust notes" && !main.orchestra.previewing() && main.orchestra.picture().dettato.onset < 0.2, "Released, it is one step");
        main.undo();
        require(lastStep() == before && main.orchestra.picture().voices.kept == static_cast<int>(voices) && sensitivity.valueText() == "50 %", "One undo");

        // The number is typed after a double-click on it.
        auto& length = bar("Note length");
        const juce::Point<float> onValue(static_cast<float>(length.getWidth()) - 14, 13);
        OrchestraUIChecks::click(length, onValue);
        length.mouseDoubleClick(OrchestraUIChecks::event(length, onValue, onValue, 0, false));
        require(length.editor() != nullptr && length.getValue() == 50 && !main.hearing, "A double-click on the value types it, without moving the bar");
        length.editor()->setText("65", false);
        length.editor()->onReturnKey();
        pump([&] { return length.editor() == nullptr && !main.hearing.has_value(); });
        require(length.valueText() == "65 %" && lastStep() == "Adjust notes", "Typed");
        main.undo();

        // Undo before the answer is in the project takes the change itself back.
        bar("Shortest note").setValue(250, juce::sendNotificationSync);
        require(main.hearing.has_value() && bar("Shortest note").valueText() == "250 ms", "On its way");
        main.undo();
        require(!main.hearing && lastStep() == before && bar("Shortest note").valueText() == "Off", "Undo drops it");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        require(!main.orchestra.previewing() && lastStep() == before, "and its late answer is ignored");

        // Quick moves: the newest settings win, without a decode for each.
        const int decoded = *decodes;
        for (int i = 51; i <= 90; ++i) { sensitivity.setValue(i, juce::sendNotificationSync); juce::MessageManager::getInstance()->runDispatchLoopUntil(1); }
        pump([&] { return !main.hearing.has_value(); });
        require(sensitivity.valueText() == "90 %" && *decodes - decoded <= 80, "The newest settings win");
        while (lastStep() == "Adjust notes") main.undo();

        auto& cleanup = dynamic_cast<style::SegmentedControl&>(child("Clean-up"));
        cleanup.segment(0).onClick();
        pump([&] { return !main.hearing.has_value(); });
        require(!main.orchestra.picture().dettato.repair && main.orchestra.picture().voices.kept == static_cast<int>(voices) + 2 && main.orchestra.picture().voices.leftOut == 0, "Clean-up off lets the ghosts in");
        dynamic_cast<juce::Button&>(child("Reset")).onClick();
        pump([&] { return !main.hearing.has_value(); });
        require(main.orchestra.picture().dettato.repair && main.orchestra.picture().voices.leftOut == 2 && main.orchestra.picture().dettato.instrument == 44, "Reset");

        // Advanced: the same preview, Cancel takes it back.
        dynamic_cast<juce::Button&>(child(juce::String::fromUTF8("Advanced…"))).onClick();
        require(style::Dialog::frontmost() != nullptr, "Advanced opens");
        if (renders != juce::File()) OrchestraUIChecks::snapshot(*style::Dialog::frontmost(), renders, "orchestra-audio-advanced.png");
        const auto beforeAdvanced = lastStep();
        dynamic_cast<TranscriptionPanel&>(*main.transcriptionDialog.get()->options().content).advancedField(0)->setText("0.33", juce::sendNotificationSync);
        pump([&] { return main.orchestra.previewing(); });
        require(sensitivity.valueText() == "Custom", "A value of its own reads Custom");
        require(main.transcriptionDialog.get()->answer(0), "Cancel");
        require(sensitivity.valueText() == "50 %" && lastStep() == beforeAdvanced, "Cancelled");

        // The orchestration goes and comes back from the kept analysis, without a question or a pass.
        require(main.commands.invoke(command::orchestraRemove) && !main.orchestra.any() && s.selectPart(source), "Removed"); main.refresh();
        require(main.commands.invoke(command::orchestrate) && style::Dialog::frontmost() == nullptr, "No question");
        pump([&] { return main.orchestra.any(); });
        require(*passes == 1 && main.centreView() == View::orchestra, "No new pass");

        // The analysis is gone, as after reopening: the notes stay, the controls wait for Transcribe Again.
        main.transcriptions->clear();
        main.refresh();
        const int kept = main.orchestra.picture().voices.kept;
        require(kept == static_cast<int>(voices) && !sensitivity.isEnabled() && child("Transcribe Again").isVisible() && !child("Reset").isVisible(), "The controls are off");
        OrchestraUIChecks::snapshot(view, renders, "orchestra-audio-no-analysis.png");
        require(main.commands.enabled(command::orchestraTranscribeAgain) && main.commands.invoke(command::orchestraTranscribeAgain) && main.transcriptionStrip->running(), "Transcribe Again");
        main.transcriptionStrip->cancel();
        pump([&] { return !main.transcriptionStrip->running(); });
        require(main.orchestra.picture().voices.kept == kept && !main.analysisKept(), "Cancelled, nothing changes");
        main.commands.invoke(command::orchestraTranscribeAgain);
        pump([&] { return !main.transcriptionStrip->running(); });
        require(*passes >= 2 && main.analysisKept() && sensitivity.isEnabled() && main.orchestra.picture().voices.kept == kept && lastStep() == "Transcribe Again", "The controls are back");
        expression(main, view, directory, renders);
        main.setSize(1024, 640);
        OrchestraUIChecks::snapshot(main, renders, "orchestra-audio-small.png");
    }
};
}
