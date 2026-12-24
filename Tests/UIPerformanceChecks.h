#pragma once
#include "AudioEditingUIChecks.h"

namespace composer
{
// UI cost at project scale, measured headless in the real window: 200 tracks with 5,000 parts, a 10,000-note
// part in the piano roll, and the mixer over all of them. It prints the median time of each measured step and
// fails nothing: it is the measure an optimisation needs before and after, not an acceptance test.
struct UIPerformanceChecks
{
    template <typename Step>
    static double median(int repetitions, Step&& step)
    {
        std::vector<double> times;
        for (int i = 0; i < repetitions; ++i)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            step(i);
            times.push_back(juce::Time::getMillisecondCounterHiRes() - start);
        }
        std::sort(times.begin(), times.end());
        return times[times.size() / 2];
    }
    static void report(const char* what, double ms) { std::printf("  %-58s %8.3f ms\n", what, ms); }
    // What the window pays for one dirty rectangle: JUCE paints every component under it, clipped to it.
    static void paintArea(juce::Component& root, juce::Rectangle<int> area)
    {
        juce::Image image(juce::Image::ARGB, root.getWidth(), root.getHeight(), true);
        juce::Graphics g(image);
        g.reduceClipRegion(area);
        root.paintEntireComponent(g, false);
    }

    // `profile` names one step to repeat for 20 s under a sampler (`sample`, Instruments) instead of the report.
    static void run(const juce::File& directory, const juce::String& profile = {})
    {
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        MainComponent main(directory.getChildFile("UIPerformance"));
        main.setSize(1600, 1000);
        auto& s = main.session;
        require(s.newComposition().wasOk(), "UI performance: a composition");
        const auto build = juce::Time::getMillisecondCounterHiRes();
        ProjectSession::NewTracks tracks;
        tracks.baseName = "Strings";
        for (const int count : { 64, 64, 64, 7 }) // at most 64 per request
        {
            tracks.count = count;
            require(s.addTracks(tracks).wasOk(), "UI performance: 200 tracks");
        }
        std::vector<ProjectSession::PartSpec> parts;
        for (int track = 1; track < 200; ++track)
            for (int i = 0; i < 25; ++i) parts.push_back({ track, 8.0 * i, 6.0 });
        require(s.addParts(parts).wasOk(), "UI performance: 4,975 parts");
        // The first track's starter part becomes the 10,000-note part the piano roll shows.
        require(s.selectTrack(0, false), "UI performance: first track");
        const auto part = s.selectedPart();
        require(part.isValid() && s.resizePart(part, 1250.0).wasOk(), "UI performance: a long part");
        std::vector<NoteValue> values;
        for (int i = 0; i < 10000; ++i) values.push_back({ i * 0.125, 0.25, 36 + (i * 7) % 60, 60 + i % 60 });
        std::vector<juce::ValueTree> added;
        require(s.addNotes(values, added).wasOk() && added.size() == 10000, "UI performance: 10,000 notes");
        std::printf("UI performance fixture: %d tracks, %zu parts, %zu notes in %.0f ms\n", s.trackNames().size(),
                    s.parts().size(), s.notes().size(), juce::Time::getMillisecondCounterHiRes() - build);

        main.addToDesktop(0);
        main.setVisible(true);
        main.setEditorOpen(true);
        main.showView(MainComponent::CentreView::editor);
        main.refresh();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        const auto arrangement = main.getLocalArea(&main.arrangement, main.arrangement.getLocalBounds());
        const auto roll = main.getLocalArea(&main.roll, main.roll.getLocalBounds());
        std::printf("  window 1600x1000, arrangement %dx%d, piano roll %dx%d\n", arrangement.getWidth(), arrangement.getHeight(),
                    roll.getWidth(), roll.getHeight());
        constexpr int reps = 15;
        const auto rollStrip = roll.withX(roll.getX() + roll.getWidth() / 2).withWidth(10);
        const auto strip = arrangement.withX(arrangement.getX() + arrangement.getWidth() / 2).withWidth(10);
        if (profile.isNotEmpty())
        {
            const std::map<juce::String, std::function<void()>> steps {
                { "roll-strip", [&] { paintArea(main, rollStrip); } },
                { "arrangement-strip", [&] { paintArea(main, strip); } },
                { "arrangement-refresh", [&] { main.arrangement.refresh(); } },
                { "mixer-refresh", [&] { main.mixer.refresh(); } },
                { "tick", [&] { (void) s.seek(4.0); main.timerCallback(); (void) s.seek(5.0); main.timerCallback(); } } };
            const auto found = steps.find(profile);
            require(found != steps.end(), "UI performance: a known profile step");
            if (profile == "mixer-refresh") main.setMixerOpen(true);
            if (profile.startsWith("editor-")) require(openEveryMidiPart(main), "UI performance: the project has MIDI parts");
            std::printf("profiling %s\n", profile.toRawUTF8());
            std::fflush(stdout);
            for (const auto until = juce::Time::getMillisecondCounterHiRes() + 20000; juce::Time::getMillisecondCounterHiRes() < until;)
                found->second();
            main.removeFromDesktop();
            return;
        }

        std::printf("Model reads\n");
        report("session.parts()", median(reps, [&](int) { (void) s.parts(); }));
        report("session.notes() (10,000)", median(reps, [&](int) { (void) s.notes(); }));
        report("session.trackNames()", median(reps, [&](int) { (void) s.trackNames(); }));

        std::printf("Arrangement\n");
        report("full paint", median(reps, [&](int) { paintArea(main, arrangement); }));
        // The playhead's two 10-px strips, as setPlayhead invalidates them.
        report("playhead strip (10 px x full height)", median(reps, [&](int) { paintArea(main, strip); }));
        report("refresh()", median(reps, [&](int) { main.arrangement.refresh(); }));

        std::printf("Piano roll (10,000 notes)\n");
        report("full paint", median(reps, [&](int) { paintArea(main, roll); }));
        report("playhead strip (10 px x full height)", median(reps, [&](int) { paintArea(main, rollStrip); }));
        report("refresh()", median(reps, [&](int) { main.roll.refresh(); }));
        main.roll.selectAll();
        report("full paint, every note selected", median(reps, [&](int) { paintArea(main, roll); }));
        report("playhead strip, every note selected", median(reps, [&](int) { paintArea(main, rollStrip); }));
        main.roll.refresh();

        std::printf("Transport tick (stopped)\n");
        report("MainComponent::timerCallback, playhead moving",
               median(reps * 4, [&](int i) { (void) s.seek(4.0 + i * 0.05); main.timerCallback(); }));
        if (s.play().wasOk())
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
            std::printf("Transport tick (playing)\n");
            report("MainComponent::timerCallback", median(reps * 4, [&](int) { main.timerCallback(); }));
            report("PianoRoll::setPlayhead", median(reps * 4, [&](int i) { main.roll.setPlayhead(4.0 + i * 0.05); }));
            report("Arrangement::setPlayhead", median(reps * 4, [&](int i) { main.arrangement.setPlayhead(4.0 + i * 0.05); }));
            s.stop();
        }
        else std::printf("  (no playback device: playing tick not measured)\n");

