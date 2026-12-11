use super::*;

impl Session {
    /// T53: the tracks live MIDI reaches: every armed instrument track, else the selected one.
    pub(crate) fn live_targets(&self) -> Vec<u64> {
        if self.view.armed.is_empty() {
            self.view.selected.into_iter().collect()
        } else {
            self.view.armed.iter().copied().collect()
        }
    }
    /// T53: the engine route of track `id`: its input's index among the open MIDI inputs and
    /// its zero-based channel. A device that is not open matches nothing.
    pub(crate) fn live_route(&self, id: u64) -> LiveRoute {
        let route = self
            .track(id)
            .map(|track| track.midi_input.clone())
            .unwrap_or_default();
        let input = match &route.device {
            None => InputFilter::All,
            Some(device) => self
                .midi_input_index(device)
                .map_or(InputFilter::Unavailable, InputFilter::Input),
        };
        LiveRoute {
            input,
            channel: route.channel.map(|channel| channel.saturating_sub(1)),
        }
    }
    /// T53: the index of an enabled, open MIDI input device.
    pub(crate) fn midi_input_index(&self, device: &str) -> Option<u8> {
        let engine = self.engine.as_ref()?;
        let index = match engine.midi_inputs() {
            Some(inputs) => inputs.iter().position(|(id, open)| id == device && *open),
            // A manual driver's synthetic inputs are the enabled list, all open.
            None => self
                .view
                .audio
                .as_ref()?
                .midi
                .iter()
                .position(|id| id == device),
        }?;
        u8::try_from(index).ok()
    }
    /// T53: the enabled MIDI inputs and whether each is open, for the view. A manual driver's
    /// synthetic inputs are all open.
    pub(crate) fn publish_midi_inputs(&mut self) {
        self.view.midi_inputs = match self.engine.as_ref().map(|engine| engine.midi_inputs()) {
            Some(Some(inputs)) => inputs.to_vec(),
            Some(None) => self
                .view
                .audio
                .as_ref()
                .map(|audio| audio.midi.iter().map(|id| (id.clone(), true)).collect())
                .unwrap_or_default(),
            None => Vec::new(),
        };
    }
    /// T53: mark the open MIDI inputs that `devices` no longer lists as lost and reroute live
    /// MIDI. Returns how many were lost now.
    pub(crate) fn lose_midi_inputs(&mut self, devices: &Devices) -> usize {
        let Some(engine) = &mut self.engine else {
            return 0;
        };
        let missing: Vec<String> = engine
            .midi_inputs()
            .unwrap_or_default()
            .iter()
            .filter(|(id, open)| *open && !devices.midi.iter().any(|(present, _)| present == id))
            .map(|(id, _)| id.clone())
            .collect();
        let lost = missing
            .iter()
            .filter(|id| engine.lose_midi_input(id))
            .count();
        if lost > 0 {
            self.publish_midi_inputs();
            self.update_live_target();
        }
        lost
    }
    /// T53: the listeners to publish, leaving out `except`.
    pub(crate) fn live_listeners(&self, except: Option<u64>) -> Vec<Listener> {
        self.live_targets()
            .into_iter()
            .filter(|id| Some(*id) != except)
            .map(|id| Listener {
                id,
                route: self.live_route(id),
            })
            .collect()
    }
    pub(crate) fn edit_clips(
        &mut self,
        expected: &Arc<Arrangement>,
        edit: &ClipEdit,
    ) -> Result<()> {
        self.refresh_transport();
        if !self.history_available() {
            return Err(
                "Stop transport and wait for instrument loads before editing clips.".into(),
            );
        }
        let previous = &self.view.project.midi;
        if !Arc::ptr_eq(previous, expected) {
            return Err("The arrangement changed before the edit was applied.".into());
        }
        let track_ids = || self.view.project.tracks.iter().map(|track| track.id);
        let mut candidate = (**previous).clone();
        let selection = match candidate.edit(edit, track_ids())? {
            ClipEditResult::Applied(selection) => selection,
            ClipEditResult::Unchanged => return Ok(()),
            ClipEditResult::NeedsSplitConfirmation => {
                return Err("Confirm splitting the crossed MIDI notes.".into());
            }
        };
        let tracks = track_ids()
            .filter_map(|id| ClipChange::new(id, previous.clips(id), candidate.clips(id)))
            .collect();
        if let Some(engine) = &self.engine {
            engine.set_arrangement(&candidate, &self.view.project.timeline)?;
        }
        self.view.project.midi = Arc::new(candidate);
        self.view.clip_edit_selection = Some(selection);
        self.view.message = edit.label().into();
        self.record_edit(Edit::Clips {
            label: edit.label(),
            tracks,
        });
        Ok(())
    }
    pub(crate) fn comp_edit(
        &mut self,
        expected: &Arc<Arrangement>,
        track_id: u64,
        lane: usize,
        edit: CompEdit,
    ) -> Result<()> {
        self.refresh_transport();
        let can_comp = self.view.project_open
            && !self.view.recording
            && !self.view.transport.pending
            && matches!(
                self.view.transport.phase,
                TransportPhase::Stopped | TransportPhase::Playing
            )
            && self.runtimes.values().all(|runtime| !runtime.loading);
        if !can_comp {
            return Err("Wait for the transport and instrument loads before comping.".into());
        }
        let previous = &self.view.project.midi;
        if !Arc::ptr_eq(previous, expected) {
            return Err("The arrangement changed before the comp edit was applied.".into());
        }
        let track_ids = || self.view.project.tracks.iter().map(|track| track.id);
        let mut candidate = (**previous).clone();
        let selection = match candidate.comp(track_id, lane, edit, track_ids())? {
            ClipEditResult::Applied(selection) => selection,
            ClipEditResult::Unchanged => return Ok(()),
            ClipEditResult::NeedsSplitConfirmation => {
                return Err("Confirm splitting the crossed MIDI notes.".into());
            }
        };
        let tracks = track_ids()
            .filter_map(|id| ClipChange::new(id, previous.clips(id), candidate.clips(id)))
            .collect();
        if let Some(engine) = &self.engine {
            engine.set_arrangement(&candidate, &self.view.project.timeline)?;
        }
        self.view.project.midi = Arc::new(candidate);
        self.view.clip_edit_selection = Some(selection);
        self.view.message = edit.label().into();
        self.record_edit(Edit::Clips {
            label: edit.label(),
            tracks,
        });
        if matches!(edit, CompEdit::DeleteTake | CompEdit::Flatten)
            && let Some(track) = self
                .view
                .project
                .tracks
                .iter_mut()
                .find(|track| track.id == track_id)
        {
            if edit == CompEdit::DeleteTake {
                track.take_lanes.remove(lane);
            }
            if self
                .view
                .project
                .midi
                .clips(track.id)
                .iter()
                .map(|clip| clip.takes.len())
                .max()
                .unwrap_or(0)
                < 2
            {
                track.take_lanes = TakeLanes::default();
            }
            self.mark_other_change();
        }
        Ok(())
    }
    pub(crate) fn take_to_new_track(
        &mut self,
        expected: &Arc<Arrangement>,
        track: u64,
        lane: usize,
    ) -> Result<()> {
        self.refresh_transport();
        if !self.history_available() {
            return Err(
                "Stop transport and wait for instrument loads before copying a take.".into(),
            );
        }
        if !Arc::ptr_eq(&self.view.project.midi, expected) {
            return Err("The arrangement changed before the take was copied.".into());
        }
        let owner = self
            .view
            .project
            .tracks
            .iter()
            .position(|item| item.id == track)
            .ok_or("track no longer exists")?;
        let name = self.view.project.tracks[owner].take_lanes.name(lane);
        if self.view.project.tracks.len() >= crate::project::MAX_TRACKS {
            return Err("project track safety limit reached".into());
        }
        let mut candidate = self.view.project.clone();
        let id = candidate.next_id;
        let next = id.checked_add(1).ok_or("track ID exhausted")?;
        let clips = std::sync::Arc::make_mut(&mut candidate.midi).copy_take_clips(track, lane)?;
        let new_track = Track {
            midi_input: Default::default(),
            colour: Some(clef_model::project::next_track_colour(
                candidate.tracks.len(),
            )),
            id,
            name,
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: TrackMode::Global,
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: TakeLanes::default(),
            kind: clef_model::project::TrackKind::Instrument,
            output: None,
            sends: Vec::new(),
            state: Arc::default(),
        };
        candidate.tracks.insert(owner + 1, new_track.clone());
        candidate.next_id = next;
        std::sync::Arc::make_mut(&mut candidate.midi)
            .tracks
            .insert(id, clips.clone());
        candidate.validate()?;
        if let Some(engine) = &self.engine {
            engine.set_arrangement(&candidate.midi, &candidate.timeline)?;
        }
        self.view.project = candidate;
        self.view.selected = Some(id);
        self.update_live_target();
        self.record_edit(Edit::TakeToNewTrack {
            slot: Box::new(TrackSlot {
                track: new_track,
                index: owner + 1,
                clips,
                audio: Vec::new(),
            }),
        });
        self.view.message = "Take copied to a new track.".into();
        Ok(())
    }
    pub(crate) fn update_live_target(&self) {
        if let Some(engine) = &self.engine {
            engine.clock.set_listeners(&self.live_listeners(None));
        }
    }
    pub(crate) fn update_arrangement(&self) -> Result<()> {
        if let Some(engine) = &self.engine {
            engine.set_arrangement(&self.view.project.midi, &self.view.project.timeline)?;
        }
        Ok(())
    }
    pub(crate) fn finish_recording(&mut self, failure: Option<String>) -> Result<bool> {
        let Some(capture) = self.recording.take() else {
            return Ok(false);
        };
        // T52: a running audio take keeps the pass recording until it is committed.
        self.view.recording = self.audio_recording.is_some();
        let finished = self.finish_capture(capture, failure);
        // The pass's one step, unless its audio take is still finishing; it is committed even
        // when assembling the MIDI failed, so a held audio step is never left behind.
        let retained = self.commit_record_pass();
        self.view.message = finished?;
        if retained == Some(false) {
            self.view
                .message
                .push_str(" Edit exceeded 64 MiB; history cleared.");
        }
        Ok(true)
    }
    /// Assemble the capture into the arrangement and hold its steps for the record pass (T52):
    /// one per armed track that kept material (T53). Returns the outcome message.
    fn finish_capture(&mut self, mut capture: Capture, failure: Option<String>) -> Result<String> {
        self.view.recording_region = None;
        self.view.recording_notes.clear();
        let engine = self
            .engine
            .as_mut()
            .ok_or("audio unavailable while finalizing MIDI")?;
        engine.end_capture();
        let limit = capture.limit();
        let overflow = engine.drain_capture(&mut capture.input, limit);
        for target in &capture.targets {
            engine.release_live(target.id);
            engine.mute_recording(target.id, false);
        }
        let end = engine.recording_end();
        let window = capture.window.or_else(|| engine.recording_window());
        let mut reason = failure
            .or(capture.interruption.take())
            .or_else(|| overflow.then(|| "MIDI capture queue or recording limit exceeded".into()));
        let mut recovered = 0;
        if let Some(window) = window {
            capture.input.sort_by_key(|event| event.at);
            let end = if overflow {
                capture
                    .input
                    .last()
                    .map_or(end, |event| end.min(event.at.saturating_add(1)))
            } else {
                end
            };
            let mut candidate = (*self.view.project.midi).clone();
            let mut takes = Vec::new();
            for target in &capture.targets {
                let input = capture.track_input(target.id);
                let take = recording::assemble(&capture.map, window, end, target.baseline, &input)?;
                if take.truncated && reason.is_none() {
                    reason = Some("MIDI recording exceeded the take or event limit".into());
                }
                takes.push(take);
            }
            for (target, take) in capture.targets.iter().zip(takes) {
                if candidate.record(
                    target.id,
                    target.mode,
                    take.range,
                    take.passes,
                    reason.is_some(),
                )? {
                    recovered += 1;
                }
            }
            if recovered > 0 {
                engine.set_arrangement(&candidate, &self.view.project.timeline)?;
                let previous = self.view.project.midi.clone();
                self.view.project.midi = Arc::new(candidate);
                self.record_pass.midi = capture
                    .targets
                    .iter()
                    .filter_map(|target| {
                        ClipChange::new(
                            target.id,
                            previous.clips(target.id),
                            self.view.project.midi.clips(target.id),
                        )
                    })
                    .collect();
                self.checkpoint_take = true;
            }
        }
        let tracks = if capture.targets.len() > 1 && recovered > 0 {
            format!(" on {recovered} tracks")
        } else {
            String::new()
        };
        Ok(match (reason, recovered > 0) {
            (Some(reason), true) => {
                format!(
                    "Recording interrupted: {reason}. Captured MIDI retained as new takes{tracks}."
                )
            }
            (Some(reason), false) => format!("Recording interrupted: {reason}. No MIDI recovered."),
            (None, true) => format!("MIDI recording saved in the arrangement{tracks}."),
            (None, false) => "No MIDI recorded.".into(),
        })
    }
    pub(crate) fn poll_recording(&mut self) -> Result<()> {
        self.poll_audio_take()?;
        let Some(targets) = self.recording.as_ref().map(|capture| {
            capture
                .targets
                .iter()
                .map(|target| target.id)
                .collect::<Vec<_>>()
        }) else {
            return Ok(());
        };
        // T53: a failed instrument on any armed track stops the whole pass.
        let failed = targets.iter().any(|id| !self.ready(*id));
        let capture = self.recording.as_mut().unwrap();
        let engine = self
            .engine
            .as_mut()
            .ok_or("audio unavailable while recording")?;
        let before = capture.input.len();
        let limit = capture.limit();
        let overflow = engine.drain_capture(&mut capture.input, limit);
        if capture.input[before.saturating_sub(1)..]
            .windows(2)
            .any(|pair| pair[0].at > pair[1].at)
        {
            capture.input.sort_by_key(|event| event.at);
            for target in &mut capture.targets {
                target.preview_key = None;
                target.preview = None;
            }
        }
        let timeline = &self.view.project.timeline;
        if capture.window.is_none() {
            capture.window = engine.recording_window();
        }
        let state = engine.transport.view();
        if !capture.stopping && (overflow || failed) {
            let reason = if failed {
                "armed instrument failed"
            } else {
                "MIDI capture queue or recording limit exceeded"
            };
            capture.interruption = Some(reason.into());
            engine.transport.send(TransportCommand::Stop)?;
            capture.stopping = true;
        }
        let playing = state.phase == TransportPhase::Playing;
        let window = capture.window.filter(|_| playing);
        let now = engine.recording_end();
        self.view.recording_region = window.and_then(|window| {
            let (_, frame) = window.position(now)?;
            let start = if timeline.looping {
                timeline.loop_range[0]
            } else {
                capture.map.tick_at(window.origin)
            };
            Some([start, capture.map.tick_at(frame).max(start)])
        });
        if let Some(window) = window
            && let Some((pass, _)) = window.position(now)
        {
            for target in &mut capture.targets {
                let input: Vec<Captured> = capture
                    .input
                    .iter()
                    .filter(|event| event.track == target.id && event.at <= now)
                    .copied()
                    .collect();
                if target.preview_key == Some((pass, input.len())) {
                    continue;
                }
                target.preview_key = Some((pass, input.len()));
                let preview = match &mut target.preview {
                    Some(preview) if preview.projection() == window => preview,
                    slot => slot.insert(recording::LivePreview::new(window, target.baseline)),
                };
                self.view.recording_notes.insert(
                    target.id,
                    Arc::new(preview.update(&capture.map, pass, &input)),
                );
            }
        }
        if state.phase == TransportPhase::Stopped && !engine.transport.view().pending {
            self.finish_recording(None)?;
        }
        Ok(())
    }
}
