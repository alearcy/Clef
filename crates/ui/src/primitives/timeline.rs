use crate::theme;
use clef_model::{
    midi::{Clip, ClipId, Snap},
    timeline::{MAX_TICK, QUARTER, Timeline},
};
use clef_session::{NoteMark, NotePreview};
use eframe::egui::{
    self, Align2, Color32, FontId, Id, Key, Modifiers, Pos2, Rect, Response, Sense, Stroke, Ui,
};
use std::collections::BTreeSet;

pub const RULER_HEIGHT: f32 = 24.0;
pub const LOOP_HEIGHT: f32 = 10.0;
/// T41 round 3 (S11): height of the second ruler (time, samples or SMPTE).
pub const UNIT_RULER_HEIGHT: f32 = 18.0;
/// Least spacing between two labelled marks of the second ruler, in points.
const UNIT_LABEL_SPACING: f32 = 96.0;
const MIN_GRID_PIXELS: f64 = 7.0;
const LOCATOR_TARGET: f32 = 5.0;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum HorizontalEdge {
    Left,
    Right,
}

impl HorizontalEdge {
    pub(crate) fn x(self, area: Rect) -> f32 {
        match self {
            Self::Left => area.left(),
            Self::Right => area.right(),
        }
    }

    /// Keep a central move target even when both edges are editable. A viewport boundary never
    /// stands in for an item edge that is offscreen.
    pub(crate) fn hit(self, area: Rect, visible: Rect, point: Pos2, limit: f32) -> bool {
        let x = self.x(area);
        let width = area.intersect(visible).width() / 3.0;
        area.contains(point)
            && visible.contains(point)
            && visible.x_range().contains(x)
            && (point.x - x).abs() <= width.min(limit)
    }
}
const NOTE_TOP: f32 = 17.0;
const NOTE_BOTTOM: f32 = 4.0;
const NOTE_STROKE: f32 = 1.5;

pub struct Viewport {
    offset: u64,
    pixels_per_tick: f64,
    lines: Vec<GridLine>,
}

struct GridLine {
    x: f32,
    bar: Option<u32>,
    label: bool,
}

impl Viewport {
    #[cfg(test)]
    pub fn new(timeline: &Timeline, offset: u64, zoom: f32, width: f32) -> Self {
        Self::with_snap(timeline, offset, zoom, width, Snap::Beat)
    }

    pub fn with_snap(timeline: &Timeline, offset: u64, zoom: f32, width: f32, snap: Snap) -> Self {
        let pixels_per_tick = f64::from(zoom) / QUARTER as f64;
        let mut viewport = Self {
            offset,
            pixels_per_tick,
            lines: Vec::new(),
        };
        let end = viewport.tick_at(width);
        let mut sections = timeline.sections().peekable();
        while let Some((start, tempo)) = sections.next() {
            let section_end = sections.peek().map_or(MAX_TICK + 1, |(tick, _)| *tick);
            let first = start.max(offset);
            let end = end.min(section_end - 1);
            if first > end {
                continue;
            }
            let bar = tempo.bar_ticks();
            let beat = if snap == Snap::Off {
                tempo.beat_ticks()
            } else {
                snap.step(timeline, start)
            };
            let bar_pixels = bar as f64 * pixels_per_tick;
            let label_stride = (36.0 / bar_pixels).ceil().max(1.0) as u64;
            let (step, origin) = if beat as f64 * pixels_per_tick >= MIN_GRID_PIXELS {
                (beat, start)
            } else {
                (
                    (MIN_GRID_PIXELS / bar_pixels).ceil().max(1.0) as u64 * bar,
                    start,
                )
            };
            let mut tick = origin + (first - origin).div_ceil(step) * step;
            while tick <= end {
                let relative = tick - start;
                let bar_index = relative / bar;
                viewport.lines.push(GridLine {
                    x: viewport.x(tick),
                    bar: relative
                        .is_multiple_of(bar)
                        .then_some(tempo.bar + bar_index as u32),
                    label: bar_index.is_multiple_of(label_stride) || tick == start,
                });
                tick += step;
            }
            if step < bar && !bar.is_multiple_of(step) {
                let mut tick = start + (first - start).div_ceil(bar) * bar;
                while tick <= end {
                    let bar_index = (tick - start) / bar;
                    if !(tick - start).is_multiple_of(step) {
                        viewport.lines.push(GridLine {
                            x: viewport.x(tick),
                            bar: Some(tempo.bar + bar_index as u32),
                            label: bar_index.is_multiple_of(label_stride),
                        });
                    }
                    tick += bar;
                }
            }
        }
        viewport
    }

    pub fn x(&self, tick: u64) -> f32 {
        ((tick as f64 - self.offset as f64) * self.pixels_per_tick) as f32
    }

    pub fn tick_at(&self, x: f32) -> u64 {
        (self.offset as f64 + f64::from(x) / self.pixels_per_tick)
            .round()
            .clamp(0.0, MAX_TICK as f64) as u64
    }

    /// The first visible tick after zooming to `zoom` points per quarter with the tick under
    /// `anchor` (points from the lane's left edge) kept in place.
    pub fn offset_for_zoom(&self, zoom: f32, anchor: f32) -> u64 {
        let anchored = self.offset as f64 + f64::from(anchor) / self.pixels_per_tick;
        let next = f64::from(anchor) * QUARTER as f64 / f64::from(zoom);
        (anchored - next).round().clamp(0.0, MAX_TICK as f64) as u64
    }

    /// The first visible tick after scrolling the view by `dx` points (positive moves later).
    pub fn offset_scrolled(&self, dx: f32) -> u64 {
        (self.offset as f64 + f64::from(dx) / self.pixels_per_tick)
            .round()
            .clamp(0.0, MAX_TICK as f64) as u64
    }

    pub fn ruler(
        &self,
        ui: &mut Ui,
        width: f32,
        tick: u64,
        timeline: &Timeline,
        enabled: bool,
    ) -> (Option<u64>, u64) {
        let (rect, response) = allocate(ui, width, RULER_HEIGHT, enabled);
        response.widget_info(|| {
            egui::WidgetInfo::labeled(egui::WidgetType::Button, enabled, "Timeline ruler")
        });
        let painter = ui.painter_at(rect);
        painter.rect_filled(rect, 0.0, theme::FIELD);
        for line in &self.lines {
            let x = rect.left() + line.x;
            let y = if line.bar.is_some() {
                rect.center().y
            } else {
                rect.bottom() - 5.0
            };
            painter.vline(x, y..=rect.bottom(), Stroke::new(1.0_f32, theme::SECONDARY));
            if let Some(bar) = line.bar.filter(|_| line.label) {
                painter.text(
                    Pos2::new(x + 3.0, rect.top() + 2.0),
                    Align2::LEFT_TOP,
                    bar,
                    FontId::proportional(theme::text::SMALL),
                    theme::TEXT,
                );
            }
        }
        let pointer = response.interact_pointer_pos();
        let preview = pointer
            .filter(|_| response.dragged())
            .map(|pos| self.tick_at(pos.x - rect.left()));
        let shown = preview.unwrap_or(tick);
        paint_focus(ui, &response);
        if enabled && (response.clicked() || response.drag_stopped()) {
            let locate = pointer
                .map(|pos| self.tick_at(pos.x - rect.left()))
                .or(Some(tick));
            return (locate, shown);
        }
        if enabled && response.has_focus() {
            let locate = ui.input_mut(|input| {
                if input.consume_key(Modifiers::NONE, Key::ArrowLeft) {
                    let previous = tick.saturating_sub(1);
                    let (start, tempo) = timeline.section_at(previous);
                    Some(start + (previous - start) / tempo.beat_ticks() * tempo.beat_ticks())
                } else if input.consume_key(Modifiers::NONE, Key::ArrowRight) {
                    let (start, tempo) = timeline.section_at(tick);
                    Some(
                        (start + ((tick - start) / tempo.beat_ticks() + 1) * tempo.beat_ticks())
                            .min(MAX_TICK),
                    )
                } else {
                    None
                }
            });
            return (locate, shown);
        }
        (None, shown)
    }

    /// T41 round 3 (S11): the second ruler, marking `unit` (time, samples, or SMPTE at
    /// `fps`) over the same view as the bars ruler. Marks fall on round values of the unit,
    /// spaced at least `UNIT_LABEL_SPACING` apart. Display only.
    pub fn unit_ruler(
        &self,
        ui: &mut Ui,
        width: f32,
        timeline: &Timeline,
        unit: clef_model::project::SecondCounter,
        fps: u8,
        rate: u32,
    ) {
        use clef_model::project::SecondCounter;
        let (rect, response) = ui.allocate_exact_size(
            egui::vec2(width.max(1.0), UNIT_RULER_HEIGHT),
            Sense::hover(),
        );
        let name = super::transport::second_counter_label(unit, fps);
        response.widget_info(|| {
            egui::WidgetInfo::labeled(egui::WidgetType::Label, true, format!("{name} ruler"))
        });
        let painter = ui.painter_at(rect);
        painter.rect_filled(rect, 0.0, theme::CANVAS);
        painter.hline(
            rect.x_range(),
            rect.top() + 0.5,
            Stroke::new(1.0_f32, theme::FIELD),
        );
        let rate = if rate == 0 { 48_000 } else { rate };
        let first_tick = self.tick_at(0.0);
        let last_tick = self.tick_at(width);
        let first = timeline.nanos(first_tick);
        let last = timeline.nanos(last_tick);
        let span = last.saturating_sub(first).max(1);
        let least = span as f64 * f64::from(UNIT_LABEL_SPACING) / f64::from(width.max(1.0));
        let step = unit_step(unit, fps, rate, least);
        // The x of a time: the first tick at or after it, found by bisection (the tempo map
        // makes time monotonic in ticks).
        let x_of = |nanos: u128| {
            let (mut low, mut high) = (first_tick, last_tick.max(first_tick + 1));
            while low < high {
                let middle = low + (high - low) / 2;
                if timeline.nanos(middle) < nanos {
                    low = middle + 1;
                } else {
                    high = middle;
                }
            }
            rect.left() + self.x(low)
        };
        let mut mark = first.div_ceil(step) * step;
        let mut drawn = 0;
        while mark <= last && drawn < 200 {
            let x = x_of(mark);
            painter.vline(
                x,
                rect.center().y..=rect.bottom(),
                Stroke::new(1.0_f32, theme::SECONDARY),
            );
            let text = match unit {
                SecondCounter::Samples => format!(
                    "{}",
                    (mark * u128::from(rate) + 500_000_000) / 1_000_000_000
                ),
                SecondCounter::Time if step < 1_000_000_000 => {
                    super::transport::second_counter_text(unit, fps, mark, rate)
                }
                SecondCounter::Time => {
                    let text = super::transport::second_counter_text(unit, fps, mark, rate);
                    text.trim_end_matches(".000").to_owned()
                }
                SecondCounter::Smpte => {
                    super::transport::second_counter_text(unit, fps, mark, rate)
                }
            };
            painter.text(
                Pos2::new(x + 3.0, rect.top() + 2.0),
                Align2::LEFT_TOP,
                text,
                FontId::proportional(theme::text::CAPTION),
                theme::SECONDARY,
            );
            mark += step;
            drawn += 1;
        }
    }

