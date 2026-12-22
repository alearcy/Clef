#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "ArticulationDirections.h"
#include "ChordMap.h"
#include "ArrangementTrack.h"
#include "Conductor.h"
#include "ControllerCurve.h"
#include "MarkerMap.h"
#include "MeterMap.h"
#include "RangeSelection.h"
#include "Transposition.h"
#include <optional>
#include <vector>

namespace composer
{
// D111: one clipboard for every open project, held by the engine host. Message thread only.
// Automation points keep their own application-wide list in AutomationLane.cpp.
struct AppClipboard
{
    std::optional<tracktion::ClipCopy> part;
    std::optional<directions::Part> partArticulations;
    double partLength = 0;
    juce::File partAudioFile; // D05: the file the copied audio part plays, so a paste never picks another
    // D112: the content of a copied range. Each part keeps its whole source and the window the range cut from it.
    struct RangePart
    {
        int track = 0;                  // below the range's first track
        juce::ValueTree state;
        bool audio = false;
        juce::File file;
        std::vector<directions::Direction> directions;
        double offset = 0;              // beats from the range start
        double sourceLength = 0;        // beats of the whole source part
        double from = 0, to = 0;        // the window, beats from the source part's start
        double fromSeconds = 0, seconds = 0; // the same window of an audio part, which keeps its real time
    };
    struct Range { std::vector<RangePart> parts; double length = 0; int tracks = 0; bool cutNotes = true; };
    std::optional<Range> range; // D112: replaces `part`, and a copied part replaces it
    // D113: a copied stretch of the whole timeline, every position in beats from its start. The parts are those of
    // `range`, whose track numbers index `tracks`; it is refused in any other project.
    struct TimelineCurve { juce::String plugin, parameter; std::vector<range::CurvePoint> points; };
    struct Timeline
    {
        Range parts;
        std::vector<juce::ValueTree> tracks;
        const void* project = nullptr; // compared, never used
        double length = 0;
        std::vector<marker::Marker> markers;
        std::vector<chord::Event> chords;
        std::vector<chord::ScaleEvent> scales;
        std::vector<transpose::Event> transpositions;
        std::vector<conductor::Point> tempo;
        std::vector<meter::Change> meters;
        std::vector<arrangementTrack::Block> blocks;
        std::vector<TimelineCurve> automation;
    };
    std::optional<Timeline> timeline; // D113: replaces `part` and `range`, and they replace it
    std::vector<directions::Direction> articulations;
    std::vector<chord::Event> chords;
    double chordLength = 0;
    std::vector<transpose::Event> transpositions;
    // Copied piano-roll notes, starts in beats from the earliest one.
    struct Note { double start = 0, duration = 1; int pitch = 60, velocity = 80; };
    std::vector<Note> notes;
    struct ControllerPoints { int type = 1; std::vector<controller::Point> points; };
    std::optional<ControllerPoints> controllerPoints;
};
}
