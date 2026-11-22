//! T14 phase 7: selecting and editing audio parts in the arrangement (R26a, D05).
//!
//! Click selects (Cmd toggles, Shift adds); dragging a part moves it in time and onto another
//! audio track; the 6-point end bands trim it. The part menu offers Copy, Paste, Duplicate,
//! Split at Playhead, Delete, Mute Part, Rename Part…, and Relink or Convert for unavailable
//! files. Every edit is one session action and one undo step; files never change.

use crate::primitives::{menu, timeline::Viewport};
use clef_model::{
    audio::{AudioPart, PartEdit},
    midi::Snap,
    timeline::Timeline,
};
use eframe::egui::{self, Modifiers, Pos2, Rect, Sense};
use std::collections::BTreeSet;

/// The trim band at each end of a part (D05).
const EDGE: f32 = 6.0;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Kind {
    Move,
    Left,
    Right,
}

#[derive(Clone, Copy)]
struct Drag {
    kind: Kind,
    part: u64,
    track: u64,
    grab: u64,
}

/// What the lane draws and edits for one part (its span in ticks and state).
pub struct Geometry {
    pub id: u64,
    pub start: u64,
    pub end: u64,
    pub muted: bool,
    pub missing: bool,
    pub unavailable: bool,
}

/// What a part menu asks the app to do beyond an edit.
pub enum Request {
    Edit(PartEdit),
    /// Copy these parts to the clipboard.
    Copy(Vec<u64>),
    Relink(u64),
    Convert,
    Rename(u64),
}

#[derive(Default)]
pub struct AudioPartsUi {
    pub selected: BTreeSet<u64>,
    drag: Option<Drag>,
    pub clipboard: Vec<AudioPart>,
    /// This frame's audio lanes, and last frame's (drop targets for a move).
    lanes: Vec<(u64, Rect)>,
    previous: Vec<(u64, Rect)>,
}

impl AudioPartsUi {
    /// Start a frame: last frame's lanes become the move targets.
    pub fn begin_frame(&mut self) {
        self.previous = std::mem::take(&mut self.lanes);
    }

    fn snapped(snap: Snap, timeline: &Timeline, tick: u64, free: bool) -> u64 {
        if free || snap == Snap::Off {
            tick
        } else {
            snap.nearest(timeline, tick)
        }
    }