    pub fn loop_band(
        &self,
        ui: &mut Ui,
        width: f32,
        timeline: &Timeline,
        enabled: bool,
        gesture: &mut Option<LoopGesture>,
        pending: Option<[u64; 2]>,
    ) -> Option<[u64; 2]> {
        let (fill, grips) = if timeline.looping {
            (theme::LOOP_ACTIVE, theme::LOOP_ACTIVE)
        } else {
            (theme::ACCENT.gamma_multiply(0.25), theme::ACCENT)
        };
        self.locator_band(
            ui,
            [width, LOOP_HEIGHT],
            (timeline, timeline.loop_range),
            ("Loop", [fill, grips]),
            enabled,
            gesture,
            pending,
        )
    }

    /// T14 U4: the Punch row of the locator band (D90): `danger` at 60 % while punch is on,
    /// 25 % while off; drawn and edited like the loop range.
    pub fn punch_band(
        &self,
        ui: &mut Ui,
        width: f32,
        timeline: &Timeline,
        enabled: bool,
        gesture: &mut Option<LoopGesture>,
        pending: Option<[u64; 2]>,
    ) -> Option<[u64; 2]> {
        let alpha = if timeline.punch { 0.6 } else { 0.25 };
        self.locator_band(
            ui,
            [width, LOOP_HEIGHT],
            (timeline, timeline.punch_range),
            (
                "Punch",
                [theme::DANGER.gamma_multiply(alpha), theme::DANGER],
            ),
            enabled,
            gesture,
            pending,
        )
    }

