mod automation;
mod takes;
mod tool_gestures;
use crate::{
    Action, App, Command, Confirm,
    primitives::{
        menu,
        timeline::{self, Viewport},
    },
    theme,
};
pub(crate) use automation::AutomationLane;
use clef_model::{
    midi::{Arrangement, Clip, ClipEdit, ClipId, CompEdit, Message, Snap},
    project::{
        ArrangementView, TAKE_LANE_MAX_HEIGHT as MODEL_MAX_HEIGHT,
        TAKE_LANE_MIN_HEIGHT as MODEL_MIN_HEIGHT, TakeLanes, Track,
    },
    timeline::{MAX_TICK, Timeline},
};
use eframe::egui::{self, Id, Key, Modifiers, Pos2, Rect, Sense, Ui};
use std::{collections::BTreeSet, sync::Arc};
use takes::TakeDrag;
#[cfg(test)]
use takes::take_note_rects;
pub use takes::{AudioLane, TakeAction, TakeLaneInput, TakeLaneRow};

pub const CLIP_MENU: [Command; 3] = [
    Command::SplitClips,
    Command::DuplicateClips,
    Command::DeleteClips,
];

#[derive(Clone, Copy)]
pub struct Lane {
    pub track: u64,
    pub rect: Rect,
    pub visible: Rect,
    pub colour: egui::Color32,
}

enum Drag {
    Marquee {
        start: Pos2,
        additive: bool,
    },
    Move {
        track: u64,
        tick: u64,
        grab: u64,
    },
    Edge {
        clip: ClipId,
        repeat: bool,
        grab_offset: u64,
    },
}

#[derive(Default)]
pub struct ArrangementUi {
    /// The live shortcuts for menu rows, copied from the app's key map when it changes.
    pub(crate) keys: crate::commands::Keymap,
    pub settings: ArrangementView,
    pub selected: BTreeSet<ClipId>,
    pub open_roll: Option<ClipId>,
    pub(crate) edit_tool: crate::edit_tools::EditTool,
    tool_stroke: Option<crate::edit_tools::Stroke<u64, ClipId>>,
    automation_stroke: Option<automation::Stroke>,
    before_click: Option<(ClipId, BTreeSet<ClipId>)>,
    focus: Option<Id>,
    focused_track: Option<u64>,
    menu_target: Option<(u64, u64, bool)>,
    menu_anchor: Option<(u64, Pos2)>,
    pub gallery_menu: Option<u64>,
    create_at: Option<(u64, u64)>,
    drag: Option<Drag>,
    pub pending: Option<ClipEdit>,
    pub focused_lane: Option<(u64, usize)>,
    pub focused_take_clip: Option<ClipId>,
    lane_rename: Option<(u64, usize)>,
    lane_name: String,
    take_drag: Option<TakeDrag>,
    pub lane_height_preview: Option<(u64, usize, u16)>,
    /// T40: first visible point of the scrolled track rows (view state, not saved).
    pub v_offset: f32,
    /// T40: a fit requested by a command, applied on the next frame.
    pub fit: Option<Fit>,
    /// T41: the time view (offset, zoom) before Fit Width, while the fitted zoom holds.
    pub fit_width: FitToggle<(u64, u32), u32>,
    /// T41: the track height and scroll before Fit Height, while the fitted height holds.
    pub fit_height: FitToggle<(u16, f32), u16>,
    /// T41: the tool-row track search; a non-empty text shows only matching tracks.
    pub track_search: String,
    /// T41 round 2: the track whose header name is being edited in place, the text, and
    /// whether the field still has to take focus.
    pub renaming: Option<Renaming>,
    /// T41 round 2: a header press that may become a drag-to-reorder.
    pub reorder: Option<Reorder>,
    /// T41 round 2: a released reorder (track, drops before) shown in its new place until the
    /// session's track order matches it.
    pub dropped: Option<(u64, Option<u64>)>,
    /// T41 round 3 (S10): the track column width the user dragged or stepped to, `None` for
    /// the default (window session only).
    pub track_column: Option<f32>,
    /// T44: the header multi-selection (view state, not saved). It counts only while it holds
    /// the session's primary track; otherwise the primary track is selected alone.
    pub track_selection: Vec<u64>,
    /// T44: the track a Shift-click range starts from.
    pub selection_anchor: Option<u64>,
    /// T44: the primary track a Cmd-click dropped; it stays selected until the session moves
    /// the primary selection to a remaining track.
    pub selection_dropping: Option<u64>,
}

