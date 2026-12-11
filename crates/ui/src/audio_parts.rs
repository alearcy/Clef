//! T14 phase 7: selecting and editing audio parts in the arrangement (R26a, D05).
//!
//! Click selects (Cmd toggles, Shift adds); dragging a part moves it in time and onto another
//! audio track; the end bands trim it. The part menu offers Copy, Paste, Duplicate,
//! Split at Playhead, Delete, Mute Part, Rename Part…, and Relink or Convert for unavailable
//! files. Every edit is one session action and one undo step; files never change.

use crate::primitives::{
    menu,
    timeline::{HorizontalEdge, Viewport},
};
use clef_model::{
    audio::{AudioPart, Curve, Grid, PartEdit, XShape, play::CutSpan},
    midi::Snap,
    timeline::Timeline,
};
use clef_session::PartGrid;
use eframe::egui::{self, Modifiers, Pos2, Rect, Sense};
use std::collections::BTreeSet;

use crate::theme::lane::{
    AUDIO_TRIM_MIN_WIDTH, FADE_BAND as HANDLE_BAND, FADE_HANDLE as HANDLE, PART_EDGE as EDGE,
    SHAPE_STEP,
};

#[derive(Clone, Copy, PartialEq, Eq)]
enum Kind {
    Move,
    Left,
    Right,
    /// T27 (D70): a fade handle; `true` is the fade out.
    Fade(bool),
    /// T27 (D70): Option + vertical drag on a fade's handle steps through the shapes.
    FadeShape(bool),
    /// T27 (D70): Option + vertical drag on a crossfade toggles its shape.
    CrossShape,
    /// T27 U5: an edge of a comp cut's crossfade X (the cut's index in the part's cut list).
    CutLength(usize),
    /// T27 U5: Option + vertical drag on a comp cut's X toggles its shape.
    CutShape(usize),
}

impl Kind {
    fn trim_at(area: Rect, visible: Rect, pos: Pos2) -> Self {
        if area.intersect(visible).width() > AUDIO_TRIM_MIN_WIDTH {
            if HorizontalEdge::Left.hit(area, visible, pos, EDGE) {
                return Self::Left;
            }
            if HorizontalEdge::Right.hit(area, visible, pos, EDGE) {
                return Self::Right;
            }
        }
        Self::Move
    }

    fn trim_edge(self) -> Option<HorizontalEdge> {
        match self {
            Self::Left => Some(HorizontalEdge::Left),
            Self::Right => Some(HorizontalEdge::Right),
            _ => None,
        }
    }

    fn cursor(self, dragging: bool) -> egui::CursorIcon {
        match self {
            Self::Move if dragging => egui::CursorIcon::Grabbing,
            Self::Move | Self::Fade(_) => egui::CursorIcon::Grab,
            Self::FadeShape(_) | Self::CrossShape | Self::CutShape(_) => {
                egui::CursorIcon::ResizeVertical
            }
            _ => egui::CursorIcon::ResizeHorizontal,
        }
    }
}

#[derive(Clone, Copy)]
struct Drag {
    kind: Kind,
    part: u64,
    track: u64,
    grab: u64,
    /// Where the drag started, for the vertical shape gestures.
    origin: Pos2,
}

/// What the lane draws and edits for one part (its span in ticks and state).
pub struct Geometry {
    pub id: u64,
    pub start: u64,
    pub end: u64,
    pub muted: bool,
    pub missing: bool,
    pub unavailable: bool,
    /// T27: its song frames, its fades as played (in and out), whether each edge crossfades,
    /// its comp cuts, take count and whether it is in a take group.
    pub frames: [u64; 2],
    pub fades: [(u64, Curve); 2],
    pub crossed: [bool; 2],
    pub cuts: Vec<CutSpan>,
    pub takes: usize,
    pub linked: bool,
}

impl Geometry {
    fn x(viewport: &Viewport, grid: &PartGrid, lane: Rect, frame: u64) -> f32 {
        lane.left() + viewport.x(crate::audio_takes::tick_of(grid, frame))
    }
}

