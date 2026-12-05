use super::*;
mod audio_tracks;
pub(crate) mod cache;
mod history;
#[path = "recording.rs"]
mod midi_recording;
mod plugins;
mod project;
mod tracks;
mod transport;

pub(crate) const AUTOSAVE_INTERVAL: Duration = Duration::from_secs(60);
/// Device and plugin-path rescans share this cadence.
pub(crate) const RESCAN_INTERVAL: Duration = Duration::from_secs(2);
/// T20: the device name a test instance's manual driver reports in its audio settings.
pub(crate) const MANUAL_DEVICE: &str = "Clef manual driver";
/// Per-block engine counters are republished at most this often, so an idle session does not
/// wake the UI on every poll.
pub(crate) const VOLATILE_INTERVAL: Duration = Duration::from_secs(1);
/// Most recent load failures a snapshot carries.
pub(crate) const LOAD_FAILURES: usize = 32;
#[derive(PartialEq, Eq)]
pub(crate) struct FileStamp {
    pub(crate) length: u64,
    pub(crate) modified: std::time::SystemTime,
    pub(crate) inode: u64,
}
impl FileStamp {
    pub(crate) fn read(path: &std::path::Path) -> Result<Self> {
        use std::os::unix::fs::MetadataExt;
        let metadata = std::fs::metadata(clef_model::project::state_path(path))?;
        Ok(Self {
            length: metadata.len(),
            modified: metadata.modified()?,
            inode: metadata.ino(),
        })
    }
}
#[derive(Default)]
pub(crate) struct Runtime {
    pub(crate) instrument: Option<Instrument>,
    pub(crate) broker: Option<Broker>,
    pub(crate) editor: bool,
    pub(crate) editor_before: Option<Vec<u8>>,
    pub(crate) pending_editor: bool,
    pub(crate) touched: bool,
    pub(crate) lost: bool,
    pub(crate) loading: bool,
    pub(crate) request: u64,
    pub(crate) error: String,
    /// T43: the instrument whose last load failed, as "<name> · <format>".
    pub(crate) failed: String,
}
pub(crate) struct Loaded {
    pub(crate) instrument: Instrument,
    pub(crate) initial: Arc<[u8]>,
    pub(crate) prepared: bool,
}
pub(crate) struct LoadJob {
    pub(crate) id: u64,
    pub(crate) generation: u64,
    pub(crate) request: u64,
    pub(crate) plugin: Plugin,
    pub(crate) replacement: bool,
    pub(crate) cancel: Arc<AtomicBool>,
    pub(crate) receive: mpsc::Receiver<std::result::Result<Loaded, String>>,
    pub(crate) thread: Option<std::thread::JoinHandle<()>>,
}
/// T53: one track a MIDI capture records.
pub(crate) struct CaptureTarget {
    pub(crate) id: u64,
    pub(crate) mode: Mode,
    pub(crate) baseline: ControllerBaseline,
    pub(crate) preview_key: Option<(u64, usize)>,
    pub(crate) preview: Option<recording::LivePreview>,
}
/// The MIDI capture of a record pass: every armed instrument track (T53), with the messages
/// of all of them in arrival order.
pub(crate) struct Capture {
    pub(crate) targets: Vec<CaptureTarget>,
    pub(crate) map: SampleMap,
    pub(crate) input: Vec<Captured>,
    pub(crate) window: Option<Projection>,
    pub(crate) interruption: Option<String>,
    pub(crate) stopping: bool,
}
impl Capture {
    /// The most messages the capture keeps: one track's limit per target, up to
    /// `MAX_CAPTURE_TRACKS` tracks' worth.
    pub(crate) fn limit(&self) -> usize {
        recording::MAX_CAPTURE_MESSAGES * self.targets.len().clamp(1, recording::MAX_CAPTURE_TRACKS)
    }
    /// The messages of track `id`, in order.
    pub(crate) fn track_input(&self, id: u64) -> Vec<Captured> {
        self.input
            .iter()
            .filter(|event| event.track == id)
            .copied()
            .collect()
    }
}
pub struct Session {
    pub(crate) executable: PathBuf,
    pub(crate) silence: Arc<AtomicBool>,
    pub view: Snapshot,
    pub(crate) runtimes: HashMap<u64, Runtime>,
    pub(crate) insert_workers: HashMap<u64, inserts::Runtime>,
    pub(crate) insert_loss_version: u64,
    pub(crate) engine: Option<Engine>,
    pub(crate) jobs: Vec<LoadJob>,
    pub(crate) generation: u64,
    pub(crate) registry: PathBuf,
    pub(crate) registry_error: String,
    pub(crate) file_stamp: Option<FileStamp>,
    pub(crate) last_devices: Instant,
    pub(crate) recording: Option<Capture>,
    pub(crate) deferred_play: Option<bool>,
    pub(crate) history: Option<Store>,
    pub(crate) journal: Option<Journal>,
    pub(crate) checkpoint: Option<std::thread::JoinHandle<std::result::Result<(), String>>>,
    pub(crate) last_checkpoint: Instant,
    pub(crate) checkpoint_take: bool,
    pub(crate) edits: History,
    /// T52: the steps of the record pass that has not finished yet.
    pub(crate) record_pass: RecordPass,
    pub(crate) mixer: mixer::Mixer,
    pub(crate) send_preview: Option<SendPreview>,
    pub(crate) other_changes: bool,
    /// The editor views as last written to or read from the project file.
    pub(crate) saved_view: (
        clef_model::project::ArrangementView,
        clef_model::project::PianoRollView,
    ),
    pub(crate) volatile: Volatile,
    pub(crate) paths: Paths,
    pub(crate) preferences: audio::Preferences,
    /// T27: the editing preferences (anti-click fades).
    pub(crate) editing: editing::Editing,
    pub(crate) shortcuts_path: Option<PathBuf>,
    /// Start audio automatically when a project opens (the app; tests start it explicitly).
    pub(crate) auto_audio: bool,
    pub(crate) audio_pending: bool,
    /// T20: the rate and buffer of a test instance's manual driver; `None` uses devices.
    pub(crate) manual_audio: Option<(u32, u32)>,
    /// T20: the worker budget of a test instance's manual driver, when not the default.
    pub(crate) manual_budget: Option<std::time::Duration>,
    /// T20 M4: the synthetic audio input of a test instance's manual driver, if any.
    pub(crate) manual_input: Option<clef_engine::input::SyntheticAudio>,
    /// T53: the enabled synthetic MIDI inputs of a test instance.
    pub(crate) manual_midi_inputs: Vec<String>,
    /// T43: the last `LoadFailure::sequence` handed out.
    pub(crate) load_failure_sequence: u64,
    /// The sample rate loaded workers run at.
    pub(crate) worker_rate: u32,
    /// T14: the engine brokers that play the audio tracks from disk.
    pub(crate) audio_brokers: HashMap<u64, Broker>,
    /// T14: the audio import running in the background.
    pub(crate) import: Option<import::ImportJob>,
    /// T14: the audio take being written, and the interrupted recordings found on open.
    pub(crate) audio_recording: Option<audio_take::AudioRecording>,
    pub(crate) interrupted: Vec<clef_engine::take::Interrupted>,
}
/// A transient send-level drag value applied to the engine but not to the project.
#[derive(Clone, Copy)]
pub(crate) struct SendPreview {
    pub(crate) epoch: u64,
    pub(crate) track: u64,
    pub(crate) id: u64,
    pub(crate) level: i16,
}
impl Session {
    pub fn new(executable: PathBuf) -> Self {
        match quarantine::location() {
            Ok(path) => {
                let mut session = Self::with_registry(path, executable);
                session.auto_audio = true;
                session
            }
            Err(e) => {
                let mut s = Self::with_registry(PathBuf::new(), executable);
                s.registry_error = e.to_string();
                s
            }
        }
    }
    pub(crate) fn with_registry(registry: PathBuf, executable: PathBuf) -> Self {
        let (entries, error) = match quarantine::read(&registry) {
            Ok(v) => (v, String::new()),
            Err(e) => (Vec::new(), e.to_string()),
        };
        let history = registry
            .parent()
            .filter(|p| p.is_absolute())
            .map(|p| Store(p.to_owned()));
        let (preferences, preferences_error) = registry
            .parent()
            .filter(|p| p.is_absolute())
            .map(|p| audio::Preferences::read(p.join("audio.json")))
            .unwrap_or_default();
        let (editing, editing_error) = registry
            .parent()
            .filter(|p| p.is_absolute())
            .map(|p| editing::Editing::read(p.join("editing.json")))
            .unwrap_or_default();
        let shortcuts_path = registry
            .parent()
            .filter(|p| p.is_absolute())
            .map(|p| p.join("shortcuts.json"));
        let (shortcuts, shortcuts_error) = shortcuts_path
            .as_deref()
            .map(shortcuts::read)
            .unwrap_or_default();
        Self {
            executable,
            silence: Arc::new(AtomicBool::new(true)),
            view: Snapshot {
                quarantine: entries,
                audio_preferences: preferences.audio.clone(),
                anti_click: editing.anti_click,
                shortcuts: Arc::new(shortcuts),
                message: [preferences_error, editing_error, shortcuts_error]
                    .into_iter()
                    .flatten()
                    .collect::<Vec<_>>()
                    .join(" "),
                ..Default::default()
            },
            runtimes: HashMap::new(),
            insert_workers: HashMap::new(),
            insert_loss_version: 1,
            engine: None,
            audio_brokers: HashMap::new(),
            import: None,
            audio_recording: None,
            interrupted: Vec::new(),
            jobs: Vec::new(),
            generation: 0,
            registry,
            registry_error: error,
            file_stamp: None,
            last_devices: Instant::now(),
            recording: None,
            deferred_play: None,
            history,
            journal: None,
            checkpoint: None,
            last_checkpoint: Instant::now(),
            checkpoint_take: false,
            edits: History::default(),
            record_pass: RecordPass::default(),
            mixer: mixer::Mixer::default(),
            send_preview: None,
            other_changes: false,
            saved_view: Default::default(),
            volatile: Volatile::default(),
            paths: Paths::default(),
            preferences,
            editing,
            shortcuts_path,
            auto_audio: false,
            manual_audio: None,
            manual_budget: None,
            manual_input: None,
            manual_midi_inputs: Vec::new(),
            load_failure_sequence: 0,
            audio_pending: false,
            worker_rate: clef_plugin_host::protocol::RATE,
        }
    }

