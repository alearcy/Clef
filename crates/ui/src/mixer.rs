use super::{
    App, Command, Key, Modifiers, egui,
    primitives::{inserts, menu, mixer as controls},
    theme,
    theme::*,
};
use clef_model::mixer::{Channel, Control, Target};
use clef_model::project::{Send, TrackKind};
use clef_session::{Action, InsertAction, Meter, MixChange, SendEdit};

#[derive(Default)]
pub(super) struct MixerUi {
    pub open: bool,
    master_selected: bool,
    focus: Option<Target>,
    gesture: Option<(MixChange, controls::DragOrigin)>,
    /// A committed mixer change awaiting its acknowledgement, or a released drag waiting
    /// to be sent while another action is in flight (`deferred`).
    pending: Option<MixChange>,
    deferred: bool,
    insert_focus: Option<(Target, u64)>,
    instrument_focus: Option<u64>,
    effect_picker: Option<(Target, EffectChoice)>,
    effect_search: String,
    visible_insert_rows: usize,
    send_gesture: Option<SendGesture>,
    /// A released send level awaiting its acknowledgement, or waiting to be sent.
    send_pending: Option<SendCommit>,
    send_deferred: bool,
    pub(super) reveal: Option<u64>,
    pub(super) gallery_insert_focus: Option<u64>,
    /// T41: a Mute or Solo drag-paint in progress, shared by headers and strips.
    pub(super) paint: std::cell::RefCell<Option<MixPaint>>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum EffectChoice {
    AddBefore(Option<u64>),
    Replace(u64),
}

/// Scope salt of a strip's first insert row: the Plugin slot, or the chain without one.
const INSERT_HEAD: &str = "insert-head";

impl MixerUi {
    /// T41: the lamp state to show: a channel the paint gesture touched shows the painted value.
    pub(super) fn painted(&self, target: Target, control: Control, stored: bool) -> bool {
        match &*self.paint.borrow() {
            Some(paint) if paint.control == control && paint.targets.contains(&target) => {
                paint.value != 0
            }
            _ => stored,
        }
    }

    /// T41: feeds one drawn Mute or Solo lamp to the paint gesture. A primary press starts it
    /// with the opposite of the shown state; while the button is held, the same lamp of any
    /// other channel under the pointer joins it. Returns true for a keyboard activation, which
    /// the caller toggles as before.
    pub(super) fn paint_lamp(
        &self,
        ui: &egui::Ui,
        response: &egui::Response,
        target: Target,
        control: Control,
        shown: bool,
    ) -> bool {
        let (pressed, down, pointer) = ui.input(|input| {
            (
                input.pointer.primary_pressed(),
                input.pointer.primary_down(),
                input.pointer.interact_pos(),
            )
        });
        let mut paint = self.paint.borrow_mut();
        if response.enabled() && pressed && response.is_pointer_button_down_on() {
            *paint = Some(MixPaint {
                control,
                value: i16::from(!shown),
                targets: vec![target],
            });
        } else if down
            && let Some(paint) = paint.as_mut()
            && paint.control == control
            && response.enabled()
            && pointer.is_some_and(|pos| response.rect.contains(pos))
            && !paint.targets.contains(&target)
        {
            paint.targets.push(target);
            ui.ctx().request_repaint();
        }
        response.clicked() && !response.clicked_by(egui::PointerButton::Primary)
    }
}

/// T41 drag-paint: the control, the state it sets, and the channels it has touched so far.
#[derive(Clone, Debug, PartialEq)]
pub(super) struct MixPaint {
    pub control: Control,
    pub value: i16,
    pub targets: Vec<Target>,
}

/// A send-level drag: previews go to the session unacknowledged, like fader previews.
#[derive(Clone, Copy)]
struct SendGesture {
    epoch: u64,
    track: u64,
    id: u64,
    origin: controls::DragOrigin,
    level: i16,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct SendCommit {
    epoch: u64,
    track: u64,
    id: u64,
    level: i16,
}

/// The Output field of every strip: one size and style for the track menu, a bus, and Master.
fn output_button(ui: &mut egui::Ui, label: &str, hint: &str) -> egui::Response {
    controls::field_button(
        ui,
        label,
        MIX_SMALL,
        [ui.available_width(), MIX_FIELD_HEIGHT],
        hint,
    )
}

fn fill_height(ui: &mut egui::Ui, target: f32) {
    let used = ui.min_rect().height();
    if used < target {
        ui.allocate_space(egui::vec2(ui.available_width(), target - used));
    }
}

enum Event {
    Focus(Target),
    Adjust(Target, Control, controls::Adjustment),
    Command(Command, Target),
    FocusInsert(Target, u64),
    FocusInstrument(u64),
    Insert(Command, Target, Option<u64>),
    Instrument(Command, u64),
    DropInsert(Target, u64, Option<u64>),
    SendAdd {
        track: u64,
        target: u64,
    },
    SendNewBus {
        track: u64,
    },
    SendRemove {
        track: u64,
        id: u64,
    },
    SendPre {
        track: u64,
        id: u64,
        pre: bool,
    },
    SendEnabled {
        track: u64,
        id: u64,
        enabled: bool,
    },
    SendTarget {
        track: u64,
        id: u64,
        target: u64,
    },
    SendAdjust {
        track: u64,
        id: u64,
        adjustment: controls::Adjustment,
    },
    Output {
        track: u64,
        output: Option<u64>,
    },
    NewBus {
        track: u64,
    },
}

struct DragInsert(Target, u64);

struct Strip<'a> {
    target: Target,
    name: &'a str,
    channel: Channel,
    selected: bool,
    focus: bool,
    kind: TrackKind,
    sends: &'a [Send],
    output: Option<u64>,
    inputs: usize,
    /// The name box fill: the track's colour, or the role colour of a bus or Master (UI10.4).
    colour: egui::Color32,
}

impl MixerUi {
    pub(super) fn follow_instrument_selection(&mut self, selected: Option<u64>) {
        self.master_selected = false;
        self.reveal = selected;
    }

    pub(super) fn commit_pending(&self) -> bool {
        self.pending.is_some() && !self.deferred
            || self.send_pending.is_some() && !self.send_deferred
    }

    pub(super) fn acknowledge(&mut self, project_changed: bool) {
        if !self.deferred {
            self.pending = None;
        }
        if !self.send_deferred {
            self.send_pending = None;
        }
        if project_changed {
            *self = Self::default();
        }
    }

    /// The level shown for a send: the drag value, then a released value awaiting the
    /// session, then the project's level.
    fn send_level(&self, track: u64, send: &Send) -> i16 {
        self.send_gesture
            .filter(|gesture| gesture.track == track && gesture.id == send.id)
            .map(|gesture| gesture.level)
            .or_else(|| {
                self.send_pending
                    .filter(|commit| commit.track == track && commit.id == send.id)
                    .map(|commit| commit.level)
            })
            .unwrap_or(send.level)
    }

    fn slider(
        &self,
        ui: &mut egui::Ui,
        name: &str,
        target: Target,
        channel: Channel,
        control: Control,
    ) -> (i16, Option<Event>) {
        let owns = |change: MixChange| change.target == target && change.control == control;
        let drag = self.gesture.filter(|(change, _)| owns(*change));
        let value = drag
            .map(|(change, _)| change.value)
            .or_else(|| {
                self.pending
                    .filter(|change| owns(*change))
                    .map(|change| change.value)
            })
            .unwrap_or_else(|| channel.get(control));
        let adjustment = controls::Slider {
            control,
            value,
            drag_start: drag.map(|(_, origin)| origin),
            name,
            master: target == Target::Master,
            compact: false,
        }
        .show(ui);
        (
            value,
            adjustment.map(|adjustment| Event::Adjust(target, control, adjustment)),
        )
    }
}

impl App {
    fn mixer_selection(&self) -> Option<Target> {
        if self.mixer_ui.master_selected || self.view.project.tracks.is_empty() {
            Some(Target::Master)
        } else {
            self.view.selected.map(|id| self.target_for(id))
        }
    }

    fn target_for(&self, id: u64) -> Target {
        self.view
            .project
            .tracks
            .iter()
            .find(|track| track.id == id)
            .map_or(Target::Track(id), |track| {
                if track.is_bus() {
                    Target::Bus(id)
                } else {
                    Target::Track(id)
                }
            })
    }

    fn mixer_neighbor(&self, forward: bool) -> Option<Target> {
        self.mixer_neighbor_from(self.mixer_selection()?, forward)
    }

