use super::*;

impl Session {
    pub(crate) fn live_target(&self) -> Option<u64> {
        self.view.armed.or(self.view.selected)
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
            engine.clock.select(id);
        }
        self.view.project = candidate;
        self.view.selected = Some(id);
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
            engine.clock.select(self.live_target().unwrap_or(0));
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
    /// Assemble the capture into the arrangement and hold its step for the record pass (T52).
    /// Returns the outcome message.
    fn finish_capture(&mut self, mut capture: Capture, failure: Option<String>) -> Result<String> {
        self.view.recording_region = None;
        self.view.recording_notes = None;
        let engine = self
            .engine
            .as_mut()
            .ok_or("audio unavailable while finalizing MIDI")?;
        engine.end_capture();
        let overflow = engine.drain_capture(&mut capture.input);
        engine.release_live(capture.target);
        engine.mute_recording(capture.target, false);
        let end = engine.recording_end();
        let window = capture.window.or_else(|| engine.recording_window());
        let mut reason = failure
            .or(capture.interruption)
            .or_else(|| overflow.then(|| "MIDI capture queue or recording limit exceeded".into()));
        let mut recovered = false;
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
            let take =
                recording::assemble(&capture.map, window, end, capture.baseline, &capture.input)?;
            if take.truncated && reason.is_none() {
                reason = Some("MIDI recording exceeded the take or event limit".into());
            }
            let mut candidate = (*self.view.project.midi).clone();
            recovered = candidate.record(
                capture.target,
                capture.mode,
                take.range,
                take.passes,
                reason.is_some(),
            )?;
            if recovered {
                engine.set_arrangement(&candidate, &self.view.project.timeline)?;
                let edit = ClipChange::new(
                    capture.target,
                    self.view.project.midi.clips(capture.target),
                    candidate.clips(capture.target),
                );
                self.view.project.midi = Arc::new(candidate);
                self.record_pass.midi = edit;
                self.checkpoint_take = true;
            }
        }
        Ok(match (reason, recovered) {
            (Some(reason), true) => {
                format!("Recording interrupted: {reason}. Captured MIDI retained as new takes.")
            }
            (Some(reason), false) => format!("Recording interrupted: {reason}. No MIDI recovered."),
            (None, true) => "MIDI recording saved in the arrangement.".into(),
            (None, false) => "No MIDI recorded.".into(),
        })
    }
    pub(crate) fn poll_recording(&mut self) -> Result<()> {
        self.poll_audio_take()?;
        let Some(target) = self.recording.as_ref().map(|capture| capture.target) else {
            return Ok(());
        };
        let failed = !self.ready(target);
        let capture = self.recording.as_mut().unwrap();
        let engine = self
            .engine
            .as_mut()
            .ok_or("audio unavailable while recording")?;
        let before = capture.input.len();
        let overflow = engine.drain_capture(&mut capture.input);
        if capture.input[before.saturating_sub(1)..]
            .windows(2)
            .any(|pair| pair[0].at > pair[1].at)
        {
            capture.input.sort_by_key(|event| event.at);
            capture.preview_key = None;
            capture.preview = None;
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
        self.view.recording_region = capture.window.and_then(|window| {
            if state.phase != TransportPhase::Playing {
                return None;
            }
            let now = engine.recording_end();
            let (pass, frame) = window.position(now)?;
            let due = capture.input.partition_point(|event| event.at <= now);
            if capture.preview_key != Some((pass, due)) {
                capture.preview_key = Some((pass, due));
                let preview = match &mut capture.preview {
                    Some(preview) if preview.projection() == window => preview,
                    slot => slot.insert(recording::LivePreview::new(window, capture.baseline)),
                };
                self.view.recording_notes = Some(Arc::new(preview.update(
                    &capture.map,
                    pass,
                    &capture.input[..due],
                )));
            }
            let start = if timeline.looping {
                timeline.loop_range[0]
            } else {
                capture.map.tick_at(window.origin)
            };
            Some([start, capture.map.tick_at(frame).max(start)])
        });
        if state.phase == TransportPhase::Stopped && !engine.transport.view().pending {
            self.finish_recording(None)?;
        }
        Ok(())
    }
}
