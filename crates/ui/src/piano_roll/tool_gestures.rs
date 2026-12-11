use super::*;
use crate::edit_tools::{EditTool, Stroke, crosses, starts};

pub(super) type CurveStroke = Stroke<(ClipId, u8, u8), EventId>;

pub(super) struct CurveLane<'a> {
    pub rect: Rect,
    pub response: &'a egui::Response,
    pub channel: u8,
    pub number: u8,
    pub events: &'a [RollEvent],
}

impl PianoRoll {
    pub(crate) fn set_edit_tool(&mut self, tool: EditTool) {
        if self.edit_tool != tool {
            self.gesture = None;
            self.tool_stroke = None;
            self.curve_stroke = None;
            self.edit_tool = tool;
        }
    }

    pub(super) fn tool_curve(
        &mut self,
        ui: &Ui,
        view: &Snapshot,
        lane: &LaneContext<'_>,
        target: CurveLane<'_>,
    ) -> Option<Action> {
        let CurveLane {
            rect,
            response,
            channel,
            number,
            events,
        } = target;
        if !lane.enabled || ui.input(|input| input.key_pressed(Key::Escape)) {
            self.curve_stroke = None;
            return None;
        }
        let owner = (lane.clip.id(), channel, number);
        let (pressed, released, down, pos, bypass) = ui.input(|input| {
            (
                input.pointer.primary_pressed(),
                input.pointer.primary_released(),
                input.pointer.primary_down(),
                input.pointer.interact_pos(),
                input.modifiers.alt,
            )
        });
        if response.hovered() {
            ui.ctx().set_cursor_icon(self.edit_tool.cursor());
            if pressed && let Some(pos) = pos {
                self.curve_stroke = Some(CurveStroke::new(
                    owner,
                    pos,
                    if bypass { Snap::Off } else { self.snap },
                ));
            }
        }
        let stroke = self
            .curve_stroke
            .as_mut()
            .filter(|stroke| stroke.owner == owner)?;
        if !released && !down {
            self.curve_stroke = None;
            return None;
        }
        let pos = pos.unwrap_or(stroke.last);
        stroke.last = pos;
        let time_at = |pos: Pos2| {
            stroke
                .snap
                .nearest(lane.timeline, lane.time.tick_at(pos.x - rect.left()))
                .clamp(lane.clip.start, lane.clip.end - 1)
        };
        let first = time_at(stroke.start);
        let last = time_at(pos);
        let start = first.min(last);
        let end = first.max(last);
        let a = draw::velocity_at(rect, stroke.start.y);
        let b = draw::velocity_at(rect, pos.y);
        let points = self.waveform.points(start, end, a.min(b), a.max(b));
        if !released {
            draw::automation_preview(
                ui,
                rect,
                points
                    .iter()
                    .map(|&(tick, value)| draw::point(rect, lane.time, tick, value))
                    .collect(),
            );
            return None;
        }
        self.curve_stroke = None;
        let source_start = lane.clip.roll_source_tick(start)?;
        let source_end = lane.clip.roll_source_tick(end)?;
        if source_start > source_end || end - start != source_end - source_start {
            return None;
        }
        let removed: BTreeSet<_> = events
            .iter()
            .filter(|event| (source_start..=source_end).contains(&event.source.tick))
            .map(|event| event.id)
            .collect();
        let mut changes: Vec<_> = removed.into_iter().map(EventChange::Remove).collect();
        changes.extend(points.into_iter().map(|(tick, value)| {
            let bytes = [0xb0 | (channel - 1), number, value];
            EventChange::Insert(Event {
                tick: source_start + tick - start,
                order: 0,
                message: if continuous_cc(number) {
                    Message::CurvedControl { bytes, bend: 0 }
                } else {
                    Message::Control(bytes)
                },
            })
        }));
        self.edit(view, lane, "Draw CC Automation Curve", changes)
    }