/// The readout chip above `at` (D70 trim and fade chips), over everything else.
fn readout(ui: &egui::Ui, at: Pos2, text: &str) {
    let painter = ui.ctx().layer_painter(egui::LayerId::new(
        egui::Order::Tooltip,
        egui::Id::new("audio part readout"),
    ));
    crate::primitives::readout::readout(
        &painter,
        Pos2::new(at.x, at.y - 12.0),
        text,
        ui.ctx().content_rect(),
    );
}

fn seconds(frames: u64, rate: u32) -> String {
    format!("{:.3} s", frames as f64 / f64::from(rate.max(1)))
}

fn milliseconds(frames: u64, rate: u32) -> String {
    format!(
        "{} ms",
        (frames as f64 * 1000.0 / f64::from(rate.max(1))).round()
    )
}

/// What a part menu asks the app to do beyond an edit.
pub enum Request {
    Edit(PartEdit),
    Glue {
        track: u64,
        parts: Vec<u64>,
    },
    /// Copy these parts to the clipboard.
    Copy(Vec<u64>),
    Relink(u64),
    Convert,
    Rename(u64),
    /// T27: a registry command on the selected parts (fades, shapes, Unlink Takes).
    Command(crate::commands::Command),
}

#[derive(Default)]
pub struct AudioPartsUi {
    pub selected: BTreeSet<u64>,
    edit_tool: crate::edit_tools::EditTool,
    tool_stroke: Option<crate::edit_tools::Stroke<u64, u64>>,
    drag: Option<Drag>,
    pub clipboard: Vec<AudioPart>,
    /// This frame's audio lanes, and last frame's (drop targets for a move).
    lanes: Vec<(u64, Rect)>,
    previous: Vec<(u64, Rect)>,
    /// T27: the comp cut (part, section index) pressed or pointed at last.
    pub last_cut: Option<(u64, usize)>,
    /// T27: the edit the fade, shape or cut-crossfade drag in progress makes on release, and
    /// its track; the lane draws it while the pointer moves.
    pending: Option<(u64, PartEdit)>,
}

impl AudioPartsUi {
    pub(crate) fn set_edit_tool(&mut self, tool: crate::edit_tools::EditTool) {
        if self.edit_tool != tool {
            self.drag = None;
            self.pending = None;
            self.tool_stroke = None;
            self.edit_tool = tool;
        }
    }

    pub(crate) fn tool_lane(
        &mut self,
        ui: &egui::Ui,
        viewport: &Viewport,
        lane: Rect,
        track: u64,
        parts: &[Geometry],
        enabled: bool,
    ) -> Option<Request> {
        use crate::edit_tools::{EditTool, Stroke, crosses};
        if !enabled || ui.input(|input| input.key_pressed(egui::Key::Escape)) {
            self.tool_stroke = None;
            return None;
        }
        let visible = lane.intersect(ui.clip_rect());
        let (pos, pressed, released, down) = ui.input(|input| {
            (
                input.pointer.interact_pos(),
                input.pointer.primary_pressed(),
                input.pointer.primary_released(),
                input.pointer.primary_down(),
            )
        });
        let Some(pos) = pos else {
            self.tool_stroke = None;
            return None;
        };
        let compatible = matches!(self.edit_tool, EditTool::Eraser | EditTool::Glue);
        if visible.contains(pos) {
            ui.ctx().set_cursor_icon(if compatible {
                self.edit_tool.cursor()
            } else {
                egui::CursorIcon::NotAllowed
            });
            if compatible && pressed {
                self.tool_stroke = Some(Stroke::new(track, pos, Snap::Off));
            }
        }
        if !down && !released {
            self.tool_stroke = None;
            return None;
        }
        let stroke = self
            .tool_stroke
            .as_mut()
            .filter(|stroke| stroke.owner == track)?;
        for part in parts {
            let rect = viewport
                .clip_rect(lane, [part.start, part.end])
                .intersect(visible);
            if !rect.is_positive() {
                continue;
            }
            if crosses(stroke.last, pos, rect) {
                stroke.touched.insert(part.id);
            }
            if stroke.touched.contains(&part.id) {
                crate::primitives::timeline::take::preview(ui.painter(), rect, true);
            }
        }
        stroke.last = pos;
        if !released {
            return None;
        }
        let parts: Vec<_> = self.tool_stroke.take()?.touched.into_iter().collect();
        match self.edit_tool {
            EditTool::Glue if parts.len() > 1 => Some(Request::Glue { track, parts }),
            EditTool::Eraser if !parts.is_empty() => {
                Some(Request::Edit(PartEdit::Delete { parts }))
            }
            _ => None,
        }
    }
}

