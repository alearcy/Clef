#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// D67: whether a MIDI track hears its live input. The input is in the graph of every MIDI track that has one, and the
// gate alone says whether it passes: selecting, arming or switching the monitoring during playback changes no graph,
// so no sound that is waiting in a latency delay is lost.
namespace composer::liveInput
{
struct Gate
{
    std::atomic<bool> open { false }; // written by the message thread

    // Audio thread only: the live notes and pedals that are down, as source, channel, controller flag and number.
    // They belong to the track, not to one graph, so a rebuilt graph still releases what the last one let in.
    std::array<juce::uint64, 256> down {};
    size_t count = 0;

    void set (juce::uint64 key, bool on) noexcept
    {
        for (size_t i = 0; i < count; ++i)
            if (down[i] == key)
            {
                if (! on) down[i] = down[--count];
                return;
            }
        if (on && count < down.size()) down[count++] = key;
    }
};

// Message thread (graph building and routing). Process-wide, like handoff::Registry: one document plays at a time.
inline std::shared_ptr<Gate> gateFor (juce::uint64 trackID)
{
    static juce::CriticalSection mutex;
    static std::vector<std::pair<juce::uint64, std::shared_ptr<Gate>>> gates;
    const juce::ScopedLock lock (mutex);
    for (auto& [id, gate] : gates)
        if (id == trackID) return gate;
    gates.emplace_back (trackID, std::make_shared<Gate>());
    return gates.back().second;
}
}
