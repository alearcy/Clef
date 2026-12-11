use crate::{Command, primitives::icons::Icon};
use eframe::egui::{self, Pos2, Rect};
use std::collections::BTreeSet;

#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub(crate) enum EditTool {
    #[default]
    Pointer,
    Draw,
    Spray,
    Eraser,
    Glue,
    Curve,
}

impl EditTool {
    pub(crate) const BUTTONS: [(Command, Icon, Self); 5] = [
        (Command::ToolPointer, Icon::Pointer, Self::Pointer),
        (Command::ToolDraw, Icon::Pencil, Self::Draw),
        (Command::ToolSpray, Icon::Spray, Self::Spray),
        (Command::ToolEraser, Icon::Eraser, Self::Eraser),
        (Command::ToolGlue, Icon::Glue, Self::Glue),
    ];

    pub(crate) fn cursor(self) -> egui::CursorIcon {
        match self {
            Self::Pointer => egui::CursorIcon::Default,
            Self::Draw | Self::Spray | Self::Curve => egui::CursorIcon::Crosshair,
            Self::Eraser | Self::Glue => egui::CursorIcon::PointingHand,
        }
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub(crate) enum Waveform {
    #[default]
    Sine,
    Square,
    Triangle,
    SawUp,
    SawDown,
}

impl Waveform {
    pub(crate) const CHOICES: [(Command, Self); 5] = [
        (Command::CurveSine, Self::Sine),
        (Command::CurveSquare, Self::Square),
        (Command::CurveTriangle, Self::Triangle),
        (Command::CurveSawUp, Self::SawUp),
        (Command::CurveSawDown, Self::SawDown),
    ];

    pub(crate) fn icon(self) -> Icon {
        match self {
            Self::Sine => Icon::Sine,
            Self::Square => Icon::SquareWave,
            Self::Triangle => Icon::TriangleWave,
            Self::SawUp => Icon::SawUp,
            Self::SawDown => Icon::SawDown,
        }
    }

    pub(crate) fn title(self) -> &'static str {
        Self::CHOICES
            .into_iter()
            .find(|&(_, shape)| shape == self)
            .map_or("Sine", |(command, _)| command.title())
    }

    pub(crate) fn points(self, start: u64, end: u64, low: u8, high: u8) -> Vec<(u64, u8)> {
        let duration = end - start;
        if duration == 0 {
            return vec![(start, high)];
        }
        let steps = duration.min(32);
        let mut ticks: BTreeSet<_> = (0..=steps)
            .map(|index| start + duration * index / steps)
            .collect();
        if self == Self::Square && duration >= 2 {
            let edge = start + duration.div_ceil(2);
            ticks.extend([edge - 1, edge]);
        }
        ticks
            .into_iter()
            .map(|tick| {
                let phase = (tick - start) as f64 / duration as f64;
                let level = match self {
                    Self::Sine => 0.5 + 0.5 * (std::f64::consts::TAU * phase).sin(),
                    Self::Square => {
                        if phase < 0.5 {
                            1.0
                        } else {
                            0.0
                        }
                    }
                    Self::Triangle => 1.0 - (phase * 2.0 - 1.0).abs(),
                    Self::SawUp => phase,
                    Self::SawDown => 1.0 - phase,
                };
                (tick, low + (f64::from(high - low) * level).round() as u8)
            })
            .collect()
    }
}

pub(crate) struct Stroke<Owner, Item> {
    pub owner: Owner,
    pub start: Pos2,
    pub last: Pos2,
    pub snap: clef_model::midi::Snap,
    pub touched: BTreeSet<Item>,
}

impl<Owner, Item> Stroke<Owner, Item> {
    pub fn new(owner: Owner, start: Pos2, snap: clef_model::midi::Snap) -> Self {
        Self {
            owner,
            start,
            last: start,
            snap,
            touched: BTreeSet::new(),
        }
    }
}

/// Intersect the sampled stroke segment with an item. Two sparse pointer samples must collect
/// everything they cross, without collecting items outside the segment's actual path.
pub(crate) fn crosses(start: Pos2, end: Pos2, rect: Rect) -> bool {
    let mut lo: f32 = 0.0;
    let mut hi: f32 = 1.0;
    for (a, b, min, max) in [
        (start.x, end.x, rect.left(), rect.right()),
        (start.y, end.y, rect.top(), rect.bottom()),
    ] {
        let delta = b - a;
        if delta == 0.0 {
            if a < min || a > max {
                return false;
            }
        } else {
            let first = (min - a) / delta;
            let last = (max - a) / delta;
            lo = lo.max(first.min(last));
            hi = hi.min(first.max(last));
        }
    }
    lo <= hi
}

/// A stroke includes its first item and uses the same spacing in either direction.
pub(crate) fn starts(start: u64, end: u64, step: u64) -> impl Iterator<Item = u64> {
    let count = (start.abs_diff(end) / step + 1).min(4096);
    (0..count).map(move |index| {
        if end >= start {
            start + index * step
        } else {
            start - index * step
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use eframe::egui::pos2;

    #[test]
    fn sparse_stroke_intersects_only_items_in_its_path() {
        let from = pos2(0.0, 0.0);
        let to = pos2(20.0, 20.0);
        assert!(crosses(
            from,
            to,
            Rect::from_min_max(pos2(7.0, 7.0), pos2(9.0, 10.0))
        ));
        assert!(!crosses(
            from,
            to,
            Rect::from_min_max(pos2(7.0, 11.0), pos2(9.0, 14.0))
        ));
    }

    #[test]
    fn a_spray_fills_intermediate_positions_in_both_directions() {
        assert_eq!(
            starts(60, 191, 30).collect::<Vec<_>>(),
            [60, 90, 120, 150, 180]
        );
        assert_eq!(
            starts(180, 59, 30).collect::<Vec<_>>(),
            [180, 150, 120, 90, 60]
        );
    }

    #[test]
    fn square_curve_puts_a_point_on_both_sides_of_the_edge() {
        let points = Waveform::Square.points(240, 1_200, 21, 100);
        assert_eq!(points.first(), Some(&(240, 100)));
        assert!(points.contains(&(719, 100)));
        assert!(points.contains(&(720, 21)));
        assert_eq!(points.last(), Some(&(1_200, 21)));
    }
}