    fn mixer_neighbor_from(&self, target: Target, forward: bool) -> Option<Target> {
        let tracks = &self.view.project.tracks;
        if target == Target::Master {
            return (!forward).then(|| {
                tracks
                    .last()
                    .map_or(Target::Master, |track| self.target_for(track.id))
            });
        }
        let id = target.id()?;
        let index = tracks.iter().position(|track| track.id == id)?;
        if forward {
            Some(
                tracks
                    .get(index + 1)
                    .map_or(Target::Master, |track| self.target_for(track.id)),
            )
        } else {
            index
                .checked_sub(1)
                .map(|index| self.target_for(tracks[index].id))
        }
    }

    pub(super) fn mixer_command_available(&self, command: Command) -> bool {
        match command {
            Command::ShowMixer => true,
            _ if !self.mixer_ui.open => false,
            Command::MixerPrevious | Command::MixerNext => {
                self.mixer_neighbor(command == Command::MixerNext).is_some()
            }
            Command::MixerMute | Command::MixerSolo => {
                matches!(
                    self.mixer_selection(),
                    Some(Target::Track(_) | Target::Bus(_))
                )
            }
            Command::ResetMixerClip => self
                .mixer_selection()
                .is_some_and(|target| self.meter(target).clipped),
            _ => false,
        }
    }

    pub(super) fn dispatch_mixer(&mut self, command: Command) {
        match command {
            Command::ShowMixer => {
                self.cancel_mix_gesture();
                self.mixer_ui.open = !self.mixer_ui.open;
                if self.mixer_ui.open {
                    self.piano_roll_open = false;
                }
                self.mixer_ui.effect_picker = None;
            }
            Command::MixerPrevious | Command::MixerNext => {
                if let Some(target) = self.mixer_neighbor(command == Command::MixerNext) {
                    self.focus_mixer(target);
                }
            }
            _ => {
                if let Some(target) = self.mixer_selection() {
                    self.run_mixer_command(command, target);
                }
            }
        }
    }

    fn focus_mixer(&mut self, target: Target) {
        self.cancel_mix_gesture();
        self.mixer_ui.focus = Some(target);
        self.select_mixer(target);
    }

    fn select_mixer(&mut self, target: Target) {
        self.mixer_ui.master_selected = target == Target::Master;
        if let Some(id) = target.id()
            && self.view.selected != Some(id)
        {
            self.select_track(id);
        }
    }

    fn meter(&self, target: Target) -> Meter {
        match target {
            Target::Master => self.view.master_meter,
            Target::Track(id) | Target::Bus(id) => {
                self.view.track_meters.get(&id).copied().unwrap_or_default()
            }
        }
    }

    fn make_change(&self, target: Target, control: Control, value: i16) -> MixChange {
        MixChange {
            epoch: self.view.project_epoch,
            target,
            control,
            value,
        }
    }

    fn commit_mixer(&mut self, change: MixChange) {
        let actions = self.actions_in_flight;
        self.send(Action::CommitMix(change));
        if self.actions_in_flight > actions {
            self.mixer_ui.pending = Some(change);
        } else {
            self.mixer_ui.pending = None;
            let _ = self.backend.send.send(Action::PreviewMix(None));
        }
        self.mixer_ui.gesture = None;
    }

    /// Commit a released fader or knob drag. While another action is in flight the commit
    /// waits and is sent as soon as the session is idle, so a release is never dropped.
    fn release_mixer(&mut self, change: MixChange) {
        self.mixer_ui.gesture = None;
        self.mixer_ui.pending = Some(change);
        self.mixer_ui.deferred = true;
        self.flush_mix_commit();
    }

    fn flush_mix_commit(&mut self) {
        let Some(change) = self.mixer_ui.pending.filter(|_| self.mixer_ui.deferred) else {
            return;
        };
        if self.busy_since.is_some() {
            return;
        }
        self.mixer_ui.deferred = false;
        self.commit_mixer(change);
    }

    pub(super) fn run_mixer_command(&mut self, command: Command, target: Target) {
        if command == Command::ResetMixerClip {
            self.send(Action::ResetMeter(self.view.project_epoch, target));
            return;
        }
        let control = if command == Command::MixerMute {
            Control::Mute
        } else {
            Control::Solo
        };
        if target.accepts(control)
            && let Ok(channel) = self.view.project.mix(target)
        {
            self.commit_mixer(self.make_change(target, control, 1 - channel.get(control)));
        }
    }

    /// T41: commits a released paint gesture as one undo step.
    pub(super) fn finish_paint(&mut self, ctx: &egui::Context) {
        // A paint may run in the main window or in the detached lower panel (T41 S2).
        let down = |id| ctx.input_for(id, |input| input.pointer.primary_down());
        if down(egui::ViewportId::ROOT) || down(crate::panel_viewport()) {
            return;
        }
        let Some(paint) = self.mixer_ui.paint.borrow_mut().take() else {
            return;
        };
        let changes = paint
            .targets
            .iter()
            .filter(|target| target.accepts(paint.control))
            .map(|&target| self.make_change(target, paint.control, paint.value))
            .collect::<Vec<_>>();
        if !changes.is_empty() {
            self.send(Action::CommitMixBatch(changes));
        }
    }

    pub(super) fn cancel_mix_gesture(&mut self) {
        if self.mixer_ui.gesture.take().is_some() {
            let _ = self.backend.send.send(Action::PreviewMix(None));
        }
        if let Some(gesture) = self.mixer_ui.send_gesture.take() {
            let _ = self.backend.send.send(Action::Send {
                epoch: gesture.epoch,
                track: gesture.track,
                edit: SendEdit::CancelPreview,
            });
        }
    }

    /// Send a released send level. While another action is in flight the commit waits and is
    /// sent as soon as the session is idle, so a release is never dropped.
    fn commit_send(&mut self, commit: SendCommit) {
        self.mixer_ui.send_gesture = None;
        self.mixer_ui.send_pending = Some(commit);
        self.mixer_ui.send_deferred = true;
        self.flush_send_commit();
    }

    fn flush_send_commit(&mut self) {
        let Some(commit) = self
            .mixer_ui
            .send_pending
            .filter(|_| self.mixer_ui.send_deferred)
        else {
            return;
        };
        if self.busy_since.is_some() {
            return;
        }
        let actions = self.actions_in_flight;
        self.send(Action::Send {
            epoch: commit.epoch,
            track: commit.track,
            edit: SendEdit::CommitLevel {
                id: commit.id,
                level: commit.level,
            },
        });
        self.mixer_ui.send_deferred = false;
        if self.actions_in_flight == actions {
            // The session is unavailable; drop the preview rather than leave it applied.
            self.mixer_ui.send_pending = None;
            let _ = self.backend.send.send(Action::Send {
                epoch: commit.epoch,
                track: commit.track,
                edit: SendEdit::CancelPreview,
            });
        }
    }

    fn adjust_send(&mut self, track: u64, id: u64, adjustment: controls::Adjustment) {
        let epoch = self.view.project_epoch;
        match adjustment {
            controls::Adjustment::Commit(level) => self.commit_send(SendCommit {
                epoch,
                track,
                id,
                level,
            }),
            controls::Adjustment::Drag { origin, value } => {
                let previous = self
                    .mixer_ui
                    .send_gesture
                    .filter(|gesture| gesture.track == track && gesture.id == id);
                if previous.is_none() {
                    // Starting a drag on another send ends any earlier preview.
                    self.cancel_mix_gesture();
                }
                if previous.is_none_or(|gesture| gesture.level != value) {
                    let _ = self.backend.send.send(Action::Send {
                        epoch,
                        track,
                        edit: SendEdit::PreviewLevel { id, level: value },
                    });
                }
                self.mixer_ui.send_gesture = Some(SendGesture {
                    epoch,
                    track,
                    id,
                    origin,
                    level: value,
                });
            }
        }
    }

    pub(super) fn mixer_logic(&mut self, ctx: &egui::Context) {
        let cancel = self.confirm.is_some()
            || self.file.is_some()
            || (self.mixer_ui.gesture.is_some() || self.mixer_ui.send_gesture.is_some())
                && (ctx.input_mut(|input| input.consume_key(Modifiers::NONE, Key::Escape))
                    || !ctx.input(|input| input.focused));
        if (self.mixer_ui.gesture.is_some() || self.mixer_ui.send_gesture.is_some()) && cancel {
            self.cancel_mix_gesture();
        }
        self.flush_mix_commit();
        self.flush_send_commit();
    }

    pub(super) fn mixer_controls_enabled(&self) -> bool {
        self.busy_since.is_none() && self.confirm.is_none() && self.file.is_none()
    }

