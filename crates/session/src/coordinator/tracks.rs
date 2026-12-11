use super::*;

impl Session {
    pub(crate) fn track(&self, id: u64) -> Result<&Track> {
        self.view
            .project
            .tracks
            .iter()
            .find(|t| t.id == id)
            .ok_or_else(|| "track no longer exists".into())
    }
    /// Adds one instrument track, selected, named `name` or "Instrument n".
    pub(crate) fn add_instrument(&mut self, name: Option<String>) -> Result<u64> {
        self.add_source(TrackKind::Instrument, name)
    }
    /// Adds one instrument or audio track (T14), selected, named `name` or "<Kind> n".
    pub(crate) fn add_source(&mut self, kind: TrackKind, name: Option<String>) -> Result<u64> {
        if kind.is_bus() {
            return Err("A bus is not a source track.".into());
        }
        if self.view.project.tracks.len() >= crate::project::MAX_TRACKS {
            return Err("project track safety limit reached".into());
        }
        let id = self.view.project.next_id;
        let next = id.checked_add(1).ok_or("track ID exhausted")?;
        self.select(None)?;
        let name = name.unwrap_or_else(|| {
            format!(
                "{} {}",
                kind.label(),
                self.view
                    .project
                    .tracks
                    .iter()
                    .filter(|track| track.kind.label() == kind.label())
                    .count()
                    + 1
            )
        });
        let track = Track {
            midi_input: Default::default(),
            colour: Some(clef_model::project::next_track_colour(
                self.view.project.tracks.len(),
            )),
            id,
            name,
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: clef_model::project::TrackMode::Global,
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: clef_model::project::TakeLanes::default(),
            kind,
            output: None,
            sends: Vec::new(),
            state: Arc::default(),
        };
        let index = self.view.project.tracks.len();
        self.view.project.tracks.push(track.clone());
        self.view.project.next_id = next;
        self.view.selected = Some(id);
        self.record_edit(Edit::Tracks {
            slots: vec![TrackSlot {
                track,
                index,
                clips: Vec::new(),
                audio: Vec::new(),
            }],
            added: true,
        });
        self.update_live_target();
        Ok(id)
    }
    /// T41 New Tracks: checks the whole request against the track limit first, so a refused
    /// request adds nothing; then adds each track (one undo step per track) and loads `plugin`
    /// on each new instrument track.
    pub(crate) fn add_tracks(
        &mut self,
        kind: TrackKind,
        count: usize,
        name: &str,
        plugin: Option<Plugin>,
    ) -> Result<()> {
        if count == 0 {
            return Err("Choose at least one track.".into());
        }
        if self.view.project.tracks.len() + count > crate::project::MAX_TRACKS {
            return Err(format!(
                "Only {} more tracks fit in this project.",
                crate::project::MAX_TRACKS.saturating_sub(self.view.project.tracks.len())
            )
            .into());
        }
        let name = name.trim();
        for number in 1..=count {
            let label = match (name.is_empty(), count) {
                (true, _) => None,
                (false, 1) => Some(name.to_owned()),
                (false, _) => Some(format!("{name} {number}")),
            };
            if kind.is_bus() {
                self.add_bus(None, None, label)?;
            } else {
                let id = self.add_source(kind, label)?;
                if kind == TrackKind::Instrument
                    && let Some(plugin) = &plugin
                {
                    self.request_plugin_change(id, plugin.clone(), number == count)?;
                }
            }
        }
        Ok(())
    }
    pub(crate) fn add_bus(
        &mut self,
        assign: Option<u64>,
        send: Option<u64>,
        name: Option<String>,
    ) -> Result<()> {
        if !self.view.project_open {
            return Err("Open a project before adding a bus.".into());
        }
        if self.view.project.tracks.len() >= crate::project::MAX_TRACKS {
            return Err("project track safety limit reached".into());
        }
        let id = self.view.project.next_id;
        let send_id = id.checked_add(1).ok_or("track ID exhausted")?;
        let next = if send.is_some() {
            send_id.checked_add(1).ok_or("track ID exhausted")?
        } else {
            send_id
        };
        let count = self
            .view
            .project
            .tracks
            .iter()
            .filter(|track| track.is_bus())
            .count()
            + 1;
        let bus = Track {
            midi_input: Default::default(),
            colour: Some(clef_model::project::next_track_colour(
                self.view.project.tracks.len(),
            )),
            id,
            name: name.unwrap_or_else(|| format!("Bus {count}")),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: TrackMode::Global,
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: TakeLanes::default(),
            kind: TrackKind::Bus,
            output: None,
            sends: Vec::new(),
            state: Arc::default(),
        };
        let mut candidate = self.view.project.clone();
        let index = candidate.tracks.len();
        candidate.tracks.push(bus.clone());
        let source = if let Some(source_id) = assign {
            let source_index = candidate
                .tracks
                .iter()
                .position(|track| track.id == source_id && track.is_source())
                .ok_or("Track is unavailable.")?;
            let before = candidate.tracks[source_index].output;
            candidate.tracks[source_index].output = Some(id);
            Some(SourceRoute {
                track: source_id,
                before,
                after: Some(id),
            })
        } else {
            None
        };
        let send_change = if let Some(source_id) = send {
            let source_index = candidate
                .tracks
                .iter()
                .position(|track| track.id == source_id && track.is_source())
                .ok_or("Track is unavailable.")?;
            let before = candidate.tracks[source_index].sends.clone();
            candidate.tracks[source_index].sends.push(TrackSend {
                id: send_id,
                target: id,
                level: clef_model::mixer::Control::Fader.bounds().0,
                pre: false,
                enabled: true,
            });
            let after = candidate.tracks[source_index].sends.clone();
            Some(SourceSend {
                track: source_id,
                before,
                after,
            })
        } else {
            None
        };
        candidate.next_id = next;
        candidate.validate()?;
        self.view.project = candidate;
        if source.is_some() || send_change.is_some() {
            self.record_edit(Edit::Bus {
                slot: Box::new(TrackSlot {
                    track: bus,
                    index,
                    clips: Vec::new(),
                    audio: Vec::new(),
                }),
                source,
                send: send_change,
            });
        } else {
            self.record_edit(Edit::Tracks {
                slots: vec![TrackSlot {
                    track: bus,
                    index,
                    clips: Vec::new(),
                    audio: Vec::new(),
                }],
                added: true,
            });
        }
        self.select(Some(send.unwrap_or(id)))?;
        self.publish_mix();
        Ok(())
    }
    pub(crate) fn set_output(&mut self, epoch: u64, track: u64, output: Option<u64>) -> Result<()> {
        if epoch != self.view.project_epoch || !self.view.project_open {
            return Err("The mixer channel is no longer available.".into());
        }
        let index = self
            .view
            .project
            .tracks
            .iter()
            .position(|candidate| candidate.id == track && candidate.is_source())
            .ok_or("Mixer channel is unavailable.")?;
        if let Some(bus) = output
            && self.view.project.bus(bus).is_none()
        {
            return Err("Output bus is unavailable.".into());
        }
        let before = self.view.project.tracks[index].output;
        if before == output {
            return Ok(());
        }
        let mut candidate = self.view.project.clone();
        candidate.tracks[index].output = output;
        candidate.validate()?;
        self.view.project = candidate;
        self.record_edit(Edit::Output {
            track,
            before,
            after: output,
        });
        self.publish_mix();
        Ok(())
    }
    pub(crate) fn edit_send(&mut self, epoch: u64, track: u64, edit: SendEdit) -> Result<()> {
        // Any send edit ends an earlier preview; a new preview replaces it.
        let cleared = self.send_preview.take().is_some();
        let result = self.apply_send_edit(epoch, track, edit);
        if cleared && result.is_err() {
            self.publish_mix();
        }
        result
    }
    pub(crate) fn apply_send_edit(&mut self, epoch: u64, track: u64, edit: SendEdit) -> Result<()> {
        if epoch != self.view.project_epoch || !self.view.project_open {
            return Err("The mixer channel is no longer available.".into());
        }
        let index = self
            .view
            .project
            .tracks
            .iter()
            .position(|candidate| candidate.id == track && candidate.is_source())
            .ok_or("Mixer channel is unavailable.")?;
        if let SendEdit::PreviewLevel { id, level } = edit {
            if !self.view.project.tracks[index]
                .sends
                .iter()
                .any(|send| send.id == id)
            {
                return Err("Send is no longer available.".into());
            }
            if !clef_model::mixer::Control::Fader.accepts(level) {
                return Err("Send level is outside its supported range.".into());
            }
            self.send_preview = Some(SendPreview {
                epoch,
                track,
                id,
                level,
            });
            self.publish_mix();
            return Ok(());
        }
        if edit == SendEdit::CancelPreview {
            self.publish_mix();
            return Ok(());
        }
        if let SendEdit::CommitLevel { id, level } = edit {
            if !clef_model::mixer::Control::Fader.accepts(level) {
                return Err("Send level is outside its supported range.".into());
            }
            let before = self.view.project.tracks[index].sends.clone();
            let mut candidate = self.view.project.clone();
            candidate.tracks[index]
                .sends
                .iter_mut()
                .find(|send| send.id == id)
                .ok_or("Send is no longer available.")?
                .level = level;
            if candidate.tracks[index].sends == before {
                return Ok(());
            }
            candidate.validate()?;
            self.view.project = candidate;
            self.record_edit(Edit::Sends {
                track,
                before,
                after: self.view.project.tracks[index].sends.clone(),
            });
            self.publish_mix();
            return Ok(());
        }
        let mut candidate = self.view.project.clone();
        let before = candidate.tracks[index].sends.clone();
        match edit {
            SendEdit::Add { target } => {
                if candidate.bus(target).is_none() {
                    return Err("Send destination bus is unavailable.".into());
                }
                if candidate.tracks[index]
                    .sends
                    .iter()
                    .any(|send| send.target == target)
                {
                    return Err("This track already sends to that bus.".into());
                }
                let id = candidate.next_id;
                candidate.next_id = id.checked_add(1).ok_or("send ID exhausted")?;
                candidate.tracks[index].sends.push(TrackSend {
                    id,
                    target,
                    level: clef_model::mixer::Control::Fader.bounds().0,
                    pre: false,
                    enabled: true,
                });
            }
            SendEdit::Remove { id } => {
                let position = candidate.tracks[index]
                    .sends
                    .iter()
                    .position(|send| send.id == id)
                    .ok_or("Send is no longer available.")?;
                candidate.tracks[index].sends.remove(position);
            }
            SendEdit::SetTarget { id, target } => {
                if candidate.bus(target).is_none() {
                    return Err("Send destination bus is unavailable.".into());
                }
                if candidate.tracks[index]
                    .sends
                    .iter()
                    .any(|send| send.id != id && send.target == target)
                {
                    return Err("This track already sends to that bus.".into());
                }
                candidate.tracks[index]
                    .sends
                    .iter_mut()
                    .find(|send| send.id == id)
                    .ok_or("Send is no longer available.")?
                    .target = target;
            }
            SendEdit::SetPre { id, pre } => {
                candidate.tracks[index]
                    .sends
                    .iter_mut()
                    .find(|send| send.id == id)
                    .ok_or("Send is no longer available.")?
                    .pre = pre;
            }
            SendEdit::SetEnabled { id, enabled } => {
                candidate.tracks[index]
                    .sends
                    .iter_mut()
                    .find(|send| send.id == id)
                    .ok_or("Send is no longer available.")?
                    .enabled = enabled;
            }
            SendEdit::PreviewLevel { .. }
            | SendEdit::CancelPreview
            | SendEdit::CommitLevel { .. } => {
                return Ok(());
            }
        }
        if candidate.tracks[index].sends == before {
            return Ok(());
        }
        candidate.validate()?;
        self.view.project = candidate;
        self.record_edit(Edit::Sends {
            track,
            before,
            after: self.view.project.tracks[index].sends.clone(),
        });
        self.publish_mix();
        Ok(())
    }
    pub(crate) fn rename(&mut self, id: u64, name: String) -> Result<()> {
        let mut candidate = self.view.project.clone();
        let track = candidate
            .tracks
            .iter_mut()
            .find(|t| t.id == id)
            .ok_or("track no longer exists")?;
        if track.name == name {
            return Ok(());
        }
        let before = std::mem::replace(&mut track.name, name.clone());
        candidate.validate()?;
        self.view.project = candidate;
        self.record_edit(Edit::Rename {
            id,
            before,
            after: name,
        });
        Ok(())
    }
    /// Removes `ids` as one undo step. A bus is removed only when none of its sources stays.
    pub(crate) fn remove_tracks(&mut self, ids: &[u64]) -> Result<()> {
        let mut indices = Vec::with_capacity(ids.len());
        for &id in ids {
            let index = self
                .view
                .project
                .tracks
                .iter()
                .position(|t| t.id == id)
                .ok_or("track no longer exists")?;
            if !indices.contains(&index) {
                indices.push(index);
            }
        }
        // Descending, so each removal leaves the remaining indices valid.
        indices.sort_unstable_by(|a, b| b.cmp(a));
        let Some(&first) = indices.last() else {
            return Err("No track to remove.".into());
        };
        let mut candidate = self.view.project.clone();
        for &index in &indices {
            candidate.tracks.remove(index);
        }
        for &index in &indices {
            let track = &self.view.project.tracks[index];
            if track.is_bus() {
                let sources = candidate.has_sources(track.id);
                if sources > 0 {
                    return Err(format!(
                        "Bus still has {sources} sources. Reassign them before removing it."
                    )
                    .into());
                }
            }
        }
        let removed: Vec<u64> = indices
            .iter()
            .map(|&index| self.view.project.tracks[index].id)
            .collect();
        let mut states = Vec::with_capacity(removed.len());
        for &id in &removed {
            if self.runtimes.get(&id).is_some_and(|runtime| runtime.editor) {
                self.set_track_editor(id, false)?;
            }
            states.push(self.capture_track_state(id)?);
        }
        self.capture_removed_inserts(&candidate)?;
        let mut slots = Vec::with_capacity(removed.len());
        for (&index, state) in indices.iter().zip(states) {
            let mut track = self.view.project.tracks[index].clone();
            track.state = state;
            let clips = Arc::make_mut(&mut candidate.midi)
                .tracks
                .remove(&track.id)
                .unwrap_or_default();
            let audio = if candidate.audio_parts.tracks.contains_key(&track.id) {
                Arc::make_mut(&mut candidate.audio_parts)
                    .tracks
                    .remove(&track.id)
                    .unwrap_or_default()
            } else {
                Vec::new()
            };
            slots.push(TrackSlot {
                track,
                index,
                clips,
                audio,
            });
        }
        if let Some(engine) = &self.engine {
            engine.set_arrangement(&candidate.midi, &candidate.timeline)?;
        }
        if self.view.selected.is_some_and(|id| removed.contains(&id)) {
            self.select(None)?;
        }
        for &id in &removed {
            self.release_track_worker(id);
        }
        self.reconcile_inserts(&candidate, false)?;
        self.view.project = candidate;
        if self.view.armed.iter().any(|id| removed.contains(id)) {
            self.view.armed.retain(|id| !removed.contains(id));
            self.update_live_target();
        }
        self.record_edit(Edit::Tracks {
            slots,
            added: false,
        });
        if self.view.selected.is_none() && !self.view.project.tracks.is_empty() {
            let next = self.view.project.tracks[first.min(self.view.project.tracks.len() - 1)].id;
            self.select(Some(next))?;
            if self.track(next)?.plugin.is_some() && !self.track(next)?.instrument_offline {
                let _ = self.request_load(next, None);
            }
        }
        Ok(())
    }
    pub(crate) fn select(&mut self, id: Option<u64>) -> Result<()> {
        if self.view.selected != id {
            self.close_editors()?;
            self.view.selected = id;
            self.update_live_target();
        }
        Ok(())
    }
    pub(crate) fn attach(&mut self, id: u64) -> Result<()> {
        let bypass = self
            .view
            .project
            .tracks
            .iter()
            .find(|track| track.id == id)
            .is_some_and(|track| track.instrument_bypassed);
        if let Some(runtime) = self.runtimes.get_mut(&id)
            && runtime.broker.is_none()
            && let (Some(engine), Some(instrument)) =
                (&mut self.engine, runtime.instrument.as_mut())
        {
            match engine.attach(id, instrument) {
                Ok(broker) => {
                    engine.set_instrument_bypass(id, bypass);
                    runtime.broker = Some(broker);
                    runtime.error.clear();
                }
                Err(error) => {
                    runtime.error = error.to_string();
                    return Err(error);
                }
            }
            // Attaching is not a project edit: audio restarts after every Save, and the
            // project must stay clean. `touched` still tracks possible live state drift.
            runtime.touched = true;
        }
        Ok(())
    }
}