    #[allow(clippy::too_many_arguments)]
    fn locator_band(
        &self,
        ui: &mut Ui,
        [width, height]: [f32; 2],
        (timeline, range): (&Timeline, [u64; 2]),
        (name, [fill, grips]): (&str, [Color32; 2]),
        enabled: bool,
        gesture: &mut Option<LoopGesture>,
        pending: Option<[u64; 2]>,
    ) -> Option<[u64; 2]> {
        let (rect, response) = allocate(ui, width, height, enabled);
        let label = format!("{name} locators");
        response
            .widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Button, enabled, &label));
        let range = pending.unwrap_or(range);
        let edges = range.map(|tick| rect.left() + self.x(tick));
        let visible = rect.intersect(ui.clip_rect());
        let mut completed = None;
        let mut target = None;
        if !enabled || ui.input(|i| i.key_pressed(Key::Escape)) {
            *gesture = None;
        } else {
            if response.drag_started()
                && let Some(origin) = ui.input(|i| i.pointer.press_origin())
            {
                *gesture = Some(LoopGesture {
                    kind: LoopEdit::at(visible, edges, origin.x),
                    anchor: self.tick_at(origin.x - rect.left()),
                    range,
                    preview: range,
                });
            }
            if let Some(edit) = gesture.as_mut()
                && let Some(pos) = response.interact_pointer_pos()
            {
                let free = ui.input(|i| i.modifiers.alt);
                edit.update(self.tick_at(pos.x - rect.left()), timeline, free);
            }
            if response.drag_stopped() {
                completed = gesture.take().map(|edit| edit.preview);
            }
            target = gesture.as_ref().map(|edit| edit.kind).or_else(|| {
                response
                    .hover_pos()
                    .map(|pos| LoopEdit::at(visible, edges, pos.x))
            });
            let cursor = match target {
                Some(LoopEdit::Left | LoopEdit::Right) => Some(egui::CursorIcon::ResizeHorizontal),
                Some(LoopEdit::Move) if gesture.is_some() => Some(egui::CursorIcon::Grabbing),
                Some(LoopEdit::Move) => Some(egui::CursorIcon::Grab),
                _ => None,
            };
            if let Some(cursor) = cursor {
                ui.ctx().set_cursor_icon(cursor);
            }
        }
        let completed = completed.filter(|[left, right]| left < right);
        let display = completed
            .or_else(|| gesture.as_ref().map(|edit| edit.preview))
            .unwrap_or(range);
        let area = Rect::from_min_max(
            Pos2::new(rect.left() + self.x(display[0]), rect.top()),
            Pos2::new(rect.left() + self.x(display[1]), rect.bottom()),
        );
        let painter = ui.painter_at(rect);
        painter.rect_filled(rect, 0.0, theme::CANVAS);
        if area.intersects(rect) {
            painter.rect_filled(area.intersect(rect), 0.0, fill);
        }
        for (x, edge) in [
            (area.left(), LoopEdit::Left),
            (area.right(), LoopEdit::Right),
        ] {
            if visible.x_range().contains(x) {
                let width: f32 = if target == Some(edge) { 4.0 } else { 2.0 };
                if target == Some(edge) {
                    painter.vline(x, rect.y_range(), Stroke::new(6.0_f32, theme::CANVAS));
                }
                painter.vline(x, rect.y_range(), Stroke::new(width, grips));
            }
        }
        paint_focus(ui, &response);
        response.on_hover_text(format!(
            "{name} locators. Drag to draw, move, or resize. Option bypasses beat snap."
        ));
        completed
    }

    pub fn lane_grid(&self, ui: &Ui, rect: Rect) {
        ui.painter_at(rect).rect_filled(rect, 0.0, theme::CANVAS);
        self.grid_lines(ui, rect);
    }

    pub fn grid_lines(&self, ui: &Ui, rect: Rect) {
        let painter = ui.painter_at(rect);
        for line in &self.lines {
            painter.vline(
                rect.left() + line.x,
                rect.y_range(),
                Stroke::new(
                    1.0_f32,
                    theme::SECONDARY.gamma_multiply(if line.bar.is_some() { 0.25 } else { 0.12 }),
                ),
            );
        }
    }

    pub fn clip_rect(&self, lane: Rect, [start, end]: [u64; 2]) -> Rect {
        let left = lane.left() + self.x(start);
        let right = lane.left() + self.x(end);
        Rect::from_min_max(
            Pos2::new(left, lane.top() + 4.0),
            Pos2::new(right.max(left + 1.0), lane.bottom() - 4.0),
        )
        .intersect(lane)
    }

    fn notes(
        &self,
        painter: &egui::Painter,
        [lane, area]: [Rect; 2],
        marks: impl Iterator<Item = NoteMark>,
        pitch: [f32; 2],
        ink: egui::Color32,
        playhead: u64,
    ) {
        let top = area.top() + NOTE_TOP;
        let bottom = area.bottom() - NOTE_BOTTOM;
        for mark in marks {
            let left = lane.left() + self.x(mark.start);
            let end = mark.end.unwrap_or(playhead).max(mark.start + 1);
            let right = (lane.left() + self.x(end)).max(left + 1.0);
            if left >= area.right() || right <= area.left() {
                continue;
            }
            let position = (f32::from(mark.key) - pitch[0]) / (pitch[1] - pitch[0]);
            let y = bottom - position * (bottom - top);
            painter.hline(
                left.max(area.left())..=right.min(area.right()),
                y,
                Stroke::new(NOTE_STROKE, ink),
            );
        }
    }

    pub fn clips(
        &self,
        ui: &Ui,
        lane: Rect,
        timeline: &Timeline,
        (track, colour): (&str, Color32),
        clips: &[Clip],
        selection: (&BTreeSet<ClipId>, bool),
    ) -> Option<(Id, ClipId)> {
        if !ui.is_rect_visible(lane) {
            return None;
        }
        let stop = self.tick_at(lane.width());
        let mut visible: Vec<_> = clips
            .iter()
            .take_while(|clip| clip.start <= stop)
            .filter(|clip| clip.end > self.offset)
            .collect();
        visible.sort_by_key(|clip| clip.layer());
        let mut focus = None;
        for clip in visible {
            let area = self.clip_rect(lane, [clip.start, clip.end]);
            if !area.is_positive() {
                continue;
            }
            let painter = ui.painter_at(area);
            painter.rect_filled(area, 3.0, colour);
            let label = theme::foreground_on(colour);
            let marks = || {
                clip.active_events()
                    .filter(|event| event.tick < clip.end)
                    .filter_map(|event| {
                        let mut mark = NoteMark::from_event(event)?;
                        let end = clip.playback_run(event.tick)[1];
                        mark.end = mark.end.map(|tick| tick.min(end));
                        Some(mark)
                    })
            };
            let pitch = pitch_range(marks());
            self.notes(&painter, [lane, area], marks(), pitch, label, clip.end);
            if let (Some(period), Some(end)) = (clip.cycle(), clip.repeat_end()) {
                let minimum_step = (8.0 / (period as f64 * self.pixels_per_tick))
                    .ceil()
                    .max(1.0) as u64;
                let step = period * minimum_step;
                let origin = clip.start + period - clip.repeat_phase();
                let first = self.offset.saturating_sub(origin).div_ceil(step);
                for tick in (origin + first * step..end.min(stop + 1)).step_by(step as usize) {
                    let x = lane.left() + self.x(tick);
                    painter.vline(
                        x,
                        area.y_range(),
                        Stroke::new(1.0_f32, label.gamma_multiply(0.5)),
                    );
                }
            }
            let takes = clip.takes.len();
            // The title needs a line of its own above the note marks.
            if area.width() >= 32.0 && area.height() >= 32.0 {
                let font = FontId::proportional(theme::text::SMALL);
                let title = if takes == 1 {
                    "MIDI".into()
                } else {
                    format!("MIDI · {takes} takes")
                };
                let width = area.width() - 12.0;
                let mut text = painter.layout_no_wrap(title, font.clone(), label);
                if text.size().x > width && takes > 1 {
                    text = painter.layout_no_wrap("MIDI".into(), font, label);
                }
                if text.size().x <= width {
                    painter.galley(area.left_top() + egui::vec2(6.0, 5.0), text, label);
                }
            }
            let pos = |tick| {
                let pos = timeline.position(tick);
                format!("{}.{:02}.{:04}", pos.bar, pos.beat, pos.tick)
            };
            let name = format!(
                "{track}, MIDI clip, {} to {}, {takes} {}",
                pos(clip.start),
                pos(clip.end),
                if takes == 1 { "take" } else { "takes" }
            );
            let response = ui.interact(
                area,
                ui.id().with(("midi clip", clip.id().0)),
                Sense::focusable_noninteractive(),
            );
            let is_selected = selection.0.contains(&clip.id());
            if is_selected {
                painter.rect_stroke(
                    area,
                    3.0,
                    Stroke::new(1.0_f32, theme::TEXT),
                    egui::StrokeKind::Inside,
                );
                if selection.1 {
                    self.edge_handles(ui, lane, clip, None);
                }
            }
            if response.has_focus() {
                focus = Some((response.id, clip.id()));
                painter.rect_stroke(
                    area,
                    3.0,
                    Stroke::new(1.0_f32, theme::ACCENT),
                    egui::StrokeKind::Inside,
                );
            }
            response.widget_info(|| {
                egui::WidgetInfo::selected(
                    egui::WidgetType::SelectableLabel,
                    true,
                    is_selected,
                    &name,
                )
            });
            response.on_hover_text(name);
        }
        focus
    }

    /// T14: draw an audio track's parts (D05, D106): muted parts first, under the others; each
    /// part's waveform from its peaks, or the missing and unavailable forms. Returns the
    /// focused part.
    pub fn audio_parts(
        &self,
        ui: &Ui,
        lane: Rect,
        timeline: &Timeline,
        (track, colour): (&str, Color32),
        parts: &[AudioPartView<'_>],
    ) -> Option<(Id, u64)> {
        if !ui.is_rect_visible(lane) {
            return None;
        }
        let stop = self.tick_at(lane.width());
        let mut focus = None;
        let order = parts
            .iter()
            .filter(|part| part.muted)
            .chain(parts.iter().filter(|part| !part.muted));
        for part in order {
            if part.start > stop || part.end <= self.offset {
                continue;
            }
            let area = self.clip_rect(lane, [part.start, part.end]);
            if !area.is_positive() {
                continue;
            }
            let painter = ui.painter_at(area);
            let small = FontId::proportional(theme::text::SMALL);
            let mut suffix = None;
            let mut second = None;
            match (&part.state, part.muted) {
                (AudioPartState::Missing, _) | (AudioPartState::Unavailable(_), _) => {
                    painter.rect_filled(area, 3.0, colour.gamma_multiply(0.2));
                    painter.rect_stroke(
                        area,
                        3.0,
                        Stroke::new(1.0_f32, colour),
                        egui::StrokeKind::Inside,
                    );
                    let (text, action) = match &part.state {
                        AudioPartState::Unavailable(rate) => {
                            (format!(" · {rate}"), "Convert Audio…")
                        }
                        _ => (" · Not found".into(), "Relink Missing Audio…"),
                    };
                    suffix = Some((text, theme::DANGER, Some(super::icons::Icon::Warning)));
                    second = Some(format!("Plays silence · {action}"));
                }
                (AudioPartState::Waveform { .. }, true) => {
                    painter.rect_filled(area, 3.0, colour.gamma_multiply(0.22));
                    dashed_rect(&painter, area.shrink(0.5), colour);
                    self.waveform(
                        &painter,
                        [lane, area],
                        timeline,
                        part,
                        theme::TEXT.gamma_multiply(0.4),
                    );
                    suffix = Some((
                        " · Muted".into(),
                        theme::TEXT,
                        Some(super::icons::Icon::Muted),
                    ));
                }
                (AudioPartState::Waveform { .. }, false) => {
                    painter.rect_filled(area, 3.0, colour);
                    let ink = theme::foreground_on(colour).gamma_multiply(0.75);
                    self.waveform(&painter, [lane, area], timeline, part, ink);
                }
            }
            // T27 (D70): fades, crossfades and comp cuts over the waveform.
            let dim = matches!(part.state, AudioPartState::Waveform { .. });
            let ink = if part.muted || !dim {
                colour
            } else {
                theme::foreground_on(colour)
            };
            self.fades(&painter, lane, area, part, ink, dim);
            let label = if part.muted || !matches!(part.state, AudioPartState::Waveform { .. }) {
                theme::TEXT
            } else {
                theme::foreground_on(colour)
            };
            if area.width() >= 32.0 && area.height() >= 18.0 {
                let mut x = area.left() + 6.0;
                let y = area.top() + 3.0;
                if let Some((_, tint, Some(icon))) = &suffix
                    && *icon == super::icons::Icon::Warning
                {
                    icon.paint(&painter, Pos2::new(x + 5.5, y + 6.5), 11.0, *tint);
                    x += 14.0;
                }
                let title = if part.takes > 0 {
                    format!("{} · {} takes", part.name, part.takes)
                } else {
                    part.name.to_owned()
                };
                // D70: the name clears the corner handle and any fade in at the start.
                let fade_end = part
                    .fade_in
                    .or(part.cross_in)
                    .map_or(area.left(), |(tick, _)| lane.left() + self.x(tick) + 6.0);
                x = x
                    .max(fade_end)
                    .min(area.right() - 24.0)
                    .max(area.left() + 6.0);
                let name = painter.layout_no_wrap(title, small.clone(), label);
                let name_width = name.size().x;
                painter.galley(Pos2::new(x, y), name, label);
                if let Some((text, tint, icon)) = suffix {
                    let galley = painter.layout_no_wrap(text, small.clone(), tint);
                    let after = x + name_width;
                    let width = galley.size().x;
                    painter.galley(Pos2::new(after, y), galley, tint);
                    if icon == Some(super::icons::Icon::Muted) {
                        super::icons::Icon::Muted.paint(
                            &painter,
                            Pos2::new(after + width + 9.0, y + 6.5),
                            11.0,
                            theme::TEXT,
                        );
                    }
                }
                if let Some(take) = part.solo
                    && part.takes > take
                {
                    let galley = painter.layout_no_wrap(
                        format!(" Solo Take {} ", take + 1),
                        small.clone(),
                        theme::BACKGROUND,
                    );
                    let at = Pos2::new(x + name_width + 6.0, y);
                    let chip = Rect::from_min_size(at, galley.size());
                    painter.rect_filled(chip, 2.0, theme::ACCENT);
                    painter.galley(at, galley, theme::BACKGROUND);
                }
                if let Some(second) = second
                    && area.height() >= 34.0
                {
                    painter.text(
                        Pos2::new(area.left() + 6.0, y + 16.0),
                        Align2::LEFT_TOP,
                        second,
                        FontId::proportional(theme::text::CAPTION),
                        theme::SECONDARY,
                    );
                }
            }
            // D106: a playing part that covers muted pieces says how many.
            let below = if part.muted {
                0
            } else {
                parts
                    .iter()
                    .filter(|other| other.muted && other.start < part.end && other.end > part.start)
                    .count()
            };
            if below > 0 && area.height() >= 34.0 {
                let text = format!("{below} muted below");
                let galley = painter.layout_no_wrap(
                    text,
                    FontId::proportional(theme::text::CAPTION),
                    theme::TEXT.gamma_multiply(0.75),
                );
                let size = egui::vec2(galley.size().x + 24.0, 15.0);
                if size.x + 8.0 <= area.width() {
                    let badge = Rect::from_min_size(
                        Pos2::new(area.left() + 4.0, area.bottom() - 4.0 - size.y),
                        size,
                    );
                    painter.rect_filled(badge, 3.0, theme::BACKGROUND.gamma_multiply(0.55));
                    super::icons::Icon::Layers.paint(
                        &painter,
                        Pos2::new(badge.left() + 9.0, badge.center().y),
                        11.0,
                        theme::TEXT.gamma_multiply(0.75),
                    );
                    painter.galley(
                        Pos2::new(
                            badge.left() + 18.0,
                            badge.center().y - galley.size().y / 2.0,
                        ),
                        galley,
                        theme::TEXT,
                    );
                }
            }
            let pos = |tick| {
                let pos = timeline.position(tick);
                format!("{}.{:02}.{:04}", pos.bar, pos.beat, pos.tick)
            };
            let state = match &part.state {
                AudioPartState::Missing => ", file not found".into(),
                AudioPartState::Unavailable(rate) => format!(", unavailable at {rate}"),
                AudioPartState::Waveform { peaks: None, .. } => ", waveform pending".into(),
                AudioPartState::Waveform { .. } => String::new(),
            };
            let name = format!(
                "{track}, audio part {}, {} to {}{}{state}",
                part.name,
                pos(part.start),
                pos(part.end),
                if part.muted { ", muted" } else { "" },
            );
            let response = ui.interact(
                area,
                ui.id().with(("audio part", part.id)),
                Sense::focusable_noninteractive(),
            );
            if part.selected {
                painter.rect_stroke(
                    area,
                    3.0,
                    Stroke::new(1.0_f32, theme::TEXT),
                    egui::StrokeKind::Inside,
                );
            }
            if response.has_focus() {
                focus = Some((response.id, part.id));
                painter.rect_stroke(
                    area,
                    3.0,
                    Stroke::new(1.0_f32, theme::ACCENT),
                    egui::StrokeKind::Inside,
                );
            }
            response.widget_info(|| {
                egui::WidgetInfo::selected(
                    egui::WidgetType::SelectableLabel,
                    true,
                    part.selected,
                    &name,
                )
            });
            response.on_hover_text(name);
        }
        focus
    }

    /// T27 (D70): a part's fade curves (the audio outside them dimmed), its crossfade X marks
    /// and its comp cuts' X marks, and the fade handles on a hovered or selected part.
    fn fades(
        &self,
        painter: &egui::Painter,
        lane: Rect,
        area: Rect,
        part: &AudioPartView<'_>,
        ink: Color32,
        dim: bool,
    ) {
        let x = |tick: u64| lane.left() + self.x(tick);
        let (left, right) = (x(part.start), x(part.end));
        let (top, bottom) = (area.top(), area.bottom());
        let curve = |from: f32, to: f32, kind: clef_model::audio::Curve, rising: bool| {
            let steps = ((to - from).abs() / 2.0).clamp(2.0, 64.0) as usize;
            (0..=steps)
                .map(|i| {
                    let t = i as f64 / steps as f64;
                    let gain = kind.rise(if rising { t } else { 1.0 - t }) as f32;
                    Pos2::new(
                        from + (to - from) * t as f32,
                        bottom - gain * (bottom - top),
                    )
                })
                .collect::<Vec<_>>()
        };
        let draw = |points: &[Pos2], shade: bool| {
            if shade && dim {
                let mut mesh = egui::Mesh::default();
                let fill = theme::CANVAS.gamma_multiply(0.45);
                for (i, point) in points.iter().enumerate() {
                    mesh.colored_vertex(Pos2::new(point.x, top), fill);
                    mesh.colored_vertex(*point, fill);
                    if i > 0 {
                        let k = (i as u32) * 2;
                        mesh.add_triangle(k - 2, k - 1, k);
                        mesh.add_triangle(k - 1, k, k + 1);
                    }
                }
                painter.add(egui::Shape::mesh(mesh));
            }
            painter.add(egui::Shape::line(
                points.to_vec(),
                Stroke::new(1.5_f32, ink),
            ));
        };
        if let Some((end, kind)) = part.fade_in {
            draw(&curve(left, x(end), kind, true), true);
        }
        if let Some((start, kind)) = part.fade_out {
            draw(&curve(x(start), right, kind, false), true);
        }
        let mark = |from: f32, to: f32, kind: clef_model::audio::Curve| {
            if to - from < 4.0 {
                painter.vline(
                    (from + to) / 2.0,
                    area.y_range(),
                    Stroke::new(1.0_f32, ink.gamma_multiply(0.5)),
                );
                return;
            }
            painter.rect_filled(
                Rect::from_x_y_ranges(from..=to, area.y_range()),
                0.0,
                theme::CANVAS.gamma_multiply(0.18),
            );
            draw(&curve(from, to, kind, true), false);
            draw(&curve(from, to, kind, false), false);
        };
        if let Some((end, kind)) = part.cross_in {
            mark(left, x(end), kind);
        }
        if let Some((start, kind)) = part.cross_out {
            mark(x(start), right, kind);
        }
        if part.solo.is_none() {
            for (from, to, kind) in &part.cuts {
                mark(x(*from), x(*to), *kind);
            }
        }
        let hovered = painter
            .ctx()
            .pointer_hover_pos()
            .is_some_and(|pos| area.contains(pos));
        if (hovered || part.selected) && area.width() >= 24.0 && area.height() >= 18.0 {
            let handle = |centre: f32| {
                let rect =
                    Rect::from_center_size(Pos2::new(centre, top + 5.0), egui::vec2(7.0, 7.0));
                painter.rect_filled(rect, 0.0, ink);
                painter.rect_stroke(
                    rect,
                    0.0,
                    Stroke::new(1.0_f32, theme::CAP_LIGHT),
                    egui::StrokeKind::Inside,
                );
            };
            if !part.crossed[0] {
                handle(
                    part.fade_in
                        .map_or(left + 4.5, |(end, _)| x(end))
                        .max(left + 4.5),
                );
            }
            if !part.crossed[1] {
                handle(
                    part.fade_out
                        .map_or(right - 4.5, |(start, _)| x(start))
                        .min(right - 4.5),
                );
            }
        }
    }

    /// The waveform of `part` under its name (D05): per pixel column the peak range from the
    /// coarsest peak level finer than a column, a 3-column maximum then a 5-column average,
    /// filled between the upper and lower edges. From the Big row height each channel of a
    /// stereo file has its own half.
    fn waveform(
        &self,
        painter: &egui::Painter,
        [lane, area]: [Rect; 2],
        timeline: &Timeline,
        part: &AudioPartView<'_>,
        ink: Color32,
    ) {
        if !part.strips.is_empty() {
            for strip in &part.strips {
                let Some(peaks) = strip.peaks else { continue };
                let strip_area = self
                    .clip_rect(lane, [strip.start, strip.end])
                    .intersect(area);
                if !strip_area.is_positive() {
                    continue;
                }
                let ink = if strip.active {
                    ink
                } else {
                    ink.gamma_multiply(0.4)
                };
                let band = Rect::from_min_max(
                    Pos2::new(strip_area.left(), area.top()),
                    Pos2::new(strip_area.right(), area.bottom()),
                );
                self.strip_waveform(
                    painter,
                    [lane, band],
                    timeline,
                    (strip.start, peaks, strip.offset, strip.rate),
                    ink,
                    16.0,
                );
            }
            return;
        }
        let AudioPartState::Waveform {
            peaks: Some(peaks),
            offset,
            rate,
            ..
        } = part.state
        else {
            return;
        };
        self.strip_waveform(
            painter,
            [lane, area],
            timeline,
            (part.start, peaks, offset, rate),
            ink,
            16.0,
        );
    }

    /// T27: one file's waveform across `area` (from `top` points under its top), its frame
    /// `offset` at tick `start`. Take lanes draw with `top` 2.
    pub fn strip_waveform(
        &self,
        painter: &egui::Painter,
        [lane, area]: [Rect; 2],
        timeline: &Timeline,
        (start, peaks, offset, rate): (u64, &clef_session::Peaks, u64, u32),
        ink: Color32,
        top: f32,
    ) {
        let channels = usize::from(peaks.channels.max(1));
        let band = Rect::from_min_max(
            Pos2::new(area.left(), area.top() + top),
            Pos2::new(area.right(), area.bottom() - 2.0),
        );
        if band.height() < 4.0 {
            return;
        }
        let split = channels == 2 && area.height() + 8.0 >= 76.0;
        let columns = band.width().ceil() as usize;
        let start_nanos = timeline.nanos(start);
        // The file frame under column `x` of the band.
        let frame_at = |x: f32| -> u64 {
            let tick = self.tick_at(band.left() + x - lane.left());
            let nanos = timeline.nanos(tick).saturating_sub(start_nanos);
            offset + (nanos * u128::from(rate) / 1_000_000_000) as u64
        };
        let lanes: Vec<Option<usize>> = if split {
            vec![Some(0), Some(1)]
        } else {
            vec![None]
        };
        let height = band.height() / lanes.len() as f32;
        for (index, channel) in lanes.into_iter().enumerate() {
            let mut envelope = Vec::with_capacity(columns);
            for column in 0..columns {
                let x = column as f32;
                let (from, to) = (frame_at(x), frame_at(x + 1.0).max(frame_at(x) + 1));
                envelope.push(peak_range(peaks, channel, from, to));
            }
            let smooth = smooth_envelope(&envelope);
            let centre = band.top() + height * (index as f32 + 0.5);
            let scale = height / 2.0;
            let mut mesh = egui::Mesh::default();
            for (column, [low, high]) in smooth.iter().enumerate() {
                let x = band.left() + column as f32;
                let (top, bottom) = (centre - high * scale, centre - low * scale);
                let (top, bottom) = if bottom - top < 1.0 {
                    (centre - 0.5, centre + 0.5)
                } else {
                    (top, bottom)
                };
                mesh.colored_vertex(Pos2::new(x, top), ink);
                mesh.colored_vertex(Pos2::new(x, bottom), ink);
                if column > 0 {
                    let i = (column as u32) * 2;
                    mesh.add_triangle(i - 2, i - 1, i);
                    mesh.add_triangle(i - 1, i, i + 1);
                }
            }
            painter.add(egui::Shape::mesh(mesh));
            if split && index == 0 {
                painter.hline(
                    band.x_range(),
                    band.top() + height,
                    Stroke::new(1.0_f32, ink.gamma_multiply(0.25)),
                );
            }
        }
    }

    /// T14 D106: the incoming waveform of a recording audio track, filled in `danger` at 75 %
    /// from the first recorded frame; each block of `LIVE_BLOCK` frames keeps its column, so the
    /// waveform never slides while the file grows.
    pub fn live_waveform(
        &self,
        ui: &Ui,
        lane: Rect,
        timeline: &Timeline,
        rate: u32,
        first: u64,
        blocks: &[[f32; 2]],
    ) {
        if blocks.is_empty() || rate == 0 || !ui.is_rect_visible(lane) {
            return;
        }
        let painter = ui.painter_at(lane);
        let ink = theme::DANGER.gamma_multiply(0.75);
        let band = Rect::from_min_max(
            Pos2::new(lane.left(), lane.top() + 20.0),
            Pos2::new(lane.right(), lane.bottom() - 6.0),
        );
        if band.height() < 4.0 {
            return;
        }
        let centre = band.center().y;
        let scale = band.height() / 2.0;
        let block = clef_session::LIVE_BLOCK;
        let x = |frame: u64| {
            let nanos = u128::from(frame) * 1_000_000_000 / u128::from(rate);
            lane.left() + self.x(timeline.tick_at_nanos(nanos))
        };
        let mut mesh = egui::Mesh::default();
        let mut previous: Option<f32> = None;
        for (index, [low, high]) in blocks.iter().enumerate() {
            let column = x(first + index as u64 * block);
            if previous.is_some_and(|p| column - p < 1.0) || column > lane.right() {
                continue;
            }
            previous = Some(column);
            let (top, bottom) = (
                centre - high.min(1.0) * scale,
                centre - low.max(-1.0) * scale,
            );
            let (top, bottom) = if bottom - top < 1.0 {
                (centre - 0.5, centre + 0.5)
            } else {
                (top, bottom)
            };
            let base = mesh.vertices.len() as u32;
            mesh.colored_vertex(Pos2::new(column, top), ink);
            mesh.colored_vertex(Pos2::new(column, bottom), ink);
            if base >= 2 {
                mesh.add_triangle(base - 2, base - 1, base);
                mesh.add_triangle(base - 1, base, base + 1);
            }
        }
        painter.add(egui::Shape::mesh(mesh));
    }

    pub fn clip_at<'a>(&self, lane: Rect, clips: &'a [Clip], point: Pos2) -> Option<&'a Clip> {
        if !lane.contains(point) {
            return None;
        }
        clips
            .iter()
            .filter(|clip| self.clip_rect(lane, [clip.start, clip.end]).contains(point))
            .max_by_key(|clip| clip.layer())
    }

    pub fn edge_target(&self, lane: Rect, visible: Rect, clip: &Clip, point: Pos2) -> Option<bool> {
        let area = self.clip_rect(lane, [clip.start, clip.end]);
        let right = lane.left() + self.x(clip.end);
        (right <= lane.right()
            && area.intersect(visible).width() > theme::lane::MIDI_TRIM_MIN_WIDTH
            && HorizontalEdge::Right.hit(area, visible, point, theme::lane::PART_EDGE))
        .then_some(point.y < lane.center().y)
    }

    pub fn edge_handles(&self, ui: &Ui, lane: Rect, clip: &Clip, hover: Option<bool>) {
        self.midi_edge_handles(ui, lane, [clip.start, clip.end], hover);
    }

    pub(crate) fn midi_edge_handles(
        &self,
        ui: &Ui,
        lane: Rect,
        range: [u64; 2],
        active: Option<bool>,
    ) {
        let area = self.clip_rect(lane, range);
        let right = lane.left() + self.x(range[1]);
        if area.width() <= theme::lane::MIDI_TRIM_MIN_WIDTH
            || !lane.intersect(ui.clip_rect()).x_range().contains(right)
        {
            return;
        }
        let painter = ui.painter_at(area);
        for (repeat, y) in [(true, area.top() + 5.0), (false, area.bottom() - 5.0)] {
            let (fill, width) = if active == Some(repeat) {
                (theme::ACCENT, 5.0)
            } else {
                (theme::TEXT, 4.0)
            };
            painter.rect_filled(
                Rect::from_center_size(Pos2::new(right - 3.0, y), egui::vec2(width, 5.0)),
                1.0,
                fill,
            );
        }
    }

    pub(crate) fn audio_trim_handle(
        &self,
        ui: &Ui,
        lane: Rect,
        range: [u64; 2],
        edge: HorizontalEdge,
    ) {
        let tick = match edge {
            HorizontalEdge::Left => range[0],
            HorizontalEdge::Right => range[1],
        };
        let x = lane.left() + self.x(tick);
        let visible = lane.intersect(ui.clip_rect());
        if visible.x_range().contains(x) {
            let area = self.clip_rect(lane, range);
            let inset = match edge {
                HorizontalEdge::Left => 1.0,
                HorizontalEdge::Right => -1.0,
            };
            ui.painter_at(area.intersect(visible)).vline(
                x + inset,
                area.y_range(),
                Stroke::new(2.0_f32, theme::ACCENT),
            );
        }
    }

    pub fn edit_preview(
        &self,
        ui: &Ui,
        [lane, visible]: [Rect; 2],
        colour: Color32,
        EditPreview {
            range,
            tick,
            snap,
            label,
        }: EditPreview<'_>,
    ) {
        let area = self.clip_rect(lane, range);
        if !area.is_positive() {
            return;
        }
        let painter = ui.painter_at(visible);
        painter.rect_filled(area, 3.0, colour.gamma_multiply(0.65));
        painter.rect_stroke(
            area,
            3.0,
            Stroke::new(1.0_f32, theme::ACCENT),
            egui::StrokeKind::Inside,
        );
        if snap {
            let x = lane.left() + self.x(tick);
            painter.vline(x, lane.y_range(), Stroke::new(1.0_f32, theme::ACCENT));
        }
        let font = FontId::proportional(theme::text::SMALL);
        let text = painter.layout_no_wrap(label.to_owned(), font, theme::TEXT);
        let size = text.size() + egui::vec2(12.0, 4.0);
        if size.x <= visible.width() && size.y <= visible.height() {
            let x =
                (lane.left() + self.x(tick) + 4.0).clamp(visible.left(), visible.right() - size.x);
            let bubble = Rect::from_min_size(Pos2::new(x, visible.top() + 2.0), size);
            painter.rect_filled(bubble, 2.0, theme::PANEL);
            painter.galley(bubble.min + egui::vec2(6.0, 2.0), text, theme::TEXT);
        }
    }

    pub fn recording(
        &self,
        ui: &Ui,
        lane: Rect,
        range: [u64; 2],
        loop_range: [u64; 2],
        notes: Option<&NotePreview>,
        colour: Color32,
    ) {
        if !ui.is_rect_visible(lane) {
            return;
        }
        let area = self.clip_rect(lane, range);
        let painter = ui.painter_at(lane);
        let pitch = pitch_range(
            notes
                .into_iter()
                .flat_map(|notes| notes.current.iter().chain(&notes.previous).copied()),
        );
        if let Some(notes) = notes.filter(|notes| !notes.previous.is_empty()) {
            let background = self.clip_rect(lane, loop_range);
            if background.is_positive() {
                painter.rect_filled(background, 3.0, colour.gamma_multiply(0.5));
                self.notes(
                    &painter,
                    [lane, background],
                    notes.previous.iter().copied(),
                    pitch,
                    theme::SECONDARY,
                    loop_range[1],
                );
            }
        }
        if area.is_positive() {
            painter.rect_filled(area, 3.0, theme::DANGER.gamma_multiply(0.23));
            painter.rect_stroke(
                area,
                3.0,
                Stroke::new(1.0_f32, theme::DANGER),
                egui::StrokeKind::Inside,
            );
            if let Some(notes) = notes {
                self.notes(
                    &painter,
                    [lane, area],
                    notes.current.iter().copied(),
                    pitch,
                    theme::DANGER,
                    range[1],
                );
            }
        }
    }

    /// The surface's one playhead: a single line down `column`, from the top of the ruler to the
    /// bottom of the last visible lane, painted after every lane.
    pub fn playhead(&self, ui: &Ui, column: Rect, tick: u64) {
        let x = column.left() + self.x(tick);
        if (column.left()..column.right()).contains(&x) {
            ui.painter_at(column).vline(
                x,
                column.y_range(),
                Stroke::new(theme::roll::PLAYHEAD_WIDTH, theme::ACCENT),
            );
        }
    }
}