    /// The insert rows every strip reserves, so strips line up (shared by the mixer and the
    /// selected-track strip).
    fn update_insert_rows(&mut self) {
        let effects = self
            .view
            .project
            .tracks
            .iter()
            .map(|track| track.inserts.len())
            .chain([self.view.project.master_inserts.len()])
            .max()
            .unwrap_or(0)
            .min(2);
        self.mixer_ui.visible_insert_rows =
            1 + effects + usize::from(!self.view.project.tracks.is_empty());
    }

    /// T41: the selected track's channel strip in the left column, below the inspector. It is
    /// the mixer's own strip, so every control behaves as it does in the mixer.
    /// T41 round 2, as in Logic: the selected track's strip and, beside it, the strip of its
    /// output destination (its bus, else Master). Both are the mixer's own strips.
    pub(super) fn selected_strips(&mut self, ui: &mut egui::Ui) {
        let Some(track) = self.view.track().cloned() else {
            crate::primitives::text::caption(ui, "No track selected");
            return;
        };
        self.update_insert_rows();
        let enabled = self.mixer_controls_enabled();
        let destination = track
            .output
            .and_then(|id| self.view.project.tracks.iter().find(|bus| bus.id == id))
            .cloned();
        let event = ui
            .horizontal_top(|ui| {
                ui.spacing_mut().item_spacing.x = MIX_GAP;
                ui.add_space(MIX_GAP);
                // The selected track's strip draws no selection edge: it is always selected.
                let (_, mut event, _) = self.mixer_track(ui, &track, None, None);
                let (_, output, _) = match &destination {
                    Some(bus) => self.mixer_track(ui, bus, None, None),
                    None => self.master_strip(ui, None, None),
                };
                event = output.or(event);
                event
            })
            .inner;
        self.finish_mixer_frame(ui, event, None, enabled);
    }

    fn master_strip(
        &self,
        ui: &mut egui::Ui,
        selected: Option<Target>,
        selection: Option<Target>,
    ) -> (egui::Response, Option<Event>, bool) {
        let target = Target::Master;
        let channel = Channel {
            level: self.view.project.master,
            ..Default::default()
        };
        self.mixer_strip(
            ui,
            Strip {
                target,
                name: "Master",
                channel,
                selected: selected == Some(target),
                focus: selection == Some(target),
                kind: TrackKind::Instrument,
                sends: &[],
                output: None,
                inputs: 0,
                colour: theme::PEACOCK,
            },
        )
    }

    /// The mixer in the lower panel (T41 round 3): no title and no "+ Bus" (S3, S4; buses are
    /// created from New Tracks… and Add Bus), the panel controls at the right end of its tool
    /// row (S2), and an empty state while the project has no tracks (S9). Returns a pressed
    /// panel control.
    pub(super) fn show_mixer(
        &mut self,
        ui: &mut egui::Ui,
    ) -> Option<crate::primitives::panel_controls::PanelControl> {
        self.update_insert_rows();
        let enabled = self.mixer_controls_enabled();
        let selected = self.mixer_selection();
        let mut event = None;
        let mut selected_strip = None;
        let (row, _) = ui.allocate_exact_size(
            egui::vec2(ui.available_width(), crate::theme::TOOL_TARGET),
            egui::Sense::hover(),
        );
        let control =
            crate::primitives::panel_controls::at_right(ui, row, self.panel, self.keyboard_mode);
        ui.add_space(4.0);
        let empty_height = (ui.available_height() - 8.0).max(160.0);
        let selection = if enabled {
            self.mixer_ui.focus.take()
        } else {
            None
        };
        let reveal = self.mixer_ui.reveal.take();
        let tracks: Vec<_> = self.view.project.tracks.iter().collect();
        let (instruments, buses): (Vec<_>, Vec<_>) =
            tracks.into_iter().partition(|track| track.is_source());
        egui::ScrollArea::vertical()
            .id_salt("mixer-vertical")
            .auto_shrink([false, true])
            .show(ui, |ui| {
                ui.horizontal_top(|ui| {
                    ui.spacing_mut().item_spacing.x = MIX_GAP;
                    let available = ui.available_width();
                    let bus_width = if buses.is_empty() {
                        0.0
                    } else {
                        (buses.len() as f32 * (MIX_CHANNEL + MIX_GAP))
                            .min((available * 0.4).max(MIX_CHANNEL))
                    };
                    let gaps = if buses.is_empty() {
                        MIX_GAP
                    } else {
                        2.0 * MIX_GAP
                    };
                    let bank_width = (available - bus_width - MIX_CHANNEL - gaps).max(1.0);
                    ui.allocate_ui_with_layout(
                        egui::vec2(bank_width, 0.0),
                        egui::Layout::top_down(egui::Align::Min),
                        |ui| {
                            ui.set_max_width(bank_width);
                            ui.spacing_mut().scroll = egui::style::ScrollStyle::solid();
                            ui.spacing_mut().scroll.foreground_color = true;
                            let scroll_bar = if instruments.len() as f32 * (MIX_CHANNEL + MIX_GAP)
                                > bank_width
                            {
                                egui::scroll_area::ScrollBarVisibility::AlwaysVisible
                            } else {
                                egui::scroll_area::ScrollBarVisibility::AlwaysHidden
                            };
                            egui::ScrollArea::horizontal()
                                .id_salt("mixer-bank")
                                .auto_shrink([false, true])
                                .max_width(bank_width)
                                .scroll_bar_visibility(scroll_bar)
                                .show(ui, |ui| {
                                    ui.horizontal_top(|ui| {
                                        ui.spacing_mut().item_spacing.x = MIX_GAP;
                                        if instruments.is_empty() && buses.is_empty() {
                                            crate::primitives::empty_state::fill(
                                                ui,
                                                empty_height.min(480.0),
                                                crate::primitives::icons::Icon::Faders,
                                                "No tracks yet.",
                                            );
                                        }
                                        for track in &instruments {
                                            let target = if track.is_bus() {
                                                Target::Bus(track.id)
                                            } else {
                                                Target::Track(track.id)
                                            };
                                            let (response, result, clicked) =
                                                self.mixer_track(ui, track, selected, selection);
                                            if clicked {
                                                selected_strip = Some(target);
                                            }
                                            if selection == Some(target) || reveal == Some(track.id)
                                            {
                                                response.scroll_to_me(Some(egui::Align::Center));
                                            }
                                            event = result.or(event.take());
                                        }
                                    });
                                });
                        },
                    );
                    if !buses.is_empty() {
                        ui.allocate_ui_with_layout(
                            egui::vec2(bus_width, 0.0),
                            egui::Layout::top_down(egui::Align::Min),
                            |ui| {
                                ui.set_max_width(bus_width);
                                ui.spacing_mut().scroll = egui::style::ScrollStyle::solid();
                                ui.spacing_mut().scroll.foreground_color = true;
                                let scroll_bar =
                                    if buses.len() as f32 * (MIX_CHANNEL + MIX_GAP) > bus_width {
                                        egui::scroll_area::ScrollBarVisibility::AlwaysVisible
                                    } else {
                                        egui::scroll_area::ScrollBarVisibility::AlwaysHidden
                                    };
                                egui::ScrollArea::horizontal()
                                    .id_salt("mixer-buses")
                                    .auto_shrink([false, true])
                                    .max_width(bus_width)
                                    .scroll_bar_visibility(scroll_bar)
                                    .show(ui, |ui| {
                                        ui.horizontal_top(|ui| {
                                            ui.spacing_mut().item_spacing.x = MIX_GAP;
                                            for track in &buses {
                                                let (response, result, clicked) = self
                                                    .mixer_track(ui, track, selected, selection);
                                                if clicked {
                                                    selected_strip = Some(Target::Bus(track.id));
                                                }
                                                if selection == Some(Target::Bus(track.id))
                                                    || reveal == Some(track.id)
                                                {
                                                    response
                                                        .scroll_to_me(Some(egui::Align::Center));
                                                }
                                                event = result.or(event.take());
                                            }
                                        });
                                    });
                            },
                        );
                    }
                    let target = Target::Master;
                    let (_, result, clicked) = self.master_strip(ui, selected, selection);
                    if clicked {
                        selected_strip = Some(target);
                    }
                    event = result.or(event.take());
                });
                if !self.status.is_empty() {
                    controls::small_label(ui, &self.status);
                }
            });
        self.finish_mixer_frame(ui, event, selected_strip, enabled);
        control
    }

