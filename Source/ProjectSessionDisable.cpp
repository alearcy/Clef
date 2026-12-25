#include "ProjectSession.h"
#include "TrackDisable.h"

// D83 disable. A disabled track (its own flag, or a folder's: Source/TrackDisable.h) leaves the playback and render
// graphs (the build-local EditNodeBuilder skips it) and every hosted plugin on it is unloaded through Tracktion's
// own plugin `process` flag, as a freeze does: the state stays in the document, the instance goes, and a document
// that opens does not create it. Each plugin the disable unloaded is marked, so enabling loads those again and
// leaves alone a plugin a freeze unloaded. Only the flags are undoable: the plugins follow them (reconcileDisabled)
// after every change, Undo and Redo included. Message thread only.
namespace composer
{
namespace te = tracktion;
std::vector<te::ExternalPlugin*> hostedIn(te::Plugin&); // ProjectSessionFreeze.cpp
void settleProcessing(te::ExternalPlugin&);             // ProjectSessionFreeze.cpp

bool ProjectSession::trackDisabled(const juce::ValueTree& identity) const
{
    auto* track = edit ? channelOf(identity) : nullptr;
    return track != nullptr && trackDisable::effective(edit->state, track->state);
}

juce::String ProjectSession::disablingFolder(const juce::ValueTree& identity) const
{
    auto* track = edit ? channelOf(identity) : nullptr;
    if (track == nullptr) return {};
    // A folder's bus row stands for its folder: it is "disabled by" a folder only when one around it is.
    if (const auto own = trackDisable::folderOfBus(edit->state, track->state); own.isNotEmpty()) return folderDisablingParent(own);
    return trackDisable::byFolder(edit->state, track->state);
}

bool ProjectSession::folderDisabled(const juce::String& id) const { return trackDisable::own(findFolderTree(id)); }

juce::String ProjectSession::folderDisablingParent(const juce::String& id) const
{
    return edit ? trackDisable::disablingFolder(edit->state, findFolderTree(id)[trackFolder::parent].toString()) : juce::String();
}

bool ProjectSession::disabledOwn(const juce::ValueTree& identity) const
{
    auto* track = edit ? channelOf(identity) : nullptr;
    if (track == nullptr) return false;
    if (const auto own = trackDisable::folderOfBus(edit->state, track->state); own.isNotEmpty()) return folderDisabled(own);
    return trackDisable::own(track->state);
}

juce::String ProjectSession::disableRefusal(const juce::ValueTree& identity) const
{
    auto* track = edit ? channelOf(identity) : nullptr;
    if (track == nullptr) return "Track no longer exists.";
    if (trackRole::read(track->state) == TrackRole::master) return "The master track cannot be disabled.";
    if (trackRole::read(track->state) == TrackRole::output) return "An output channel is disabled with its instrument track."; // D150
    if (isRecording()) return "Stop recording before disabling or enabling tracks.";
    if (static_cast<bool>(track->state["composerFrozen"])) return "Frozen. Unfreeze to disable.";
    if (const auto by = disablingFolder(identity); by.isNotEmpty()) return "Disabled by folder " + folder(by).name + ".";
    return {};
}

juce::Result ProjectSession::setTracksDisabled(const std::vector<juce::ValueTree>& tracks, const std::vector<juce::String>& folders,
                                               bool disabled)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before disabling or enabling tracks.");
    std::vector<juce::ValueTree> states;
    juce::String refusal;
    const auto add = [&states](const juce::ValueTree& state)
    {
        if (state.isValid() && std::find(states.begin(), states.end(), state) == states.end()) states.push_back(state);
    };
    for (const auto& identity : tracks)
    {
        auto* track = channelOf(identity);
        if (track == nullptr) continue;
        if (const auto why = disableRefusal(identity); why.isNotEmpty()) { refusal = why; continue; }
        // A folder's bus disables its folder: members and bus together.
        const auto own = trackDisable::folderOfBus(edit->state, track->state);
        const auto state = own.isNotEmpty() ? findFolderTree(own) : track->state;
        if (trackDisable::own(state) != disabled) add(state);
    }
    for (const auto& id : folders)
        if (const auto definition = findFolderTree(id); definition.isValid())
        {
            if (const auto by = folderDisablingParent(id); by.isNotEmpty()) { refusal = "Disabled by folder " + folder(by).name + "."; continue; }
            if (trackDisable::own(definition) != disabled) add(definition);
        }
    if (states.empty())
        return refusal.isNotEmpty() ? juce::Result::fail(refusal)
                                    : juce::Result::fail(disabled ? "Select a track to disable." : "Select a disabled track.");
    stop();
    auto& history = edit->getUndoManager();
    const bool several = states.size() > 1 || (states.size() == 1 && states.front().hasType(trackFolder::folder));
    history.beginNewTransaction(disabled ? (several ? "Disable tracks" : "Disable track") : (several ? "Enable tracks" : "Enable track"));
    for (auto& state : states)
    {
        if (disabled) state.setProperty(trackDisable::property, true, &history);
        else state.removeProperty(trackDisable::property, &history);
    }
    // The arm and monitor go in the same step, so Undo brings them back.
    for (auto* track : channelTracks(*edit))
        if (disabled && trackDisable::effective(edit->state, track->state))
        {
            if (static_cast<bool>(track->state["composerRecordArm"])) track->state.setProperty("composerRecordArm", false, &history);
            if (static_cast<bool>(track->state["composerAudioMonitor"])) track->state.setProperty("composerAudioMonitor", false, &history);
        }
    reconcileDisabled();
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::reconcileDisabled()
{
    if (!edit) return;
    if (const auto generation = editGeneration(); generation == disabledGeneration) return;
    // Derived from the flags, so it holds after any change that moves a track into or out of a disabled folder
    // (membership, a new track, a preset, Undo, a document that opens); the writes stay out of the history.
    std::unordered_set<std::uint64_t> now;
    for (auto* track : channelTracks(*edit))
    {
        const bool off = trackDisable::effective(edit->state, track->state);
        if (off)
        {
            now.insert(track->itemID.getRawID());
            // A disabled track neither records nor monitors.
            if (static_cast<bool>(track->state["composerRecordArm"])) track->state.setProperty("composerRecordArm", false, nullptr);
            if (static_cast<bool>(track->state["composerAudioMonitor"])) track->state.setProperty("composerAudioMonitor", false, nullptr);
        }
        for (auto* plugin : track->pluginList)
            for (auto* external : hostedIn(*plugin))
            {
                if (off && external->isProcessingEnabled())
                {
                    // The state goes into the document first: the instance is deleted with the flag.
                    external->flushPluginStateToValueTree();
                    if (external->windowState != nullptr) external->windowState->closeWindowExplicitly();
                    external->state.setProperty(trackDisable::unloaded, true, nullptr);
                    external->state.setProperty(te::IDs::process, false, nullptr);
                    settleProcessing(*external);
                    freezeUnloaded.insert(external->itemID.getRawID());
                }
                else if (!off && static_cast<bool>(external->state[trackDisable::unloaded]))
                {
                    external->state.removeProperty(trackDisable::unloaded, nullptr);
                    external->state.setProperty(te::IDs::process, true, nullptr);
                    settleProcessing(*external);
                    freezeUnloaded.erase(external->itemID.getRawID());
                }
            }
    }
    if (now != disabledSeen)
    {
        disabledSeen = std::move(now);
        edit->restartPlayback();
        updateMidiInputs();
        updateAudioInputs();
    }
    disabledGeneration = editGeneration();
}
}