/// T41 round 2: a header press and, once it travels past 4 points, a reorder drag.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Reorder {
    pub track: u64,
    /// Pointer y at the press.
    pub press: f32,
    /// Pointer y minus the block's top at the press.
    pub grab: f32,
    pub active: bool,
}

/// Slide time of the track blocks around a reorder drag.
const SLIDE_SECONDS: f32 = 0.12;

/// T41 round 2: where each visible track block goes this frame. Without a drag the blocks
/// stack in order; during one the dragged block follows the pointer and the others stack with a
/// gap at the slot it would drop into. Tops are animated, so the blocks slide.
pub struct RowLayout {
    /// The rows' scrolled origin; tops are animated relative to it, so scrolling never lags.
    base: f32,
    targets: Vec<(u64, f32, f32)>,
    pub dragged: Option<u64>,
    /// The track the dragged one would drop before (`None`: after the last).
    before: Option<u64>,
}

/// T41 round 2: `blocks` with `track` moved before `before` (or last).
pub fn reordered(blocks: &[(u64, f32)], track: u64, before: Option<u64>) -> Vec<(u64, f32)> {
    let mut rest: Vec<_> = blocks
        .iter()
        .copied()
        .filter(|(id, _)| *id != track)
        .collect();
    if let Some(&moved) = blocks.iter().find(|(id, _)| *id == track) {
        let at = before
            .and_then(|id| rest.iter().position(|(other, _)| *other == id))
            .unwrap_or(rest.len());
        rest.insert(at, moved);
    }
    rest
}

impl RowLayout {
    pub fn new(
        blocks: &[(u64, f32)],
        top: f32,
        drag: Option<Reorder>,
        pointer: Option<f32>,
    ) -> Self {
        let dragged = drag.and_then(|drag| {
            blocks
                .iter()
                .find(|(id, _)| *id == drag.track)
                .map(|&(id, height)| (id, height, drag.grab))
        });
        let mut targets = Vec::with_capacity(blocks.len());
        let mut before = None;
        match (dragged, pointer) {
            (Some((id, height, grab)), Some(pointer)) => {
                let dragged_top = pointer - grab;
                let centre = dragged_top + height / 2.0;
                let others: Vec<_> = blocks.iter().filter(|(other, _)| *other != id).collect();
                let mut y = top;
                let mut slot = others.len();
                for (index, (_, h)) in others.iter().enumerate() {
                    if centre < y + h / 2.0 {
                        slot = index;
                        break;
                    }
                    y += h;
                }
                let mut y = top;
                for (index, &&(other, h)) in others.iter().enumerate() {
                    if index == slot {
                        y += height;
                    }
                    targets.push((other, y, h));
                    y += h;
                }
                targets.push((id, dragged_top, height));
                before = others.get(slot).map(|(other, _)| *other);
            }
            _ => {
                let mut y = top;
                for &(id, h) in blocks {
                    targets.push((id, y, h));
                    y += h;
                }
            }
        }
        Self {
            base: top,
            targets,
            dragged: dragged.filter(|_| pointer.is_some()).map(|(id, ..)| id),
            before,
        }
    }

    fn target(&self, id: u64) -> (f32, f32) {
        self.targets
            .iter()
            .find(|(other, ..)| *other == id)
            .map_or((0.0, 0.0), |&(_, top, height)| (top, height))
    }

