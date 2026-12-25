#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <vector>

// D150: an instrument can change its outputs while it is loaded (Kontakt's Batch Configuration). The rack cables are
// numbered by channel, so when the outputs change each cable moves to the output with the same number.
// Used by the build-local tracktion_ExternalPlugin.cpp and by the session, after the engine header. Message thread.
namespace composer::outputLayout
{
using Widths = std::vector<int>; // channels of each output, 0 when it is off

inline Widths widths(const juce::AudioProcessor& processor)
{
    Widths result;
    for (int b = 0; b < processor.getBusCount(false); ++b) result.push_back(processor.getChannelCountOfBus(false, b));
    return result;
}

// What Tracktion saved in the plugin's `layout` property: the outputs the cables were made for.
inline Widths savedWidths(const juce::var& layout)
{
    Widths result;
    if (const auto* block = layout.getBinaryData())
        for (const auto bus : juce::ValueTree::readFromData(block->getData(), block->getSize()).getChildWithName("OUTPUTS"))
            result.push_back(bus["layout"].toString() == "disabled" ? 0 : juce::AudioChannelSet::fromAbbreviatedString(bus["layout"].toString()).size());
    return result;
}

// The channel (from 1, as rack pins count) that a cable leaving `pin` moves to, or -1 when its output is gone.
// `destination` is the pin it arrives at: a mono output feeds both sides of a stereo one.
inline int movedPin(const Widths& from, const Widths& to, int pin, int destination)
{
    int channel = pin - 1, first = 1;
    for (size_t bus = 0; bus < from.size() && bus < to.size(); ++bus)
    {
        if (channel < from[bus])
        {
            if (to[bus] == 0) return -1;
            if (from[bus] == 1) channel = destination > 0 ? (destination - 1) % 2 : 0;
            return first + std::min(channel, to[bus] - 1);
        }
        channel -= from[bus];
        first += to[bus];
    }
    return -1;
}

// Kontakt declares all its 64 channels and names the ones its mixer does not use "KT  Unassigned [3]".
inline bool unassigned(const juce::String& name) { return name.contains("Unassigned ["); }

// Whether the plugin names its outputs otherwise than when they were last read. VST3 only: JUCE asks it each time.
inline bool changed(juce::AudioPluginInstance& instance)
{
    if (instance.getVST3Client() == nullptr || instance.getBusCount(false) < 2) return false;
    int channel = 0;
    for (int b = 0; b < instance.getBusCount(false); ++b)
    {
        const int count = instance.getChannelCountOfBus(false, b);
        if (count > 0 && instance.getOutputChannelName(channel) != instance.getBus(false, b)->getName()) return true;
        channel += count;
    }
    return false;
}
}

namespace composer
{
namespace outputLayout
{
// On a cable: the outputs it was made for. Undo can bring back one that was away while they changed.
inline const juce::Identifier cableWidths { "composerOutputWidths" };
inline juce::String written(const Widths& widths)
{
    juce::StringArray all;
    for (const int width : widths) all.add(juce::String(width));
    return all.joinIntoString(",");
}
inline Widths read(const juce::String& text)
{
    Widths result;
    for (const auto& width : juce::StringArray::fromTokens(text, ",", "")) result.push_back(width.getIntValue());
    return result;
}
}

// The rack cables leaving a plugin follow its outputs. In place and outside undo history, as the change is the plugin's.
// `from` is for the cables that do not say which outputs they were made for.
inline void followOutputs(tracktion::ExternalPlugin& plugin, const outputLayout::Widths& from, const outputLayout::Widths& to)
{
    for (auto* rack : plugin.edit.getRackList().getTypes())
    {
        const auto connections = rack->getConnections();
        for (const auto* connection : connections)
        {
            if (connection->sourceID.get() != plugin.itemID || connection->sourcePin.get() < 1) continue;
            auto state = connection->state;
            const auto own = state[outputLayout::cableWidths].toString();
            const auto was = own.isNotEmpty() ? outputLayout::read(own) : from;
            if (was == to) continue;
            const int pin = outputLayout::movedPin(was, to, connection->sourcePin.get(), connection->destPin.get());
            if (pin < 1) { state.getParent().removeChild(state, nullptr); continue; }
            state.setProperty(tracktion::IDs::srcPin, pin, nullptr);
            state.setProperty(outputLayout::cableWidths, outputLayout::written(to), nullptr);
        }
    }
}

bool readOutputsAgain(tracktion::ExternalPlugin&); // build-local tracktion_ExternalPlugin.cpp
}
