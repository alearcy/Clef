use super::*;

/// T41 round 2 (R13): the New Tracks dialog's choices.
/// T14 U5: the kind of track New Tracks adds.
#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum NewKind {
    Instrument,
    Audio,
    Bus,
}
pub(crate) struct NewTracks {
    pub(crate) count: usize,
    pub(crate) kind: NewKind,
    /// T14 U5: audio tracks' format, and whether they take the next free inputs.
    pub(crate) format: clef_model::project::ChannelFormat,
    pub(crate) next_free: bool,
    pub(crate) name: String,
    pub(crate) plugin: Option<Plugin>,
    /// T41 round 6: the instrument menu's search text.
    pub(crate) search: String,
}
impl Default for NewTracks {
    fn default() -> Self {
        Self {
            count: 1,
            kind: NewKind::Instrument,
            format: clef_model::project::ChannelFormat::Mono,
            next_free: true,
            name: String::new(),
            plugin: None,
            search: String::new(),
        }
    }
}
impl App {
    /// T41 round 2: opens the New Tracks dialog (R13).
    pub(crate) fn open_new_tracks(&mut self, ctx: &egui::Context) {
        self.new_tracks = Some(NewTracks::default());
        if self.catalog.plugins.is_empty() {
            self.scan(ctx.clone());
        }
    }
    /// T41 round 2 (R13): the New Tracks dialog.
    pub(crate) fn new_tracks_window(&mut self, ctx: &egui::Context) {
        let Some(mut dialog) = self.new_tracks.take() else {
            return;
        };
        if !self.view.project_open {
            return;
        }
        let room = crate::project::MAX_TRACKS.saturating_sub(self.view.project.tracks.len());
        let mut open = true;
        let mut create = false;
        let mut cancel = false;
        ToolWindow::new("New Tracks")
            .width(420.0)
            .show(ctx, &mut open, |ui| {
                ui.spacing_mut().item_spacing.y = 8.0;
                text::caption(ui, "Type");
                primitives::segmented::Segmented::new(
                    "Track type",
                    &mut dialog.kind,
                    &[
                        (NewKind::Instrument, "Instrument"),
                        (NewKind::Audio, "Audio"),
                        (NewKind::Bus, "Bus"),
                    ],
                )
                .show(ui);
                text::caption(ui, "Number of tracks");
                ui.horizontal(|ui| {
                    if TextButton::new("−")
                        .accessible("Fewer tracks")
                        .enabled(dialog.count > 1)
                        .show(ui)
                        .clicked()
                    {
                        dialog.count -= 1;
                    }
                    text::body(ui, &dialog.count.to_string());
                    if TextButton::new("+")
                        .accessible("More tracks")
                        .enabled(dialog.count < room)
                        .show(ui)
                        .clicked()
                    {
                        dialog.count += 1;
                    }
                });
                text::caption(ui, "Name");
                TextField::new(&mut dialog.name, "Track name")
                    .hint(match dialog.kind {
                        NewKind::Bus => "Bus 1, Bus 2…",
                        NewKind::Audio => "Audio 1, Audio 2…",
                        NewKind::Instrument => "Instrument 1, Instrument 2…",
                    })
                    .width(380.0)
                    .show(ui);
                if dialog.count > 1 && !dialog.name.trim().is_empty() {
                    text::caption(
                        ui,
                        &format!(
                            "{} 1 … {} {}",
                            dialog.name.trim(),
                            dialog.name.trim(),
                            dialog.count
                        ),
                    );
                }
                if dialog.kind == NewKind::Audio {
                    use clef_model::project::ChannelFormat;
                    text::caption(ui, "Format");
                    primitives::segmented::Segmented::new(
                        "Format",
                        &mut dialog.format,
                        &[
                            (ChannelFormat::Mono, "Mono"),
                            (ChannelFormat::Stereo, "Stereo"),
                        ],
                    )
                    .show(ui);
                    text::caption(ui, "Input");
                    primitives::segmented::Segmented::new(
                        "Input",
                        &mut dialog.next_free,
                        &[(true, "Next free"), (false, "No input")],
                    )
                    .show(ui);
                }
                if dialog.kind == NewKind::Instrument {
                    text::caption(ui, "Instrument");
                    // T41 round 5: the catalog fills when the scan this dialog started ends;
                    // until then the menu waits and says so, instead of offering only None.
                    let scanning = self.scan_job.is_some();
                    let current = if scanning && dialog.plugin.is_none() {
                        "Scanning…".to_owned()
                    } else {
                        dialog.plugin.as_ref().map_or_else(
                            || "None".to_owned(),
                            |p| format!("{} · {}", p.name, p.format),
                        )
                    };
                    let plugins = &self.catalog.plugins;
                    // Entry 0 is None; entry n is plugin n - 1.
                    let entries: Vec<_> = std::iter::once(
                        primitives::search_list::Entry::new("None")
                            .current(dialog.plugin.is_none()),
                    )
                    .chain(plugins.iter().map(|plugin| {
                        primitives::search_list::Entry::new(format!(
                            "{} · {}",
                            plugin.name, plugin.format
                        ))
                        .current(dialog.plugin.as_ref() == Some(plugin))
                    }))
                    .collect();
                    let search = &mut dialog.search;
                    let (_, chosen) = primitives::menu_button::search_menu_button(
                        ui,
                        "new-tracks-instrument",
                        "Instrument",
                        &current,
                        !scanning,
                        |ui| {
                            ui.set_min_width(320.0);
                            primitives::search_list::show(
                                ui,
                                ui.id().with("instrument-search"),
                                search,
                                "Search instruments",
                                &entries,
                                280.0,
                                "No matching instruments.",
                            )
                        },
                    );
                    if let Some(primitives::search_list::Outcome::Picked(index)) = chosen {
                        dialog.plugin = index.checked_sub(1).map(|index| plugins[index].clone());
                    }
                    if chosen.is_some() {
                        dialog.search.clear();
                    }
                    if scanning {
                        ui.horizontal(|ui| {
                            primitives::sweep_bar::sweep_bar(
                                ui,
                                primitives::sweep_bar::WIDTH,
                                "Scanning plugins",
                            );
                            text::caption(ui, "Scanning plugins in isolated processes…");
                        });
                    } else if plugins.is_empty() {
                        text::caption(
                            ui,
                            "No instruments found. Install a VST3 or CLAP instrument, then \
                             Window › Rescan Plugins.",
                        );
                    }
                }
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    if TextButton::new("Create")
                        .primary(true)
                        .enabled(room > 0 && self.busy_since.is_none())
                        .show(ui)
                        .clicked()
                    {
                        create = true;
                    }
                    if TextButton::new("Cancel").show(ui).clicked() {
                        cancel = true;
                    }
                });
            });
        match window_frame::dialog_key(ctx) {
            Some(DialogKey::Confirm) => create |= room > 0 && self.busy_since.is_none(),
            Some(DialogKey::Cancel) => cancel = true,
            None => {}
        }
        if create && dialog.kind == NewKind::Audio {
            self.send(Action::AddAudioTracks {
                count: dialog.count,
                name: dialog.name.clone(),
                format: dialog.format,
                next_free: dialog.next_free,
            });
        } else if create {
            let bus = dialog.kind == NewKind::Bus;
            self.send(Action::AddTracks {
                kind: if bus {
                    clef_model::project::TrackKind::Bus
                } else {
                    clef_model::project::TrackKind::Instrument
                },
                count: dialog.count,
                name: dialog.name.clone(),
                plugin: dialog.plugin.clone().filter(|_| !bus),
            });
        } else if open && !cancel {
            self.new_tracks = Some(dialog);
        }
    }
    /// T45: a double-click below the tracks adds one track of the kind its modifiers name:
    /// none for an Instrument track, Cmd-Shift for a Bus. Cmd alone is kept for audio tracks
    /// (T14) and, like every other combination, adds nothing.
    pub(crate) fn add_track_by_gesture(&mut self, modifiers: egui::Modifiers) {
        use clef_model::project::TrackKind;
        // T14 R11: Cmd-double-click adds one mono audio track on the next free input.
        if modifiers.matches_exact(egui::Modifiers::COMMAND) {
            if self.enabled(Command::NewTracks) {
                self.send(Action::AddAudioTracks {
                    count: 1,
                    name: String::new(),
                    format: clef_model::project::ChannelFormat::Mono,
                    next_free: true,
                });
            }
            return;
        }
        let kind = if modifiers.is_none() {
            TrackKind::Instrument
        } else if modifiers.matches_exact(egui::Modifiers::COMMAND | egui::Modifiers::SHIFT) {
            TrackKind::Bus
        } else {
            return;
        };
        if !self.enabled(Command::NewTracks) {
            return;
        }
        self.send(Action::AddTracks {
            kind,
            count: 1,
            name: String::new(),
            plugin: None,
        });
    }
    /// T44: the selected tracks in project order. The session's primary track is always one
    /// of them; the header multi-selection counts only while it holds that track.
    pub(crate) fn selected_tracks(&self) -> Vec<u64> {
        let Some(primary) = self.view.selected else {
            return Vec::new();
        };
        let selection = &self.arrangement_ui.track_selection;
        let multiple =
            selection.contains(&primary) || self.arrangement_ui.selection_dropping == Some(primary);
        self.view
            .project
            .tracks
            .iter()
            .map(|track| track.id)
            .filter(|&id| id == primary || multiple && selection.contains(&id))
            .collect()
    }
    /// T44: Cmd-click (`range` false) adds or drops `id`; Shift-click (`range` true) selects
    /// the run of `order` from the anchor to `id`. The clicked track becomes primary, except a
    /// dropped one, whose place goes to the last remaining track.
    pub(crate) fn extend_track_selection(&mut self, id: u64, range: bool, order: &[u64]) {
        let mut selection = self.selected_tracks();
        let mut primary = Some(id);
        self.arrangement_ui.selection_dropping = None;
        if range {
            let anchor = self
                .arrangement_ui
                .selection_anchor
                .filter(|anchor| order.contains(anchor))
                .or(self.view.selected);
            let at = |id| order.iter().position(|&t| Some(t) == id);
            selection = match (at(anchor), at(Some(id))) {
                (Some(a), Some(b)) => order[a.min(b)..=a.max(b)].to_vec(),
                _ => vec![id],
            };
        } else {
            self.arrangement_ui.selection_anchor = Some(id);
            if let Some(index) = selection.iter().position(|&t| t == id) {
                if selection.len() == 1 {
                    return;
                }
                selection.remove(index);
                primary = if self.view.selected == Some(id) {
                    self.arrangement_ui.selection_dropping = Some(id);
                    selection.last().copied()
                } else {
                    self.view.selected
                };
            } else {
                selection.push(id);
            }
        }
        self.arrangement_ui.track_selection = selection;
        if let Some(primary) = primary
            && self.view.selected != Some(primary)
        {
            self.select_track(primary);
        }
    }
    /// T44: a plain selection of `id` alone.
    pub(crate) fn select_single_track(&mut self, id: u64) {
        self.arrangement_ui.track_selection.clear();
        self.arrangement_ui.selection_dropping = None;
        self.arrangement_ui.selection_anchor = Some(id);
        self.select_track(id);
    }
    pub(crate) fn remove_tracks(&mut self, ids: Vec<u64>) {
        self.arrangement_ui.track_selection.clear();
        self.arrangement_ui.selection_dropping = None;
        self.send(Action::RemoveTracks(ids));
    }
    pub(crate) fn select_track(&mut self, id: u64) {
        let rename = self
            .view
            .track()
            .filter(|t| t.name != self.rename)
            .map(|t| (t.id, self.rename.clone()));
        self.track_focus = Some(id);
        self.send(Action::SelectTrack(id, rename));
    }
}
