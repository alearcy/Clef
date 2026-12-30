#pragma once
// D143 in the real window, on a hosted (silent) device whose blocks the check runs between display frames: the
// playhead between two blocks, Page unchanged, continuous scrolling in the Sequencer, the piano roll and the audio
// editor, the pauses, zoom, loops, recording, the project's end, the Settings row and the command.
#include "AudioEditingUIChecks.h"
#include "AudioQuantiseChecks.h"
#include "LoadTestChecks.h"
#include "SettingsPanel.h"

namespace composer
{
struct PlayheadUIChecks
{
    using UI = AudioEditingUIChecks;

    struct Player
    {
        static constexpr int block = 480; // 10 ms
        MainComponent& main;
        tracktion::HostedAudioDeviceInterface& io;
        juce::AudioBuffer<float> buffer { 2, block };
        juce::MidiBuffer midi;
        double time = 100.0, rendered = 100.0;

        // One frame of a 144 Hz display, after the blocks the device rendered meanwhile.
        void frame()
        {
            for (time += 1.0 / 144.0; rendered + 0.01 <= time; rendered += 0.01)
            {
                buffer.clear();
                midi.clear();
                io.processBlock(buffer, midi);
            }
            main.updatePlayheads(time);
        }
        void run(double seconds, const std::function<void()>& each = {})
        {
            for (int i = 0; i < juce::roundToInt(seconds * 144.0); ++i) { frame(); if (each) each(); }
        }
        // The Sequencer's playhead from the left of the time area, and half that area.
        double offset() const { return main.arrangement.localXOfBeatExact(main.shownBeat) - main.arrangement.timeAreaX(); }
        int centre() const { return main.arrangement.timeAreaWidth() / 2; }
        double rollOffset() const { return main.arrangement.getX() + main.arrangement.localXOfBeatExact(main.shownBeat) - main.roll.getX() - main.roll.keybedRight(); }
        int rollCentre() const { return (main.roll.getWidth() - main.roll.keybedRight() - ZoomScrollBars::thickness) / 2; }
    };

    // The moving playhead repaints 10 px strips: one that starts on any pixel must leave what a whole paint draws.
    static bool stripsMatch(juce::Component& c, juce::Rectangle<int> area)
    {
        const auto whole = c.createComponentSnapshot(area, true, 1.0f);
        auto swept = whole.createCopy();
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            juce::Graphics g(swept);
            g.setOrigin(-area.getX(), -area.getY());
            g.reduceClipRegion(x, area.getY(), 10, area.getHeight());
            c.paintEntireComponent(g, false);
        }
        int lost = 0;
        for (int x = 0; x < whole.getWidth(); ++x)
            for (int y = 0; y < whole.getHeight(); ++y)
                if (whole.getPixelAt(x, y) != swept.getPixelAt(x, y)) { ++lost; break; }
        if (lost > 0) std::cout << "  " << lost << " of " << whole.getWidth() << " columns differ after the strips\n";
        return lost == 0;
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        auto host = std::make_shared<EngineHost>(directory.getChildFile("Settings"));
        LoadTestChecks::injectInstrument(*host->engine);
        auto& io = host->engine->getDeviceManager().getHostedAudioDeviceInterface();
        tracktion::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = Player::block;
        io.initialise(params);
        io.prepareToPlay(params.sampleRate, params.blockSize);
        MainComponent main(host, directory.getChildFile("Window"), nullptr);
        main.setSize(1600, 1000);
        auto& s = main.session;
        require(s.newComposition().wasOk(), "D143 UI: a composition");
        const auto part = s.selectedPart();
        require(part.isValid() && s.resizePart(part, 400.0).wasOk(), "D143 UI: a part of 100 bars");
        main.refresh();
        main.resized();
        Player p { main, io };
        auto& a = main.arrangement;
        const auto scale = [&](double pixelsPerBeat) { a.restoreView(pixelsPerBeat, 0); };
        const auto stop = [&] { s.stop(); p.frame(); };
        const auto play = [&](double beat) { stop(); require(s.seek(beat).wasOk(), "D143 UI: locate"); p.frame(); a.scrollViewTo(0); require(s.play().wasOk(), "D143 UI: play"); };
        // Grid lines between pixels, as at most zooms: the playhead passing over them leaves them in place.
        scale(61.3);
        const bool sequencerGrid = stripsMatch(a, { a.timeAreaX() + 20, a.getHeight() / 2, 300, 40 });
        scale(60);

