use super::timeline::{self, Viewport};
use crate::theme;
use clef_model::mixer::automation::{Envelope, Parameter, Point};
use eframe::egui::{self, Color32, Pos2, Rect, Response, Ui};

pub(crate) fn lane(
    ui: &Ui,
    header: Rect,
    band: Rect,
    id: egui::Id,
    (label, title): (&str, &str),
    enabled: bool,
) -> Response {
    let response = ui.interact(
        band,
        id,
        if enabled {
            egui::Sense::click_and_drag()
        } else {
            egui::Sense::hover()
        },
    );
    response.widget_info(|| egui::WidgetInfo::labeled(egui::WidgetType::Other, enabled, title));
    let painter = ui.painter_at(header);
    timeline::take::header_fill(&painter, header);
    timeline::take::header_stripe(&painter, header);
    timeline::take::name(
        &painter,
        Pos2::new(
            header.left() + 2.0 * theme::metric::STRIPE,
            header.center().y,
        ),
        label,
    );
    timeline::paint_focus(ui, &response);
    response
}

pub(crate) fn value_at(band: Rect, y: f32, parameter: Parameter) -> i16 {
    let (min, max) = parameter.control().bounds();
    let proportion = ((band.bottom() - y) / band.height()).clamp(0.0, 1.0);
    (f32::from(min) + proportion * f32::from(max - min)).round() as i16
}

fn y(band: Rect, value: f64, parameter: Parameter) -> f32 {
    let (min, max) = parameter.control().bounds();
    let inset = theme::TOOL_STROKE;
    band.bottom()
        - inset
        - ((value - f64::from(min)) / f64::from(max - min)) as f32 * (band.height() - 2.0 * inset)
}

pub(crate) fn paint_envelope(
    ui: &Ui,
    band: Rect,
    time: &Viewport,
    parameter: Parameter,
    envelope: &Envelope,
    manual: i16,
    colour: Color32,
) {
    let visible = band.intersect(ui.clip_rect());
    if !visible.is_positive() {
        return;
    }
    let start = time.tick_at(visible.left() - band.left());
    let end = time.tick_at(visible.right() - band.left());
    let start_value = envelope.value_at(start).unwrap_or(f64::from(manual));
    let mut previous = start_value;
    let mut vertices = vec![Pos2::new(visible.left(), y(band, start_value, parameter))];
    let strokes = envelope.strokes();
    let start_index = strokes
        .partition_point(|stroke| stroke[0].tick <= start)
        .saturating_sub(1);
    for stroke in &strokes[start_index..] {
        let first = stroke[0].tick;
        if first > end {
            break;
        }
        let x = |tick| band.left() + time.x(tick);
        if first > start {
            vertices.push(Pos2::new(x(first), y(band, previous, parameter)));
        }
        for point in stroke
            .iter()
            .skip(stroke.partition_point(|point| point.tick <= start))
            .take_while(|point| point.tick <= end)
        {
            previous = f64::from(point.value);
            vertices.push(Pos2::new(x(point.tick), y(band, previous, parameter)));
        }
    }
    let end_value = envelope.value_at(end).unwrap_or(f64::from(manual));
    vertices.push(Pos2::new(visible.right(), y(band, end_value, parameter)));
    let painter = ui.painter_at(visible);
    painter.add(egui::Shape::line(
        vertices,
        egui::Stroke::new(theme::TOOL_STROKE, colour),
    ));
}

pub(crate) fn preview(
    ui: &Ui,
    band: Rect,
    time: &Viewport,
    parameter: Parameter,
    points: &[Point],
) {
    let vertices = points
        .iter()
        .map(|point| {
            Pos2::new(
                band.left() + time.x(point.tick),
                y(band, f64::from(point.value), parameter),
            )
        })
        .collect();
    super::piano_roll::automation_preview(ui, band, vertices);
}