    /// The block's top this frame: the dragged block follows the pointer; the others slide.
    pub fn top(&self, ctx: &egui::Context, id: u64) -> f32 {
        let (target, _) = self.target(id);
        let time = if self.dragged == Some(id) {
            0.0
        } else {
            SLIDE_SECONDS
        };
        self.base
            + ctx.animate_value_with_time(Id::new(("track-slide", id)), target - self.base, time)
    }

    pub fn height(&self, id: u64) -> f32 {
        self.target(id).1
    }

    /// On release: the dragged track and the track it drops before.
    pub fn drop_after(&self, dragged: u64) -> Option<(u64, Option<u64>)> {
        (self.dragged == Some(dragged)).then_some((dragged, self.before))
    }
}

/// T41 round 2: an inline header rename.
#[derive(Clone, Debug, PartialEq)]
pub struct Renaming {
    pub track: u64,
    pub text: String,
    pub focus: bool,
}

/// How an inline rename ended this frame.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RenameEnd {
    /// Enter or a click elsewhere: keep the text.
    Commit,
    /// Tab (+1) or Shift+Tab (−1): keep the text and rename the neighbouring track.
    Next(i32),
    /// Escape: drop the text.
    Cancel,
}

impl ArrangementUi {
    /// T41: whether a track name matches the track search (case-insensitive substring).
    pub fn matches(&self, name: &str) -> bool {
        let search = self.track_search.trim();
        search.is_empty() || name.to_lowercase().contains(&search.to_lowercase())
    }
}

/// T40: fit the content to the visible width or height.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Fit {
    Width,
    Height,
}

/// T41: a fit glyph is a toggle. The first press saves the view and fits; while the fitted
/// value holds the glyph is lit and a second press restores the saved view. A manual zoom of
/// that axis changes the value and ends the fit, discarding the saved view.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct FitToggle<S, V> {
    saved: Option<(S, V)>,
}

impl<S: Copy, V: Copy + PartialEq> FitToggle<S, V> {
    /// Whether the fit is active (the glyph is lit).
    pub fn active(&self) -> bool {
        self.saved.is_some()
    }

    /// A press: returns the view to restore, or `None` when the caller should fit now and
    /// then call [`Self::fitted`].
    pub fn press(&mut self) -> Option<S> {
        self.saved.take().map(|(saved, _)| saved)
    }

    /// Records the view before the fit and the fitted value.
    pub fn fitted(&mut self, before: S, value: V) {
        self.saved = Some((before, value));
    }

    /// Ends the fit once the current value differs from the fitted one.
    pub fn track(&mut self, value: V) {
        if self.saved.is_some_and(|(_, fitted)| fitted != value) {
            self.saved = None;
        }
    }
}

/// A track height in points, clamped to the saved range.
pub fn clamp_height(height: f32) -> u16 {
    let range = clef_model::project::TRACK_HEIGHT;
    height
        .round()
        .clamp(f32::from(*range.start()), f32::from(*range.end())) as u16
}

pub struct LaneInput<'a> {
    pub viewport: &'a Viewport,
    pub timeline: &'a Timeline,
    pub arrangement: &'a Arrangement,
    pub track: &'a Track,
    pub enabled: bool,
    pub playhead: u64,
}

impl ArrangementUi {
    pub fn focused(&self, ctx: &egui::Context) -> bool {
        self.focus
            .is_some_and(|id| ctx.memory(|memory| memory.has_focus(id)))
    }

    pub fn acknowledge(
        &mut self,
        project_changed: bool,
        completed: bool,
        selection: Option<&[ClipId]>,
        arrangement: &Arrangement,
        settings: ArrangementView,
    ) {
        if project_changed {
            *self = Self {
                settings,
                ..Self::default()
            };
        }
        if completed {
            if self.pending.take().is_some()
                && let Some(selection) = selection
            {
                self.selected = selection.iter().copied().collect();
            }
            self.selected
                .retain(|id| arrangement.find_clip(*id).is_some());
        }
    }

