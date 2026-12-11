use crate::{
    HistoryView, InsertView, InterruptedView, Meter, NotePreview, RecentProject, RecoveryEntry,
    TakeStopped, TransportView, import,
};
use clef_model::{
    midi::ClipId,
    project::{self, AudioSettings, Project, Track},
};
use clef_plugin_host::quarantine::Entry;
use std::{
    collections::{BTreeMap, HashMap},
    path::PathBuf,
    sync::Arc,
};

#[derive(Clone, Default, PartialEq, Eq)]
pub struct TrackView {
    pub id: u64,
    pub status: String,
    /// The instrument plugin bundle is missing, from the session's cached path check.
    pub missing: bool,
    pub diagnostics: String,
    pub loading: bool,
    pub lost: bool,
    pub loss_version: u64,
    /// T43: "Could not load <instrument>: <reason>" after the last load failed, until another
    /// load starts; empty otherwise.
    pub load_error: String,
}
/// T43: one instrument that could not load, for the UI's notice.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct LoadFailure {
    /// Increases with every failure, so the UI can tell new ones from those it has shown.
    pub sequence: u64,
    pub track: u64,
    pub instrument: String,
    pub reason: String,
}
#[derive(Clone, Default, PartialEq, Eq)]
pub struct Snapshot {
    pub project: Project,
    pub selected: Option<u64>,
    pub tracks: Vec<TrackView>,
    pub inserts: HashMap<u64, InsertView>,
    pub quarantine: Vec<Entry>,
    pub quarantine_error: String,
    pub notice: u64,
    pub path: Option<PathBuf>,
    pub project_open: bool,
    pub read_only: bool,
    pub recovered_from: Option<PathBuf>,
    pub history_ready: bool,
    pub history_message: String,
    pub recents: Vec<RecentProject>,
    pub recoveries: Vec<RecoveryEntry>,
    pub dirty: bool,
    /// The saved project's arrangement view (scroll, zoom, snap) changed since it was last
    /// written; it is saved silently when leaving the project (T37 L4).
    pub view_unsaved: bool,
    pub edit_history: HistoryView,
    pub loaded: bool,
    pub active: bool,
    pub editor: bool,
    pub failed: bool,
    pub message: String,
    pub actual: String,
    /// The running device's sample rate in hertz, 0 while audio is off (T41).
    pub rate: u32,
    /// The audio configuration in use while audio runs, after any fallback (T39).
    pub audio: Option<AudioSettings>,
    /// Clef's global audio preferences, when saved.
    pub audio_preferences: Option<AudioSettings>,
    /// The user's keyboard-shortcut changes by command id (`None` = cleared), as saved in the
    /// global preferences (T18). The UI owns their meaning.
    pub shortcuts: Arc<BTreeMap<String, Option<String>>>,
    pub transport: TransportView,
    /// T53: the enabled MIDI inputs of the running audio, by index, and whether each is open.
    pub midi_inputs: Vec<(String, bool)>,
    /// T53: armed instrument tracks; any number at once.
    pub armed: std::collections::BTreeSet<u64>,
    pub recording: bool,
    pub record_unavailable: Option<&'static str>,
    pub recording_region: Option<[u64; 2]>,
    /// T53: the growing notes of each recording instrument track.
    pub recording_notes: BTreeMap<u64, Arc<NotePreview>>,
    pub clip_edit_selection: Option<Vec<ClipId>>,
    pub project_epoch: u64,
    pub track_meters: std::collections::BTreeMap<u64, Meter>,
    pub master_meter: Meter,
    /// T43: the latest instrument load failures, oldest first.
    pub load_failures: Vec<LoadFailure>,
    /// T14 R31: media whose file is not in the project's package; their parts play silence.
    pub missing_media: std::collections::BTreeSet<u64>,
    /// T14 R26: media recorded at another rate than the running device; they play silence.
    pub unavailable_media: std::collections::BTreeSet<u64>,
    /// T14 R13: audio tracks whose input the running device does not offer (`A!`).
    pub unavailable_inputs: std::collections::BTreeSet<u64>,
    /// T14: input channels of the running audio input (0 without one).
    pub input_channels: usize,
    /// T14 R12: armed audio tracks; any number at once (D106).
    pub audio_armed: std::collections::BTreeSet<u64>,
    /// T14 D106: the audio take's recording region in ticks while it records.
    pub audio_recording_region: Option<[u64; 2]>,
    /// T27 (D70): anti-click fades on audio parts, an application preference.
    pub anti_click: bool,
    /// T27: the take each audio track solos instead of its comp (view state, never saved).
    pub solo_takes: BTreeMap<u64, usize>,
    /// T14 D106: the incoming waveform of each recording track.
    pub audio_recording_peaks: Option<clef_engine::take::LivePeaks>,
    /// T14 R23: the last take the disk stopped (D106 stopped notice), until dismissed.
    pub take_stopped: Option<TakeStopped>,
    /// T14 R8: interrupted recordings found in the package (U6 notice).
    pub interrupted: Vec<InterruptedView>,
    /// T14 R15/R17: audio tracks monitoring now, with their monitor latency in tenths of a
    /// millisecond.
    pub monitoring: std::collections::BTreeMap<u64, u32>,
    /// T14: the audio import in progress, and the outcome of the last one.
    pub import: Option<import::ImportProgress>,
    pub import_report: Option<import::ImportReport>,
}
impl Snapshot {
    /// T14 R5/R31: the package the project's media live in, the saved package or the one a
    /// recovered project came from.
    pub fn media_package(&self) -> Option<PathBuf> {
        self.path
            .clone()
            .or_else(|| self.recovered_from.clone())
            .filter(|path| clef_model::project::is_package(path))
    }
    pub fn track(&self) -> Option<&Track> {
        self.project
            .tracks
            .iter()
            .find(|t| Some(t.id) == self.selected)
    }
    pub fn state(&self, id: u64) -> Option<&TrackView> {
        self.tracks.iter().find(|t| t.id == id)
    }
    pub fn losses(&self) -> Vec<String> {
        self.project
            .tracks
            .iter()
            .filter(|t| self.state(t.id).is_some_and(|s| s.lost))
            .map(|t| t.name.clone())
            .chain(
                self.project
                    .tracks
                    .iter()
                    .flat_map(|track| &track.inserts)
                    .chain(&self.project.master_inserts)
                    .filter(|insert| {
                        self.inserts
                            .get(&insert.id)
                            .is_some_and(|state| state.loss_version.is_some())
                    })
                    .map(|insert| insert.plugin.name.clone()),
            )
            .collect()
    }
    pub fn retained_losses(&self) -> Vec<(u64, u64)> {
        self.tracks
            .iter()
            .filter(|track| track.lost)
            .map(|track| (track.id, track.loss_version))
            .chain(
                self.inserts
                    .iter()
                    .filter_map(|(&id, view)| view.loss_version.map(|version| (id, version))),
            )
            .collect()
    }
    pub(crate) fn for_ui(&self) -> Self {
        fn without_state(inserts: &[project::Insert]) -> Vec<project::Insert> {
            inserts
                .iter()
                .map(|insert| project::Insert {
                    state: Arc::default(),
                    ..insert.clone()
                })
                .collect()
        }
        Self {
            project: Project {
                piano_roll_view: Default::default(),
                version: self.project.version,
                next_id: self.project.next_id,
                audio: self.project.audio.clone(),
                timeline: self.project.timeline.clone(),
                record_mode: self.project.record_mode,
                audio_record_mode: self.project.audio_record_mode,
                midi: self.project.midi.clone(),
                arrangement_view: self.project.arrangement_view,
                master: self.project.master,
                master_inserts: without_state(&self.project.master_inserts),
                format: self.project.format,
                audio_parts: self.project.audio_parts.clone(),
                tracks: self
                    .project
                    .tracks
                    .iter()
                    .map(|t| Track {
                        midi_input: Default::default(),
                        colour: t.colour,
                        id: t.id,
                        name: t.name.clone(),
                        plugin: t.plugin.clone(),
                        instrument_bypassed: t.instrument_bypassed,
                        instrument_offline: t.instrument_offline,
                        record_mode: t.record_mode,
                        mix: t.mix,
                        automation: t.automation.clone(),
                        inserts: without_state(&t.inserts),
                        take_lanes: t.take_lanes.clone(),
                        kind: t.kind,
                        output: t.output,
                        sends: t.sends.clone(),
                        state: Arc::default(),
                    })
                    .collect(),
            },
            selected: self.selected,
            tracks: self.tracks.clone(),
            inserts: self.inserts.clone(),
            quarantine: self.quarantine.clone(),
            quarantine_error: self.quarantine_error.clone(),
            notice: self.notice,
            path: self.path.clone(),
            project_open: self.project_open,
            read_only: self.read_only,
            recovered_from: self.recovered_from.clone(),
            history_ready: self.history_ready,
            history_message: self.history_message.clone(),
            recents: self.recents.clone(),
            recoveries: self.recoveries.clone(),
            dirty: self.dirty,
            view_unsaved: self.view_unsaved,
            edit_history: self.edit_history.clone(),
            loaded: self.loaded,
            active: self.active,
            editor: self.editor,
            failed: self.failed,
            load_failures: self.load_failures.clone(),
            missing_media: self.missing_media.clone(),
            unavailable_media: self.unavailable_media.clone(),
            unavailable_inputs: self.unavailable_inputs.clone(),
            input_channels: self.input_channels,
            audio_armed: self.audio_armed.clone(),
            take_stopped: self.take_stopped.clone(),
            audio_recording_region: self.audio_recording_region,
            anti_click: self.anti_click,
            solo_takes: self.solo_takes.clone(),
            audio_recording_peaks: self.audio_recording_peaks.clone(),
            interrupted: self.interrupted.clone(),
            monitoring: self.monitoring.clone(),
            import: self.import.clone(),
            import_report: self.import_report.clone(),
            message: self.message.clone(),
            actual: self.actual.clone(),
            rate: self.rate,
            audio: self.audio.clone(),
            audio_preferences: self.audio_preferences.clone(),
            shortcuts: self.shortcuts.clone(),
            transport: self.transport,
            armed: self.armed.clone(),
            midi_inputs: self.midi_inputs.clone(),
            recording: self.recording,
            record_unavailable: self.record_unavailable,
            recording_region: self.recording_region,
            recording_notes: self.recording_notes.clone(),
            clip_edit_selection: self.clip_edit_selection.clone(),
            project_epoch: self.project_epoch,
            track_meters: self.track_meters.clone(),
            master_meter: self.master_meter,
        }
    }
}