        // ---- The playhead between two blocks; Page is the default and jumps as before ----
        require(s.followPlayhead() && !s.continuousScrolling(), "D143 UI: Follow playhead on, Page by default");
        play(0);
        p.run(1.0);
        double last = main.shownBeat, least = 1, most = 0;
        p.run(3.0, [&] { const auto step = main.shownBeat - last; last = main.shownBeat; least = std::min(least, step); most = std::max(most, step); });
        const double even = 2.0 / 144.0; // beats in a frame at 120 BPM
        require(least > even * 0.9 && most < even * 1.1, "D143 UI: every frame moves the playhead evenly between 10 ms blocks");
        require(std::abs(s.secondsAtBeat(main.shownBeat) - s.playheadSeconds()) < 0.05, "D143 UI: the playhead stays with the engine");
        int jumps = 0;
        double view = a.viewX();
        p.run(20.0, [&] { if (a.viewX() != view) { ++jumps; view = a.viewX(); } require(a.isBeatVisible(main.shownBeat), "D143 UI: Page keeps the playhead in view"); });
        require(jumps >= 1 && jumps <= 3, "D143 UI: Page jumps by pages");
        a.scrollViewTo(0);
        p.run(1.0);
        require(a.viewX() == 0, "D143 UI: Page still yields to a scroll by hand");

        // ---- Continuous: to the centre, then still while the music scrolls ----
        require(main.commands.invoke(command::toggleContinuousScrolling) && s.continuousScrolling(), "D143 UI: the command turns it on");
        play(0);
        p.run(1.0);
        require(a.viewX() == 0 && p.offset() > 100 && p.offset() < p.centre(), "D143 UI: from the project's start the playhead travels to the centre");
        while (!main.scrollFollow.pinned()) { p.frame(); require(p.offset() < p.centre() + 3, "D143 UI: it stops at the centre"); }
        view = a.viewX();
        double furthest = 0;
        p.run(5.0, [&]
        {
            require(std::abs(p.offset() - p.centre()) < 1e-6, "D143 UI: at the centre the playhead keeps one pixel");
            furthest = std::max(furthest, a.viewX() - view);
            require(a.viewX() >= view, "D143 UI: the music never scrolls back");
            view = a.viewX();
        });
        require(furthest >= 1 && furthest <= 2, "D143 UI: the music scrolls pixel by pixel");
        if (renders != juce::File()) UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("continuous-sequencer.png"));

        // ---- A zoom, a refresh and an edit keep it centred ----
        a.zoom(1.5, a.timeAreaX() + 40);
        require(std::abs(p.offset() - p.centre()) <= 1 && !main.scrollFollow.paused(), "D143 UI: a zoom keeps the playhead at the centre at once");
        p.frame();
        a.zoom(1 / 1.5, a.timeAreaX() + 700);
        main.refresh();
        p.run(0.2, [&] { require(std::abs(p.offset() - p.centre()) <= 1, "D143 UI: zoomed back and refreshed, still centred"); });

        // ---- A scroll by hand pauses; the centre, Play and a locate resume ----
        a.scrollViewTo(a.viewX() - 60);
        view = a.viewX();
        p.run(1.0);
        require(main.scrollFollow.paused() && a.viewX() == view && a.isBeatVisible(main.shownBeat), "D143 UI: a scroll by hand pauses, also with the playhead in view");
        a.scrollViewTo(a.viewX() + 500);
        view = a.viewX();
        while (main.scrollFollow.paused())
        {
            require(a.viewX() == view, "D143 UI: paused, the view stays");
            p.frame();
            require(p.offset() < p.centre() + 3, "D143 UI: the playhead reaches the centre");
        }
        require(std::abs(a.viewX() - view) <= 2, "D143 UI: it resumes without a jump");
        a.scrollViewTo(0);
        p.frame();
        require(main.scrollFollow.paused() && s.seek(200).wasOk(), "D143 UI: a locate while playing");
        p.run(0.1);
        require(main.scrollFollow.pinned() && std::abs(p.offset() - p.centre()) < 1e-6 && std::abs(main.shownBeat - 200) < 1, "D143 UI: a locate follows again, centred");
        a.scrollViewTo(0);
        p.frame();
        play(300);
        p.run(0.1);
        require(main.scrollFollow.pinned() && std::abs(p.offset() - p.centre()) < 1e-6, "D143 UI: Play follows again, centred");
        stop();
        require(main.shownBeat == s.displayPositionInBeats(), "D143 UI: stopped, the playhead is exactly on the transport");

        // ---- Past the content the timeline grows ----
        play(410);
        p.run(6.0);
        require(main.scrollFollow.pinned() && std::abs(p.offset() - p.centre()) < 1e-6 && main.shownBeat > 420, "D143 UI: past the last part the view goes on");
        stop();