impl AudioPartsUi {
    /// Start a frame: last frame's lanes become the move targets.
    pub fn begin_frame(&mut self) {
        self.previous = std::mem::take(&mut self.lanes);
    }

    /// The edit the drag in progress on `track` previews.
    pub fn preview(&self, track: u64) -> Option<&PartEdit> {
        self.pending
            .as_ref()
            .filter(|(id, _)| *id == track && self.drag.is_some())
            .map(|(_, edit)| edit)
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
        (viewport, grid): (&Viewport, &PartGrid),
        timeline: &Timeline,
        snap: Snap,
        lane: Rect,
        (track, name): (u64, &str),
        parts: &[Geometry],
        (playhead, keys): (u64, &crate::commands::Keymap),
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
        let visible = lane.intersect(ui.clip_rect());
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
                    let x = |frame| Geometry::x(viewport, grid, lane, frame);
                    let option = ui.input(|input| input.modifiers.alt);
                    // T27: comp cut X edges, then fade handles, then crossfade X marks.
                    for (index, cut) in part.cuts.iter().enumerate() {
                        let (from, to) = (x(cut.start), x(cut.end));
                        let near = |edge: f32| (pos.x - edge).abs() <= 3.0;
                        if option && pos.x >= from - 3.0 && pos.x <= to + 3.0 {
                            return Some((part, Kind::CutShape(index)));
                        }
                        if (to - from >= 4.0 && (near(from) || near(to))) || near(x(cut.at)) {
                            return Some((part, Kind::CutLength(index)));
                        }
                    }
                    if !part.muted && area.width() >= 24.0 && pos.y - area.top() <= HANDLE_BAND {
                        let in_end = x(part.frames[0] + part.fades[0].0).max(area.left() + HANDLE);
                        let out_start =
                            x(part.frames[1] - part.fades[1].0).min(area.right() - HANDLE);
                        if !part.crossed[0] && (pos.x - in_end).abs() <= HANDLE {
                            return Some((
                                part,
                                if option {
                                    Kind::FadeShape(false)
                                } else {
                                    Kind::Fade(false)
                                },
                            ));
                        }
                        if !part.crossed[1] && (pos.x - out_start).abs() <= HANDLE {
                            return Some((
                                part,
                                if option {
                                    Kind::FadeShape(true)
                                } else {
                                    Kind::Fade(true)
                                },
                            ));
                        }
                    }
                    if option
                        && ((part.crossed[0] && pos.x <= x(part.frames[0] + part.fades[0].0))
                            || (part.crossed[1] && pos.x >= x(part.frames[1] - part.fades[1].0)))
                    {
                        return Some((part, Kind::CrossShape));
                    }
                    let part_area = Rect::from_min_max(
                        egui::pos2(lane.left() + viewport.x(part.start), area.top()),
                        egui::pos2(lane.left() + viewport.x(part.end), area.bottom()),
                    );
                    let kind = Kind::trim_at(part_area, visible, pos);
                    Some((part, kind))
                })
        };
        if self.drag.is_none()
            && let Some(pos) = response.hover_pos()
            && let Some((part, kind)) = hit(pos)
        {
            ui.ctx().set_cursor_icon(kind.cursor(false));
            if let Some(edge) = kind.trim_edge() {
                viewport.audio_trim_handle(ui, lane, [part.start, part.end], edge);
            }
            // T27 U5: hovering a cut names its crossfade and makes it the shape commands'
            // target.
            if let Kind::CutLength(index) | Kind::CutShape(index) = kind {
                let cut = part.cuts[index];
                self.last_cut = Some((part.id, cut.section));
                readout(
                    ui,
                    pos,
                    &format!(
                        "Comp crossfade · {} · {} · {}",
                        cut.shape.label(),
                        milliseconds(cut.end - cut.start, grid.rate()),
                        if cut.default { "default" } else { "own" }
                    ),
                );
            }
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
            if let Kind::CutLength(index) | Kind::CutShape(index) = kind {
                self.last_cut = Some((part.id, part.cuts[index].section));
            }
            self.drag = Some(Drag {
                kind,
                part: part.id,
                track,
                grab,
                origin,
            });
        }
        let mut request = None;
        if let Some(drag) = self.drag.filter(|drag| {
            drag.track == track && !matches!(drag.kind, Kind::Move | Kind::Left | Kind::Right)
        }) && let Some(pos) = ui.input(|input| input.pointer.latest_pos())
            && let Some(part) = parts.iter().find(|part| part.id == drag.part)
        {
            if response.dragged() {
                ui.ctx().set_cursor_icon(drag.kind.cursor(true));
            }
            let edit = self.t27_drag(
                ui,
                (viewport, grid),
                (timeline, snap),
                lane,
                part,
                drag,
                pos,
            );
            self.pending = None;
            if ui.input(|input| input.key_pressed(egui::Key::Escape)) {
                self.drag = None;
            } else if response.drag_stopped() || !ui.input(|input| input.pointer.any_down()) {
                self.drag = None;
                request = edit.map(Request::Edit);
            } else {
                self.pending = edit.map(|edit| (track, edit));
            }
        }
        if let Some(drag) = self.drag.filter(|drag| {
            drag.track == track && matches!(drag.kind, Kind::Move | Kind::Left | Kind::Right)
        }) && let Some(pos) = ui.input(|input| input.pointer.latest_pos())
        {
            if response.dragged() {
                ui.ctx().set_cursor_icon(drag.kind.cursor(true));
            }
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
                _ => 0,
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
                if let Some(edge) = drag.kind.trim_edge() {
                    viewport.audio_trim_handle(ui, lane_of(target), span, edge);
                }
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
                    _ => Some(Request::Edit(PartEdit::Trim {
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
            // T27 U7: takes, then the D70 fade rows, each a registry command.
            use crate::commands::Command as C;
            let chosen: Vec<&Geometry> = parts
                .iter()
                .filter(|p| self.selected.contains(&p.id))
                .collect();
            let row = |ui: &mut egui::Ui, command: C, enabled: bool, ticked: Option<bool>| {
                let shortcut = keys.text(ui.ctx(), command);
                let mut item = menu::Item::new(command.title())
                    .shortcut(&shortcut)
                    .enabled(enabled)
                    .destructive(command.destructive());
                if let Some(on) = ticked {
                    item = item.ticked(on);
                }
                item.show(ui)
            };
            if chosen.iter().any(|p| p.takes > 0) {
                menu::caption(ui, "Takes");
                if row(ui, C::FlattenComp, true, None) {
                    pick = Some(Request::Edit(PartEdit::Flatten { track }));
                }
                if chosen.iter().any(|p| p.linked) && row(ui, C::UnlinkTakes, true, None) {
                    pick = Some(Request::Command(C::UnlinkTakes));
                }
            }
            if any {
                menu::caption(ui, "Fades");
                let inside = chosen
                    .iter()
                    .any(|p| p.start < playhead && playhead < p.end);
                for (command, enabled) in [
                    (C::FadeInToPlayhead, inside),
                    (C::FadeOutFromPlayhead, inside),
                    (C::CrossfadeSelectedParts, chosen.len() >= 2),
                    (C::RemoveFades, true),
                ] {
                    if row(ui, command, enabled, None) {
                        pick = Some(Request::Command(command));
                    }
                }
                let shared = |out: bool| {
                    let fades: Vec<Curve> = chosen
                        .iter()
                        .filter(|p| !p.crossed[usize::from(out)] && p.fades[usize::from(out)].0 > 0)
                        .map(|p| p.fades[usize::from(out)].1)
                        .collect();
                    (!fades.is_empty())
                        .then(|| fades.iter().all(|c| *c == fades[0]).then_some(fades[0]))
                };
                for (out, caption, commands) in [
                    (
                        false,
                        "Fade In Shape",
                        [
                            C::FadeInLinear,
                            C::FadeInConvex,
                            C::FadeInConcave,
                            C::FadeInSCurve,
                        ],
                    ),
                    (
                        true,
                        "Fade Out Shape",
                        [
                            C::FadeOutLinear,
                            C::FadeOutConvex,
                            C::FadeOutConcave,
                            C::FadeOutSCurve,
                        ],
                    ),
                ] {
                    if let Some(current) = shared(out) {
                        menu::caption(ui, caption);
                        for (command, curve) in commands.into_iter().zip(Curve::ALL) {
                            if row(ui, command, true, Some(current == Some(curve))) {
                                pick = Some(Request::Command(command));
                            }
                        }
                    }
                }
                if chosen.iter().any(|p| p.crossed[0] || p.crossed[1]) {
                    menu::caption(ui, "Crossfade Shape");
                    for command in [C::CrossfadeEqualPower, C::CrossfadeEqualGain] {
                        if row(ui, command, true, None) {
                            pick = Some(Request::Command(command));
                        }
                    }
                }
                if self
                    .last_cut
                    .is_some_and(|(id, _)| chosen.iter().any(|p| p.id == id))
                {
                    menu::caption(ui, "Comp Crossfade Shape");
                    for command in [C::CompCrossfadeEqualPower, C::CompCrossfadeEqualGain] {
                        if row(ui, command, true, None) {
                            pick = Some(Request::Command(command));
                        }
                    }
                }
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

    /// T27: preview a fade, shape or cut-crossfade drag; returns the edit its release makes.
    #[allow(clippy::too_many_arguments)]
    fn t27_drag(
        &mut self,
        ui: &egui::Ui,
        (viewport, grid): (&Viewport, &PartGrid),
        (timeline, snap): (&Timeline, Snap),
        lane: Rect,
        part: &Geometry,
        drag: Drag,
        pos: Pos2,
    ) -> Option<PartEdit> {
        let rate = grid.rate();
        let steps = ((drag.origin.y - pos.y) / SHAPE_STEP).round() as i64;
        let command = ui.input(|input| input.modifiers.command);
        let raw = viewport.tick_at((pos.x - lane.left()).max(0.0));
        // D70: fades are free; Cmd snaps their end to the grid.
        let tick = if command && snap != Snap::Off {
            snap.nearest(timeline, raw)
        } else {
            raw
        };
        let frame = grid.frame(tick);
        let x = |frame| Geometry::x(viewport, grid, lane, frame);
        let length = part.frames[1] - part.frames[0];
        match drag.kind {
            Kind::Fade(out) => {
                let other = part.fades[usize::from(!out)].0;
                let frames = if out {
                    part.frames[1].saturating_sub(frame)
                } else {
                    frame.saturating_sub(part.frames[0])
                }
                .min(length - other);
                let edge = if out {
                    part.frames[1] - frames
                } else {
                    part.frames[0] + frames
                };
                if command {
                    ui.painter().vline(
                        x(edge),
                        lane.y_range(),
                        egui::Stroke::new(1.0_f32, crate::theme::ACCENT),
                    );
                }
                readout(
                    ui,
                    Pos2::new(x(edge), lane.top()),
                    &format!(
                        "{} {}{}",
                        if out { "Fade out" } else { "Fade in" },
                        seconds(frames, rate),
                        if command { " · grid" } else { "" }
                    ),
                );
                Some(PartEdit::Fade {
                    part: part.id,
                    out,
                    frames,
                })
            }
            Kind::FadeShape(out) => {
                let current = part.fades[usize::from(out)].1;
                let index = Curve::ALL.iter().position(|c| *c == current).unwrap_or(1) as i64;
                let curve = Curve::ALL[(index + steps).rem_euclid(4) as usize];
                readout(
                    ui,
                    pos,
                    &format!(
                        "{} · {}",
                        if out { "Fade out" } else { "Fade in" },
                        curve.label()
                    ),
                );
                (steps != 0).then(|| PartEdit::FadeCurve {
                    parts: vec![part.id],
                    out,
                    curve,
                })
            }
            Kind::CrossShape => {
                let current =
                    if part.fades[0].1 == Curve::Linear || part.fades[1].1 == Curve::Linear {
                        XShape::EqualGain
                    } else {
                        XShape::EqualPower
                    };
                let shape = if steps.rem_euclid(2) == 1 {
                    match current {
                        XShape::EqualPower => XShape::EqualGain,
                        XShape::EqualGain => XShape::EqualPower,
                    }
                } else {
                    current
                };
                readout(ui, pos, &format!("Crossfade · {}", shape.label()));
                (steps.rem_euclid(2) == 1).then_some(PartEdit::CrossfadeShape {
                    parts: vec![part.id],
                    shape,
                })
            }
            Kind::CutLength(index) => {
                let cut = part.cuts[index];
                let limit = clef_model::audio::fade::ms_frames(200, rate);
                let wanted = 2 * grid.frame(raw).abs_diff(cut.at);
                let frames = wanted.min(limit);
                let room = 2 * (cut.at - part.frames[0]).min(part.frames[1] - cut.at);
                readout(
                    ui,
                    Pos2::new(x(cut.at), lane.top()),
                    &format!(
                        "Comp crossfade {}{}",
                        milliseconds(frames.min(room), rate),
                        if frames > room || wanted > limit {
                            " · limit"
                        } else {
                            ""
                        }
                    ),
                );
                Some(PartEdit::CutLength {
                    part: part.id,
                    cut: cut.section,
                    frames: Some(frames),
                })
            }
            Kind::CutShape(index) => {
                let cut = part.cuts[index];
                let shape = if steps.rem_euclid(2) == 1 {
                    match cut.shape {
                        XShape::EqualPower => XShape::EqualGain,
                        XShape::EqualGain => XShape::EqualPower,
                    }
                } else {
                    cut.shape
                };
                readout(ui, pos, &format!("Comp crossfade · {}", shape.label()));
                (steps.rem_euclid(2) == 1).then_some(PartEdit::CutShape {
                    part: part.id,
                    cut: cut.section,
                    shape,
                })
            }
            Kind::Move | Kind::Left | Kind::Right => None,
        }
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
            Request::Glue { track, parts } => {
                self.send(clef_session::Action::GlueAudioParts { track, parts });
            }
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
            Request::Command(command) => {
                if self.audio_command_enabled(command) {
                    self.dispatch_audio_command(command);
                }
            }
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

#[cfg(test)]
mod tests {
    use super::*;
    use egui::{Event, PointerButton, RawInput, pos2, vec2};

    #[test]
    fn fade_trim_and_move_cursors_match_the_audio_drag() {
        let timeline = Timeline::default();
        let grid = PartGrid::new(&timeline, 48_000).unwrap();
        let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
        let keys = crate::commands::Keymap::default();
        let lane = Rect::from_min_size(pos2(0.0, 100.0), vec2(480.0, 60.0));
        let part = Geometry {
            id: 5,
            start: 0,
            end: crate::audio_takes::tick_of(&grid, 96_000),
            muted: false,
            missing: false,
            unavailable: false,
            frames: [0, 96_000],
            fades: [(0, Curve::Convex), (0, Curve::Convex)],
            crossed: [false; 2],
            cuts: Vec::new(),
            takes: 0,
            linked: false,
        };
        let context = egui::Context::default();
        let mut ui_state = AudioPartsUi::default();
        let (from, to) = (pos2(lane.left() + 7.0, lane.top() + 4.0), pos2(80.0, 104.0));
        let press = |pos, pressed| Event::PointerButton {
            pos,
            button: PointerButton::Primary,
            pressed,
            modifiers: Modifiers::NONE,
        };
        let frame = |events: Vec<Event>, ui_state: &mut AudioPartsUi| {
            let mut request = None;
            let output = context.run_ui(
                RawInput {
                    events,
                    ..Default::default()
                },
                |ui| {
                    ui_state.begin_frame();
                    request = ui_state.lane(
                        ui,
                        (&viewport, &grid),
                        &timeline,
                        Snap::Off,
                        lane,
                        (1, "Vox"),
                        std::slice::from_ref(&part),
                        (0, &keys),
                    );
                },
            );
            (request, output.platform_output.cursor_icon)
        };
        frame(Vec::new(), &mut ui_state);
        assert_eq!(
            frame(vec![Event::PointerMoved(from)], &mut ui_state).1,
            egui::CursorIcon::Grab
        );
        frame(vec![press(from, true)], &mut ui_state);
        frame(vec![Event::PointerMoved(pos2(40.0, 104.0))], &mut ui_state);
        frame(vec![Event::PointerMoved(to)], &mut ui_state);
        assert!(
            matches!(
                ui_state.preview(1),
                Some(PartEdit::Fade { part: 5, out: false, frames }) if *frames > 0
            ),
            "the fade draws while the pointer moves"
        );
        assert!(ui_state.preview(2).is_none(), "only on the dragged track");
        let (request, _) = frame(vec![press(to, false)], &mut ui_state);
        assert!(matches!(
            request,
            Some(Request::Edit(PartEdit::Fade { part: 5, .. }))
        ));
        assert!(ui_state.preview(1).is_none(), "release ends the preview");

        for (start, hover, active, trims) in [
            (
                7.0,
                egui::CursorIcon::ResizeHorizontal,
                egui::CursorIcon::ResizeHorizontal,
                true,
            ),
            (
                100.0,
                egui::CursorIcon::Grab,
                egui::CursorIcon::Grabbing,
                false,
            ),
        ] {
            let from = pos2(start, lane.center().y);
            let to = from + vec2(12.0, 0.0);
            assert_eq!(
                frame(vec![Event::PointerMoved(from)], &mut ui_state).1,
                hover
            );
            frame(vec![press(from, true)], &mut ui_state);
            assert_eq!(
                frame(vec![Event::PointerMoved(to)], &mut ui_state).1,
                active
            );
            let (request, _) = frame(vec![press(to, false)], &mut ui_state);
            assert!(match request {
                Some(Request::Edit(PartEdit::Trim {
                    part: 5,
                    left: true,
                    ..
                })) => trims,
                Some(Request::Edit(PartEdit::Move { parts, .. })) => !trims && parts == [5],
                _ => false,
            });
        }
    }

    #[test]
    fn narrow_and_clipped_audio_parts_keep_a_move_target() {
        let rect = |left, right| Rect::from_min_max(pos2(left, 0.0), pos2(right, 30.0));
        let visible = rect(0.0, 100.0);
        assert!(matches!(
            Kind::trim_at(rect(20.0, 38.0), visible, pos2(21.0, 15.0)),
            Kind::Move
        ));
        assert!(matches!(
            Kind::trim_at(rect(-5.0, 20.0), visible, pos2(1.0, 15.0)),
            Kind::Move
        ));
        assert!(matches!(
            Kind::trim_at(rect(-5.0, 20.0), visible, pos2(19.0, 15.0)),
            Kind::Right
        ));
    }
}