    /// Applies a strip frame's selection and event, commits released drags and shows the
    /// effect picker.
    fn finish_mixer_frame(
        &mut self,
        ui: &mut egui::Ui,
        event: Option<Event>,
        selected_strip: Option<Target>,
        enabled: bool,
    ) {
        if enabled && let Some(target) = selected_strip {
            self.select_mixer(target);
        }
        match event {
            Some(event) if enabled => self.mixer_event(event, ui.ctx()),
            _ => {
                if !ui.input(|input| input.pointer.primary_down()) {
                    // A send drag released without a commit event (for example while the
                    // strip was disabled) still commits its last previewed level.
                    if let Some(gesture) = self.mixer_ui.send_gesture.take() {
                        self.commit_send(SendCommit {
                            epoch: gesture.epoch,
                            track: gesture.track,
                            id: gesture.id,
                            level: gesture.level,
                        });
                    }
                    // Likewise a fader or knob drag commits its last previewed value.
                    if let Some((change, _)) = self.mixer_ui.gesture.take() {
                        self.release_mixer(change);
                    }
                }
            }
        }
        self.show_effect_picker(ui.ctx());
    }

    fn mixer_event(&mut self, event: Event, ctx: &egui::Context) {
        match event {
            Event::FocusInsert(target, id) => {
                self.mixer_ui.insert_focus = Some((target, id));
            }
            Event::FocusInstrument(id) => {
                self.mixer_ui.instrument_focus = Some(id);
            }
            Event::Instrument(command, id) => {
                self.mixer_ui.instrument_focus = Some(id);
                self.run_instrument_command(command, id, ctx);
            }
            Event::Insert(command, target, id) => {
                self.run_insert_command(command, target, id, ctx);
            }
            Event::DropInsert(target, id, before) => {
                self.send_insert(target, InsertAction::Move { id, before });
            }
            Event::SendAdd { track, target } => {
                self.send(Action::Send {
                    epoch: self.view.project_epoch,
                    track,
                    edit: SendEdit::Add { target },
                });
            }
            Event::SendNewBus { track } => {
                self.send(Action::AddBusSend { track });
            }
            Event::SendRemove { track, id } => {
                self.send(Action::Send {
                    epoch: self.view.project_epoch,
                    track,
                    edit: SendEdit::Remove { id },
                });
            }
            Event::SendPre { track, id, pre } => {
                self.send(Action::Send {
                    epoch: self.view.project_epoch,
                    track,
                    edit: SendEdit::SetPre { id, pre },
                });
            }
            Event::SendEnabled { track, id, enabled } => {
                self.send(Action::Send {
                    epoch: self.view.project_epoch,
                    track,
                    edit: SendEdit::SetEnabled { id, enabled },
                });
            }
            Event::SendTarget { track, id, target } => {
                self.send(Action::Send {
                    epoch: self.view.project_epoch,
                    track,
                    edit: SendEdit::SetTarget { id, target },
                });
            }
            Event::SendAdjust {
                track,
                id,
                adjustment,
            } => {
                self.adjust_send(track, id, adjustment);
                ctx.request_repaint();
            }
            Event::Output { track, output } => {
                self.send(Action::SetOutput {
                    epoch: self.view.project_epoch,
                    track,
                    output,
                });
            }
            Event::NewBus { track } => {
                self.send(Action::AddBus {
                    assign: Some(track),
                });
            }
            Event::Focus(target) => self.focus_mixer(target),
            Event::Command(command, target) => self.run_mixer_command(command, target),
            Event::Adjust(target, control, controls::Adjustment::Commit(value)) => {
                self.release_mixer(self.make_change(target, control, value));
            }
            Event::Adjust(target, control, controls::Adjustment::Drag { origin, value }) => {
                let change = self.make_change(target, control, value);
                if self.mixer_ui.gesture.is_none_or(|(previous, _)| {
                    previous.value != value
                        || previous.control != control
                        || previous.target != target
                }) {
                    let _ = self.backend.send.send(Action::PreviewMix(Some(change)));
                }
                self.mixer_ui.gesture = Some((change, origin));
                ctx.request_repaint();
            }
        }
    }

    fn mixer_strip(
        &self,
        ui: &mut egui::Ui,
        strip: Strip,
    ) -> (egui::Response, Option<Event>, bool) {
        let Strip {
            target,
            name,
            channel,
            selected,
            focus,
            kind,
            sends,
            output,
            inputs,
            colour,
        } = strip;
        let mut event = None;
        let mut footer_hovered = false;
        let enabled = self.mixer_controls_enabled();
        let master = target == Target::Master;
        let bus = kind.is_bus();
        let track_id = target.id();
        let meter = self.meter(target);
        let shortcut = |command| self.keymap.text(ui.ctx(), command);
        let shortcuts = [
            Command::MixerMute,
            Command::MixerSolo,
            Command::ResetMixerClip,
        ]
        .map(shortcut);
        let frame = ui
            // Positional, not per target: the drawer swaps one track's strip for another in
            // place, and egui's debug build flags a widget whose ID changes at the same rect.
            .push_id(ui.next_auto_id(), |ui| {
                controls::strip(ui, selected, |ui| {
                    ui.add_enabled_ui(enabled, |ui| {
                        let knob = |ui: &mut egui::Ui, control: Control| {
                            ui.vertical_centered(|ui| {
                                controls::small_label(ui, control.label());
                                let (value, adjustment) =
                                    self.mixer_ui.slider(ui, name, target, channel, control);
                                controls::small_label(ui, &controls::text_value(control, value));
                                adjustment
                            })
                            .inner
                        };
                        if master {
                            ui.scope_builder(egui::UiBuilder::new().invisible(), |ui| {
                                knob(ui, Control::Gain)
                            });
                        } else {
                            event = knob(ui, Control::Gain).or(event.take());
                        }
                        ui.add_space(MIX_GROUP - MIX_ROW);
                        event = self.mixer_inserts(ui, target, name).or(event.take());
                        ui.add_space(MIX_GROUP - MIX_ROW);
                        if master {
                            ui.allocate_space(egui::vec2(0.0, MIX_ROUTING_HEIGHT));
                            ui.add_space(MIX_GROUP - MIX_ROW);
                            event = knob(ui, Control::Pan).or(event.take());
                        } else {
                            let routing = ui
                                .allocate_ui_with_layout(
                                    egui::vec2(ui.available_width(), MIX_ROUTING_HEIGHT),
                                    egui::Layout::top_down(egui::Align::Min),
                                    |ui| {
                                        ui.set_min_height(MIX_ROUTING_HEIGHT);
                                        ui.set_max_height(MIX_ROUTING_HEIGHT);
                                        let routing = if bus {
                                            controls::small_label(ui, "Inputs");
                                            controls::small_label(ui, &format!("{inputs} sources"));
                                            None
                                        } else if let Some(track_id) = track_id {
                                            self.mixer_sends(ui, track_id, name, sends)
                                        } else {
                                            None
                                        };
                                        fill_height(ui, MIX_ROUTING_HEIGHT);
                                        routing
                                    },
                                )
                                .inner;
                            event = routing.or(event.take());
                            ui.add_space(MIX_GROUP - MIX_ROW);
                            ui.columns(2, |columns| {
                                event = knob(&mut columns[0], Control::Pan).or(event.take());
                                event = knob(&mut columns[1], Control::Width).or(event.take());
                            });
                        }
                        ui.add_space(MIX_GROUP - MIX_ROW);
                        let mut level = channel.level.fader;
                        ui.horizontal_top(|ui| {
                            let (value, adjustment) =
                                self.mixer_ui
                                    .slider(ui, name, target, channel, Control::Fader);
                            level = value;
                            event = adjustment.or(event.take());
                            controls::scale(ui);
                            if controls::strip_meter(ui, name, meter, &shortcuts[2])
                                && meter.clipped
                            {
                                event = Some(Event::Command(Command::ResetMixerClip, target));
                            }
                        });
                        ui.vertical_centered(|ui| {
                            controls::small_label(ui, &controls::text_value(Control::Fader, level))
                        });
                        ui.add_space(MIX_GROUP - MIX_ROW);
                        if master {
                            ui.allocate_space(egui::vec2(0.0, controls::lamp_height(ui)));
                        } else {
                            ui.horizontal(|ui| {
                                for (index, (control, label, command, active)) in [
                                    (Control::Mute, "M", Command::MixerMute, channel.mute),
                                    (Control::Solo, "S", Command::MixerSolo, channel.solo),
                                ]
                                .into_iter()
                                .enumerate()
                                {
                                    let mut hint = format!("{} {name}", control.label());
                                    if !shortcuts[index].is_empty() {
                                        hint.push_str(&format!(" ({})", shortcuts[index]));
                                    }
                                    let shown = self.mixer_ui.painted(target, control, active);
                                    let response = controls::lamp(
                                        ui,
                                        label,
                                        &hint,
                                        control == Control::Solo,
                                        shown,
                                        enabled,
                                    );
                                    if self
                                        .mixer_ui
                                        .paint_lamp(ui, &response, target, control, shown)
                                    {
                                        event = Some(Event::Command(command, target));
                                    }
                                }
                            });
                        }
                        ui.add_space(MIX_GROUP - MIX_ROW);
                        let output = ui
                            .allocate_ui_with_layout(
                                egui::vec2(ui.available_width(), 36.0),
                                egui::Layout::top_down(egui::Align::Min),
                                |ui| {
                                    ui.set_min_height(MIX_OUTPUT_HEIGHT);
                                    ui.set_max_height(MIX_OUTPUT_HEIGHT);
                                    let output = if let Some(track_id) =
                                        track_id.filter(|_| !master && !bus)
                                    {
                                        self.output_menu(ui, track_id, output)
                                    } else if bus {
                                        controls::small_label(ui, "Output");
                                        let _ =
                                            output_button(ui, "Master", "Buses output to Master");
                                        None
                                    } else {
                                        controls::small_label(ui, "Output");
                                        let _ = output_button(
                                            ui,
                                            "Device",
                                            "Master outputs to the audio device",
                                        );
                                        None
                                    };
                                    fill_height(ui, MIX_OUTPUT_HEIGHT);
                                    output
                                },
                            )
                            .inner;
                        event = output.or(event.take());
                        let response = controls::footer(
                            ui,
                            name,
                            colour,
                            &format!("{name} — click to select"),
                        );
                        footer_hovered = response.contains_pointer();
                        if focus {
                            response.request_focus();
                        }
                        if response.clicked() {
                            event = Some(Event::Focus(target));
                        }
                        if response.has_focus() {
                            let move_forward = ui.input_mut(|input| {
                                if input.consume_key(Modifiers::NONE, Key::ArrowRight) {
                                    Some(true)
                                } else if input.consume_key(Modifiers::NONE, Key::ArrowLeft) {
                                    Some(false)
                                } else {
                                    None
                                }
                            });
                            if let Some(next) = move_forward
                                .and_then(|forward| self.mixer_neighbor_from(target, forward))
                            {
                                event = Some(Event::Focus(next));
                            }
                        }
                    });
                })
            })
            .inner;
        let pressed = ui.input(|input| input.pointer.primary_pressed());
        let select = pressed && !footer_hovered && ui.rect_contains_pointer(frame.rect);
        (frame, event, select)
    }