/// A clip edit drawn before the session commits it.
pub struct EditPreview<'a> {
    pub range: [u64; 2],
    pub tick: u64,
    /// Draw the snapped edge line.
    pub snap: bool,
    pub label: &'a str,
}

pub fn marquee(ui: &Ui, bounds: Rect, selection: Rect) {
    super::range_overlay::range_overlay(&ui.painter_at(bounds), selection, None);
}

pub fn snap_control(ui: &mut Ui, value: &mut Snap) {
    let current = *value;
    let (_, snap) = super::menu_button::menu_button(
        ui,
        "arrangement-snap",
        "Snap",
        Some("Snap"),
        current.label(),
        true,
        |ui| {
            Snap::ALL
                .into_iter()
                .find(|&snap| super::menu_button::choice(ui, snap.label(), snap == current))
        },
    );
    if let Some(Some(snap)) = snap {
        *value = snap;
    }
}

pub fn clip_menu(
    response: &Response,
    rows: impl IntoIterator<Item = (&'static str, String, bool)>,
    anchor: Option<Pos2>,
    open: bool,
) -> Option<usize> {
    let mut command = None;
    let mut popup = super::menu::context(response);
    if let Some(anchor) = anchor {
        popup = popup.anchor(egui::PopupAnchor::Position(anchor));
    }
    if open {
        popup = popup.open_memory(Some(egui::SetOpenCommand::Bool(true)));
    }
    super::menu::show(popup, |ui| {
        for (index, (label, shortcut, enabled)) in rows.into_iter().enumerate() {
            if super::menu::Item::new(label)
                .shortcut(&shortcut)
                .enabled(enabled)
                .show(ui)
            {
                command = Some(index);
            }
        }
    });
    command
}

fn pitch_range(marks: impl Iterator<Item = NoteMark>) -> [f32; 2] {
    let (low, high) = marks.fold((127_u8, 0_u8), |(low, high), mark| {
        (low.min(mark.key), high.max(mark.key))
    });
    let midpoint = (f32::from(low) + f32::from(high)) * 0.5;
    let half = ((f32::from(high) - f32::from(low)) * 0.5 + 1.0).max(6.0);
    [midpoint - half, midpoint + half]
}

fn allocate(ui: &mut Ui, width: f32, height: f32, enabled: bool) -> (Rect, Response) {
    ui.allocate_exact_size(
        egui::vec2(width, height),
        if enabled {
            Sense::click_and_drag()
        } else {
            Sense::hover()
        },
    )
}

pub(super) fn paint_focus(ui: &Ui, response: &Response) {
    if response.has_focus() {
        ui.painter_at(response.rect).rect_stroke(
            response.rect,
            0.0,
            Stroke::new(1.0_f32, theme::ACCENT),
            egui::StrokeKind::Inside,
        );
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum LoopEdit {
    Draw,
    Move,
    Left,
    Right,
}

impl LoopEdit {
    fn at(visible: Rect, [left, right]: [f32; 2], x: f32) -> Self {
        let distance = |edge| {
            if visible.x_range().contains(edge) {
                (x - edge).abs()
            } else {
                f32::INFINITY
            }
        };
        let (start, end) = (distance(left), distance(right));
        if start <= LOCATOR_TARGET && start <= end {
            Self::Left
        } else if end <= LOCATOR_TARGET {
            Self::Right
        } else if (left..right).contains(&x) {
            Self::Move
        } else {
            Self::Draw
        }
    }
}

pub struct LoopGesture {
    kind: LoopEdit,
    anchor: u64,
    range: [u64; 2],
    preview: [u64; 2],
}

impl LoopGesture {
    fn update(&mut self, tick: u64, timeline: &Timeline, free: bool) {
        let snap = |tick| {
            if free {
                tick
            } else {
                timeline.nearest_beat(tick)
            }
        };
        let [left, right] = self.range;
        self.preview = match self.kind {
            LoopEdit::Draw => {
                let anchor = snap(self.anchor);
                let tick = snap(tick);
                [anchor.min(tick), anchor.max(tick)]
            }
            LoopEdit::Move => {
                let offset = tick as i64 - self.anchor as i64;
                let length = right - left;
                let start = snap(left.saturating_add_signed(offset)).min(MAX_TICK - length);
                [start, start + length]
            }
            LoopEdit::Left => [snap(tick).min(right - 1), right],
            LoopEdit::Right => [left, snap(tick).max(left + 1)],
        };
    }
}

/// T41 round 3 (S11): the second ruler's mark step in nanoseconds: the smallest round value
/// of `unit` that is at least `least` nanoseconds.
fn unit_step(unit: clef_model::project::SecondCounter, fps: u8, rate: u32, least: f64) -> u128 {
    use clef_model::project::SecondCounter;
    const SECOND: u128 = 1_000_000_000;
    let seconds: [u128; 13] = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1_800, 3_600];
    let candidates: Vec<u128> = match unit {
        SecondCounter::Time => [1u128, 2, 5, 10, 20, 50, 100, 200, 500]
            .iter()
            .map(|millis| millis * 1_000_000)
            .chain(seconds.iter().map(|s| s * SECOND))
            .collect(),
        SecondCounter::Smpte => {
            let fps = u128::from(fps.max(1));
            [1u128, 2, 5, 10]
                .iter()
                .filter(|frames| **frames < fps)
                .map(|frames| frames * SECOND / fps)
                .chain(seconds.iter().map(|s| s * SECOND))
                .collect()
        }
        SecondCounter::Samples => {
            let rate = u128::from(rate.max(1));
            (0..12)
                .flat_map(|power| [1u128, 2, 5].map(|base| base * 10u128.pow(power)))
                .map(|samples| (samples * SECOND).div_ceil(rate))
                .collect()
        }
    };
    candidates
        .iter()
        .copied()
        .find(|step| *step as f64 >= least)
        .unwrap_or(*candidates.last().unwrap_or(&SECOND))
        .max(1)
}

/// T41 round 4: the loop lane's label over the track headers, right-aligned like the ruler
/// labels beside it.
pub fn loop_label(ui: &mut Ui, width: f32) {
    locator_label(ui, width, "Loop");
}

/// The name of a locator band row over the track headers ("Loop", "Punch").
pub fn locator_label(ui: &mut Ui, width: f32, name: &str) {
    let (rect, response) = ui.allocate_exact_size(egui::vec2(width, LOOP_HEIGHT), Sense::hover());
    response.widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Label, true, name));
    // Unclipped: the caption is as tall as the lane.
    ui.painter().text(
        Pos2::new(rect.right() - 8.0, rect.center().y),
        Align2::RIGHT_CENTER,
        name,
        FontId::proportional(theme::text::CAPTION),
        theme::SECONDARY,
    );
}