        // ---- Loops ----
        require(s.setLocators(locator::Kind::loop, locator::Range { 100, 104 }).wasOk() && s.setLooping(true).wasOk(), "D143 UI: a loop of a bar");
        play(100);
        p.run(1.0);
        view = a.viewX();
        double lowest = 1000, highest = 0;
        p.run(5.0, [&] { require(a.viewX() == view, "D143 UI: a loop in view: the view stays"); lowest = std::min(lowest, main.shownBeat); highest = std::max(highest, main.shownBeat); });
        require(lowest < 100.1 && highest > 103.9, "D143 UI: the playhead runs through the loop");
        stop();
        require(s.setLocators(locator::Kind::loop, locator::Range { 100, 140 }).wasOk(), "D143 UI: a loop wider than the view");
        play(134);
        p.run(2.0);
        require(main.scrollFollow.pinned(), "D143 UI: a wide loop scrolls");
        bool returned = false;
        p.run(3.0, [&]
        {
            returned = returned || main.shownBeat < 110;
            require(std::abs(p.offset() - p.centre()) <= 1, "D143 UI: at every pass the view returns with the playhead");
        });
        require(returned, "D143 UI: the wide loop wrapped");
        stop();
        require(s.setLooping(false).wasOk(), "D143 UI: loop off");

        // ---- D53: a playlist posts its jump ahead of the block's end; the playhead goes only when the engine does ----
        int first = 0, second = 0;
        require(s.addArrangementBlock(20, 24, "A", &first).wasOk() && s.addArrangementBlock(80, 84, "B", &second).wasOk()
                && s.setPlaylist({ first, second }).wasOk() && s.startPlaylist().wasOk(), "D143 UI: a playlist of two blocks");
        double end = 0;
        bool arrived = false;
        p.run(2.5, [&]
        {
            s.followPlaylist();
            if (main.shownBeat < 30) { require(!arrived, "D143 UI: one jump"); end = std::max(end, main.shownBeat); }
            else { require(main.shownBeat >= 79.9 && main.shownBeat < 84, "D143 UI: the jump lands in the next block"); arrived = true; }
        });
        require(arrived && end > 23.9 && end < 24.1, "D143 UI: the playhead plays the first block to its end");
        s.stopPlaylist();
        p.frame();

        // ---- A project that fits in the view does not scroll ----
        scale(2);
        play(200);
        p.run(1.0);
        require(a.viewX() == 0 && a.isBeatVisible(main.shownBeat), "D143 UI: a project in view does not scroll");
        stop();
        scale(60);

        // ---- The piano roll: its own centre, the playhead on one pixel there too ----
        main.setEditorOpen(true);
        main.showView(MainComponent::CentreView::editor);
        main.resized();
        require(main.roll.timelineLocked(), "D143 UI: the roll shares the ruler");
        scale(61.3);
        const bool rollGrid = stripsMatch(main.roll, { main.roll.keybedRight() + 20, main.roll.gridTop() + 40, 300, 40 });
        require(rollGrid, "D39 UI: the playhead passing over the piano roll keeps its grid lines");
        require(sequencerGrid, "D39 UI: the playhead passing over the Sequencer keeps its grid lines");
        scale(60);
        play(100);
        p.run(0.5);
        require(main.scrollFollow.pinned(), "D143 UI: the roll scrolls");
        p.run(2.0, [&] { require(std::abs(p.rollOffset() - p.rollCentre()) < 1e-6, "D143 UI: at the roll's centre the playhead keeps one pixel"); });
        if (renders != juce::File()) UI::write(main.createComponentSnapshot(main.getLocalBounds()), renders.getChildFile("continuous-roll.png"));
        main.roll.onTimelineScroll(-200);
        p.frame();
        require(main.scrollFollow.paused(), "D143 UI: a scroll by hand in the roll pauses");
        stop();
        main.showView(MainComponent::CentreView::sequencer);

        // ---- Recording: a scroll by hand does not pause ----
        tracktion::MidiInputDevice* input = nullptr;
        for (const auto& device : host->engine->getDeviceManager().getMidiInDevices())
            if (auto* all = dynamic_cast<tracktion::VirtualMidiInputDevice*>(device.get()); all != nullptr && all->useAllInputs) input = device.get();
        require(input != nullptr && s.setMidiInput(input->getDeviceID()).wasOk(), "D143 UI: the virtual MIDI input");
        juce::PluginDescription instrument;
        LoadTestInstrument().fillInPluginDescription(instrument);
        require(s.loadInstrument(instrument).wasOk() && LoadTestChecks::waitForPlugins(s, 60000), "D143 UI: an instrument to record");
        play(200);
        stop();
        const auto recording = s.record();
        require(recording.wasOk() && s.isRecording(), ("D143 UI: record: " + recording.getErrorMessage()).toRawUTF8());
        p.run(3.0);
        a.scrollViewTo(0);
        p.run(0.1);
        require(!main.scrollFollow.paused() && std::abs(p.offset() - p.centre()) <= 1, "D143 UI: recording, the view comes back to the take");
        stop();

