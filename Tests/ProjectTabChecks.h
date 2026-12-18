#pragma once
// D111: several projects on one engine host, application-wide clipboards, the tab shell and the startup list.
#include "ProjectTabs.h"
#include "AppClipboard.h"
#include "AutomationLane.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace composer
{
struct ProjectTabChecks
{
    static void check_(bool ok, const char* message) { if (!ok) throw std::runtime_error(std::string("D111 ") + message); }
    static void pump(int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
    static void settle(ProjectTabs& shell)
    {
        for (int i = 0; i < 200; ++i)
        {
            pump();
            bool loading = shell.reopening;
            for (auto& page : shell.pages) loading = loading || page->loadingView != nullptr || page->loadHandle != nullptr;
            if (!loading && i > 3) return;
        }
        throw std::runtime_error("D111 a load did not end");
    }
    static bool playing(ProjectSession& s) { return s.edit->getTransport().getCurrentPlaybackContext() != nullptr; }
    static juce::File tone(const juce::File& file)
    {
        juce::WavAudioFormat wav;
        auto stream = std::unique_ptr<juce::OutputStream>(file.createOutputStream().release());
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(16));
        juce::AudioBuffer<float> buffer(1, 48000);
        for (int i = 0; i < 48000; ++i) buffer.setSample(0, i, 0.25f * std::sin(i * 0.05f));
        writer->writeFromAudioSampleBuffer(buffer, 0, 48000);
        return file;
    }

    static void sessions(const juce::File& directory)
    {
        auto host = std::make_shared<EngineHost>(directory.getChildFile("TabHost"));
        ProjectSession first(host);
        first.initialisePlayback();
        check_(first.isFront(), "a new project is the front one");
        check_(first.isUntouchedUntitled(), "a new project holds nothing");
        check_(first.addTracks({}).wasOk() && !first.isUntouchedUntitled(), "a track is content");
        check_(first.addPart(0, 0, 4).wasOk(), "a MIDI part");
        std::vector<juce::ValueTree> notes;
        check_(first.addNotes({ { 0, 1, 60, 90 } }, notes).wasOk(), "a note");
        const auto source = tone(directory.getChildFile("tone.wav"));
        check_(first.addAudioTrack().wasOk(), "an audio track");
        const auto audioTrack = first.selectedTrackIdentity();
        check_(first.importAudio({ source }, audioTrack, 0).wasOk(), "import");
        for (int i = 0; i < 400 && first.importing(); ++i) { pump(10); first.updateAudioImport(); }
        const auto saved = directory.getChildFile("First.clefproject");
        check_(first.save(saved).wasOk() && !first.isModified(), "save the first project");
        const auto media = saved.getChildFile("Audio").findChildFiles(juce::File::findFiles, false);
        check_(media.size() == 1, "its media");

        ProjectSession second(host);
        check_(second.isFront() && !first.isFront() && !playing(first), "the new project takes the playback graph");
        first.activate();
        check_(playing(first) && !playing(second), "switching back restores the first graph only");
        second.activate();
        check_(playing(second) && !playing(first), "and the second only");
        check_(second.addTracks({}).wasOk() && second.addAudioTrack().wasOk(), "tracks in the second project");
        check_(!first.isModified() && second.isModified(), "dirty state is per project");

        const auto parts = first.parts();
        juce::ValueTree midi, audio;
        for (const auto& part : parts) (first.isAudioPart(part.identity) ? audio : midi) = part.identity;
        check_(midi.isValid() && audio.isValid(), "the source parts");
        check_(first.copyPart(midi).wasOk() && second.canPastePart() && second.pastePart(0, 8).wasOk(), "a MIDI part pastes across projects");
        check_(second.notes().size() == 1, "with its note");
        check_(first.copyPart(audio).wasOk(), "copy the audio part");
        const auto pasted = second.pastePart(1, 4);
        check_(pasted.wasOk(), "an audio part pastes across projects");
        check_(second.parts().size() == 3 && saved.getChildFile("Audio").findChildFiles(juce::File::findFiles, false).size() == 1
               && !first.isModified(), "the source project is unchanged");
        const auto target = directory.getChildFile("Second.clefproject");
        check_(second.save(target).wasOk(), "save the second");
        check_(target.getChildFile("Audio").getChildFile(media[0].getFileName()).hasIdenticalContentTo(media[0]),
               "the media was copied into the second project");

        // Automation points copied in one project land on the track of the same name in another.
        const auto key = juce::String("channel/volume");
        check_(first.setAutomationEdits({ { first.trackIdentity(0), key, {}, { { 0.0, 0.25 }, { 2.0, 0.75 } } } }, "Draw").wasOk(), "points");
        composer::automationLane::Editor editor;
        editor.picked = { { first.trackIdentity(0), key, {}, { 0, 1 } } };
        editor.copySelection(first);
        check_(editor.paste(second, {}, 4.0, "Paste").wasOk() && second.automationPoints(second.trackIdentity(0), key).size() >= 2,
               "automation pastes across projects");

        // Independent history.
        second.undo();
        check_(first.canUndo(), "undo in one project leaves the other's history");

        ProjectSession::OpenTabs open { { saved, target }, 1 };
        second.rememberOpenTabs(open);
        const auto stored = second.openTabs();
        check_(stored.files == open.files && stored.front == 1, "the open tabs are remembered in order");
        second.deactivate();
        check_(host->front == nullptr && !playing(second), "no project in front frees every graph");
    }

    static void shell(const juce::File& directory)
    {
        const auto settings = directory.getChildFile("TabShell");
        const auto a = directory.getChildFile("A.clefproject"), b = directory.getChildFile("B.clefproject");
        for (const auto& file : { a, b })
        {
            ProjectSession writer(directory.getChildFile("Writer"));
            check_(writer.addTracks({}).wasOk() && writer.save(file).wasOk(), "fixtures");
        }
        {
            ProjectTabs tabs(settings);
            tabs.setSize(1240, 894);
            // As the app launches: the chooser over an empty session whose playback has had time to settle.
            tabs.startup();
            pump(1500);
            auto& first = tabs.front();
            check_(tabs.tabCount() == 1 && first.chooserView && first.isBlank(), "one blank tab under the launch chooser");
            first.openRecent(a);
            settle(tabs);
            check_(tabs.tabCount() == 1 && tabs.front().documentFile() == a, "a blank tab is replaced");
            tabs.front().openProject(b);
            settle(tabs);
            check_(tabs.tabCount() == 2 && tabs.front().documentFile() == b, "a second project opens its own tab");
            tabs.front().openProject(a);
            settle(tabs);
            check_(tabs.tabCount() == 2 && tabs.front().documentFile() == a, "an open file only comes to the front");
            check_(tabs.pages[0]->isVisible() && !tabs.pages[1]->isVisible()
                   && tabs.pages[0]->session.isFront() && !tabs.pages[1]->session.isFront(), "one tab is in front");
            auto& commands = tabs.front().commands;
            check_(commands.enabled(command::nextProjectTab) && commands.enabled(command::goToProjectTab1 + 1)
                   && !commands.enabled(command::goToProjectTab1 + 2), "tab commands follow the tabs");
           #if JUCE_MAC
            const auto checkJoin = [&]
            {
                const auto* tab = tabs.row.tabButton(tabs.current);
                const auto bar = tabs.front().transportBounds.translated(0, tabs.front().getY());
                check_(tab && tabs.row.getBottom() == bar.getY(), "UI17 tab touches transport");
                const auto join = tabs.createComponentSnapshot({ 0, bar.getY() - 1, tabs.getWidth(), 2 });
                for (int x = tab->getX(); x < tab->getRight(); ++x)
                    check_(join.getPixelAt(x, 0) == palette::surface && join.getPixelAt(x, 1) == palette::surface,
                           "UI17 no seam between front tab and transport");
                check_(join.getPixelAt(bar.getX(), 1) == (tabs.current == 0 ? palette::surface : palette::background),
                       "UI17 only the leftmost tab flattens the transport corner");
            };
           #endif
            check_(commands.invoke(command::nextProjectTab) && tabs.current == 1, "Next tab");
           #if JUCE_MAC
            checkJoin();
           #endif
            check_(tabs.front().commands.invoke(command::previousProjectTab) && tabs.current == 0, "Previous tab");
            tabs.updateRow();
            check_(tabs.row.tabButton(0) != nullptr && tabs.row.tabButton(1) != nullptr && !tabs.row.overflowing(), "the row shows both");
           #if JUCE_MAC
            checkJoin();
            const auto originalTheme = style::currentTheme();
            const auto originalSize = tabs.getBounds();
            tabs.setSize(1920, 1002);
            checkJoin();
            for (auto theme : { style::Theme::light, style::Theme::dark, style::Theme::grey })
            {
                style::setTheme(theme);
                auto& page = tabs.front();
                page.setEditorOpen(false);
                const auto workspace = tabs.createComponentSnapshot(tabs.getLocalBounds());
                const auto inspector = page.inspectorViewport.getBounds().translated(0, page.getY());
                check_(workspace.getPixelAt(inspector.getX(), inspector.getY()) == palette::background
                       && workspace.getPixelAt(inspector.getX() + 8, inspector.getY()) == palette::surface,
                       "UI17 inspector has rounded outside corners");
                check_(page.formatDisplay.isVisible() && page.secondaryPosition.isVisible(),
                       "UI17 wide capture includes both counters and device format");
                const int tracks = page.getY() + page.arrangement.getY() + page.arrangement.bodyTop();
                const int x = page.arrangement.getX() + 40;
                const int gap = tracks - style::trackBandHeight;
                for (int y = gap; y < gap + style::timelineGap; ++y)
                    check_(workspace.getPixelAt(x, y) == palette::background, "UI17 clear gap before track search");
                check_(workspace.getPixelAt(x, gap + style::timelineGap) == palette::surface,
                       "UI17 search starts on the track surface");
                juce::MemoryOutputStream capture;
                check_(juce::PNGImageFormat().writeImageToStream(workspace, capture)
                       && directory.getSiblingFile("clef-ui17-tabs-" + style::themeKey(theme) + ".png")
                                   .replaceWithData(capture.getData(), capture.getDataSize()), "UI17 project window render");
            }
            tabs.setBounds(originalSize);
            style::setTheme(originalTheme);
           #endif
            const auto image = tabs.createComponentSnapshot(tabs.getLocalBounds());
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream(image, png);
            directory.getSiblingFile("clef-d111-tabs.png").replaceWithData(png.getData(), png.getDataSize());
            // + opens the startup chooser on Recent; the tab's own close takes it away again.
            tabs.front().newProject();
            settle(tabs);
            check_(tabs.tabCount() == 3 && tabs.front().chooserView && tabs.front().chooserView->segment() == StartupChooser::Segment::recent
                   && tabs.front().chooserView->purpose() == StartupChooser::Purpose::launch, "+ opens a tab on Recent");
            check_(tabs.front().commands.enabled(command::closeDocument), "and it can be closed");
            tabs.row.onClose(2);
            pump(100);
            check_(tabs.tabCount() == 2, "by its close glyph");
            check_(tabs.front().commands.invoke(command::newDocument), "New");
            settle(tabs);
            check_(tabs.tabCount() == 3 && tabs.front().chooserView, "New keeps the template panel in a new tab");
            tabs.row.onClose(2);
            pump(100);
            check_(tabs.tabCount() == 2, "which closes the same way");
            tabs.selectTab(0);
            // F10: a finalized failure must be acknowledged even if Close beats the timer.
            const ProjectSession::AudioRecordingStop interrupted { "Recording stopped at bar 4",
                "Writing to the disk failed. Check the partial audio on each track.",
                { { "Violin", "Violin 1.wav", "Partial: 145024 frames" }, { "Room", "Room 1.wav", "Partial: 148224 frames" } } };
            auto& page = tabs.front();
            page.session.recordingNotices.push_back(interrupted);
            page.closeProject();
            check_(page.recordingStoppedNotice && !tabs.canSwitch() && tabs.tabCount() == 2,
                   "Close waits for the recording notice");
            const auto snapshot = page.createComponentSnapshot(page.getLocalBounds().withSizeKeepingCentre(600, 300));
            juce::MemoryOutputStream capture;
            check_(juce::PNGImageFormat().writeImageToStream(snapshot, capture)
                   && directory.getSiblingFile("clef-f10-notice.png").replaceWithData(capture.getData(), capture.getDataSize()),
                   "Recording notice snapshot");
            static_cast<juce::Component&>(*page.recordingStoppedNotice).keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            pump(100);
            check_(tabs.tabCount() == 1 && tabs.front().documentFile() == b, "Close resumes after acknowledgement");
            tabs.front().openProject(a);
            settle(tabs);
            tabs.selectTab(1);
            tabs.front().closeProject();
            pump(100);
            check_(tabs.tabCount() == 1 && tabs.front().documentFile() == b, "Close closes the front tab");
            tabs.front().openProject(a);
            settle(tabs);
            tabs.selectTab(0);
            tabs.rememberTabs();
            bool quit = false;
            tabs.requestQuit([&] { quit = true; });
            check_(quit, "Quit with nothing unsaved asks nothing");
        }
        {
            ProjectTabs tabs(settings);
            tabs.setSize(1240, 894);
            check_(tabs.front().session.setStartupMode(ProjectSession::StartupMode::reopenLast).wasOk(), "Reopen last");
            tabs.startup();
            check_(tabs.reopening && tabs.front().session.interruptedStartupDocument() == b, "the crash guard covers the reopen");
            settle(tabs);
            check_(tabs.tabCount() == 2 && tabs.pages[0]->documentFile() == b && tabs.pages[1]->documentFile() == a && tabs.current == 0,
                   "every tab reopens in its order with the same one in front");
            check_(tabs.front().session.interruptedStartupDocument() == juce::File(), "the guard goes when all are open");
            check_(!tabs.pages[1]->session.isFront() && !tabs.pages[1]->session.isModified(), "the others loaded behind");
            tabs.selectTab(1);
            check_(tabs.front().session.isFront() && tabs.front().session.trackNames().size() > 1, "and are whole when shown");
            auto& page = tabs.front();
            page.session.recordingNotices.push_back({ "Recording stopped", "The disk is full. No audio was placed.",
                                                       { { "Room", {}, "No audio placed" } } });
            bool quit = false;
            tabs.requestQuit([&] { quit = true; });
            check_(!quit && page.recordingStoppedNotice, "Quit waits for a pending recording notice even on a clean project");
            static_cast<juce::Component&>(*page.recordingStoppedNotice).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            pump(100);
            check_(quit && !page.recordingStoppedNotice, "Quit resumes after dismissal");
        }
    }

    static void check(const juce::File& directory)
    {
        directory.createDirectory();
        sessions(directory);
        shell(directory);
    }
};
}
