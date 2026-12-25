// D149: the icons of tracks and folders. Every change is one undo step, however many tracks it covers.
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include "TrackIcons.h"

namespace composer
{
std::vector<juce::ValueTree> ProjectSession::iconTargets(const std::vector<juce::ValueTree>& tracks, const juce::String& folderID) const
{
    std::vector<juce::ValueTree> targets;
    if (edit == nullptr) return targets;
    if (!tracks.empty())
        for (auto* track : channelTracks(*edit))
            if (std::find(tracks.begin(), tracks.end(), track->state) != tracks.end() && trackRole::acceptsClips(trackRole::read(track->state)))
                targets.push_back(track->state);
    if (folderID.isNotEmpty())
        for (const auto& definition : edit->state.getChildWithName(trackFolder::list))
            if (definition.hasType(trackFolder::folder) && definition[trackFolder::id].toString() == folderID) targets.push_back(definition);
    return targets;
}

juce::Result ProjectSession::setTrackIcons(const std::vector<juce::ValueTree>& targets, const std::vector<juce::String>& icons)
{
    if (targets.empty() || targets.size() != icons.size()) return juce::Result::fail("Select a MIDI or audio track, or a folder.");
    std::vector<size_t> changed;
    for (size_t i = 0; i < targets.size(); ++i) if (trackIcons::read(targets[i]) != icons[i]) changed.push_back(i);
    if (changed.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(changed.size() == 1 ? "Track icon" : "Track icons");
    for (const auto i : changed)
    {
        auto target = targets[i];
        if (icons[i].isEmpty()) target.removeProperty(trackIcons::property, &history);
        else target.setProperty(trackIcons::property, icons[i], &history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
}
