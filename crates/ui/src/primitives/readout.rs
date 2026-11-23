//! Readout chip (T50): a value badge shown while a drag changes something. Not interactive:
//! `field` fill, 2-point corners, caption text, padding 4 × 2, kept inside `bounds`.
use crate::theme::{self, text};
use eframe::egui::{Align2, Painter, Pos2, Rect, vec2};

const PADDING: eframe::egui::Vec2 = vec2(4.0, 2.0);

/// The chip's rectangle for a label of `size`, its left-centre at `anchor`, moved to stay
/// inside `bounds`.
pub fn place(anchor: Pos2, size: eframe::egui::Vec2, bounds: Rect) -> Rect {
    let chip = size + 2.0 * PADDING;
    let left = anchor.x.min(bounds.right() - chip.x).max(bounds.left());
    let top = (anchor.y - chip.y / 2.0)
        .min(bounds.bottom() - chip.y)
        .max(bounds.top());
    Rect::from_min_size(eframe::egui::pos2(left, top), chip)
}

/// Paints `label` with its left-centre at `anchor`, inside `bounds`; returns the chip rectangle.
pub fn readout(painter: &Painter, anchor: Pos2, label: &str, bounds: Rect) -> Rect {
    let font = eframe::egui::FontId::proportional(text::CAPTION);
    let galley = painter.layout_no_wrap(label.to_owned(), font, theme::TEXT);
    let rect = place(anchor, galley.size(), bounds);
    painter.rect_filled(rect, 2.0, theme::FIELD);
    painter.galley(
        Align2::LEFT_CENTER
            .anchor_size(rect.left_center() + vec2(PADDING.x, 0.0), galley.size())
            .min,
        galley,
        theme::TEXT,
    );
    rect
}

#[cfg(test)]
mod tests {
    use super::*;
    use eframe::egui::pos2;

    #[test]
    fn the_chip_stays_inside_its_bounds() {
        let bounds = Rect::from_min_max(pos2(0.0, 0.0), pos2(100.0, 40.0));
        let size = vec2(30.0, 10.0);
        assert_eq!(place(pos2(10.0, 20.0), size, bounds).min, pos2(10.0, 13.0));
        assert_eq!(place(pos2(90.0, 38.0), size, bounds).max, pos2(100.0, 40.0));
        assert_eq!(place(pos2(-5.0, 2.0), size, bounds).min, pos2(0.0, 0.0));
    }
}
