//! Track-state button (T18 Phase 3): record arm, identical on every surface. No filled tile: the
//! glyph is the lamp (UI10). Off is a `secondary` target; armed turns it `danger` with a filled
//! centre; a recording take squares it; disabled is `disabled`.
use crate::theme;
use eframe::egui::{self, Ui};

/// Returns true when clicked. The accessible name says what a click does.
pub fn record_arm(
    ui: &mut Ui,
    track: &str,
    enabled: bool,
    armed: bool,
    recording: bool,
    keyboard: bool,
) -> bool {
    record_arm_for(ui, track, "MIDI", enabled, armed, recording, keyboard)
}

/// T14: the record arm of an audio (`kind` "audio") or MIDI track; returns true when clicked.
pub fn record_arm_for(
    ui: &mut Ui,
    track: &str,
    kind: &str,
    enabled: bool,
    armed: bool,
    recording: bool,
    keyboard: bool,
) -> bool {
    let name = if recording {
        format!("Recording {kind} on {track}")
    } else if armed {
        format!("Disarm {track}")
    } else {
        format!("Arm {track} for {kind} recording")
    };
    let response = ui.add_enabled(
        enabled,
        egui::Button::new("")
            .frame(false)
            .min_size(egui::vec2(28.0, ui.available_height().clamp(20.0, 44.0))),
    );
    response.widget_info(|| {
        egui::WidgetInfo::selected(egui::WidgetType::SelectableLabel, enabled, armed, &name)
    });
    let painter = ui.painter();
    let center = response.rect.center();
    let color = if armed {
        theme::DANGER
    } else if enabled {
        theme::SECONDARY
    } else {
        theme::DISABLED
    };
    painter.circle_stroke(center, 6.0, egui::Stroke::new(1.0_f32, color));
    if recording {
        painter.rect_filled(
            egui::Rect::from_center_size(center, egui::vec2(5.0, 5.0)),
            0.0,
            color,
        );
    } else if armed {
        painter.circle_filled(center, 3.0, color);
    } else {
        painter.circle_stroke(center, 2.5, egui::Stroke::new(1.0_f32, color));
    }
    if response.has_focus() && keyboard || response.hovered() && enabled {
        painter.rect_stroke(
            egui::Rect::from_center_size(center, egui::vec2(20.0, 20.0)),
            3.0,
            egui::Stroke::new(
                1.0_f32,
                if response.has_focus() && keyboard {
                    theme::ACCENT
                } else {
                    theme::FIELD
                },
            ),
            egui::StrokeKind::Inside,
        );
    }
    response.on_hover_text(name).clicked()
}

/// T14 U3: an audio track's monitor button. The speaker is `secondary` when Off, `accent` when
/// On; Auto adds a small "A" and lights `accent` only while it is monitoring. Returns true when
/// clicked (the caller toggles Off and On).
pub fn monitor(
    ui: &mut Ui,
    track: &str,
    mode: clef_model::project::Monitor,
    active: bool,
    enabled: bool,
    keyboard: bool,
) -> bool {
    use clef_model::project::Monitor;
    let state = match (mode, active) {
        (Monitor::Off, _) => "off",
        (Monitor::On, _) => "on",
        (Monitor::Auto, true) => "auto, monitoring now",
        (Monitor::Auto, false) => "auto, not monitoring now",
    };
    let name = format!("Monitor {track}, {state}");
    let response = ui.add_enabled(
        enabled,
        egui::Button::new("")
            .frame(false)
            .min_size(egui::vec2(28.0, ui.available_height().clamp(20.0, 44.0))),
    );
    response.widget_info(|| {
        egui::WidgetInfo::selected(
            egui::WidgetType::SelectableLabel,
            enabled,
            mode != Monitor::Off,
            &name,
        )
    });
    let painter = ui.painter();
    let center = response.rect.center();
    let color = if !enabled {
        theme::DISABLED
    } else if mode == Monitor::On || (mode == Monitor::Auto && active) {
        theme::ACCENT
    } else {
        theme::SECONDARY
    };
    let point = |x: f32, y: f32| center + egui::vec2(x, y);
    painter.rect_filled(
        egui::Rect::from_min_max(point(-6.0, -2.0), point(-3.0, 2.0)),
        0.0,
        color,
    );
    painter.add(egui::Shape::convex_polygon(
        vec![
            point(-3.0, -2.0),
            point(1.0, -5.5),
            point(1.0, 5.5),
            point(-3.0, 2.0),
        ],
        color,
        egui::Stroke::NONE,
    ));
    painter.add(egui::Shape::line(
        vec![point(3.5, -3.0), point(5.0, 0.0), point(3.5, 3.0)],
        egui::Stroke::new(1.0_f32, color),
    ));
    if mode == Monitor::Auto {
        painter.text(
            point(6.5, 5.5),
            egui::Align2::CENTER_CENTER,
            "A",
            egui::FontId::proportional(theme::text::TINY),
            color,
        );
    }
    if response.has_focus() && keyboard || response.hovered() && enabled {
        painter.rect_stroke(
            egui::Rect::from_center_size(center, egui::vec2(20.0, 20.0)),
            3.0,
            egui::Stroke::new(
                1.0_f32,
                if response.has_focus() && keyboard {
                    theme::ACCENT
                } else {
                    theme::FIELD
                },
            ),
            egui::StrokeKind::Inside,
        );
    }
    response.on_hover_text(name).clicked()
}
