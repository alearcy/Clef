use super::*;
use crate::{
    edit_tools::{EditTool, Waveform},
    primitives::automation as draw,
};
use clef_model::mixer::automation::{Parameter, Point};

pub(super) struct Stroke {
    owner: (u64, u64, Parameter),
    tick: u64,
    start: i16,
    snap: Snap,
    waveform: Waveform,
}

pub(crate) struct AutomationLane<'a> {
    pub track: &'a Track,
    pub parameter: Parameter,
    pub header: Rect,
    pub band: Rect,
    pub viewport: &'a Viewport,
    pub timeline: &'a Timeline,
    pub epoch: u64,
    pub enabled: bool,
    pub waveform: Waveform,
}

impl ArrangementUi {
    pub(crate) fn cancel_automation(&mut self) {
        self.automation_stroke = None;
    }

    pub(crate) fn automation_lane(&mut self, ui: &Ui, lane: AutomationLane<'_>) -> Option<Action> {
        let AutomationLane {
            track,
            parameter,
            header,
            band,
            viewport,
            timeline,
            epoch,
            enabled,
            waveform,
        } = lane;
        let visible = band.intersect(ui.clip_rect());
        if !visible.is_positive() {
            return None;
        }
        let owner = (epoch, track.id, parameter);
        let title = format!("{} automation · {}", parameter.name(), track.name);
        viewport.lane_grid(ui, band);
        let response = draw::lane(
            ui,
            header,
            band,
            ui.id().with(("track-automation", track.id, parameter)),
            (parameter.name(), &title),
            enabled,
        );
        draw::paint_envelope(
            ui,
            band,
            viewport,
            parameter,
            track.automation.lane(parameter),
            track.mix.get(parameter.control()),
            theme::track_colour(track.colour()),
        );
        let (pressed, released, down, pos, unsnapped, cancel) = ui.input(|input| {
            (
                input.pointer.primary_pressed(),
                input.pointer.primary_released(),
                input.pointer.primary_down(),
                input.pointer.interact_pos(),
                input.modifiers.alt,
                input.key_pressed(Key::Escape),
            )
        });
        if !enabled || cancel || !down && !released {
            self.cancel_automation();
            return None;
        }
        let pos = pos?;
        let tick_at = |snap: Snap, pos: Pos2| {
            snap.nearest(
                timeline,
                viewport.tick_at(pos.x.clamp(band.left(), band.right()) - band.left()),
            )
        };
        if response.hovered() {
            ui.ctx().set_cursor_icon(EditTool::Curve.cursor());
            if pressed && visible.contains(pos) {
                let snap = if unsnapped {
                    Snap::Off
                } else {
                    self.settings.snap
                };
                self.automation_stroke = Some(Stroke {
                    owner,
                    snap,
                    waveform,
                    start: draw::value_at(band, pos.y, parameter),
                    tick: tick_at(snap, pos),
                });
            }
        }
        let stroke = self
            .automation_stroke
            .as_ref()
            .filter(|stroke| stroke.owner == owner)?;
        let last = tick_at(stroke.snap, pos);
        let [start, end] = [stroke.tick.min(last), stroke.tick.max(last)];
        let value = draw::value_at(band, pos.y, parameter);
        let low = stroke.start.min(value);
        let high = stroke.start.max(value);
        let points = stroke
            .waveform
            .points(start, end, 0, 127)
            .into_iter()
            .map(|(tick, level)| Point {
                tick,
                value: low + ((f32::from(high - low) * f32::from(level)) / 127.0).round() as i16,
            })
            .collect::<Vec<_>>();
        if !released {
            draw::preview(ui, band, viewport, parameter, &points);
            return None;
        }
        self.cancel_automation();
        Some(Action::WriteAutomation {
            epoch,
            track: track.id,
            parameter,
            points,
        })
    }
}
