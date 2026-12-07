use super::*;

impl Session {
    pub(crate) fn mark_other_change(&mut self) {
        self.other_changes = true;
        self.view.dirty = true;
    }
    pub(crate) fn record_edit(&mut self, edit: Edit) -> bool {
        let retained = self.edits.record(edit);
        self.view.dirty = true;
        if !retained {
            self.view.message =
                "Edit applied. History cleared because the edit exceeded 64 MiB.".into();
        }
        retained
    }
    /// T52: once the MIDI capture and the audio take of the record pass have both finished,
    /// end the recording and commit the pass's held steps as one. Until then the edit history
    /// stays unavailable. `Some(retained)` when a step was committed.
    pub(crate) fn commit_record_pass(&mut self) -> Option<bool> {
        if self.recording.is_some() || self.audio_recording.is_some() {
            return None;
        }
        self.view.recording = false;
        let edit = self.record_pass.take()?;
        Some(self.record_edit(edit))
    }
    pub(crate) fn history_available(&self) -> bool {
        self.view.project_open
            && !self.view.recording
            && !self.view.transport.pending
            && self.view.transport.phase == TransportPhase::Stopped
            && self.runtimes.values().all(|runtime| !runtime.loading)
    }
    pub(crate) fn capture_track_state(&mut self, id: u64) -> Result<Arc<[u8]>> {
        let Some(runtime) = self.runtimes.get_mut(&id) else {
            return Ok(self.track(id)?.state.clone());
        };
        if runtime.lost {
            return Err("The instrument's latest state was lost. Save with retained state before changing this track.".into());
        }
        let Some(instrument) = runtime.instrument.as_mut() else {
            return Ok(self.track(id)?.state.clone());
        };
        if let Some((engine, broker)) = self.engine.as_mut().zip(runtime.broker.take()) {
            engine.detach(broker, instrument)?;
            let state = instrument.save();
            runtime.broker = Some(engine.attach(id, instrument)?);
            state.map(Into::into)
        } else {
            instrument.save().map(Into::into)
        }
    }
    pub(crate) fn release_track_worker(&mut self, id: u64) {
        if let Some(mut runtime) = self.runtimes.remove(&id)
            && let (Some(engine), Some(broker), Some(instrument)) = (
                &mut self.engine,
                runtime.broker.take(),
                runtime.instrument.as_mut(),
            )
        {
            let _ = engine.detach(broker, instrument);
        }
        for job in &self.jobs {
            if job.id == id {
                job.cancel.store(true, Ordering::Release);
            }
        }
    }
    pub(crate) fn seek_history(&mut self, version: u64, target: usize) -> Result<()> {
        self.refresh_transport();
        if !self.history_available() {
            return Err(
                "Stop transport and wait for instrument loads before using edit history.".into(),
            );
        }
        self.edits.target(version, target)?;
        // T27: undo and redo end a solo take.
        self.view.solo_takes.clear();
        let mut cursor = self.edits.cursor();
        if cursor == target {
            return Ok(());
        }
        // Validate the complete jump before publishing the timeline and replacing workers.
        let mut candidate = self.view.project.clone();
        let mut release = Vec::new();
        while let Some((edit, forward)) = self.edits.step(cursor, target) {
            for id in edit.workers_to_release(forward) {
                let mut captured = None;
                if !release.contains(&id) && self.track(id).is_ok() {
                    if self.runtimes.get(&id).is_some_and(|runtime| runtime.editor) {
                        return Err("Close the affected instrument editor before changing its state in history.".into());
                    }
                    captured = Some(self.capture_track_state(id)?);
                    release.push(id);
                }
                let previous = candidate
                    .tracks
                    .iter()
                    .find(|track| track.id == id)
                    .ok_or("History track is unavailable.")?;
                let (edit, _) = self.edits.step(cursor, target).expect("history step");
                if !edit.matches_state(id, captured.as_deref().unwrap_or(&*previous.state), forward)
                {
                    return Err("The instrument state changed since this history entry. Its current state was preserved.".into());
                }
                release.push(id);
            }
            let (edit, forward) = self.edits.step(cursor, target).expect("history step");
            edit.apply(&mut candidate, forward)?;
            cursor = if forward { cursor + 1 } else { cursor - 1 };
        }
        candidate.validate()?;
        self.capture_removed_inserts(&candidate)?;
        let timing = match &self.engine {
            Some(engine) if candidate.timeline != self.view.project.timeline => {
                Some(Prepared::new(&candidate.timeline, engine.rate)?)
            }
            _ => None,
        };
        // Prepare the insert chains first: the engine sees no part of the jump unless every
        // affected chain is ready.
        self.reconcile_inserts(&candidate, false)?;
        let retimed = timing.is_some();
        if let Err(error) = self.publish_history_playback(&candidate, timing) {
            // Only the arrangement can fail after new timing was queued; restore both halves.
            let previous = self.view.project.clone();
            if let Some(engine) = self.engine.as_mut()
                && retimed
                && let Ok(timing) = Prepared::new(&previous.timeline, engine.rate)
            {
                let _ = engine.transport.settings(timing);
            }
            if let Err(rollback) = self.reconcile_inserts(&previous, true) {
                self.view.message = format!("Effect chains could not be restored: {rollback}");
            }
            return Err(error);
        }
        self.sync_instrument_bypasses(&candidate);
        self.send_preview = None;
        for id in release {
            self.release_track_worker(id);
        }
        self.view.project = candidate;
        if self.view.selected.is_none_or(|id| self.track(id).is_err()) {
            self.view.selected = self.view.project.tracks.first().map(|track| track.id);
        }
        let armed: std::collections::BTreeSet<u64> = self
            .view
            .armed
            .iter()
            .copied()
            .filter(|id| self.track(*id).is_ok())
            .collect();
        self.view.armed = armed;
        self.update_live_target();
        for id in self.live_targets() {
            if self.engine.is_some()
                && let Ok(track) = self.track(id)
                && !track.instrument_offline
                && track
                    .plugin
                    .as_ref()
                    .is_some_and(|plugin| !self.blocked(plugin) && plugin.path.exists())
                && !self
                    .runtimes
                    .get(&id)
                    .is_some_and(|runtime| runtime.loading || runtime.instrument.is_some())
            {
                let _ = self.request_load(id, None);
            }
        }
        self.edits.seek(target);
        self.view.dirty = self.edits.dirty()
            || self.other_changes
            || self.runtimes.values().any(|runtime| runtime.editor);
        if self.view.dirty {
            self.checkpoint_take = true;
        } else if let Err(error) = self.retire_journal() {
            self.view.history_message =
                format!("Saved revision restored, but recovery could not be removed: {error}");
        }
        self.view.message = "Edit history position changed.".into();
        Ok(())
    }
    pub(crate) fn publish_history_playback(
        &mut self,
        candidate: &Project,
        timing: Option<Prepared>,
    ) -> Result<()> {
        let Some(engine) = self.engine.as_mut() else {
            return Ok(());
        };
        if let Some(timing) = timing {
            engine.transport.settings(timing)?;
        }
        if candidate.midi != self.view.project.midi
            || candidate.timeline.changes != self.view.project.timeline.changes
        {
            engine.set_arrangement(&candidate.midi, &candidate.timeline)?;
        }
        Ok(())
    }
}