/// T41 round 3 (S11): the unit labels over the track headers, beside the bars ruler and the
/// second ruler. A click on either opens the second-ruler menu; returns the chosen unit
/// (`None` hides the second ruler) and the SMPTE frame rate, which the transport counter
/// shares.
pub fn ruler_labels(
    ui: &mut Ui,
    width: f32,
    second: Option<clef_model::project::SecondCounter>,
    fps: u8,
) -> Option<(Option<clef_model::project::SecondCounter>, u8)> {
    use clef_model::project::{SMPTE_FPS, SecondCounter};
    let mut rows = vec![("Bars".to_owned(), RULER_HEIGHT)];
    if let Some(unit) = second {
        rows.push((
            super::transport::second_counter_label(unit, fps),
            UNIT_RULER_HEIGHT,
        ));
    }
    let mut picked = None;
    for (index, (label, height)) in rows.into_iter().enumerate() {
        let (rect, response) = ui.allocate_exact_size(egui::vec2(width, height), Sense::click());
        response.widget_info(|| {
            egui::WidgetInfo::labeled(
                egui::WidgetType::Button,
                true,
                format!("{label} ruler — choose the second ruler"),
            )
        });
        let painter = ui.painter_at(rect);
        if response.hovered() {
            painter.rect_filled(rect, 0.0, crate::paint::hover_fill());
        }
        painter.text(
            Pos2::new(rect.right() - 8.0, rect.center().y),
            Align2::RIGHT_CENTER,
            &label,
            theme::text::font(if index == 0 {
                theme::text::SMALL
            } else {
                theme::text::CAPTION
            }),
            theme::SECONDARY,
        );
        let response = response.on_hover_text("Click to add, change or hide the second ruler");
        super::menu::show(super::menu::under(&response), |ui| {
            super::menu::caption(ui, "Second ruler");
            if super::menu::Item::new("None")
                .ticked(second.is_none())
                .show(ui)
            {
                picked = Some((None, fps));
            }
            let choices = [SecondCounter::Time, SecondCounter::Samples]
                .map(|counter| (counter, fps))
                .into_iter()
                .chain(SMPTE_FPS.map(|fps| (SecondCounter::Smpte, fps)));
            for (counter, choice) in choices {
                let ticked =
                    second == Some(counter) && (counter != SecondCounter::Smpte || choice == fps);
                if super::menu::Item::new(&super::transport::second_counter_label(counter, choice))
                    .ticked(ticked)
                    .show(ui)
                {
                    picked = Some((Some(counter), choice));
                }
            }
        });
    }
    picked
}

