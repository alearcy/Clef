#pragma once
#include "MainComponent.h"
#include "PluginPicker.h"
#include "ColourPicker.h"
#include "SidechainHeader.h"
#include "QuarantineChecks.h"
#include "ChordLane.h"
#include "ChordEditor.h"
#include "ChordWriteDialog.h"
#include "TransposeLane.h"
#include "StartupChooser.h"

namespace composer
{
// UI10: real-component renders for the library files no other check renders: the call-out's plugin
// picker, the colour picker, the range overlay and the plugin window's sidechain header.
// `ProjectSessionTests --library-snapshots <folder>` writes them; nothing is asserted beyond the files.
struct LibrarySnapshotChecks
{
    static void write(const juce::Image& image, const juce::File& folder, const char* name)
    {
        folder.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(folder.getChildFile(name));
        stream.setPosition(0); stream.truncate();
        if (!png.writeImageToStream(image, stream)) throw std::runtime_error(name);
    }
    // The component on the surface its host gives it, with the call-out's divider edge when asked.
    static juce::Image on(juce::Component& view, juce::Colour surface, bool edge)
    {
        juce::Image image(juce::Image::ARGB, view.getWidth() + 2, view.getHeight() + 2, true);
        juce::Graphics g(image);
        g.fillAll(surface);
        if (edge) { g.setColour(palette::divider); g.drawRect(image.getBounds(), 1); }
        g.drawImageAt(view.createComponentSnapshot(view.getLocalBounds()), 1, 1);
        return image;
    }
    static void checkRecovery(const juce::File& directory, const juce::File& snapshots)
    {
        const auto require = [](bool condition, const char* message) { if (!condition) throw std::runtime_error(message); };
        MainComponent main(directory.getChildFile("RecoveryUI"));
        main.setSize(1040, 740);
        auto& session = main.session;
        const auto makeCopy = [&](const juce::String& id, const juce::File& original, const char* extension)
        {
            const auto copy = session.recoveryDirectory().getChildFile("Session-" + id)
                .getChildFile(juce::String("Checkpoint-000000000001") + extension);
            if (copy.getParentDirectory().createDirectory().failed() || session.save(copy).failed())
                throw std::runtime_error("Could not seed a recovery copy");
            juce::XmlElement metadata("RECOVERY");
            if (original != juce::File()) metadata.setAttribute("original", original.getFullPathName());
            if (!metadata.writeTo(copy.getChildFile("Recovery.xml"))) throw std::runtime_error("Could not write recovery details");
            return copy;
        };
        const auto saved = makeCopy("saved", juce::File("/Users/Composer/Documents/String quartet.composer"), ".composer");
        juce::XmlElement missing("INPUT");
        missing.setAttribute("name", "Room microphones");
        require(missing.writeTo(saved.getChildFile("Capture-unknown.xml")), "Seed the interrupted recording details");
        const auto untitled = makeCopy("untitled", {}, ".clefproject");
        session.setStartupMode(ProjectSession::StartupMode::empty);
        session.markStartupLoad(untitled);
        if (session.newComposition(false).failed()) throw std::runtime_error("Reset the active session");
        main.startup();
        require(main.chooserView && main.chooserView->isRecovery(), "Recovery comes before the configured startup mode");
        require(main.chooserView->selectedFile() == saved, "An interrupted recovery open is not preselected");
        require(main.commands.enabled(command::openRecoveryCopy) && main.commands.enabled(command::discardRecoveryCopy)
            && main.commands.enabled(command::continueStartup) && !main.commands.enabled(command::save), "Recovery commands are scoped to the chooser");
        const auto matches = main.commands.search("recovery copy");
        require(std::find(matches.begin(), matches.end(), command::openRecoveryCopy) != matches.end(), "Recovery action is discoverable");
        if (snapshots != juce::File())
            write(main.chooserView->createComponentSnapshot(main.chooserView->getLocalBounds()), snapshots, "session-recovery.png");

        require(main.commands.invoke(command::continueStartup) && !main.chooserView, "Continue honors start empty");
        require(recovery::available(session.recoveryDirectory()).size() == 2, "Continue keeps both copies");
        main.startup();
        require(main.commands.invoke(command::openRecoveryCopy), "Open the selected recovery through the registry");
        for (int i = 0; i < 400 && main.loadingView; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        require(!main.loadingView && !main.chooserView && session.isModified() && session.file() == juce::File(),
                "Open recovery into an unsaved session");
        require(recovery::available(session.recoveryDirectory()).size() == 2, "Opening keeps both copies");
        session.retireRecovery();
        require(recovery::available(session.recoveryDirectory()).size() == 1, "Only the active recovery was retired");
        require(session.newComposition(false).wasOk(), "Close the working copy");
        main.startup();
        const auto respondToDiscard = [&](int response)
        {
            require(main.commands.invoke(command::discardRecoveryCopy), "Discard is available for the selected copy");
            style::NoticeBox* alert = nullptr;
            for (auto* child : main.chooserView->getChildren())
                if (auto* box = dynamic_cast<style::NoticeBox*>(child)) alert = box;
            require(alert != nullptr, "Discard asks for confirmation");
            require(alert->keyPressed(juce::KeyPress(response == 1 ? juce::KeyPress::returnKey : juce::KeyPress::escapeKey)),
                    "The recovery question handles the response");
            juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        };
        respondToDiscard(0);
        require(recovery::available(session.recoveryDirectory()).size() == 1, "Cancel keeps the selected copy");
        respondToDiscard(1);
        require(recovery::available(session.recoveryDirectory()).empty() && !main.chooserView, "Discard removes the selected copy");
    }
    static void run(const juce::File& directory, const juce::File& folder)
    {
        MainComponent main(directory.getChildFile("LibrarySnapshots"));
        auto& session = main.session;
        {
            const auto song = directory.getChildFile("String quartet.clefproject");
            if (session.save(song).failed()) throw std::runtime_error("Could not seed the startup chooser");
            main.setSize(1240, 864);
            main.showStartupChooser({});
            write(main.chooserView->createComponentSnapshot(main.chooserView->getLocalBounds()), folder, "startup-chooser.png");
            main.chooserView.reset();
        }
        {
            // D67: the monitor's states, left to right: Auto live, Auto idle, On, Off, recording, disabled. x4.
            using Button = style::TrackStateButton;
            struct State { bool on, automatic, enabled; };
            const State states[] { {true, true, true}, {false, true, true}, {true, false, true}, {false, false, true},
                                   {true, false, true}, {false, true, false} };
            constexpr int scale = 4, w = 22, h = 20, gap = 8;
            juce::Image image(juce::Image::ARGB, (w * scale + gap) * 6 + gap, h * scale + 2 * gap, true);
            juce::Graphics g(image);
            g.fillAll(palette::surface);
            int x = gap;
            for (const auto& state : states)
            {
                Button button(Button::Kind::monitor);
                button.setSize(w, h);
                button.setToggleState(state.on, juce::dontSendNotification);
                button.setMonitorMark(state.automatic ? Button::MonitorMark::automatic : Button::MonitorMark::manual);
                button.setEnabled(state.enabled);
                g.drawImageAt(button.createComponentSnapshot(button.getLocalBounds(), true, static_cast<float>(scale)), x, gap);
                x += w * scale + gap;
            }
            write(image, folder, "monitor-states.png");
        }
        {
            // D06.1: the chord lane with the mockup's progression and a selected chord, and the chord editor.
            session.setChordLaneShown(true);
            const auto add = [&session](double start, double end, const char* name) { session.addChord(start, end, *chord::parse(name)); };
            add(0, 8, "C"); add(8, 12, "Am7"); add(12, 16, "Dm9"); add(16, 20, "G7sus4"); add(20, 24, "G7");
            add(24, 32, "Cmaj7/E"); add(32, 40, "Am"); add(40, 44, "E7(b9)"); add(44, 48, "Am");
            session.addScaleChange(32, { 9, chord::Mode::harmonicMinor });
            // D06.2: Play via the first track, as on board 1.
            session.setChordPlayVia(session.trackIdentity(0));
            ChordLane lane(session, 15);
            lane.setLookAndFeel(&main.getLookAndFeel());
            lane.setSize(1040, lane.totalHeight());
            lane.setView(300, 0);
            lane.select({ 3 });
            write(on(lane, palette::background, false), folder, "chord-lane.png");
            lane.setLookAndFeel(nullptr);
            {
                // D06.2: Write chords to track with board 3's progression and settings.
                auto settings = session.chordWriteSettings();
                settings.spread = chord::Spread::drop2;
                settings.separateBass = true;
                session.setChordWriteSettings(settings);
                std::vector<chord::Event> chosen;
                for (const auto& e : session.chords()) if (e.id >= 3 && e.id <= 5) chosen.push_back(e);
                ChordWritePanel panel(session, session.trackIdentity(0), chosen);
                panel.setLookAndFeel(&main.getLookAndFeel());
                write(on(panel, palette::surface, true), folder, "chord-write-dialog.png");
                panel.setLookAndFeel(nullptr);
                session.setChordWriteSettings({});
            }
            ChordEditor editor(session, *chord::parse("G7(b9)/B"), {}, juce::String::fromUTF8("Chord · bar 5"));
            editor.setLookAndFeel(&main.getLookAndFeel());
            write(on(editor, palette::surface, true), folder, "chord-editor.png");
            editor.setLookAndFeel(nullptr);
        }
        {
            // D78 board 1: the chord lane (sounding names, scale row) over the Transpose lane, 0 / +3 (selected) / +1;
            // board 2's call-out; board 3's badge.
            ProjectSession s(directory.getChildFile("LibrarySnapshotsTranspose"));
            s.setChordLaneShown(true);
            s.setTransposeLaneShown(true);
            const auto add = [&s](double start, double end, const char* name) { s.addChord(start, end, *chord::parse(name)); };
            add(0, 8, "C"); add(8, 16, "Am"); add(16, 24, "F"); add(24, 32, "G7"); add(32, 40, "C"); add(40, 47, "F");
            int selected = 0;
            s.addTransposition(0, 0); s.addTransposition(16, 3, &selected); s.addTransposition(32, 1);
            ChordLane chords(s, 19);
            TransposeLane lane(s, 19);
            for (juce::Component* c : { static_cast<juce::Component*>(&chords), static_cast<juce::Component*>(&lane) })
                c->setLookAndFeel(&main.getLookAndFeel());
            chords.setSize(1240, chords.totalHeight());
            chords.setView(320, 0);
            lane.setSize(1240, lane.totalHeight());
            lane.setView(320, 0);
            lane.select({ selected });
            juce::Image image(juce::Image::ARGB, 1242, chords.getHeight() + lane.getHeight() + 4, true);
            {
                juce::Graphics g(image);
                g.fillAll(palette::background);
                g.drawImageAt(chords.createComponentSnapshot(chords.getLocalBounds()), 1, 1);
                g.drawImageAt(lane.createComponentSnapshot(lane.getLocalBounds()), 1, chords.getHeight() + 3);
            }
            write(image, folder, "transpose-lane.png");
            const auto event = s.transpositions()[1];
            auto editor = TransposeLane::makeEditor(s, event, 5);
            editor->setLookAndFeel(&main.getLookAndFeel());
            write(on(*editor, palette::surface, true), folder, "transpose-editor.png");
            editor->setLookAndFeel(nullptr);
            chords.setLookAndFeel(nullptr);
            lane.setLookAndFeel(nullptr);
        }
        {
            // D102: the MIDI functions drawer beside the keybed, a Quantize preview pending; then collapsed.
            MainComponent host(directory.getChildFile("LibrarySnapshotsFunctions"));
            host.setSize(1500, 900);
            auto& s = host.session;
            s.setMidiFunctionSettings({});
            s.selectPart(s.parts().front().identity);
            std::vector<juce::ValueTree> added;
            s.addNotes({ { 0.05, 1.5, 64, 96 }, { 1.58, 0.4, 62, 70 }, { 2.03, 1, 60, 84 }, { 2.94, 1, 62, 78 }, { 4.1, 2, 64, 100 },
                         { 0, 4, 48, 80 }, { 0, 4, 55, 80 }, { 4, 4, 53, 80 }, { 4, 4, 57, 80 } }, added);
            host.editorOpen = true;
            MidiFunctionsDrawer::Settings settings;
            settings.quantize.strength = 0.8;
            settings.quantize.deadZone = 0.1;
            host.functionsDrawer.setSettings(settings);
            host.refresh();
            host.resized();
            host.roll.fitHeight();
            host.roll.setSelectedNotes({ added.begin(), added.begin() + 5 });
            host.previewFunction(ProjectSession::MidiFunction::quantize);
            const auto area = host.functionsDrawer.getBounds().withTop(host.rollScaleButton.getY() - 8)
                                  .withRight(host.closeEditorButton.getRight() + 8).withBottom(host.roll.getBottom());
            write(host.createComponentSnapshot(area), folder, "midi-functions.png");

            {
                // D78 revision: the roll's Transpose row above the articulations, 0 then +3 from beat 2.
                s.addTransposition(2, 3);
                host.refresh();
                host.resized();
                const auto top = host.roll.getBounds().withHeight(host.roll.noteTop() + 60);
                write(host.createComponentSnapshot(top), folder, "piano-roll-transpose.png");
                s.resetTransposition();
                host.refresh();
            }
            host.cancelFunctionPreview();
            settings.open = { true, true, true, true, true, true, true };
            settings.humanize.timingMs = 100;
            settings.noteOperator.curve = 60; settings.noteOperator.count = 6; settings.noteOperator.velocityEnd = 0.6;
            settings.transpose.inScale = true;
            {
                MidiFunctionsDrawer every;
                every.setLookAndFeel(&host.getLookAndFeel());
                every.setSettings(settings);
                every.setTarget("All notes of 3 parts", true);
                every.setScaleReadout("3 of 14 notes outside the scale");
                every.setSize(MidiFunctionsDrawer::expandedWidth, 1450);
                write(every.createComponentSnapshot(every.getLocalBounds()), folder, "midi-functions-sections.png");
                every.setLookAndFeel(nullptr);
            }
            // D103: step input on (started directly: no MIDI device here), a dotted eighth after a chord and a rest.
            host.stepInput.settings = {};
            host.stepInput.settings.feel = grid::Feel::dotted;
            host.stepInput.start(2);
            host.stepInput.note({ true, 60, 90 }); host.stepInput.note({ true, 64, 90 }); host.stepInput.note({ true, 67, 90 });
            host.stepInput.note({ false, 60, 0 }); host.stepInput.note({ false, 64, 0 }); host.stepInput.note({ false, 67, 0 });
            host.stepInput.rest();
            host.refresh();
            host.resized();
            host.showStatus(host.stepStatus());
            write(host.createComponentSnapshot(area.withBottom(host.getHeight())), folder, "step-input.png");
            host.stepInput.stop();
            host.refresh();
            host.resized();
            host.commands.invoke(command::midiFunctions);
            write(host.createComponentSnapshot(area.withWidth(500)), folder, "midi-functions-collapsed.png");
            host.commands.invoke(command::midiFunctions);
            const auto part = s.selectedPart();
            if (s.addControllerLane(part, 1).failed()
                || s.setControllerPoints(part, 1, { { 0.0, 40 }, { 1.0, 98 }, { 2.0, 55 }, { 3.0, 78 } }).failed())
                throw std::runtime_error("MIDI editor controller fixture");
            host.functionsDrawer.setSettings(settings);
            host.setSize(1600, 1080);
            host.refresh();
            host.resized();
            host.roll.fitHeight();
            write(host.createComponentSnapshot(host.getLocalBounds()), folder, "ui17-editor.png");
            s.setMidiFunctionSettings({});
        }
        {
            // D06.3: board 4 — the piano roll with the chord band, scale rows, an out-of-chord pair, the
            // Selection readout and the chips; then a build in progress and the scale fold.
            MainComponent rollHost(directory.getChildFile("LibrarySnapshotsRoll"));
            rollHost.setSize(1900, 980);
            auto& s = rollHost.session;
            s.setChordLaneShown(true);
            const auto add = [&s](double start, double end, const char* name) { s.addChord(start, end, *chord::parse(name)); };
            add(0, 4, "Dm9"); add(4, 8, "G7sus4"); add(8, 12, "G7"); add(12, 16, "Cmaj7/E");
            s.selectPart(s.parts().front().identity);
            std::vector<juce::ValueTree> added;
            const std::vector<NoteValue> notes {
                { 0, 4, 50, 90 }, { 0, 4, 53, 90 }, { 0, 4, 57, 90 }, { 0, 4, 60, 90 }, { 0, 4, 64, 90 },
                { 4, 4, 55, 90 }, { 4, 4, 60, 90 }, { 4, 4, 62, 90 }, { 4, 4, 65, 90 },
                { 8, 4, 55, 90 }, { 8, 4, 59, 90 }, { 8, 4, 62, 90 }, { 8, 2, 65, 90 }, { 10, 2, 64, 90 }, { 10, 2, 66, 90 },
                { 12, 4, 52, 90 }, { 12, 4, 55, 90 }, { 12, 4, 59, 90 }, { 12, 4, 60, 90 }, { 14, 2, 48, 90 } };
            s.addNotes(notes, added);
            rollHost.editorOpen = true;
            rollHost.refresh();
            auto& roll = rollHost.roll;
            roll.fitHeight();
            roll.setSelectedNotes({ added.begin(), added.begin() + 5 });
            const auto band = [&rollHost](const juce::Rectangle<int>& area) { return rollHost.createComponentSnapshot(area); };
            const auto rollArea = roll.getBounds().withTop(rollHost.rollScaleButton.getY() - 8)
                                      .withRight(rollHost.closeEditorButton.getRight() + 8).withBottom(roll.getY() + 420);
            write(band(rollArea), folder, "piano-roll-harmony.png");
            // D155: the switch above the keybed, off, over an open and a hidden articulation block.
            rollHost.commands.invoke(command::toggleNotePreview);
            const auto keysArea = roll.keybedBounds() + roll.getPosition();
            const auto previewArea = keysArea.withTop(keysArea.getY() - 52).withWidth(440).withHeight(264);
            write(band(previewArea), folder, "note-preview-off.png");
            rollHost.commands.invoke(command::toggleNotePreview);
            write(band(previewArea), folder, "note-preview-on.png");
            juce::Component* canvas = nullptr;
            for (auto* child : roll.getChildren())
                if (auto* viewport = dynamic_cast<juce::Viewport*>(child)) canvas = viewport->getViewedComponent();
            if (canvas != nullptr)
            {
                roll.setSelectedNotes({});
                const auto source = roll.noteBounds({ 14, 2, 48, 90 }).getCentre();
                const auto event = [canvas](juce::Point<float> p, int mods)
                {
                    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
                        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 1.0f, 0, 0, 0, 0,
                        canvas, canvas, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false);
                };
                const int ctrl = juce::ModifierKeys::ctrlModifier;
                canvas->mouseDown(event(source, ctrl));
                canvas->mouseDrag(event({ source.x, roll.noteBounds({ 14, 2, 59, 90 }).getCentreY() }, ctrl));
                write(band(rollArea), folder, "piano-roll-build.png");
                roll.cancelGesture();
                canvas->mouseUp(event(source, ctrl));
            }
            rollHost.commands.invoke(command::foldToScale);
            write(band(rollArea), folder, "piano-roll-fold.png");
        }
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<quarantineFixture::Gain>(d); };
        juce::PluginDescription base;
        MonitorGainEffect().fillInPluginDescription(base);
        const std::pair<const char*, const char*> effects[] { { "Pro-Q 3", "FabFilter" }, { "Pro-C 2", "FabFilter" }, { "Saturn 2", "FabFilter" },
            { "Valhalla Room", "Valhalla DSP" }, { "Valhalla VintageVerb", "Valhalla DSP" }, { "Altiverb 8", "Audio Ease" }, { "Seventh Heaven", "LiquidSonics" } };
        int uid = 0x1B00;
        juce::PluginDescription first;
        for (const auto& [name, maker] : effects)
        {
            auto d = base;
            d.name = name; d.manufacturerName = maker; d.category = "Fx"; d.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST3/" + juce::String(name) + ".vst3";
            d.uniqueId = d.deprecatedUid = ++uid;
            engine.getPluginManager().knownPluginList.addType(d);
            if (first.name.isEmpty()) first = d;
        }
        if (session.newComposition().failed()) throw std::runtime_error("library snapshots: fixture");
        const auto track = session.selectedTrackIdentity();