    pub fn cancel(&mut self, ctx: &egui::Context) {
        if (self.drag.is_some() || self.focused(ctx))
            && ctx.input_mut(|input| input.consume_key(Modifiers::NONE, Key::Escape))
            && self.drag.take().is_none()
        {
            self.selected.clear();
        }
    }

    pub fn lane(
        &mut self,
        ui: &Ui,
        lane: Lane,
        input: LaneInput<'_>,
        labels: impl Fn(Command) -> (&'static str, String),
    ) -> Option<Command> {
        let LaneInput {
            viewport,
            timeline,
            arrangement,
            track,
            enabled,
            playhead,
        } = input;
        let clips = arrangement.clips(track.id);
        let visible = lane.visible.intersect(ui.clip_rect());
        let hit = |pos| {
            viewport
                .clip_at(lane.rect, clips, pos)
                .map(|clip| (clip, viewport.edge_target(lane.rect, visible, clip, pos)))
        };
        let response = ui.interact(
            lane.visible,
            ui.id().with(("arrangement lane", track.id)),
            Sense::click_and_drag(),
        );
        response.widget_info(|| {
            egui::WidgetInfo::labeled(
                egui::WidgetType::Other,
                enabled,
                format!("{} arrangement lane", track.name),
            )
        });
        let clip_focus = viewport.clips(
            ui,
            lane.rect,
            timeline,
            (&track.name, lane.colour),
            clips,
            (&self.selected, enabled),
        );
        if self.edit_tool != crate::edit_tools::EditTool::Pointer {
            if enabled && response.hovered() {
                ui.ctx().set_cursor_icon(self.edit_tool.cursor());
            }
            return None;
        }
        if response.has_focus() {
            self.focus = Some(response.id);
            self.focused_track = Some(lane.track);
        }
        if let Some((id, clip)) = clip_focus {
            self.focus = Some(id);
            self.focused_track = Some(lane.track);
            if ui.input_mut(|input| input.consume_key(Modifiers::NONE, Key::Enter)) {
                if !self.selected.contains(&clip) {
                    self.selected = BTreeSet::from([clip]);
                }
                self.open_roll = Some(clip);
            }
        }
        if response.has_focus()
            && let Some(id) = self.selected.first().copied()
            && ui.input_mut(|input| input.consume_key(Modifiers::NONE, Key::Enter))
        {
            self.open_roll = Some(id);
        }
        if enabled
            && self.drag.is_none()
            && let Some((clip, edge)) = response.hover_pos().and_then(hit)
        {
            viewport.edge_handles(ui, lane.rect, clip, edge);
            if let Some(repeat) = edge {
                ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeHorizontal);
                let (label, shortcut) = labels(if repeat {
                    Command::LoopClipLonger
                } else {
                    Command::ResizeClipLonger
                });
                crate::primitives::tooltip::command(response.clone(), label, &shortcut);
            } else {
                ui.ctx().set_cursor_icon(egui::CursorIcon::Grab);
            }
        }
        let bypass = ui.input(|input| input.modifiers.alt);
        let tick_at = |x| viewport.tick_at(x - lane.rect.left());
        let snapped = |tick| {
            if bypass {
                tick
            } else {
                self.settings.snap.nearest(timeline, tick)
            }
        };
        if enabled
            && response.drag_started_by(egui::PointerButton::Primary)
            && let Some(pos) = ui.input(|input| input.pointer.press_origin())
        {
            let additive = ui.input(|input| input.modifiers.command);
            self.drag = Some(if let Some((clip, edge)) = hit(pos) {
                if !self.selected.contains(&clip.id()) {
                    if !additive {
                        self.selected.clear();
                    }
                    self.selected.insert(clip.id());
                }
                if let Some(repeat) = edge {
                    Drag::Edge {
                        clip: clip.id(),
                        repeat,
                        grab_offset: clip.end.saturating_sub(tick_at(pos.x)),
                    }
                } else {
                    Drag::Move {
                        track: lane.track,
                        tick: clip.start,
                        grab: tick_at(pos.x),
                    }
                }
            } else {
                Drag::Marquee {
                    start: pos,
                    additive,
                }
            });
            response.request_focus();
            self.focus = Some(response.id);
            self.focused_track = Some(lane.track);
        }
        if (response.clicked() || response.secondary_clicked())
            && let Some(pos) = response.interact_pointer_pos()
        {
            response.request_focus();
            self.focus = Some(response.id);
            self.focused_track = Some(lane.track);
            let target = viewport
                .clip_at(lane.rect, clips, pos)
                .map(|clip| clip.id());
            if response.secondary_clicked() {
                self.menu_anchor = None;
                self.menu_target = Some((lane.track, snapped(tick_at(pos.x)), target.is_none()));
                if let Some(id) = target.filter(|id| !self.selected.contains(id)) {
                    self.selected = BTreeSet::from([id]);
                }
            } else {
                self.menu_target = None;
                let additive = ui.input(|input| input.modifiers.command);
                if response.double_clicked()
                    && let Some(id) = target
                {
                    if let Some((_, previous)) =
                        self.before_click.take().filter(|(last, _)| *last == id)
                    {
                        self.selected = previous;
                    }
                    self.selected.insert(id);
                    self.open_roll = Some(id);
                    return None;
                }
                self.before_click = target
                    .filter(|id| self.selected.contains(id))
                    .map(|id| (id, self.selected.clone()));
                if !additive {
                    self.selected.clear();
                }
                if let Some(id) = target {
                    if !self.selected.insert(id) && additive {
                        self.selected.remove(&id);
                    }
                } else if enabled && response.double_clicked() {
                    self.create_at = Some((lane.track, snapped(tick_at(pos.x))));
                    return Some(Command::CreateClip);
                }
            }
        }
        let open = self.gallery_menu == Some(lane.track)
            || (clip_focus.is_some() || response.has_focus())
                && ui.input_mut(|input| input.consume_key(Modifiers::SHIFT, Key::F10));
        if open {
            self.gallery_menu = None;
            let clip = clip_focus
                .map(|(_, clip)| clip)
                .or_else(|| self.selected.first().copied())
                .and_then(|clip| arrangement.find_clip(clip))
                .filter(|(track, _)| *track == lane.track)
                .map(|(_, clip)| clip);
            if let Some(clip) = clip.filter(|clip| !self.selected.contains(&clip.id())) {
                self.selected = BTreeSet::from([clip.id()]);
            }
            let anchor = clip.map_or(lane.visible.center(), |clip| {
                viewport
                    .clip_rect(lane.rect, [clip.start, clip.end])
                    .intersect(lane.visible)
                    .center()
            });
            self.menu_anchor = Some((lane.track, anchor));
            self.menu_target = Some((lane.track, snapped(playhead), clip.is_none()));
        }
        if open || response.context_menu_opened() || response.secondary_clicked() {
            let commands = if self
                .menu_target
                .is_some_and(|(track, _, empty)| track == lane.track && empty)
            {
                &[Command::CreateClip][..]
            } else {
                &CLIP_MENU[..]
            };
            let rows = commands.iter().map(|&command| {
                let (label, shortcut) = labels(command);
                let available = match command {
                    Command::SplitClips => self.selected.iter().any(|id| {
                        arrangement
                            .find_clip(*id)
                            .is_some_and(|(_, clip)| clip.start < playhead && playhead < clip.end)
                    }),
                    Command::CreateClip => true,
                    _ => !self.selected.is_empty(),
                };
                (label, shortcut, enabled && available)
            });
            let anchor = self
                .menu_anchor
                .filter(|(track, _)| *track == lane.track)
                .map(|(_, anchor)| anchor);
            if let Some(index) = timeline::clip_menu(&response, rows, anchor, open) {
                let command = commands[index];
                if command == Command::CreateClip {
                    self.create_at = self.menu_target.map(|(track, tick, _)| (track, tick));
                }
                return Some(command);
            }
        }
        None
    }

