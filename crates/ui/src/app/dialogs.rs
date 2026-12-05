use super::*;

/// T41 round 2 (R16): the Project Format dialog's choices.
#[derive(Clone, Copy)]
pub(crate) struct FormatDialog {
    pub(crate) rate: u32,
    pub(crate) bits: clef_model::project::BitDepth,
}
/// Sample rates the Project Format dialog offers.
pub(crate) const PROJECT_RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
impl App {
    /// T43: adds the session's new load failures to the pending notice; failures that arrive
    /// while it is open (the other tracks of one New Tracks request) join it.
    pub(crate) fn take_load_failures(&mut self) {
        for failure in &self.view.load_failures {
            if failure.sequence <= self.load_seen {
                continue;
            }
            self.load_seen = failure.sequence;
            let track = self
                .view
                .project
                .tracks
                .iter()
                .find(|track| track.id == failure.track)
                .map(|track| track.name.clone())
                .unwrap_or_default();
            self.load_notice
                .push([failure.instrument.clone(), track, failure.reason.clone()]);
        }
    }
    /// T43: the modal notice naming the instruments that could not load and why.
    pub(crate) fn load_failure_notice(&mut self, ctx: &egui::Context) {
        if self.load_notice.is_empty() {
            return;
        }
        let heading = if self.load_notice.len() == 1 {
            "An instrument could not load"
        } else {
            "Some instruments could not load"
        };
        if NoticeBox::new(
            "load-failure-notice",
            heading,
            "The tracks keep no instrument. Choose another one, or the same one after fixing \
             the cause.",
            "OK ↩",
        )
        .rows(&["Instrument", "Track", "Reason"], &self.load_notice)
        .show(ctx)
        .is_some()
        {
            self.load_notice.clear();
        }
    }
    /// T41 round 2 (R16): sample rate (the project's audio override, applied by restarting
    /// audio; a rate the device refuses leaves everything as it was) and recording bit depth.
    pub(crate) fn project_format_window(&mut self, ctx: &egui::Context) {
        let Some(mut dialog) = self.project_format.take() else {
            return;
        };
        if !self.view.project_open {
            return;
        }
        let base = self
            .view
            .project
            .audio
            .clone()
            .or_else(|| self.view.audio.clone())
            .or_else(|| self.view.audio_preferences.clone());
        let mut open = true;
        let mut apply = false;
        let mut cancel = false;
        ToolWindow::new("Project Format")
            .width(360.0)
            .show(ctx, &mut open, |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                text::caption(ui, "Sample rate");
                let label = |rate: u32| {
                    if rate.is_multiple_of(1_000) {
                        format!("{} kHz", rate / 1_000)
                    } else {
                        format!("{:.1} kHz", f64::from(rate) / 1_000.0)
                    }
                };
                let (_, chosen) = menu_button(
                    ui,
                    "project-rate",
                    "Sample rate",
                    None,
                    &label(dialog.rate),
                    base.is_some(),
                    |ui| {
                        PROJECT_RATES
                            .into_iter()
                            .find(|&rate| choice(ui, &label(rate), rate == dialog.rate))
                    },
                );
                if let Some(Some(rate)) = chosen {
                    dialog.rate = rate;
                }
                if base.is_none() {
                    text::caption(ui, "Choose an audio device in Audio/MIDI Settings first.");
                } else {
                    text::caption(
                        ui,
                        "Saved with the project; audio restarts at the new rate.",
                    );
                }
                text::caption(ui, "Recording bit depth");
                primitives::segmented::Segmented::new(
                    "Recording bit depth",
                    &mut dialog.bits,
                    &clef_model::project::BitDepth::ALL.map(|bits| (bits, bits.label())),
                )
                .show(ui);
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    if TextButton::new("Apply")
                        .primary(true)
                        .enabled(self.busy_since.is_none())
                        .show(ui)
                        .clicked()
                    {
                        apply = true;
                    }
                    if TextButton::new("Cancel").show(ui).clicked() {
                        cancel = true;
                    }
                });
            });
        match window_frame::dialog_key(ctx) {
            Some(DialogKey::Confirm) => apply |= self.busy_since.is_none(),
            Some(DialogKey::Cancel) => cancel = true,
            None => {}
        }
        if apply {
            if dialog.bits != self.view.project.format.bits {
                self.send(Action::SetFormat(clef_model::project::ProjectFormat {
                    bits: dialog.bits,
                    ..self.view.project.format
                }));
            }
            if let Some(mut audio) = base
                && dialog.rate != self.project_rate()
            {
                audio.rate = dialog.rate;
                self.send(Action::Settings {
                    audio,
                    project: true,
                });
            }
        } else if open && !cancel {
            self.project_format = Some(dialog);
        }
    }
    pub(crate) fn quarantine_windows(&mut self, ctx: &egui::Context) {
        if self.quarantine_notice {
            let mut dismiss = false;
            let mut show = false;
            let rows: Vec<[String; 3]> = self
                .view
                .project
                .tracks
                .iter()
                .filter_map(|track| {
                    let plugin = track.plugin.as_ref()?;
                    let entry = self
                        .view
                        .quarantine
                        .iter()
                        .find(|e| crate::quarantine::same(&e.plugin, plugin))?;
                    Some([
                        plugin.name.clone(),
                        track.name.clone(),
                        entry.reason.clone(),
                    ])
                })
                .collect();
            let outcome = NoticeBox::new(
                "quarantine-notice",
                "This project contains quarantined plugins",
                "Saved states are retained. These instruments will not load until explicitly reactivated.",
                "Continue ↩",
            )
            .rows(&["Plugin", "Track", "Reason"], &rows)
            .secondary("Show Quarantined Plugins…")
            .show(ctx);
            if outcome == Some(Outcome::Secondary) {
                show = true;
            }
            if outcome.is_some() {
                dismiss = true;
            }
            if dismiss {
                self.quarantine_notice = false;
            }
            if show {
                self.quarantine_open = true;
            }
        }
        if self.quarantine_open {
            let mut open = true;
            let mut reactivate = None;
            ToolWindow::new("Quarantined Plugins")
                .width(560.0)
                .show(ctx, &mut open, |ui| {
                    text::body(
                        ui,
                        "Reactivation clears the block; instruments load only on explicit use.",
                    );
                    if self.view.quarantine.is_empty() {
                        text::body(ui, "No quarantined plugins.");
                    }
                    egui::ScrollArea::vertical()
                        .max_height(320.0)
                        .show(ui, |ui| {
                            for entry in &self.view.quarantine {
                                text::body(
                                    ui,
                                    &format!("{} · {}", entry.plugin.name, entry.plugin.format),
                                );
                                text::caption(ui, &entry.reason);
                                if TextButton::new("Reactivate Plugin…")
                                    .enabled(self.busy_since.is_none())
                                    .show(ui)
                                    .clicked()
                                {
                                    reactivate = Some(entry.plugin.clone());
                                }
                            }
                        });
                    if !self.view.quarantine_error.is_empty() {
                        text::danger(ui, &self.view.quarantine_error);
                    }
                });
            self.quarantine_open = open;
            if let Some(plugin) = reactivate {
                self.confirm = Some(Confirm::Reactivate(plugin));
            }
        }
    }
    /// T41: per-track diagnostics, opened from Window → Track Diagnostics.
    pub(crate) fn diagnostics_window(&mut self, ctx: &egui::Context) {
        if !self.view.project_open || !self.diagnostics_open {
            return;
        }
        let mut open = true;
        ToolWindow::new("Track Diagnostics")
            .width(560.0)
            .show(ctx, &mut open, |ui| {
                egui::ScrollArea::vertical()
                    .id_salt("track-diagnostics")
                    .max_height(320.0)
                    .show(ui, |ui| {
                        for track in &self.view.project.tracks {
                            if let Some(state) = self.view.state(track.id) {
                                text::body(ui, &track.name);
                                text::caption(
                                    ui,
                                    &format!("{} · {}", state.status, state.diagnostics),
                                );
                                ui.add_space(6.0);
                            }
                        }
                    });
            });
        self.diagnostics_open = open;
    }
    pub(crate) fn plugin_picker(&mut self, ctx: &egui::Context) {
        if !self.picker_open {
            return;
        }
        let mut open = true;
        let mut picked = None;
        let mut rescan = false;
        let mut cancelled = false;
        ToolWindow::new("Choose Instrument")
            .width(560.0)
            .show(ctx, &mut open, |ui| {
                ui.horizontal(|ui| {
                    if self.button(ui, Command::Rescan) {
                        rescan = true;
                    }
                    if TextButton::new("Show Quarantined Plugins…")
                        .show(ui)
                        .clicked()
                    {
                        self.quarantine_open = true;
                    }
                });
                if self.scan_job.is_some() {
                    ui.horizontal(|ui| {
                        primitives::sweep_bar::sweep_bar(
                            ui,
                            primitives::sweep_bar::WIDTH,
                            "Scanning plugins",
                        );
                        text::caption(ui, "Scanning plugins in isolated processes…");
                    });
                }
                // T41 round 6: the shared search list; ↑/↓ and Return pick, Escape closes.
                let current = self.view.track().and_then(|t| t.plugin.clone());
                let busy = self.busy_since.is_some();
                let entries: Vec<_> = self
                    .catalog
                    .plugins
                    .iter()
                    .map(|plugin| {
                        let quarantined = self
                            .view
                            .quarantine
                            .iter()
                            .any(|e| crate::quarantine::same(&e.plugin, plugin));
                        let label = format!(
                            "{} · {}{}",
                            plugin.name,
                            plugin.format,
                            if quarantined { " · Quarantined" } else { "" }
                        );
                        let full = format!("{label}, {}", plugin.path.display());
                        primitives::search_list::Entry::new(label)
                            .accessible(full)
                            .enabled(!busy && !quarantined)
                            .current(current.as_ref() == Some(plugin))
                    })
                    .collect();
                let empty = if self.catalog.plugins.is_empty() && self.scan_job.is_none() {
                    "No instruments found. Install a VST3 or CLAP instrument, then Rescan."
                } else if self.catalog.plugins.is_empty() {
                    ""
                } else {
                    "No matching instruments."
                };
                match primitives::search_list::show(
                    ui,
                    egui::Id::new("choose-instrument-list"),
                    &mut self.plugin_search,
                    "Search instruments by name or format",
                    &entries,
                    320.0,
                    empty,
                ) {
                    Some(primitives::search_list::Outcome::Picked(index)) => {
                        picked = Some(self.catalog.plugins[index].clone())
                    }
                    Some(primitives::search_list::Outcome::Cancelled) => cancelled = true,
                    None => {}
                }
                if !self.catalog.failures.is_empty() {
                    primitives::accordion::section(
                        ui,
                        &format!("{} scan failures", self.catalog.failures.len()),
                        &mut self.scan_failures_open,
                        |ui| {
                            egui::ScrollArea::vertical()
                                .id_salt("scan-failures")
                                .max_height(120.0)
                                .show(ui, |ui| {
                                    for failure in &self.catalog.failures {
                                        text::danger(ui, failure);
                                    }
                                });
                        },
                    );
                }
            });
        self.picker_open = open && !cancelled;
        if rescan {
            self.dispatch(Command::Rescan, ctx);
        }
        if let Some(plugin) = picked {
            self.picker_open = false;
            if self.view.track().is_some_and(|t| t.plugin.is_some()) {
                self.confirm = Some(Confirm::Replace(plugin));
            } else {
                if let Some(id) = self.view.selected {
                    self.send(Action::Select(id, plugin));
                }
            }
        }
    }
    /// T53 R14: the MIDI Input… dialog of one instrument track.
    pub(crate) fn midi_input_window(&mut self, ctx: &egui::Context) {
        let Some(id) = self.midi_input_dialog else {
            return;
        };
        let Some(track) = self
            .view
            .project
            .tracks
            .iter()
            .find(|track| track.id == id && track.is_instrument())
            .cloned()
        else {
            self.midi_input_dialog = None;
            return;
        };
        let mut open = true;
        let title = format!("MIDI Input · {}", track.name);
        ToolWindow::new(&title)
            .width(320.0)
            .show(ctx, &mut open, |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                self.midi_route_controls(ui, &track);
            });
        if !open {
            self.midi_input_dialog = None;
        }
    }
    /// T53 R13: the enabled MIDI inputs: a checkbox per present device, and per enabled device
    /// that is absent, marked Unavailable so it can be disabled. At most `MAX_MIDI_INPUTS`.
    pub(crate) fn midi_inputs_setting(&mut self, ui: &mut egui::Ui) {
        use clef_model::project::MAX_MIDI_INPUTS;
        text::caption(ui, "MIDI inputs");
        let mut rows: Vec<(String, String)> = self.devices.midi.clone();
        for id in &self.settings.midi {
            if !rows.iter().any(|(present, _)| present == id) {
                rows.push((id.clone(), "MIDI input · Unavailable".into()));
            }
        }
        if rows.is_empty() {
            text::unavailable(ui, "No MIDI input is connected.");
        }
        let full = self.settings.midi.len() >= MAX_MIDI_INPUTS;
        for (id, name) in rows {
            let was_enabled = self.settings.midi.contains(&id);
            let mut enabled = was_enabled;
            let response =
                primitives::checkbox::checkbox(ui, &name, &mut enabled, was_enabled || !full);
            primitives::tooltip::tooltip(
                response,
                if full && !was_enabled {
                    format!("Clef opens at most {MAX_MIDI_INPUTS} MIDI inputs.")
                } else {
                    format!("Enable {name} for MIDI tracks")
                },
            );
            match (
                enabled,
                self.settings.midi.iter().position(|item| item == &id),
            ) {
                (true, None) => self.settings.midi.push(id),
                (false, Some(index)) => {
                    self.settings.midi.remove(index);
                }
                _ => {}
            }
        }
        text::caption(
            ui,
            "Tracks choose among the enabled inputs. Applying restarts audio.",
        );
    }
    pub(crate) fn settings(&mut self, ctx: &egui::Context) {
        if !self.settings_open {
            return;
        }
        let mut open = true;
        let mut action = None;
        let mut comp_ms: Option<u16> = None;
        ToolWindow::new("Settings").width(580.0).show(ctx, &mut open, |ui| {
            ui.horizontal(|ui| {
                text::body(ui, "Applies to");
                primitives::segmented::Segmented::new(
                    "Applies to",
                    &mut self.settings_project,
                    &[(false, "All projects"), (true, "This project")],
                )
                .show(ui);
            });
            text::caption(ui, "All projects saves Clef's audio preferences. This project saves an override in the project file.");
            text::body(ui, "Applying restarts audio.");
            if self.button(ui,Command::Refresh) { action = Some(Command::Refresh); }
            if self.device_job.is_some() { primitives::sweep_bar::sweep_bar(ui, primitives::sweep_bar::WIDTH, "Refreshing devices"); }
            ui.add_space(12.0);
            let name = self.devices.audio.iter().find(|d| d.id == self.settings.device).map(|d| d.name.as_str()).unwrap_or("Choose an audio output");
            let (_, device) = menu_button(ui, "audio-output", "Audio output", Some("Audio output"), name, true, |ui| {
                self.devices.audio.iter().find(|device| choice(ui, &device.name, device.id == self.settings.device)).map(|device| device.id.clone())
            });
            if let Some(Some(device)) = device { self.settings.device = device; }
            let selected = self.devices.audio.iter().find(|d| d.id == self.settings.device);
            let channels = selected.and_then(|d| d.configurations.iter().map(|c| c.channels).max()).unwrap_or(0);
            let pair = self.settings.pair;
            let (_, chosen) = menu_button(ui, "output-pair", "Stereo output pair", Some("Stereo output pair"), &format!("{}–{}",pair[0]+1,pair[1]+1), true, |ui| {
                (0..channels.saturating_sub(1) as usize).step_by(2).find(|&left| choice(ui, &format!("{}–{}",left+1,left+2), pair == [left,left+1]))
            });
            if let Some(Some(left)) = chosen { self.settings.pair = [left, left+1]; }
            // T14: the device to record from; any input pairs with any output (2026-11-22).
            let input = if self.settings.input.is_empty() {
                "Same as output"
            } else {
                self.devices
                    .inputs
                    .iter()
                    .find(|d| d.id == self.settings.input)
                    .map_or("Unavailable input", |d| d.name.as_str())
            };
            let (_, chosen) = menu_button(ui, "audio-input", "Audio input", Some("Audio input"), input, true, |ui| {
                if choice(ui, "Same as output", self.settings.input.is_empty()) {
                    return Some(String::new());
                }
                self.devices
                    .inputs
                    .iter()
                    .find(|device| {
                        choice(
                            ui,
                            &format!("{} · {} in", device.name, device.channels),
                            device.id == self.settings.input,
                        )
                    })
                    .map(|device| device.id.clone())
            });
            if let Some(Some(input)) = chosen { self.settings.input = input; }
            let current = self.settings.rate;
            let (_, chosen) = menu_button(ui, "sample-rate", "Sample rate", Some("Sample rate"), &format!("{current} Hz"), true, |ui| {
                let mut rates = vec![8000,11025,16000,22050,32000,44100,48000,88200,96000,176400,192000,352800,384000];
                if let Some(device) = selected { for c in &device.configurations { rates.extend([c.min_rate,c.max_rate]); } } rates.sort();rates.dedup();
                rates.into_iter().filter(|rate| selected.is_some_and(|d| d.configurations.iter().any(|c| (c.min_rate..=c.max_rate).contains(rate)))).find(|&rate| choice(ui, &format!("{rate} Hz"), rate == current))
            });
            if let Some(Some(rate)) = chosen { self.settings.rate = rate; }
            let settings = self.settings.clone();
            let (_, chosen) = menu_button(ui, "buffer-size", "Buffer size", Some("Buffer size"), &format!("{} frames", settings.buffer), true, |ui| {
                let mut values = vec![16,32,64,128,256,512,1024,2048,4096];
                if let Some(device) = selected { for c in &device.configurations { if let clef_audio_io::SupportedBufferSize::Range { min,max } = c.buffer { values.extend([min,max]); } } } values.sort(); values.dedup();
                values.into_iter().filter(|&frames| { let mut candidate = settings.clone(); candidate.buffer = frames; selected.is_some_and(|d| d.configurations.iter().any(|c| c.supports(&candidate))) })
                    .find(|&frames| choice(ui, &format!("{frames} frames"), frames == settings.buffer))
            });
            if let Some(Some(frames)) = chosen { self.settings.buffer = frames; }
            ui.add_space(12.0);
            self.midi_inputs_setting(ui);
            ui.add_space(12.0);
            match self.devices.validate(&self.settings) { Ok(()) => { if self.button(ui,Command::ApplySettings) { action = Some(Command::ApplySettings); } }, Err(e) => { text::caption(ui, &e.to_string()); } }
            if !self.view.actual.is_empty() { text::body(ui, &self.view.actual); }
            text::body(ui, "The device may use a different callback size; actual values appear after audio starts.");
            // T27 U8: editing settings apply at once, outside Applies to and without a restart.
            ui.add_space(16.0);
            let section = text::section(ui, "Editing");
            if std::mem::take(&mut self.settings_editing) {
                section.scroll_to_me(Some(egui::Align::TOP));
            }
            let mut anti_click = self.view.anti_click;
            ui.horizontal(|ui| {
                text::caption(ui, "Anti-click fades");
                let response = primitives::checkbox::checkbox(ui, "On", &mut anti_click, true);
                primitives::tooltip::tooltip(response, self.keymap.tooltip(ui.ctx(), Command::AntiClickFades));
            });
            if anti_click != self.view.anti_click {
                action = Some(Command::AntiClickFades);
            }
            text::caption(ui, "All projects. Adds a 5 ms fade to every audio part edge without one.");
            let mut value = self.comp_crossfade_edit.unwrap_or(self.view.project.audio_parts.comp_crossfade);
            let editable = self.view.project_open && !self.view.recording && self.view.edit_history.available;
            ui.horizontal(|ui| {
                text::caption(ui, "Comp crossfade");
                let response = primitives::value_slider::ValueSlider::new("Comp crossfade", &mut value, 0..=200)
                    .step(1.0, 10.0)
                    .default_value(10)
                    .unit("ms")
                    .width(96.0)
                    .enabled(editable)
                    .show(ui);
                if response.double_clicked() {
                    value = 10;
                }
                if response.dragged() {
                    self.comp_crossfade_edit = Some(value);
                } else if response.drag_stopped() || response.changed() || response.double_clicked() {
                    self.comp_crossfade_edit = None;
                    if value != self.view.project.audio_parts.comp_crossfade {
                        comp_ms = Some(value);
                    }
                }
            });
            text::caption(ui, "This project. Used by every comp cut without its own length.");
        });
        if let Some(ms) = comp_ms {
            self.send(Action::EditAudioParts(
                clef_model::audio::PartEdit::CompCrossfade { ms },
            ));
        }
        self.settings_open = open;
        if let Some(command) = action {
            self.dispatch(command, ctx);
        }
    }
}