    /// Handle one audio lane's pointer input; returns the request it completes.
    #[allow(clippy::too_many_arguments)]
    pub fn lane(
        &mut self,
        ui: &egui::Ui,
        viewport: &Viewport,
        timeline: &Timeline,
        snap: Snap,
        lane: Rect,
        (track, name): (u64, &str),
        parts: &[Geometry],
        playhead: u64,
    ) -> Option<Request> {
        self.lanes.push((track, lane));
        let response = ui.interact(
            lane,
            ui.id().with(("audio lane", track)),
            Sense::click_and_drag(),
        );
        response.widget_info(|| {
            egui::WidgetInfo::labeled(egui::WidgetType::Other, true, format!("{name} audio lane"))
        });
        let hit = |pos: Pos2| -> Option<(&Geometry, Kind)> {
            // Topmost first: playing parts over muted ones, later over earlier.
            parts
                .iter()
                .rev()
                .filter(|part| !part.muted)
                .chain(parts.iter().rev().filter(|part| part.muted))
                .find_map(|part| {
                    let area = viewport.clip_rect(lane, [part.start, part.end]);
                    if !area.contains(pos) {
                        return None;
                    }
                    let kind = if pos.x - area.left() <= EDGE && area.width() > 3.0 * EDGE {
                        Kind::Left
                    } else if area.right() - pos.x <= EDGE && area.width() > 3.0 * EDGE {
                        Kind::Right
                    } else {
                        Kind::Move
                    };
                    Some((part, kind))
                })
        };
        if let Some(pos) = response.hover_pos()
            && let Some((_, kind)) = hit(pos)
            && kind != Kind::Move
        {
            ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeHorizontal);
        }
        let modifiers = ui.input(|input| input.modifiers);
        if response.clicked()
            && let Some(pos) = response.interact_pointer_pos()
        {
            match hit(pos) {
                Some((part, _)) if modifiers.command => {
                    if !self.selected.remove(&part.id) {
                        self.selected.insert(part.id);
                    }
                }
                Some((part, _)) if modifiers.shift => {
                    self.selected.insert(part.id);
                }
                Some((part, _)) => self.selected = BTreeSet::from([part.id]),
                None => self.selected.clear(),
            }
        }
        if response.drag_started()
            && let Some(origin) = ui.input(|input| input.pointer.press_origin())
            && let Some((part, kind)) = hit(origin)
        {
            if !self.selected.contains(&part.id) {
                self.selected = BTreeSet::from([part.id]);
            }
            let grab = viewport.tick_at(origin.x - lane.left());
            self.drag = Some(Drag {
                kind,
                part: part.id,
                track,
                grab,
            });
        }
        let mut request = None;
        if let Some(drag) = self.drag.filter(|drag| drag.track == track)
            && let Some(pos) = ui.input(|input| input.pointer.latest_pos())
        {
            let free = modifiers.alt;
            let tick = viewport.tick_at(pos.x - lane.left());
            let target = self
                .previous
                .iter()
                .find(|(_, rect)| rect.y_range().contains(pos.y))
                .map_or(track, |(id, _)| *id);
            let preview = match drag.kind {
                Kind::Move => {
                    let delta = tick as i64 - drag.grab as i64;
                    parts
                        .iter()
                        .filter(|part| self.selected.contains(&part.id))
                        .map(|part| {
                            let start = part.start.saturating_add_signed(delta);
                            let snapped = Self::snapped(snap, timeline, start, free);
                            let shift = snapped as i64 - part.start as i64;
                            (part, shift)
                        })
                        .find(|(part, _)| part.id == drag.part)
                        .map(|(_, shift)| shift)
                        .unwrap_or(delta)
                }
                Kind::Left | Kind::Right => 0,
            };
            // Ghosts of the result while dragging.
            let lane_of = |id: u64| {
                self.previous
                    .iter()
                    .find(|(lane_id, _)| *lane_id == id)
                    .map_or(lane, |(_, rect)| *rect)
            };
            for part in parts.iter().filter(|part| self.selected.contains(&part.id)) {
                let span = match drag.kind {
                    Kind::Move => [
                        part.start.saturating_add_signed(preview),
                        part.end.saturating_add_signed(preview),
                    ],
                    Kind::Left if part.id == drag.part => [
                        Self::snapped(snap, timeline, tick, free).min(part.end - 1),
                        part.end,
                    ],
                    Kind::Right if part.id == drag.part => [
                        part.start,
                        Self::snapped(snap, timeline, tick, free).max(part.start + 1),
                    ],
                    _ => continue,
                };
                crate::primitives::timeline::drag_ghost(
                    ui.ctx(),
                    viewport.clip_rect(lane_of(target), span),
                );
            }
            if ui.input(|input| input.key_pressed(egui::Key::Escape)) {
                self.drag = None;
            } else if response.drag_stopped() || !ui.input(|input| input.pointer.any_down()) {
                self.drag = None;
                let parts_selected: Vec<u64> = parts
                    .iter()
                    .filter(|part| self.selected.contains(&part.id))
                    .map(|part| part.id)
                    .collect();
                request = match drag.kind {
                    Kind::Move if preview != 0 || target != track => {
                        Some(Request::Edit(PartEdit::Move {
                            parts: parts_selected,
                            ticks: preview,
                            track: (target != track).then_some(target),
                        }))
                    }
                    Kind::Move => None,
                    Kind::Left | Kind::Right => Some(Request::Edit(PartEdit::Trim {
                        part: drag.part,
                        left: drag.kind == Kind::Left,
                        tick: Self::snapped(snap, timeline, tick, free),
                    })),
                };
            }
        }
        // The part menu (D05) on a part; the lane menu offers Paste.
        let pointer = ui.input(|input| input.pointer.interact_pos());
        let clicked = response.secondary_clicked().then_some(pointer).flatten();
        if let Some(pos) = clicked {
            match hit(pos) {
                Some((part, _)) if !self.selected.contains(&part.id) => {
                    self.selected = BTreeSet::from([part.id]);
                }
                None => self.selected.clear(),
                _ => {}
            }
        }
        let chosen = menu::show(menu::context(&response), |ui| {
            let selected: Vec<u64> = parts
                .iter()
                .filter(|part| self.selected.contains(&part.id))
                .map(|part| part.id)
                .collect();
            let any = !selected.is_empty();
            let mut pick = None;
            if menu::Item::new("Copy").enabled(any).show(ui) {
                pick = Some(Request::Copy(selected.clone()));
            }
            if menu::Item::new("Paste")
                .enabled(!self.clipboard.is_empty())
                .show(ui)
            {
                pick = Some(Request::Edit(PartEdit::Paste {
                    parts: self.clipboard.clone(),
                    track,
                    tick: playhead,
                }));
            }
            if menu::Item::new("Duplicate").enabled(any).show(ui) {
                pick = Some(Request::Edit(PartEdit::Duplicate {
                    parts: selected.clone(),
                }));
            }
            if menu::Item::new("Split at Playhead")
                .enabled(parts.iter().any(|p| {
                    self.selected.contains(&p.id) && p.start < playhead && playhead < p.end
                }))
                .show(ui)
            {
                pick = Some(Request::Edit(PartEdit::Split {
                    parts: selected.clone(),
                    tick: playhead,
                }));
            }
            let muted = parts
                .iter()
                .filter(|p| self.selected.contains(&p.id))
                .all(|p| p.muted);
            if menu::Item::new("Mute Part")
                .ticked(any && muted)
                .enabled(any)
                .show(ui)
            {
                pick = Some(Request::Edit(PartEdit::Mute {
                    parts: selected.clone(),
                }));
            }
            if menu::Item::new("Rename Part…")
                .enabled(selected.len() == 1)
                .show(ui)
            {
                pick = Some(Request::Rename(selected[0]));
            }
            let first = parts.iter().find(|p| self.selected.contains(&p.id));
            if first.is_some_and(|p| p.missing) && menu::Item::new("Relink Missing Audio…").show(ui)
            {
                pick = first.map(|p| Request::Relink(p.id));
            }
            if first.is_some_and(|p| p.unavailable) && menu::Item::new("Convert Audio…").show(ui)
            {
                pick = Some(Request::Convert);
            }
            menu::separator(ui);
            if menu::Item::new("Delete")
                .enabled(any)
                .destructive(true)
                .show(ui)
            {
                pick = Some(Request::Edit(PartEdit::Delete {
                    parts: selected.clone(),
                }));
            }
            pick
        })
        .flatten();
        request.or(chosen)
    }

    /// Keys on a focused arrangement with audio parts selected: Delete, Cmd-D, Cmd-C, Cmd-V.
    pub fn keys(&mut self, ui: &egui::Ui, track: Option<u64>, playhead: u64) -> Option<Request> {
        if self.selected.is_empty() && self.clipboard.is_empty() {
            return None;
        }
        let selected: Vec<u64> = self.selected.iter().copied().collect();
        let consume = |modifiers, key| ui.input_mut(|input| input.consume_key(modifiers, key));
        if !selected.is_empty()
            && (consume(Modifiers::NONE, egui::Key::Backspace)
                || consume(Modifiers::NONE, egui::Key::Delete))
        {
            self.selected.clear();
            return Some(Request::Edit(PartEdit::Delete { parts: selected }));
        }
        if !selected.is_empty() && consume(Modifiers::COMMAND, egui::Key::D) {
            return Some(Request::Edit(PartEdit::Duplicate { parts: selected }));
        }
        if !selected.is_empty() && consume(Modifiers::COMMAND, egui::Key::C) {
            return Some(Request::Copy(selected));
        }
        if let Some(track) = track
            && !self.clipboard.is_empty()
            && consume(Modifiers::COMMAND, egui::Key::V)
        {
            return Some(Request::Edit(PartEdit::Paste {
                parts: self.clipboard.clone(),
                track,
                tick: playhead,
            }));
        }
        None
    }
}

