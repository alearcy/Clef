use super::*;

impl Session {
    pub(crate) fn stop(&mut self) -> Result<()> {
        let capture_result = self.finish_recording(None);
        // T14 R23: audio stopping (device loss included) keeps what the take wrote.
        if let Some(recording) = &self.audio_recording {
            recording
                .take_cancel()
                .store(true, std::sync::atomic::Ordering::Release);
            let _ = self.poll_audio_take();
        }
        self.deferred_play = None;
        // T52: a take still finishing keeps the pass recording until it is committed.
        self.view.recording = self.audio_recording.is_some();
        self.silence.store(true, Ordering::Release);
        self.view.active = false;
        self.view.audio = None;
        self.view.midi_inputs.clear();
        let mut error = None;
        let mut faults = Vec::new();
        self.detach_audio_tracks();
        if let Some(mut engine) = self.engine.take() {
            let tick = engine.transport.view().tick;
            self.view.transport = TransportView {
                tick,
                audible_tick: tick,
                ..Default::default()
            };
            self.view.actual = engine.diagnostics();
            self.view.rate = 0;
            for (id, runtime) in &mut self.runtimes {
                if let (Some(broker), Some(instrument)) =
                    (runtime.broker.take(), runtime.instrument.as_mut())
                    && let Err(e) = engine.detach(broker, instrument)
                {
                    runtime.error = e.to_string();
                    if let Some(plugin) = self
                        .view
                        .project
                        .tracks
                        .iter()
                        .find(|t| t.id == *id)
                        .and_then(|t| t.plugin.clone())
                    {
                        faults.push((plugin, e.to_string()));
                    }
                    error = Some(e);
                }
            }
        }
        self.stop_inserts();
        for (plugin, reason) in faults {
            self.quarantine(plugin, reason);
        }
        if let Some(e) = error {
            Err(e)
        } else {
            capture_result.map(|_| ())
        }
    }
    pub(crate) fn ready(&self, id: u64) -> bool {
        self.runtimes.get(&id).is_some_and(|runtime| {
            !runtime.loading
                && runtime
                    .broker
                    .as_ref()
                    .is_some_and(|broker| !broker.stats.failed.load(Ordering::Acquire))
        })
    }
    pub(crate) fn record_unavailable(&self) -> Option<&'static str> {
        if self.engine.is_none() {
            Some("Audio is off. Choose an output in Audio/MIDI Settings to record.")
        } else if self.view.armed.is_empty() && self.view.audio_armed.is_empty() {
            Some("Arm a track to record.")
        } else if self.view.armed.iter().any(|id| !self.ready(*id)) {
            Some("An armed instrument is unavailable or still loading.")
        } else if self.media_package().is_some() && self.audio_record_unavailable().is_some() {
            Some("An armed audio track cannot record; see its input.")
        } else {
            None
        }
    }
    pub(crate) fn request_play(&mut self, record: bool) -> Result<()> {
        if self.engine.is_none() {
            return Err("Audio is off. Choose an output in Audio/MIDI Settings.".into());
        }
        if record && let Some(reason) = self.audio_record_unavailable() {
            return Err(reason.into());
        }
        if record && let Some(reason) = self.record_unavailable() {
            return Err(reason.into());
        }
        if self.view.transport.phase != TransportPhase::Stopped || self.deferred_play.is_some() {
            return Err("Stop transport before starting a new pass.".into());
        }
        if self.view.transport.tick >= MAX_TICK && !self.view.project.timeline.looping {
            return Err("Locate before the end of the timeline to start playback.".into());
        }
        let ids: Vec<_> = self.view.project.midi.tracks.keys().copied().collect();
        let mut warnings = Vec::new();
        for id in ids {
            let offline = self
                .view
                .project
                .tracks
                .iter()
                .find(|track| track.id == id)
                .is_some_and(|track| track.instrument_offline);
            if offline {
                continue;
            }
            if !self.ready(id)
                && !self
                    .runtimes
                    .get(&id)
                    .is_some_and(|runtime| runtime.loading)
                && let Err(error) = self.request_load(id, None)
            {
                warnings.push(format!("{}: {error}", self.track(id)?.name));
            }
        }
        if !warnings.is_empty() {
            self.view.message =
                format!("Some MIDI tracks are unavailable: {}", warnings.join("; "));
        }
        if self.play_waiting() {
            self.deferred_play = Some(record);
            self.view.recording = record;
            Ok(())
        } else {
            self.start_play(record)
        }
    }
    /// Start the audio engine with the effective configuration (T39): the project override,
    /// else the global preferences, else first-launch defaults, with the agreed fallbacks.
    pub(crate) fn start_audio(&mut self) -> Result<()> {
        if self.engine.is_some() {
            return Ok(());
        }
        // T20: a test instance runs a manual driver at its fixed rate and buffer, without
        // devices, preferences or the project's audio override.
        let (settings, notices) = match self.manual_audio {
            Some((rate, buffer)) => (
                AudioSettings {
                    device: MANUAL_DEVICE.into(),
                    pair: [0, 1],
                    // T53: a test instance's synthetic MIDI inputs.
                    midi: self.manual_midi_inputs.clone(),
                    rate,
                    buffer,
                    input: String::new(),
                },
                Vec::new(),
            ),
            None => {
                let devices = Devices::enumerate()?;
                let resolved = audio::resolve(
                    &devices,
                    self.view.project.audio.as_ref(),
                    self.preferences.audio.as_ref(),
                    &self.preferences.device_name,
                )?;
                (resolved.settings, resolved.notices)
            }
        };
        if settings.rate != self.worker_rate
            && (!self.runtimes.is_empty() || !self.insert_workers.is_empty())
        {
            // Workers run at the engine rate: keep their state and reload them at the new one.
            let captured = self.capture(&[])?;
            if captured != self.view.project {
                self.view.project = captured;
                self.mark_other_change();
            }
            self.runtimes.clear();
            self.insert_workers.clear();
        }
        self.worker_rate = settings.rate;
        let live = self.live_targets();
        let engine = if self.manual_audio.is_some() {
            let timing = Prepared::new(&self.view.project.timeline, settings.rate)?;
            self.silence.store(false, Ordering::Release);
            Engine::start_manual(
                settings.rate,
                settings.buffer,
                self.silence.clone(),
                timing,
                self.view.transport.tick,
                self.manual_input.as_ref(),
            )?
        } else {
            self.start_device_engine(&settings)?
        };
        if let (Some(budget), Some(driver)) = (self.manual_budget, engine.manual_driver()) {
            driver
                .lock()
                .unwrap_or_else(|error| error.into_inner())
                .set_worker_budget(budget);
        }
        if let Some(error) = &engine.input_error {
            self.view.message = format!("Audio input unavailable: {error}");
        }
        self.engine = Some(engine);
        self.view.audio = Some(settings);
        self.after_engine_start(&live, notices)
    }

    /// Start the engine on the configured output device and input (T14, T39).
    fn start_device_engine(&mut self, settings: &AudioSettings) -> Result<Engine> {
        let device = clef_audio_io::output_by_id(&settings.device)?;
        let timing = Prepared::new(&self.view.project.timeline, settings.rate)?;
        self.silence.store(false, Ordering::Release);
        // T14: record from the chosen input device, else from the output device when it has
        // inputs at this rate ("Same as output").
        let input = if settings.input.is_empty() {
            clef_audio_io::output_by_id(&settings.device)
                .ok()
                .filter(|device| {
                    clef_audio_io::input_channels(device, settings.rate).is_ok_and(|n| n.is_some())
                })
                .map(|device| (device, false))
        } else {
            match clef_audio_io::input_by_id(&settings.input) {
                Ok(device) => Some((device, settings.input != settings.device)),
                Err(error) => {
                    self.view.message = format!("Audio input unavailable: {error}");
                    None
                }
            }
        };
        Engine::start(
            Configuration {
                device,
                input,
                pair: settings.pair,
                midi_index: None,
                midi_id: None,
                rate: settings.rate,
                buffer: settings.buffer,
            },
            &settings.midi,
            self.silence.clone(),
            timing,
            self.view.transport.tick,
        )
    }

    /// Publish the running engine's state and attach the project's tracks to it.
    fn after_engine_start(&mut self, live: &[u64], notices: Vec<String>) -> Result<()> {
        self.volatile = Volatile::default();
        self.view.actual.clear();
        self.view.rate = self.engine.as_ref().map_or(0, |engine| engine.rate());
        self.publish_midi_inputs();
        self.sync_instrument_bypasses(&self.view.project);
        if let Err(error) = self.reconcile_inserts(&self.view.project.clone(), true) {
            let _ = self.stop();
            return Err(error);
        }
        self.publish_mix();
        self.update_arrangement()?;
        self.sync_audio_tracks()?;
        self.view.active = true;
        let ids: Vec<_> = self.runtimes.keys().copied().collect();
        let mut failures = Vec::new();
        for track in ids {
            if let Err(e) = self.attach(track) {
                failures.push(e.to_string());
            }
        }
        self.update_live_target();
        for &id in live {
            if self.track(id)?.plugin.is_some()
                && !self.track(id)?.instrument_offline
                && !self
                    .runtimes
                    .get(&id)
                    .is_some_and(|r| r.instrument.is_some() || r.loading)
            {
                self.request_load(id, None)?;
            }
        }
        failures.extend(self.preload_instruments());
        let mut message = notices;
        if !failures.is_empty() {
            message.push(format!("Some paths unavailable: {}", failures.join("; ")));
        }
        // T41: a running engine is the normal state and needs no status message.
        self.view.message = message.join(" ");
        Ok(())
    }
    /// T38 R1: request a background load for every instrument track that can play, so the
    /// first Play does not attach brokers and realign latency while the transport starts.
    /// Returns one message per track whose request was refused.
    pub(crate) fn preload_instruments(&mut self) -> Vec<String> {
        let eligible: Vec<_> = self
            .view
            .project
            .tracks
            .iter()
            .filter(|track| {
                track.kind == TrackKind::Instrument
                    && !track.instrument_offline
                    && track
                        .plugin
                        .as_ref()
                        .is_some_and(|plugin| !self.blocked(plugin) && plugin.path.exists())
                    && !self
                        .runtimes
                        .get(&track.id)
                        .is_some_and(|r| r.instrument.is_some() || r.loading)
            })
            .map(|track| (track.id, track.name.clone()))
            .collect();
        eligible
            .into_iter()
            .filter_map(|(id, name)| {
                self.request_load(id, None)
                    .err()
                    .map(|error| format!("{name}: {error}"))
            })
            .collect()
    }
    /// T38 R2: deferred Play waits while any online track is loading and until the engine
    /// has delivered the current latency alignment to every attached track.
    pub(crate) fn play_waiting(&self) -> bool {
        let loading = self.view.project.tracks.iter().any(|track| {
            !track.instrument_offline
                && self
                    .runtimes
                    .get(&track.id)
                    .is_some_and(|runtime| runtime.loading)
        });
        loading || self.engine.as_ref().is_some_and(|engine| !engine.aligned())
    }
    pub(crate) fn start_play(&mut self, record: bool) -> Result<()> {
        if !record {
            return self
                .engine
                .as_mut()
                .ok_or("audio unavailable")?
                .transport
                .send(TransportCommand::Play);
        }
        if let Some(reason) = self.record_unavailable() {
            return Err(reason.into());
        }
        // T14: audio arms record without a MIDI capture; both start one transport take.
        if self.view.armed.is_empty() {
            self.engine
                .as_mut()
                .ok_or("audio unavailable")?
                .begin_transport_record()?;
            self.view.recording = true;
            if let Err(error) = self.start_audio_take() {
                let engine = self.engine.as_mut().ok_or("audio unavailable")?;
                let _ = engine.transport.send(TransportCommand::Stop);
                self.view.recording = false;
                return Err(error);
            }
            return Ok(());
        }
        // T53: one capture records every armed instrument track, each in its effective mode.
        let mut targets = Vec::new();
        let mut listeners = Vec::new();
        for &id in &self.view.armed {
            let mode = self
                .track(id)?
                .record_mode
                .effective(self.view.project.record_mode);
            targets.push((id, mode));
            listeners.push(Listener {
                id,
                route: self.live_route(id),
            });
        }
        let engine = self.engine.as_mut().ok_or("audio unavailable")?;
        let map = SampleMap::new(&self.view.project.timeline, engine.rate)?;
        for &(id, mode) in &targets {
            engine.mute_recording(id, mode != Mode::Merge);
        }
        let baselines = match engine.begin_capture(&listeners) {
            Ok(baselines) => baselines,
            Err(error) => {
                for &(id, _) in &targets {
                    engine.mute_recording(id, false);
                }
                return Err(error);
            }
        };
        self.view.recording = true;
        if let Err(error) = self.start_audio_take() {
            self.view.message = error.to_string();
        }
        let targets: Vec<_> = targets
            .into_iter()
            .zip(baselines)
            .map(|((id, mode), baseline)| CaptureTarget {
                id,
                mode,
                baseline,
                preview_key: None,
                preview: None,
            })
            .collect();
        let capacity =
            recording::MAX_CAPTURE_MESSAGES * targets.len().clamp(1, recording::MAX_CAPTURE_TRACKS);
        self.recording = Some(Capture {
            targets,
            map,
            input: Vec::with_capacity(capacity),
            window: None,
            interruption: None,
            stopping: false,
        });
        Ok(())
    }
    pub(crate) fn transport(&mut self, action: TransportAction) -> Result<()> {
        use TransportAction::*;
        self.refresh_transport();
        if self.view.transport.pending && !matches!(action, Stop) {
            return Err("transport is waiting for the audio device".into());
        }
        if self.view.recording && !matches!(action, Stop | ToggleClick) {
            return Err("Stop recording before changing the transport.".into());
        }
        match action {
            Play => self.request_play(false)?,
            Record => self.request_play(true)?,
            Arm(id) => {
                // T53: instrument tracks arm independently, any number at once.
                let arming = !self.view.armed.contains(&id);
                if arming {
                    self.track(id)?
                        .plugin
                        .as_ref()
                        .ok_or("choose an instrument first")?;
                    if !self
                        .runtimes
                        .get(&id)
                        .is_some_and(|runtime| runtime.loading || runtime.instrument.is_some())
                    {
                        self.request_load(id, None)?;
                    }
                }
                if arming {
                    self.view.armed.insert(id);
                } else {
                    self.view.armed.remove(&id);
                }
                self.update_live_target();
            }
            SetRecordMode(mode) => {
                if self.view.project.record_mode != mode {
                    if self.view.recording
                        || self.view.transport.pending
                        || self.runtimes.values().any(|runtime| runtime.loading)
                    {
                        return Err("Wait for the transport and instrument loads before changing the record mode.".into());
                    }
                    let before = self.view.project.record_mode;
                    self.view.project.record_mode = mode;
                    self.record_edit(Edit::RecordMode {
                        before,
                        after: mode,
                    });
                    self.view.message = format!("Record mode: {}", mode.label());
                }
            }
            SetAudioRecordMode(mode) => {
                if self.view.project.audio_record_mode != mode {
                    if self.view.recording || self.view.transport.pending {
                        return Err(
                            "Wait for the transport before changing the record mode.".into()
                        );
                    }
                    let before = self.view.project.audio_record_mode;
                    self.view.project.audio_record_mode = mode;
                    self.record_edit(Edit::AudioRecordMode {
                        before,
                        after: mode,
                    });
                    self.view.message = format!("Audio record mode: {}", mode.label());
                }
            }
            SetTrackRecordMode(id, mode) => {
                let position = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .position(|track| track.id == id)
                    .ok_or("track no longer exists")?;
                let before = self.view.project.tracks[position].record_mode;
                if before != mode {
                    if self.view.recording
                        || self.view.transport.pending
                        || self.runtimes.values().any(|runtime| runtime.loading)
                    {
                        return Err("Wait for the transport and instrument loads before changing the record mode.".into());
                    }
                    self.view.project.tracks[position].record_mode = mode;
                    self.record_edit(Edit::TrackMode {
                        id,
                        before,
                        after: mode,
                    });
                    self.view.message = format!("Track record mode: {}", mode.label());
                }
            }
            Stop => {
                if self.deferred_play.take().is_some() {
                    self.view.recording = false;
                } else if let Some(engine) = &mut self.engine {
                    engine.transport.send(TransportCommand::Stop)?;
                    if let Some(capture) = &mut self.recording {
                        capture.stopping = true;
                    }
                }
            }
            Locate(tick) if tick <= MAX_TICK => {
                if let Some(engine) = &mut self.engine {
                    engine.transport.send(TransportCommand::Locate(tick))?;
                } else {
                    self.view.transport.tick = tick;
                    self.view.transport.audible_tick = tick;
                }
            }
            Locate(_) => return Err("position exceeds timeline limit".into()),
            edit => {
                if self.view.transport.phase != TransportPhase::Stopped
                    && matches!(edit, SetTempo(_) | RemoveTempo(_) | SetLoopRange(_))
                {
                    return Err("stop playback before editing the tempo map or loop range".into());
                }
                let mut timeline = self.view.project.timeline.clone();
                match edit {
                    SetTempo(tempo) => {
                        match timeline.changes.binary_search_by_key(&tempo.bar, |t| t.bar) {
                            Ok(index) => timeline.changes[index] = tempo,
                            Err(index) => timeline.changes.insert(index, tempo),
                        }
                    }
                    RemoveTempo(bar) => timeline.changes.retain(|t| t.bar != bar),
                    SetLoopRange(range) => timeline.loop_range = range,
                    ToggleLoop => timeline.looping = !timeline.looping,
                    ToggleClick => timeline.click = !timeline.click,
                    // T14: the toggle switches between no count-in and one bar.
                    ToggleCountIn => timeline.count_in = u8::from(timeline.count_in == 0),
                    SetCountIn(bars) => timeline.count_in = bars,
                    TogglePunch => timeline.punch = !timeline.punch,
                    SetPunchRange(range) => timeline.punch_range = range,
                    SetStopMode(mode) => timeline.stop_mode = mode,
                    _ => unreachable!(),
                }
                if timeline != self.view.project.timeline {
                    timeline.validate()?;
                    if let Some(engine) = &mut self.engine {
                        engine
                            .transport
                            .settings(Prepared::new(&timeline, engine.rate)?)?;
                        if matches!(edit, SetTempo(_) | RemoveTempo(_)) {
                            engine.set_arrangement(&self.view.project.midi, &timeline)?;
                        }
                    }
                    let previous = std::mem::replace(&mut self.view.project.timeline, timeline);
                    match edit {
                        SetTempo(_) | RemoveTempo(_) => {
                            self.record_edit(Edit::Tempo {
                                before: previous.changes,
                                after: self.view.project.timeline.changes.clone(),
                            });
                        }
                        SetLoopRange(_) => {
                            self.record_edit(Edit::Loop {
                                before: previous.loop_range,
                                after: self.view.project.timeline.loop_range,
                            });
                        }
                        _ => self.mark_other_change(),
                    }
                }
            }
        }
        Ok(())
    }
    pub(crate) fn refresh_transport(&mut self) {
        if let Some(engine) = &self.engine {
            self.view.transport = engine.transport.view();
            if self.deferred_play.is_some() {
                self.view.transport.pending = true;
                self.view.transport.play_pending = true;
            }
        }
    }
}
