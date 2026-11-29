use super::*;

#[derive(Clone)]
pub(crate) enum Transition {
    New,
    Open(PathBuf),
    Close,
    /// T14: an audio import waiting for the project to be saved.
    Import(Vec<PathBuf>, Option<u64>, u64),
    /// T14: an audio recording waiting for the project to be saved.
    Record,
}
pub(crate) enum Confirm {
    Unsaved(Transition),
    Replace(Plugin),
    Restart,
    Remove(Vec<u64>),
    Reactivate(Plugin),
    Retained(bool),
    Overwrite(PathBuf),
    SplitClips(
        std::sync::Arc<clef_model::midi::Arrangement>,
        clef_model::midi::ClipEdit,
    ),
}
impl App {
    pub(crate) fn has_unsaved_changes(&self) -> bool {
        self.view.dirty || self.view.track().is_some_and(|t| t.name != self.rename)
    }
    pub(crate) fn transition(&mut self, next: Transition, ctx: &egui::Context) {
        if self.view.recording {
            self.status = "Stop recording before leaving the project.".into();
            return;
        }
        if self.has_unsaved_changes() {
            self.confirm = Some(Confirm::Unsaved(next));
        } else {
            self.perform(next, ctx);
        }
    }
    pub(crate) fn perform(&mut self, next: Transition, ctx: &egui::Context) {
        match next {
            Transition::New => {
                self.rename.clear();
                self.send(Action::New);
            }
            Transition::Open(path) => {
                self.rename.clear();
                self.send(Action::Open(path));
            }
            next @ Transition::Import(..) => self.perform_import(next),
            Transition::Record => self.send(Action::Transport(TransportAction::Record)),
            Transition::Close => {
                let action = if self.has_unsaved_changes() {
                    Some(Action::DiscardBeforeClose)
                } else {
                    // Only the view changed: the session writes it silently (T37 L4).
                    self.view
                        .view_unsaved
                        .then_some(Action::SaveViewBeforeClose)
                };
                let actions = self.actions_in_flight;
                if let Some(action) = action {
                    self.awaiting_close = true;
                    self.send(action);
                }
                if self.actions_in_flight == actions {
                    // Nothing to send, or the session is unavailable: close at once.
                    self.awaiting_close = false;
                    self.exiting = true;
                    ctx.send_viewport_cmd(egui::ViewportCommand::Close);
                }
            }
        }
    }
    pub(crate) fn save(&mut self, as_new: bool) {
        if self
            .view
            .retained_losses()
            .iter()
            .any(|loss| !self.retained_approved.contains(loss))
        {
            self.confirm = Some(Confirm::Retained(as_new));
            return;
        }
        if !as_new
            && !self.view.read_only
            && let Some(path) = self.view.path.clone()
        {
            self.awaiting_save = true;
            self.send(Action::Save {
                path,
                replace: true,
                track_name: self.view.selected.map(|id| (id, self.rename.clone())),
                use_retained: self.retained_approved.clone(),
            });
        } else {
            let mut picker = FilePicker::new(
                FileMode::Save,
                self.view
                    .path
                    .as_ref()
                    .or(self.view.recovered_from.as_ref()),
            );
            if let Some(stem) = self
                .view
                .recovered_from
                .as_ref()
                .and_then(|p| p.file_stem())
            {
                picker.name = format!("{}-recovered.clef", stem.to_string_lossy());
            } else if self.view.read_only
                && let Some(stem) = self.view.path.as_ref().and_then(|p| p.file_stem())
            {
                picker.name = format!("{}-copy.clef", stem.to_string_lossy());
            }
            self.file = Some(picker);
        }
    }
    /// File ▸ Rename Project…: rename the saved project in its folder.
    pub(crate) fn project_rename_dialog(&mut self, ctx: &egui::Context) {
        use crate::primitives::{
            text_button::TextButton, text_field::TextField, window_frame::ToolWindow,
        };
        let Some(mut name) = self.project_rename.take() else {
            return;
        };
        let mut open = true;
        let mut done = false;
        ToolWindow::new("Rename Project")
            .width(320.0)
            .show(ctx, &mut open, |ui| {
                TextField::new(&mut name, "Project name").show(ui);
                done = TextButton::new("Rename").primary(true).show(ui).clicked()
                    || ui.input(|input| input.key_pressed(egui::Key::Enter));
            });
        if done {
            self.send(Action::RenameProject(name));
        } else if open && !ctx.input(|input| input.key_pressed(egui::Key::Escape)) {
            self.project_rename = Some(name);
        }
    }
    pub(crate) fn confirmation(&mut self, ctx: &egui::Context) {
        let Some(confirm) = &self.confirm else {
            return;
        };
        let remove_message;
        let message = match confirm {
            Confirm::Unsaved(_) => "Save changes before continuing?",
            Confirm::Replace(_) => {
                "Replace the instrument? Its current plugin state will be discarded."
            }
            Confirm::Restart => {
                "Retry this unavailable instrument from retained state? Quarantined plugins require Reactivate first."
            }
            Confirm::Overwrite(_) => "Replace the existing project file?",
            Confirm::SplitClips(_, _) => {
                "This cut crosses MIDI notes. Split the notes at the playhead?"
            }
            Confirm::Remove(ids) if ids.len() > 1 => {
                remove_message = format!("Remove {} tracks and their clips?", ids.len());
                &remove_message
            }
            Confirm::Remove(_) => "Remove this track and its clips?",
            Confirm::Reactivate(_) => {
                "Reactivate this plugin for all affected tracks? Unsnapshotted edits in terminated instances cannot be restored. Tracks remain unloaded until explicit use."
            }
            Confirm::Retained(_) => {
                "Some tracks lost unsnapshotted edits in a plugin failure. Save using their retained state?"
            }
        };
        let mut choice = None;
        window_frame::Modal::new(egui::Id::new("confirmation"))
            .persistent()
            .show(ctx, |ui| {
                ui.set_max_width(460.0);
                text::body(ui, message);
                match confirm {
                    Confirm::Remove(ids) => {
                        for track in self
                            .view
                            .project
                            .tracks
                            .iter()
                            .filter(|t| ids.contains(&t.id))
                        {
                            text::body(ui, &track.name);
                        }
                    }
                    Confirm::Reactivate(plugin) => {
                        text::body(ui, &plugin.name);
                        for track in &self.view.project.tracks {
                            if track
                                .plugin
                                .as_ref()
                                .is_some_and(|p| crate::quarantine::same(p, plugin))
                            {
                                text::body(ui, &track.name);
                            }
                        }
                    }
                    Confirm::Retained(_) => {
                        for name in self.view.losses() {
                            text::body(ui, &name);
                        }
                    }
                    _ => {}
                }
                ui.add_space(12.0);
                ui.horizontal(|ui| {
                    let primary = if matches!(confirm, Confirm::Unsaved(_)) {
                        "Save"
                    } else if matches!(confirm, Confirm::Retained(_)) {
                        "Save Using Retained State"
                    } else if matches!(confirm, Confirm::SplitClips(_, _)) {
                        "Split Notes"
                    } else {
                        "Continue"
                    };
                    if TextButton::new(primary).primary(true).show(ui).clicked() {
                        choice = Some(0);
                    }
                    if matches!(confirm, Confirm::Unsaved(_))
                        && TextButton::new("Discard").show(ui).clicked()
                    {
                        choice = Some(1);
                    }
                    if TextButton::new("Cancel").show(ui).clicked() {
                        choice = Some(2);
                    }
                });
            });
        // T44: Return runs the primary button, Escape cancels.
        match window_frame::dialog_key(ctx) {
            Some(DialogKey::Confirm) => choice = choice.or(Some(0)),
            Some(DialogKey::Cancel) => choice = choice.or(Some(2)),
            None => {}
        }
        if let Some(choice) = choice {
            self.resolve_confirmation(choice, ctx);
        }
    }
    pub(crate) fn resolve_confirmation(&mut self, choice: usize, ctx: &egui::Context) {
        let confirm = self.confirm.take().unwrap();
        if choice == 2 {
            self.pending_after_save = None;
            self.retained_approved.clear();
            return;
        }
        match confirm {
            Confirm::Unsaved(next) => {
                if choice == 1 {
                    self.perform(next, ctx);
                } else {
                    self.pending_after_save = Some(next);
                    self.save(false);
                }
            }
            Confirm::Replace(plugin) => {
                if let Some(id) = self.view.selected {
                    self.send(Action::Select(id, plugin));
                }
            }
            Confirm::Restart => {
                if let Some(id) = self.view.selected {
                    self.send(Action::Restart(id));
                }
            }
            Confirm::Remove(ids) => self.remove_tracks(ids),
            Confirm::Reactivate(plugin) => self.send(Action::Reactivate(plugin)),
            Confirm::SplitClips(expected, edit) => self.send_clip_edit(expected, edit),
            Confirm::Retained(as_new) => {
                self.retained_approved = self.view.retained_losses();
                self.save(as_new);
            }
            Confirm::Overwrite(path) => {
                self.awaiting_save = true;
                self.send(Action::Save {
                    path,
                    replace: true,
                    track_name: self.view.selected.map(|id| (id, self.rename.clone())),
                    use_retained: self.retained_approved.clone(),
                });
            }
        }
    }
}