    pub(super) fn tool_notes(
        &mut self,
        ui: &Ui,
        view: &Snapshot,
        lane: &LaneContext<'_>,
        grid: &draw::PitchGrid<'_>,
        notes: &[(RollEvent, Rect)],
        pointer: &egui::Response,
    ) -> Option<Action> {
        if !lane.enabled || ui.input(|input| input.key_pressed(Key::Escape)) {
            self.tool_stroke = None;
            return None;
        }
        let visible = grid.grid.intersect(ui.clip_rect());
        if pointer.hovered() {
            ui.ctx().set_cursor_icon(self.edit_tool.cursor());
        }
        let (pos, pressed, released, down, bypass) = ui.input(|input| {
            (
                input.pointer.interact_pos(),
                input.pointer.primary_pressed(),
                input.pointer.primary_released(),
                input.pointer.primary_down(),
                input.modifiers.alt,
            )
        });
        if let Some(pos) = pos.filter(|&pos| pressed && visible.contains(pos)) {
            let snap = if bypass { Snap::Off } else { self.snap };
            self.tool_stroke = Some(Stroke::new(lane.clip.id(), pos, snap));
            pointer.request_focus();
        }
        let stroke = self.tool_stroke.as_mut()?;
        if stroke.owner != lane.clip.id() || !down && !released {
            self.tool_stroke = None;
            return None;
        }
        let pos = pos.unwrap_or(stroke.last);
        let tool = self.edit_tool;
        let tick_at = |x: f32| lane.time.tick_at(x - grid.grid.left());
        let first = stroke.snap.nearest(lane.timeline, tick_at(stroke.start.x));
        let last = stroke.snap.nearest(lane.timeline, tick_at(pos.x));
        let length = self.snap.step(lane.timeline, first).max(QUARTER / 8);
        let key = grid.key(stroke.start.y);
        let positions = match tool {
            EditTool::Draw if first != last => vec![(first.min(last), first.abs_diff(last))],
            EditTool::Draw => vec![(first, length)],
            EditTool::Spray => starts(first, last, length)
                .map(|start| (start, length))
                .collect(),
            _ => Vec::new(),
        };
        let mut changes = Vec::new();
        let mut inserted = BTreeSet::new();
        let [_, source_end] = lane.clip.roll_source_bounds();
        for (start, duration) in positions {
            let Some(tick) = lane.clip.roll_source_tick(start) else {
                continue;
            };
            if !inserted.insert(tick) || tool == EditTool::Spray && tick + duration > source_end {
                continue;
            }
            let end = (tick + duration).min(source_end);
            if !released {
                Self::tool_note_preview(ui, grid, grid.note(start, start + end - tick, key));
            }
            changes.push(EventChange::Insert(Event {
                tick,
                order: 0,
                message: Message::Note {
                    channel: self.channel - 1,
                    key,
                    velocity: 96,
                    end,
                    release: 0,
                    release_order: 0,
                },
            }));
        }
        if matches!(tool, EditTool::Glue | EditTool::Eraser) {
            let mut group = notes
                .iter()
                .find(|(event, _)| stroke.touched.contains(&event.id))
                .and_then(|(event, _)| note_group(event));
            for (event, area) in notes.iter().rev() {
                if crosses(stroke.last, pos, area.intersect(visible))
                    && (tool == EditTool::Eraser || group.is_none() || note_group(event) == group)
                {
                    group = group.or_else(|| note_group(event));
                    stroke.touched.insert(event.id);
                }
                if stroke.touched.contains(&event.id) {
                    Self::tool_note_preview(ui, grid, *area);
                }
            }
        }
        stroke.last = pos;
        if !released {
            return None;
        }
        let stroke = self.tool_stroke.take()?;
        let label = match tool {
            EditTool::Draw => "Draw Note",
            EditTool::Spray => "Spray Notes",
            EditTool::Eraser => {
                changes.extend(stroke.touched.into_iter().map(EventChange::Remove));
                "Erase Notes"
            }
            EditTool::Glue if stroke.touched.len() > 1 => {
                let mut events: Vec<_> = notes
                    .iter()
                    .map(|(event, _)| *event)
                    .filter(|event| stroke.touched.contains(&event.id))
                    .collect();
                events.sort_by_key(|event| (event.source.tick, event.source.order));
                let first = events.first()?;
                let mut joined = first.source;
                let last = events
                    .iter()
                    .max_by_key(|event| match event.source.message {
                        Message::Note { end, .. } => end,
                        _ => 0,
                    })?;
                if let Message::Note {
                    end,
                    release,
                    release_order,
                    ..
                } = &mut joined.message
                    && let Message::Note {
                        end: last_end,
                        release: last_release,
                        release_order: last_order,
                        ..
                    } = last.source.message
                {
                    *end = last_end;
                    *release = last_release;
                    *release_order = last_order;
                }
                changes.push(EventChange::Replace(first.id, joined));
                changes.extend(
                    stroke
                        .touched
                        .into_iter()
                        .filter(|id| *id != first.id)
                        .map(EventChange::Remove),
                );
                "Glue Notes"
            }
            _ => return None,
        };
        self.edit(view, lane, label, changes)
    }

    fn tool_note_preview(ui: &Ui, grid: &draw::PitchGrid<'_>, area: Rect) {
        draw::paint_note(
            ui,
            grid.grid,
            area,
            draw::NoteStyle {
                colour: theme::ACCENT,
                selected: true,
                primary: false,
                active: true,
                preview: true,
                edge: None,
            },
        );
    }
}

fn note_group(event: &RollEvent) -> Option<(u8, u8)> {
    match event.source.message {
        Message::Note { channel, key, .. } => Some((channel, key)),
        _ => None,
    }
}