/// D05: the drop feedback over an arrangement lane while files are dragged over the window: a
/// 1.5-point `accent` outline, a 2-point `accent` bar where they start, and a `field` badge
/// "N files · bar B" (on a non-audio lane the files go onto new audio tracks).
pub fn paint_drop_target(
    ui: &egui::Ui,
    lane: egui::Rect,
    x: f32,
    files: usize,
    bar: u32,
    audio: bool,
) {
    let painter = ui.ctx().layer_painter(egui::LayerId::new(
        egui::Order::Tooltip,
        egui::Id::new("audio drop"),
    ));
    painter.rect_stroke(
        lane.shrink(0.75),
        2.0,
        egui::Stroke::new(1.5_f32, theme::ACCENT),
        egui::StrokeKind::Inside,
    );
    painter.vline(x, lane.y_range(), egui::Stroke::new(2.0_f32, theme::ACCENT));
    let text = match (files, audio) {
        (1, true) => format!("1 file · bar {bar}"),
        (1, false) => format!("New audio track · bar {bar}"),
        (n, true) => format!("{n} files · bar {bar}"),
        (n, false) => format!("{n} new audio tracks · bar {bar}"),
    };
    let galley = painter.layout_no_wrap(
        text,
        FontId::proportional(theme::text::CAPTION),
        theme::TEXT,
    );
    let at = egui::pos2(x + 6.0, lane.top() + 4.0);
    painter.rect_filled(
        egui::Rect::from_min_size(at, galley.size() + egui::vec2(10.0, 6.0)),
        3.0,
        theme::FIELD,
    );
    painter.galley(at + egui::vec2(5.0, 3.0), galley, theme::TEXT);
}

/// T14 R26a: the outline of an audio part where a drag would put it.
pub fn drag_ghost(ctx: &egui::Context, area: Rect) {
    ctx.layer_painter(egui::LayerId::new(
        egui::Order::Tooltip,
        egui::Id::new("audio part drag"),
    ))
    .rect_stroke(
        area,
        3.0,
        Stroke::new(1.5_f32, theme::ACCENT),
        egui::StrokeKind::Inside,
    );
}

/// T14: what the arrangement draws for one audio part.
pub struct AudioPartView<'a> {
    pub id: u64,
    pub start: u64,
    pub end: u64,
    pub name: &'a str,
    pub state: AudioPartState<'a>,
    pub muted: bool,
    pub selected: bool,
    /// T27: the comp of a part with takes, drawn strip by strip instead of one waveform.
    pub strips: Vec<StripView<'a>>,
    /// T27 (D70): the tick where the fade in ends, and its curve (own fades only).
    pub fade_in: Option<(u64, clef_model::audio::Curve)>,
    /// T27 (D70): the tick where the fade out starts, and its curve.
    pub fade_out: Option<(u64, clef_model::audio::Curve)>,
    /// T27 (D70): the tick where a crossfade at the start ends, with its curve.
    pub cross_in: Option<(u64, clef_model::audio::Curve)>,
    /// T27 (D70): the tick where a crossfade at the end starts, with its curve.
    pub cross_out: Option<(u64, clef_model::audio::Curve)>,
    /// T27: each comp cut's crossfade as (left tick, right tick, curve); a 0 ms cut has
    /// equal ticks.
    pub cuts: Vec<(u64, u64, clef_model::audio::Curve)>,
    /// T27: the part's take count (0 without takes) and the take soloed on its track.
    pub takes: usize,
    pub solo: Option<usize>,
    /// T27: edges that take part in a crossfade (no fade handle there).
    pub crossed: [bool; 2],
}

impl<'a> AudioPartView<'a> {
    /// A part with no T27 decoration.
    pub fn plain(
        id: u64,
        [start, end]: [u64; 2],
        name: &'a str,
        state: AudioPartState<'a>,
        muted: bool,
        selected: bool,
    ) -> Self {
        Self {
            id,
            start,
            end,
            name,
            state,
            muted,
            selected,
            strips: Vec::new(),
            fade_in: None,
            fade_out: None,
            cross_in: None,
            cross_out: None,
            cuts: Vec::new(),
            takes: 0,
            solo: None,
            crossed: [false; 2],
        }
    }
}

/// T27: a stretch of one file inside a part or a take lane.
pub struct StripView<'a> {
    pub start: u64,
    pub end: u64,
    pub peaks: Option<&'a clef_session::Peaks>,
    pub offset: u64,
    pub rate: u32,
    /// False where the comp does not play it (dimmed).
    pub active: bool,
}

pub enum AudioPartState<'a> {
    /// A playable part; `peaks` is `None` while the waveform is pending (R29).
    Waveform {
        peaks: Option<&'a clef_session::Peaks>,
        offset: u64,
        rate: u32,
    },
    /// The file is not in the package (R31).
    Missing,
    /// The file is at another rate than the device, given as "44.1 kHz" (R26).
    Unavailable(&'a str),
}

