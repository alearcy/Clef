#pragma once
#include "MainComponent.h"
#include "TrackCreationMenu.h"

namespace composer
{
// D100: MIDI tracks and audio tracks. Model checks (creation, refusals, save/reopen, migration of older
// documents) and the real window (registry, availability, empty-space gestures and menu in the sequencer
// and the mixer, a header snapshot). The audio-part render is TransportTests --track-kinds.
struct TrackKindChecks
{
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, juce::ModifierKeys mods, int clicks = 1)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods, 1.0f, 0, 0, 0, 0,
                                &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), clicks, false);
    }
    static int indexOf(ProjectSession& session, const juce::ValueTree& track)
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == track) return i;
        return -1;
    }

    static void model(const juce::File& directory)
    {
        using Kind = ProjectSession::TrackKind;
        ProjectSession session(directory.getChildFile("TrackKinds"));
        require(session.newComposition().wasOk(), "D100 fixture");
        const auto midi = session.trackIdentity(0);
        require(trackKind::isMidi(midi) && midi[juce::Identifier(trackKind::property)].toString() == "midi",
                "A new composition starts with a MIDI track, its kind saved in the track state");
        require(!session.isModified() && !session.canUndo(), "Assigning the first track's kind leaves the new composition clean");

        // ---- Creation: two commands, Track N names, one undo each ----
        const int before = session.musicalTrackCount();
        require(session.addAudioTrack().wasOk(), "New Audio Track");
        const auto audio = session.selectedTrackIdentity();
        require(trackKind::isAudio(audio) && session.role(audio) == ProjectSession::TrackRole::hybrid
                && session.trackName(audio) == "Track 2", "An audio track keeps the hybrid role and the Track N name");
        require(session.addTrack().wasOk() && trackKind::isMidi(session.selectedTrackIdentity())
                && session.trackName(session.selectedTrackIdentity()) == "Track 3", "New MIDI Track");
        require(session.undo() && session.musicalTrackCount() == before + 1, "One undo removes the MIDI track");
        ProjectSession::NewTracks mics;
        mics.kind = Kind::audio; mics.count = 2; mics.baseName = "Room"; mics.folder = true;
        std::vector<juce::ValueTree> made;
        require(session.addTracks(mics, &made).wasOk() && made.size() == 2 && trackKind::isAudio(made[0]) && trackKind::isAudio(made[1])
                && session.trackFolder(made[0]).isNotEmpty(), "Add Multiple Tracks makes audio tracks, in a folder");
        require(session.undo() && session.musicalTrackCount() == before + 1, "One undo removes them and the folder");
        ProjectSession::NewTracks fx;
        fx.role = ProjectSession::TrackRole::fx; fx.kind = Kind::audio;
        require(session.addTracks(fx, &made).wasOk() && !trackKind::isAudio(made[0]) && !trackKind::isMidi(made[0])
                && !made[0].hasProperty(trackKind::property), "FX, bus and master channels are neither kind");
        require(session.undo(), "Drop the FX probe");

        // ---- An audio track refuses MIDI material, with the reason ----
        const int audioIndex = indexOf(session, audio), midiIndex = indexOf(session, midi);
        juce::PluginDescription synth;
        synth.name = "D100 synth"; synth.isInstrument = true; synth.pluginFormatName = "VST3"; synth.fileOrIdentifier = "/test/D100.vst3";
        require(session.loadInstrument(synth, { audio }).getErrorMessage() == "Choose MIDI tracks for the instrument.",
                "An instrument dropped on audio tracks only is refused");
        require(session.selectTrack(audioIndex) && session.loadInstrument(synth).getErrorMessage() == trackKind::instrumentRefusal,
                "An audio track refuses an instrument");
        require(session.addInstrumentRack(audio).getErrorMessage() == trackKind::instrumentRefusal, "An audio track refuses an instrument rack");
        require(session.setMidiOutput({}, audio).getErrorMessage() == trackKind::instrumentRefusal, "An audio track takes no external MIDI destination");
        require(session.setMidiInput({}, audio).getErrorMessage() == trackKind::midiInputRefusal, "An audio track refuses a MIDI input");
        require(session.addPart(audioIndex, 0).getErrorMessage() == trackKind::midiPartRefusal
                && session.addParts({ { audioIndex, 0, 4 } }).getErrorMessage() == trackKind::midiPartRefusal,
                "An audio track refuses a new MIDI part");
        require(session.addPart(midiIndex, 0, 4).wasOk(), "A MIDI part on the MIDI track");
        const auto part = session.selectedPart();
        require(session.moveParts({ part }, audioIndex - midiIndex, 0).getErrorMessage() == trackKind::midiPartRefusal
                && session.movePart(part, audioIndex, 0).getErrorMessage() == trackKind::midiPartRefusal,
                "Dropping a MIDI part on an audio track is refused");
        require(session.copyPart(part).wasOk() && session.pastePart(audioIndex, 8).getErrorMessage() == trackKind::midiPartRefusal,
                "Pasting a MIDI part on an audio track is refused");
        // D106: an audio track arms for audio recording, independently of the MIDI arm.
        require(session.toggleRecordArm(audio).wasOk() && session.recordArmed(audio) && !session.armedTrackIdentity().isValid()
                && session.toggleRecordArm(audio).wasOk() && !session.recordArmed(audio),
                "An audio track arms for audio recording, never as the MIDI recording target");
        require(!session.canAcceptMidiParts(audio) && session.canHoldParts(audio) && session.canAcceptMidiParts(midi),
                "Both kinds hold parts; MIDI parts go on MIDI tracks");
        session.setMonitorMode(ProjectSession::MonitorMode::on, audio);
        require(session.monitorMode(audio) == ProjectSession::MonitorMode::automatic && !session.monitoring(audio),
                "An audio track never monitors MIDI");
        require(session.setAudioInput({}, midi).getErrorMessage() == trackKind::audioInputRefusal
                && session.setAudioMonitoring(true, midi).getErrorMessage() == trackKind::audioInputRefusal,
                "A MIDI track refuses an audio input and audio monitoring");
        require(session.setAudioInput({}, audio).wasOk(), "An audio track takes an audio input");

        // ---- Save and reopen keep the kinds ----
        const auto file = directory.getChildFile("TrackKinds.composer");
        require(session.save(file).wasOk() && session.open(file).wasOk(), "Save and reopen");
        require(trackKind::isMidi(session.trackIdentity(midiIndex)) && trackKind::isAudio(session.trackIdentity(audioIndex)),
                "Reopening keeps each track's kind");

        // ---- Older documents: one rule, import-time, no history ----
        require(session.addTrack().wasOk(), "A legacy MIDI track with an audio input and a part");
        const auto legacyMidi = session.selectedTrackIdentity();
        require(session.addPart(indexOf(session, legacyMidi), 0, 4).wasOk(), "Its part");
        require(session.addTrack().wasOk(), "A legacy plain track");
        auto edit = te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
        for (auto* track : te::getAudioTracks(*edit))
            if (trackRole::read(track->state) == trackRole::Role::hybrid) track->state.removeProperty(trackKind::property, nullptr);
        for (const auto& legacy : { session.trackIdentity(audioIndex), legacyMidi })
        {
            auto state = legacy;
            state.setProperty("composerAudioInput", "legacy-interface-key", nullptr);
            state.setProperty("composerAudioInputName", "Stereo: Input 1+2", nullptr);
            state.setProperty("composerAudioMonitor", true, nullptr);
        }
        const auto legacyFile = directory.getChildFile("TrackKindsLegacy.composer");
        require(session.save(legacyFile).wasOk() && !projectPackage::editFile(legacyFile).loadFileAsString().contains(trackKind::property),
                "The fixture is a document saved before track kinds");
        require(session.open(legacyFile).wasOk(), "Open the older document");
        const int count = session.trackNames().size();
        int audioCount = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto track = session.trackIdentity(i);
            if (session.role(track) != ProjectSession::TrackRole::hybrid) continue;
            require(track.hasProperty(trackKind::property), "Every older musical track is given a kind at open");
            audioCount += trackKind::isAudio(track) ? 1 : 0;
        }
        const auto reopenedAudio = session.trackIdentity(audioIndex);
        const auto reopenedLegacyMidi = session.trackIdentity(count - 3);
        require(audioCount == 1 && trackKind::isAudio(reopenedAudio), "Only the track with an audio input, no instrument and no MIDI part becomes an audio track");
        require(trackKind::isMidi(reopenedLegacyMidi) && reopenedLegacyMidi["composerAudioInput"].toString() == "legacy-interface-key"
                && static_cast<bool>(reopenedLegacyMidi["composerAudioMonitor"]),
                "A MIDI track keeps its older audio input in the state, inactive, for older builds");
        require(!session.isModified() && !session.canUndo(), "The migration is import-time: clean, no history");
        require(session.save(file).wasOk() && session.open(file).wasOk() && trackKind::isAudio(session.trackIdentity(audioIndex))
                && trackKind::isMidi(session.trackIdentity(count - 3)), "Migrated kinds round-trip");
        std::cout << "D100 track kinds: creation, refusals, save/reopen and migration PASS\n";
    }

    static void window(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("TrackKindsUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        main.refresh();

        // ---- The registry: both creation commands, searchable, assignable, live in the Tracks menu ----
        for (const auto& [id, name] : { std::pair { command::addTrack, "New MIDI Track" }, std::pair { command::addAudioTrack, "New Audio Track" } })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && entry->name == name && entry->category == "Track", "D100 creation commands are registered");
            require(!main.commands.search(name).empty() && main.commands.search(name).front() == id, "D100 creation commands are found in Commands search");
        }
        require(main.commands.find(command::addAudioTrack)->defaults.isEmpty(), "New Audio Track takes no existing keystroke");

        // ---- Kind-specific commands are unavailable, not hidden ----
        const auto midi = session.trackIdentity(0);
        require(main.commands.enabled(command::instruments) && main.commands.enabled(command::monitor)
                && main.commands.enabled(command::trackArm) && !main.commands.enabled(command::trackAudioInput)
                && !main.commands.enabled(command::trackAudioMonitor), "A MIDI track takes MIDI commands, not audio input");
        require(main.commands.invoke(command::addAudioTrack), "New Audio Track runs from the registry");
        const auto audio = session.selectedTrackIdentity();
        main.refresh();
        require(trackKind::isAudio(audio) && main.commands.enabled(command::trackAudioInput) && main.commands.enabled(command::trackAudioMonitor)
                && main.commands.enabled(command::trackInput) && !main.commands.enabled(command::instruments)
                && !main.commands.enabled(command::newInstrumentRack) && !main.commands.enabled(command::monitor)
                && main.commands.enabled(command::trackArm) && !main.commands.search("Choose track FX slot 1").empty(),
                "An audio track takes audio input commands and arms (D106); MIDI ones stay listed but unavailable");
        const auto menu = main.arrangement.trackMenu(audio);
        bool instrumentRow = false, midiRow = false, audioRow = false;
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        {
            const auto& item = it.getItem();
            instrumentRow |= item.itemID == command::instruments;
            midiRow |= item.itemID == command::monitor || item.itemID == command::inlineEditing;
            audioRow |= item.itemID == command::trackAudioInput;
        }
        require(!instrumentRow && !midiRow && audioRow, "An audio track's menu shows its audio input, no Plugin slot and no MIDI rows");

        // ---- Empty-space menu: the shared builder, registry rows with live bindings ----
        const auto shortcut = [&main](int id) { return main.commands.shortcut(id); };
        const auto creation = trackCreationMenu::build(shortcut, true, [&main](int id) { return main.commands.enabled(id); });
        std::vector<std::pair<int, juce::String>> rows;
        for (juce::PopupMenu::MenuItemIterator it(creation); it.next();)
            if (!it.getItem().isSeparator) rows.emplace_back(it.getItem().itemID, it.getItem().text);
        const std::vector<std::pair<int, juce::String>> expected {
            { command::addTrack, "New MIDI Track" }, { command::addAudioTrack, "New Audio Track" }, { command::addFxTrack, "New FX Track" },
            { command::addBusTrack, "New Bus Track" }, { command::newFolder, "New Folder" },
            { command::addMultipleTracks, juce::String::fromUTF8("Add Multiple Tracks\xe2\x80\xa6") },
            { command::importAudio, juce::String::fromUTF8("Import Audio\xe2\x80\xa6") } }; // D05
        require(rows == expected, "The empty-space menu lists the six creation rows in the approved order, then D05's Import Audio");
        for (juce::PopupMenu::MenuItemIterator it(creation); it.next();)
            if (!it.getItem().isSeparator)
                require(it.getItem().shortcutKeyDescription == main.commands.shortcut(it.getItem().itemID), "Each row shows its live binding");

        // ---- Sequencer: right-click, double-click and Cmd+click on empty track-column space ----
        auto& timeline = main.arrangement.timelineView();
        const auto belowTrack = [&main](int track)
        {
            const int row = main.arrangement.rowOfTrackIndex(track);
            return static_cast<float>(main.arrangement.rowTop(row) + main.arrangement.rowHeight(row) + 12);
        };
        const float emptyY = belowTrack(session.musicalTrackCount() - 1);
        require(main.arrangement.rowAt(static_cast<int>(emptyY)) < 0, "The fixture leaves empty track-column space");
        const juce::Point<float> empty { 20.0f, emptyY };
        int menus = 0;
        main.arrangement.onEmptySpaceMenu = [&menus](juce::Point<int>) { ++menus; };
        timeline.mouseDown(event(timeline, empty, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier)));
        require(menus == 1, "Right-click on empty track-column space opens the creation menu");
        const int tracks = session.musicalTrackCount();
        timeline.mouseDoubleClick(event(timeline, empty, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
        require(session.musicalTrackCount() == tracks + 1 && trackKind::isMidi(session.selectedTrackIdentity()),
                "Double-click on empty track-column space creates a MIDI track");
        main.refresh();
        const float lower = belowTrack(indexOf(session, session.selectedTrackIdentity()));
        require(main.arrangement.rowAt(static_cast<int>(lower)) < 0, "Empty space remains under the new track");
        timeline.mouseDown(event(timeline, { 20.0f, lower }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier)));
        require(session.musicalTrackCount() == tracks + 2 && trackKind::isAudio(session.selectedTrackIdentity()),
                "Cmd+click on empty track-column space creates an audio track");
        require(session.undo() && session.undo() && session.musicalTrackCount() == tracks, "Each gesture is one undo step");
        main.refresh();

        // ---- Mixer: the same three gestures on empty bank space; strips and the dock create nothing ----
        require(main.commands.invoke(command::showMixer), "Open the mixer");
        main.refresh();
        auto& mixer = main.mixer;
        const juce::Point<float> bank { static_cast<float>(mixer.bankView.getRight() - 4), 4.0f };
        int mixerMenus = 0;
        mixer.onEmptySpaceMenu = [&mixerMenus](juce::Point<int>) { ++mixerMenus; };
        mixer.mouseDown(event(mixer, bank, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier)));
        require(mixerMenus == 1, "Right-click on empty mixer space opens the creation menu");
        mixer.mouseDown(event(mixer, bank, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier)));
        require(session.musicalTrackCount() == tracks + 1 && trackKind::isAudio(session.selectedTrackIdentity()),
                "Cmd+click on empty mixer space creates an audio track");
        mixer.mouseDoubleClick(event(mixer, bank, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
        require(session.musicalTrackCount() == tracks + 2 && trackKind::isMidi(session.selectedTrackIdentity()),
                "Double-click on empty mixer space creates a MIDI track");
        main.refresh();
        mixer.mouseDown(event(*mixer.stripFor(mixer.bankChannels().front()), { 10.0f, 10.0f },
                              juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier)));
        require(session.musicalTrackCount() == tracks + 2, "Cmd+click on a strip creates nothing");
        require(session.undo() && session.undo() && session.musicalTrackCount() == tracks, "Mixer gestures undo");

        // ---- A real-component snapshot of both headers at a large and a compact height ----
        if (renders != juce::File())
        {
            require(session.renameTrack(midi, "Violins I").wasOk() && session.renameTrack(audio, "Solo Cello (close mic)").wasOk(), "Header names");
            require(session.addTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Horns a4").wasOk(), "Compact MIDI");
            const auto horns = session.selectedTrackIdentity();
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Room mics").wasOk(), "Compact audio");
            const auto room = session.selectedTrackIdentity();
            require(session.setTrackHeights({ { midi, trackHeight::presets[3] }, { audio, trackHeight::presets[3] },
                                              { horns, trackHeight::presets[1] }, { room, trackHeight::presets[1] } }).wasOk(), "Header heights");
            require(session.selectTrack(indexOf(session, midi)), "Select the MIDI track");
            main.setSize(1400, 2000); // room for the four rows above the open lower panel
            main.refresh();
            // The arrangement's header column and the start of the lanes, from the track band to the last header.
            auto& view = main.arrangement.timelineView();
            const auto rowArea = [&](const juce::ValueTree& track)
            {
                const int row = main.arrangement.rowOfTrackIndex(indexOf(session, track));
                return main.arrangement.getLocalArea(&view, juce::Rectangle<int>(0, main.arrangement.rowTop(row), 900, main.arrangement.rowHeight(row)));
            };
            const auto area = rowArea(midi).getUnion(rowArea(room)).expanded(0, 4).getIntersection(main.arrangement.getLocalBounds());
            const auto crop = main.arrangement.createComponentSnapshot(area);
            renders.createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile("track-kinds-headers.png"));
            stream.setPosition(0); stream.truncate();
            require(png.writeImageToStream(crop, stream), "track-kinds-headers.png");
        }
        names(main, renders);
        std::cout << "D100 track kinds: registry, availability, empty-space gestures and menu in both views PASS\n";
    }

    // Automation and inline editing show in a header only under the pointer; automation also while a parameter has a curve.
    static juce::Image hoverControls(MainComponent& main, const std::vector<juce::ValueTree>& tracks, const std::function<juce::Image()>& headers)
    {
        auto& session = main.session;
        auto& view = main.arrangement;
        const auto rowOf = [&](size_t i) { return view.rowOfTrackIndex(indexOf(session, tracks[i])); };
        const auto shown = [&](size_t i) { return std::pair(view.automationChip(tracks[i])->getAlpha() > 0.9f, view.inlineEditingButton(tracks[i])->getAlpha() > 0.9f); };
        const auto none = std::pair(false, false), both = std::pair(true, true);
        view.pointAtHeader(-1);
        for (size_t i = 0; i < tracks.size(); ++i) require(shown(i) == none, "A header at rest shows neither automation nor inline editing");
        view.pointAtHeader(rowOf(1));
        require(shown(1) == both && shown(0) == none && shown(2) == none, "The pointed header, and only that one, shows both");
        const auto place = view.automationChip(tracks[1])->getBounds();
        view.pointAtHeader(rowOf(2));
        require(shown(1) == none && shown(2) == both && view.automationChip(tracks[1])->isVisible()
                && view.automationChip(tracks[1])->getBounds() == place, "Leaving a header hides both in place: they keep their column and keyboard order");

        session.setInlineEditing({ tracks[4] }, true);
        require(session.addAutomationLane(tracks[5], "channel/volume").wasOk() && session.automationLanesShown(tracks[5]), "Open lane fixture");
        main.refresh();
        require(shown(5) == none, "An open lane without a curve does not keep the automation button");
        require(session.hideAutomationLane(tracks[5], "channel/volume").wasOk(), "Close the empty lane");
        require(session.setAutomationPoints(tracks[6], "channel/volume", { { 0.0, 0.5, 0.0 }, { 4.0, 0.7, 0.0 } }).wasOk(), "Hover fixture");
        main.refresh();
        require(shown(4) == none && shown(6) == std::pair(true, false) && shown(2) == both,
                "A curve keeps the automation button, active inline editing still waits for the pointer, a refresh keeps the pointed header");
        const auto image = headers();
        session.setInlineEditing({ tracks[4] }, false);
        require(session.undo(), "Hover fixture undo");
        main.refresh();
        view.pointAtHeader(-1);
        require(shown(4) == none && shown(6) == none, "Without a curve the automation button hides again");
        return image;
    }

    // D144: shortened names in the real headers and strips, their tooltips, search wash and full-name rename.
    static void names(MainComponent& main, const juce::File& renders)
    {
        auto& session = main.session;
        const juce::StringArray wanted { "Violins I Legato", "Violins I Staccato", "Violins II Legato", "Violins II Staccato",
                                         "Violas Legato", "Horns 1-2 Sustain", "Horns 3-4 Sustain", "Piano" };
        std::vector<juce::ValueTree> tracks;
        for (const auto& name : wanted)
        {
            require(session.addTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk(), "D144 fixture");
            tracks.push_back(session.selectedTrackIdentity());
        }
        main.setSize(1400, 2600);
        main.refresh();
        auto& view = main.arrangement.timelineView();
        const auto rowArea = [&](const juce::ValueTree& track)
        {
            const int row = main.arrangement.rowOfTrackIndex(indexOf(session, track));
            return main.arrangement.getLocalArea(&view, juce::Rectangle<int>(0, main.arrangement.rowTop(row), 420, main.arrangement.rowHeight(row)));
        };
        const auto headers = [&]
        {
            return main.arrangement.createComponentSnapshot(rowArea(tracks.front()).getUnion(rowArea(tracks.back())).expanded(0, 2)
                                                                .getIntersection(main.arrangement.getLocalBounds()));
        };
        const auto tip = [&](size_t i) { return main.arrangement.headerNameTooltip(main.arrangement.rowOfTrackIndex(indexOf(session, tracks[i]))); };
        main.arrangement.setTrackColumnWidth(600);
        headers();
        for (size_t i = 0; i < tracks.size(); ++i) require(tip(i).isEmpty(), "D144: a wide column shows the full names");
        main.arrangement.setTrackColumnWidth(270);
        const auto narrow = headers();
        for (size_t i = 0; i < tracks.size(); ++i)
            require(tip(i) == (wanted[static_cast<int>(i)] == "Piano" ? juce::String() : wanted[static_cast<int>(i)]),
                    "D144: a header's tooltip says a shortened name whole, and only a shortened one");
        main.arrangement.setTrackColumnWidth(320);
        const auto standard = headers();

        main.mixer.refresh();
        auto* strip = main.mixer.stripFor(tracks[1]);
        style::ChannelNameLabel* label = nullptr;
        for (auto* child : strip->getChildren())
            if (auto* found = dynamic_cast<style::ChannelNameLabel*>(child)) label = found;
        require(label != nullptr && label->getHeight() == 36 && label->getText() == wanted[1] && label->getTooltip().startsWith(wanted[1])
                && label->shownLines() == juce::StringArray { "Violins I", "Staccato" }, "D144: a strip shows its name over two lines in a 36 px box");
        label->showEditor();
        require(label->getCurrentTextEditor()->getText() == wanted[1], "D144: renaming a strip edits the full name");
        const auto editing = strip->createComponentSnapshot(strip->getLocalBounds());
        label->hideEditor(true);
        require(session.trackName(tracks[1]) == wanted[1], "D144: cancelling the rename keeps the full name");

        const auto wash = [](const juce::String& name, const juce::StringArray& shown, const juce::String& query)
        {
            juce::String out;
            for (const auto& s : trackFilter::spans(name, shown, trackFilter::normalised(query))) out << s.start << "+" << s.length << " ";
            return out.trim();
        };
        require(wash("Violins I Legato", { "Vln. I Leg." }, "leg") == "7+3" && wash("Violins I Legato", { "Vln. I Leg." }, "violins") == "0+11"
                && wash("Violins I Legato", { "Violins I", "Legato" }, "Legato") == "0+0 0+6"
                && wash("Violins I Legato", { "Violins I", "Legato" }, "i leg") == "0+9 0+6"
                && wash("Piano", { "Piano" }, "x") == "0+0", "D144: the search washes the match, or the whole name once the match is cut");
        const auto pointed = hoverControls(main, tracks, headers);
        if (renders == juce::File()) return;
        const auto write = [&](const juce::Image& image, const juce::String& file)
        {
            renders.createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream stream(renders.getChildFile(file));
            stream.setPosition(0); stream.truncate();
            require(png.writeImageToStream(image, stream), file.toRawUTF8());
        };
        write(narrow, "track-names-headers.png");
        write(standard, "track-names-headers-320.png");
        write(pointed, "track-header-hover.png");
        write(editing, "track-names-rename.png");
        auto* first = main.mixer.stripFor(tracks.front());
        auto* last = main.mixer.stripFor(tracks.back());
        const auto strips = main.mixer.getLocalArea(first->getParentComponent(), first->getBounds().getUnion(last->getBounds()));
        write(main.mixer.createComponentSnapshot(strips.getIntersection(main.mixer.getLocalBounds())), "track-names-mixer.png");
        main.mixer.setSearchText("leg");
        write(main.mixer.createComponentSnapshot(main.mixer.getLocalBounds().withWidth(600)), "track-names-search.png");
        main.mixer.setSearchText({});
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        model(directory);
        window(directory, renders);
    }
};
}
