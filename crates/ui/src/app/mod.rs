use super::*;
#[path = "commands.rs"]
mod command_dispatch;
pub(crate) mod dialogs;
pub(crate) mod files;
pub(crate) mod project;
pub(crate) mod tracks;
pub(crate) mod workspace;

pub(crate) const BUSY_FEEDBACK_DELAY: Duration = Duration::from_millis(100);
pub(crate) struct App {
    pub(crate) transport_ui: transport::TransportUi,
    pub(crate) arrangement_ui: arrangement::ArrangementUi,
    /// T14: Import Audio…, drops and the import call-outs.
    pub(crate) import_ui: audio_import::ImportUi,
    /// T14: audio part selection, drags and clipboard.
    pub(crate) audio_parts_ui: audio_parts::AudioPartsUi,
    /// T14: the audio part being renamed, with the name typed so far.
    pub(crate) audio_rename: Option<(u64, String)>,
    /// The Rename Project dialog's name field.
    pub(crate) project_rename: Option<String>,
    /// T14: where a file dropped this frame lands: the audio track under the pointer and tick.
    pub(crate) drop_target: (Option<u64>, u64),
    /// T14: waveform peaks of the audio parts, loaded in the background.
    pub(crate) waveforms: waveforms::Waveforms,
    pub(crate) piano_roll: piano_roll::PianoRoll,
    pub(crate) piano_roll_open: bool,
    pub(crate) edit_tool: crate::edit_tools::EditTool,
    pub(crate) waveform: crate::edit_tools::Waveform,
    /// T41: the Track Diagnostics window (Window menu) is open.
    pub(crate) diagnostics_open: bool,
    /// T41: the left drawer is hidden (window session only, not saved).
    pub(crate) left_drawer_hidden: bool,
    /// T41 round 3 (S2): the lower panel (Editor or Mixer) is detached or at full height
    /// (window session only, not saved).
    pub(crate) panel: primitives::panel_controls::PanelState,
    /// The editing column's width on the last frame: the default the track column steps from.
    pub(crate) track_area_width: f32,
    /// T41: the open New Tracks dialog.
    pub(crate) new_tracks: Option<NewTracks>,
    /// T43: instruments that could not load and are not acknowledged yet, as notice rows
    /// (instrument, track, reason), and the last failure sequence taken from the session.
    pub(crate) load_notice: Vec<[String; 3]>,
    pub(crate) load_seen: u64,
    /// T41: the open Project Format dialog.
    pub(crate) project_format: Option<FormatDialog>,
    /// T53: the track whose MIDI Input… dialog is open.
    pub(crate) midi_input_dialog: Option<u64>,
    /// T41: the inspector's content height on the last frame; the left column sizes it.
    pub(crate) inspector_height: f32,
    pub(crate) mixer_ui: mixer::MixerUi,
    pub(crate) executable: PathBuf,
    pub(crate) quit_gate: Option<QuitGate>,
    pub(crate) backend: Backend,
    pub(crate) control: Option<crate::control::Server>,
    /// Tests keep the backend's history and preferences here, never in Application Support.
    /// Declared after `backend` so the backend stops before the directory is removed.
    #[cfg(test)]
    pub(crate) _support: clef_model::project::TemporaryDirectory,
    pub(crate) view: Snapshot,
    pub(crate) actions_in_flight: usize,
    pub(crate) actions_submitted: u64,
    pub(crate) actions_completed: u64,
    pub(crate) busy_since: Option<Instant>,
    pub(crate) busy_visible: bool,
    pub(crate) pending_after_save: Option<Transition>,
    pub(crate) awaiting_save: bool,
    pub(crate) awaiting_close: bool,
    pub(crate) startup: startup::Startup,
    pub(crate) exiting: bool,
    pub(crate) confirm: Option<Confirm>,
    pub(crate) file: Option<FilePicker>,
    pub(crate) settings_open: bool,
    /// T27: Settings opened by Editing Settings…, scrolled to its EDITING section.
    pub(crate) settings_editing: bool,
    /// T27: the Comp crossfade being dragged in Settings, sent on release.
    pub(crate) comp_crossfade_edit: Option<u16>,
    /// Audio/MIDI Settings applies to this project only (an override) instead of all projects.
    pub(crate) settings_project: bool,
    pub(crate) settings: AudioSettings,
    pub(crate) devices: Devices,
    pub(crate) device_job: Option<mpsc::Receiver<std::result::Result<Devices, String>>>,
    pub(crate) picker_open: bool,
    /// The plugin picker's "scan failures" section is expanded.
    pub(crate) scan_failures_open: bool,
    pub(crate) catalog: Catalog,
    pub(crate) scan_job: Option<crate::catalog::ScanJob>,
    pub(crate) plugin_search: String,
    pub(crate) keymap: Keymap,
    pub(crate) commands_open: bool,
    /// Debug builds only: the primitive gallery window (Window › Primitive Gallery). A cell, so
    /// the menu bar can open it while it draws through `&self`.
    pub(crate) primitive_gallery_open: std::cell::Cell<bool>,
    pub(crate) primitive_gallery: primitives::specimens::Specimens,
    pub(crate) history_window: primitives::history::HistoryWindow,
    pub(crate) command_search: String,
    pub(crate) rebinding: Option<Command>,
    /// The shortcut being assigned and the command that already uses it.
    pub(crate) rebind_conflict: Option<(KeyboardShortcut, Command)>,
    pub(crate) shortcuts_seen: std::sync::Arc<std::collections::BTreeMap<String, Option<String>>>,
    pub(crate) shortcuts_unsaved: bool,
    pub(crate) palette: Option<palette::Palette>,
    pub(crate) rename: String,
    pub(crate) status: String,
    pub(crate) retained_approved: Vec<(u64, u64)>,
    pub(crate) quarantine_open: bool,
    pub(crate) quarantine_notice: bool,
    pub(crate) last_notice: u64,
    pub(crate) track_focus: Option<u64>,
    pub(crate) keyboard_mode: bool,
}
impl App {
    pub(crate) fn new(context: egui::Context, executable: PathBuf) -> Self {
        Self::with_support(context, executable, None)
    }
    pub(crate) fn with_support(
        context: egui::Context,
        executable: PathBuf,
        explicit_support: Option<&std::path::Path>,
    ) -> Self {
        theme::install_fonts(&context);
        let mut style = (*context.global_style()).clone();
        style.visuals = egui::Visuals::dark();
        style.visuals.panel_fill = theme::BACKGROUND;
        style.visuals.window_fill = theme::PANEL;
        style.visuals.extreme_bg_color = theme::FIELD;
        style.visuals.faint_bg_color = theme::PANEL;
        style.visuals.override_text_color = Some(theme::TEXT);
        style.visuals.selection.bg_fill = theme::PEACOCK;
        style.visuals.selection.stroke = egui::Stroke::new(1.0_f32, theme::ACCENT);
        for widget in [
            &mut style.visuals.widgets.inactive,
            &mut style.visuals.widgets.active,
            &mut style.visuals.widgets.hovered,
            &mut style.visuals.widgets.open,
        ] {
            widget.bg_fill = theme::PANEL;
            widget.weak_bg_fill = theme::PANEL;
            widget.bg_stroke = egui::Stroke::NONE;
            widget.corner_radius = egui::CornerRadius::same(2);
        }
        style.visuals.widgets.inactive.bg_fill = theme::PANEL;
        style.visuals.widgets.inactive.weak_bg_fill = theme::PANEL;
        style.visuals.widgets.hovered.bg_fill = theme::FIELD;
        style.visuals.widgets.hovered.weak_bg_fill = theme::FIELD;
        style.visuals.widgets.active.bg_fill = theme::FIELD;
        style.visuals.widgets.active.weak_bg_fill = theme::FIELD;
        style.visuals.widgets.open.bg_fill = theme::FIELD;
        style.visuals.widgets.open.weak_bg_fill = theme::FIELD;
        style.spacing.item_spacing = egui::vec2(12.0, 8.0);
        style.spacing.button_padding = egui::vec2(8.0, 4.0);
        style.spacing.interact_size.y = 24.0;
        style.interaction.selectable_labels = false;
        context.set_global_style(style);
        #[cfg(test)]
        let support = clef_model::project::TemporaryDirectory::new("ui-backend")
            .expect("a temporary support directory for the test backend");
        Self {
            transport_ui: transport::TransportUi::default(),
            arrangement_ui: arrangement::ArrangementUi::default(),
            import_ui: Default::default(),
            audio_parts_ui: Default::default(),
            audio_rename: None,
            project_rename: None,
            drop_target: (None, 0),
            waveforms: Default::default(),
            piano_roll: piano_roll::PianoRoll::default(),
            piano_roll_open: false,
            edit_tool: Default::default(),
            waveform: Default::default(),
            diagnostics_open: false,
            left_drawer_hidden: false,
            panel: Default::default(),
            track_area_width: 1024.0,
            new_tracks: None,
            load_notice: Vec::new(),
            load_seen: 0,
            project_format: None,
            midi_input_dialog: None,
            inspector_height: 0.0,
            mixer_ui: mixer::MixerUi::default(),
            quit_gate: None,
            backend: {
                let notify_context = context.clone();
                let notify = move || notify_context.request_repaint();
                if let Some(support) = explicit_support {
                    Backend::spawn_regression(support, executable.clone(), notify)
                } else {
                    #[cfg(not(test))]
                    {
                        Backend::spawn(executable.clone(), notify)
                    }
                    #[cfg(test)]
                    {
                        Backend::spawn_in(&support.0, executable.clone(), notify)
                    }
                }
            },
            control: None,
            #[cfg(test)]
            _support: support,
            executable,
            view: Snapshot::default(),
            actions_in_flight: 0,
            actions_submitted: 0,
            actions_completed: 0,
            busy_since: None,
            busy_visible: false,
            pending_after_save: None,
            awaiting_save: false,
            awaiting_close: false,
            startup: startup::Startup::default(),
            exiting: false,
            confirm: None,
            file: None,
            settings_open: false,
            settings_editing: false,
            comp_crossfade_edit: None,
            settings_project: false,
            settings: AudioSettings::default(),
            devices: Devices::default(),
            device_job: None,
            picker_open: false,
            scan_failures_open: false,
            catalog: Catalog::default(),
            scan_job: None,
            plugin_search: String::new(),
            keymap: Keymap::default(),
            commands_open: false,
            primitive_gallery_open: std::cell::Cell::new(false),
            primitive_gallery: Default::default(),
            history_window: primitives::history::HistoryWindow::default(),
            command_search: String::new(),
            rebinding: None,
            rebind_conflict: None,
            shortcuts_seen: Default::default(),
            shortcuts_unsaved: false,
            palette: None,
            rename: String::new(),
            status: "Create a project or open an existing .clef file.".into(),
            retained_approved: Vec::new(),
            quarantine_open: false,
            quarantine_notice: false,
            last_notice: 0,
            track_focus: None,
            keyboard_mode: false,
        }
    }
    pub(crate) fn send(&mut self, action: Action) {
        if self.busy_since.is_some() && !matches!(action, Action::Transport(TransportAction::Stop))
        {
            return;
        }
        // A mixer drag survives another action: its release commits when the session is idle
        // (T37 L3). Escape, focus loss and dialogs still cancel it in `mixer_logic`.
        let loop_range = match &action {
            Action::Transport(TransportAction::SetLoopRange(range)) => Some(*range),
            _ => None,
        };
        let record_submitted = matches!(&action, Action::Transport(TransportAction::Record));
        match self.backend.send.send(action) {
            Ok(()) => {
                self.actions_in_flight += 1;
                self.actions_submitted += 1;
                self.busy_since.get_or_insert_with(Instant::now);
                if let Some(range) = loop_range {
                    self.transport_ui.pending_loop_range = Some(range);
                }
                self.transport_ui.record_submitted |= record_submitted;
                self.status.clear();
            }
            Err(_) => {
                self.status =
                    "Session service unavailable. Save recovery is unavailable; restart Clef."
                        .into()
            }
        }
    }
    pub(crate) fn refresh_devices(&mut self, ctx: egui::Context) {
        if self.device_job.is_some() {
            return;
        }
        let (tx, rx) = mpsc::channel();
        self.device_job = Some(rx);
        std::thread::spawn(move || {
            let _ = tx.send(Devices::enumerate().map_err(|e| e.to_string()));
            ctx.request_repaint();
        });
    }
    pub(crate) fn scan(&mut self, ctx: egui::Context) {
        if self.scan_job.is_some() {
            return;
        }
        self.scan_job = Some(crate::catalog::ScanJob::spawn(
            self.executable.clone(),
            move || ctx.request_repaint(),
        ));
    }

