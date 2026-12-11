use super::*;
use crate::edit_tools::{EditTool, Stroke, crosses, starts};

impl ArrangementUi {
    pub(crate) fn set_edit_tool(&mut self, tool: EditTool) {
        if self.edit_tool != tool {
            self.tool_stroke = None;
            self.cancel_automation();
            self.edit_tool = tool;
        }
    }

    pub(super) fn tool_frame(
        &mut self,
        ui: &Ui,
        lanes: &[Lane],
        viewport: &Viewport,
        timeline: &Timeline,
        arrangement: &Arrangement,
        enabled: bool,
    ) -> Option<ClipEdit> {
        if self.edit_tool == EditTool::Curve
            || !enabled
            || ui.input(|input| input.key_pressed(Key::Escape))
        {
            self.tool_stroke = None;
            return None;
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
        if let Some(pos) = pos
            && pressed
            && let Some(lane) = lanes.iter().find(|lane| lane.visible.contains(pos))
        {
            let snap = if bypass {
                Snap::Off
            } else {
                self.settings.snap
            };
            self.tool_stroke = Some(Stroke::new(lane.track, pos, snap));
        }
        let stroke = self.tool_stroke.as_mut()?;
        if !down && !released {
            self.tool_stroke = None;
            return None;
        }
        let lane = lanes.iter().find(|lane| lane.track == stroke.owner)?;
        let pos = pos.unwrap_or(stroke.last);
        let start = stroke.start;
        let tick_at = |x: f32| {
            stroke
                .snap
                .nearest(timeline, viewport.tick_at(x - lane.rect.left()))
        };
        let first = tick_at(start.x);
        let last = tick_at(pos.x);
        let length = if self.settings.snap == Snap::Off {
            Snap::Beat.step(timeline, first)
        } else {
            self.settings.snap.step(timeline, first)
        };
        let tool = self.edit_tool;
        let ranges = match tool {
            EditTool::Draw => {
                if first == last {
                    vec![[first, (first + length).min(MAX_TICK)]]
                } else {
                    vec![[first.min(last), first.max(last)]]
                }
            }
            EditTool::Spray => starts(first, last, length)
                .filter(|&start| start + length <= MAX_TICK)
                .map(|start| [start, start + length])
                .collect(),
            _ => Vec::new(),
        };
        if matches!(tool, EditTool::Eraser | EditTool::Glue) {
            let clips = arrangement.clips(lane.track);
            for (range, clip) in clef_model::midi::exposed(clips) {
                let area = viewport.clip_rect(lane.rect, range).intersect(lane.visible);
                if let Some(clip) = clip
                    && area.is_positive()
                    && crosses(stroke.last, pos, area)
                {
                    stroke.touched.insert(clips[clip].id());
                }
            }
            for clip in clips {
                if stroke.touched.contains(&clip.id()) {
                    Self::tool_preview(ui, viewport, lane, [clip.start, clip.end]);
                }
            }
        }
        stroke.last = pos;
        let track = stroke.owner;
        if !released {
            for range in ranges {
                Self::tool_preview(ui, viewport, lane, range);
            }
            return None;
        }
        let stroke = self.tool_stroke.take()?;
        let items: Vec<_> = stroke.touched.into_iter().collect();
        match tool {
            EditTool::Draw => {
                let [start, end] = ranges[0];
                (start < end).then_some(ClipEdit::Create { track, start, end })
            }
            EditTool::Spray if !ranges.is_empty() => Some(ClipEdit::Spray { track, ranges }),
            EditTool::Eraser if !items.is_empty() => Some(ClipEdit::Delete(items)),
            EditTool::Glue if items.len() > 1 => Some(ClipEdit::Glue(items)),
            _ => None,
        }
    }

    fn tool_preview(ui: &Ui, viewport: &Viewport, lane: &Lane, range: [u64; 2]) {
        let preview = viewport.clip_rect(lane.rect, range).intersect(lane.visible);
        if preview.is_positive() {
            crate::primitives::timeline::take::preview(ui.painter(), preview, true);
        }
    }
}