    /// T20: an explicitly launched test instance. Quarantine, history and preferences live in
    /// `support`, never in the user's Application Support directory, and audio runs through
    /// a manual driver at `rate` and `buffer` instead of a device. Audio starts by itself once
    /// a project is open, as in the app; drive it with [`Session::manual_driver`].
    pub fn test_instance(support: &Path, executable: PathBuf, rate: u32, buffer: u32) -> Self {
        let mut session = Self::with_registry(support.join("quarantine.json"), executable);
        session.manual_audio = Some((rate, buffer));
        session.auto_audio = true;
        session.load_history();
        session
    }

    /// T20: the manual driver of a running test-instance engine. A Save or a settings change
    /// restarts the engine, which replaces the driver.
    pub fn manual_driver(
        &self,
    ) -> Option<Arc<std::sync::Mutex<clef_engine::multitrack::ManualDriver>>> {
        self.engine.as_ref().and_then(Engine::manual_driver)
    }

    /// T20: the time a worker may spend on one block under this test instance's manual
    /// driver, now and after every engine restart. Injected-lateness scenarios shorten it.
    pub fn set_manual_budget(&mut self, budget: std::time::Duration) {
        self.manual_budget = Some(budget);
        if let Some(driver) = self.manual_driver() {
            driver
                .lock()
                .unwrap_or_else(|error| error.into_inner())
                .set_worker_budget(budget);
        }
    }

