use super::*;

/// T41 round 3 (S2): the viewport of the detached lower panel.
pub(crate) fn panel_viewport() -> egui::ViewportId {
    egui::ViewportId::from_hash_of("clef-lower-panel")
}
impl App {
    /// T41: the clip the Editor opens: a selected clip, else the selected track's first clip.
    pub(crate) fn editor_clip(&self) -> Option<clef_model::midi::ClipId> {
        self.arrangement_ui.selected.first().copied().or_else(|| {
            let track = self.view.selected?;
            self.view
                .project
                .midi
                .tracks
                .get(&track)?
                .first()
                .map(|clip| clip.id())
        })
    }
    /// T41: the status-row Editor button and Show Editor command. Opening shows the arrangement
    /// with the piano roll of the selected clip or track, closing the mixer; a second press
    /// closes the roll.
    pub(crate) fn toggle_editor(&mut self) {
        if self.piano_roll_open && !self.mixer_ui.open {
            self.piano_roll_open = false;
            return;
        }
        if self.mixer_ui.open {
            self.dispatch_mixer(Command::ShowMixer);
        }
        if let Some(clip) = self.editor_clip() {
            if !self.arrangement_ui.selected.contains(&clip) {
                self.arrangement_ui.selected = std::collections::BTreeSet::from([clip]);
            }
            self.arrangement_ui.open_roll = Some(clip);
        } else {
            self.piano_roll_open = true;
        }
    }
    /// T41 window layout, top to bottom: menu bar and project title; the full-width transport
    /// band with its region shadow; the workspace (tool row, inspector and channel strip on the
    /// left, arrangement and piano roll on the right, or the mixer); the status row.
    pub(crate) fn main_surface(&mut self, ui: &mut egui::Ui, ctx: &egui::Context) {
        let mut selected = None;
        ui.spacing_mut().item_spacing.y = 0.0;
        egui::Frame::new()
            .inner_margin(egui::Margin {
                left: 12,
                right: 12,
                top: 12,
                bottom: 8,
            })
            .show(ui, |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                selected = self.menu_bar(ui);
                ui.horizontal_wrapped(|ui| self.project_title(ui));
            });
        // The transport keeps the window's side margins (T41 round 2).
        egui::Frame::new()
            .inner_margin(egui::Margin::symmetric(12, 0))
            .show(ui, |ui| {
                selected = self.transport_bar(ui).or(selected.take());
            });
        egui::Frame::new()
            .inner_margin(egui::Margin {
                left: 12,
                right: 12,
                top: 12,
                bottom: 8,
            })
            .show(ui, |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                selected = self.workspace(ui).or(selected.take());
            });
        self.finish_paint(ctx);
        if let Some(command) = selected {
            self.dispatch(command, ctx);
        }
    }
    /// The project name and its unsaved state; "Audio off" only when audio is not running.
    pub(crate) fn project_title(&self, ui: &mut egui::Ui) {
        text::heading(
            ui,
            &self
                .view
                .path
                .as_ref()
                .and_then(|p| p.file_stem())
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or_else(|| "Untitled".into()),
        );
        if self.has_unsaved_changes() {
            text::caption(ui, "Unsaved changes");
        }
        if !self.view.active {
            text::caption(ui, "Audio off");
        }
        if self.busy_visible {
            primitives::sweep_bar::sweep_bar(ui, primitives::sweep_bar::WIDTH, "Working");
            text::caption(ui, "Working…");
        }
    }
    pub(crate) fn workspace(&mut self, ui: &mut egui::Ui) -> Option<Command> {
        let mut selected = None;
        let width = ui.available_width();
        let status_height = theme::metric::CONTROL_HEIGHT;
        let body_height = (ui.available_height() - status_height - 8.0).max(150.0);
        let (body, _) =
            ui.allocate_exact_size(egui::vec2(width, body_height), egui::Sense::hover());
        // Each region is a child on its own rectangle, so its content never moves the
        // workspace cursor: the status row always follows the body.
        let region = |rect| {
            egui::UiBuilder::new()
                .max_rect(rect)
                .layout(egui::Layout::top_down(egui::Align::Min))
        };
        {
            let gap = 12.0;
            let left = egui::Rect::from_min_size(
                body.min,
                egui::vec2(theme::metric::INSPECTOR_WIDTH, body.height()),
            );
            // A hidden drawer gives its width to the arrangement.
            let right = if self.left_drawer_hidden {
                // The drawer's child would take one automatic ID: keep the count, or every
                // widget drawn after it changes ID when the drawer toggles.
                ui.skip_ahead_auto_ids(1);
                body
            } else {
                selected = self.left_column(&mut ui.new_child(region(left)), left);
                egui::Rect::from_min_max(egui::pos2(left.right() + gap, body.top()), body.max)
            };
            let editing = self.editing_column(&mut ui.new_child(region(right)), right);
            selected = editing.or(selected);
        }
        ui.add_space(8.0);
        self.status_row(ui, width).or(selected)
    }
    /// T41 left column: the selected-track inspector over the channel strips. The inspector
    /// takes the height of its content (measured on the previous frame, at most 60 % of the
    /// column); the strips take the rest, each part with its own scroll.
    pub(crate) fn left_column(&mut self, ui: &mut egui::Ui, rect: egui::Rect) -> Option<Command> {
        let gap = 8.0;
        let margin = 12.0;
        let wanted = self.inspector_height + 2.0 * margin;
        let top_height = wanted.min(rect.height() * 0.6).max(64.0).floor();
        let top = egui::Rect::from_min_size(rect.min, egui::vec2(rect.width(), top_height));
        let bottom =
            egui::Rect::from_min_max(egui::pos2(rect.left(), top.bottom() + gap), rect.max);
        ui.painter().rect_filled(top, 0, theme::PANEL);
        let inner = top.shrink(margin);
        let mut column = ui.new_child(
            egui::UiBuilder::new()
                .max_rect(inner)
                .layout(egui::Layout::top_down(egui::Align::Min)),
        );
        let output = egui::ScrollArea::vertical()
            .id_salt("track-details")
            .max_height(inner.height())
            .auto_shrink([false, true])
            .show(&mut column, |ui| {
                let start = ui.cursor().top();
                let selected = self.inspector(ui);
                (selected, ui.cursor().top() - start)
            });
        let (selected, content) = output.inner;
        if (content - self.inspector_height).abs() > 0.5 {
            self.inspector_height = content;
            ui.ctx().request_repaint();
        }
        ui.painter().rect_filled(bottom, 0, theme::PANEL);
        let mut strips = ui.new_child(
            egui::UiBuilder::new()
                .max_rect(bottom)
                .layout(egui::Layout::top_down(egui::Align::Min)),
        );
        egui::ScrollArea::vertical()
            .id_salt("selected-strip")
            .max_height(bottom.height())
            .auto_shrink([false, false])
            .show(&mut strips, |ui| {
                ui.add_space(8.0);
                self.selected_strips(ui);
            });
        selected
    }
    /// The selected instrument track's inspector (no debug MIDI status line, T41).
    pub(crate) fn inspector(&mut self, ui: &mut egui::Ui) -> Option<Command> {
        let mut selected = None;
        let Some(track) = self.view.track().cloned() else {
            text::caption(
                ui,
                "Add an instrument track, choose a plugin, then play the selected track.",
            );
            return None;
        };
        ui.spacing_mut().item_spacing.y = 6.0;
        // T41 round 2: rename, move and remove live on the header (double-click, drag,
        // context menu) and in the Track menu, not here.
        text::section(ui, "Track");
        text::body(ui, &track.name);
        ui.add_space(8.0);
        if let Some(audio) = track.kind.audio() {
            self.audio_inspector(ui, &track, audio);
            return None;
        }
        text::section(ui, "Instrument");
        text::body(
            ui,
            &track
                .plugin
                .as_ref()
                .map(|p| format!("{} · {}", p.name, p.format))
                .unwrap_or_else(|| "No instrument".into()),
        );
        let state = self
            .view
            .state(track.id)
            .map(|s| s.status.as_str())
            .unwrap_or("Empty");
        if self.view.failed {
            text::danger(ui, state);
        } else {
            text::caption(ui, state);
        }
        // T43: why the last chosen instrument did not load, until another load starts.
        if let Some(error) = self
            .view
            .state(track.id)
            .map(|s| s.load_error.as_str())
            .filter(|error| !error.is_empty())
        {
            text::danger(ui, error);
        }
        ui.horizontal_wrapped(|ui| {
            // Plugin editors open from their slot in the channel strip.
            if self.button(ui, Command::Instrument) {
                selected = Some(Command::Instrument);
            }
        });
        ui.horizontal_wrapped(|ui| {
            for command in [Command::Restart, Command::Reactivate, Command::Quarantine] {
                if self.button(ui, command) {
                    selected = Some(command);
                }
            }
        });
        ui.add_space(8.0);
        // T53 R14: where the track takes its live and recorded MIDI from.
        text::section(ui, "MIDI Input");
        self.midi_route_controls(ui, &track);
        ui.add_space(8.0);
        text::section(ui, "Recording");
        let mode_enabled = !self.view.recording
            && !self.view.transport.pending
            && self.busy_since.is_none()
            && self.view.tracks.iter().all(|track| !track.loading);
        let (_, chosen) = menu_button(
            ui,
            ("track-record-mode", track.id),
            "Record mode",
            Some("Record mode"),
            track.record_mode.label(),
            mode_enabled,
            |ui| {
                TrackMode::ALL
                    .into_iter()
                    .find(|&mode| choice(ui, mode.label(), mode == track.record_mode))
            },
        );
        if let Some(Some(mode)) = chosen
            && mode != track.record_mode
        {
            self.send(Action::Transport(TransportAction::SetTrackRecordMode(
                track.id, mode,
            )));
        }
        text::caption(ui, "Global follows the transport record mode.");
        selected
    }
    /// T41 right column: tool row, arrangement, and the lower panel (piano roll or mixer)
    /// under it when open and docked. At full height (S2) the lower panel takes the whole
    /// column and the arrangement is hidden.
    pub(crate) fn editing_column(
        &mut self,
        ui: &mut egui::Ui,
        rect: egui::Rect,
    ) -> Option<Command> {
        self.track_area_width = rect.width();
        let docked = self.mixer_ui.open && !self.panel.detached;
        let full = docked && self.panel.full;
        let mut selected = None;
        self.open_requested_roll();
        if !full {
            selected = self.tool_row(ui, rect.width());
            ui.add_space(8.0);
            let height = ui.available_height().max(150.0);
            let arrangement_height = if docked {
                self.piano_roll.split_height(height)
            } else {
                height
            };
            let (choose, transport_action, editor_command) =
                self.timeline_surface(ui, arrangement_height, rect.width());
            selected = editor_command.or(selected);
            if let Some(action) = transport_action {
                self.send(Action::Transport(action));
            }
            if let Some(id) = choose {
                self.select_single_track(id);
            }
            if docked {
                self.piano_roll.gutter(ui, height);
            }
        }
        if self.arrangement_ui.open_roll.is_some() {
            ui.ctx().request_repaint();
        }
        if docked {
            // A global scope: egui derives automatic widget IDs from the widgets a parent drew
            // before, so skipping the arrangement at Full height would move every panel ID (a
            // debug build outlines each moved one in red).
            selected = ui
                .scope_builder(
                    egui::UiBuilder::new().id(egui::Id::new("clef-lower-panel")),
                    |ui| self.lower_panel(ui),
                )
                .inner
                .or(selected);
        }
        selected
    }

    fn open_requested_roll(&mut self) {
        let Some(id) = self.arrangement_ui.open_roll.take() else {
            return;
        };
        if self.mixer_ui.open {
            self.dispatch_mixer(Command::ShowMixer);
        }
        if let Some((track, clip)) = self.view.project.midi.find_clip(id) {
            self.piano_roll.open(id, clip);
            if !self.selected_tracks().contains(&track) {
                self.select_single_track(track);
            }
            self.piano_roll_open = true;
        }
    }

    /// T41 round 3 (S1, S2): the lower panel's content, docked or in its own window: the
    /// mixer or the piano roll, with the panel controls at the right end of its tool row.
    pub(crate) fn lower_panel(&mut self, ui: &mut egui::Ui) -> Option<Command> {
        if self.piano_roll_open && !self.mixer_ui.open {
            return self.roll_panel(ui, None);
        }
        let control = self.mixer_ui.open.then(|| self.show_mixer(ui)).flatten();
        self.panel_command(control)
    }

    pub(crate) fn roll_panel(
        &mut self,
        ui: &mut egui::Ui,
        alignment: Option<crate::piano_roll::AlignedTime<'_>>,
    ) -> Option<Command> {
        let editor_height = ui.available_height();
        let enabled = self.view.edit_history.available
            && self.busy_since.is_none()
            && self.confirm.is_none()
            && self.file.is_none();
        self.piano_roll.panel = self.panel;
        self.piano_roll.keyboard = self.keyboard_mode;
        self.piano_roll.set_edit_tool(self.edit_tool);
        self.piano_roll.waveform = self.waveform;
        let selected = if self.piano_roll.editing_take() {
            self.arrangement_ui.selected.clone()
        } else {
            self.selected_tracks()
                .into_iter()
                .flat_map(|track| self.view.project.midi.clips(track))
                .map(|clip| clip.id())
                .collect()
        };
        let action = if let Some(time) = alignment {
            self.piano_roll
                .show_aligned(ui, editor_height, &self.view, &selected, enabled, time)
        } else {
            self.piano_roll
                .show(ui, editor_height, &self.view, &selected, enabled)
        };
        if let Some(action) = action {
            self.send(action);
        }
        let control = self.piano_roll.panel_request.take();
        self.panel_command(control)
    }

    fn panel_command(
        &mut self,
        control: Option<primitives::panel_controls::PanelControl>,
    ) -> Option<Command> {
        use primitives::panel_controls::PanelControl;
        match control? {
            PanelControl::Detach => Some(Command::TogglePanelDetach),
            PanelControl::Full => Some(Command::TogglePanelFull),
            PanelControl::Close => {
                if self.mixer_ui.open {
                    Some(Command::ShowMixer)
                } else {
                    self.piano_roll_open = false;
                    None
                }
            }
        }
    }
    /// T41 round 3 (S2): a detached lower panel in its own OS window (an egui viewport),
    /// which can sit on another monitor. Closing the window closes the panel; Attach docks it.
    pub(crate) fn detached_panel(&mut self, ctx: &egui::Context) {
        if !self.view.project_open
            || !self.panel.detached
            || !(self.mixer_ui.open || self.piano_roll_open)
        {
            return;
        }
        let title = if self.mixer_ui.open {
            "Mixer — Clef"
        } else {
            "Editor — Clef"
        };
        let builder = egui::ViewportBuilder::default()
            .with_title(title)
            .with_inner_size([1100.0, 680.0])
            .with_min_inner_size([520.0, 320.0]);
        let selected = ctx.show_viewport_immediate(panel_viewport(), builder, |ui, _| {
            let rect = ui.max_rect();
            ui.painter().rect_filled(rect, 0.0, theme::BACKGROUND);
            let closing = ui.input(|input| input.viewport().close_requested());
            let selected = egui::Frame::new()
                .inner_margin(egui::Margin::same(12))
                .show(ui, |ui| {
                    ui.set_min_size(ui.available_size());
                    self.lower_panel(ui)
                })
                .inner;
            if closing {
                Some(if self.mixer_ui.open {
                    Command::ShowMixer
                } else {
                    Command::ShowEditor
                })
            } else {
                selected
            }
        });
        self.finish_paint(ctx);
        if let Some(command) = selected {
            self.dispatch(command, ctx);
        }
    }
    /// T41 status row: engine diagnostics at the left, the Editor and Mixer toggles centred,
    /// the latest message or error at the right.
    pub(crate) fn status_row(&mut self, ui: &mut egui::Ui, width: f32) -> Option<Command> {
        let mut selected = None;
        let (row, _) = ui.allocate_exact_size(
            egui::vec2(width, theme::metric::CONTROL_HEIGHT),
            egui::Sense::hover(),
        );
        let centre_width = 160.0;
        let side = ((width - centre_width) / 2.0 - 12.0).max(0.0);
        let layout =
            |align| egui::Layout::left_to_right(egui::Align::Center).with_main_align(align);
        let left = egui::Rect::from_min_size(row.min, egui::vec2(side, row.height()));
        let centre =
            egui::Rect::from_center_size(row.center(), egui::vec2(centre_width, row.height()));
        let right = egui::Rect::from_min_max(egui::pos2(row.right() - side, row.top()), row.max);
        ui.scope_builder(
            egui::UiBuilder::new()
                .max_rect(left)
                .layout(layout(egui::Align::Min)),
            |ui| {
                ui.spacing_mut().item_spacing.x = 6.0;
                let name = self.keymap.tooltip(ui.ctx(), Command::ToggleLeftDrawer);
                if crate::primitives::tool_button::tool_button(
                    ui,
                    crate::primitives::icons::Icon::Drawer,
                    &name,
                    self.command_available(Command::ToggleLeftDrawer, false),
                    !self.left_drawer_hidden,
                    self.keyboard_mode,
                )
                .clicked()
                    && self.enabled(Command::ToggleLeftDrawer)
                {
                    selected = Some(Command::ToggleLeftDrawer);
                }
                text::status(ui, &self.view.actual, false);
            },
        );
        ui.scope_builder(
            egui::UiBuilder::new()
                .max_rect(centre)
                .layout(layout(egui::Align::Center)),
            |ui| {
                let command = Command::ShowMixer;
                let name = self.keymap.tooltip(ui.ctx(), command);
                if primitives::tool_button::tool_button(
                    ui,
                    primitives::icons::Icon::Faders,
                    &name,
                    self.command_available(command, false),
                    self.mixer_ui.open,
                    self.keyboard_mode,
                )
                .clicked()
                    && self.enabled(command)
                {
                    selected = Some(command);
                }
            },
        );
        let (message, danger) = self.status_message();
        ui.scope_builder(
            egui::UiBuilder::new()
                .max_rect(right)
                .layout(layout(egui::Align::Max)),
            |ui| {
                text::status(ui, &message, danger);
            },
        );
        selected
    }
    /// The status row's message: errors first, then the recording state, then the latest
    /// session message, then why recording is unavailable.
    pub(crate) fn status_message(&self) -> (String, bool) {
        if !self.view.quarantine_error.is_empty() {
            return (self.view.quarantine_error.clone(), true);
        }
        if !self.view.history_message.is_empty() {
            return (self.view.history_message.clone(), true);
        }
        if self.view.recording {
            // T14: say what records: MIDI, audio, or both.
            let midi = !self.view.armed.is_empty();
            let audio = !self.view.audio_armed.is_empty();
            let what = match (midi, audio) {
                (true, true) => "MIDI and audio",
                (false, true) => "audio",
                _ => "MIDI",
            };
            let recording =
                self.view.recording_region.is_some() || self.view.audio_recording_region.is_some();
            let label = match self.view.transport.phase {
                clef_session::TransportPhase::CountingIn => "Count-in".to_string(),
                clef_session::TransportPhase::Playing if recording => format!("Recording {what}"),
                _ => format!("Preparing {what} recording"),
            };
            return (label, true);
        }
        let message = if self.status.is_empty() {
            &self.view.message
        } else {
            &self.status
        };
        if !message.is_empty() {
            return (message.clone(), self.view.failed);
        }
        (
            self.view.record_unavailable.unwrap_or_default().into(),
            false,
        )
    }
}