impl crate::App {
    /// T14: carry out what an audio lane or its menu asked for.
    pub(crate) fn audio_part_request(&mut self, request: Request) {
        match request {
            Request::Edit(edit) => {
                if let PartEdit::Delete { parts } = &edit {
                    for id in parts {
                        self.audio_parts_ui.selected.remove(id);
                    }
                }
                // Audio and MIDI selections never mix.
                self.arrangement_ui.selected.clear();
                self.send(clef_session::Action::EditAudioParts(edit));
            }
            Request::Copy(ids) => {
                let parts = &self.view.project.audio_parts;
                self.audio_parts_ui.clipboard = parts
                    .tracks
                    .values()
                    .flatten()
                    .filter(|part| ids.contains(&part.id))
                    .cloned()
                    .collect();
            }
            Request::Rename(id) => {
                let name = self
                    .view
                    .project
                    .audio_parts
                    .tracks
                    .values()
                    .flatten()
                    .find(|part| part.id == id)
                    .map(|part| part.name.clone())
                    .unwrap_or_default();
                self.audio_rename = Some((id, name));
            }
            Request::Relink(part) => self.relink_part(part),
            Request::Convert => self.send(clef_session::Action::ConvertMedia),
        }
    }

    /// T14: the Rename Part dialog.
    pub(crate) fn audio_rename_dialog(&mut self, ctx: &egui::Context) {
        use crate::primitives::{
            text_button::TextButton, text_field::TextField, window_frame::ToolWindow,
        };
        let Some((id, mut name)) = self.audio_rename.take() else {
            return;
        };
        let mut open = true;
        let mut done = None;
        ToolWindow::new("Rename Part")
            .width(320.0)
            .show(ctx, &mut open, |ui| {
                TextField::new(&mut name, "Part name").show(ui);
                if TextButton::new("Rename").primary(true).show(ui).clicked()
                    || ui.input(|input| input.key_pressed(egui::Key::Enter))
                {
                    done = Some(name.clone());
                }
            });
        if let Some(name) = done {
            self.send(clef_session::Action::EditAudioParts(PartEdit::Rename {
                part: id,
                name,
            }));
        } else if open && !ctx.input(|input| input.key_pressed(egui::Key::Escape)) {
            self.audio_rename = Some((id, name));
        }
    }
}