    /// T20 M4: give this test instance's manual driver a synthetic audio input from its next
    /// engine start on (including every restart). Set it before audio starts.
    pub fn set_synthetic_input(&mut self, input: clef_engine::input::SyntheticAudio) -> Result<()> {
        if self.manual_audio.is_none() {
            return Err("only a test instance has a synthetic input".into());
        }
        if self.engine.is_some() {
            return Err("set the synthetic input before audio starts".into());
        }
        self.manual_input = Some(input);
        Ok(())
    }

    /// T53: enable synthetic MIDI inputs on this test instance from its next engine start on.
    /// Input `n` of the manual driver's scheduled MIDI is `ids[n]`; tracks route to these IDs.
    pub fn set_synthetic_midi_inputs(&mut self, ids: Vec<String>) -> Result<()> {
        if self.manual_audio.is_none() {
            return Err("only a test instance has synthetic MIDI inputs".into());
        }
        if self.engine.is_some() {
            return Err("set the synthetic MIDI inputs before audio starts".into());
        }
        AudioSettings {
            midi: ids.clone(),
            ..AudioSettings::default()
        }
        .validate()?;
        self.manual_midi_inputs = ids;
        Ok(())
    }

    /// T20 M4: write a recovery checkpoint of the open project now and wait for it, as the
    /// background loop's autosave would. A test instance's `service` never autosaves.
    pub fn checkpoint_now(&mut self) -> Result<()> {
        if self.manual_audio.is_none() {
            return Err("only a test instance checkpoints on request".into());
        }
        if !self.view.project_open {
            return Err("no project is open".into());
        }
        self.finish_checkpoint();
        self.start_checkpoint()?;
        self.finish_checkpoint();
        if self.view.history_message.starts_with("Autosave ") {
            return Err(self.view.history_message.clone().into());
        }
        Ok(())
    }

    /// T20 M4: input frames the running audio take's writer has not read yet, if a take
    /// runs and its record window is known. A manual driver renders faster than real time;
    /// the harness waits while this grows, so the input never laps the writer.
    pub fn audio_take_lag(&self) -> Option<u64> {
        let cursor = self.audio_recording.as_ref()?.take_cursor()?;
        let written = self.engine.as_ref()?.input_history()?.written();
        Some(written.saturating_sub(cursor))
    }

    /// T20: one iteration of the background loop's polling, without autosave: completes
    /// loads, deferred Play, recording and the automatic audio start.
    pub fn service(&mut self) {
        self.poll();
    }