    pub(crate) fn poll(&mut self, ctx: &egui::Context) {
        while let Ok((view, completed)) = self.backend.receive.try_recv() {
            if self.view.selected != view.selected {
                self.mixer_ui.follow_instrument_selection(view.selected);
            }
            if self.history_window.pending
                && let Some(success) = completed
            {
                self.history_window.pending = false;
                self.history_window.error = (!success).then(|| view.message.clone());
            }
            if self.view.selected != view.selected
                || self.rename.is_empty()
                || self.view.track().is_none_or(|t| t.name == self.rename)
                || view.track().is_none()
            {
                self.rename = view.track().map(|t| t.name.clone()).unwrap_or_default();
            }
            if self.last_notice != view.notice {
                self.last_notice = view.notice;
                self.quarantine_notice = view.project.tracks.iter().any(|t| {
                    t.plugin.as_ref().is_some_and(|p| {
                        view.quarantine
                            .iter()
                            .any(|e| crate::quarantine::same(&e.plugin, p))
                    })
                });
            }
            self.arrangement_ui.acknowledge(
                self.view.project_epoch != view.project_epoch,
                completed.is_some(),
                view.clip_edit_selection.as_deref(),
                &view.project.midi,
                view.project.arrangement_view,
            );
            let project_changed = self.view.project_epoch != view.project_epoch;
            if completed == Some(false) && self.mixer_ui.commit_pending() {
                self.status.clone_from(&view.message);
            }
            if project_changed || completed.is_some() {
                self.mixer_ui.acknowledge(project_changed);
            }
            let midi_changed = !std::sync::Arc::ptr_eq(&self.view.project.midi, &view.project.midi);
            self.piano_roll
                .complete(&view, completed.is_some(), project_changed, midi_changed);
            if project_changed {
                self.piano_roll_open = false;
            }
            self.view = view;
            if completed.is_some() {
                // T44: the session answered, so a dropped primary has had its chance to move.
                self.arrangement_ui.selection_dropping = None;
            }
            self.take_load_failures();
            self.startup.update(&self.view);
            if let Some(success) = completed {
                self.actions_completed += 1;
                self.control_acknowledge(success);
                self.actions_in_flight -= 1;
                if self.actions_in_flight == 0 {
                    self.busy_since = None;
                }
                self.transport_ui.pending_loop_range = None;
                self.transport_ui.record_submitted = false;
                if self.awaiting_close {
                    self.awaiting_close = false;
                    if success {
                        self.exiting = true;
                        ctx.send_viewport_cmd(egui::ViewportCommand::Close);
                    }
                }
                if self.awaiting_save {
                    self.awaiting_save = false;
                    self.retained_approved.clear();
                    if success {
                        if let Some(next) = self.pending_after_save.take() {
                            self.perform(next, ctx);
                        }
                    } else {
                        self.pending_after_save = None;
                    }
                }
            }
        }
        if let Some(job) = &self.scan_job
            && let Ok(report) = job.receive.try_recv()
        {
            self.catalog = report;
            self.scan_job = None;
        }
        if let Some(job) = &self.device_job
            && let Ok(result) = job.try_recv()
        {
            match result {
                Ok(devices) => self.devices = devices,
                Err(e) => {
                    self.status =
                        format!("Device enumeration failed: {e}. Refresh Devices to retry.")
                }
            }
            self.device_job = None;
        }
    }
}
impl eframe::App for App {
    fn clear_color(&self, _: &egui::Visuals) -> [f32; 4] {
        theme::BACKGROUND.to_normalized_gamma_f32()
    }
    fn logic(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        ctx.input(|input| {
            for event in &input.events {
                match event {
                    egui::Event::Key { pressed: true, .. } => self.keyboard_mode = true,
                    egui::Event::PointerButton { pressed: true, .. } => self.keyboard_mode = false,
                    _ => {}
                }
            }
        });
        paint::set_keyboard(ctx, self.keyboard_mode);
        self.poll(ctx);
        self.poll_control(ctx);
        self.sync_shortcuts();
        if self.confirm.is_none() && self.file.is_none() {
            self.arrangement_ui.cancel(ctx);
        }
        self.mixer_logic(ctx);
        self.shortcuts(ctx);
        self.busy_visible = self
            .busy_since
            .is_some_and(|started| started.elapsed() >= BUSY_FEEDBACK_DELAY);
        let name = self
            .view
            .path
            .as_ref()
            .and_then(|p| p.file_stem())
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_else(|| "Untitled".into());
        let title = if self.view.project_open {
            format!(
                "{}{} — Clef",
                name,
                if self.has_unsaved_changes() { " *" } else { "" }
            )
        } else {
            "Clef".into()
        };
        if !ctx.input(|i| i.viewport().title.as_deref() == Some(title.as_str())) {
            ctx.send_viewport_cmd(egui::ViewportCommand::Title(title));
        }
        // T14: the arrangement rows set the drop target again while the pointer is over them.
        self.drop_target = (None, self.view.transport.tick);
        let os_quit = self.quit_gate.is_some() && unsafe { clef_take_quit_request() };
        if (os_quit || ctx.input(|i| i.viewport().close_requested())) && !self.exiting {
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);
            if self.busy_since.is_none() && self.confirm.is_none() {
                self.transition(Transition::Close, ctx);
            }
        }
    }
    fn ui(&mut self, ui: &mut egui::Ui, _: &mut eframe::Frame) {
        self.surface(ui);
        self.control_screenshot(ui.ctx());
    }
}
impl App {
    /// One frame of the whole app: the main surface and every window and dialog.
    pub(crate) fn surface(&mut self, ui: &mut egui::Ui) {
        let ctx = ui.ctx().clone();
        if self.view.project_open {
            self.main_surface(ui, &ctx);
        } else {
            self.startup_surface(ui, &ctx);
        }
        self.plugin_picker(&ctx);
        self.settings(&ctx);
        self.transport_windows(&ctx);
        self.command_window(&ctx);
        self.diagnostics_window(&ctx);
        self.detached_panel(&ctx);
        self.new_tracks_window(&ctx);
        self.project_format_window(&ctx);
        self.midi_input_window(&ctx);
        self.command_palette(&ctx);
        if cfg!(debug_assertions) {
            self.primitive_gallery_window(&ctx);
        }
        let history_enabled =
            self.view.edit_history.available && self.enabled(Command::EditHistory);
        if self.view.project_open
            && self.history_window.open
            && let Some(target) =
                self.history_window
                    .show(&ctx, &self.view.edit_history, history_enabled)
        {
            self.seek_history(target);
        }
        self.files(&ctx);
        self.quarantine_windows(&ctx);
        self.load_failure_notice(&ctx);
        self.import_dialogs(&ctx);
        self.audio_rename_dialog(&ctx);
        self.project_rename_dialog(&ctx);
        self.take_dropped_files(&ctx, self.drop_target);
        self.confirmation(&ctx);
        if let Some(started) = self.busy_since
            && !self.busy_visible
        {
            ctx.request_repaint_after(BUSY_FEEDBACK_DELAY.saturating_sub(started.elapsed()));
        }
    }
}
