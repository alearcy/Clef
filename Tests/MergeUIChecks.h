#pragma once
#include "BounceUIChecks.h"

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
        for (int i = 0; i < 1500 && session.trackNames().size() == tracks; ++i) UI::pump(20);
        for (int i = 0; i < 1500 && main.rendering; ++i) UI::pump(20);
        UI::pump(50);
        require(session.trackNames().size() == tracks + 1 && session.trackName(session.trackIdentity(indexOf(right) + 1)) == "Cello L + Cello R"
                && session.trackMuted(left) && session.trackMuted(right) && session.undoDescription() == "Merge Mono Tracks to Stereo",
                "D127 UI: the merged track below, the sources muted, one undo step");
        std::cout << "D127 merge in the window PASS\n";
    }
};
}