        // ---- The audio editor: its own time axis; it follows while the playhead is in its parts ----
        const auto wav = AudioQuantiseChecks::writeBursts(directory.getChildFile("Bursts.wav"), 40.0, { 1.0, 2.0, 3.0 });
        require(s.addAudioTrack().wasOk(), "D143 UI: an audio track");
        const auto audioTrack = s.selectedTrackIdentity();
        main.importAudioFiles({ wav }, audioTrack, 20);
        UI::settle(main);
        require(UI::audioOn(s, audioTrack).size() == 1 && s.selectPart(UI::audioOn(s, audioTrack).front().identity), "D143 UI: an audio part from 10 to 50 s");
        main.refresh();
        main.showView(MainComponent::CentreView::editor);
        main.resized();
        require(main.audioEditorShown() && main.audioPanel.isVisible(), "D143 UI: the audio editor");
        auto& panel = main.audioPanel;
        juce::MouseWheelDetails zoomIn {}, sideways {};
        zoomIn.deltaY = 2.0f;
        sideways.deltaX = 0.5f;
        const auto wheel = [&](const juce::MouseWheelDetails& w, int mods)
        { panel.mouseWheelMove(UI::event(panel, { static_cast<float>(panel.timeline().getCentreX()), 200.0f }, juce::ModifierKeys(mods)), w); };
        wheel(zoomIn, juce::ModifierKeys::commandModifier);
        const auto audioOffset = [&] { return panel.xOf(panel.playheadSeconds) - static_cast<float>(panel.timeline().getX()); };
        play(4);
        double start = panel.viewStart;
        p.run(1.0);
        require(panel.viewStart == start, "D143 UI: before its parts the audio editor waits");
        play(60);
        p.run(0.2);
        p.run(2.0, [&] { require(std::abs(audioOffset() - static_cast<float>(panel.timeline().getWidth() / 2)) < 0.01f, "D143 UI: at the audio editor's centre the playhead keeps one pixel"); });
        require(panel.viewStart != start, "D143 UI: the audio editor scrolls");
        wheel(sideways, 0);
        start = panel.viewStart;
        p.run(0.5);
        require(main.scrollFollow.paused() && panel.viewStart == start, "D143 UI: a scroll by hand in the audio editor pauses");
        stop();
        main.showView(MainComponent::CentreView::sequencer);

        // ---- The Settings row ----
        main.showSettings(MainComponent::settingsGeneral);
        auto* settings = main.settingsWindow ? dynamic_cast<SettingsPanel*>(main.settingsWindow->getContentComponent()) : nullptr;
        require(settings != nullptr && settings->page() != nullptr, "D143 UI: Settings opens on General");
        settings->setSearch("continuous");
        require(settings->matches().contains("General/Scrolling"), "D143 UI: the search finds Scrolling");
        settings->setSearch({});
        settings->showCategory(MainComponent::settingsGeneral);
        style::SegmentedControl* control = nullptr;
        juce::ToggleButton* follow = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            if (auto* t = dynamic_cast<juce::ToggleButton*>(&c); t && t->getTitle() == "Follow playhead") follow = t;
            if (auto* t = dynamic_cast<style::SegmentedControl*>(&c); t && t->getTitle() == "Scrolling") control = t;
            for (auto* child : c.getChildren()) find(*child);
        };
        find(*settings->page());
        require(control != nullptr && follow != nullptr && control->getSelected() == 1 && control->isEnabled(), "D143 UI: Page | Continuous, Continuous chosen");
        if (renders != juce::File()) UI::write(settings->createComponentSnapshot(settings->getLocalBounds()), renders.getChildFile("settings-scrolling.png"));
        control->onSelect(0);
        require(!s.continuousScrolling() && control->getSelected() == 0, "D143 UI: Page chosen");
        follow->onClick();
        require(!s.followPlayhead() && !control->isEnabled() && !main.commands.enabled(command::toggleContinuousScrolling), "D143 UI: Follow playhead off disables the row and the command");
        follow->onClick();
        control->onSelect(1);
        require(control->isEnabled() && s.continuousScrolling(), "D143 UI: on again");
        host->continuousScrolling.reset();
        require(s.continuousScrolling(), "D143 UI: the choice is in the settings file");
        main.settingsWindow.reset();
        std::cout << "D143 playhead window checks PASS\n";
    }
};
}
