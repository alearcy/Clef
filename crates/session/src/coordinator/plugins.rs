use super::*;

impl Session {
    pub(crate) fn blocked(&self, plugin: &Plugin) -> bool {
        self.view
            .quarantine
            .iter()
            .any(|e| quarantine::same(&e.plugin, plugin))
    }
    pub(crate) fn close_editors(&mut self) -> Result<()> {
        let mut open = Vec::new();
        for (&id, runtime) in &mut self.runtimes {
            runtime.pending_editor = false;
            if runtime.editor {
                open.push(id);
            }
        }
        for id in open {
            self.set_track_editor(id, false)?;
        }
        Ok(())
    }
    pub(crate) fn set_track_editor(&mut self, id: u64, open: bool) -> Result<()> {
        self.change_track_editor(id, open, false)
    }
    fn change_track_editor(&mut self, id: u64, open: bool, automatic: bool) -> Result<()> {
        let runtime = self.runtimes.get(&id).ok_or("editor worker unavailable")?;
        if runtime.editor == open {
            // A native close may not have reached the session poll yet. Consume it
            // before an open request so the click is not swallowed by stale state.
            let closed = open
                && self
                    .runtimes
                    .get_mut(&id)
                    .and_then(|runtime| runtime.instrument.as_mut())
                    .is_some_and(Instrument::editor_closed);
            if !closed {
                return Ok(());
            }
            self.finish_track_editor(id)?;
        }
        let runtime = self
            .runtimes
            .get_mut(&id)
            .ok_or("editor worker unavailable")?;
        let instrument = runtime
            .instrument
            .as_mut()
            .ok_or("editor worker unavailable")?;
        if open {
            let baseline = if runtime.broker.is_none() {
                instrument.save().ok()
            } else {
                None
            };
            if automatic {
                if !instrument.open_editor_if_available()? {
                    return Ok(());
                }
            } else {
                instrument.editor(true)?;
            }
            runtime.editor_before = baseline;
            runtime.editor = true;
            runtime.touched = true;
            self.view.dirty = true;
            if runtime.editor_before.is_none() {
                self.mark_other_change();
            }
            return Ok(());
        }
        instrument.editor(false)?;
        self.finish_track_editor(id)
    }
    pub(crate) fn finish_track_editor(&mut self, id: u64) -> Result<()> {
        let runtime = self
            .runtimes
            .get_mut(&id)
            .ok_or("editor worker unavailable")?;
        runtime.editor = false;
        if let Some(before) = runtime.editor_before.take() {
            if runtime.broker.is_some() {
                self.mark_other_change();
                return Ok(());
            }
            let after = match runtime
                .instrument
                .as_mut()
                .ok_or("editor worker unavailable")?
                .save()
            {
                Ok(after) => after,
                Err(error) => {
                    self.mark_other_change();
                    return Err(error);
                }
            };
            runtime.touched = false;
            let track = self
                .view
                .project
                .tracks
                .iter_mut()
                .find(|track| track.id == id)
                .ok_or("editor track unavailable")?;
            let after: Arc<[u8]> = after.into();
            track.state = after.clone();
            let plugin = track.plugin.clone();
            if *before != *after {
                self.record_edit(Edit::Instrument {
                    id,
                    before: InstrumentState {
                        plugin: plugin.clone(),
                        state: before.into(),
                    },
                    after: InstrumentState {
                        plugin,
                        state: after,
                    },
                    editor: true,
                });
            }
        }
        self.view.dirty = self.other_changes
            || self.edits.dirty()
            || self.runtimes.values().any(|runtime| runtime.editor);
        Ok(())
    }
    pub(crate) fn request_load(&mut self, id: u64, replacement: Option<Plugin>) -> Result<()> {
        self.start_load(id, replacement, false)
    }
    pub(crate) fn request_plugin_change(
        &mut self,
        id: u64,
        plugin: Plugin,
        open_editor: bool,
    ) -> Result<()> {
        self.start_load(id, Some(plugin), open_editor)
    }
    fn start_load(
        &mut self,
        id: u64,
        replacement: Option<Plugin>,
        open_editor: bool,
    ) -> Result<()> {
        let track = self.track(id)?;
        if !track.is_instrument() {
            return Err("Only instrument tracks host an instrument.".into());
        }
        if track.instrument_offline {
            return Err("Instrument track is offline. Bring it online first.".into());
        }
        let plugin = replacement
            .clone()
            .or_else(|| track.plugin.clone())
            .ok_or("choose an instrument first")?;
        if self.registry.as_os_str().is_empty() {
            return Err("quarantine registry location unavailable".into());
        }
        // Re-read before every load so another Clef instance cannot silently clear protection.
        for entry in quarantine::read(&self.registry)? {
            if !self.blocked(&entry.plugin) {
                self.view.quarantine.push(entry);
            }
        }
        if self.blocked(&plugin) {
            return Err("Plugin is quarantined. Reactivate explicitly before retrying.".into());
        }
        if self.jobs.len() >= crate::project::MAX_TRACKS {
            return Err("wait for pending instrument loads".into());
        }
        let runtime = self.runtimes.entry(id).or_default();
        if runtime.loading {
            return Err("instrument is already loading".into());
        }
        if replacement.is_none() && runtime.instrument.is_some() {
            return Ok(());
        }
        let state = if replacement.is_some() {
            Arc::default()
        } else {
            self.track(id)?.state.clone()
        };
        let runtime = self.runtimes.entry(id).or_default();
        runtime.loading = true;
        runtime.request += 1;
        let request = runtime.request;
        runtime.error.clear();
        runtime.failed.clear();
        let (send, receive) = mpsc::channel();
        let identity = plugin.clone();
        let rate = self.worker_rate;
        let prepare_live = self.engine.is_some();
        if replacement.is_some()
            && self.live_targets().contains(&id)
            && let Some(engine) = &self.engine
        {
            engine.clock.set_listeners(&self.live_listeners(Some(id)));
        }
        let cancel = Arc::new(AtomicBool::new(false));
        let cancelled = cancel.clone();
        let executable = self.executable.clone();
        let thread = std::thread::spawn(move || {
            let result: Result<Loaded> = (|| {
                if cancelled.load(Ordering::Acquire) {
                    return Err("load cancelled".into());
                }
                let mut instrument = Instrument::load_selected_cancellable(
                    &executable,
                    &identity.path,
                    &identity.id,
                    rate,
                    if state.is_empty() {
                        None
                    } else {
                        Some(&*state)
                    },
                    &cancelled,
                )?;
                let initial = if state.is_empty() {
                    instrument.save()?.into()
                } else {
                    state
                };
                if cancelled.load(Ordering::Acquire) {
                    return Err("load cancelled".into());
                }
                // Activation can be slow: keep it in the per-track load job, away
                // from the session action loop and every healthy audio path.
                if prepare_live {
                    instrument.start(false)?;
                }
                Ok(Loaded {
                    instrument,
                    initial,
                    prepared: prepare_live,
                })
            })();
            let _ = send.send(result.map_err(|e| e.to_string()));
        });
        self.jobs.push(LoadJob {
            id,
            generation: self.generation,
            request,
            plugin,
            replacement: replacement.is_some(),
            open_editor,
            cancel,
            receive,
            thread: Some(thread),
        });
        Ok(())
    }
    pub(crate) fn merge_persisted_quarantine(
        &mut self,
        mut entries: Vec<Entry>,
        cleared: Option<&Plugin>,
    ) {
        let mut pending = false;
        for entry in &self.view.quarantine {
            if cleared.is_some_and(|p| quarantine::same(p, &entry.plugin)) {
                continue;
            }
            if !entries
                .iter()
                .any(|e| quarantine::same(&e.plugin, &entry.plugin))
            {
                entries.push(entry.clone());
                pending = true;
            }
        }
        self.view.quarantine = entries;
        self.registry_error = if pending {
            "Some quarantine records remain only in memory; persistence across restart is not guaranteed.".into()
        } else {
            String::new()
        };
    }
    pub(crate) fn quarantine(&mut self, plugin: Plugin, reason: String) {
        self.quarantine_kind(plugin, reason, false);
    }
    pub(crate) fn quarantine_kind(&mut self, plugin: Plugin, reason: String, effect: bool) {
        let reason: String = reason.chars().take(1024).collect();
        for track in &self.view.project.tracks {
            if track
                .plugin
                .as_ref()
                .is_some_and(|p| quarantine::same(p, &plugin))
            {
                let runtime = self.runtimes.entry(track.id).or_default();
                if let (Some(engine), Some(broker), Some(instrument)) = (
                    &mut self.engine,
                    runtime.broker.take(),
                    runtime.instrument.as_mut(),
                ) {
                    let _ = engine.detach(broker, instrument);
                }
                runtime.lost |= runtime.touched;
                self.other_changes |= runtime.lost;
                runtime.instrument.take();
                runtime.editor = false;
                runtime.editor_before = None;
                runtime.pending_editor = false;
                runtime.error = reason.clone();
                runtime.loading = false;
                runtime.request += 1;
            }
        }
        if !self.blocked(&plugin) {
            self.view.quarantine.push(Entry {
                plugin: plugin.clone(),
                reason: reason.clone(),
                time: std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .unwrap_or_default()
                    .as_secs(),
                effect,
            });
        }
        match quarantine::update_kind(&self.registry, &plugin, Some(&reason), effect) {
            Ok(entries) => self.merge_persisted_quarantine(entries, None),
            Err(e) => {
                self.registry_error =
                    format!("Quarantine retained in memory but could not be persisted: {e}")
            }
        }
        self.view.message = format!(
            "{} quarantined: {reason}. Other plugin identities continue. Unsnapshotted edits may be lost.",
            plugin.name
        );
    }
    pub(crate) fn poll_jobs(&mut self) {
        let mut index = 0;
        while index < self.jobs.len() {
            let result = match self.jobs[index].receive.try_recv() {
                Ok(result) => result,
                Err(mpsc::TryRecvError::Empty) => {
                    index += 1;
                    continue;
                }
                Err(mpsc::TryRecvError::Disconnected) => {
                    Err("instrument load thread exited unexpectedly".into())
                }
            };
            let mut job = self.jobs.remove(index);
            if let Some(thread) = job.thread.take() {
                let _ = thread.join();
            }
            if job.cancel.load(Ordering::Acquire)
                || job.generation != self.generation
                || self.track(job.id).is_err()
                || !self
                    .runtimes
                    .get(&job.id)
                    .is_some_and(|r| r.request == job.request)
            {
                continue;
            }
            self.runtimes.entry(job.id).or_default().loading = false;
            match result {
                Ok(mut loaded) => {
                    // Audio may have been enabled while a stopped-session load ran.
                    // Continue activation on the track job rather than blocking the
                    // action loop or touching another track's processing path.
                    if self.engine.is_some() && !loaded.prepared {
                        let (tx, rx) = mpsc::channel();
                        job.receive = rx;
                        let cancel = job.cancel.clone();
                        job.thread = Some(std::thread::spawn(move || {
                            let result = (|| -> Result<Loaded> {
                                if cancel.load(Ordering::Acquire) {
                                    return Err("load cancelled".into());
                                }
                                loaded.instrument.start(false)?;
                                loaded.prepared = true;
                                if cancel.load(Ordering::Acquire) {
                                    return Err("load cancelled".into());
                                }
                                Ok(loaded)
                            })();
                            let _ = tx.send(result.map_err(|e| e.to_string()));
                        }));
                        self.runtimes.entry(job.id).or_default().loading = true;
                        self.jobs.push(job);
                        continue;
                    }
                    if self.blocked(&job.plugin) {
                        if self.live_targets().contains(&job.id) {
                            self.update_live_target();
                        }
                        continue;
                    }
                    let previous = if job.replacement {
                        let capture = (|| -> Result<_> {
                            if self
                                .runtimes
                                .get(&job.id)
                                .is_some_and(|runtime| runtime.editor)
                            {
                                self.set_track_editor(job.id, false)?;
                            }
                            Ok(InstrumentState {
                                state: self.capture_track_state(job.id)?,
                                plugin: self.track(job.id)?.plugin.clone(),
                            })
                        })();
                        match capture {
                            Ok(state) => Some(state),
                            Err(error) => {
                                self.update_live_target();
                                self.view.message =
                                    format!("Instrument replacement canceled: {error}");
                                continue;
                            }
                        }
                    } else {
                        None
                    };
                    let runtime = self.runtimes.entry(job.id).or_default();
                    if let (Some(engine), Some(broker), Some(instrument)) = (
                        &mut self.engine,
                        runtime.broker.take(),
                        runtime.instrument.as_mut(),
                    ) {
                        let _ = engine.detach(broker, instrument);
                    }
                    runtime.instrument = Some(loaded.instrument);
                    runtime.editor = false;
                    runtime.error.clear();
                    let track = self
                        .view
                        .project
                        .tracks
                        .iter_mut()
                        .find(|t| t.id == job.id)
                        .expect("checked track");
                    if let Some(before) = previous {
                        track.plugin = Some(job.plugin);
                        track.state = loaded.initial;
                        runtime.lost = false;
                        runtime.touched = false;
                        let after = InstrumentState::from(&*track);
                        if before.plugin != after.plugin || before.state != after.state {
                            self.record_edit(Edit::Instrument {
                                id: job.id,
                                before,
                                after,
                                editor: false,
                            });
                        }
                    } else if track.state.is_empty() {
                        track.state = loaded.initial;
                    }
                    if let Err(e) = self.attach(job.id) {
                        self.view.message = e.to_string();
                    }
                    if self.live_targets().contains(&job.id) {
                        self.update_live_target();
                    }
                    let pending = std::mem::take(
                        &mut self
                            .runtimes
                            .get_mut(&job.id)
                            .expect("loaded runtime")
                            .pending_editor,
                    );
                    let result = if pending && self.view.selected == Some(job.id) {
                        self.apply(Action::Editor(job.id, true))
                    } else if job.open_editor {
                        self.change_track_editor(job.id, true, true)
                    } else {
                        Ok(())
                    };
                    if let Err(e) = result {
                        self.view.message = e.to_string();
                    }
                }
                Err(error) => {
                    let fatal = error.contains("worker exited")
                        || error.contains("timed out")
                        || error.contains("invalid worker")
                        || error.contains("thread exited");
                    let runtime = self.runtimes.entry(job.id).or_default();
                    runtime.pending_editor = false;
                    runtime.error = error.clone();
                    runtime.failed = format!("{} · {}", job.plugin.name, job.plugin.format);
                    self.load_failure_sequence += 1;
                    self.view.load_failures.push(LoadFailure {
                        sequence: self.load_failure_sequence,
                        track: job.id,
                        instrument: runtime.failed.clone(),
                        reason: error.clone(),
                    });
                    let excess = self.view.load_failures.len().saturating_sub(LOAD_FAILURES);
                    self.view.load_failures.drain(..excess);
                    if fatal {
                        self.quarantine(job.plugin, error);
                    } else {
                        self.view.message =
                            format!("Instrument unavailable; retained state preserved: {error}");
                    }
                    if self.live_targets().contains(&job.id) {
                        self.update_live_target();
                    }
                }
            }
        }
    }
}
