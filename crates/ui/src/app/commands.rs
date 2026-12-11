use super::*;

impl App {
    pub(crate) fn enabled(&self, command: Command) -> bool {
        let may_interrupt = command == Command::Stop
            || command == Command::PlayStop && self.play_stop_command() == Command::Stop;
        (self.busy_since.is_none() || may_interrupt) && self.command_available(command, true)
    }
    pub(crate) fn command_available(&self, command: Command, wait_for_transport: bool) -> bool {
        if self.confirm.is_some() || self.file.is_some() {
            return false;
        }
        use Command::*;
        if !self.view.project_open {
            return self.startup.command_available(command, &self.view);
        }
        if self.view.recording {
            match command {
                New | Open | Close | Save | SaveAs | RenameProject | ApplySettings => return false,
                Instrument | Restart
                    if self
                        .view
                        .selected
                        .is_some_and(|id| self.view.armed.contains(&id)) =>
                {
                    return false;
                }
                RemoveTrack
                    if self
                        .view
                        .armed
                        .iter()
                        .any(|id| self.selected_tracks().contains(id)) =>
                {
                    return false;
                }
                _ => {}
            }
        }
        match command {
            // The arrangement stays usable beside a docked half-height mixer (T41 S1).
            command if command.is_clip() => {
                (self.panel.detached
                    || !(self.piano_roll_open || self.mixer_ui.open && self.panel.full))
                    && self.clip_command_enabled(command)
            }
            ShowMixer | MixerPrevious | MixerNext | MixerMute | MixerSolo | ResetMixerClip => {
                self.mixer_command_available(command)
            }
            InsertAdd | InsertAfter | InsertReplace | InsertOpen | InsertBypass | InsertMoveUp
            | InsertMoveDown | InsertRemove => self.insert_command_available(command),
            InstrumentBypass | InstrumentOffline => self.instrument_command_available(command),
            Undo => self.view.edit_history.available && self.view.edit_history.cursor > 0,
            Redo => {
                self.view.edit_history.available
                    && self.view.edit_history.cursor < self.view.edit_history.labels.len()
            }
            OpenRecent | LocateRecent | RemoveRecent | ShowRecovery | RecoverProject
            | DiscardRecovery | RecoveryLater => false,
            AddTrack | AddBus => self.view.project.tracks.len() < crate::project::MAX_TRACKS,
            RemoveTrack | MoveUp | MoveDown | PreviousTrack | NextTrack => {
                let index = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .position(|t| Some(t.id) == self.view.selected);
                match command {
                    MoveUp | PreviousTrack => index.is_some_and(|i| i > 0),
                    MoveDown | NextTrack => {
                        index.is_some_and(|i| i + 1 < self.view.project.tracks.len())
                    }
                    _ => index.is_some(),
                }
            }
            Quarantine => true,
            Reactivate => self
                .view
                .track()
                .and_then(|t| t.plugin.as_ref())
                .is_some_and(|p| {
                    self.view
                        .quarantine
                        .iter()
                        .any(|e| crate::quarantine::same(&e.plugin, p))
                }),
            Save | SaveAs | ApplySettings if self.view.tracks.iter().any(|t| t.loading) => false,
            // T44: single-track commands wait for a single selection.
            Instrument | Rename | MidiInput if self.selected_tracks().len() > 1 => false,
            // T53: an instrument track's MIDI input; an armed track keeps it while recording.
            MidiInput => self.view.track().is_some_and(|track| {
                track.is_instrument()
                    && !(self.view.recording && self.view.armed.contains(&track.id))
            }),
            Instrument => self
                .view
                .track()
                .is_some_and(|track| track.is_instrument() && !track.instrument_offline),
            Rename => self.view.track().is_some(),
            Editor => {
                self.view
                    .track()
                    .is_some_and(|t| t.plugin.is_some() && !t.instrument_offline)
                    && !self.view.failed
            }
            CloseEditor => self.view.editor,
            Restart => self
                .view
                .track()
                .is_some_and(|t| t.plugin.is_some() && !t.instrument_offline),
            Rescan => self.scan_job.is_none(),
            Refresh => self.device_job.is_none(),
            ApplySettings => self.settings_open,
            Play | Record | ArmTrack | RecordMerge | RecordReplace | RecordNewTake | Stop
            | PlayStop | ReturnToStart | ToggleLoop | TogglePunch | ToggleClick | ToggleCountIn
            | TempoMap | TransportSettings | KeepStopPosition | ReturnStopPosition => {
                self.transport_enabled(command, wait_for_transport)
            }
            RecordTrackGlobal | RecordTrackMerge | RecordTrackReplace | RecordTrackNewTake => {
                self.view.selected.is_some()
                    && !self.view.recording
                    && !self.view.transport.pending
                    && self.busy_since.is_none()
                    && self.view.tracks.iter().all(|track| !track.loading)
            }
            ShowTakeLanes => {
                self.view
                    .selected
                    .and_then(|id| self.view.project.tracks.iter().find(|t| t.id == id))
                    .is_some_and(|track| {
                        crate::arrangement::ArrangementUi::take_count(
                            &self.view.project.midi,
                            track.id,
                        )
                        .max(self.view.project.audio_parts.take_count(track.id))
                            >= 2
                    })
                    && !self.view.recording
            }
            UseWholeTake | DeleteTake | FlattenComp | TakeToNewTrack | RenameTake | EditTake => {
                self.take_command_enabled(command)
            }
            command if Self::is_audio_command(command) => self.audio_command_enabled(command),
            FitArrangementWidth | FitArrangementHeight => self.view.project_open,
            TogglePanelFull => self.view.project_open && self.mixer_ui.open && !self.panel.detached,
            TogglePanelDetach => {
                self.view.project_open && (self.mixer_ui.open || self.piano_roll_open)
            }
            WiderTrackColumn | NarrowerTrackColumn => self.view.project_open,
            ShowEditor | ShowArrangement => self.view.project_open,
            CurveSine | CurveSquare | CurveTriangle | CurveSawUp | CurveSawDown => {
                self.view.project_open
            }
            NewTracks => self.view.project.tracks.len() < crate::project::MAX_TRACKS,
            ImportAudio => self.view.project_open && self.view.import.is_none(),
            FitRollWidth | FitRollHeight => self.view.project_open && self.piano_roll_open,
            RollSelectAll | RollDelete | RollCopy | RollPaste | RollDuplicate | RollEnter
            | RollEarlier | RollLater | RollUp | RollDown | RollShorten | RollLengthen => {
                self.piano_roll_open
                    && (self.piano_roll.had_focus
                        || self.palette.as_ref().is_some_and(|palette| palette.roll))
            }
            _ => true,
        }
    }
    pub(crate) fn button(&self, ui: &mut egui::Ui, command: Command) -> bool {
        let hint = self.keymap.text(ui.ctx(), command);
        let title = match command {
            Command::ShowMixer if self.mixer_ui.open => "Hide Mixer",
            Command::ShowMixer => "Mixer",
            Command::Settings if self.mixer_ui.open => "Settings",
            Command::Commands if self.mixer_ui.open => "Commands",
            _ => command.title(),
        };
        let description = self.command_label(command);
        TextButton::new(title)
            .enabled(self.command_available(command, false))
            .tooltip(&description)
            .shortcut(&hint)
            .show(ui)
            .clicked()
            && self.enabled(command)
    }
    pub(crate) fn dispatch(&mut self, command: Command, ctx: &egui::Context) {
        if !self.enabled(command) {
            return;
        }
        use Command::*;
        match command {
            CreateClip | SelectAllClips | DuplicateClips | DeleteClips | SplitClips
            | MoveClipsLeft | MoveClipsRight | MoveClipsUp | MoveClipsDown | ResizeClipShorter
            | ResizeClipLonger | LoopClipShorter | LoopClipLonger => {
                self.dispatch_clip_command(command)
            }
            FitArrangementWidth => self.arrangement_ui.fit = Some(crate::arrangement::Fit::Width),
            FitArrangementHeight => self.arrangement_ui.fit = Some(crate::arrangement::Fit::Height),
            FitRollWidth => self.piano_roll.fit = Some(crate::arrangement::Fit::Width),
            FitRollHeight => self.piano_roll.fit = Some(crate::arrangement::Fit::Height),
            New => self.transition(Transition::New, ctx),
            Open => self.file = Some(FilePicker::new(FileMode::Open, self.view.path.as_ref())),
            Save => self.save(false),
            SaveAs => self.save(true),
            RenameProject => match self.view.path.as_ref().filter(|_| !self.view.read_only) {
                Some(path) => {
                    self.project_rename = Some(
                        path.file_stem()
                            .map(|stem| stem.to_string_lossy().into_owned())
                            .unwrap_or_default(),
                    )
                }
                // Untitled or read-only: naming it is Save As.
                None => self.save(true),
            },
            Undo => self.seek_history(self.view.edit_history.cursor - 1),
            Redo => self.seek_history(self.view.edit_history.cursor + 1),
            EditHistory => self.history_window.open = true,
            ShowMixer | MixerPrevious | MixerNext | MixerMute | MixerSolo | ResetMixerClip => {
                self.dispatch_mixer(command)
            }
            InsertAdd | InsertAfter | InsertReplace | InsertOpen | InsertBypass | InsertMoveUp
            | InsertMoveDown | InsertRemove => self.dispatch_insert(command, ctx),
            InstrumentBypass | InstrumentOffline => self.dispatch_instrument(command, ctx),
            Close => self.transition(Transition::Close, ctx),
            OpenRecent | LocateRecent | RemoveRecent | ShowRecovery | RecoverProject
            | DiscardRecovery | RecoveryLater => self.dispatch_startup(command, ctx),
            Settings => {
                // T39: edit the override when the project has one, else the global preferences.
                self.settings_project = self.view.project.audio.is_some();
                self.settings = self
                    .view
                    .project
                    .audio
                    .clone()
                    .or_else(|| self.view.audio_preferences.clone())
                    .or_else(|| self.view.audio.clone())
                    .unwrap_or_default();
                self.settings_open = true;
                self.refresh_devices(ctx.clone());
            }
            Commands => self.commands_open = true,
            TrackDiagnostics => self.diagnostics_open = !self.diagnostics_open,
            ShowEditor => self.toggle_editor(),
            ShowArrangement => {
                self.piano_roll_open = false;
                self.arrangement_ui.open_roll = None;
                if self.mixer_ui.open {
                    self.dispatch_mixer(ShowMixer);
                }
            }
            ToolPointer | ToolDraw | ToolSpray | ToolEraser | ToolGlue => {
                if let Some((_, _, tool)) = crate::edit_tools::EditTool::BUTTONS
                    .into_iter()
                    .find(|&(key, _, _)| key == command)
                {
                    self.edit_tool = tool;
                }
            }
            CurveSine | CurveSquare | CurveTriangle | CurveSawUp | CurveSawDown => {
                if let Some((_, waveform)) = crate::edit_tools::Waveform::CHOICES
                    .into_iter()
                    .find(|&(key, _)| key == command)
                {
                    self.waveform = waveform;
                    self.edit_tool = crate::edit_tools::EditTool::Curve;
                }
            }
            ToggleLeftDrawer => self.left_drawer_hidden = !self.left_drawer_hidden,
            TogglePanelFull => self.panel.full = !self.panel.full,
            TogglePanelDetach => self.panel.detached = !self.panel.detached,
            WiderTrackColumn | NarrowerTrackColumn => {
                let step = if command == WiderTrackColumn {
                    20.0
                } else {
                    -20.0
                };
                let current = self
                    .arrangement_ui
                    .track_column
                    .unwrap_or(crate::transport::header_width(self.track_area_width, None));
                self.arrangement_ui.track_column = Some((current + step).clamp(
                    theme::metric::MINIMUM_HEADER_WIDTH,
                    theme::metric::MAXIMUM_HEADER_WIDTH,
                ));
            }
            NewTracks => self.open_new_tracks(ctx),
            ImportAudio => self.open_import_picker(),
            ProjectFormat => {
                self.project_format = Some(FormatDialog {
                    rate: self.project_rate(),
                    bits: self.view.project.format.bits,
                });
            }
            Palette => self.open_palette(ctx),
            RollSelectAll | RollDelete | RollCopy | RollPaste | RollDuplicate | RollEnter
            | RollEarlier | RollLater | RollUp | RollDown | RollShorten | RollLengthen => {
                self.piano_roll.requested.set(Some(command));
            }
            AddTrack => {
                let rename = self
                    .view
                    .track()
                    .filter(|t| t.name != self.rename)
                    .map(|t| (t.id, self.rename.clone()));
                self.send(Action::AddTrack(rename));
            }
            AddBus => self.send(Action::AddBus { assign: None }),
            MidiInput => self.midi_input_dialog = self.view.selected,
            Instrument => {
                self.picker_open = true;
                if self.catalog.plugins.is_empty() {
                    self.scan(ctx.clone());
                }
            }
            Editor => {
                if let Some(id) = self.view.selected {
                    self.send(Action::Editor(id, true));
                }
            }
            CloseEditor => {
                if let Some(id) = self.view.selected {
                    self.send(Action::Editor(id, false));
                }
            }
            Restart => self.confirm = Some(Confirm::Restart),
            Rescan => self.scan(ctx.clone()),
            Refresh => self.refresh_devices(ctx.clone()),
            // T41 round 2: Rename Track edits the name in its header.
            Rename => {
                if let Some(track) = self.view.track() {
                    self.arrangement_ui.renaming = Some(crate::arrangement::Renaming {
                        track: track.id,
                        text: track.name.clone(),
                        focus: true,
                    });
                }
            }
            // T44: removal asks first only when a removed track holds clips.
            RemoveTrack => {
                let ids = self.selected_tracks();
                if ids
                    .iter()
                    .any(|&id| !self.view.project.midi.clips(id).is_empty())
                {
                    self.confirm = Some(Confirm::Remove(ids));
                } else if !ids.is_empty() {
                    self.remove_tracks(ids);
                }
            }
            MoveUp | MoveDown => {
                if let Some(id) = self.view.selected {
                    self.send(Action::MoveTrack(
                        id,
                        if command == MoveUp { -1 } else { 1 },
                    ));
                }
            }
            PreviousTrack | NextTrack => {
                if let Some(index) = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .position(|t| Some(t.id) == self.view.selected)
                {
                    let next = if command == PreviousTrack {
                        index.saturating_sub(1)
                    } else {
                        (index + 1).min(self.view.project.tracks.len() - 1)
                    };
                    self.select_track(self.view.project.tracks[next].id);
                }
            }
            Quarantine => self.quarantine_open = true,
            Reactivate => {
                if let Some(plugin) = self.view.track().and_then(|t| t.plugin.clone()) {
                    self.confirm = Some(Confirm::Reactivate(plugin));
                }
            }
            ApplySettings => self.send(Action::Settings {
                audio: self.settings.clone(),
                project: self.settings_project,
            }),
            Play | Record | ArmTrack | RecordMerge | RecordReplace | RecordNewTake | Stop
            | PlayStop | ReturnToStart | ToggleLoop | TogglePunch | ToggleClick | ToggleCountIn
            | TempoMap | TransportSettings | KeepStopPosition | ReturnStopPosition => {
                self.dispatch_transport(command)
            }
            RecordTrackGlobal | RecordTrackMerge | RecordTrackReplace | RecordTrackNewTake => {
                let mode = match command {
                    RecordTrackGlobal => TrackMode::Global,
                    RecordTrackMerge => TrackMode::Merge,
                    RecordTrackReplace => TrackMode::Replace,
                    _ => TrackMode::NewTake,
                };
                if let Some(id) = self.view.selected {
                    self.send(Action::Transport(TransportAction::SetTrackRecordMode(
                        id, mode,
                    )));
                }
            }
            ShowTakeLanes => {
                if let Some(track) = self.view.track() {
                    let mut lanes = track.take_lanes.clone();
                    lanes.visible = !lanes.visible;
                    if !lanes.visible {
                        self.arrangement_ui.focused_lane = None;
                    }
                    self.send(Action::TrackView {
                        track: track.id,
                        lanes,
                    });
                }
            }
            UseWholeTake | DeleteTake | FlattenComp | TakeToNewTrack | RenameTake | EditTake => {
                self.dispatch_take_command(command);
            }
            _ => self.dispatch_audio_command(command),
        }
    }
    pub(crate) fn dispatch_take_command(&mut self, command: Command) {
        let Some((track, lane, clip)) = self.arrangement_ui.take_lane_target() else {
            return;
        };
        use Command::*;
        match command {
            UseWholeTake => self.apply_take_action(crate::arrangement::TakeAction::Comp {
                track,
                lane,
                edit: CompEdit::UseWholeTake,
            }),
            DeleteTake => self.apply_take_action(crate::arrangement::TakeAction::Comp {
                track,
                lane,
                edit: CompEdit::DeleteTake,
            }),
            FlattenComp => self.apply_take_action(crate::arrangement::TakeAction::Comp {
                track,
                lane,
                edit: CompEdit::Flatten,
            }),
            TakeToNewTrack => self
                .apply_take_action(crate::arrangement::TakeAction::TakeToNewTrack { track, lane }),
            RenameTake => {
                let name = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .find(|item| item.id == track)
                    .map(|item| item.take_lanes.name(lane))
                    .unwrap_or_default();
                self.arrangement_ui.begin_take_rename(track, lane, name);
            }
            EditTake => {
                self.apply_take_action(crate::arrangement::TakeAction::EditTake {
                    track,
                    lane,
                    clip,
                });
            }
            _ => {}
        }
    }
    pub(crate) fn take_command_enabled(&self, command: Command) -> bool {
        let Some((track, lane)) = self.arrangement_ui.focused_take_lane() else {
            return false;
        };
        let Some(track) = self
            .view
            .project
            .tracks
            .iter()
            .find(|item| item.id == track)
        else {
            return false;
        };
        let present = self
            .view
            .project
            .midi
            .clips(track.id)
            .iter()
            .filter(|clip| lane < clip.takes.len())
            .count()
            + self
                .view
                .project
                .audio_parts
                .parts(track.id)
                .iter()
                .filter(|part| lane < part.take_count())
                .count();
        match command {
            Command::RenameTake => present > 0,
            // T27: audio takes have no editor.
            Command::EditTake => present > 0 && !self.view.recording && !track.is_audio(),
            _ => present > 0 && !self.view.recording && self.view.edit_history.available,
        }
    }
    /// Dispatch the one command whose live shortcut was pressed. Roll commands are consumed by
    /// the focused piano-roll lane itself; arrangement commands need arrangement focus.
    pub(crate) fn shortcuts(&mut self, ctx: &egui::Context) {
        if self.rebinding.is_some() {
            self.capture_shortcut(ctx);
            return;
        }
        if self.palette.is_some() {
            return;
        }
        let text_has_focus = ctx
            .memory(|memory| memory.focused())
            .is_some_and(|id| primitives::text_field::is_editing(ctx, id));
        let composing = ctx.output(|output| output.ime.is_some());
        let arrangement = self.arrangement_ui.focused(ctx);
        // T44: an open dialog owns Return and Escape.
        let dialog_open = self.confirm.is_some()
            || self.file.is_some()
            || self.new_tracks.is_some()
            || self.project_format.is_some()
            || self.startup.modal;
        let mixer_activation = self.mixer_ui.open && primitives::mixer::activation_has_focus(ctx);
        // The most specific context first, so a global binding never shadows a local one.
        let selected = commands::SPECS
            .iter()
            .filter(|spec| spec.context != Context::Global)
            .chain(
                commands::SPECS
                    .iter()
                    .filter(|spec| spec.context == Context::Global),
            )
            .map(|spec| spec.command)
            .filter(|&command| match command.context() {
                Context::PianoRoll => false,
                Context::Arrangement => arrangement && !text_has_focus,
                Context::Mixer => self.mixer_ui.open,
                Context::Global => true,
            })
            .filter(|&command| {
                self.keymap.shortcut(command).is_some_and(|shortcut| {
                    !commands::unmodified(shortcut) || !text_has_focus && !composing
                })
            })
            .filter(|&command| {
                !dialog_open
                    || !self.keymap.shortcut(command).is_some_and(|shortcut| {
                        shortcut.modifiers.is_none()
                            && matches!(shortcut.logical_key, Key::Enter | Key::Escape)
                    })
            })
            .filter(|&command| command != Command::PlayStop || !mixer_activation)
            .filter(|&command| !text_has_focus || !matches!(command, Command::Undo | Command::Redo))
            .filter(|&command| self.enabled(command))
            .find(|&command| ctx.input_mut(|input| self.keymap.consume(input, command)));
        if let Some(command) = selected {
            self.dispatch(command, ctx);
        }
    }
    pub(crate) fn open_palette(&mut self, ctx: &egui::Context) {
        self.palette = Some(palette::Palette::new(
            ctx.memory(|memory| memory.focused()),
            self.piano_roll.had_focus,
        ));
    }
    /// The open command palette: every registry command with its live name and shortcut.
    pub(crate) fn command_palette(&mut self, ctx: &egui::Context) {
        if self.palette.is_none() {
            return;
        }
        let rows: Vec<palette::Row> = commands::SPECS
            .iter()
            .map(|spec| palette::Row {
                command: spec.command,
                label: self.command_label(spec.command),
                shortcut: self.keymap.text(ctx, spec.command),
                enabled: self.enabled(spec.command),
            })
            .collect();
        let Some(outcome) = self
            .palette
            .as_mut()
            .and_then(|palette| palette.show(ctx, &rows))
        else {
            return;
        };
        // Give focus back first, so context commands act where the user was.
        match self.palette.as_ref().and_then(|palette| palette.origin) {
            Some(origin) => ctx.memory_mut(|memory| memory.request_focus(origin)),
            None => {
                if let Some(focused) = ctx.memory(|memory| memory.focused()) {
                    ctx.memory_mut(|memory| memory.surrender_focus(focused));
                }
            }
        }
        if let palette::Outcome::Run(command) = outcome {
            self.dispatch(command, ctx);
        }
        if !matches!(outcome, palette::Outcome::Run(Command::Palette)) {
            self.palette = None;
        }
    }
    /// The Commands window is waiting for a key for `rebinding`: Escape cancels, any other key
    /// is assigned, or asks first when it clashes.
    pub(crate) fn capture_shortcut(&mut self, ctx: &egui::Context) {
        let Some(command) = self.rebinding else {
            return;
        };
        if self.rebind_conflict.is_some() {
            return;
        }
        let pressed = ctx.input_mut(|input| {
            let found = input.events.iter().position(|event| {
                matches!(
                    event,
                    egui::Event::Key {
                        pressed: true,
                        repeat: false,
                        ..
                    }
                )
            })?;
            match input.events.remove(found) {
                egui::Event::Key { key, modifiers, .. } => Some((key, modifiers)),
                _ => None,
            }
        });
        let Some((key, modifiers)) = pressed else {
            return;
        };
        if key == Key::Escape {
            self.rebinding = None;
            return;
        }
        let shortcut = commands::captured(key, modifiers);
        match self.keymap.conflict(command, shortcut) {
            Some(other) => self.rebind_conflict = Some((shortcut, other)),
            None => self.assign_shortcut(command, Some(shortcut)),
        }
    }
    pub(crate) fn assign_shortcut(&mut self, command: Command, shortcut: Option<KeyboardShortcut>) {
        self.keymap.set(command, shortcut);
        self.rebinding = None;
        self.rebind_conflict = None;
        self.save_shortcuts();
    }
    /// Send the saved form to the session; retried from `poll` while the session is busy.
    pub(crate) fn save_shortcuts(&mut self) {
        self.piano_roll.keys = self.keymap.clone();
        let overrides = self.keymap.overrides();
        if *self.view.shortcuts == overrides {
            self.shortcuts_unsaved = false;
            return;
        }
        let sent = self.actions_in_flight;
        self.send(Action::SetShortcuts(overrides));
        self.shortcuts_unsaved = self.actions_in_flight == sent;
    }
    /// Apply the saved shortcuts when the session reports a new set (at launch, after a save).
    pub(crate) fn sync_shortcuts(&mut self) {
        if std::sync::Arc::ptr_eq(&self.shortcuts_seen, &self.view.shortcuts) {
            if self.shortcuts_unsaved && self.busy_since.is_none() {
                self.save_shortcuts();
            }
            return;
        }
        self.shortcuts_seen = self.view.shortcuts.clone();
        if self.shortcuts_unsaved {
            return;
        }
        let (keymap, problems) = Keymap::from_overrides(&self.view.shortcuts);
        self.piano_roll.keys = keymap.clone();
        self.keymap = keymap;
        if !problems.is_empty() {
            self.status = format!(
                "Some saved keyboard shortcuts were ignored: {}.",
                problems.join("; ")
            );
        }
    }
    pub(crate) fn seek_history(&mut self, target: usize) {
        self.history_window.error = None;
        self.send(Action::SeekHistory {
            version: self.view.edit_history.version,
            target,
        });
        self.history_window.pending = self.busy_since.is_some();
    }
    /// The live name of a command: Undo and Redo name the edit, Show Mixer flips.
    pub(crate) fn command_label(&self, command: Command) -> String {
        let history = &self.view.edit_history;
        if command == Command::ShowMixer && self.mixer_ui.open {
            return "Hide Mixer".into();
        }
        let selected = self.selected_tracks().len();
        if command == Command::RemoveTrack && selected > 1 {
            return format!("Remove {selected} Tracks…");
        }
        let edit = match command {
            Command::Undo => history
                .cursor
                .checked_sub(1)
                .and_then(|index| history.labels.get(index)),
            Command::Redo => history.labels.get(history.cursor),
            _ => None,
        };
        edit.map_or_else(
            || command.title().into(),
            |edit| format!("{} {edit}", command.title()),
        )
    }
    /// Debug builds only: every T18 primitive on one scrolling page.
    pub(crate) fn primitive_gallery_window(&mut self, ctx: &egui::Context) {
        let mut open = self.primitive_gallery_open.get();
        if !open {
            return;
        }
        let height = ctx.content_rect().height() * 0.8;
        ToolWindow::new("Primitive Gallery (Debug)")
            .width(760.0)
            .show(ctx, &mut open, |ui| {
                egui::ScrollArea::vertical()
                    .max_height(height)
                    .auto_shrink([false, false])
                    .show(ui, |ui| self.primitive_gallery.show_all(ui, ctx));
            });
        self.primitive_gallery_open.set(open);
    }
    /// Commands / Keyboard Shortcuts: remap only. Running commands belongs to the palette.
    pub(crate) fn command_window(&mut self, ctx: &egui::Context) {
        if !self.commands_open {
            return;
        }
        let mut open = true;
        let mut rebind = None;
        let mut clear = None;
        let mut restore = false;
        let search = self.command_search.to_lowercase();
        ToolWindow::new("Commands / Keyboard Shortcuts").width(560.0).show(ctx, &mut open, |ui| {
            SearchField::new(&mut self.command_search, "Search commands").show(ui);
            text::caption(ui, "Set, then press the new shortcut; Escape cancels. Changes apply to every project.");
            egui::ScrollArea::vertical().max_height(420.0).show(ui, |ui| {
                for spec in commands::SPECS {
                    let command = spec.command;
                    if !spec.title.to_lowercase().contains(&search) { continue; }
                    let waiting = self.rebinding == Some(command);
                    ui.horizontal(|ui| {
                        text::body_truncated(ui, spec.title, 300.0);
                        let shortcut = self.keymap.text(ctx, command);
                        text::caption(ui, if waiting { "Press a shortcut…" } else if shortcut.is_empty() { "Unbound" } else { &shortcut });
                        if TextButton::new("Set").toggle(waiting).accessible(&format!("Set shortcut for {}", spec.title)).show(ui).clicked() { rebind = Some(command); }
                        if TextButton::new("Clear").enabled(!shortcut.is_empty()).accessible(&format!("Clear shortcut for {}", spec.title)).show(ui).clicked() { clear = Some(command); }
                    });
                }
            });
            if TextButton::new("Restore Defaults").show(ui).clicked() { restore = true; }
        });
        if let Some((shortcut, other)) = self.rebind_conflict
            && let Some(command) = self.rebinding
        {
            let body = format!(
                "{} is already used by {}. Replace it there, or cancel and keep both as they are.",
                ctx.format_shortcut(&shortcut),
                other.title()
            );
            match NoticeBox::new(
                "shortcut-conflict",
                "Shortcut already in use",
                &body,
                "Replace",
            )
            .question()
            .secondary("Cancel")
            .show(ctx)
            {
                Some(Outcome::Primary) => {
                    self.keymap.set(other, None);
                    self.assign_shortcut(command, Some(shortcut));
                }
                Some(_) => {
                    self.rebind_conflict = None;
                    self.rebinding = None;
                }
                None => {}
            }
        }
        self.commands_open = open;
        if !open {
            self.rebinding = None;
            self.rebind_conflict = None;
        }
        if let Some(command) = rebind {
            self.rebinding = (self.rebinding != Some(command)).then_some(command);
        }
        if let Some(command) = clear {
            self.assign_shortcut(command, None);
        }
        if restore {
            self.keymap = Keymap::default();
            self.rebinding = None;
            self.save_shortcuts();
        }
    }
}
