//! Tap button (T50): a send's pre/post-fader switch as a glyph. The tap branches above the
//! fader cap for pre and below it for post. On = pre-fader. The host owns the state.
use super::icons::Icon;
use crate::{paint, theme};
use eframe::egui::{Response, Sense, Stroke, StrokeKind, Ui, WidgetInfo, WidgetType, vec2};

/// Width in a mixer send row.
pub const NARROW: f32 = 12.0;
const GLYPH: f32 = 10.0;

/// `name` is the send ("Reverb"); the accessible name is "{name} pre-fader", selected when on.
pub fn tap_button(
    ui: &mut Ui,
    name: &str,
    pre: bool,
    width: f32,
    height: f32,
    enabled: bool,
) -> Response {
    let response = ui.add_enabled(enabled, |ui: &mut Ui| {
        ui.allocate_response(vec2(width, height), Sense::click())
    });
    let enabled = response.enabled();
    let label = format!("{name} pre-fader");
    response
        .widget_info(|| WidgetInfo::selected(WidgetType::SelectableLabel, enabled, pre, &label));
    if ui.is_rect_visible(response.rect) {
        let painter = ui.painter_at(response.rect);
        if enabled && response.hovered() {
            painter.rect_filled(response.rect, 2.0, paint::hover_fill());
        }
        let colour = if !enabled {
            theme::DISABLED
        } else if pre {
            theme::ACCENT
        } else if response.hovered() {
            theme::TEXT
        } else {
            theme::SECONDARY
        };
        let icon = if pre { Icon::SendPre } else { Icon::SendPost };
        icon.paint(&painter, response.rect.center(), GLYPH, colour);
        if paint::keyboard(ui.ctx()) && response.has_focus() {
            painter.rect_stroke(
                response.rect.shrink(0.5),
                2.0,
                Stroke::new(1.0_f32, theme::ACCENT),
                StrokeKind::Inside,
            );
        }
    }
    response.on_hover_text(if pre {
        "Pre-fader send; click for post-fader"
    } else {
        "Post-fader send; click for pre-fader"
    })
}
