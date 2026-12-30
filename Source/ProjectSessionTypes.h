#pragma once
#include "ArticulationMap.h"
#include "ControllerCurve.h"
#include "MasterMonoPlugin.h"
#include "Grid.h"
#include "MeterMap.h"
#include "MarkerMap.h"
#include "ChordMap.h"
#include "ChordVoicing.h"
#include "ChordNotes.h"
#include "ScoreTranscription.h"
#include "ScoreDynamics.h"
#include "ScorePrintSettings.h"
#include "Transposition.h"
#include "MidiFunctions.h"
#include "StepQueue.h"
#include "ArrangementTrack.h"
#include "Locators.h"
#include "TapTempo.h"
#include "ViewTriggers.h"
#include "Timecode.h"
#include "TempoMap.h"
#include "TrackHeight.h"
#include "TrackRouting.h"
#include "TrackFolders.h"
#include "RenderExport.h"
#include "MonitorFx.h"
#include "ArticulationDirections.h"
#include "RetrospectiveCapture.h"
#include "AudioMedia.h"
#include "AudioAnalysis.h"
#include "AudioQuantise.h"
#include "MidiTakes.h"
#include "AudioTakes.h"
#include "GainCurve.h"
#include <tracktion_engine/tracktion_engine.h>
#include <vector>
#include <optional>
#include <mutex>
#include <set>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <atomic>

