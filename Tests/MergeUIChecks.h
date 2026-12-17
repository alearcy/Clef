#pragma once
#include "BounceUIChecks.h"
#include "TrackSourceRow.h"

namespace composer
{
// D127 part 1 in the real window: the command (registry, default key, availability), the dialog opened from a
// track's menu, the merge behind the card, and the refusal for a stereo source.
struct MergeUIChecks
{
    using UI = AudioEditingUIChecks;
    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("MergeUISources");
        sources.createDirectory();
        MainComponent main(directory.getChildFile("MergeUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D127 UI fixture");
        require(main.commands.find(command::mergeMonoTracks) != nullptr && main.commands.shortcut(command::mergeMonoTracks).isNotEmpty()
                && !main.commands.search("merge mono").empty(), "D127 UI: registered, with a default key, found by search");
        const auto indexOf = [&](const juce::ValueTree& t) { for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == t) return i; return -1; };
        const auto audioTrack = [&](const juce::String& name, int channels) {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk(), "D127 UI: a track");
            const auto t = session.selectedTrackIdentity();
            main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile(name + ".wav"), 48000, channels, 3.0, 0.3f) }, t, 0);
            UI::settle(main);
            return t;
        };
        const auto left = audioTrack("Cello L", 1), right = audioTrack("Cello R", 1), pad = audioTrack("Pad", 2);
        const auto select = [&](const juce::ValueTree& a, const juce::ValueTree& b) {
            require(session.selectTrack(indexOf(a)) && session.selectTrack(indexOf(b), true), "D127 UI: two tracks selected");
            main.refresh();
        };
        require(session.selectTrack(indexOf(left)), "D127 UI: one track");
        main.refresh();
        require(!main.commands.enabled(command::mergeMonoTracks), "D127 UI: unavailable with one track");
        select(right, pad);
        main.arrangement.onTrackCommand(command::mergeMonoTracks, right);
        UI::pump(50);
        require(main.mergeWindow == nullptr, "D127 UI: a stereo source opens no dialog");

        select(left, right);
        main.arrangement.onTrackCommand(command::mergeMonoTracks, left);
        require(main.mergeWindow != nullptr, "D127 UI: the dialog opens from the track menu");
        auto* dialog = dynamic_cast<MergeDialog*>(main.mergeWindow->getContentComponent());
        require(dialog != nullptr && !dialog->swapButton().getToggleState(), "D127 UI: Swap starts off");
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(dialog->createComponentSnapshot(dialog->getLocalBounds()), renders.getChildFile("merge-dialog.png"));
        }
        const int tracks = session.trackNames().size();
        require(dialog->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "D127 UI: Return merges");
        for (int i = 0; i < 1500 && (session.trackNames().size() < tracks + 1 || main.rendering); ++i) UI::pump(20);
        UI::pump(50);
        require(session.trackNames().size() == tracks + 1, ("D127 UI: one merged track added (" + juce::String(session.trackNames().size() - tracks) + ")").toRawUTF8());
        const auto below = session.trackName(session.trackIdentity(indexOf(right) + 1));
        require(below == "Cello L + Cello R", ("D127 UI: the merged track below the sources (found \"" + below + "\")").toRawUTF8());
        require(session.trackMuted(left) && session.trackMuted(right), "D127 UI: the sources muted");
        require(session.undoDescription() == "Merge Mono Tracks to Stereo", ("D127 UI: one undo step (found \"" + session.undoDescription() + "\")").toRawUTF8());
        std::cout << "D127 merge in the window PASS\n";

        // Part 2: the commands, the Resample dialog from a track's menu, and a source row.
        require(main.commands.find(command::resampleSelected) != nullptr && !main.commands.search("resample").empty()
                && main.commands.find(command::trackInputSources) != nullptr && !main.commands.search("track input sources").empty(),
                "D127 UI: Resample and Track Input Sources found by search");
        select(left, right);
        const int before = session.trackNames().size();
        main.arrangement.onTrackCommand(command::resampleSelected, left);
        require(main.resampleWindow != nullptr, "D127 UI: the Resample dialog opens from the track menu");
        auto* resample = dynamic_cast<ResampleDialog*>(main.resampleWindow->getContentComponent());
        require(resample != nullptr && !resample->chosen().sum && !resample->chosen().online, "D127 UI: stems, offline by default");
        if (renders != juce::File())
            UI::write(resample->createComponentSnapshot(resample->getLocalBounds()), renders.getChildFile("resample-dialog.png"));
        require(resample->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "D127 UI: Return resamples");
        // The stems arrive one by one: wait for both and the end of the render, not for the first change.
        for (int i = 0; i < 1500 && (session.trackNames().size() < before + 2 || main.rendering); ++i) UI::pump(20);
        UI::pump(50);
        require(session.trackNames().size() == before + 2, ("D127 UI: two stems added (" + juce::String(session.trackNames().size() - before) + ")").toRawUTF8());
        require(session.undoDescription() == "Resample", ("D127 UI: Resample is one undo step (found \"" + session.undoDescription() + "\")").toRawUTF8());
        const auto stem = session.trackName(session.trackIdentity(indexOf(left) + 1));
        require(stem == "Cello L Resample", ("D127 UI: a stem below each source (found \"" + stem + "\")").toRawUTF8());

        const auto eligible = session.trackInputSources(right);
        require(!eligible.empty(), "D127 UI: eligible sources");
        using Action = TrackSourceRow::Action;
        Action chosen = Action::toggle;
        TrackSourceRow row(eligible.front(), [&](Action a) { chosen = a; });
        row.setSize(300, 24);
        row.choose(Action::link);
        require(chosen == Action::link, "D127 UI: a source row links");
        require(session.setTrackInputSource(right, pad, true).wasOk(), "D127 UI: a linked source");
        if (renders != juce::File())
        {
            const auto rows = session.trackInputSources(right);
            juce::Component sheet;
            sheet.setSize(300, 24 * static_cast<int>(rows.size()));
            std::vector<std::unique_ptr<TrackSourceRow>> shown;
            for (const auto& source : rows)
            {
                shown.push_back(std::make_unique<TrackSourceRow>(source, [](Action) {}));
                sheet.addAndMakeVisible(*shown.back());
                shown.back()->setBounds(0, 24 * static_cast<int>(shown.size() - 1), 300, 24);
            }
            sheet.setOpaque(false);
            juce::Image image(juce::Image::RGB, sheet.getWidth() * 2, sheet.getHeight() * 2, true);
            juce::Graphics g(image);
            g.fillAll(palette::surface);
            g.addTransform(juce::AffineTransform::scale(2.0f));
            sheet.paintEntireComponent(g, true);
            UI::write(image, renders.getChildFile("track-sources.png"));
        }
        std::cout << "D127 resample in the window PASS\n";
    }
};
}