    fn mixer_sends(
        &self,
        ui: &mut egui::Ui,
        track: u64,
        name: &str,
        sends: &[Send],
    ) -> Option<Event> {
        let mut event = None;
        controls::small_label(ui, "Sends");
        egui::ScrollArea::vertical()
            .id_salt("send-list")
            .max_height(58.0)
            .auto_shrink([false, true])
            .show(ui, |ui| {
                // Positional IDs: a row keeps its ID when another track's sends replace these,
                // so egui's debug check never flags the swap as a changed widget.
                for (row, send) in sends.iter().enumerate() {
                    ui.push_id(row, |ui| {
                        let row = ui.horizontal(|ui| {
                            ui.spacing_mut().item_spacing.x = 0.5;
                            ui.spacing_mut().button_padding.x = 1.0;
                            let destination = self
                                .view
                                .project
                                .bus(send.target)
                                .map_or("Missing", |bus| bus.name.as_str());
                            let tap = crate::primitives::tap_button::tap_button(
                                ui,
                                destination,
                                send.pre,
                                crate::primitives::tap_button::NARROW,
                                MIX_SEND_ROW,
                                true,
                            );
                            if tap.clicked() {
                                event = Some(Event::SendPre {
                                    track,
                                    id: send.id,
                                    pre: !send.pre,
                                });
                            }
                            let destination_button = controls::field_button(
                                ui,
                                destination,
                                theme::text::TINY,
                                [MIX_SEND_DESTINATION, MIX_SEND_ROW],
                                &format!("Send to {destination}"),
                            );
                            menu::show(menu::under(&destination_button), |ui| {
                                for bus in
                                    self.view.project.tracks.iter().filter(|bus| bus.is_bus())
                                {
                                    let used = sends
                                        .iter()
                                        .any(|other| other.id != send.id && other.target == bus.id);
                                    if inserts::menu_item(ui, &bus.name, !used) {
                                        event = Some(Event::SendTarget {
                                            track,
                                            id: send.id,
                                            target: bus.id,
                                        });
                                    }
                                }
                            });
                            let drag_start = self
                                .mixer_ui
                                .send_gesture
                                .filter(|gesture| gesture.track == track && gesture.id == send.id)
                                .map(|gesture| gesture.origin);
                            let adjustment = controls::Slider {
                                control: Control::Send,
                                value: self.mixer_ui.send_level(track, send),
                                drag_start,
                                name,
                                master: false,
                                compact: true,
                            }
                            .show(ui);
                            if let Some(adjustment) = adjustment {
                                event = Some(Event::SendAdjust {
                                    track,
                                    id: send.id,
                                    adjustment,
                                });
                            }
                            let bypass = format!(
                                "{name}, {} Send to {destination}",
                                if send.enabled { "Bypass" } else { "Enable" }
                            );
                            if inserts::bypass(ui, 14.0, MIX_SEND_ROW, &bypass, send.enabled, true)
                            {
                                event = Some(Event::SendEnabled {
                                    track,
                                    id: send.id,
                                    enabled: !send.enabled,
                                });
                            }
                        });
                        menu::show(menu::context(&row.response), |ui| {
                            if inserts::menu_item(ui, "Remove Send", true) {
                                event = Some(Event::SendRemove { track, id: send.id });
                            }
                        });
                    });
                }
            });
        let add = inserts::append_send(ui, name);
        menu::show(menu::under(&add), |ui| {
            if inserts::menu_item(ui, "New Bus Send…", true) {
                event = Some(Event::SendNewBus { track });
            }
            menu::separator(ui);
            let buses: Vec<_> = self
                .view
                .project
                .tracks
                .iter()
                .filter(|track| track.is_bus())
                .collect();
            if buses.is_empty() {
                inserts::menu_item(ui, "No buses yet", false);
            }
            for bus in buses {
                let used = sends.iter().any(|send| send.target == bus.id);
                if inserts::menu_item(ui, &bus.name, !used) {
                    event = Some(Event::SendAdd {
                        track,
                        target: bus.id,
                    });
                }
            }
        });
        event
    }

    fn output_menu(&self, ui: &mut egui::Ui, track: u64, output: Option<u64>) -> Option<Event> {
        let mut event = None;
        controls::small_label(ui, "Output");
        let label = output
            .and_then(|id| self.view.project.bus(id))
            .map_or("Master", |bus| bus.name.as_str());
        let button = output_button(ui, label, &format!("Output: {label}"));
        menu::show(menu::under(&button), |ui| {
            if menu::Item::new("Master").ticked(output.is_none()).show(ui) {
                event = Some(Event::Output {
                    track,
                    output: None,
                });
            }
            for bus in self
                .view
                .project
                .tracks
                .iter()
                .filter(|track| track.is_bus())
            {
                if menu::Item::new(&bus.name)
                    .ticked(output == Some(bus.id))
                    .show(ui)
                {
                    event = Some(Event::Output {
                        track,
                        output: Some(bus.id),
                    });
                }
            }
            menu::separator(ui);
            if inserts::menu_item(ui, "New Bus…", true) {
                event = Some(Event::NewBus { track });
            }
        });
        event
    }

    fn mixer_track(
        &self,
        ui: &mut egui::Ui,
        track: &clef_model::project::Track,
        selected: Option<Target>,
        selection: Option<Target>,
    ) -> (egui::Response, Option<Event>, bool) {
        let target = if track.is_bus() {
            Target::Bus(track.id)
        } else {
            Target::Track(track.id)
        };
        self.mixer_strip(
            ui,
            Strip {
                target,
                name: &track.name,
                channel: track.mix,
                selected: selected == Some(target),
                focus: selection == Some(target),
                kind: track.kind,
                sends: &track.sends,
                output: track.output,
                inputs: self.view.project.has_sources(track.id),
                colour: if track.is_bus() {
                    theme::PEACOCK
                } else {
                    theme::track_colour(track.colour())
                },
            },
        )
    }

