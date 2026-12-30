#pragma once
#include <atomic>
#include "ProjectSessionTypes.h"
#include "AppClipboard.h"

// ProjectSession's private helper types, in a base class as ProjectSessionTypes holds the public ones, so
// ProjectSession.h stays readable. Only types with no members defined in a .cpp, and plain values, belong here.
namespace composer
{
class ProjectSessionInternals : public ProjectSessionTypes
{
protected:
    // D89: a named run of undo transactions, known by the time of the one on top of the stack it is in.
    struct UndoStep { juce::String name; juce::Time undoTop, redoTop; int depth = 0, transactions = 0; };
    // The Edit an async open built, parked until the message thread adopts it. The session's destructor
    // frees a parked Edit while the engine still exists (the loader thread has been joined by then).
    struct PendingOpen { std::mutex lock; std::unique_ptr<tracktion::Edit> edit; };
    struct LiveNote { NoteValue value; int channel; bool held; };
    // D68: a note to split with its part and project-beat span.
    struct VoiceNote { juce::ValueTree note; tracktion::MidiClip* part = nullptr; chord::HeldNote held; };
    // D81: `boundary` is the list index of the first live plugin. D150: several files are an instrument and its channels.
    struct FreezeFile { tracktion::AudioTrack* track; int boundary; juce::File file; };
    struct ConductorPass
    {
        const tracktion::Edit* edit = nullptr;
        std::vector<conductor::Point> original, taps;
        double unit = 1, lastTap = 0, lastBeat = 0;
        // Keeps Tracktion's idle timer from splitting the pass into several undo steps.
        std::optional<tracktion::Edit::UndoTransactionInhibitor> inhibitor;
    };
    // D37 per part: the bounds a part takes to hold notes spanning [minimumStart, maximumEnd) in its
    // local beats, or nothing when they would cross the project origin.
    struct PartGrowth { double start = 0, length = 0, shift = 0; bool grow = false; };
    struct ResampledFile { juce::File file; double start = 0, length = 0, offset = 0; size_t destination = 0; };
    // D113 helpers (ProjectSessionTimeline.cpp). The slot, when given, is a copy written into the time an insert opens.
    struct TimelineSlot { const AppClipboard::Timeline& copy; double at; };
    // The follower's copy of the playlist and blocks, re-read only after a change under the arrangement list.
    struct PlaylistWatch : juce::ValueTree::Listener
    {
        juce::ValueTree list;
        bool stale = true;
        void watch(const juce::ValueTree& tree) { if (tree == list) return; list.removeListener(this); list = tree; list.addListener(this); stale = true; }
        void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { stale = true; }
        void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { stale = true; }
        void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { stale = true; }
        void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { stale = true; }
        ~PlaylistWatch() override { list.removeListener(this); }
    };
    // The take shown in the editor (D66 addition) and the scope that makes a note or controller edit write into it.
    struct EditedTake { juce::ValueTree part; int take = 0; };
    // editorOriginInBeats() for one edit generation, active part and part selection: the roll asks it once per note
    // in every paint and pointer move, and each read walks every part.
    struct EditorOriginRead { std::uint64_t generation = ~std::uint64_t {}; const void* active = nullptr; std::vector<juce::ValueTree> selection; double origin = 0; };
    // Every change anywhere in the edit's state bumps the generation, so derived warp data (the pulling markers, the
    // expected copy, whether the part's source was synced to it) is computed once per change, not on every paint:
    // a Slice leaves hundreds of parts, each asked for several times per frame.
    struct StateGeneration final : juce::ValueTree::Listener
    {
        std::atomic<std::uint64_t> value { 0 };
        juce::ValueTree watched;
        ~StateGeneration() override { watched.removeListener(this); }
        bool watch(const juce::ValueTree& state)
        {
            if (watched == state) return false;
            watched.removeListener(this);
            watched = state;
            watched.addListener(this);
            ++value;
            return true;
        }
        void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property) override
        {
            // Tracktion writes the transport's position here many times a second while it plays: not a change of
            // the edit's content, and counting it would read everything again on every tick of a playback.
            if (property == tracktion::IDs::position && tree.hasType(tracktion::IDs::TRANSPORT)) return;
            ++value;
        }
        void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { ++value; }
        void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { ++value; }
        void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { ++value; }
        void valueTreeRedirected(juce::ValueTree&) override { ++value; }
    };
    struct WarpCache
    {
        std::uint64_t generation = ~std::uint64_t {};
        juce::String expected;
        std::vector<audioQuantise::Marker> markers;
        audioQuantise::Plan plan; // D75: what the expected copy is rendered from
        bool synced = false;
    };
    struct AudioPartRead { std::uint64_t generation = 0, presence = 0; double when = 0; AudioPartView view; };
    struct MarkerLaneView { int height = marker::defaultHeight; bool collapsed = false; };

