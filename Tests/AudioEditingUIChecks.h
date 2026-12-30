#pragma once
#include "MainComponent.h"
#include "AudioImportViews.h"
#include "AudioEditingChecks.h"

namespace composer
{
// D05 in the real window: audio parts in the arrangement (waveform, stereo, selection, missing), the left
// trim, Finder and Browser drops with their ghosts and refusals, the pending import and its call-out, the
// missing-audio notice, the Browser's Audio segment, the part menu, keys and commands; and the
// real-component snapshots compared with the approved boards.
struct AudioEditingUIChecks
{
    static juce::MouseEvent event(juce::Component& target, juce::Point<float> point, juce::ModifierKeys mods, int clicks = 1)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods, 1.0f, 0, 0, 0, 0,
                                &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), clicks, false);
    }
    static void settle(MainComponent& main)
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 20000;
        while (main.session.importing() && juce::Time::getMillisecondCounterHiRes() < until)
        {
            main.updateAudioImport();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        }
        require(!main.session.importing(), "D05 UI: the import completes");
        main.refresh();
    }
    static void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
    // Paints once so every visible waveform starts loading, then waits for them.
    static void loadWaveforms(MainComponent& main)
    {
        main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds());
        for (int i = 0; i < 300 && !main.arrangement.audioThumbnailsReady(); ++i) pump(10);
    }
    static void write(const juce::Image& image, const juce::File& file)
    {
        juce::PNGImageFormat png;
        file.deleteFile();
        juce::FileOutputStream stream(file);
        require(stream.openedOk() && png.writeImageToStream(image, stream), "D05 UI: snapshot written");
    }
    static int indexOf(ProjectSession& session, const juce::ValueTree& track)
    {
        for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == track) return i;
        return -1;
    }
    static std::vector<PartInfo> audioOn(ProjectSession& session, const juce::ValueTree& track)
    {
        std::vector<PartInfo> result;
        for (const auto& part : session.parts()) if (part.audio && session.trackIdentity(part.track) == track) result.push_back(part);
        return result;
    }
    // The timeline area of the given rows, in the arrangement's coordinates.
    static juce::Rectangle<int> rowsArea(MainComponent& main, const std::vector<juce::ValueTree>& tracks, int width = 1240)
    {
        auto& view = main.arrangement.timelineView();
        juce::Rectangle<int> area;
        for (const auto& track : tracks)
        {
            const int row = main.arrangement.rowOfTrackIndex(indexOf(main.session, track));
            const auto r = main.arrangement.getLocalArea(&view, juce::Rectangle<int>(0, main.arrangement.rowTop(row), width, main.arrangement.rowHeight(row)));
            area = area.isEmpty() ? r : area.getUnion(r);
        }
        return area.getIntersection(main.arrangement.getLocalBounds());
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("UISources");
        sources.getChildFile("Scene 12").createDirectory();
        const auto temp = AudioEditingChecks::writeWave(sources.getChildFile("Scene 12/Temp mix v3.wav"), 48000, 2, 12.0, 0.6f);
        const auto bounce = AudioEditingChecks::writeWave(sources.getChildFile("Scene 12/Strings bounce.wav"), 48000, 2, 6.0, 0.5f);
        const auto cello = AudioEditingChecks::writeWave(sources.getChildFile("Scene 12/Cello take 3.wav"), 48000, 1, 9.0, 0.7f);
        const auto room = AudioEditingChecks::writeWave(sources.getChildFile("Room take 2.wav"), 48000, 2, 8.0, 0.4f);
        const auto horn = AudioEditingChecks::writeFlac(sources.getChildFile("Scene 12/Horn ref.flac"), 44100, 9.0);
        const auto big = AudioEditingChecks::writeWave(sources.getChildFile("Long cue.wav"), 48000, 2, 120.0, 0.3f);

        MainComponent main(directory.getChildFile("AudioEditingUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D05 UI fixture");
        const auto strings = session.trackIdentity(0);
        require(session.renameTrack(strings, "Strings").wasOk(), "D05 UI: Strings");
        require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), juce::String::fromUTF8("Temp — Scene 12")).wasOk(), "D05 UI: Temp");
        const auto tempTrack = session.selectedTrackIdentity();
        require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Solo cello").wasOk(), "D05 UI: cello");
        const auto celloTrack = session.selectedTrackIdentity();
        require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Room mics").wasOk(), "D05 UI: room");
        const auto roomTrack = session.selectedTrackIdentity();
        require(session.addFxTrack().wasOk(), "D05 UI: an FX track");
        const auto fxTrack = session.selectedTrackIdentity();
        require(session.setTrackColour(tempTrack, juce::Colour(0xff6e9ab8)).wasOk() && session.setTrackColour(celloTrack, juce::Colour(0xffa8703a)).wasOk()
                && session.setTrackColour(roomTrack, juce::Colour(0xff5e8f62)).wasOk(), "D05 UI: track colours");
        require(session.setTrackHeights({ { tempTrack, trackHeight::presets[3] }, { strings, 56 }, { celloTrack, 56 }, { roomTrack, 56 } }).wasOk(),
                "D05 UI: heights");
        main.refresh();

        // ---- Imports through the window: the target track, at the beat, one undo step each ----
        main.importAudioFiles({ temp }, tempTrack, 0);
        settle(main);
        main.importAudioFiles({ bounce }, strings, 20);
        settle(main);
        main.importAudioFiles({ cello }, celloTrack, 4);
        settle(main);
        main.importAudioFiles({ room }, roomTrack, 2);
        settle(main);
        require(audioOn(session, tempTrack).size() == 1 && audioOn(session, strings).size() == 1 && audioOn(session, celloTrack).size() == 1
                && audioOn(session, roomTrack).size() == 1, "D05 UI: one part on each target, the MIDI track included");
        const auto celloPart = audioOn(session, celloTrack).front();
        require(session.splitParts({ celloPart.identity }, { 12.0 }, false).wasOk() && audioOn(session, celloTrack).size() == 2, "D05 UI: split the cello");
        // The room take goes missing.
        require(session.audioPart(audioOn(session, roomTrack).front().identity)->file.deleteFile(), "D05 UI: delete the room take");
        juce::Thread::sleep(510); // the arrangement checks a file's presence at most twice a second
        main.refresh();
        require(audioOn(session, roomTrack).front().missing, "D05 UI: the room part is drawn missing");

        auto& timeline = main.arrangement.timelineView();
        const auto partRect = [&](const PartInfo& part) { return main.arrangement.partBounds(part); };

        // ---- The part menu: the arrangement's actions; double-click opens the D73 audio editor ----
        const auto bouncePart = audioOn(session, strings).front();
        {
            const auto menu = main.arrangement.partMenu(bouncePart.identity);
            juce::StringArray rows;
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (!it.getItem().isSeparator) rows.add(it.getItem().text);
            require(rows == juce::StringArray { "Copy", "Rename Part...", "Duplicate", "Mute Part", "Split at Playhead", "Glue Parts", // D106, D79
                                                juce::String::fromUTF8("Bounce in Place\xe2\x80\xa6"), "Bounce in Place Again", "Delete", "Show in Browser", // D82
                                                "Edit with ARA Plugin", "Render ARA to Audio", "Remove ARA", // D87
                                                "Fade In to Playhead", "Fade Out from Playhead", "Crossfade Selected Parts", "Remove Fades",
                                                "Fade In Shape", "Fade Out Shape", "Crossfade Shape", "Reset Stretch", "Stretch Mode", // D75
                                                juce::String::fromUTF8("Quantize Audio…"), "Reset Warp", "Guide Part", // D73
                                                "Reverse", juce::String::fromUTF8("Normalise…"), "Reset Part Gain", juce::String::fromUTF8("Part Gain…"), "Reset Gain Curve", // D77
                                                juce::String::fromUTF8("Strip Silence…"), juce::String::fromUTF8("Separate Stems…"), // D146
                                                juce::String::fromUTF8("Transcribe to MIDI…"), juce::String::fromUTF8("Orchestrate…"), "Paste" }, // D131
                    "D05 UI: an audio part's menu: Copy, Rename, Duplicate, Delete, Show in Browser, the D87 ARA rows, the D70 fade rows, the D71 Reset Stretch, the D73 rows, the D72 and D77 rows, D146 Separate Stems, D131 Transcribe to MIDI, Paste");
            main.arrangement.performPartAction(Arrangement::showInBrowserAction, bouncePart.identity, strings, 0);
            require(main.browser.isVisible() && main.browser.segment() == Browser::audio
                        && main.browser.audioFiles().selectedFiles() == juce::Array<juce::File> { session.audioPart(bouncePart.identity)->file },
                    "Show in Browser opens Browser on Audio tab and selects the part's file");
            main.commands.invoke(command::showBrowser);
            // D131: choosing the row reaches the command registry.
            const auto previousCommand = main.arrangement.onCommand;
            int invoked = 0;
            main.arrangement.onCommand = [&invoked](int id) { invoked = id; };
            main.arrangement.performPartAction(command::transcribeToMidi, bouncePart.identity, {}, bouncePart.start);
            require(invoked == command::transcribeToMidi, "D131 UI: the part menu row runs Transcribe to MIDI");
            main.arrangement.performPartAction(command::separateStems, bouncePart.identity, {}, bouncePart.start);
            require(invoked == command::separateStems, "D146 UI: the part menu row runs Separate Stems");
            main.arrangement.onCommand = previousCommand;
        }
        int opened = 0;
        const auto previousOpen = main.arrangement.onOpenEditor;
        main.arrangement.onOpenEditor = [&opened] { ++opened; };
        timeline.mouseDoubleClick(event(timeline, partRect(bouncePart).getCentre(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 2));
        require(opened == 1 && session.selectedArrangementParts() == std::vector<juce::ValueTree> { bouncePart.identity },
                "D05 UI: double-clicking an audio part selects it and opens its editor (D73)");
        main.arrangement.onOpenEditor = previousOpen;

        // ---- Keys act on the selected audio part ----
        timeline.mouseDown(event(timeline, partRect(bouncePart).getCentre(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        timeline.mouseUp(event(timeline, partRect(bouncePart).getCentre(), {}));
        require(main.commands.enabled(command::duplicate) && main.commands.enabled(command::renamePart), "D05 UI: part commands are available for an audio part");
        require(timeline.keyPressed(juce::KeyPress('D', juce::ModifierKeys::commandModifier, 0)) && audioOn(session, strings).size() == 2,
                "D05 UI: Cmd-D duplicates the audio part");
        require(timeline.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey)) && audioOn(session, strings).size() == 1
                && session.musicalTrackCount() >= 5, "D05 UI: Backspace deletes the audio part, not its track");
        main.refresh();

        // ---- Snapshot 1: audio parts in the arrangement, the first cello piece selected ----
        const auto firstCello = audioOn(session, celloTrack).front();
        require(session.selectPart(firstCello.identity), "D05 UI: select a cello piece");
        main.refresh();
        if (renders != juce::File())
        {
            renders.createDirectory();
            loadWaveforms(main);
            write(main.arrangement.createComponentSnapshot(rowsArea(main, { strings, tempTrack, celloTrack, roomTrack }).expanded(0, 2)),
                  renders.getChildFile("audio-parts.png"));
        }

        // ---- The left trim: the readout and the cut-away audio while dragging; one undo step ----
        {
            const auto piece = audioOn(session, celloTrack)[1];
            const auto before = *session.audioPart(piece.identity);
            const auto rect = partRect(piece);
            const juce::Point<float> edge { rect.getX() + 2.0f, rect.getCentreY() };
            require(main.arrangement.audioTrimBandAt(edge) && !main.arrangement.audioTrimBandAt({ rect.getCentreX(), rect.getCentreY() }),
                    "D05 UI: the left 6 px of an audio part are its trim band");
            timeline.mouseDown(event(timeline, edge, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            timeline.mouseDrag(event(timeline, edge.translated(static_cast<float>(main.arrangement.timelineScale() * 2.0), 0), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            require(main.arrangement.trimmingAudioPart() == piece.identity && main.arrangement.audioTrimPreview() > piece.start, "D05 UI: the trim previews a later start");
            if (renders != juce::File())
            {
                loadWaveforms(main);
                write(main.arrangement.createComponentSnapshot(rowsArea(main, { celloTrack }).expanded(0, 24)), renders.getChildFile("audio-trim.png"));
            }
            require(main.arrangement.audioTrimReadout().startsWith("Start ") && main.arrangement.audioTrimReadout().contains("offset +"), "D05 UI: the readout gives the start and the offset");
            timeline.mouseUp(event(timeline, edge.translated(static_cast<float>(main.arrangement.timelineScale() * 2.0), 0), {}));
            const auto after = *session.audioPart(piece.identity);
            require(after.offsetSeconds > before.offsetSeconds && std::abs(after.startSeconds + after.lengthSeconds - before.startSeconds - before.lengthSeconds) < 1.0e-6,
                    "D05 UI: the trim moved the start and the offset, the end stayed");
            require(session.undo() && std::abs(session.audioPart(piece.identity)->offsetSeconds - before.offsetSeconds) < 1.0e-9, "D05 UI: one undo restores the trim");
            main.refresh();
        }

        // ---- MIDI left-edge trim: same 6 px left band, live preview + readout, non-destructive hide/reveal ----
        {
            const auto midiParts = [&]
            {
                std::vector<PartInfo> list;
                for (const auto& p : session.parts()) if (!p.audio && p.track == indexOf(session, strings)) list.push_back(p);
                return list;
            };
            const auto midi = midiParts().front();
            std::vector<juce::ValueTree> added;
            require(session.selectPart(midi.identity) && session.addNotes({ { 0.5, 1.0, 60, 90 }, { 4.5, 1.0, 67, 95 } }, added).wasOk(),
                    "MIDI left trim UI fixture notes");
            main.refresh();
            const auto rect = partRect(midi);
            const juce::Point<float> edge { rect.getX() + 2.0f, rect.getCentreY() };
            require(main.arrangement.audioTrimBandAt(edge) && !main.arrangement.audioTrimBandAt({ rect.getCentreX(), rect.getCentreY() }),
                    "MIDI UI: the left 6 px of a MIDI part are its trim band");
            timeline.mouseMove(event(timeline, edge, {}));
            require(timeline.getMouseCursor() == juce::MouseCursor::LeftRightResizeCursor,
                    "MIDI UI: hovering left edge shows resize cursor");
            const float dragPx = static_cast<float>(main.arrangement.timelineScale() * 2.0);
            timeline.mouseDown(event(timeline, edge, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            timeline.mouseDrag(event(timeline, edge.translated(dragPx, 0), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            require(main.arrangement.trimmingAudioPart() == midi.identity && main.arrangement.audioTrimPreview() > midi.start,
                    "MIDI UI: left trim previews a later start");
            require(main.arrangement.audioTrimReadout().startsWith("Start "), "MIDI UI: left trim shows start readout");
            (void) main.arrangement.createComponentSnapshot(rowsArea(main, { strings }).expanded(0, 24));
            timeline.mouseUp(event(timeline, edge.translated(dragPx, 0), {}));
            const auto after = midiParts().front();
            require(after.start > midi.start + 1.0 && std::abs((after.start + after.length) - (midi.start + midi.length)) < 1e-6,
                    "MIDI UI: left trim moved start and preserved end");
            require(session.notes(midi.identity).size() == 1 && session.notes(midi.identity)[0].value.pitch == 67,
                    "MIDI UI: left trim hid the earlier note non-destructively");
            // Dragging back left restores the hidden note.
            main.refresh();
            const auto trimmedRect = partRect(after);
            const juce::Point<float> trimmedEdge { trimmedRect.getX() + 2.0f, trimmedRect.getCentreY() };
            timeline.mouseDown(event(timeline, trimmedEdge, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            timeline.mouseDrag(event(timeline, trimmedEdge.translated(-dragPx, 0), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            timeline.mouseUp(event(timeline, trimmedEdge.translated(-dragPx, 0), {}));
            require(session.notes(midi.identity).size() == 2 && session.notes(midi.identity)[0].value.pitch == 60,
                    "MIDI UI: extending left edge back reveals the hidden note");
            require(session.undo() && session.undo() && session.undo(), "MIDI UI: undo restores fixture state");
            main.refresh();
        }

        // ---- Finder drops: ghosts over a track, new-track rows below, refusals ----
        auto* files = &main.arrangement.fileDropTarget();
        require(files != nullptr && files->isInterestedInFileDrag({ horn.getFullPathName() }), "D05 UI: the timeline takes Finder drops");
        {
            const auto stringsRow = main.arrangement.rowOfTrackIndex(indexOf(session, strings));
            const int y = main.arrangement.rowTop(stringsRow) + main.arrangement.rowHeight(stringsRow) / 2;
            const int x = juce::roundToInt(main.arrangement.timelineX(24.3));
            files->fileDragMove({ horn.getFullPathName(), bounce.getFullPathName(), cello.getFullPathName() }, x, y);
            const auto drop = main.arrangement.audioDropState();
            require(drop.active && drop.track == strings && drop.files == 3
                    && std::abs(drop.beat - session.snapToGrid(24.3, main.arrangement.timelineScale())) < 1.0e-9 && drop.refusal.isEmpty(),
                    "D05 UI: a drop over a track targets it at the snapped beat");
            if (renders != juce::File())
                write(main.arrangement.createComponentSnapshot(rowsArea(main, { strings }).withHeight(main.arrangement.rowHeight(stringsRow) + 2 * trackHeight::normal + 30)),
                      renders.getChildFile("audio-drop.png"));
            files->fileDragExit({});
            require(!main.arrangement.audioDropState().active, "D05 UI: leaving clears the ghosts");
            const auto fxRow = main.arrangement.rowOfTrackIndex(indexOf(session, fxTrack));
            juce::String error;
            const auto previousError = main.arrangement.onError;
            main.arrangement.onError = [&error](const juce::String& text) { error = text; };
            files->filesDropped({ horn.getFullPathName() }, x, main.arrangement.rowTop(fxRow) + 4);
            require(error == "FX tracks don't hold audio parts." && !session.importing(), "D05 UI: a drop on an FX track is refused with its reason");
            main.arrangement.onError = previousError;
        }

        // ---- D119: MIDI drops ghost like audio, and ask what else to import ----
        {
            const auto midiDrop = directory.getChildFile("DropUI.mid");
            {
                juce::MidiMessageSequence sequence;
                sequence.addEvent(juce::MidiMessage::tempoMetaEvent(1000000));
                sequence.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(90)));
                sequence.addEvent(juce::MidiMessage::noteOff(1, 60), 1920.0);
                juce::MidiFile midi;
                midi.setTicksPerQuarterNote(480);
                midi.addTrack(sequence);
                juce::FileOutputStream out(midiDrop);
                require(out.openedOk() && midi.writeTo(out, 1), "D119 UI: write the fixture");
            }
            const int x = juce::roundToInt(main.arrangement.timelineX(24.3));
            const auto fxRow = main.arrangement.rowOfTrackIndex(indexOf(session, fxTrack));
            files->fileDragMove({ midiDrop.getFullPathName() }, x, main.arrangement.rowTop(fxRow) + 4);
            require(main.arrangement.audioDropState().refusal == "FX tracks don't hold MIDI parts.", "D119 UI: an FX track refuses MIDI");
            files->fileDragMove({ midiDrop.getFullPathName(), horn.getFullPathName() }, x, main.arrangement.rowTop(fxRow) + 4);
            require(main.arrangement.audioDropState().refusal == "Drop MIDI and audio files separately.", "D119 UI: mixed drops are refused");
            files->fileDragExit({});
            const int partsBefore = static_cast<int>(session.parts().size());
            const int below = main.arrangement.rowTop(fxRow) + main.arrangement.rowHeight(fxRow) + 4 * trackHeight::normal;
            files->fileDragMove({ midiDrop.getFullPathName() }, x, below);
            require(main.arrangement.audioDropState().refusal.isEmpty(), "D119 UI: below the tracks takes MIDI");
            if (renders != juce::File())
                write(main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds()), renders.getChildFile("midi-drop.png"));
            files->filesDropped({ midiDrop.getFullPathName() }, x, below);
            auto* box = style::Dialog::frontmost();
            require(box != nullptr && static_cast<int>(session.parts().size()) == partsBefore, "D119 UI: the drop asks before importing");
            if (renders != juce::File())
                write(box->createComponentSnapshot(box->getLocalBounds()), renders.getChildFile("midi-drop-dialog.png"));
            require(box->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) && static_cast<int>(session.parts().size()) == partsBefore + 1,
                    "D119 UI: Import adds the part");
            require(session.undo(), "D119 UI: undo the import");
            main.refresh();
        }

        // ---- A long import: the pending part and its call-out; Cancel removes what it wrote ----
        {
            const int partsBefore = static_cast<int>(session.parts().size());
            ImportProgressView::showAfterMs = 0; // the fixture's files copy faster than the half second
            main.importAudioFiles({ big, horn }, tempTrack, 40);
            require(session.importing(), "D05 UI: a long import runs");
            main.arrangement.updatePendingImport();
            ImportProgressView::showAfterMs = 500.0;
            require(main.arrangement.importProgressView().isVisible() && main.arrangement.importProgressView().shown().items.size() == 2, "D05 UI: the call-out shows after half a second");
            if (renders != juce::File())
                write(main.arrangement.createComponentSnapshot(rowsArea(main, { tempTrack }).withHeight(main.arrangement.rowHeight(main.arrangement.rowOfTrackIndex(indexOf(session, tempTrack))) + 160)),
                      renders.getChildFile("audio-import-progress.png"));
            main.arrangement.importProgressView().cancelButton().onClick();
            require(!session.importing() && !main.arrangement.importProgressView().isVisible() && static_cast<int>(session.parts().size()) == partsBefore,
                    "D05 UI: Cancel stops the import and leaves nothing");
        }

        // ---- Refused files after an import ----
        {
            const auto surround = AudioEditingChecks::writeWave(sources.getChildFile("Surround stem.wav"), 48000, 6, 0.2);
            main.importAudioFiles({ horn, surround }, celloTrack, 30);
            settle(main);
            require(main.refusedCallout != nullptr, "D05 UI: the refused files show in a call-out");
            if (renders != juce::File())
            {
                RefusedFilesView view({ { "Surround stem.wav", "6 channels: only mono and stereo files import" }, { "Cue notes.pdf", "Not an audio file" } }, 3, {});
                juce::Image image(juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
                juce::Graphics g(image);
                g.fillAll(palette::surface);
                view.paintEntireComponent(g, true);
                write(image, renders.getChildFile("audio-refused.png"));
            }
            main.refusedCallout->dismiss();
            pump(20);
        }

        // ---- The missing-audio notice; Relink is a command ----
        require(main.commands.enabled(command::relinkMissingAudio) && main.commands.enabled(command::importAudio)
                && !main.commands.enabled(command::cancelAudioImport), "D05 UI: Relink is available while a file is missing; Cancel only while importing");
        main.showMissingAudioNotice();
        require(main.missingAudioNotice != nullptr && main.missingAudioNotice->content().rows.size() == 1
                && main.missingAudioNotice->content().rows[0][0] == "Room take 2.wav"
                && main.missingAudioNotice->content().rows[0][1].contains("Room mics"), "D05 UI: the notice lists the missing file, its parts and track");
        if (renders != juce::File())
            write(main.createComponentSnapshot(main.missingAudioNotice->box().expanded(8).getIntersection(main.getLocalBounds())), renders.getChildFile("audio-missing-notice.png"));
        require(main.missingAudioNotice->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)), "D05 UI: Escape closes the notice");
        pump(20);
        require(main.missingAudioNotice == nullptr, "D05 UI: the notice is gone");

        // ---- D05 refinement: the waveform zoom (board 4) ----
        {
            auto& glyph = main.arrangement.waveformZoomControl();
            require(session.waveformZoom() == 1.0 && !glyph.getToggleState() && glyph.isVisible()
                    && glyph.getTooltip().startsWith(juce::String::fromUTF8("Waveform zoom ×1")), "D05 UI: the glyph rests in secondary at x1");
            const auto corner = glyph.getBounds();
            require(corner.getWidth() >= 24 && corner.getHeight() >= 24 && corner.getWidth() == ZoomScrollBars::thickness && corner.getRight() == main.arrangement.getWidth()
                    && corner.getBottom() == main.arrangement.getHeight(), "D05 UI: the glyph fills the scroll bars' corner");
            require(main.commands.enabled(command::waveformZoomIn) && !main.commands.enabled(command::waveformZoomOut)
                    && !main.commands.enabled(command::waveformZoomReset) && main.commands.enabled(command::waveformZoom),
                    "D05 UI: at x1 only In and the call-out are available");
            loadWaveforms(main);
            {
                // A finished waveform is saved, so the next open reads it back instead of the whole file.
                const auto saved = directory.getChildFile("AudioEditingUI/Temporary/thumbnails");
                for (int i = 0; i < 100 && saved.getNumberOfChildFiles(juce::File::findFiles, "thumbnail_*.thumb") == 0; ++i) pump(10);
                require(saved.getNumberOfChildFiles(juce::File::findFiles, "thumbnail_*.thumb") > 0, "D05 UI: finished waveforms are saved in the engine's thumbnails folder");
                juce::Component target;
                const auto shown = session.audioPart(audioOn(session, tempTrack).front().identity)->file;
                const auto reopened = session.createWaveformThumbnail(shown, target);
                for (int i = 0; i < 10 && reopened->getTotalLength() <= 0; ++i) pump(10);
                require(reopened->isFullyLoaded() && reopened->getTotalLength() > 1.0,
                        "D05 UI: a reopened file draws from its saved waveform within 100 ms");
            }
            const auto rows = rowsArea(main, { tempTrack, celloTrack, roomTrack });
            const auto before = main.arrangement.createComponentSnapshot(rows);
            const auto missingBefore = main.arrangement.createComponentSnapshot(rowsArea(main, { roomTrack }));
            const bool couldUndo = session.canUndo();
            require(main.commands.invoke(command::waveformZoomIn) && session.waveformZoom() == 1.5 && glyph.getToggleState(), "D05 UI: Waveform Zoom In");
            require(main.commands.invoke(command::waveformZoomIn) && main.commands.invoke(command::waveformZoomIn) && session.waveformZoom() == 3.0
                    && glyph.getTooltip().startsWith(juce::String::fromUTF8("Waveform zoom ×3")), "D05 UI: the tooltip follows the scale");
            require(main.commands.invoke(command::waveformZoomOut) && session.waveformZoom() == 2.0, "D05 UI: Waveform Zoom Out");
            require(session.canUndo() == couldUndo, "D05 UI: the waveform zoom is no undo step");
            // The call-out: a fader on a log scale, live, reset by double-click or Option-click.
            require(main.commands.invoke(command::waveformZoom), "D05 UI: Waveform Zoom... opens the call-out");
            auto* view = main.arrangement.waveformZoomView();
            require(view != nullptr && std::abs(view->factor() - 2.0) < 1.0e-9, "D05 UI: the call-out shows the scale");
            auto& fader = view->slider();
            require(fader.isDoubleClickReturnEnabled() && fader.getDoubleClickReturnValue() == 0.0, "D05 UI: double-click and Option-click reset to x1");
            fader.setValue(2.0, juce::sendNotificationSync);
            require(session.waveformZoom() == 4.0 && glyph.getToggleState() && WaveformZoomView::text(view->factor()) == juce::String::fromUTF8("×4"),
                    "D05 UI: the fader sets the scale live; one doubling per unit of travel");
            const auto quarter = fader.getPositionOfValue(1.0) - fader.getPositionOfValue(0.0), next = fader.getPositionOfValue(2.0) - fader.getPositionOfValue(1.0);
            require(std::abs(quarter - next) < 0.5, "D05 UI: each doubling has the same travel");
            require(WaveformZoomView::text(2.5) == juce::String::fromUTF8("×2.5") && WaveformZoomView::text(16.0) == juce::String::fromUTF8("×16"),
                    "D05 UI: the readout keeps at most one decimal");
            if (renders != juce::File())
            {
                // The call-out box paints the panel behind its content; the snapshot puts it back.
                juce::Image image(juce::Image::ARGB, view->getWidth(), view->getHeight(), true);
                juce::Graphics g(image);
                g.fillAll(palette::surface);
                g.setColour(palette::divider);
                g.drawRect(image.getBounds());
                view->paintEntireComponent(g, false);
                write(image, renders.getChildFile("waveform-zoom-callout.png"));
            }
            main.arrangement.timelineView().repaint();
            const auto after = main.arrangement.createComponentSnapshot(rows);
            int changed = 0;
            for (int y = 0; y < before.getHeight(); ++y)
                for (int x = 0; x < before.getWidth(); ++x) if (before.getPixelAt(x, y) != after.getPixelAt(x, y)) ++changed;
            require(changed > 500, "D05 UI: the audio parts' waveforms are drawn larger");
            const auto missingAfter = main.arrangement.createComponentSnapshot(rowsArea(main, { roomTrack }));
            bool missingSame = true;
            for (int y = 0; y < missingBefore.getHeight() && missingSame; ++y)
                for (int x = 0; x < missingBefore.getWidth(); ++x) if (missingBefore.getPixelAt(x, y) != missingAfter.getPixelAt(x, y)) { missingSame = false; break; }
            require(missingSame, "D05 UI: a missing part is unchanged");
            if (renders != juce::File()) write(main.arrangement.createComponentSnapshot(main.arrangement.getLocalBounds()), renders.getChildFile("waveform-zoom.png"));
            if (auto* box = view->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            for (int i = 0; i < 50 && main.arrangement.waveformZoomView() != nullptr; ++i) pump(10);
            require(main.arrangement.waveformZoomView() == nullptr && session.waveformZoom() == 4.0, "D05 UI: closing the call-out keeps the scale");
            require(main.commands.enabled(command::waveformZoomReset) && main.commands.invoke(command::waveformZoomReset) && session.waveformZoom() == 1.0
                    && !glyph.getToggleState() && !main.commands.enabled(command::waveformZoomReset), "D05 UI: Reset Waveform Zoom");
        }

        // ---- The Browser's Audio segment ----
        {
            require(session.addAudioFolder(sources).wasOk(), "D05 UI: add a folder");
            require(main.commands.invoke(command::browserAudio), "D05 UI: Browser: Audio");
            auto& list = main.browser.audioFiles();
            list.rescan();
            require(list.rows().size() >= 2 && list.rows()[1].kind == AudioFileList::Row::Kind::folder && !list.rows()[1].open, "D05 UI: the folder is listed folded");
            list.toggleFolder(1);
            int sceneRow = -1;
            for (int i = 0; i < static_cast<int>(list.rows().size()); ++i)
                if (list.rows()[static_cast<size_t>(i)].kind == AudioFileList::Row::Kind::folder && list.rows()[static_cast<size_t>(i)].file.getFileName() == "Scene 12") sceneRow = i;
            require(sceneRow > 0, "D05 UI: the subfolder shows");
            list.toggleFolder(sceneRow);
            int hornRow = -1;
            for (int i = 0; i < static_cast<int>(list.rows().size()); ++i)
                if (list.rows()[static_cast<size_t>(i)].file == horn) hornRow = i;
            require(hornRow > 0 && list.captionFor(horn) == juce::String::fromUTF8("0:09 · FLAC") && list.tooltipFor(horn).contains("44.1 kHz"),
                    "D05 UI: a file row shows length and format; rate and channels in the tooltip");
            list.selectRow(hornRow);
            require(AudioFileList::filesFor(AudioFileList::dragDescription(list.selectedFiles())) == juce::Array<juce::File> { horn },
                    "D05 UI: a row drags its file");
            list.setSearch("cello");
            int matches = 0;
            for (const auto& row : list.rows()) if (row.kind == AudioFileList::Row::Kind::file) ++matches;
            require(matches == 2, "D05 UI: the search filters file names across folders and project audio");
            list.setSearch("");
            list.rescan(); // the opened folders stay open
            for (int i = 0; i < static_cast<int>(list.rows().size()); ++i)
                if (list.rows()[static_cast<size_t>(i)].file == horn) list.selectRow(i);
            if (renders != juce::File())
            {
                main.browser.setSize(248, 520);
                write(main.browser.createComponentSnapshot(main.browser.getLocalBounds()), renders.getChildFile("browser-audio.png"));
            }
            // ---- D05 refinement: the details panel (board 4) ----
            {
                const auto formatsDir = sources.getChildFile("Formats");
                formatsDir.createDirectory();
                const auto project = session.displaySampleRate(), other = project == 48000.0 ? 44100.0 : 48000.0;
                const auto wav24 = AudioEditingChecks::writeWave(formatsDir.getChildFile("Fmt wav24.wav"), project, 2, 1.0, 0.5f, 24);
                const auto float32 = AudioEditingChecks::writeWave(formatsDir.getChildFile("Fmt float.wav"), project, 1, 0.5, 0.5f, 32);
                const auto rated = AudioEditingChecks::writeWave(formatsDir.getChildFile("Fmt rate.wav"), other, 2, 0.25);
                const auto six = AudioEditingChecks::writeWave(formatsDir.getChildFile("Fmt six.wav"), project, 6, 0.2);
                const auto aiff16 = formatsDir.getChildFile("Fmt aiff16.aif");
                {
                    juce::AudioBuffer<float> audio(1, static_cast<int>(project * 0.5));
                    for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, 0.3f * std::sin(static_cast<float>(i) * 0.02f));
                    std::unique_ptr<juce::OutputStream> stream(aiff16.createOutputStream().release());
                    juce::AiffAudioFormat aiff;
                    auto writer = aiff.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(project).withNumChannels(1).withBitsPerSample(16));
                    require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D05 UI: a 16-bit AIFF");
                }
                // A lossy file, made by macOS's own encoder from the other-rate wave.
                const auto aac = formatsDir.getChildFile("Fmt aac.m4a");
                juce::ChildProcess encoder;
                require(encoder.start(juce::StringArray { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", rated.getFullPathName(), aac.getFullPathName() })
                        && encoder.waitForProcessToFinish(30000) && aac.existsAsFile(), "D05 UI: an AAC file from afconvert");
                list.rescan();
                list.setSearch("Fmt");
                const auto select = [&](const juce::File& file, juce::ModifierKeys mods = {})
                {
                    for (int i = 0; i < static_cast<int>(list.rows().size()); ++i)
                        if (list.rows()[static_cast<size_t>(i)].file == file) { list.selectRow(i, mods); return; }
                    require(false, ("D05 UI: row for " + file.getFileName()).toRawUTF8());
                };
                const auto value = [&](const juce::String& label)
                {
                    for (const auto& line : list.detailLines()) if (line.label == label) return line.text;
                    return juce::String();
                };
                const auto has = [&](AudioFileList::DetailLine::Tone tone, const juce::String& text)
                {
                    for (const auto& line : list.detailLines()) if (line.tone == tone && line.text.contains(text)) return true;
                    return false;
                };
                using Tone = AudioFileList::DetailLine::Tone;
                const auto projectRate = AudioFileList::rateText(project);
                select(wav24);
                require(list.detailLines().front().tone == Tone::title && list.detailLines().front().text == "Fmt wav24.wav"
                        && value("Format") == juce::String::fromUTF8("WAV · 24-bit integer") && value("Rate") == projectRate
                        && value("Channels") == "Stereo" && value("Length") == "0:00:01.000"
                        && value("Size") == juce::File::descriptionOfSizeInBytes(wav24.getSize()) && !has(Tone::flag, "resampled")
                        && !has(Tone::note, "Converted") && list.detailLines().back().tone == Tone::path,
                        "D05 UI: a 24-bit WAV: format, rate, channels, length, size, folder");
                select(float32);
                require(value("Format") == juce::String::fromUTF8("WAV · 32-bit float") && value("Channels") == "Mono", "D05 UI: a 32-bit float mono WAV");
                select(aiff16);
                require(value("Format") == juce::String::fromUTF8("AIFF · 16-bit integer"), "D05 UI: a 16-bit AIFF");
                select(rated);
                require(value("Rate") == AudioFileList::rateText(other) && has(Tone::flag, "Project runs at " + projectRate + ": resampled"),
                        "D05 UI: another rate carries the resampling flag");
                select(six);
                require(value("Channels") == juce::String::fromUTF8("6 · can't be imported")
                        && std::any_of(list.detailLines().begin(), list.detailLines().end(), [](const auto& l) { return l.tone == AudioFileList::DetailLine::Tone::refused; }),
                        "D05 UI: more than two channels shows the refusal");
                select(aac);
                require(value("Format") == juce::String::fromUTF8("M4A · compressed") && has(Tone::note, "Converted to a 32-bit float WAV on import")
                        && has(Tone::flag, "resampled"), "D05 UI: a lossy file reads compressed, with the conversion note");
                if (renders != juce::File())
                {
                    main.browser.setSize(248, 620);
                    write(main.browser.createComponentSnapshot(main.browser.getLocalBounds()), renders.getChildFile("browser-audio-details.png"));
                }
                select(wav24);
                select(float32, juce::ModifierKeys::commandModifier);
                require(list.detailLines().front().text == "2 files selected" && value("Length") == "0:00:01.500 in all"
                        && value("Size") == juce::File::descriptionOfSizeInBytes(wav24.getSize() + float32.getSize()) + " in all",
                        "D05 UI: a multi-selection shows the totals");
                list.selectRow(-1);
                require(list.detailLines().size() == 1 && list.detailLines().front().text == "Select a file to see its details.", "D05 UI: no selection shows the hint");
                list.setSearch("");
                require(AudioFileList::rateText(44100) == "44.1 kHz" && AudioFileList::rateText(22050) == "22.05 kHz" && AudioFileList::rateText(96000) == "96 kHz",
                        "D05 UI: rates keep only the digits they need");
                formatsDir.deleteRecursively();
                list.rescan();
                for (int i = 0; i < static_cast<int>(list.rows().size()); ++i)
                    if (list.rows()[static_cast<size_t>(i)].file == horn) list.selectRow(i);
                require(value("Format") == juce::String::fromUTF8("FLAC · 24-bit integer") && has(Tone::note, "Converted"), "D05 UI: a FLAC file: its bit depth and the conversion note");
            }
            require(list.targetFolder() == sources && main.commands.enabled(command::browserRemoveAudioFolder), "D05 UI: the folder commands target the row's folder");
            require(session.selectTrack(indexOf(session, celloTrack)), "D05 UI: select the cello track");
            require(list.activateSelected() && session.importing(), "D05 UI: Return imports the selection onto the selected track");
            settle(main);
            require(main.commands.invoke(command::browserRemoveAudioFolder) && session.audioFolders().isEmpty() && horn.existsAsFile(),
                    "D05 UI: removing the folder touches no file");
        }
        // ---- D152: overlap shadow on the top part's cut edge (MIDI left/nested, touching = none, audio Xfade vs sum) ----
        {
            MainComponent overlapMain(directory.getChildFile("OverlapShadowUI"));
            overlapMain.setSize(1280, 960);
            auto& s = overlapMain.session;
            require(s.newComposition().wasOk(), "D152 UI: fresh composition");
            const auto t1 = s.trackIdentity(0);
            require(s.renameTrack(t1, "Violins I").wasOk() && s.setTrackColour(t1, style::colours::tracks[1]).wasOk(), "D152 UI: track 1");
            require(s.addTrack().wasOk(), "D152 UI: track 2");
            const auto t2 = s.trackIdentity(1);
            require(s.renameTrack(t2, "Cellos").wasOk() && s.setTrackColour(t2, style::colours::tracks[0]).wasOk(), "D152 UI: track 2 colour");
            require(s.addTrack().wasOk(), "D152 UI: track 3");
            const auto t3 = s.trackIdentity(2);
            require(s.renameTrack(t3, "Horns").wasOk() && s.setTrackColour(t3, style::colours::tracks[2]).wasOk(), "D152 UI: track 3 colour");
            require(s.addAudioTrack().wasOk(), "D152 UI: track 4");
            const auto t4 = s.trackIdentity(3);
            require(s.renameTrack(t4, "Solo Cello").wasOk() && s.setTrackColour(t4, style::colours::tracks[3]).wasOk(), "D152 UI: track 4 colour");
            // Track 1: overlapping MIDI parts (0.5..6.5 and 3..8 -> left cut at beat 3)
            const auto p1a = s.selectedPart();
            require(s.movePart(p1a, 0, 0.5).wasOk() && s.resizePart(p1a, 6.0).wasOk() && s.renamePart(p1a, "Legato").wasOk(), "D152 UI: t1 lower");
            require(s.addPart(0, 3.0, 5.0).wasOk(), "D152 UI: t1 upper");
            const auto p1b = s.selectedPart();
            require(s.renamePart(p1b, "Staccato").wasOk(), "D152 UI: t1 upper name");
            // Track 2: nested MIDI part (0.5..13.5 and 4.5..8.5 -> both left and right cuts)
            require(s.addPart(1, 0.5, 13.0).wasOk(), "D152 UI: t2 lower");
            const auto p2a = s.selectedPart();
            require(s.renamePart(p2a, "Sustain").wasOk(), "D152 UI: t2 lower name");
            require(s.addPart(1, 4.5, 4.0).wasOk(), "D152 UI: t2 nested");
            const auto p2b = s.selectedPart();
            require(s.renamePart(p2b, "Pizzicato").wasOk(), "D152 UI: t2 nested name");
            // Track 3: adjacent touching MIDI parts (0.5..5.5 and 5.5..10.5 -> no overlap, no shadow)
            require(s.addPart(2, 0.5, 5.0).wasOk(), "D152 UI: t3 left");
            const auto p3a = s.selectedPart();
            require(s.renamePart(p3a, "Phrase A").wasOk(), "D152 UI: t3 left name");
            require(s.addPart(2, 5.5, 5.0).wasOk(), "D152 UI: t3 right");
            const auto p3b = s.selectedPart();
            require(s.renamePart(p3b, "Phrase B").wasOk(), "D152 UI: t3 right name");
            // Track 4: audio crossfade (no overlap shadow on crossfaded edge) vs removed fades (summing overlap -> shadow).
            require(s.importAudio({ cello }, t4, 0.5).wasOk(), "D152 UI: audio 1");
            settle(overlapMain);
            const auto a1 = audioOn(s, t4).front().identity;
            require(s.resizePart(a1, 5.0).wasOk() && s.renamePart(a1, "Take 1").wasOk(), "D152 UI: audio 1 trim");
            require(s.importAudio({ cello }, t4, 4.0).wasOk(), "D152 UI: audio 2");
            settle(overlapMain);
            const auto a2 = audioOn(s, t4).back().identity;
            require(s.resizePart(a2, 3.5).wasOk() && s.renamePart(a2, "Take 2 (Xfade)").wasOk(), "D152 UI: audio 2 trim");
            require(s.importAudio({ cello }, t4, 8.0).wasOk(), "D152 UI: audio 3");
            settle(overlapMain);
            const auto a3 = audioOn(s, t4).back().identity;
            require(s.resizePart(a3, 5.0).wasOk() && s.renamePart(a3, "Take 3").wasOk(), "D152 UI: audio 3 trim");
            require(s.importAudio({ cello }, t4, 12.0).wasOk(), "D152 UI: audio 4");
            settle(overlapMain);
            const auto a4 = audioOn(s, t4).back().identity;
            require(s.resizePart(a4, 3.5).wasOk() && s.renamePart(a4, "Take 4 (Sum)").wasOk(), "D152 UI: audio 4 trim");
            require(s.removeAudioFades({ a3, a4 }).wasOk(), "D152 UI: remove crossfade on right audio pair");
            s.clearPartSelection();
            for (const auto& t : { t1, t2, t3, t4 }) require(s.setTrackHeight(t, 76).wasOk(), "D152 UI: big height");
            overlapMain.refresh();
            loadWaveforms(overlapMain);
            const auto snap = overlapMain.arrangement.createComponentSnapshot(overlapMain.arrangement.getLocalBounds(), true, 1.0f);
            const auto midY = [&](const juce::ValueTree& track)
            {
                const int row = overlapMain.arrangement.rowOfTrackIndex(indexOf(s, track));
                return overlapMain.arrangement.viewport.getY() + overlapMain.arrangement.rowTop(row) + overlapMain.arrangement.rowHeight(row) / 2;
            };
            const auto bandY = [&](const juce::ValueTree& track)
            {
                const int row = overlapMain.arrangement.rowOfTrackIndex(indexOf(s, track));
                return overlapMain.arrangement.viewport.getY() + overlapMain.arrangement.rowTop(row) + 9;
            };
            const auto xOf = [&](double beat) { return juce::roundToInt(overlapMain.arrangement.timelineX(beat)); };
            const auto luma = [&](int x, int y) { return snap.getPixelAt(x, y).getPerceivedBrightness(); };
            require(overlapMain.arrangement.getLocalBounds().contains(xOf(12.0), bandY(t4)),
                    "D152 UI: all four fixture rows are inside the arrangement viewport");
            // Track 1: 2 px left of beat 3 is darker than 16 px left of beat 3.
            require(luma(xOf(3.0) - 2, midY(t1)) < luma(xOf(3.0) - 16, midY(t1)) - 0.05f,
                    "D152 UI: overlapping top MIDI part casts shadow onto exposed lower part at left cut");
            // Track 2: nested part casts shadows on both left (beat 4.5) and right (beat 8.5) cuts.
            require(luma(xOf(4.5) - 2, midY(t2)) < luma(xOf(4.5) - 16, midY(t2)) - 0.05f
                    && luma(xOf(8.5) + 2, midY(t2)) < luma(xOf(8.5) + 16, midY(t2)) - 0.05f,
                    "D152 UI: nested MIDI part casts shadow on both cut edges");
            // Track 3: touching parts (no overlap) do not darken to the left of the seam.
            require(std::abs(luma(xOf(5.5) - 2, midY(t3)) - luma(xOf(5.5) - 16, midY(t3))) < 0.02f,
                    "D152 UI: adjacent non-overlapping parts cast no shadow");
            // Track 4: active crossfade at beat 4.0 casts no overlap shadow to its left; summing overlap at beat 12.0 does.
            require(std::abs(luma(xOf(4.0) - 2, bandY(t4)) - luma(xOf(4.0) - 16, bandY(t4))) < 0.02f,
                    "D152 UI: active D70 crossfade omits the overlap edge shadow");
            require(luma(xOf(12.0) - 2, bandY(t4)) < luma(xOf(12.0) - 16, bandY(t4)) - 0.05f,
                    "D152 UI: non-crossfaded summing audio overlap casts the overlap edge shadow");
            if (renders != juce::File())
                write(overlapMain.arrangement.createComponentSnapshot(rowsArea(overlapMain, { t1, t2, t3, t4 }).expanded(0, 4)),
                      renders.getChildFile("part-overlap-shadow.png"));
        }
        std::cout << "PASS: D05 window (parts, menu, keys, trim, drops, refusals, pending import, missing notice, Browser Audio, details, waveform zoom)\n";
    }
};
}