    pub(super) fn insert_command_available(&self, command: Command) -> bool {
        self.mixer_ui.open
            && self.mixer_ui.effect_picker.is_none()
            && if command == Command::InsertAdd {
                self.mixer_selection().is_some()
            } else {
                self.mixer_ui
                    .insert_focus
                    .is_some_and(|(target, id)| self.insert_command_enabled(command, target, id))
            }
    }

    pub(super) fn dispatch_insert(&mut self, command: Command, ctx: &egui::Context) {
        if command == Command::InsertAdd {
            if let Some(target) = self.mixer_selection() {
                self.run_insert_command(command, target, None, ctx);
            }
        } else if let Some((target, id)) = self.mixer_ui.insert_focus {
            self.run_insert_command(command, target, Some(id), ctx);
        }
    }

    fn instrument_target(&self) -> Option<u64> {
        self.mixer_ui.instrument_focus.or_else(|| {
            self.mixer_selection().and_then(|target| match target {
                Target::Track(id) => Some(id),
                Target::Bus(_) | Target::Master => None,
            })
        })
    }

    pub(super) fn instrument_command_available(&self, command: Command) -> bool {
        if !self.mixer_ui.open || self.mixer_ui.effect_picker.is_some() {
            return false;
        }
        let Some(id) = self.instrument_target() else {
            return false;
        };
        let Some(track) = self.view.project.tracks.iter().find(|track| track.id == id) else {
            return false;
        };
        match command {
            Command::InstrumentBypass => track.plugin.is_some() && !track.instrument_offline,
            Command::InstrumentOffline => track.plugin.is_some(),
            _ => false,
        }
    }

    pub(super) fn dispatch_instrument(&mut self, command: Command, ctx: &egui::Context) {
        if let Some(id) = self.instrument_target() {
            self.run_instrument_command(command, id, ctx);
        }
    }

    fn run_instrument_command(&mut self, command: Command, id: u64, ctx: &egui::Context) {
        let Some(track) = self
            .view
            .project
            .tracks
            .iter()
            .find(|track| track.id == id)
            .cloned()
        else {
            return;
        };
        let has_plugin = track.plugin.is_some();
        let offline = track.instrument_offline;
        match command {
            Command::Instrument if !offline => {
                self.select_track(id);
                self.picker_open = true;
                if self.catalog.plugins.is_empty() {
                    self.scan(ctx.clone());
                }
            }
            Command::Editor if has_plugin && !offline => {
                self.send(Action::Editor(id, true));
            }
            Command::InstrumentBypass if has_plugin && !offline => {
                self.send(Action::InstrumentBypass {
                    epoch: self.view.project_epoch,
                    id,
                    bypassed: !track.instrument_bypassed,
                });
            }
            Command::InstrumentOffline if has_plugin => {
                self.send(Action::InstrumentOffline {
                    epoch: self.view.project_epoch,
                    id,
                    offline: !offline,
                });
            }
            _ => {}
        }
    }

    fn send_insert(&mut self, target: Target, action: InsertAction) {
        self.send(Action::Insert(self.view.project_epoch, target, action));
    }

    fn insert_command_enabled(&self, command: Command, target: Target, id: u64) -> bool {
        let Some(chain) = self.view.project.inserts(target) else {
            return false;
        };
        let Some(index) = chain.iter().position(|slot| slot.id == id) else {
            return false;
        };
        match command {
            Command::InsertOpen | Command::InsertBypass => self
                .view
                .inserts
                .get(&id)
                .is_none_or(|view| !view.missing && view.error.is_empty()),
            Command::InsertMoveUp => index > 0,
            Command::InsertMoveDown => index + 1 < chain.len(),
            Command::InsertAfter | Command::InsertReplace | Command::InsertRemove => true,
            _ => false,
        }
    }

    fn run_insert_command(
        &mut self,
        command: Command,
        target: Target,
        id: Option<u64>,
        ctx: &egui::Context,
    ) {
        let Some(chain) = self.view.project.inserts(target) else {
            return;
        };
        let choice = match command {
            Command::InsertAdd => Some(EffectChoice::AddBefore(id)),
            Command::InsertReplace => id
                .filter(|id| self.insert_command_enabled(command, target, *id))
                .map(EffectChoice::Replace),
            _ => None,
        };
        if let Some(choice) = choice {
            self.mixer_ui.effect_picker = Some((target, choice));
            self.mixer_ui.effect_search.clear();
            if self.catalog.effects.is_empty() {
                self.scan(ctx.clone());
            }
            return;
        }
        let Some(id) = id.filter(|id| self.insert_command_enabled(command, target, *id)) else {
            return;
        };
        self.mixer_ui.insert_focus = Some((target, id));
        let index = chain
            .iter()
            .position(|slot| slot.id == id)
            .expect("available insert");
        let action = match command {
            Command::InsertAfter => {
                let before = chain.get(index + 1).map(|slot| slot.id);
                self.run_insert_command(Command::InsertAdd, target, before, ctx);
                return;
            }
            Command::InsertOpen => InsertAction::Editor(id),
            Command::InsertBypass => InsertAction::Bypass(id),
            Command::InsertRemove => InsertAction::Remove(id),
            Command::InsertMoveUp => InsertAction::Move {
                id,
                before: Some(chain[index - 1].id),
            },
            Command::InsertMoveDown => InsertAction::Move {
                id,
                before: chain.get(index + 2).map(|slot| slot.id),
            },
            _ => return,
        };
        self.send_insert(target, action);
    }

    fn show_effect_picker(&mut self, ctx: &egui::Context) {
        let Some((target, choice)) = self.mixer_ui.effect_picker else {
            return;
        };
        let entries = self
            .catalog
            .effects
            .iter()
            .enumerate()
            .map(|(index, plugin)| {
                let enabled = self.busy_since.is_none()
                    && !self
                        .view
                        .quarantine
                        .iter()
                        .any(|entry| crate::quarantine::same(&entry.plugin, plugin));
                (
                    index,
                    format!("{} · {}", plugin.name, plugin.format),
                    enabled,
                )
            });
        let (selected, scan, cancel) = inserts::picker(
            ctx,
            &mut self.mixer_ui.effect_search,
            self.scan_job.is_some(),
            entries,
        );
        if cancel || selected.is_some() {
            self.mixer_ui.effect_picker = None;
        }
        if scan {
            self.scan(ctx.clone());
        }
        if let Some(plugin) = selected
            .and_then(|index| self.catalog.effects.get(index))
            .cloned()
        {
            let action = match choice {
                EffectChoice::AddBefore(before) => InsertAction::Add { before, plugin },
                EffectChoice::Replace(id) => InsertAction::Replace { id, plugin },
            };
            self.send_insert(target, action);
        }
    }