        {
            PluginPicker picker(session, "Add audio effect", session.effects(), "Audio effects", {}, "Add", [](const juce::PluginDescription&) {});
            picker.setLookAndFeel(&main.look);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
            write(on(picker, palette::surface, true), folder, "callout-plugin-picker.png");
            picker.setLookAndFeel(nullptr);
        }
        {
            ColourPicker picker("Track", juce::Colour(0xff4a6ba8));
            picker.setLookAndFeel(&main.look);
            picker.setSize(320, 400);
            write(on(picker, palette::background, false), folder, "colour-picker.png");
            picker.setLookAndFeel(nullptr);
        }
        {
            juce::Image image(juce::Image::ARGB, 360, 96, true);
            juce::Graphics g(image);
            g.fillAll(palette::canvas);
            style::paintRangeOverlay(g, { 16.0f, 16.0f, 150.0f, 64.0f }, true);
            style::paintRangeOverlay(g, { 194.0f, 16.0f, 150.0f, 64.0f }, false);
            write(image, folder, "range-overlay.png");
        }
        if (session.loadEffect(first, track, -1).wasOk())
            for (auto* hosted : tracktion::getAudioTracks(*engine.getActiveEdits().getEdits()[0]))
                for (auto* plugin : hosted->pluginList)
                    if (dynamic_cast<tracktion::ExternalPlugin*>(plugin) != nullptr)
                    {
                        SidechainHeader header(session, plugin->state, [] {});
                        header.setLookAndFeel(&main.look);
                        header.setSize(420, 28);
                        write(on(header, palette::background, false), folder, "plugin-window-header.png");
                        header.setLookAndFeel(nullptr);
                    }
        engine.getPluginManager().createPluginInstance = {};
    }
};
}