/// The (min, max) of `channel` (or of every channel) over frames `[from, to)`.
fn peak_range(peaks: &clef_session::Peaks, channel: Option<usize>, from: u64, to: u64) -> [f32; 2] {
    let channels = usize::from(peaks.channels.max(1));
    let span = to.saturating_sub(from).max(1);
    let level = clef_session::PEAK_BLOCKS
        .iter()
        .rposition(|&block| u64::from(block) <= span)
        .unwrap_or(0);
    let block = u64::from(clef_session::PEAK_BLOCKS[level]);
    let Some(data) = peaks.levels.get(level) else {
        return [0.0; 2];
    };
    let (first, last) = (from / block, to.div_ceil(block).max(from / block + 1));
    let mut range = [0.0_f32, 0.0_f32];
    for index in first..last {
        for c in 0..channels {
            if channel.is_some_and(|wanted| wanted != c) {
                continue;
            }
            if let Some([low, high]) = data.get(index as usize * channels + c) {
                range[0] = range[0].min(*low);
                range[1] = range[1].max(*high);
            }
        }
    }
    [range[0].max(-1.0), range[1].min(1.0)]
}

/// A 3-column maximum, then a 5-column average (D05 smooth waveform, variant A).
fn smooth_envelope(envelope: &[[f32; 2]]) -> Vec<[f32; 2]> {
    let widened: Vec<[f32; 2]> = (0..envelope.len())
        .map(|i| {
            let window = &envelope[i.saturating_sub(1)..(i + 2).min(envelope.len())];
            window
                .iter()
                .fold([0.0_f32, 0.0_f32], |[low, high], [l, h]| {
                    [low.min(*l), high.max(*h)]
                })
        })
        .collect();
    (0..widened.len())
        .map(|i| {
            let window = &widened[i.saturating_sub(2)..(i + 3).min(widened.len())];
            let n = window.len() as f32;
            let [low, high] = window
                .iter()
                .fold([0.0_f32; 2], |[low, high], [l, h]| [low + l, high + h]);
            [low / n, high / n]
        })
        .collect()
}

/// A dashed 1-point outline, 3 on and 3 off (D106 muted part).
fn dashed_rect(painter: &egui::Painter, rect: Rect, color: Color32) {
    let stroke = Stroke::new(1.0_f32, color);
    let corners = [
        rect.left_top(),
        rect.right_top(),
        rect.right_bottom(),
        rect.left_bottom(),
        rect.left_top(),
    ];
    for edge in corners.windows(2) {
        painter.extend(egui::Shape::dashed_line(
            &[edge[0], edge[1]],
            stroke,
            3.0,
            3.0,
        ));
    }
}

/// Take-lane painters (T27, moved here by T50): the view owns state, gestures and actions and
/// draws a lane only through these.
pub mod take {
    use crate::primitives::{icons::Icon, readout};
    use crate::{paint, theme, theme::text};
    use eframe::egui::{
        self, Align2, Painter, Pos2, Rect, Response, Sense, Stroke, StrokeKind, Ui, pos2, vec2,
    };

    /// Width of the header's `accent` stripe.
    const STRIPE: f32 = 2.0;
    /// Tints of `accent` on a lane: the part or clip body, a comp drag, a played section, a cut.
    const BODY_TINT: f32 = 0.08;
    const PREVIEW_TINT: f32 = 0.16;
    const SECTION_TINT: f32 = 0.24;
    const CUT_TINT: f32 = 0.6;
    /// Strength of the ink of a take that is not playing: note marks and waveform.
    const IDLE_NOTE: f32 = 0.28;
    const IDLE_WAVE: f32 = 0.4;
    const DASH: f32 = 3.0;

    /// The header's `panel` fill.
    pub fn header_fill(painter: &Painter, header: Rect) {
        painter.rect_filled(header, 0.0, theme::PANEL);
    }

    /// The `accent` stripe that marks a header as a take lane.
    pub fn header_stripe(painter: &Painter, header: Rect) {
        painter.rect_filled(
            Rect::from_min_size(header.left_top(), vec2(STRIPE, header.height())),
            0.0,
            theme::ACCENT,
        );
    }

    /// Width of a lane name as [`name`] draws it.
    pub fn name_width(ui: &Ui, name: &str) -> f32 {
        ui.painter()
            .layout_no_wrap(
                name.to_owned(),
                egui::FontId::proportional(text::SMALL),
                theme::TEXT,
            )
            .size()
            .x
    }

    /// The lane's name, left-centred at `at`.
    pub fn name(painter: &Painter, at: Pos2, name: &str) {
        painter.text(
            at,
            Align2::LEFT_CENTER,
            name,
            egui::FontId::proportional(text::SMALL),
            theme::TEXT,
        );
    }

    /// A `secondary` caption in the header ("Plays 2 ranges", a link count).
    pub fn caption(painter: &Painter, at: Pos2, value: &str) {
        painter.text(
            at,
            Align2::LEFT_CENTER,
            value,
            egui::FontId::proportional(text::CAPTION),
            theme::SECONDARY,
        );
    }

    /// The link glyph and the number of linked tracks after a lane's name.
    pub fn linked(painter: &Painter, at: Pos2, count: usize) {
        Icon::Link.paint(painter, pos2(at.x + 5.0, at.y), 11.0, theme::SECONDARY);
        caption(painter, pos2(at.x + 12.0, at.y), &count.to_string());
    }

    /// The body of the clip or part that holds the take.
    pub fn body(painter: &Painter, rect: Rect) {
        painter.rect_filled(rect, 2.0, theme::ACCENT.gamma_multiply(BODY_TINT));
        painter.rect_stroke(
            rect,
            2.0,
            Stroke::new(1.0_f32, theme::DIVIDER),
            StrokeKind::Inside,
        );
    }

    /// A range the comp plays from this take.
    pub fn section(painter: &Painter, rect: Rect) {
        painter.rect_filled(rect, 1.0, theme::ACCENT.gamma_multiply(SECTION_TINT));
        painter.rect_stroke(
            rect,
            1.0,
            Stroke::new(1.0_f32, theme::ACCENT),
            StrokeKind::Inside,
        );
    }

    /// The range a comp drag is about to choose; `edged` adds the `accent` outline.
    pub fn preview(painter: &Painter, rect: Rect, edged: bool) {
        painter.rect_filled(rect, 1.0, theme::ACCENT.gamma_multiply(PREVIEW_TINT));
        if edged {
            painter.rect_stroke(
                rect,
                1.0,
                Stroke::new(1.0_f32, theme::ACCENT),
                StrokeKind::Inside,
            );
        }
    }

    /// A comp cut next to the take: a dashed line down the band, inset one point.
    pub fn cut(painter: &Painter, x: f32, band: Rect) {
        let (top, bottom) = (band.top() + 1.0, band.bottom() - 1.0);
        let mut y = top;
        while y < bottom {
            painter.line_segment(
                [pos2(x, y), pos2(x, (y + DASH).min(bottom))],
                Stroke::new(1.0_f32, theme::ACCENT.gamma_multiply(CUT_TINT)),
            );
            y += 2.0 * DASH;
        }
    }

    /// A cut under the pointer or being dragged: a solid 2-point `accent` line.
    pub fn cut_handle(painter: &Painter, x: f32, band: Rect) {
        painter.rect_filled(
            Rect::from_min_max(pos2(x - 1.0, band.top()), pos2(x + 1.0, band.bottom())),
            0.0,
            theme::ACCENT,
        );
    }

    /// Where a slip drag started.
    pub fn slip_anchor(painter: &Painter, x: f32, band: Rect) {
        painter.vline(
            x,
            band.y_range(),
            Stroke::new(1.0_f32, theme::TEXT.gamma_multiply(0.5)),
        );
    }

    /// One note mark of a MIDI take; dim when the comp does not play it.
    pub fn note(painter: &Painter, rect: Rect, active: bool) {
        painter.rect_filled(rect, 1.0, ink(active, IDLE_NOTE));
    }

    /// The waveform ink of an audio take; dim when it is not heard.
    pub fn wave_ink(active: bool) -> egui::Color32 {
        ink(active, IDLE_WAVE)
    }

    fn ink(active: bool, idle: f32) -> egui::Color32 {
        if active {
            theme::TEXT
        } else {
            theme::TEXT.gamma_multiply(idle)
        }
    }

    /// The value badge beside the pointer during a lane drag.
    pub fn drag_readout(painter: &Painter, pointer: Pos2, label: &str) {
        readout::readout(
            painter,
            pointer + vec2(12.0, -12.0),
            label,
            painter.clip_rect(),
        );
    }

    /// The lane's menu button: the `More` glyph on `rect`, lifted on hover.
    pub fn menu_button(ui: &Ui, rect: Rect, id: egui::Id, enabled: bool) -> Response {
        let response = ui.interact(
            rect,
            id,
            if enabled {
                Sense::click()
            } else {
                Sense::hover()
            },
        );
        response.widget_info(|| {
            egui::WidgetInfo::labeled(egui::WidgetType::Button, enabled, "Take lane menu")
        });
        if enabled && response.hovered() {
            ui.painter().rect_filled(rect, 2.0, paint::hover_fill());
        }
        Icon::More.paint(
            ui.painter(),
            rect.center(),
            theme::TOOL_GLYPH,
            if enabled {
                theme::SECONDARY
            } else {
                theme::DISABLED
            },
        );
        response.on_hover_text("Take lane menu")
    }