    fn mixer_inserts(&self, ui: &mut egui::Ui, target: Target, name: &str) -> Option<Event> {
        let chain = self.view.project.inserts(target)?;
        let track = match target {
            Target::Track(id) => self.view.project.tracks.iter().find(|track| track.id == id),
            Target::Bus(_) | Target::Master => None,
        };
        let mut event = None;
        controls::small_label(ui, "Inserts");
        let height = inserts::SLOT_HEIGHT + inserts::GAP_HEIGHT;
        let rows = self.mixer_ui.visible_insert_rows.max(1);
        let reserved_vi = track.is_some() || !self.view.project.tracks.is_empty();
        let effects_rows = if reserved_vi {
            rows.saturating_sub(1).max(1)
        } else {
            rows
        };

        ui.allocate_ui_with_layout(
            egui::vec2(ui.available_width(), rows as f32 * height),
            egui::Layout::top_down(egui::Align::Min),
            |ui| {
                ui.set_min_size(egui::vec2(ui.available_width(), rows as f32 * height));
                ui.spacing_mut().item_spacing.y = 0.0;
                ui.spacing_mut().button_padding.y = 0.0;
                ui.spacing_mut().interact_size.y = inserts::SLOT_HEIGHT;
                // T14: an audio track's inserts start at the first effect (no Plugin slot).
                if let Some(track) = track.filter(|track| track.is_instrument()) {
                    self.instrument_slot(ui, track, name, &mut event);
                }
                // The strip's first row is the Plugin slot or, without one, the chain. Both
                // sit in a scope with the same ID, so the row keeps one ID when the drawer
                // swaps an instrument strip for an audio one (egui's debug build outlines a
                // rect whose every ID changed).
                let instrument = track.is_some_and(|track| track.is_instrument());
                ui.push_id(
                    if instrument {
                        "insert-chain"
                    } else {
                        INSERT_HEAD
                    },
                    |ui| {
                        egui::ScrollArea::vertical()
                            .id_salt("insert-chain")
                            .scroll_bar_visibility(
                                egui::scroll_area::ScrollBarVisibility::VisibleWhenNeeded,
                            )
                            .max_height(effects_rows as f32 * height)
                            .auto_shrink([false, false])
                            .show_rows(ui, height, chain.len() + 1, |ui, rows| {
                                ui.spacing_mut().item_spacing.y = 0.0;
                                for index in rows {
                                    let Some(slot) = chain.get(index) else {
                                        ui.add_space(inserts::GAP_HEIGHT);
                                        let append = inserts::append(ui, name);
                                        if append.clicked() {
                                            event = Some(Event::Insert(
                                                Command::InsertAdd,
                                                target,
                                                None,
                                            ));
                                        }
                                        if let Some(source) = append
                                            .dnd_release_payload::<DragInsert>()
                                            .filter(|s| s.0 == target)
                                        {
                                            event = Some(Event::DropInsert(target, source.1, None));
                                        }
                                        continue;
                                    };
                                    // Positional, like the strip: rows keep their IDs across tracks.
                                    ui.push_id(index, |ui| {
                                        if index > 0 {
                                            let gap = inserts::gap(
                                                ui,
                                                &format!(
                                                    "{name}, insert effect before {}",
                                                    slot.plugin.name
                                                ),
                                                self.mixer_ui.gallery_insert_focus == Some(slot.id),
                                            );
                                            if gap.clicked() {
                                                event = Some(Event::Insert(
                                                    Command::InsertAdd,
                                                    target,
                                                    Some(slot.id),
                                                ));
                                            }
                                            if let Some(source) = gap
                                                .dnd_release_payload::<DragInsert>()
                                                .filter(|s| s.0 == target)
                                            {
                                                event = Some(Event::DropInsert(
                                                    target,
                                                    source.1,
                                                    Some(slot.id),
                                                ));
                                            }
                                        } else {
                                            ui.add_space(inserts::GAP_HEIGHT);
                                        }
                                        let status = self.view.inserts.get(&slot.id);
                                        let (state, description) = if status
                                            .is_some_and(|status| status.missing)
                                        {
                                            (inserts::State::Missing, "Missing".to_owned())
                                        } else if let Some(error) = status
                                            .map(|status| status.error.as_str())
                                            .filter(|s| !s.is_empty())
                                        {
                                            (inserts::State::Failed, error.to_owned())
                                        } else if slot.bypassed {
                                            (inserts::State::Bypassed, "Bypassed".to_owned())
                                        } else if let Some(late) =
                                            status.and_then(|status| status.late)
                                        {
                                            (inserts::State::Late, inserts::late_description(late))
                                        } else {
                                            (
                                                inserts::State::Active,
                                                "Open original editor".to_owned(),
                                            )
                                        };
                                        let (response, activate, power) = inserts::slot(
                                            ui,
                                            &slot.plugin.name,
                                            name,
                                            "Effect",
                                            state,
                                            &description,
                                            f32::from(MIX_PADDING[1]),
                                        );
                                        response.dnd_set_drag_payload(DragInsert(target, slot.id));
                                        if response.has_focus()
                                            && self.mixer_ui.insert_focus != Some((target, slot.id))
                                            && event.is_none()
                                        {
                                            event = Some(Event::FocusInsert(target, slot.id));
                                        }
                                        if activate {
                                            event = Some(Event::Insert(
                                                Command::InsertOpen,
                                                target,
                                                Some(slot.id),
                                            ));
                                        }
                                        if power {
                                            event = Some(Event::Insert(
                                                Command::InsertBypass,
                                                target,
                                                Some(slot.id),
                                            ));
                                        }
                                        menu::show(menu::context(&response), |ui| {
                                            for (command, label) in [
                                                (Command::InsertOpen, "Open Effect Editor"),
                                                (Command::InsertReplace, "Replace Effect…"),
                                                (Command::InsertAfter, "Insert Effect After…"),
                                                (Command::InsertMoveUp, "Move Up"),
                                                (Command::InsertMoveDown, "Move Down"),
                                                (Command::InsertRemove, "Remove"),
                                            ] {
                                                if inserts::menu_item(
                                                    ui,
                                                    label,
                                                    self.insert_command_enabled(
                                                        command, target, slot.id,
                                                    ),
                                                ) {
                                                    event = Some(Event::Insert(
                                                        command,
                                                        target,
                                                        Some(slot.id),
                                                    ));
                                                }
                                            }
                                        });
                                    });
                                }
                            });
                    },
                );
                // A strip without a Plugin slot (audio track, bus, Master) keeps its row so
                // every strip's later sections line up.
                if reserved_vi && !track.is_some_and(|track| track.is_instrument()) {
                    ui.add_space(height);
                }
            },
        );
        event
    }