    pub fn finish_frame(
        &mut self,
        ui: &Ui,
        lanes: &[Lane],
        viewport: &Viewport,
        timeline: &Timeline,
        arrangement: &Arrangement,
        enabled: bool,
    ) -> Result<Option<ClipEdit>, &'static str> {
        if self.edit_tool != crate::edit_tools::EditTool::Pointer {
            self.drag = None;
            return Ok(self.tool_frame(ui, lanes, viewport, timeline, arrangement, enabled));
        }
        self.tool_stroke = None;
        if !enabled {
            self.drag = None;
        }
        let Some(first) = lanes.first() else {
            return Ok(None);
        };
        let (pointer, down, released, bypass) = ui.input(|input| {
            (
                input.pointer.interact_pos(),
                input.pointer.primary_down(),
                input.pointer.primary_released(),
                input.modifiers.alt,
            )
        });
        let snap = if bypass {
            Snap::Off
        } else {
            self.settings.snap
        };
        let tick_at = |x| viewport.tick_at(x - first.rect.left());
        let mut edit = None;
        if let (Some(drag), Some(pointer)) = (&self.drag, pointer) {
            match *drag {
                Drag::Marquee { start, additive } => {
                    let rect = Rect::from_two_pos(start, pointer);
                    if released {
                        if !additive {
                            self.selected.clear();
                        }
                        for lane in lanes.iter().filter(|lane| lane.visible.intersects(rect)) {
                            for clip in arrangement.clips(lane.track) {
                                if viewport
                                    .clip_rect(lane.rect, [clip.start, clip.end])
                                    .intersect(lane.visible)
                                    .intersects(rect)
                                {
                                    self.selected.insert(clip.id());
                                }
                            }
                        }
                    } else {
                        let bounds = lanes
                            .iter()
                            .fold(Rect::NOTHING, |bounds, lane| bounds.union(lane.visible));
                        timeline::marquee(ui, bounds, rect);
                    }
                }
                Drag::Move { track, tick, grab } => {
                    if down {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::Grabbing);
                    }
                    if let Some(index) = lanes.iter().position(|lane| lane.track == track)
                        && let Some(target) = lanes
                            .iter()
                            .position(|lane| lane.visible.y_range().contains(pointer.y))
                    {
                        let delta = target as isize - index as isize;
                        let destinations = self
                            .selected
                            .iter()
                            .map(|&id| {
                                let (track, _) = arrangement.find_clip(id)?;
                                let index = lanes.iter().position(|lane| lane.track == track)?;
                                Some((id, lanes.get(index.checked_add_signed(delta)?)?.track))
                            })
                            .collect::<Option<Vec<_>>>();
                        if let Some(destinations) = destinations {
                            let requested = (tick as i64 + tick_at(pointer.x) as i64 - grab as i64)
                                .clamp(0, MAX_TICK as i64)
                                as u64;
                            let offset = snap.nearest(timeline, requested) as i64 - tick as i64;
                            edit = Some(ClipEdit::Move {
                                destinations,
                                delta: offset,
                            });
                        }
                    }
                }
                Drag::Edge {
                    clip,
                    repeat,
                    grab_offset,
                } => {
                    if down {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeHorizontal);
                    }
                    let pointer_tick = tick_at(pointer.x);
                    if let Some((_, item)) = arrangement.find_clip(clip) {
                        let end = if repeat {
                            item.loop_end(pointer_tick + grab_offset)
                        } else {
                            snap.nearest(timeline, pointer_tick)
                        };
                        edit = Some(ClipEdit::Resize { clip, end, repeat });
                    }
                }
            }
        }
        if let Some(preview) = edit.as_ref().or(self.pending.as_ref()) {
            for lane in lanes.iter().filter(|lane| lane.visible.is_positive()) {
                let paint = |range: [u64; 2], tick: u64, verb, free| {
                    let position = timeline.position(tick.min(MAX_TICK));
                    let label = format!(
                        "{verb}  {}.{}.{}{}",
                        position.bar,
                        position.beat,
                        position.tick,
                        if free { "  ·  Free" } else { "" }
                    );
                    viewport.edit_preview(
                        ui,
                        [lane.rect, lane.visible],
                        lane.colour,
                        crate::primitives::timeline::EditPreview {
                            range,
                            tick,
                            snap: !free,
                            label: &label,
                        },
                    );
                };
                match preview {
                    ClipEdit::Move {
                        destinations,
                        delta,
                    } => {
                        for &(id, _) in destinations
                            .iter()
                            .filter(|(_, track)| *track == lane.track)
                        {
                            if let Some((_, clip)) = arrangement.find_clip(id)
                                && let (Some(start), Some(end)) = (
                                    clip.start.checked_add_signed(*delta),
                                    clip.end.checked_add_signed(*delta),
                                )
                            {
                                paint([start, end], start, "Move", snap == Snap::Off);
                            }
                        }
                    }
                    ClipEdit::Resize { clip, end, repeat } => {
                        if let Some((track, clip)) = arrangement.find_clip(*clip)
                            && track == lane.track
                            && *end > clip.start
                        {
                            paint(
                                [clip.start, *end],
                                *end,
                                if *repeat { "Loop" } else { "Resize" },
                                !repeat && snap == Snap::Off,
                            );
                            if down && matches!(self.drag, Some(Drag::Edge { .. })) {
                                viewport.midi_edge_handles(
                                    ui,
                                    lane.rect,
                                    [clip.start, *end],
                                    Some(*repeat),
                                );
                            }
                        }
                    }
                    _ => {}
                }
            }
        }
        let outside_tracks =
            released && edit.is_none() && matches!(self.drag, Some(Drag::Move { .. }));
        if !down {
            self.drag = None;
        }
        if outside_tracks {
            return Err("The selection cannot be moved to those tracks.");
        }
        Ok(edit.filter(|_| released))
    }
}