        std::printf("Mixer (200 channels)\n");
        main.setMixerOpen(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        const auto mixer = main.getLocalArea(&main.mixer, main.mixer.getLocalBounds());
        report("full paint", median(reps, [&](int) { paintArea(main, mixer); }));
        report("timerCallback (meters)", median(reps * 4, [&](int) { main.mixer.timerCallback(); }));
        report("refresh()", median(reps, [&](int) { main.mixer.refresh(); }));
        main.removeFromDesktop();
    }

    // The arrangement with every track fitted and zoomed in 4x, scrolled sideways in 40-px steps (the first call
    // fits and zooms): each step's time (the move and its paint) and x, slowest last.
    static std::vector<std::pair<double, int>> scrollSideways(MainComponent& main, juce::Rectangle<int> arrangement)
    {
        auto& view = main.arrangement.viewport;
        if (!main.arrangement.fitActive(command::fitArrangementHeight))
        {
            main.arrangement.fitHeight();
            main.arrangement.zoom(4.0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        }
        const int y = view.getViewPositionY(), end = view.getViewedComponent()->getWidth() - view.getViewWidth();
        std::vector<std::pair<double, int>> steps;
        for (int x = 0; x <= end; x += 40)
        {
            // The scroll itself (the view's own layout on the move) and the repaint it asks for.
            const auto start = juce::Time::getMillisecondCounterHiRes();
            view.setViewPosition(x, y);
            paintArea(main, arrangement);
            steps.emplace_back(juce::Time::getMillisecondCounterHiRes() - start, x);
        }
        std::sort(steps.begin(), steps.end());
        return steps;
    }
    // D143: what a display frame costs while the transport runs, at 2560x1440: the playhead alone (its old and new
    // strips) and continuous scrolling (the whole view). The playhead is moved by hand: nothing sounds.
    static void playingFrames(MainComponent& main, bool inRoll)
    {
        const auto size = main.getBounds();
        main.setSize(2560, 1440);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        juce::Component& shown = inRoll ? static_cast<juce::Component&>(main.roll) : main.arrangement;
        const auto area = main.getLocalArea(&shown, shown.getLocalBounds());
        const auto step = 0.55 / main.arrangement.viewScale(); // half a pixel: 80 px/s at 144 Hz
        const auto move = [&](double beat)
        {
            main.roll.movePlayhead(beat);
            main.arrangement.movePlayhead(beat);
            main.projectOverview.setPlayhead(beat);
        };
        std::printf("%s at 2560x1440, one playing frame\n", inRoll ? "Editor" : "Sequencer");
        report("the playhead alone", median(200, [&](int i)
        {
            move(8.0 + i * step);
            const auto x = juce::roundToInt(main.arrangement.localXOfBeatExact(main.shownBeat)) + main.arrangement.getX();
            paintArea(main, area.withX(x - 6).withWidth(12));
        }));
        main.scrollFollow.restart();
        double beat = main.arrangement.visibleBeatRange().second, frame = 1000;
        for (int i = 0; i < 100; ++i) move(main.followContinuously(beat, frame += 0.007, ScrollFollow::Jump::none)); // centred
        std::vector<double> times;
        for (int i = 0; i < 400; ++i)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            move(main.followContinuously(beat += step * 2, frame += 0.007, ScrollFollow::Jump::none));
            paintArea(main, area);
            times.push_back(juce::Time::getMillisecondCounterHiRes() - start);
        }
        require(main.scrollFollow.pinned(), "D143: the view scrolls under the playhead");
        std::sort(times.begin(), times.end());
        report("continuous scrolling, median", times[times.size() / 2]);
        report("continuous scrolling, 99th percentile", times[times.size() * 99 / 100]);
        main.scrollFollow.restart();
        main.setBounds(size);
    }
    // The same measures on a real project (a copy: opening may write caches next to it).
    static void runProject(const juce::File& document, const juce::String& profile = {})
    {
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        MainComponent main(document.getParentDirectory().getChildFile("UIPerformanceSettings"));
        main.setSize(1600, 1000);
        auto& s = main.session;
        const auto opening = juce::Time::getMillisecondCounterHiRes();
        require(s.open(document).wasOk(), "UI performance: the project opens");
        main.documentOpened();
        main.addToDesktop(0);
        main.setVisible(true);
        main.refresh();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(3000); // waveform proxies, thumbnails
        std::printf("Project %s: %d tracks, %zu parts, opened in %.0f ms\n", document.getFullPathName().toRawUTF8(),
                    s.trackNames().size(), s.parts().size(), juce::Time::getMillisecondCounterHiRes() - opening);
        const auto arrangement = main.getLocalArea(&main.arrangement, main.arrangement.getLocalBounds());
        const auto strip = arrangement.withX(arrangement.getX() + arrangement.getWidth() / 2).withWidth(10);
        constexpr int reps = 15;
        if (profile == "panels") { panels(main); main.removeFromDesktop(); return; }
        if (profile.isNotEmpty())
        {
            const std::map<juce::String, std::function<void()>> steps {
                { "arrangement-paint", [&] { paintArea(main, arrangement); } },
                { "arrangement-strip", [&] { paintArea(main, strip); } },
                { "arrangement-scroll", [&] { (void) scrollSideways(main, arrangement); } },
                { "rack-drag", [&] { static const auto step = rackDrag(main); static int k = 0; if (step) step(k++); } },
                { "editor-paint", [&] { paintArea(main, main.getLocalArea(&main.roll, main.roll.getLocalBounds())); } },
                { "editor-hover", [&] { static const auto step = rollHover(main); static int k = 0; step(k++); } },
                { "arrangement-refresh", [&] { main.arrangement.refresh(); } },
                { "refresh", [&] { main.refresh(); } },
                { "mixer-refresh", [&] { main.mixer.refresh(); } },
                { "tick", [&] { (void) s.seek(4.0); main.timerCallback(); (void) s.seek(5.0); main.timerCallback(); } } };
            const auto found = steps.find(profile);
            require(found != steps.end(), "UI performance: a known profile step");
            if (profile == "mixer-refresh") main.setMixerOpen(true);
            if (profile.startsWith("editor-")) require(openEveryMidiPart(main), "UI performance: the project has MIDI parts");
            std::printf("profiling %s\n", profile.toRawUTF8());
            std::fflush(stdout);
            for (const auto until = juce::Time::getMillisecondCounterHiRes() + 20000; juce::Time::getMillisecondCounterHiRes() < until;)
                found->second();
            main.removeFromDesktop();
            return;
        }
        std::printf("Model reads\n");
        report("session.parts()", median(reps, [&](int) { (void) s.parts(); }));
        report("session.trackNames()", median(reps, [&](int) { (void) s.trackNames(); }));
        std::printf("Arrangement\n");
        report("full paint", median(reps, [&](int) { paintArea(main, arrangement); }));
        report("playhead strip (10 px x full height)", median(reps, [&](int) { paintArea(main, strip); }));
        report("arrangement.refresh()", median(reps, [&](int) { main.arrangement.refresh(); }));
        report("MainComponent::refresh()", median(reps, [&](int) { main.refresh(); }));
        report("MainComponent::timerCallback, playhead moving",
               median(reps * 4, [&](int i) { (void) s.seek(4.0 + i * 0.05); main.timerCallback(); }));
        for (const int pass : { 1, 2 })
        {
            // Every track fitted into the window, zoomed in 4x, then a sideways scroll in 40-px steps: each step
            // repaints the view. The second pass scrolls over what the first one drew. A window never in front may be
            // throttled by macOS after a second or so: compare runs on their first steps, or time a fixed loop beside them.
            const auto steps = scrollSideways(main, arrangement);
            std::printf("Arrangement, heights fitted, zoomed in, scrolling sideways, pass %d (%zu steps)\n", pass, steps.size());
            if (steps.empty()) continue;
            report("median step", steps[steps.size() / 2].first);
            report("slowest step", steps.back().first);
            // The frame budgets of a 144 Hz display: one frame is 6.9 ms, two are 13.8 ms.
            const auto over = [&steps](double ms) { return std::count_if(steps.begin(), steps.end(), [ms](const auto& step) { return step.first > ms; }); };
            std::printf("  steps over 6.9 ms: %ld, over 13.8 ms: %ld\n", static_cast<long>(over(6.9)), static_cast<long>(over(13.8)));
            for (size_t i = steps.size(); i-- > 0 && i + 4 > steps.size();)
                std::printf("    %8.3f ms at x %d\n", steps[i].first, steps[i].second);
        }
        playingFrames(main, false);
        std::printf("Mixer\n");
        main.setMixerOpen(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        const auto mixer = main.getLocalArea(&main.mixer, main.mixer.getLocalBounds());
        report("full paint", median(reps, [&](int) { paintArea(main, mixer); }));
        report("timerCallback (meters)", median(reps * 4, [&](int) { main.mixer.timerCallback(); }));
        report("refresh()", median(reps, [&](int) { main.mixer.refresh(); }));
        main.setMixerOpen(false);
        if (openEveryMidiPart(main))
        {
            const auto roll = main.getLocalArea(&main.roll, main.roll.getLocalBounds());
            std::printf("Editor, every MIDI part open (%zu notes)\n", main.session.notes().size());
            report("full paint", median(reps, [&](int) { paintArea(main, roll); }));
            report("refresh()", median(reps, [&](int) { main.roll.refresh(); }));
            report("pointer move and its repaint", median(reps * 4, rollHover(main)));
            report("MainComponent::timerCallback", median(reps * 4, [&](int i) { (void) s.seek(4.0 + i * 0.05); main.timerCallback(); }));
            playingFrames(main, true);
            main.showView(MainComponent::CentreView::sequencer);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
        }
        viewSwitches(main);
        panels(main);
        if (const auto step = rackDrag(main))
        {
            std::printf("FX Racks, a node dragged 2 px per event\n");
            report("one drag event and the repaint it asks for", median(reps * 4, step));
        }
        main.removeFromDesktop();
    }
    // Composer report 2026-12-21: every MIDI part of the project selected and open in the Editor felt slow. Opens them.
    static bool openEveryMidiPart(MainComponent& main)
    {
        std::vector<juce::ValueTree> midi;
        for (const auto& part : main.session.parts()) if (!part.audio) midi.push_back(part.identity);
        if (midi.empty()) return false;
        main.session.selectParts(midi, midi.front());
        main.showView(MainComponent::CentreView::editor);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(1200);
        return true;
    }
    // One pointer move over the roll's grid, as the window delivers it, and the repaint it asks for.
    static std::function<void(int)> rollHover(MainComponent& main)
    {
        const auto area = main.getLocalArea(&main.roll, main.roll.getLocalBounds());
        return [&main, area](int i)
        {
            const auto at = juce::Point<float>(static_cast<float>(area.getX() + 200 + (i * 7) % std::max(1, area.getWidth() - 260)),
                                               static_cast<float>(area.getCentreY() + (i * 5) % 120 - 60));
            auto* target = main.getComponentAt(at.toInt());
            if (target == nullptr) return;
            const auto local = target->getLocalPoint(&main, at);
            const auto now = juce::Time::getCurrentTime();
            juce::MouseEvent move(juce::Desktop::getInstance().getMainMouseSource(), local, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                  target, target, now, local, now, 0, false);
            target->mouseMove(move);
            paintArea(main, area);
        };
    }
    // What a view switch costs the message thread before its transition can start: the call returns once the
    // old picture is taken and the new view laid out.
    static void viewSwitches(MainComponent& main)
    {
        using View = MainComponent::CentreView;
        (void) main.session.selectTrack(0, false);
        std::printf("View switches (the call, until the transition can start)\n");
        const std::pair<const char*, View> steps[] { { "Sequencer -> Editor", View::editor }, { "Editor -> FX Racks", View::racks },
                                                      { "FX Racks -> Sequencer", View::sequencer }, { "Sequencer -> Editor", View::editor },
                                                      { "Editor -> Sequencer", View::sequencer } };
        for (const auto& [name, view] : steps)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            main.showView(view);
            report(name, juce::Time::getMillisecondCounterHiRes() - start);
            // A frame in the middle of the transition: what the window paints while it runs.
            juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
            const auto area = main.getLocalArea(&main.arrangement, main.arrangement.getLocalBounds());
            report("   one frame mid-transition", median(5, [&](int) { paintArea(main, area); }));
            juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
        }
    }
    // The Browser and the Mixer opening and closing at 2560x1440: the call that starts the glide, then each of its
    // frames, which lays the window out and repaints it.
    static void panels(MainComponent& main)
    {
        const auto size = main.getBounds();
        main.setSize(2560, 1440);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
        const auto glide = [&](const char* name, style::motion::Tween& shown, float open, const std::function<void()>& toggle)
        {
            std::printf("%s, open and close\n", name);
            for (const char* call : { "the call that opens", "the call that closes" })
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                toggle();
                report(call, juce::Time::getMillisecondCounterHiRes() - start);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
            }
            toggle();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
            constexpr int frames = 40;
            const auto at = [&](int i) { shown.jump(open * static_cast<float>(1 + i % (frames - 2)) / frames); };
            report("one frame: the layout", median(frames, at));
            report("one frame: the paint", median(frames, [&](int) { paintArea(main, main.getLocalBounds()); }));
            shown.jump(open);
            toggle();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
        };
        glide("Browser", main.dockShown, 1.0f, [&] { main.commands.invoke(command::showBrowser); });
        glide("Mixer", main.lowerShown, static_cast<float>(main.lowerPanelHeight()), [&] { main.commands.invoke(command::showMixer); });
        main.setBounds(size);
    }
    // The first track with a rack shown in FX Racks; the step drags its first node by 2 px and paints the
    // area the drag invalidated, as one pointer event costs. Empty when no track has a rack.
    static std::function<void(int)> rackDrag(MainComponent& main)
    {
        auto& s = main.session;
        for (int i = 0; i < s.trackNames().size(); ++i)
            if (!s.racks(s.trackIdentity(i)).empty())
            {
                (void) s.selectTrack(i, false);
                main.showView(MainComponent::CentreView::racks);
                main.refresh();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                auto views = main.rackEditor.nodeViews(0);
                auto* graph = main.rackEditor.graphOf(0);
                if (views.size() < 3 || graph == nullptr) return {};
                auto* node = views[1];
                const auto event = [](juce::Component& c, juce::Point<float> p)
                {
                    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                            1.0f, 0, 0, 0, 0, &c, &c, juce::Time::getCurrentTime(), { 30.0f, 10.0f }, juce::Time::getCurrentTime(), 1, false);
                };
                node->mouseDown(event(*node, { 30.0f, 10.0f }));
                auto* area = main.rackEditor.viewportOf(0);
                std::printf("  FX Racks: track %d, %zu nodes, graph %dx%d\n", i, views.size(), graph->getWidth(), graph->getHeight());
                return [&main, node, area, event](int k)
                {
                    node->mouseDrag(event(*node, { 30.0f + static_cast<float>((k % 40) * 2), 10.0f }));
                    paintArea(main, main.getLocalArea(area, area->getLocalBounds()));
                };
            }
        return {};
    }
};
} // namespace composer