    /// T20: background work a test instance is still waiting for, if anything: the automatic
    /// audio start, an instrument load or an audio import. It finishes on its own threads;
    /// scenarios wait on this predicate, with a bounded timeout, instead of sleeping.
    pub fn pending_work(&self) -> Option<&'static str> {
        if self.audio_pending && self.view.project_open && self.engine.is_none() {
            Some("audio start")
        } else if self.runtimes.values().any(|runtime| runtime.loading) {
            Some("instrument load")
        } else if self.import.is_some() {
            Some("audio import")
        } else {
            None
        }
    }

    /// T20: what the session is waiting for the running engine's callbacks to deliver, if
    /// anything: an unacknowledged transport command, latency alignment or a deferred Play.
    /// Under a manual driver these resolve only as the driver advances.
    pub fn engine_waiting(&self) -> Option<&'static str> {
        let engine = self.engine.as_ref()?;
        if self.deferred_play.is_some() {
            Some("deferred Play")
        } else if engine.transport.view().pending {
            Some("transport command")
        } else if !engine.aligned() {
            Some("latency alignment")
        } else {
            None
        }
    }

    pub fn apply(&mut self, action: Action) -> Result<()> {
        let result = self.apply_action(action);
        // T14: every action may add or remove audio tracks or change what they play.
        let synced = self.sync_audio_tracks();
        result.and(synced)
    }

    pub(crate) fn apply_action(&mut self, action: Action) -> Result<()> {
        self.view.clip_edit_selection = None;
        if self.view.recording {
            match &action {
                Action::Shutdown
                | Action::New
                | Action::Open(_)
                | Action::DiscardBeforeClose
                | Action::Recover(_)
                | Action::Save { .. }
                | Action::RenameProject(_)
                | Action::Settings { .. } => {
                    return Err("Stop recording before changing or saving the project.".into());
                }
                Action::Select(id, _) | Action::Restart(id) if self.view.armed.contains(id) => {
                    return Err("Stop recording before changing the armed instrument.".into());
                }
                Action::RemoveTracks(ids) if ids.iter().any(|id| self.view.armed.contains(id)) => {
                    return Err("Stop recording before changing the armed instrument.".into());
                }
                _ => {}
            }
        }
        match action {
            Action::PreviewMix(change) => {
                self.preview_mix(change)?;
                self.publish_mix();
                return Ok(());
            }
            Action::CommitMix(change) => {
                let result = self.commit_mix(change);
                self.publish_mix();
                result?;
            }
            Action::SetFormat(format) => {
                format.validate()?;
                if self.view.project.format != format {
                    self.view.project.format = format;
                    self.mark_other_change();
                }
            }
            Action::CommitMixBatch(changes) => {
                let result = self.commit_mix_batch(changes);
                self.publish_mix();
                result?;
            }
            Action::ResetMeter(epoch, target) => {
                if epoch == self.view.project_epoch {
                    self.reset_meter(target);
                }
            }
            Action::Insert(epoch, target, action) => self.edit_inserts(epoch, target, action)?,
            Action::InstrumentBypass {
                epoch,
                id,
                bypassed,
            } => self.set_instrument_bypass(epoch, id, bypassed)?,
            Action::InstrumentOffline { epoch, id, offline } => {
                self.set_instrument_offline(epoch, id, offline)?
            }
            Action::Shutdown => {}
            Action::New => {
                self.save_view_before_leaving();
                self.retire_journal()?;
                self.install_project(Project::default(), None, None);
                self.view.message = "New project. Add an instrument track to begin.".into();
            }
            Action::Open(path) => {
                let candidate = (|| -> Result<_> {
                    if !std::fs::metadata(clef_model::project::state_path(&path))?.is_file() {
                        return Err("Not a regular project file.".into());
                    }
                    let stamp = FileStamp::read(&path)?;
                    let project = Project::read(&path)?;
                    if FileStamp::read(&path)? != stamp {
                        return Err("project changed while opening; retry Open".into());
                    }
                    Ok((stamp, project))
                })();
                let (stamp, project) = candidate.inspect_err(|_| {
                    if let Some(recent) = self
                        .view
                        .recents
                        .iter_mut()
                        .find(|recent| recent.path == path)
                    {
                        recent.status = recovery::probe(&path);
                    }
                })?;
                self.save_view_before_leaving();
                self.retire_journal()?;
                self.note_recent(&path);
                self.install_project(project, Some(path), Some(stamp));
                self.view.notice += 1;
                self.view.message =
                    "Project opened. Audio stopped; instruments load on first explicit use.".into();
            }
            Action::DiscardBeforeClose => {
                self.retire_journal()?;
            }
            Action::SaveViewBeforeClose => self.save_view_before_leaving(),
            Action::Recover(id) => {
                let store = self
                    .history
                    .as_ref()
                    .ok_or("Project history is unavailable.")?;
                let journal = store.acquire(&id)?;
                let project = journal.recover()?;
                let original = journal.original();
                self.retire_journal()?;
                self.install_project(project, None, None);
                self.view.recovered_from = original;
                self.refresh_missing_media();
                self.mark_other_change();
                self.view.notice += 1;
                self.view.recoveries.retain(|entry| entry.id != id);
                self.view.message = "Recovered project. Use Save As to keep this copy.".into();
                self.journal = Some(journal);
            }
            Action::DiscardRecovery(id) => {
                let store = self
                    .history
                    .as_ref()
                    .ok_or("Project history is unavailable.")?;
                store.acquire(&id)?.retire()?;
                self.view.recoveries.retain(|entry| entry.id != id);
                self.view.message = "Recovery discarded.".into();
            }
            Action::RemoveRecent(path) => self.update_recents(RecentChange::Remove(&path))?,
            Action::RelinkRecent(old, new) => {
                self.update_recents(RecentChange::Relink(&old, &new))?
            }
            Action::RenameProject(name) => self.rename_project(&name)?,
            Action::Save {
                path,
                replace,
                track_name,
                use_retained,
            } => {
                if self.runtimes.values().any(|r| r.loading) {
                    return Err("wait for instrument loading before saving".into());
                }
                if let Some((id, name)) = track_name {
                    self.rename(id, name)?;
                }
                // T27: saving ends a solo take; the project keeps the comp.
                self.view.solo_takes.clear();
                self.view.dirty = true;
                let _lock = if replace && path.exists() {
                    let file = std::fs::OpenOptions::new()
                        .read(true)
                        .write(true)
                        .open(clef_model::project::state_path(&path))?;
                    file.try_lock()
                        .map_err(|e| format!("project busy in another session: {e}"))?;
                    Some(file)
                } else {
                    None
                };
                if replace
                    && self.view.path.as_ref() == Some(&path)
                    && self.file_stamp.as_ref() != Some(&FileStamp::read(&path)?)
                {
                    return Err("project changed outside this session; use Save As".into());
                }
                // The snapshot stops audio; it restarts once the save is done (and, should the
                // save fail, by the automatic start) so Record and monitoring keep working.
                let resume = self.engine.is_some();
                self.audio_pending |= resume;
                let candidate = self.capture(&use_retained)?;
                if replace
                    && self.view.path.as_ref() == Some(&path)
                    && self.file_stamp.as_ref() != Some(&FileStamp::read(&path)?)
                {
                    return Err("project changed during capture; use Save As".into());
                }
                // T14 R4: the media live in the open package, or in the package a recovered
                // project came from.
                let media_from = self.media_package();
                candidate.save_package(&path, replace, media_from.as_deref())?;
                self.saved_view = (candidate.arrangement_view, candidate.piano_roll_view);
                self.view.project = candidate;
                self.file_stamp = Some(FileStamp::read(&path)?);
                self.note_recent(&path);
                self.view.path = Some(path);
                self.view.read_only = false;
                self.view.recovered_from = None;
                self.refresh_missing_media();
                self.view.dirty = false;
                self.other_changes = false;
                self.edits.save();
                for runtime in self.runtimes.values_mut() {
                    runtime.touched = false;
                    runtime.lost = false;
                }
                self.clear_insert_losses();
                self.view.message = "Project saved. Editors closed for a coherent snapshot.".into();
                if resume {
                    match self.start_audio() {
                        Ok(()) => self.audio_pending = false,
                        Err(error) => {
                            self.view.message =
                                format!("Project saved, but audio did not restart: {error}")
                        }
                    }
                }
                if let Err(error) = self.retire_journal() {
                    self.view.history_message =
                        format!("Project saved, but old recovery could not be removed: {error}");
                }
            }
            Action::AddTrack(rename) => {
                if let Some((id, name)) = rename {
                    self.rename(id, name)?;
                }
                self.add_instrument(None)?;
            }
            Action::AddTracks {
                kind,
                count,
                name,
                plugin,
            } => self.add_tracks(kind, count, &name, plugin)?,
            Action::AddBus { assign } => self.add_bus(assign, None, None)?,
            Action::AddBusSend { track } => self.add_bus(None, Some(track), None)?,
            Action::SetOutput {
                epoch,
                track,
                output,
            } => self.set_output(epoch, track, output)?,
            Action::Send { epoch, track, edit } => self.edit_send(epoch, track, edit)?,
            Action::SelectTrack(id, rename) => {
                self.track(id)?;
                if let Some((old, name)) = rename {
                    self.rename(old, name)?;
                }
                self.select(Some(id))?;
                if self.track(id)?.plugin.is_some() && !self.track(id)?.instrument_offline {
                    self.request_load(id, None)?;
                }
            }
            Action::RemoveTracks(ids) => self.remove_tracks(&ids)?,
            Action::MoveTrack(id, delta) => {
                let index = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .position(|t| t.id == id)
                    .ok_or("track no longer exists")?;
                let target = index
                    .checked_add_signed(delta)
                    .filter(|n| *n < self.view.project.tracks.len())
                    .ok_or("cannot move beyond track list")?;
                if target != index {
                    let track = self.view.project.tracks.remove(index);
                    self.view.project.tracks.insert(target, track);
                    self.record_edit(Edit::Move {
                        id,
                        before: index,
                        after: target,
                    });
                }
            }
            Action::Rename(id, name) => self.rename(id, name)?,
            Action::EditClips { expected, edit } => self.edit_clips(&expected, &edit)?,
            Action::Audition {
                clip,
                channel,
                key,
                velocity,
            } => {
                self.refresh_transport();
                if self.history_available()
                    && let Some((track, _)) = self.view.project.midi.find_clip(clip)
                    && let Some(engine) = &self.engine
                {
                    engine.audition(track, channel, key, velocity);
                }
            }
            Action::ArrangementView(view) => {
                view.validate()?;
                if !self.view.project_open {
                    return Err("Open a project before changing its arrangement view.".into());
                }
                // View-only: saved with the next save or autosave, but never a reason for one.
                self.view.project.arrangement_view = view;
            }
            Action::PianoRollView(view) => {
                view.validate()?;
                if !self.view.project_open {
                    return Err("Open a project before changing its piano-roll view.".into());
                }
                self.view.project.piano_roll_view = view;
            }
            Action::TrackView { track, lanes } => {
                lanes.validate()?;
                if !self.view.project_open {
                    return Err("Open a project before changing its take lanes.".into());
                }
                let position = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .position(|item| item.id == track)
                    .ok_or("track no longer exists")?;
                if self.view.project.tracks[position].take_lanes != lanes {
                    self.view.project.tracks[position].take_lanes = lanes;
                    self.mark_other_change();
                }
            }
            Action::CompEdit {
                expected,
                track,
                lane,
                edit,
            } => self.comp_edit(&expected, track, lane, edit)?,
            Action::TakeToNewTrack {
                expected,
                track,
                lane,
            } => self.take_to_new_track(&expected, track, lane)?,
            Action::SeekHistory { version, target } => self.seek_history(version, target)?,
            Action::Select(id, plugin) => {
                self.track(id)?;
                self.request_load(id, Some(plugin))?;
            }
            Action::Settings { audio, project } => {
                if self.manual_audio.is_some() {
                    return Err("A test instance keeps its manual audio configuration.".into());
                }
                if self.runtimes.values().any(|r| r.loading) {
                    return Err("wait for instrument loading before reconfiguring".into());
                }
                audio.validate()?;
                let devices = Devices::enumerate()?;
                devices.validate(&audio)?;
                let name = devices
                    .audio
                    .iter()
                    .find(|device| device.id == audio.device)
                    .map(|device| device.name.clone())
                    .unwrap_or_default();
                self.stop()?;
                let override_audio = project.then(|| audio.clone());
                if !project {
                    self.preferences.write(audio, name)?;
                    self.view.audio_preferences = self.preferences.audio.clone();
                }
                if self.view.project.audio != override_audio {
                    self.view.project.audio = override_audio;
                    self.mark_other_change();
                }
                self.start_audio()?;
                if self.view.message.is_empty() {
                    self.view.message = "Settings applied. Audio restarted.".into();
                }
            }
            Action::SetShortcuts(saved) => {
                let path = self
                    .shortcuts_path
                    .as_deref()
                    .ok_or("Clef's Application Support directory is unavailable.")?;
                shortcuts::write(path, &saved)
                    .map_err(|error| format!("Keyboard shortcuts were not saved: {error}"))?;
                self.view.shortcuts = Arc::new(saved);
            }
            Action::Editor(id, open) => {
                if self.track(id)?.instrument_offline {
                    return Err("Instrument track is offline. Bring it online first.".into());
                }
                if open {
                    self.select(Some(id))?;
                }
                if !self
                    .runtimes
                    .get(&id)
                    .is_some_and(|r| r.instrument.is_some())
                {
                    self.request_load(id, None)?;
                    self.runtimes.entry(id).or_default().pending_editor = open;
                    self.view.message = "Loading instrument editor…".into();
                } else {
                    self.set_track_editor(id, open)?;
                }
            }
            Action::Restart(id) => {
                self.track(id)?;
                if self.engine.is_some()
                    && self
                        .runtimes
                        .get(&id)
                        .is_some_and(|r| r.instrument.is_some())
                {
                    self.attach(id)?;
                } else {
                    self.request_load(id, None)?;
                }
            }
            Action::Reactivate(plugin) => {
                let entries = quarantine::update(&self.registry, &plugin, None)?;
                self.merge_persisted_quarantine(entries, Some(&plugin));
                self.view.message = "Plugin reactivated. Select a track or Retry to load it; audio state is unchanged.".into();
            }
            Action::Transport(action) => self.transport(action)?,
            Action::ImportAudio { files, track, at } => self.start_import(files, track, at)?,
            Action::CancelImport => self.cancel_import(),
            Action::SetMidiInput(id, route) => self.set_midi_input(id, route)?,
            Action::SetAudioTrack(id, audio) => self.set_audio_track(id, audio)?,
            Action::RecoverInterrupted => self.recover_interrupted()?,
            Action::DiscardInterrupted => self.discard_interrupted()?,
            Action::DismissTakeStopped => self.view.take_stopped = None,
            Action::EditAudioParts(edit) => self.edit_audio_parts(edit)?,
            Action::SoloTake { track, take } => self.solo_take(track, take)?,
            Action::SetAntiClick(on) => {
                self.editing.set_anti_click(on)?;
                self.view.anti_click = on;
            }
            Action::AudioTakeToNewTrack { track, take } => {
                self.audio_take_to_new_track(track, take)?
            }
            Action::ConvertMedia => self.start_convert()?,
            Action::AddAudioTracks {
                count,
                name,
                format,
                next_free,
            } => self.add_audio_tracks(count, &name, format, next_free)?,
            Action::RelinkMedia(id, path) => self.relink_media(id, &path)?,
            Action::ArmAudio(id, armed) => {
                if !self.track(id)?.is_audio() {
                    return Err("Only audio tracks arm for audio recording.".into());
                }
                if armed {
                    self.view.audio_armed.insert(id);
                } else {
                    self.view.audio_armed.remove(&id);
                }
            }
        }
        self.publish_mix();
        self.refresh();
        Ok(())
    }

    pub(crate) fn refresh(&mut self) {
        let mut volatile = std::mem::take(&mut self.volatile);
        let due = volatile.due(Instant::now());
        if due {
            self.refresh_monitor_latency();
        }
        self.refresh_insert_views();
        self.refresh_transport();
        self.view.edit_history = self.edits.view(self.history_available());
        self.view.view_unsaved = self.view_unsaved();
        self.view.record_unavailable = self.record_unavailable();
        let missing: HashMap<u64, bool> = self
            .view
            .project
            .tracks
            .iter()
            .filter_map(|track| {
                let plugin = track.plugin.as_ref()?;
                Some((track.id, !self.paths.exists(&plugin.path)))
            })
            .collect();
        volatile.tracks.retain(|id, _| {
            self.runtimes
                .get(id)
                .is_some_and(|runtime| runtime.broker.is_some())
        });
        self.view.tracks = self.view.project.tracks.iter().map(|track| {
            let runtime = self.runtimes.get(&track.id);
            let missing = missing.get(&track.id).copied().unwrap_or(false);
            let status = if track.instrument_offline { "Offline" }
                else if track.plugin.is_none() { "Empty" }
                else if track.plugin.as_ref().is_some_and(|p| self.blocked(p)) { "Quarantined" }
                else if missing { "Missing" }
                else if runtime.is_some_and(|r| r.loading) { "Loading" }
                else if self.engine.is_some() && runtime.is_some_and(|r| r.instrument.is_some() && r.broker.is_none()) { "Unavailable" }
                else if runtime.is_some_and(|r| r.instrument.is_some()) { "Ready" }
                else if runtime.is_some_and(|r| !r.error.is_empty()) { "Unavailable" } else { "Not loaded" };
            let diagnostics = runtime.map(|r| {
                if let Some(broker) = &r.broker {
                    volatile.track(due, track.id, || {
                    let s = &broker.stats;
                    let error = s
                        .error
                        .lock()
                        .unwrap_or_else(|error| error.into_inner())
                        .clone()
                        .unwrap_or_default();
                    format!("latency {} samples · processed {} blocks · missed {} blocks · transition {} frames · stale {} blocks · MIDI {} / dropped {} · playback overflows {} · max RPC {} us · max worker {} us{}",
                        s.latency.load(Ordering::Relaxed),s.processed.load(Ordering::Relaxed),s.misses.load(Ordering::Relaxed),s.transition_frames.load(Ordering::Relaxed),s.stale.load(Ordering::Relaxed),s.midi_received.load(Ordering::Relaxed),s.midi_dropped.load(Ordering::Relaxed),s.playback_dropped.load(Ordering::Relaxed),s.max_rpc_us.load(Ordering::Relaxed),s.max_worker_us.load(Ordering::Relaxed), if error.is_empty() { String::new() } else { format!(" · {error}") })
                    })
                } else { r.error.clone() }
            }).unwrap_or_default();
            let load_error = runtime
                .filter(|r| !r.failed.is_empty() && !r.loading)
                .map(|r| format!("Could not load {}: {}", r.failed, r.error))
                .unwrap_or_default();
            TrackView { id: track.id, status: status.into(), missing, diagnostics, loading: runtime.is_some_and(|r| r.loading), lost: runtime.is_some_and(|r| r.lost), loss_version: runtime.map_or(0,|r|r.request), load_error }
        }).collect();
        let selected = self.view.selected.and_then(|id| self.runtimes.get(&id));
        self.view.loaded = selected.is_some_and(|r| r.instrument.is_some());
        self.view.editor = selected.is_some_and(|r| r.editor);
        self.view.failed = self.view.selected.is_some_and(|id| {
            self.view.state(id).is_some_and(|s| {
                matches!(s.status.as_str(), "Quarantined" | "Missing" | "Unavailable")
            })
        });
        self.view.quarantine_error = self.registry_error.clone();
        if let Some(engine) = &self.engine
            && (due || self.view.actual.is_empty())
        {
            self.view.actual = engine.diagnostics();
            self.view.rate = engine.rate();
        }
        self.volatile = volatile;
    }
    pub(crate) fn poll(&mut self) {
        // T39: audio starts by itself once a project is open; a failure waits for the next
        // apply, open or launch. T41 round 4: it also waits for instrument loads in flight,
        // because a start at another rate clears the track runtimes and would drop them.
        if self.auto_audio
            && self.audio_pending
            && self.view.project_open
            && self.engine.is_none()
            && !self.view.recording
            && !self.runtimes.values().any(|runtime| runtime.loading)
        {
            self.audio_pending = false;
            if let Err(error) = self.start_audio() {
                self.view.message = error.to_string();
            }
        }
        self.poll_inserts();
        let closed: Vec<_> = self
            .runtimes
            .iter_mut()
            .filter_map(|(&id, runtime)| {
                (runtime.editor
                    && runtime
                        .instrument
                        .as_mut()
                        .is_some_and(Instrument::editor_closed))
                .then_some(id)
            })
            .collect();
        for id in closed {
            if let Err(error) = self.finish_track_editor(id) {
                self.view.message = error.to_string();
            }
        }
        self.poll_jobs();
        self.poll_import();
        if let Some(record) = self.deferred_play.filter(|_| !self.play_waiting()) {
            self.deferred_play = None;
            if let Err(error) = self.start_play(record) {
                self.view.recording = false;
                self.view.message = error.to_string();
            }
        }
        let mut faults = Vec::new();
        for (id, runtime) in &mut self.runtimes {
            let broker_failed = runtime
                .broker
                .as_ref()
                .is_some_and(|b| b.stats.failed.load(Ordering::Acquire));
            let worker_exited = runtime.instrument.as_mut().is_some_and(|i| i.exited());
            if (broker_failed || worker_exited)
                && let Some(plugin) = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .find(|t| t.id == *id)
                    .and_then(|t| t.plugin.clone())
            {
                let detail = runtime
                    .broker
                    .as_ref()
                    .and_then(|broker| {
                        broker
                            .stats
                            .error
                            .lock()
                            .unwrap_or_else(|error| error.into_inner())
                            .clone()
                    })
                    .or_else(|| (!runtime.error.is_empty()).then(|| runtime.error.clone()))
                    .unwrap_or_else(|| "worker stopped responding".into());
                faults.push((plugin, detail));
            }
        }
        for (plugin, reason) in faults {
            self.quarantine(plugin, reason);
        }
        self.paths.rescan(
            Instant::now(),
            self.view
                .project
                .tracks
                .iter()
                .filter_map(|track| track.plugin.as_ref())
                .chain(
                    self.view
                        .project
                        .tracks
                        .iter()
                        .flat_map(|track| &track.inserts)
                        .chain(&self.view.project.master_inserts)
                        .map(|insert| &insert.plugin),
                )
                .map(|plugin| plugin.path.as_path()),
        );
        if self.engine.is_some()
            && self.manual_audio.is_none()
            && self.last_devices.elapsed() > RESCAN_INTERVAL
        {
            self.last_devices = Instant::now();
            let active = self.view.audio.clone().unwrap_or_default();
            let devices = Devices::enumerate();
            // MIDI is optional (T39). T53: report each lost open input once and keep audio
            // running; a pass that records stops, keeping what it captured (decision 6).
            if let Ok(devices) = &devices {
                let lost = self.lose_midi_inputs(devices);
                if lost > 0 {
                    self.view.message = if lost == 1 {
                        "A MIDI input is unavailable; reconnect it and apply Audio/MIDI Settings."
                            .into()
                    } else {
                        format!(
                            "{lost} MIDI inputs are unavailable; reconnect them and apply Audio/MIDI Settings."
                        )
                    };
                    if let Some(capture) = &mut self.recording
                        && !capture.stopping
                        && let Some(engine) = &mut self.engine
                    {
                        capture.interruption = Some("MIDI input unavailable".into());
                        let _ = engine.transport.send(TransportCommand::Stop);
                        capture.stopping = true;
                    }
                }
            }
            if let Err(e) = devices.and_then(|d| {
                d.validate(&AudioSettings {
                    midi: Vec::new(),
                    ..active
                })
            }) {
                match self.finish_recording(Some(e.to_string())) {
                    Ok(false) => {
                        self.view.message = format!(
                            "Audio stopped: {e}. Apply Audio/MIDI Settings to restart audio."
                        )
                    }
                    Err(error) => self.view.message = error.to_string(),
                    Ok(true) => {}
                }
                let _ = self.stop();
            }
        }
        if self
            .engine
            .as_ref()
            .is_some_and(|e| e.clock.errors.load(Ordering::Relaxed) != 0)
        {
            match self.finish_recording(Some("audio device error".into())) {
                Ok(false) => self.view.message =
                    "Audio device error. Settings retained; apply Audio/MIDI Settings to restart audio.".into(),
                Err(error) => self.view.message = error.to_string(),
                Ok(true) => {}
            }
            let _ = self.stop();
        }
        if let Err(error) = self.poll_recording() {
            self.view.message = error.to_string();
        }
        if let Some(engine) = &mut self.engine {
            engine.flush_mix();
        }
        self.update_meters();
        self.refresh();
    }
}
impl Drop for Session {
    fn drop(&mut self) {
        self.finish_checkpoint();
        self.unload();
        for job in &mut self.jobs {
            if let Some(thread) = job.thread.take() {
                let _ = thread.join();
            }
        }
    }
}
