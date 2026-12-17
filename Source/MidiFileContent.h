#pragma once
// A Standard MIDI File read and validated, with every position in beats: what Import MIDI (a new document) and
// D119 (into the open one) both build from. Nothing here touches a document.
#include "Conductor.h"
#include "MeterMap.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace composer::midiFile
{
struct Part
{
    juce::String name;  // the file track's name
    int channel = 1;
    juce::MidiMessageSequence events; // timestamps in beats, note pairs matched
};
struct Content
{
    juce::String name; // the file's name without extension
    std::vector<Part> parts;
    // Each is empty when the file does not state it; otherwise tempo and meters start at beat 0.
    std::vector<conductor::Point> tempo;
    std::vector<meter::Change> meters;
    std::vector<std::pair<double, juce::String>> markers;
    int overlaps = 0; // notes shortened or merged by another on their pitch and channel, or skipped for having no length
    double endBeat() const; // the last event of any part
};
bool isMidiFile(const juce::File&);
juce::Result read(const juce::File&, Content&);
// What a status line adds about the overlaps; empty when there were none.
juce::String overlapNotice(int overlaps);
}