namespace composer
{
struct NoteValue
{
    double start = 0, duration = 1;
    int pitch = 60, velocity = 80;
    bool operator==(const NoteValue&) const = default;
};

// D148: a track or folder of another project, as the import dialog lists it.
struct ImportRow
{
    juce::String id, name, kind; // "MIDI", "Audio", "FX", "Bus" or "Folder"
    juce::Colour colour;
    int depth = 0; // folders above it
};
// What comes with the ticked rows.
struct ImportChoice
{
    std::set<juce::String> rows;
    bool parts = true, automation = true, mixer = true, inserts = true, sends = true;
};
struct ImportOutcome
{
    std::vector<juce::ValueTree> created;
    juce::StringArray missing, lostRoutes; // plugins and audio files; sends and outputs
};
struct PartInfo
{
    juce::ValueTree identity;
    juce::String name;
    int track = 0;
    double start = 0, length = 16;
    // D05: an audio part (a Tracktion wave clip, locked to real time); missing when its file is not found.
    bool audio = false, missing = false;
    bool muted = false; // D106: Tracktion clip mute; a muted part plays nothing
    bool linked = false; // D154: written by an orchestration and kept up to date
};

struct NoteEdit
{
    juce::ValueTree identity;
    NoteValue value;
};

struct RecordingPreview
{
    PartInfo part;
    std::vector<NoteEdit> notes;
};

// The public nested types of ProjectSession, which inherits them: they are used as ProjectSession::X.
struct ProjectSessionTypes
{
    // D111: the saved documents of the open tabs, in order, and which one was in front.
    struct OpenTabs { std::vector<juce::File> files; int front = 0; };
    // D109: an edit on a channel that is not selected puts the track selection back.
    struct TrackSelection { juce::ValueTree active, anchor; std::vector<juce::ValueTree> tracks; };
    enum class TemplateClash { fail, overwrite, keepBoth };
    struct ClassifyPlan { std::vector<juce::ValueTree> needSplit; int handMadeParts = 0, midiParts = 0; };
    // D134: the level of each articulation of the library loaded in an Articulation Split, measured by rendering a test
    // note through the rack as playback would (the project is left as it was). `offsets` are dB against the library's
    // reference articulation; `silent` ones produced no sound or have no row; `measured` ones were tried.
    struct LevelMeasurement
    {
        std::array<std::optional<double>, composer::articulationmap::articulationCount> offsets, current;
        std::array<bool, composer::articulationmap::articulationCount> measured {}, silent {};
        composer::articulationmap::Articulation reference = composer::articulationmap::Articulation::sustain;
    };
    // D119: adds the files' parts at `startBeat` in one undo step. The first part goes on `track` (a MIDI track),
    // the others on new MIDI tracks below it; with no track every part gets a new track at the end. The choice says
    // which of the files' tempo, time signatures and markers come too.
    struct MidiImportChoice { bool tempo = false, meters = false, markers = false; };
    // UI11: the open audio device's rate and bit depth; zeros without one.
    struct DeviceFormat { double sampleRate = 0; int bitDepth = 0; int bufferSize = 0; };
    // D86: how a track is written. Transposition is the semitones the written part sits above concert pitch.
    struct ScoreTrackSettings { score::Settings display; int transposition = 0; };
    // D117: a track the MusicXML export can write, and one chosen for a file.
    struct ScoreExportTrack
    {
        juce::ValueTree track;
        juce::String name, staff; // `staff` describes the clef and transposition.
        bool muted = false, slurs = false, slursAllowed = true;
    };
    struct ScoreExportChoice { juce::ValueTree track; bool slurs = false; };
    struct ScoreRollView { bool shown = false, collapsed = false, transposed = false; int height = 240; bool dynamicsShown = false, dynamicsCollapsed = false; };
    // One staff (or grand staff) of the lane: its input to the transcriber, in project beats. A source note's id
    // indexes `notes`.
    struct ScoreTrack
    {
        juce::ValueTree track;
        juce::String name;
        score::Input input;
        ScoreTrackSettings settings;
        std::vector<juce::ValueTree> notes;
        std::vector<std::pair<double, juce::String>> directions; // D63 articulation changes: project beat, name
        std::vector<dynamics::Mark> dynamics;                     // in project beats
    };
    struct TrackLatency { int chainSamples = 0, pdcWaitSamples = -1; double sampleRate = 0; };
    // D88: quarantine. A quarantined plugin is loaded in no project on this computer until released;
    // its slots keep their state, an effect passes audio through and an instrument is silent.
    struct QuarantinedPlugin { juce::String id, name, format, reason; juce::Time since; };
    struct QuarantinedSlot { juce::String plugin, place, reason; };
    enum class MonitorMode { automatic, on, off };
    enum class AutoMonitoring { manual, onArm, onSelection, onArmOrSelection };
    struct AudioRecordingPreview
    {
        PartInfo part;
        tracktion::RecordingThumbnailManager::Thumbnail::Ptr thumbnail; // the live waveform from the part's start
        int channels = 1;
        double fileStart = 0; // seconds into the file at the part's start (a loop take: of the current pass)
    };
    struct AudioRecordingStop
    {
        juce::String heading, cause;
        struct Row { juce::String track, file, kept; };
        std::vector<Row> rows;
    };
    // A take's notes in project beats for its lane, and the project-beat ranges where the comp plays it.
    struct TakeNote { double start = 0, length = 0; int pitch = 60; bool playing = false; };
    // One stretch of a take's audio, or of the comp as it plays (compAudio), for drawing: [start, end) beats of
    // `file` from `fileOffset` seconds, at its gain. `playing`: the comp plays it there.
    struct TakeAudio { juce::File file; double start = 0, end = 0, fileOffset = 0, gainDb = 0; bool playing = false; };
    // Each cut's crossfade: where it is, its length as it plays (fitted), whether it has its own length, its shape.
    struct CompCrossfade { double beat = 0, seconds = 0; bool own = false, equalGain = false; };
    // F03: where a Play press starts. Resume keeps the playhead; previousStart replays the passage
    // from the position the last run began at, until the composer moves the playhead. The mode is
    // document view state: it reopens with the project and never dirties it or joins the history.
    // Count-in: the click alone for one or two bars (of the first meter) before the start position. Record
    // always counts in when it is on; Play only with countInOnPlay and the loop off. Machine settings.
    enum class CountIn { off, oneBar, twoBars };
    enum class PlayStartMode { resume, previousStart };
    // D48: the zoom of both surfaces, document view state like the editor panel; the setter clamps.
    struct ViewZoom
    {
        // D105: the arrangement reaches 384 000 px per beat, 16 px per sample at 48 kHz and 120 bpm.
        static constexpr double minArrangement = 2, maxArrangement = 384000, minRoll = 2, maxRoll = 320;
        static constexpr int minRow = 6, maxRow = 24;
        double arrangementPixelsPerBeat = 18, rollPixelsPerQuarter = 88;
        int rollRowHeight = 18;
        bool operator==(const ViewZoom&) const = default;
    };
    // D48: the arrangement W/H fits with their previous views, document view state so W and H
    // still toggle back after reopening. Width keeps scale, x scroll and width; height keeps the
    // track heights (by track id), y scroll and height.
    struct ArrangementFit
    {
        double scale = 0;
        double view = 0; // D105: whole-arrangement pixels for width (past int range at sample zoom), y for height
        int visible = 0;
        std::vector<std::pair<juce::String, int>> heights;
        bool active = false;
        bool operator==(const ArrangementFit&) const = default;
    };
    struct ArrangementFits { ArrangementFit beforeWidth, afterWidth, beforeHeight, afterHeight; };
    // D56: the lower panel shows the mixer instead of the piano roll, and the bank's visible
    // sections. Document view state like the editor panel: saved, never undoable or dirtying.
    // Pan and width (once 32 and 64) are always shown, so those bits are unused.
    enum MixerSection { mixerInput = 1, mixerTrim = 2, mixerInserts = 4, mixerSends = 8, mixerRecord = 16,
                        mixerOutput = 128 };
    // D56: the mixer bank in presentation order. A column without a track is a collapsed or empty
    // visual folder's placeholder; `folders` runs from the root folder to the innermost one. A bus
    // folder's bus leads its members (and alone stands for the folder when collapsed). The dock
    // holds FX returns, the other buses and the master, in that order.
    struct MixerLayout
    {
        // `instrument`: the instrument track of the column's group (D150), itself or the one an output channel belongs to.
        struct Column { juce::ValueTree track; juce::StringArray folders; juce::ValueTree instrument = {}; };
        std::vector<Column> bank;
        std::vector<juce::ValueTree> dock;
    };
    // D06.3: the piano roll's harmony view (Fold, scale rows), saved with the document.
    struct ChordRollView
    {
        chord::Fold fold = chord::Fold::off;
        bool scaleRows = true;
        // D78 revision: the Transpose row between the locator band and the articulations, shown by default while
        // the project has a transposition.
        bool transposeRow = true;
        bool operator==(const ChordRollView&) const = default;
    };
    // Where a write over [from, to) of a track would land: the given part (the stamp), else the
    // track's first part touching the range, else a new part; and the notes already starting there.
    struct ChordWriteTarget
    {
        juce::ValueTree part;      // invalid: a new part is created over the range
        juce::String partName;
        bool extends = false;      // the part grows to cover the range
        int notes = 0;             // notes of the track that start inside the range
    };
    // D102 MIDI functions on the given notes (note states: the selected notes, else every note of the
    // selected MIDI parts). `fromSelection` limits Humanize's controllers to the selected notes' range.
    // scaleQuantize (2026-11-13) is appended so the persisted section order stays; the drawer shows it after Transpose.
    enum class MidiFunction { quantize, humanize, transpose, noteOperator, strum, legato, scaleQuantize };
    struct MidiFunctionRequest
    {
        MidiFunction function = MidiFunction::quantize;
        midifn::QuantizeSettings quantize;
        midifn::HumanizeSettings humanize;
        midifn::TransposeSettings transpose;
        midifn::OperatorSettings noteOperator;
        midifn::StrumSettings strum;
        int legatoOverlapTicks = 0; // D47: 0-960
        chord::ScaleDirection scaleDirection = chord::ScaleDirection::nearest;
        juce::int64 seed = 1;
        std::vector<juce::ValueTree> notes;
        bool fromSelection = false;
    };
    struct LoopRange { double startBeats = 0, endBeats = 0; };
    // D98: the documents opened or saved last on this computer, newest first (D97's last document leads).
    struct RecentDocument { juce::File file; juce::Time opened; };
    // D98: what launch does; a stored D97 reopen switch maps onto reopenLast or empty.
    enum class StartupMode { chooser, reopenLast, empty };
    // D97: the external plugins a document will instantiate, each with its track or rack, in document order.
    struct PluginPlace { juce::String plugin, place; };
    // Per-part editor visibility (D46): view state of the part, saved with it, never undoable.
    enum class PartVisibility { shown, ghost, hidden };
    using TrackRole = trackRole::Role;
    using TrackKind = trackKind::Kind;
    // D93: several channels of one role in one undo step. Folder applies to MIDI and audio tracks only;
    // `output` is the master (invalid tree), an existing bus, or a new bus when newBus is set.
    // `kind` applies to the hybrid role (D100).
    struct NewTracks
    {
        TrackRole role = TrackRole::hybrid;
        TrackKind kind = TrackKind::midi;
        int count = 1;
        juce::String baseName;
        juce::Colour colour;
        juce::ValueTree output;
        bool newBus = false, folder = false;
    };
    // D151: an instrument another MIDI track can play. `channels[n]` names the track that already plays channel n + 1, if
    // any; `firstFree` is 0 when all sixteen are taken; `refusal` says why it cannot be chosen now.
    struct LinkTarget
    {
        juce::ValueTree track;
        juce::String node, trackName, instrumentName, refusal;
        juce::StringArray playedBy; // the tracks linked to it
        std::array<juce::String, 16> channels;
        int firstFree = 1, free = 16;
    };
    // D151: what a linked track plays. `problem` says why there is no instrument; `silence` why it is silent although
    // it has one ("Strings muted").
    struct TrackLink
    {
        juce::ValueTree track;
        juce::String node, trackName, instrumentName, problem, silence;
        int channel = 1;
        bool waiting = false; // only other tracks that play the same instrument are soloed
        juce::String label() const { return (problem.isEmpty() ? trackName : juce::String("No instrument")) + juce::String::fromUTF8(" \xc2\xb7 Ch ") + juce::String(channel); }
    };
    struct FxBus { int bus = 0; juce::ValueTree track; juce::String name; };
    enum class ChannelParameter { gain, pan, width, trim };
    // D59.3a: `via` names the hidden outlet node whose MIDI pin 0 carries a split's zone pin.
    struct RackPin { juce::String name; bool midi = false; int first = 0, count = 2; juce::String via; bool sidechain = false; };
    struct RackNode
    {
        juce::String id, name, type;
        juce::Point<float> position; // 0..1 inside the rack's graph
        bool bypassed = false, plugin = false, missing = false;
        bool quarantined = false;      // D88
        juce::String pluginIdentifier; // D88: of a hosted plugin
        juce::String format; // "VST3" or "AudioUnit" for hosted plugins
        std::vector<RackPin> inputs, outputs;
        juce::StringArray exposed; // D59.2: plugin parameters shown as knobs on the node
        juce::String caption; // D59.5: an Empty node's template branch ("Low", "Side"); D151: what a link plays, or why nothing
        bool unlinked = false; // D151: a link with no instrument
        int listRows = 0;          // D59.3b: the rows a CC Remap lists
        juce::StringArray articulationSends; // Complete Sends values determine the Split's field width.
        bool modulator = false;    // D59.4: has a mod output (LFO, Envelope, Pump)
        juce::StringArray modTargets; // D59.4: "→ Gain › Gain · +50 %", one per mod cable it sends
        bool folded = false;          // D59.4 review 3: shown as one line (view state saved with the rack)
    };
    struct RackCable
    {
        juce::String source; int sourcePin = 0;
        juce::String dest; int destPin = 0;
        bool midi = false;
        bool operator==(const RackCable& o) const
        { return source == o.source && sourcePin == o.sourcePin && dest == o.dest && destPin == o.destPin; }
    };
    struct Rack
    {
        juce::String id, name, slotName;
        int slot = 0, latencySamples = 0; // slot -1: the instrument (Plugin) slot
        bool bypassed = false, instrument = false;
        // D59.4 review 3: a folded rack is a spine in the tab. Without a stored state only a track's first rack is open.
        bool folded = false;
        std::vector<RackNode> nodes;
        std::vector<RackCable> cables;
    };
    // D150: what an instrument track can send to channels of its own. One group per instrument of its rack; an
    // output is named by its node and its place among that instrument's outputs.
    struct OutputChoice { juce::String node; int index = 0; bool operator==(const OutputChoice&) const = default; };
    struct InstrumentOutput
    {
        int index = 0, channels = 2;
        juce::String name, unavailable; // unavailable: why it cannot take a channel
        bool locked = false, on = false, missing = false; // locked: the instrument track itself
        juce::ValueTree channel;
    };
    struct InstrumentOutputGroup { juce::String node, name; std::vector<InstrumentOutput> outputs; };
    struct InstrumentOutputs { juce::ValueTree track; juce::String refusal; std::vector<InstrumentOutputGroup> groups; };
    enum class MacroKind { knob, toggle, momentary };
    enum class MacroCurve { linear, equalPower, exponential, logarithmic, step };
    struct MacroMapping
    {
        juce::String node, parameter, label; // label: "Node › Parameter"
        double at0 = 0.0, at100 = 1.0;
        MacroCurve curve = MacroCurve::linear;
        bool invert = false;
    };
    struct Macro
    {
        juce::String id, name;
        MacroKind kind = MacroKind::knob;
        double value = 0.0, defaultValue = 0.0;
        bool pinned = false;
        int cc = -1, channel = 0; // learned MIDI controller, -1 none
        juce::String device;
        std::vector<MacroMapping> mappings;
    };
    struct RackParameter { juce::String id, name; };
    // D61 automation (Source/ProjectSessionAutomation.cpp). A parameter is named by a key: the
    // channel's own "channel/volume", "channel/pan", "channel/width", "channel/mute", or
    // "<owner EditItemID>/<paramID>" for a send, an insert, a rack node or a rack macro. Track curves
    // are Tracktion's own, kept in the parameter's state; lanes are view state saved with the track.
    struct AutomationTarget
    {
        juce::String key, group, name; // group: "Channel", "Sends", a plugin's or a rack's name
        bool discrete = false, automated = false;
    };
    // A point's value is normalised 0..1 over the parameter's range; curve is Tracktion's bend, -1..1.
    struct AutomationPoint { double beat = 0, value = 0, curve = 0; };
    // D61.3: several lanes' curves (a part's Region curve with part) replaced in one undo step; all or nothing.
    struct AutomationEdit { juce::ValueTree track; juce::String key; juce::ValueTree part; std::vector<AutomationPoint> points; };
    static constexpr int automationLaneDefault = 64, automationLaneMinimum = trackHeight::minimum, automationLaneMaximum = trackHeight::maximum;
    struct AutomationLane { juce::String key; int height = automationLaneDefault; bool region = false; };
    // D59.4 modulation (Source/Modulation.h): a mod cable from an LFO, Envelope or Pump node to a
    // control of a node of the same rack (a node parameter, an exposed plugin parameter, another
    // modulator's control); macros and the morph take none. The amount is bipolar, -1..1 of the
    // target's range; sources add up and clamp. One undo step per edit.
    struct Modulation
    {
        juce::String source, sourceName; // the modulator node
        juce::String node, parameter, label; // label: "Strings Hi › Expression"
        double amount = 0.5;
        MacroCurve curve = MacroCurve::linear;
        bool invert = false;
    };
    // A modulated control's normalised base (where its knob sits), live value and summed swing.
    struct ModulationView { double base = 0.0, live = 0.0, low = 0.0, high = 0.0; };
    struct Snapshots { juce::String node; bool storedA = false, storedB = false, pinned = false; double morph = 0.0; };
    // D94: the browser's per-user view state (width, segment) and the favourite plugins.
    struct BrowserView { int width = 248; int segment = 0; };
    // Post-fader peak levels from the channel's own Tracktion LevelMeterPlugin. The caller owns
    // ballistics, hold and clipping display; these are raw dB values read on the message thread.
    struct MeterReading
    {
        double leftDb = -100.0, rightDb = -100.0;
        bool clipped = false;
    };
    // Display ballistics on the -60..+6 dB scale shared by the strip and the header meters.
    struct MeterBallistics
    {
        static float fraction(double db)
        {
            return std::isfinite(db) ? juce::jlimit(0.0f, 1.0f, static_cast<float>((db + 60.0) / 66.0)) : 0.0f;
        }
        float peakL = 0, peakR = 0, holdL = 0, holdR = 0;
        int holdTicksL = 0, holdTicksR = 0;
        void update(const MeterReading& reading)
        {
            const auto one = [](double db, float& peak, float& hold, int& holdTicks)
            {
                const auto value = fraction(db);
                peak = juce::jmax(value, peak - 0.05f);
                if (value >= hold) { hold = value; holdTicks = 24; }
                else if (holdTicks > 0) --holdTicks;
                else hold = juce::jmax(0.0f, hold - 0.03f);
            };
            one(reading.leftDb, peakL, holdL, holdTicksL);
            one(reading.rightDb, peakR, holdR, holdTicksR);
        }
    };
    // Aux sends to FX returns. Bus numbers match the FX track's Aux Return plugin.
    struct SendInfo
    {
        int bus = 0;
        juce::String destination;
        double levelDb = 0;
        bool enabled = true, preFader = false, resolved = true;
    };
    // D58 sidechain: plugins are named by their Tracktion plugin state. Sources are hybrid
    // channels other than the plugin's own; several are summed by a hidden bus the plugin owns.
    struct SidechainSource
    {
        juce::ValueTree track;
        juce::String name;
        bool linked = false, enabled = true, preFader = false;
        bool available = true;           // false for the plugin's own channel and loop-making sources
    };
    // Visual folders and explicit bus folders (D27).
    struct FolderInfo
    {
        juce::String id, name, parent, beforeTrack, icon; // icon: D149, empty for none
        juce::Colour colour;
        juce::ValueTree bus;             // invalid for a visual-only folder
        bool hasBus() const { return bus.isValid(); }
    };
    struct ViewPreset { int slot = 0; juce::String name; };
    struct PartSpec { int track = 0; double start = 0, length = 16; };
    // D05 audio parts. They share the arrangement's part operations above (select, move, resize, split,
    // copy, paste, duplicate, delete, rename); only the MIDI editor and note operations skip them.
    struct AudioPartView
    {
        juce::String reference;  // as stored: "Audio/<file>" inside the package
        juce::File file;         // resolved against the media root
        double startSeconds = 0, lengthSeconds = 0, offsetSeconds = 0, sourceSeconds = 0;
        bool missing = false;
        // D70: the fades as they play (seconds, Tracktion's curves), and the overlap with the audio part that
        // crossfades into this one's start (overlapIn) or out of its end (overlapOut); 0 when that edge is
        // free. An overlapped edge whose fade is 0 is a removed crossfade: the two parts sum there.
        double fadeInSeconds = 0, fadeOutSeconds = 0, overlapInSeconds = 0, overlapOutSeconds = 0;
        tracktion::AudioFadeCurve::Type fadeInShape = tracktion::AudioFadeCurve::convex, fadeOutShape = tracktion::AudioFadeCurve::convex;
        // D71: how long the part plays its audio against the file (1.25 = 125 %, slower). The offset and
        // sourceSeconds (the whole file) are in the part's stretched time; the file's own seconds are those
        // divided by stretch. While a changed stretch is being prepared the part plays silent.
        double stretch = 1;
        bool preparing = false;
        float prepared = 0; // 0…1 while preparing
        // D72: the visible region plays backwards (Tracktion renders a reversed copy; preparing until it exists),
        // and the part's gain in dB (Normalise; 0 = unity).
        bool reversed = false;
        double gainDb = 0;
        // D87: the ARA plugin the part is edited in (empty outside ARA), and why it is not live ("is not
        // installed", "is quarantined"; empty when it is). A part with a problem plays its original file.
        juce::String araPlugin, araProblem;
        bool araFollowsTrack = false; // D123: the part uses its track's ARA slot (no badge of its own)
        // The ARA plugin a rendered part came from, while Edit with that plugin can still bring its edits back.
        juce::String araRenderedFrom;
        // D73: the part has warp markers; warpPending: its copy (D75: warped or stretched) is being rendered while
        // the previous one plays (`prepared` gives the progress).
        bool warped = false, warpPending = false;
        // A part that plays a prepared copy (warped or stretched, D75): its original file, its length and markers;
        // views draw it through the map and the stretch at once. originalSeconds is 0 for a part playing its file.
        juce::File originalFile;
        double originalSeconds = 0;
        std::vector<audioQuantise::Marker> warpMarkers;
        // D75: the mode the part plays with, and whether it is the part's own (not Auto).
        stretch::Mode stretchMode = stretch::Mode::polyphonic;
        bool stretchModeOwn = false;
    };
    enum class FadeEdge { in, out, crossfade };
    struct StretchLimits { double low = 1, high = 1; juce::String refusal; };
    // What a default change did, for the status row: stretched or warped parts that follow it, those preparing a new
    // copy (the others had theirs on disk) and those keeping a mode of their own.
    struct StretchModeChange { int following = 0, preparing = 0, ownMode = 0; };
    // D73 audio quantise (Specs/D73-Audio-Quantise.md). Transients and warp markers are in the part's original
    // file seconds ("source"); the part plays a warped copy of that file, rendered off the message thread
    // (preparing until it exists). Part seconds count from the part's start, through its offset, D71 stretch,
    // D72 reverse and the warp map.
    struct Transient { double seconds = 0; bool hand = false; float peak = 1; };
    struct AudioQuantiseRequest
    {
        std::vector<juce::ValueTree> parts;
        // The parts flagged guide give the transients, merged; with none, each part follows its own.
        bool slice = false;             // Warp otherwise
        bool move = true;               // false: Slice at markers, the pieces stay where they are
        midifn::QuantizeSettings settings;
        double crossfade = 0.005;       // Slice, seconds
    };
    struct SlipLimits { double low = 0, high = 0; juce::String refusal; };
    struct StripPlan { juce::ValueTree part; std::vector<juce::Range<double>> kept; };
    // D87 ARA 2: audio parts edited in an ARA plugin (Melodyne) through Tracktion's ARA host. The plugin's edits
    // are project state but not undo steps; entering, leaving and every arrangement edit are, and keep them.
    struct AraPlugin { juce::String id, name; };
    // D123: an audio track's ARA slot: its plugin (empty when the slot is empty), why it is not live ("is not
    // installed", "is quarantined"; empty when it is), and how many of the track's parts follow it or have their own.
    struct TrackAra { juce::String id, name, problem; int followers = 0, own = 0; };
    struct PendingImport
    {
        struct Item
        {
            juce::String name;
            double seconds = 0;
            int row = 0;  // 0: the target track, k: the k-th new track below it
            audioMedia::ImportJob::Stage stage = audioMedia::ImportJob::Stage::waiting;
            float progress = 0;
        };
        juce::ValueTree track; // invalid: every item on a new track after the last one
        double startBeat = 0, startedMs = 0;
        bool relink = false;
        std::vector<Item> items;
    };
    struct ImportReport
    {
        std::vector<std::pair<juce::String, juce::String>> refused; // file name, reason
        int imported = 0;
        bool relink = false, cancelled = false;
        juce::String message; // the status line
    };
    // D05 missing media: one entry per stored reference no file answers to.
    struct MissingAudio
    {
        juce::String reference, fileName;
        int parts = 0;
        juce::StringArray tracks;
    };
    struct ControllerLaneView { int type = 1, height = 64; bool collapsed = false; juce::String name; };
    // D79 glue: per track, two or more of the given parts become one. MIDI parts alone are joined; audio parts, or
    // MIDI and audio together, are rendered (the Plugin slot and the parts' own stages, nothing of the channel)
    // into one audio part on a new file. A track with fewer than two of the parts is left alone.
    enum class GlueKind { midi, audio, hybrid };
    struct GlueGroup
    {
        juce::ValueTree track;
        std::vector<juce::ValueTree> parts; // by start
        GlueKind kind = GlueKind::midi;
        juce::String trackName, instrument; // instrument: the Plugin slot's name, for a hybrid group
    };
    // D80 render: the master mix and stems (tracks, buses, FX returns, visual folders) of one or more ranges, as
    // the edit plays minus Monitor FX, which never reaches an offline graph. Stems are pre-master: each is its
    // channel's output on its own, sends and the master excluded. Mute is respected and solo ignored; a muted
    // source chosen explicitly renders as if unmuted.
    struct RenderSource
    {
        enum class Kind { track, bus, fx, folder };
        juce::String id, name, parent; // parent: the enclosing visual folder's id, if any
        Kind kind = Kind::track;
        int depth = 0, index = 0;      // index: the channel's number (1-based), 0 for a folder
        bool muted = false;
        juce::Colour colour;
        int members = 0;               // a folder's or bus's channels
    };
    struct RenderRange { juce::String name; double start = 0, end = 0; }; // seconds
    struct RenderFile
    {
        juce::String range, source, sourceId; // sourceId empty: the mix
        int index = 0;
        double start = 0, end = 0; // the range, seconds; the file also holds the tail
        juce::File file;
    };
    // finishing: the file is being measured or encoded (after every file of its range rendered).
    struct RenderProgress { int file = 0, files = 0; float fileProgress = 0, total = 0; juce::String name; bool preparing = false, finishing = false; };
    struct RenderOutcome { std::vector<RenderFile> files; juce::StringArray warnings; double seconds = 0; juce::int64 bytes = 0; };
    // D82 bounce in place. Each target part is rendered by itself (32-bit float stereo, plus the tail) and becomes an
    // audio part: in place of the source part (Replace: the instrument only is printed) or on a new audio track
    // directly below, which takes over what is not printed, the source parts muted.
    enum class BounceSignal { instrument, postInsert, postFader };
    struct BounceSettings
    {
        bool newTrack = true;
        BounceSignal signal = BounceSignal::postInsert;
        double tailSeconds = 2.0; // 0–30
        BounceSignal effectiveSignal() const { return newTrack ? signal : BounceSignal::instrument; }
        bool operator==(const BounceSettings&) const = default;
    };
    struct BounceTarget { juce::ValueTree part, track; juce::String name, trackName; };
    // What a bounce would do: the given parts, else (with none) every part of the given tracks. `skipped` names the
    // tracks or parts left out with the reason ("Harp (frozen)"); `refusal` is the call-out when nothing is left.
    struct BounceSource { std::vector<juce::ValueTree> parts, tracks; };
    struct BouncePlan { std::vector<BounceTarget> targets; juce::StringArray skipped; juce::String refusal; int tracks = 0; juce::ValueTree outputsOf; juce::String linked; }; // linked: the linked track that was refused (D151); outputsOf: refused, and Render stems of this track does it (D150 output channels, D151 linked tracks)
    // D127: the two selected mono audio tracks a merge takes (the upper one in the arrangement is L), why it cannot run,
    // and whether their parts line up.
    struct MergePlan { juce::ValueTree upper, lower; juce::String upperName, lowerName, refusal; bool aligned = true; };
    // D127 part 2: Resample Selected Tracks. One stem per track or their sum, rendered offline or recorded in real time.
    struct ResampleSettings
    {
        bool sum = false, online = false, preFader = false;
        std::optional<renderExport::RangeKind> range; // unset: the loop while looping, else first to last part
        double tailSeconds = 2.0;
    };
    struct ResamplePlan
    {
        struct Choice { renderExport::RangeKind range; juce::String label; };
        struct Span { double start = 0, end = 0; }; // beats
        std::vector<juce::ValueTree> tracks;
        juce::String refusal;
        std::vector<Choice> choices;                                        // the ranges that exist now
        renderExport::RangeKind range = renderExport::RangeKind::project;   // the one `spans` come from
        std::vector<Span> spans;                                            // one, or one per range marker
    };
    struct BounceProgress { int part = 0, parts = 0; float partProgress = 0, total = 0; juce::String name; bool preparing = false; };
    struct FreezeProgress { int track = 0, tracks = 0; float trackProgress = 0, total = 0; juce::String name; bool preparing = false; };
    struct MissingFreeze { juce::String track, file; };
    // D128: an Articulation Split follows a library; the project keeps its own copy of the library the node was loaded from.
    struct ArticulationLibraryLink
    {
        juce::String name;
        std::optional<composer::articulationmap::Map> embedded; // empty when the stored copy cannot be read
        bool rowsEdited = false;                                // the rows differ from a fresh load of the embedded copy
    };
protected:
    // D79, D82: the parts of one track rendered by themselves in the live Edit (32-bit float WAV, written pitch,
    // latency compensated). `plays` names the channel's plugins left on; every other one, mute and solo are out.
    struct PartsRender
    {
        tracktion::AudioTrack* track = nullptr;
        std::vector<tracktion::Clip*> parts;
        double from = 0, to = 0;
        std::function<bool(tracktion::Plugin&)> plays;
        bool mono = false, liftOuterCrossfades = false;
        juce::String verb;
    };
    // D70: a fade an outer edge of a range keeps as a crossfade with a part outside it.
    struct OuterFade
    {
        tracktion::WaveAudioClip* part = nullptr;
        double seconds = 0, remembered = 0;
        tracktion::AudioFadeCurve::Type type = tracktion::AudioFadeCurve::linear;
    };
    struct OuterFades { OuterFade in, out; };
    // The caches and preview states below belong to ProjectSession's private members.
    struct ChannelIndex
    {
        std::uint64_t generation = ~std::uint64_t {};
        std::vector<tracktion::SafeSelectable<tracktion::AudioTrack>> tracks;
        std::unordered_map<std::uint64_t, size_t> byID;
        // Every clip on those tracks by its item ID: a view asks for a part on every paint.
        std::unordered_map<std::uint64_t, tracktion::SafeSelectable<tracktion::Clip>> clips;
    };
    struct MidiPreviewState
    {
        MidiFunction function = MidiFunction::quantize;
        std::unique_ptr<tracktion::Edit::UndoTransactionInhibitor> inhibitor;
        int depth = 0; // undo transactions once the preview has written
        bool written = false;
    };
    struct MediaPresence
    {
        std::map<juce::String, std::pair<bool, double>> entries; // reference: missing, when it was checked
        std::uint64_t epoch = 0; // bumps on clear: a list that applied presence applies it again
        std::pair<bool, double>& operator[](const juce::String& reference) { return entries[reference]; }
        void clear() { entries.clear(); ++epoch; }
    };
    struct AudioPreviewState
    {
        std::unique_ptr<tracktion::Edit::UndoTransactionInhibitor> inhibitor;
        int depth = 0;
        bool written = false;
    };
    struct EditorNotesKey
    {
        std::uint64_t generation = ~std::uint64_t {};
        juce::ValueTree active;
        std::vector<juce::ValueTree> selection;
        juce::ValueTree takePart;
        int take = -1;
        bool operator==(const EditorNotesKey&) const = default;
    };
};
}
