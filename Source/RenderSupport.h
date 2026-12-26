#pragma once
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#include <tracktion_engine/tracktion_engine.h>
#include "LinkedTracks.h"
#include <functional>
#include <vector>

// Shared by the renders that run in the live Edit (D79 glue, D80 render, D81 freeze, D82 bounce, D87 ARA): message
// thread only.
namespace composer::renderSupport
{
// Runs the message loop until `done`: the render thread reports through it.
inline bool pumpUntil(const std::function<bool()>& done, double timeoutSeconds)
{
    const auto start = juce::Time::getMillisecondCounterHiRes();
    while (!done())
    {
        if (juce::Time::getMillisecondCounterHiRes() - start > timeoutSeconds * 1000.0) return false;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    }
    return true;
}

// Property writes with no undo, put back in reverse order when the scope ends.
class StateRestore
{
public:
    StateRestore() = default;
    StateRestore(const StateRestore&) = delete;
    StateRestore& operator=(const StateRestore&) = delete;
    ~StateRestore()
    {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it)
        {
            if (it->had) it->tree.setProperty(it->id, it->value, nullptr);
            else it->tree.removeProperty(it->id, nullptr);
        }
    }
    void set(juce::ValueTree tree, const juce::Identifier& id, const juce::var& value)
    {
        if (!tree.isValid()) return;
        saved.push_back({ tree, id, tree.getProperty(id), tree.hasProperty(id) });
        tree.setProperty(id, value, nullptr);
    }
private:
    struct Saved { juce::ValueTree tree; juce::Identifier id; juce::var value; bool had; };
    std::vector<Saved> saved;
};

// D150: a render mutes the tracks it leaves out, and a muted instrument silences its output channels. A channel the
// render does hear plays on its own terms: `chosen` ones even when the composer muted the instrument, the others
// (what feeds a chosen bus) only if they did not. Call it before the render's own mutes.
inline void playOutputsAlone(tracktion::Edit& edit, StateRestore& restore, const juce::Array<tracktion::AudioTrack*>& chosen)
{
    for (auto* track : tracktion::getAudioTracks(edit))
        if (auto* instrument = outputChannel::instrumentOf(*track); instrument != nullptr && (chosen.contains(track) || !instrument->isMuted(false)))
            restore.set(track->state, outputChannel::aloneID, true);
}

// The tracks a stem is heard through: the chosen ones and every unmuted track that feeds them by its output.
inline juce::Array<tracktion::AudioTrack*> heardThrough(juce::Array<tracktion::AudioTrack*> heard)
{
    for (int i = 0; i < heard.size(); ++i)
        for (auto* input : heard[i]->getInputTracks())
            if (auto* audio = dynamic_cast<tracktion::AudioTrack*>(input); audio != nullptr && !audio->isMuted(false) && !linkedTrack::linkOf(*audio)) heard.addIfNotAlreadyThere(audio);
    return heard;
}

// D150: an output channel in a stem needs its instrument track, unheard. Call it before createRenderJob.
inline void addInstruments(tracktion::RenderSpecification& spec, const juce::Array<tracktion::AudioTrack*>& heard)
{
    for (auto* track : heard)
        if (auto* instrument = outputChannel::instrumentOf(*track); instrument != nullptr && !heard.contains(instrument))
            spec.mutedTracks.addIfNotAlreadyThere(instrument->itemID);
}

// D151: the tracks that play the instruments heard on these tracks, directly or through their output channels.
inline juce::Array<tracktion::AudioTrack*> linkedTo(const juce::Array<tracktion::AudioTrack*>& heard)
{
    juce::Array<tracktion::AudioTrack*> result;
    for (auto* track : heard)
    {
        auto* instrument = outputChannel::instrumentOf(*track);
        for (auto* linked : linkedTrack::tracksOf(instrument != nullptr ? *instrument : *track)) result.addIfNotAlreadyThere(linked);
    }
    return result;
}

// D151: an instrument in a render is played by its linked tracks too, each under its own mute; they have no sound for
// the render to silence. Call it right after createRenderJob.
inline void playLinkedTracks(tracktion::Edit& edit, tracktion::PlannedRenderJob& job)
{
    auto& wanted = job.params.tracksToDo;
    if (wanted.isZero()) return; // the whole Edit
    const auto all = tracktion::getAllTracks(edit);
    juce::Array<tracktion::AudioTrack*> inside;
    for (int i = 0; i < all.size(); ++i)
        if (auto* track = dynamic_cast<tracktion::AudioTrack*>(all[i]); track != nullptr && wanted[i]) inside.add(track);
    for (auto* linked : linkedTo(inside))
    {
        wanted.setBit(all.indexOf(linked));
        job.tracksToMute.removeAllInstancesOf(linked->itemID);
        job.params.tracksToProcessWhileMuted.removeAllInstancesOf(linked->itemID);
    }
}

// Tracktion mutes the tracks a stem needs but does not play (sidechain and send sources, the rack's other channels).
// It builds a track only through its destination or straight to a device, so a source whose destination is not in the
// stem (the master, usually) goes to `device`; one the stem is heard through is not muted.
inline void placeSources(tracktion::Edit& edit, StateRestore& restore, tracktion::PlannedRenderJob& job,
                         const juce::Array<tracktion::AudioTrack*>& heard, const juce::String& device)
{
    for (auto* track : heard) job.tracksToMute.removeAllInstancesOf(track->itemID);
    std::vector<tracktion::AudioTrack*> unreached;
    for (auto* track : tracktion::getAudioTracks(edit))
        if (job.tracksToMute.contains(track->itemID))
            if (auto* destination = track->getOutput().getDestinationTrack();
                destination != nullptr && !heard.contains(destination) && !job.tracksToMute.contains(destination->itemID))
                unreached.push_back(track);
    for (auto* track : unreached)
        restore.set(track->state.getChildWithName(tracktion::IDs::OUTPUTDEVICES).getChildWithName(tracktion::IDs::DEVICE), tracktion::IDs::name, device);
}

// Freeing and rebuilding the graph for a render makes Tracktion write plugin state through the Edit's undo manager.
// Those writes go into one transaction of their own, taken back by drop() (call it before writing the operation's own
// named step). Tracktion's timer would otherwise start a new transaction while the render pumps the message loop,
// and drop() would take back only the last one: the earlier writes would stay as unnamed undo steps above the
// user's last real one.
class RenderWrites
{
public:
    explicit RenderWrites(tracktion::Edit& edit) : oneStep(edit), history(edit.getUndoManager()) { history.beginNewTransaction(); }
    RenderWrites(const RenderWrites&) = delete;
    RenderWrites& operator=(const RenderWrites&) = delete;
    void drop() { if (history.getNumActionsInCurrentTransaction() > 0) history.undoCurrentTransactionOnly(); }
private:
    const tracktion::Edit::UndoTransactionInhibitor oneStep;
    juce::UndoManager& history;
};
}
