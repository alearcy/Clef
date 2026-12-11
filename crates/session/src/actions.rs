use crate::{InsertAction, MixChange};
use clef_model::{
    Plugin,
    midi::{Arrangement, ClipEdit, CompEdit, Mode},
    project::{ArrangementView, AudioSettings, TakeLanes, TrackKind, TrackMode},
    timeline::{StopMode, Tempo},
};
use std::{collections::BTreeMap, path::PathBuf, sync::Arc};

pub enum Action {
    Shutdown,
    PreviewMix(Option<MixChange>),
    CommitMix(MixChange),
    /// T41: a drag-paint over several channels' Mute or Solo, one undo step.
    CommitMixBatch(Vec<MixChange>),
    WriteAutomation {
        epoch: u64,
        track: u64,
        parameter: clef_model::mixer::automation::Parameter,
        points: Vec<clef_model::mixer::automation::Point>,
    },
    /// T41: the project's recording bit depth and transport second counter.
    SetFormat(clef_model::project::ProjectFormat),
    ResetMeter(u64, clef_model::mixer::Target),
    Insert(u64, clef_model::mixer::Target, InsertAction),
    InstrumentBypass {
        epoch: u64,
        id: u64,
        bypassed: bool,
    },
    InstrumentOffline {
        epoch: u64,
        id: u64,
        offline: bool,
    },
    New,
    Open(PathBuf),
    DiscardBeforeClose,
    /// Write a changed arrangement view of a clean, saved project before the app closes.
    SaveViewBeforeClose,
    Recover(String),
    DiscardRecovery(String),
    RemoveRecent(PathBuf),
    RelinkRecent(PathBuf, PathBuf),
    /// Rename the open, saved project on disk in its folder; `.clef` is added.
    RenameProject(String),
    Save {
        path: PathBuf,
        replace: bool,
        track_name: Option<(u64, String)>,
        use_retained: Vec<(u64, u64)>,
    },
    AddTrack(Option<(u64, String)>),
    /// T41: the New Tracks dialog: `count` tracks of `kind`, named `name` (numbered when more
    /// than one; empty keeps the default names), Instrument tracks optionally loading `plugin`.
    AddTracks {
        kind: TrackKind,
        count: usize,
        name: String,
        plugin: Option<Plugin>,
    },
    AddBus {
        assign: Option<u64>,
    },
    AddBusSend {
        track: u64,
    },
    SetOutput {
        epoch: u64,
        track: u64,
        output: Option<u64>,
    },
    Send {
        epoch: u64,
        track: u64,
        edit: SendEdit,
    },
    SelectTrack(u64, Option<(u64, String)>),
    /// Removes these tracks as one undo step.
    RemoveTracks(Vec<u64>),
    MoveTrack(u64, isize),
    Rename(u64, String),
    EditClips {
        expected: Arc<Arrangement>,
        edit: ClipEdit,
    },
    Audition {
        clip: clef_model::midi::ClipId,
        channel: u8,
        key: u8,
        velocity: u8,
    },
    ArrangementView(ArrangementView),
    /// T40: the piano roll's saved zoom and pitch-row height (view state).
    PianoRollView(clef_model::project::PianoRollView),
    TrackView {
        track: u64,
        lanes: TakeLanes,
    },
    CompEdit {
        expected: Arc<Arrangement>,
        track: u64,
        lane: usize,
        edit: CompEdit,
    },
    TakeToNewTrack {
        expected: Arc<Arrangement>,
        track: u64,
        lane: usize,
    },
    SeekHistory {
        version: u64,
        target: usize,
    },
    Select(u64, Plugin),
    /// Apply audio settings to Clef's global preferences or, with `project`, as this
    /// project's override; audio restarts with them (T39).
    Settings {
        audio: AudioSettings,
        project: bool,
    },
    /// Replace the saved keyboard-shortcut changes (T18).
    SetShortcuts(BTreeMap<String, Option<String>>),
    Editor(u64, bool),
    Restart(u64),
    Reactivate(Plugin),
    Transport(TransportAction),
    /// T14: import audio files onto an audio track at a tick, or onto new audio tracks.
    ImportAudio {
        files: Vec<PathBuf>,
        track: Option<u64>,
        at: u64,
    },
    /// T14: stop the running import; files already imported are kept.
    CancelImport,
    /// T53: set an instrument track's MIDI input route (one undo step).
    SetMidiInput(u64, clef_model::project::MidiRoute),
    /// T14: set an audio track's input, channel format and monitoring (one undo step).
    SetAudioTrack(u64, clef_model::project::AudioTrack),
    /// T14 R12: arm or disarm an audio track for recording; audio arms are independent.
    ArmAudio(u64, bool),
    /// T14 R8: recover or discard the interrupted recordings (U6).
    RecoverInterrupted,
    DiscardInterrupted,
    /// T14: close the stopped-take notice.
    DismissTakeStopped,
    /// T14 R26a: move, trim, split, duplicate, paste, delete, mute or rename audio parts.
    EditAudioParts(clef_model::audio::PartEdit),
    GlueAudioParts {
        track: u64,
        parts: Vec<u64>,
    },
    /// T14 U7: convert the media at another rate than the device.
    ConvertMedia,
    /// T14 U5: add audio tracks; `next_free` gives each the next unused input (else none).
    AddAudioTracks {
        count: usize,
        name: String,
        format: clef_model::project::ChannelFormat,
        next_free: bool,
    },
    /// T14 R32: relink missing media to a file.
    RelinkMedia(u64, PathBuf),
    /// T27: solo one take of an audio track instead of its comp, or end the solo. View state:
    /// never saved, never an undo step.
    SoloTake {
        track: u64,
        take: Option<usize>,
    },
    /// T27 (D70): anti-click fades on audio parts (an application preference).
    SetAntiClick(bool),
    /// T27: copy one take of an audio track's parts to a new audio track below it.
    AudioTakeToNewTrack {
        track: u64,
        take: usize,
    },
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SendEdit {
    Add {
        target: u64,
    },
    Remove {
        id: u64,
    },
    SetTarget {
        id: u64,
        target: u64,
    },
    SetPre {
        id: u64,
        pre: bool,
    },
    SetEnabled {
        id: u64,
        enabled: bool,
    },
    /// Transient drag value: reaches the engine, not the project or history, and is not
    /// acknowledged to the UI.
    PreviewLevel {
        id: u64,
        level: i16,
    },
    /// Ends a preview without an edit, for example when the drag is cancelled.
    CancelPreview,
    CommitLevel {
        id: u64,
        level: i16,
    },
}
impl SendEdit {
    /// Whether the edit is a transient preview that the session does not acknowledge.
    pub fn is_preview(self) -> bool {
        matches!(self, Self::PreviewLevel { .. } | Self::CancelPreview)
    }
}
#[derive(Clone, Copy)]
pub enum TransportAction {
    Play,
    Record,
    Arm(u64),
    SetRecordMode(Mode),
    /// T27: the audio global record mode.
    SetAudioRecordMode(Mode),
    SetTrackRecordMode(u64, TrackMode),
    Stop,
    Locate(u64),
    SetTempo(Tempo),
    RemoveTempo(u32),
    SetLoopRange([u64; 2]),
    ToggleLoop,
    ToggleClick,
    ToggleCountIn,
    /// T14 R19: count-in bars, 0 to 2.
    SetCountIn(u8),
    /// T14 R20: punch recording on or off, and its range in ticks.
    TogglePunch,
    SetPunchRange([u64; 2]),
    SetStopMode(StopMode),
}