impl App {
    pub fn clip_command_enabled(&self, command: Command) -> bool {
        use Command::*;
        let selected = &self.arrangement_ui.selected;
        let arrangement = &self.view.project.midi;
        let tick = self.view.transport.audible_tick;
        match command {
            SelectAllClips => !arrangement.tracks.is_empty(),
            CreateClip => self.view.edit_history.available && !self.view.project.tracks.is_empty(),
            SplitClips => {
                self.view.edit_history.available
                    && selected.iter().any(|&id| {
                        arrangement
                            .find_clip(id)
                            .is_some_and(|(_, clip)| clip.start < tick && tick < clip.end)
                    })
            }
            ResizeClipShorter | ResizeClipLonger | LoopClipShorter | LoopClipLonger => {
                self.view.edit_history.available && selected.len() == 1
            }
            _ => self.view.edit_history.available && !selected.is_empty(),
        }
    }

    pub fn dispatch_clip_command(&mut self, command: Command) {
        use Command::*;
        let arrangement = &self.view.project.midi;
        let timeline = &self.view.project.timeline;
        let snap = self.arrangement_ui.settings.snap;
        let selected: Vec<_> = self.arrangement_ui.selected.iter().copied().collect();
        let tick = self.view.transport.audible_tick;
        let edit = match command {
            SelectAllClips => {
                self.arrangement_ui.selected = arrangement
                    .tracks
                    .values()
                    .flatten()
                    .map(|clip| clip.id())
                    .collect();
                return;
            }
            CreateClip => {
                let target = self.arrangement_ui.create_at.take().or_else(|| {
                    self.arrangement_ui
                        .focused_track
                        .or(self.view.selected)
                        .map(|id| (id, snap.nearest(timeline, tick)))
                });
                let Some((track, start)) = target else { return };
                let end = (start + snap_step_for_bar(timeline, start)).min(MAX_TICK);
                ClipEdit::Create { track, start, end }
            }
            SplitClips => ClipEdit::Split {
                clips: selected,
                tick,
                confirmed: false,
            },
            DuplicateClips => ClipEdit::Duplicate(selected),
            DeleteClips => ClipEdit::Delete(selected),
            MoveClipsLeft | MoveClipsRight => {
                let anchor = selected
                    .iter()
                    .filter_map(|&id| arrangement.find_clip(id))
                    .map(|(_, clip)| clip.start)
                    .min()
                    .unwrap_or(tick);
                let step = snap.step(timeline, anchor) as i64;
                let destinations = selected
                    .into_iter()
                    .filter_map(|id| arrangement.find_clip(id).map(|(track, _)| (id, track)))
                    .collect();
                let delta = if command == MoveClipsLeft {
                    -step
                } else {
                    step
                };
                ClipEdit::Move {
                    destinations,
                    delta,
                }
            }
            MoveClipsUp | MoveClipsDown => {
                let tracks: Vec<_> = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .filter(|track| track.is_instrument())
                    .collect();
                let step = if command == MoveClipsUp { -1 } else { 1 };
                let destinations = selected
                    .into_iter()
                    .map(|id| {
                        let (track, _) = arrangement.find_clip(id)?;
                        let index = tracks.iter().position(|candidate| candidate.id == track)?;
                        Some((id, tracks.get(index.checked_add_signed(step)?)?.id))
                    })
                    .collect::<Option<Vec<_>>>();
                let Some(destinations) = destinations else {
                    self.status =
                        "The selection cannot be moved past the first or last track.".into();
                    return;
                };
                ClipEdit::Move {
                    destinations,
                    delta: 0,
                }
            }
            ResizeClipShorter | ResizeClipLonger | LoopClipShorter | LoopClipLonger => {
                let Some((_, clip)) = selected.first().and_then(|&id| arrangement.find_clip(id))
                else {
                    return;
                };
                let repeat = matches!(command, LoopClipShorter | LoopClipLonger);
                let step = if repeat {
                    1
                } else {
                    snap.step(timeline, clip.end)
                };
                let end = if matches!(command, ResizeClipShorter | LoopClipShorter) {
                    clip.end.saturating_sub(step)
                } else {
                    (clip.end + step).min(MAX_TICK)
                };
                ClipEdit::Resize {
                    clip: clip.id(),
                    end,
                    repeat,
                }
            }
            _ => return,
        };
        self.commit_clip_edit(edit);
    }

    pub fn commit_clip_edit(&mut self, edit: ClipEdit) {
        if !self.view.edit_history.available || self.busy_since.is_some() {
            self.status =
                "Stop transport and wait for instrument loads before editing clips.".into();
            return;
        }
        let expected = self.view.project.midi.clone();
        if let ClipEdit::Split {
            clips,
            tick,
            confirmed: false,
        } = &edit
            && expected.split_crosses_notes(clips, *tick)
        {
            self.confirm = Some(Confirm::SplitClips(
                expected,
                ClipEdit::Split {
                    clips: clips.clone(),
                    tick: *tick,
                    confirmed: true,
                },
            ));
            return;
        }
        self.send_clip_edit(expected, edit);
    }

    pub fn send_clip_edit(&mut self, expected: Arc<Arrangement>, edit: ClipEdit) {
        self.send(Action::EditClips {
            expected,
            edit: edit.clone(),
        });
        if self.busy_since.is_some() {
            self.arrangement_ui.pending = Some(edit);
        }
    }
}

fn snap_step_for_bar(timeline: &Timeline, tick: u64) -> u64 {
    timeline.section_at(tick).1.bar_ticks()
}

#[cfg(test)]
mod tests;