    /// An invisible hover target with a tooltip (the link count's explanation).
    pub fn hint(ui: &Ui, rect: Rect, id: egui::Id, text: &str) {
        ui.interact(rect, id, Sense::hover()).on_hover_text(text);
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn zoom_keeps_the_anchored_tick_and_scroll_moves_by_points() {
        let timeline = Timeline::default();
        let viewport = Viewport::new(&timeline, 960, 48.0, 600.0);
        let anchored = viewport.tick_at(200.0);
        let offset = viewport.offset_for_zoom(96.0, 200.0);
        let zoomed = Viewport::new(&timeline, offset, 96.0, 600.0);
        assert!(zoomed.tick_at(200.0).abs_diff(anchored) <= 1);
        assert_eq!(viewport.offset_scrolled(48.0), 960 + QUARTER);
        assert_eq!(viewport.offset_scrolled(-10_000.0), 0);
    }

    use super::*;
    use egui::{Event, PointerButton, RawInput, Shape};

    #[test]
    fn overlapping_locator_targets_use_the_nearer_visible_edge() {
        let band = Rect::from_min_max(Pos2::ZERO, Pos2::new(100.0, LOOP_HEIGHT));
        assert_eq!(LoopEdit::at(band, [20.0, 26.0], 22.0), LoopEdit::Left);
        assert_eq!(LoopEdit::at(band, [20.0, 26.0], 23.0), LoopEdit::Left);
        assert_eq!(LoopEdit::at(band, [20.0, 26.0], 24.0), LoopEdit::Right);
        assert_eq!(LoopEdit::at(band, [-2.0, 20.0], 1.0), LoopEdit::Move);
        assert_eq!(LoopEdit::at(band, [20.0, 26.0], 10.0), LoopEdit::Draw);
    }

    #[test]
    fn punch_body_moves_without_snap_and_escape_cancels_the_drag() {
        let context = egui::Context::default();
        let timeline = Timeline {
            punch_range: [QUARTER, 3 * QUARTER],
            ..Timeline::default()
        };
        let viewport = Viewport::new(&timeline, 0, 48.0, 400.0);
        let start = Pos2::new(96.0, LOOP_HEIGHT / 2.0);
        let end = start + egui::vec2(17.0, 0.0);
        let mut gesture = None;
        let mut frame = |events| {
            let mut completed = None;
            let output = context.run_ui(
                RawInput {
                    screen_rect: Some(Rect::from_min_size(Pos2::ZERO, egui::vec2(400.0, 60.0))),
                    modifiers: Modifiers::ALT,
                    events,
                    ..RawInput::default()
                },
                |ui| {
                    completed = viewport.punch_band(ui, 400.0, &timeline, true, &mut gesture, None)
                },
            );
            (completed, output.platform_output.cursor_icon)
        };
        let button = |pos, pressed| Event::PointerButton {
            pos,
            button: PointerButton::Primary,
            pressed,
            modifiers: Modifiers::ALT,
        };
        frame(vec![]);
        assert_eq!(
            frame(vec![Event::PointerMoved(start)]).1,
            egui::CursorIcon::Grab
        );
        frame(vec![button(start, true)]);
        assert_eq!(
            frame(vec![Event::PointerMoved(end)]),
            (None, egui::CursorIcon::Grabbing)
        );
        let shift = viewport.tick_at(end.x) - viewport.tick_at(start.x);
        assert_eq!(
            frame(vec![button(end, false)]).0,
            Some(timeline.punch_range.map(|tick| tick + shift))
        );

        frame(vec![Event::PointerMoved(start), button(start, true)]);
        frame(vec![Event::PointerMoved(end)]);
        frame(vec![Event::Key {
            key: Key::Escape,
            physical_key: None,
            pressed: true,
            repeat: false,
            modifiers: Modifiers::ALT,
        }]);
        assert_eq!(frame(vec![button(end, false)]).0, None);
    }

    #[test]
    fn current_note_grows_over_the_previous_pass_on_the_same_pitch() {
        let ctx = egui::Context::default();
        let viewport = Viewport::new(&Timeline::default(), 0, 96.0, 400.0);
        let preview = NotePreview {
            previous: vec![NoteMark {
                start: 0,
                end: Some(480),
                key: 60,
            }],
            current: vec![NoteMark {
                start: 240,
                end: None,
                key: 60,
            }],
        };
        let lane = Rect::from_min_size(Pos2::new(100.0, 100.0), egui::vec2(400.0, 44.0));
        let render = |end| {
            ctx.run_ui(egui::RawInput::default(), |ui| {
                viewport.recording(ui, lane, [0, end], [0, 960], Some(&preview), theme::PEACOCK);
            })
            .shapes
            .into_iter()
            .filter_map(|shape| match shape.shape {
                egui::Shape::LineSegment { points, stroke } if stroke.width == NOTE_STROKE => {
                    Some((points, stroke.color))
                }
                _ => None,
            })
            .collect::<Vec<_>>()
        };
        let [previous, held]: [_; 2] = render(360).try_into().unwrap();
        let [same_previous, extended]: [_; 2] = render(720).try_into().unwrap();
        assert_eq!(previous, same_previous);
        assert_eq!(previous.1, theme::SECONDARY);
        assert_eq!(held.1, theme::DANGER);
        assert_eq!(held.0[0].y, previous.0[0].y);
        assert_eq!(held.0[0], extended.0[0]);
        assert_eq!(held.0[0].x, 124.0);
        assert_eq!(held.0[1].x, 136.0);
        assert_eq!(extended.0[1].x, 172.0);
    }

    #[test]
    fn committed_clip_draws_active_notes_and_clips_their_tails() {
        use clef_model::midi::{Arrangement, Event, Message, Mode};

        let ctx = egui::Context::default();
        let timeline = Timeline::default();
        let viewport = Viewport::new(&timeline, 240, 96.0, 400.0);
        let note = |tick, key| Event {
            tick,
            order: 0,
            message: Message::Note {
                channel: 0,
                key,
                velocity: 90,
                end: 1200,
                release: 0,
                release_order: 1,
            },
        };
        let mut arrangement = Arrangement::default();
        arrangement
            .record(
                1,
                Mode::NewTake,
                [0, 960],
                vec![vec![note(480, 42)], vec![note(120, 60)]],
                false,
            )
            .unwrap();
        let lane = Rect::from_min_size(Pos2::new(100.0, 100.0), egui::vec2(400.0, 44.0));
        let output = ctx.run_ui(egui::RawInput::default(), |ui| {
            viewport.clips(
                ui,
                lane,
                &timeline,
                ("Piano", theme::PEACOCK),
                arrangement.clips(1),
                (&BTreeSet::new(), true),
            );
        });
        let actual: Vec<_> = output
            .shapes
            .into_iter()
            .filter_map(|shape| match shape.shape {
                egui::Shape::LineSegment { points, stroke }
                    if stroke.width == NOTE_STROKE && stroke.color == theme::TEXT =>
                {
                    Some([points[0].x, points[1].x])
                }
                _ => None,
            })
            .collect();
        assert_eq!(actual, vec![[100.0, 172.0]]);
    }

    #[test]
    fn paints_new_locators_on_release_and_while_waiting_for_session() {
        let context = egui::Context::default();
        let mut timeline = Timeline {
            loop_range: [0, QUARTER],
            ..Timeline::default()
        };
        let viewport = Viewport::new(&timeline, 0, 48.0, 400.0);
        let start = Pos2::new(96.0, LOOP_HEIGHT / 2.0);
        let end = Pos2::new(192.0, LOOP_HEIGHT / 2.0);
        let mut gesture = None;
        let mut completed = None;
        let mut frame = |timeline: &Timeline, events, enabled, pending| {
            let output = context.run_ui(
                RawInput {
                    screen_rect: Some(Rect::from_min_size(Pos2::ZERO, egui::vec2(400.0, 60.0))),
                    events,
                    ..RawInput::default()
                },
                |ui| {
                    completed =
                        viewport.loop_band(ui, 400.0, timeline, enabled, &mut gesture, pending);
                },
            );
            let color = if timeline.looping {
                theme::LOOP_ACTIVE
            } else {
                theme::ACCENT
            };
            let fill = if timeline.looping {
                color
            } else {
                color.gamma_multiply(0.25)
            };
            assert!(
                output
                    .shapes
                    .iter()
                    .any(|shape| matches!(&shape.shape, Shape::Rect(rect) if rect.fill == fill))
            );
            let locators: Vec<_> = output
                .shapes
                .into_iter()
                .filter_map(|shape| match shape.shape {
                    Shape::LineSegment { points, stroke } if stroke.color == color => {
                        Some(points[0].x)
                    }
                    _ => None,
                })
                .collect();
            (completed, locators)
        };
        let button = |pos, pressed| Event::PointerButton {
            pos,
            button: PointerButton::Primary,
            pressed,
            modifiers: Modifiers::NONE,
        };

        let (_, original) = frame(&timeline, vec![], true, None);
        timeline.looping = true;
        assert_eq!(frame(&timeline, vec![], true, None).1, original);
        frame(
            &timeline,
            vec![Event::PointerMoved(start), button(start, true)],
            true,
            None,
        );
        let (_, preview) = frame(&timeline, vec![Event::PointerMoved(end)], true, None);
        let (range, released) = frame(&timeline, vec![button(end, false)], true, None);
        assert_eq!(range, Some([2 * QUARTER, 4 * QUARTER]));
        assert_eq!(preview, vec![start.x, end.x]);
        assert_eq!(released, preview);
        assert_eq!(frame(&timeline, vec![], false, range).1, preview);
        assert_eq!(frame(&timeline, vec![], true, None).1, original);
        timeline.loop_range = range.unwrap();
        assert_eq!(frame(&timeline, vec![], true, None).1, preview);
        timeline.looping = false;
        assert_eq!(frame(&timeline, vec![], true, None).1, preview);
    }

    #[test]
    fn the_second_ruler_marks_round_values_of_its_unit() {
        use clef_model::project::SecondCounter;
        const MS: u128 = 1_000_000;
        // At least 300 ms between marks: 500 ms of time, 10 frames of SMPTE at 25 fps.
        assert_eq!(
            unit_step(SecondCounter::Time, 25, 48_000, 300.0 * MS as f64),
            500 * MS
        );
        assert_eq!(
            unit_step(SecondCounter::Smpte, 25, 48_000, 300.0 * MS as f64),
            400 * MS
        );
        // Samples at 48 kHz: 20 000 samples is the first round count past 300 ms.
        let samples = unit_step(SecondCounter::Samples, 25, 48_000, 300.0 * MS as f64);
        assert_eq!(samples * 48_000 / 1_000_000_000, 20_000);
        // Past every candidate, the largest step.
        assert_eq!(
            unit_step(SecondCounter::Time, 25, 48_000, 1e15),
            3_600 * 1_000 * MS
        );
    }
}
