#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <functional>
#include <utility>
#include <vector>

namespace composer::trackAra
{
// D123: an audio track's ARA slot is a Composer property of its Tracktion track state (the plugin's identifier as
// D88's quarantine knows plugins, and its name for when it is not installed). Tracktion's ARA is per clip: the slot
// only decides which of the track's parts use ARA and with which plugin.
inline const juce::Identifier plugin { "composerAraTrack" }, pluginName { "composerAraTrackName" };
// On a part's clip state: it uses the track's plugin and changes with the slot (follows), or Remove ARA took it out
// of the slot's plugin and it does not enter again by itself (excluded). A part in ARA without `follows` has its own
// plugin. D87 projects have neither and open with own-plugin parts.
inline const juce::Identifier follows { "composerAraFollows" }, excluded { "composerAraExcluded" };

// Audio parts that land on a track (recorded, imported, pasted, split, moved or copied in) are collected here and
// settled on the next message, inside the edit that added them: their transaction is still the open one. Undo and
// redo restore parts as they were and are never collected.
struct Watch final : juce::ValueTree::Listener, private juce::AsyncUpdater
{
    juce::ValueTree watched;
    juce::UndoManager* history = nullptr;
    std::vector<juce::ValueTree> pending;
    std::function<void()> onPending;
    ~Watch() override { cancelPendingUpdate(); watched.removeListener(this); }
    void watch(const juce::ValueTree& editState, juce::UndoManager* undo)
    {
        history = undo;
        if (watched == editState) return;
        watched.removeListener(this);
        watched = editState;
        watched.addListener(this);
        pending.clear();
    }
    void valueTreeChildAdded(juce::ValueTree& parent, juce::ValueTree& child) override
    {
        static const juce::Identifier track { "TRACK" }, audioClip { "AUDIOCLIP" };
        if (!parent.hasType(track) || !child.hasType(audioClip)) return;
        if (history != nullptr && history->isPerformingUndoRedo()) return;
        pending.push_back(child);
        triggerAsyncUpdate();
    }
    std::vector<juce::ValueTree> take() { cancelPendingUpdate(); return std::exchange(pending, {}); }

private:
    void handleAsyncUpdate() override { if (onPending) onPending(); }
};
}
