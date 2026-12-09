use super::*;

impl Session {
    pub(crate) fn load_history(&mut self) {
        if let Some(store) = &self.history {
            match store.recents() {
                Ok(recents) => self.view.recents = recents,
                Err(error) => {
                    self.view.history_message = format!("Recent projects unavailable: {error}")
                }
            }
            match store.recoveries() {
                Ok(recoveries) => self.view.recoveries = recoveries,
                Err(error) => self.view.history_message = format!("Recovery unavailable: {error}"),
            }
        } else {
            self.view.history_message =
                "Clef's Application Support directory is unavailable.".into();
        }
        self.view.history_ready = true;
    }
    pub(crate) fn update_recents(&mut self, change: RecentChange<'_>) -> Result<()> {
        let store = self
            .history
            .as_ref()
            .ok_or("Project history is unavailable.")?;
        self.view.recents = store.update_recents(change, &self.view.recents)?;
        Ok(())
    }
    pub(crate) fn note_recent(&mut self, path: &std::path::Path) {
        if let Err(error) = self.update_recents(RecentChange::Use(path)) {
            self.view.history_message = format!("Could not update recent projects: {error}");
        }
    }
    pub(crate) fn finish_checkpoint(&mut self) {
        if let Some(job) = self.checkpoint.take() {
            match job.join() {
                Ok(Ok(())) => {
                    if self.view.history_message.starts_with("Autosave ") {
                        self.view.history_message.clear();
                    }
                }
                Ok(Err(error)) => self.view.history_message = format!("Autosave failed: {error}"),
                Err(_) => {
                    self.view.history_message = "Autosave worker stopped unexpectedly.".into()
                }
            }
        }
    }
    /// Rename the project package (or single file) in its folder. Unsaved changes stay
    /// unsaved; recents and the recovery journal follow the new path.
    pub(crate) fn rename_project(&mut self, name: &str) -> Result<()> {
        let old = self
            .view
            .path
            .clone()
            .ok_or("Save the project before renaming it.")?;
        if self.view.read_only {
            return Err("This project is read-only; use Save As.".into());
        }
        let mut name = name.trim();
        if name.len() > 5 && name[name.len() - 5..].eq_ignore_ascii_case(".clef") {
            name = name[..name.len() - 5].trim_end();
        }
        if name.is_empty() || name.starts_with('.') || name.contains(['/', ':']) {
            return Err("Use a name without “/”, “:” or a leading dot.".into());
        }
        let new = old.with_file_name(format!("{name}.clef"));
        if new == old {
            return Ok(());
        }
        // A change of case alone renames the same entry on a case-insensitive disk.
        let same_entry =
            new.to_string_lossy().to_lowercase() == old.to_string_lossy().to_lowercase();
        if !same_entry && std::fs::symlink_metadata(&new).is_ok() {
            return Err(format!("A project named “{name}” already exists in this folder.").into());
        }
        // Recents hold canonical paths.
        let listed = old.canonicalize().unwrap_or_else(|_| old.clone());
        std::fs::rename(&old, &new)?;
        self.view.path = Some(new.clone());
        self.file_stamp = Some(FileStamp::read(&new)?);
        if let Err(error) = self.update_recents(RecentChange::Relink(&listed, &new)) {
            self.view.history_message = format!("Could not update recent projects: {error}");
        }
        self.finish_checkpoint();
        if let Some(journal) = &self.journal
            && let Err(error) = journal.set_original(&std::path::absolute(&new)?)
        {
            self.view.history_message = format!("Recovery still names the old path: {error}");
        }
        self.view.message = format!("Project renamed to {name}.");
        self.sync_audio_tracks()
    }
    pub(crate) fn retire_journal(&mut self) -> Result<()> {
        self.finish_checkpoint();
        if let Some(journal) = &self.journal {
            journal.retire()?;
        }
        self.journal = None;
        self.last_checkpoint = Instant::now();
        self.checkpoint_take = false;
        Ok(())
    }
    pub(crate) fn poll_autosave(&mut self, now: Instant) {
        if self
            .checkpoint
            .as_ref()
            .is_some_and(|job| job.is_finished())
        {
            self.finish_checkpoint();
        }
        if self.checkpoint.is_some()
            || !self.view.project_open
            || !self.view.dirty
            || (!self.checkpoint_take
                && now.duration_since(self.last_checkpoint) < AUTOSAVE_INTERVAL)
        {
            return;
        }
        self.last_checkpoint = now;
        self.checkpoint_take = false;
        if let Err(error) = self.start_checkpoint() {
            self.view.history_message = format!("Autosave failed: {error}");
        }
    }
    pub(crate) fn start_checkpoint(&mut self) -> Result<()> {
        if self.journal.is_none() {
            let store = self
                .history
                .as_ref()
                .ok_or("Project history is unavailable.")?;
            let original = self
                .view
                .path
                .as_ref()
                .map(std::path::absolute)
                .transpose()?;
            self.journal = Some(store.create(original.as_deref())?);
        }
        let directory = self.journal.as_ref().unwrap().path.clone();
        let project = self.view.project.clone();
        self.checkpoint = Some(
            std::thread::Builder::new()
                .name("clef-autosave".into())
                .spawn(move || {
                    recovery::checkpoint(&directory, &project).map_err(|error| error.to_string())
                })?,
        );
        Ok(())
    }
    pub(crate) fn install_project(
        &mut self,
        project: Project,
        path: Option<PathBuf>,
        stamp: Option<FileStamp>,
    ) {
        self.unload();
        self.file_stamp = stamp;
        self.view.selected = project.tracks.first().map(|t| t.id);
        self.view.armed.clear();
        self.view.solo_takes.clear();
        self.saved_view = (project.arrangement_view, project.piano_roll_view);
        self.view.project = project;
        self.view.transport = TransportView::default();
        self.view.read_only = path.as_deref().is_some_and(recovery::read_only);
        self.view.path = path;
        self.view.recovered_from = None;
        self.view.dirty = false;
        self.edits.reset();
        self.record_pass = RecordPass::default();
        self.other_changes = false;
        self.send_preview = None;
        self.view.project_open = true;
        self.view.project_epoch = self.view.project_epoch.wrapping_add(1);
        self.audio_pending = true;
        self.refresh_missing_media();
    }
    pub(crate) fn view_unsaved(&self) -> bool {
        self.view.project_open
            && !self.view.read_only
            && self.view.path.is_some()
            && (
                self.view.project.arrangement_view,
                self.view.project.piano_roll_view,
            ) != self.saved_view
    }
    /// When leaving a clean, saved project whose only change is the arrangement view, write
    /// it without prompting. The file then differs only by that view. A failure loses only
    /// the view and never blocks leaving the project (T37 L4).
    pub(crate) fn save_view_before_leaving(&mut self) {
        if self.view.dirty || self.view.recording || !self.view_unsaved() {
            return;
        }
        let Some(path) = self.view.path.clone() else {
            return;
        };
        let result = (|| -> Result<FileStamp> {
            let state = clef_model::project::state_path(&path);
            let file = std::fs::OpenOptions::new()
                .read(true)
                .write(true)
                .open(&state)?;
            file.try_lock()
                .map_err(|e| format!("project busy in another session: {e}"))?;
            if self.file_stamp.as_ref() != Some(&FileStamp::read(&path)?) {
                return Err("project changed outside this session".into());
            }
            // Only the view changed: rewrite the state where it is, never converting a file.
            self.view.project.save(&state, true)?;
            FileStamp::read(&path)
        })();
        match result {
            Ok(stamp) => {
                self.file_stamp = Some(stamp);
                self.saved_view = (
                    self.view.project.arrangement_view,
                    self.view.project.piano_roll_view,
                );
            }
            Err(error) => eprintln!("Arrangement view not saved: {error}"),
        }
    }
    pub(crate) fn unload(&mut self) {
        self.generation += 1;
        for job in &self.jobs {
            job.cancel.store(true, Ordering::Release);
        }
        let _ = self.stop();
        self.runtimes.clear();
        self.insert_workers.clear();
    }
    pub(crate) fn capture(&mut self, use_retained: &[(u64, u64)]) -> Result<Project> {
        self.stop()?;
        self.close_editors()?;
        if self
            .runtimes
            .iter()
            .any(|(id, r)| r.lost && !use_retained.contains(&(*id, r.request)))
        {
            return Err(
                "Save requires explicit consent to use retained state for crashed tracks".into(),
            );
        }
        let mut candidate = self.view.project.clone();
        self.capture_inserts(&mut candidate, use_retained)?;
        for track in &mut candidate.tracks {
            if let Some(runtime) = self.runtimes.get_mut(&track.id)
                && let Some(instrument) = runtime.instrument.as_mut()
            {
                instrument.stop()?;
                track.state = instrument.save()?.into();
                if let Some(retained) = self
                    .view
                    .project
                    .tracks
                    .iter_mut()
                    .find(|t| t.id == track.id)
                {
                    retained.state = track.state.clone();
                }
            }
        }
        candidate.validate()?;
        Ok(candidate)
    }
}