    // Plain values of the session: nothing here refers to the edit or the engine, which go before a base class does.
    // F03 view state: saved with the document, restored on open, never in the dirty flag.
    bool documentEditorOpenState = false;
    int documentEditorHeightState = 480, documentRacksHeightState = 0;
    int tempoTrackHeightState = 64;
    bool tempoTrackCollapsedState = false;
    bool mixerShownState = false, racksShownState = false;
    std::set<juce::String> mixerCollapsedState;
    std::array<std::set<juce::String>, 2> outputsCollapsedState; // D150: instrument track IDs, arrangement then mixer
    ViewZoom viewZoomState;
    double waveformZoomState = 1;
    bool showGainLinesState = false, showEditorGainLinesState = false;
    ArrangementFits arrangementFitsState;
    std::map<juce::String, MarkerLaneView> markerLaneViews;
    PlayStartMode playStartModeState = PlayStartMode::resume;
    grid::Setting gridState;
    int rulerRowsState = timecode::bit(timecode::Format::bars);
    std::array<timecode::Format, 2> transportFormats { timecode::Format::bars, timecode::Format::time };
    mutable double lastSampleRate = 44100;
    // Where the last playback run started; a locate clears it.
    std::optional<double> playAnchor;
    struct ChordLaneView { int height = chord::defaultHeight; bool shown = false, collapsed = false, armed = false; } chordLaneView;
    ChordRollView chordRollState;
    ScoreRollView scoreRollState;
    struct TransposeLaneView { int height = transpose::defaultHeight; bool shown = false, collapsed = false; } transposeLaneView;
    bool metronomeEnabledState = false;
    float metronomeGain = 0.5f;
    // D31: application setting, on by default, stored with the other session preferences.
    bool midiChaseEnabledState = true;
    AutoMonitoring autoMonitoringState = AutoMonitoring::onArmOrSelection;
    bool lowLatencyAuto = false, lowLatencyManual = false, lowLatencyActive = false, changingLatencyBuffer = false;
    bool lowLatencyTake = false; // D38: a take is running or starting (automatic mode)
    int lowLatencyBuffer = 128, normalBuffer = 0, appliedLowBuffer = 0, failedLatencyBuffer = 0;
    juce::String lowLatencyDevice, lowLatencyError;
    // Cached discovery only, never a second routing/model authority.
    mutable bool audioInputCacheDirty = true;
    mutable const juce::AudioIODevice* audioInputCacheDevice = nullptr;
    mutable juce::String audioInputCacheFingerprint;
    mutable std::vector<juce::MidiDeviceInfo> cachedAudioInputs;
    mutable std::vector<std::pair<juce::String, juce::String>> cachedAudioInputKeys;
    double araRateMemoRate = 0; // the rate and media folder araRateCopies was filled for (under araRateLock)
    juce::String araRateMemoRoot;
    std::map<juce::String, juce::String> araRateFailures; // part -> the rate it could not be read at (D87 notice)
    std::mutex araRateLock;
    std::map<juce::String, juce::File> araRateCopies; // original path -> its copy at the engine's rate, or itself
    double captureNotBefore = 0, captureLastSample = 0;
    std::map<juce::String, double> captureConsumed;
    juce::String captureCacheKey;
    juce::String mapRack, mapMacroID;
    int macroRevision = 0;
    unsigned openedDocuments = 0;
    juce::File recoverySlot, recoveryOriginal, captureCheckpoint;
    juce::String recoveryNotice;
    bool recoveryAfterStop = false, recoveryFailed = false;
    double recoveryDue = 0;
    // Armed chord recording: the pass being heard and what earlier loop passes heard.
    std::optional<chord::Recorder> chordTake;
    std::vector<chord::Event> chordTakeEvents;
    double chordTakeLastBeat = 0, chordTakeStart = 0;
    bool chordTakeOnly = false; // a take with no MIDI track: the transport plays, only chords record
    std::optional<tap::Trigger> tapTriggerState;
    int tapControllerValue = 0;
    std::array<std::optional<viewTrigger::Trigger>, 10> viewPresetTriggers;
    std::array<int, 10> viewPresetLastCc {};
    int viewPresetLearnSlot = 0;
    juce::File rackLibrary, trackLibrary, templateLibrary; // D59.5, D94, D110: empty for the default libraries
    bool playlistOn = false, playlistStarted = false, playlistPosted = false;
    int playlistEntry = -1, playlistIdleTicks = 0;
    std::vector<int> playlistEntries;
    std::vector<arrangementTrack::Block> playlistBlocks;
    bool loopEnabled = false, punchOn = false;
    // D90: a playback that started before the project end stops there.
    bool stopAtEnd = false;
    // D90: the punch range of the running take and what the track held before it, so Stop can drop
    // what the take captured outside the range inside the take's own undo step.
    std::optional<locator::Range> takePunch;
    juce::Array<juce::MidiDeviceInfo> recordingInputs, recordingOutputs;
    std::optional<locator::Range> audioTakeLoop;
    std::vector<AudioRecordingStop> recordingNotices; // Completed takes, oldest first.
    // D65: transport segments in stream time, and what is consumed or belongs to a take.
    std::vector<capture::Segment> captureSegments;
    std::optional<capture::Phrase> captureCache;
};
}
