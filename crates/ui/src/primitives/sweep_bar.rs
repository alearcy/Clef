//! Sweep bar (T50): indeterminate progress for work whose length is not known. A 4-point `field`
//! track with 2-point corners; an `accent` highlight 30 % of its width, fading to nothing at
//! both ends, crosses it left to right once every 1.6 seconds, eased at both ends.
use crate::theme;
use eframe::egui::{Rect, Response, Sense, Ui, WidgetInfo, WidgetType, emath::easing, pos2, vec2};

/// Seconds for one crossing.
pub const SWEEP_SECONDS: f64 = 1.6;
/// Track height.
pub const HEIGHT: f32 = 4.0;
/// Default width beside a caption.
pub const WIDTH: f32 = 48.0;
const SLICES: usize = 12;

/// Where the highlight's centre is, 0…1 across the travel, `seconds` after the start.
pub fn phase(seconds: f64) -> f32 {
    easing::cubic_in_out(((seconds / SWEEP_SECONDS).fract()) as f32)
}

/// Draws the bar `width` wide and keeps it moving. `name` is the accessible name
/// ("Scanning plugins").
pub fn sweep_bar(ui: &mut Ui, width: f32, name: &str) -> Response {
    let (rect, response) = ui.allocate_exact_size(vec2(width, HEIGHT), Sense::hover());
    response.widget_info(|| WidgetInfo::labeled(WidgetType::ProgressIndicator, true, name));
    if ui.is_rect_visible(rect) {
        let track = Rect::from_center_size(rect.center(), vec2(rect.width(), HEIGHT));
        let painter = ui.painter_at(track);
        painter.rect_filled(track, 2.0, theme::FIELD);
        let span = track.width() * 0.3;
        // The highlight enters from beyond the left end and leaves beyond the right one.
        let centre = track.left() - span / 2.0
            + (track.width() + span) * phase(ui.input(|input| input.time));
        let slice = span / SLICES as f32;
        for index in 0..SLICES {
            let t = (index as f32 + 0.5) / SLICES as f32;
            let strength = 1.0 - (2.0 * t - 1.0).abs();
            let left = centre - span / 2.0 + index as f32 * slice;
            painter.rect_filled(
                Rect::from_min_max(pos2(left, track.top()), pos2(left + slice, track.bottom())),
                0.0,
                theme::ACCENT.gamma_multiply(strength),
            );
        }
        ui.ctx().request_repaint();
    }
    response
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_highlight_crosses_once_per_sweep_and_eases_at_both_ends() {
        assert_eq!(phase(0.0), 0.0);
        assert!((phase(SWEEP_SECONDS / 2.0) - 0.5).abs() < 1e-4);
        assert!(phase(SWEEP_SECONDS * 0.1) < 0.1, "slow at the start");
        assert!(phase(SWEEP_SECONDS * 0.9) > 0.9, "slow at the end");
        assert!((phase(SWEEP_SECONDS * 1.25) - phase(SWEEP_SECONDS * 0.25)).abs() < 1e-4);
    }
}