    fn instrument_slot(
        &self,
        ui: &mut egui::Ui,
        track: &clef_model::project::Track,
        name: &str,
        event: &mut Option<Event>,
    ) {
        let plugin = track.plugin.as_ref();
        let offline = track.instrument_offline;
        let bypassed = track.instrument_bypassed;
        let quarantine = plugin.is_some_and(|plugin| {
            self.view
                .quarantine
                .iter()
                .any(|entry| crate::quarantine::same(&entry.plugin, plugin))
        });
        let track_view = self.view.tracks.iter().find(|view| view.id == track.id);
        // The session checks bundle existence on its rescan cadence; frames do no file I/O.
        let missing = plugin.is_some() && track_view.is_some_and(|view| view.missing);
        let failed = track_view.is_some_and(|view| view.status == "Unavailable");
        let loading = track_view.is_some_and(|view| view.loading);
        let (state, description, ready) = if plugin.is_none() {
            (inserts::State::Empty, "Choose an instrument", false)
        } else if offline {
            (inserts::State::Offline, "Offline", false)
        } else if missing {
            (inserts::State::Missing, "Missing", false)
        } else if quarantine {
            (inserts::State::Failed, "Quarantined", false)
        } else if failed {
            (
                inserts::State::Failed,
                track_view.map_or("Instrument unavailable", |view| view.status.as_str()),
                false,
            )
        } else if bypassed {
            (inserts::State::Bypassed, "Bypassed", true)
        } else if loading {
            (inserts::State::Active, "Loading instrument…", true)
        } else {
            (inserts::State::Active, "Open instrument editor", true)
        };
        let display = plugin.map_or("No instrument", |plugin| plugin.name.as_str());
        ui.push_id(INSERT_HEAD, |ui| {
            ui.add_space(inserts::GAP_HEIGHT);
            let (response, activate, power) = inserts::slot(
                ui,
                display,
                name,
                "Plugin",
                state,
                description,
                f32::from(MIX_PADDING[1]),
            );
            if response.has_focus()
                && self.mixer_ui.instrument_focus != Some(track.id)
                && event.is_none()
            {
                *event = Some(Event::FocusInstrument(track.id));
            }
            if activate {
                *event = Some(Event::Instrument(
                    if plugin.is_some() && !offline && !missing && !quarantine && !failed {
                        Command::Editor
                    } else {
                        Command::Instrument
                    },
                    track.id,
                ));
            }
            if power {
                *event = Some(Event::Instrument(Command::InstrumentBypass, track.id));
            }
            menu::show(menu::context(&response), |ui| {
                if !offline {
                    if plugin.is_some() {
                        if inserts::menu_item(ui, "Open Instrument Editor", ready) {
                            *event = Some(Event::Instrument(Command::Editor, track.id));
                        }
                        if inserts::menu_item(ui, "Replace Instrument…", true) {
                            *event = Some(Event::Instrument(Command::Instrument, track.id));
                        }
                    } else if inserts::menu_item(ui, "Choose Instrument…", true) {
                        *event = Some(Event::Instrument(Command::Instrument, track.id));
                    }
                    if plugin.is_some() {
                        let label = if bypassed {
                            "Enable Instrument"
                        } else {
                            "Bypass Instrument"
                        };
                        if inserts::menu_item(ui, label, true) {
                            *event = Some(Event::Instrument(Command::InstrumentBypass, track.id));
                        }
                    }
                }
                if plugin.is_some() {
                    let label = if offline {
                        "Bring Instrument Online"
                    } else {
                        "Take Instrument Offline"
                    };
                    if inserts::menu_item(ui, label, true) {
                        *event = Some(Event::Instrument(Command::InstrumentOffline, track.id));
                    }
                }
            });
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use clef_model::{
        Plugin,
        project::{Insert, Project, Track},
    };
    use std::path::PathBuf;

    fn insert(id: u64, name: &str) -> Insert {
        Insert {
            id,
            plugin: Plugin {
                path: format!("/Fixtures/{name}.vst3").into(),
                id: format!("fixture-{id}"),
                name: name.into(),
                format: "VST3".into(),
            },
            bypassed: false,
            state: Default::default(),
        }
    }

    fn app_with_two_inserts() -> App {
        app_with_two_inserts_in(egui::Context::default())
    }

    fn app_with_two_inserts_in(ctx: egui::Context) -> App {
        let mut app = App::new(ctx, PathBuf::new());
        let mut project = Project::default();
        project.tracks.push(Track {
            midi_input: Default::default(),
            colour: None,
            id: 1,
            name: "Strings".into(),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            take_lanes: Default::default(),
            mix: Default::default(),
            automation: Default::default(),
            inserts: vec![insert(2, "Tape EQ"), insert(3, "Stereo Delay")],
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        });
        project.next_id = 4;
        app.view.project = project;
        app.view.project_open = true;
        app.view.selected = Some(1);
        app.mixer_ui.open = true;
        // The mixer at full height without the drawer: the whole workspace (T41 S2).
        app.panel.full = true;
        app.left_drawer_hidden = true;
        app.catalog.effects = vec![insert(4, "Plate Reverb").plugin];
        app
    }

    #[test]
    fn a_strip_name_box_takes_the_track_colour() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts_in(ctx.clone());
        let colour = [0x12, 0x34, 0x56];
        app.view.project.tracks[0].colour = Some(colour);
        let output = ctx.run_ui(
            egui::RawInput {
                screen_rect: Some(egui::Rect::from_min_size(
                    egui::Pos2::ZERO,
                    egui::vec2(400.0, 1200.0),
                )),
                ..Default::default()
            },
            |ui| app.selected_strips(ui),
        );
        let name_boxes = |fill| {
            output
                .shapes
                .iter()
                .filter(|clipped| {
                    matches!(&clipped.shape, egui::Shape::Rect(rect)
                        if rect.fill == fill && rect.rect.height() >= 20.0)
                })
                .count()
        };
        assert_eq!(
            name_boxes(theme::track_colour(colour)),
            1,
            "the track's name box"
        );
    }

    #[test]
    fn a_fader_drag_survives_another_action_and_its_release_commits_when_idle() {
        let ctx = egui::Context::default();
        ctx.begin_pass(egui::RawInput {
            focused: true,
            ..Default::default()
        });
        let mut app = app_with_two_inserts();
        let target = Target::Track(1);
        let origin = controls::DragOrigin::at(0);
        let preview = app.make_change(target, Control::Fader, -300);
        app.mixer_ui.gesture = Some((preview, origin));

        // Another action starts during the drag: the drag is kept, not cancelled.
        app.send(Action::Rename(1, "Violins".into()));
        assert_eq!(app.actions_in_flight, 1);
        app.mixer_logic(&ctx);
        assert!(app.mixer_ui.gesture.is_some());
        app.actions_in_flight = 0;

        // The release waits while the action is in flight and shows the released value.
        let released = app.make_change(target, Control::Fader, -250);
        app.release_mixer(released);
        assert_eq!(app.actions_in_flight, 0);
        assert!(!app.mixer_ui.commit_pending());
        app.mixer_ui.acknowledge(false);
        assert!(
            app.mixer_ui
                .pending
                .is_some_and(|change| change.value == -250),
            "an unrelated reply keeps it"
        );

        // Once the session is idle the commit is sent exactly once.
        app.busy_since = None;
        app.mixer_logic(&ctx);
        assert_eq!(app.actions_in_flight, 1);
        assert!(app.mixer_ui.commit_pending());
        app.mixer_logic(&ctx);
        assert_eq!(app.actions_in_flight, 1);
        app.mixer_ui.acknowledge(false);
        assert!(app.mixer_ui.pending.is_none());

        // Escape still cancels a drag.
        app.actions_in_flight = 0;
        app.busy_since = None;
        app.mixer_ui.gesture = Some((preview, origin));
        app.cancel_mix_gesture();
        assert!(app.mixer_ui.gesture.is_none());
        assert_eq!(app.actions_in_flight, 0);
    }

    #[test]
    fn send_drags_preview_without_busy_state_and_the_release_always_commits() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts();
        let send = Send {
            id: 9,
            target: 8,
            level: -600,
            pre: false,
            enabled: true,
        };
        app.view.project.tracks[0].sends.push(send.clone());
        let drag = |value| controls::Adjustment::Drag {
            origin: controls::DragOrigin::at(-600),
            value,
        };
        for value in [-500, -400, -400, -300] {
            app.adjust_send(1, send.id, drag(value));
            assert_eq!(app.actions_in_flight, 0);
            assert!(app.busy_since.is_none() && app.mixer_controls_enabled());
        }
        assert_eq!(app.mixer_ui.send_level(1, &send), -300);

        // Another action is in flight when the drag is released: the commit waits for it.
        app.busy_since = Some(std::time::Instant::now());
        app.adjust_send(1, send.id, controls::Adjustment::Commit(-250));
        assert_eq!(app.actions_in_flight, 0);
        assert_eq!(app.mixer_ui.send_level(1, &send), -250);
        app.mixer_logic(&ctx);
        assert_eq!(app.actions_in_flight, 0);
        app.mixer_ui.acknowledge(false);
        assert_eq!(app.mixer_ui.send_level(1, &send), -250);
        app.busy_since = None;
        app.mixer_logic(&ctx);
        assert_eq!(app.actions_in_flight, 1);
        assert!(app.mixer_ui.commit_pending());
        assert_eq!(app.mixer_ui.send_level(1, &send), -250);
        app.mixer_ui.acknowledge(false);
        assert_eq!(app.mixer_ui.send_level(1, &send), send.level);

        // Escape cancels a drag; the session receives an unacknowledged cancel.
        app.actions_in_flight = 0;
        app.busy_since = None;
        app.adjust_send(1, send.id, drag(-200));
        app.cancel_mix_gesture();
        assert!(app.mixer_ui.send_gesture.is_none());
        assert_eq!(app.mixer_ui.send_level(1, &send), send.level);
        assert_eq!(app.actions_in_flight, 0);
    }

    #[test]
    fn send_bypass_and_enable_both_reach_the_session() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts();
        // Bypass (enabled: false) was dropped while its field shadowed the strip guard.
        for enabled in [false, true] {
            app.actions_in_flight = 0;
            app.busy_since = None;
            app.mixer_event(
                Event::SendEnabled {
                    track: 1,
                    id: 9,
                    enabled,
                },
                &ctx,
            );
            assert_eq!(app.actions_in_flight, 1, "enabled: {enabled}");
        }
    }

    #[test]
    fn insert_after_command_opens_the_picker_at_the_following_slot() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts();
        let target = Target::Track(1);
        app.mixer_ui.insert_focus = Some((target, 2));
        app.dispatch_insert(Command::InsertAfter, &ctx);
        assert_eq!(
            app.mixer_ui.effect_picker,
            Some((target, EffectChoice::AddBefore(Some(3))))
        );
    }

    #[test]
    fn insert_replace_command_targets_the_focused_slot() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts();
        let target = Target::Track(1);
        app.mixer_ui.insert_focus = Some((target, 2));
        assert!(app.insert_command_available(Command::InsertReplace));
        app.dispatch_insert(Command::InsertReplace, &ctx);
        assert_eq!(
            app.mixer_ui.effect_picker,
            Some((target, EffectChoice::Replace(2)))
        );
    }

    #[test]
    fn instrument_commands_need_an_online_instrument() {
        let mut app = app_with_two_inserts();
        let id = app.view.project.tracks[0].id;
        app.mixer_ui.instrument_focus = Some(id);
        assert!(!app.instrument_command_available(Command::InstrumentBypass));
        assert!(!app.instrument_command_available(Command::InstrumentOffline));
        app.view.project.tracks[0].plugin = Some(insert(4, "Instrument").plugin);
        assert!(app.instrument_command_available(Command::InstrumentBypass));
        assert!(app.instrument_command_available(Command::InstrumentOffline));
        app.view.project.tracks[0].instrument_offline = true;
        assert!(!app.instrument_command_available(Command::InstrumentBypass));
        assert!(app.instrument_command_available(Command::InstrumentOffline));
    }

    #[test]
    fn insert_add_command_opens_the_picker_at_the_end_for_the_selected_channel() {
        let ctx = egui::Context::default();
        let mut app = app_with_two_inserts();
        app.dispatch_insert(Command::InsertAdd, &ctx);
        assert_eq!(
            app.mixer_ui.effect_picker,
            Some((Target::Track(1), EffectChoice::AddBefore(None)))
        );
    }
}
