//! Snapshot registry for the startup, recovery and edit history surfaces.
mod fixtures;
use crate::{App, Snapshot, startup::Startup};
use clef_model::{
    Result,
    midi::{ClipEdit, Event, Message, Mode, Snap},
};
use clef_session::{HistoryView, RecentProject, RecentStatus, RecoveryEntry};
use eframe::{egui, icon_data::IconDataExt};
use fixtures::*;
use std::{
    path::PathBuf,
    time::{Duration, UNIX_EPOCH},
};

const CASES: &[&str] = &[
    "startup-loading",
    "startup-empty",
    "startup-recent",
    "startup-missing",
    "startup-incompatible",
    "startup-read-only",
    "recovery-ready",
    "recovery-fallback",
    "recovery-unavailable",
    "recovery-discard",
    "recovery-later",
];
const HISTORY_CASES: &[&str] = &["history-empty", "history-ready", "history-locked"];
const MIXER_CASES: &[&str] = &[
    "empty",
    "stopped",
    "playing",
    "long-bank",
    "header",
    "header-long",
    "header-dock",
];
const ROUTING_CASES: &[&str] = &["buses", "solo", "long-sends", "empty"];
const INSERT_CASES: &[&str] = &[
    "empty",
    "populated",
    "insertion",
    "bypassed",
    "missing",
    "failed",
    "late",
    "long-chain",
    "vi-bypassed",
    "vi-offline",
    "vi-empty",
];
const TRANSPORT_CASES: &[&str] = &["stopped", "looping", "count-in", "recording"];
const ARRANGEMENT_CASES: &[&str] = &[
    "arrangement-selected",
    "arrangement-overlap",
    "arrangement-repeat",
    "arrangement-snap-preview",
    "arrangement-free-preview",
    "arrangement-zoomed",
    "arrangement-menu",
    "arrangement-split-confirm",
    "arrangement-refused",
];
/// T41 session-window cases: the default layout, the Editor and Mixer toggles, a track search,
/// and an active Fit Height.
const SESSION_CASES: &[&str] = &[
    "session",
    "editor",
    "mixer",
    "search",
    "fit",
    "mixer-full",
    "functions",
    "no-clip",
    "rulers",
    "empty",
];
/// T14: audio tracks and their parts (D05, D106).
const AUDIO_CASES: &[&str] = &[
    "audio-parts",
    "audio-recording",
    "audio-new-tracks",
    "audio-missing",
    "audio-rate",
    "audio-interrupted",
    "audio-stopped",
];
/// T27: audio take lanes, Solo Take, fades and crossfades, and Settings › Editing.
const TAKES_CASES: &[&str] = &["takes-lanes", "takes-solo", "takes-fades", "takes-settings"];
const EDITING_CASES: &[&str] = &[
    "arrangement-five",
    "arrangement-height-24",
    "arrangement-height-160",
    "roll-empty",
    "roll-rows-6",
    "roll-rows-24",
];
const ROLL_CASES: &[&str] = &[
    "dock",
    "single",
    "multiple",
    "selection",
    "snap-preview",
    "velocity",
    "linear-cc",
    "curved-cc",
    "switch-cc",
    "empty",
    "unavailable",
];

struct Gallery {
    app: App,
    output: PathBuf,
    width: u32,
    scale: u32,
    cases: &'static [&'static str],
    prefix: &'static str,
    case: usize,
    frames: usize,
    specimens: crate::primitives::specimens::Specimens,
    result: std::sync::Arc<std::sync::Mutex<Option<Result<()>>>>,
}
impl Gallery {
    fn install(&mut self, ctx: &egui::Context) {
        let case = self.cases[self.case];
        if self.prefix == "t18" {
            egui::Popup::close_all(ctx);
            self.frames = 0;
            return;
        }
        if self.prefix == "t41" {
            egui::Popup::close_all(ctx);
            session_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t14" {
            egui::Popup::close_all(ctx);
            audio_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t27" {
            egui::Popup::close_all(ctx);
            takes_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t40" {
            egui::Popup::close_all(ctx);
            editing_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t34" {
            arrangement_fixture(&mut self.app, "");
            let view = &mut self.app.view;
            view.active = true;
            view.armed = Some(1);
            view.record_unavailable = None;
            view.recording = matches!(case, "count-in" | "recording");
            view.transport.phase = match case {
                "count-in" => clef_session::TransportPhase::CountingIn,
                "recording" => clef_session::TransportPhase::Playing,
                _ => clef_session::TransportPhase::Stopped,
            };
            view.recording_region = (case == "recording").then_some([0, 1_920]);
            view.project.timeline.looping = case != "stopped";
            view.project.timeline.loop_range = [0, 1_920];
            view.project.timeline.click = case != "stopped";
            self.frames = 0;
            return;
        }
        if self.prefix == "t11" {
            mixer_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t12" {
            insert_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t15" {
            routing_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t10" {
            piano_roll_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t09" {
            egui::Popup::close_all(ctx);
            arrangement_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t08" {
            self.app.view = history_fixture(case);
            self.app.history_window.open = true;
            self.frames = 0;
            return;
        }
        self.app.view = fixture(case);
        self.app.startup = Startup::default();
        self.app.startup.update(&self.app.view);
        match case {
            "recovery-discard" => self
                .app
                .dispatch_startup(crate::Command::DiscardRecovery, ctx),
            "recovery-later" => self
                .app
                .dispatch_startup(crate::Command::RecoveryLater, ctx),
            _ => {}
        }
        self.frames = 0;
    }
}

impl eframe::App for Gallery {
    fn clear_color(&self, visuals: &egui::Visuals) -> [f32; 4] {
        self.app.clear_color(visuals)
    }
    fn logic(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        if self.case == self.cases.len() {
            return;
        }
        let screenshot = ctx.input(|i| {
            i.events.iter().find_map(|event| {
                if let egui::Event::Screenshot { image, .. } = event {
                    Some(image.clone())
                } else {
                    None
                }
            })
        });
        if let Some(image) = screenshot {
            let icon = egui::IconData {
                rgba: image
                    .pixels
                    .iter()
                    .flat_map(|pixel| pixel.to_srgba_unmultiplied())
                    .collect(),
                width: image.size[0] as u32,
                height: image.size[1] as u32,
            };
            let result = icon.to_png_bytes().map_err(Into::into).and_then(|bytes| {
                std::fs::write(
                    self.output.join(format!(
                        "{}-{}-{}{}.png",
                        self.prefix,
                        self.cases[self.case],
                        self.width,
                        if self.scale == 2 { "@2x" } else { "" }
                    )),
                    bytes,
                )?;
                Ok(())
            });
            if result.is_err() || self.case + 1 == self.cases.len() {
                *self.result.lock().unwrap() = Some(result);
                self.case = self.cases.len();
                ctx.send_viewport_cmd(egui::ViewportCommand::Close);
            } else {
                self.case += 1;
                self.install(ctx);
            }
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _: &mut eframe::Frame) {
        if self.case == self.cases.len() {
            return;
        }
        let ctx = ui.ctx().clone();
        self.draw(ui, &ctx);
        self.frames += 1;
        if self.frames == 4 {
            ctx.send_viewport_cmd(egui::ViewportCommand::Screenshot(Default::default()));
        }
        ctx.request_repaint_after(Duration::from_millis(40));
    }
}

impl Gallery {
    /// Draws the current case; shared by the screenshot run and the accessibility walk.
    fn draw(&mut self, ui: &mut egui::Ui, ctx: &egui::Context) {
        let ctx = ctx.clone();
        if self.prefix == "t18" {
            crate::paint::set_keyboard(&ctx, true);
            self.specimens.show(ui, &ctx, self.cases[self.case]);
        } else if self.prefix == "t40" && self.cases[self.case].starts_with("roll-") {
            egui::Frame::new().inner_margin(12.0).show(ui, |ui| {
                let height = ui.available_height() - 24.0;
                let app = &mut self.app;
                app.piano_roll.show(
                    ui,
                    height,
                    &app.view,
                    &app.arrangement_ui.selected,
                    app.view.edit_history.available,
                );
            });
        } else if self.prefix == "t10" && self.cases[self.case] != "dock" {
            egui::Frame::new().inner_margin(12.0).show(ui, |ui| {
                let height = ui.available_height() - 100.0;
                let app = &mut self.app;
                app.piano_roll.show(
                    ui,
                    height,
                    &app.view,
                    &app.arrangement_ui.selected,
                    app.view.edit_history.available,
                );
            });
        } else if matches!(
            self.prefix,
            "t08" | "t09" | "t10" | "t11" | "t12" | "t14" | "t15" | "t27" | "t34" | "t40" | "t41"
        ) {
            // main_surface lays out its own margins (T41).
            self.app.main_surface(ui, &ctx);
            if self.prefix == "t08" {
                self.app.history_window.show(
                    &ctx,
                    &self.app.view.edit_history,
                    self.app.view.edit_history.available,
                );
            } else {
                self.app.confirmation(&ctx);
            }
            if self.prefix == "t14" {
                self.app.new_tracks_window(&ctx);
                self.app.import_dialogs(&ctx);
            }
            if self.prefix == "t27" {
                self.app.settings(&ctx);
            }
        } else {
            self.app.startup_surface(ui, &ctx);
        }
    }
}

pub fn render_startup(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t07", CASES)
}

pub fn render_history(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t08", HISTORY_CASES)
}

pub fn render_arrangement(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t09", ARRANGEMENT_CASES)
}

pub fn render_piano_roll(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t10", ROLL_CASES)
}

pub fn render_mixer(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t11", MIXER_CASES)
}

pub fn render_inserts(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t12", INSERT_CASES)
}

pub fn render_routing(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t15", ROUTING_CASES)
}

pub fn render_primitives(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(
        output,
        width,
        scale,
        "t18",
        crate::primitives::specimens::CASES,
    )
}

pub fn render_editing(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t40", EDITING_CASES)
}

pub fn render_audio(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t14", AUDIO_CASES)
}

pub fn render_takes(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t27", TAKES_CASES)
}

pub fn render_session(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t41", SESSION_CASES)
}

pub fn render_transport(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t34", TRANSPORT_CASES)
}

/// Renders every case of a stage. `scale` 2 renders at `pixels_per_point = 2.0` (Retina) and
/// names the files `…-1024@2x.png`; the window is then twice the size in physical pixels.
fn render(
    output: PathBuf,
    width: u32,
    scale: u32,
    prefix: &'static str,
    cases: &'static [&'static str],
) -> Result<()> {
    if !matches!(width, 1024 | 760) {
        return Err("gallery width must be 1024 or 760 points".into());
    }
    if !matches!(scale, 1 | 2) {
        return Err("gallery scale must be 1 or 2".into());
    }
    std::fs::create_dir_all(&output)?;
    let height = if prefix == "t15" {
        900.0
    } else if matches!(prefix, "t11" | "t12" | "t41" | "t14" | "t27") {
        768.0
    } else {
        640.0
    };
    let result = std::sync::Arc::new(std::sync::Mutex::new(None));
    let completion = result.clone();
    eframe::run_native(
        "Clef Gallery",
        eframe::NativeOptions {
            viewport: egui::ViewportBuilder::default()
                .with_inner_size([(width * scale) as f32, height * scale as f32]),
            ..Default::default()
        },
        Box::new(move |cc| {
            // The gallery display reports 1.0; the zoom factor gives the requested scale.
            cc.egui_ctx.set_zoom_factor(
                scale as f32 / cc.egui_ctx.native_pixels_per_point().unwrap_or(1.0),
            );
            let mut gallery = Gallery {
                app: App::new(cc.egui_ctx.clone(), PathBuf::new()),
                output,
                width,
                scale,
                prefix,
                cases,
                frames: 0,
                case: 0,
                specimens: crate::primitives::specimens::Specimens::for_screenshots(),
                result: completion,
            };
            gallery.install(&cc.egui_ctx);
            Ok(Box::new(gallery))
        }),
    )
    .map_err(|error| error.to_string())?;
    result
        .lock()
        .unwrap()
        .take()
        .ok_or("gallery closed before all screenshots")?
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Every gallery stage and case, as `render` runs them.
    const STAGES: &[(&str, &[&str])] = &[
        ("t07", CASES),
        ("t08", HISTORY_CASES),
        ("t09", ARRANGEMENT_CASES),
        ("t10", ROLL_CASES),
        ("t11", MIXER_CASES),
        ("t12", INSERT_CASES),
        ("t15", ROUTING_CASES),
        ("t18", crate::primitives::specimens::CASES),
        ("t34", TRANSPORT_CASES),
        ("t40", EDITING_CASES),
        ("t41", SESSION_CASES),
        ("t14", AUDIO_CASES),
        ("t27", TAKES_CASES),
    ];

    #[test]
    fn dragging_on_an_audio_take_lane_in_the_app_sends_a_comp() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut gallery = Gallery {
            app: App::new(ctx.clone(), PathBuf::new()),
            output: PathBuf::new(),
            width: 1024,
            scale: 1,
            prefix: "t27",
            cases: TAKES_CASES,
            frames: 0,
            case: 0,
            specimens: crate::primitives::specimens::Specimens::for_screenshots(),
            result: Default::default(),
        };
        gallery.install(&ctx);
        let screen = egui::Rect::from_min_size(egui::Pos2::ZERO, egui::vec2(1024.0, 768.0));
        let run = |events: Vec<egui::Event>, gallery: &mut Gallery| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(screen),
                    events,
                    ..Default::default()
                },
                |ui| gallery.draw(ui, &ctx),
            )
        };
        let mut band = None;
        for _ in 0..3 {
            let output = run(Vec::new(), &mut gallery);
            if let Some(tree) = output.platform_output.accesskit_update {
                for (_, node) in &tree.nodes {
                    if node.label().is_some_and(|l| l.ends_with("take 1 lane")) {
                        band = node.bounds();
                    }
                }
            }
        }
        let band = band.expect("take 1 lane band");
        let y = ((band.y0 + band.y1) / 2.0) as f32;
        let from = egui::pos2(band.x0 as f32 + 120.0, y);
        let to = egui::pos2(band.x0 as f32 + 220.0, y);
        let press = |pos, pressed| egui::Event::PointerButton {
            pos,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        assert!(gallery.app.busy_since.is_none());
        for events in [
            vec![egui::Event::PointerMoved(from)],
            vec![press(from, true)],
            vec![egui::Event::PointerMoved(from + egui::vec2(40.0, 0.0))],
            vec![egui::Event::PointerMoved(to)],
            vec![press(to, false)],
        ] {
            run(events, &mut gallery);
        }
        assert!(
            gallery.app.busy_since.is_some(),
            "the drag sent no action; status: {}",
            gallery.app.status
        );
    }

    /// Interactive accesskit nodes without a name, or sliders without a value, in one case.
    fn unnamed(prefix: &'static str, cases: &'static [&'static str], case: usize) -> Vec<String> {
        use egui::accesskit::{Action, Role};
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut gallery = Gallery {
            app: App::new(ctx.clone(), PathBuf::new()),
            output: PathBuf::new(),
            width: 1024,
            scale: 1,
            prefix,
            cases,
            frames: 0,
            case,
            specimens: crate::primitives::specimens::Specimens::for_screenshots(),
            result: Default::default(),
        };
        gallery.install(&ctx);
        let mut tree = None;
        for _ in 0..3 {
            let output = ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 900.0),
                    )),
                    ..Default::default()
                },
                |ui| gallery.draw(ui, &ctx),
            );
            tree = output.platform_output.accesskit_update;
        }
        let tree = tree.expect("accesskit tree");
        let mut problems = Vec::new();
        for (id, node) in &tree.nodes {
            // egui's own ScrollArea bars carry no name; the scrolled content is what is read.
            let interactive = node.role() != Role::ScrollBar
                && (node.supports_action(Action::Click) || node.supports_action(Action::Focus));
            let named = node.label().is_some_and(|label| !label.trim().is_empty())
                || node
                    .value()
                    .is_some_and(|value| !value.trim().is_empty() && node.role() != Role::Slider);
            if interactive && !named {
                problems.push(format!(
                    "{prefix}-{}: {:?} {id:?} without a name at {:?}",
                    cases[case],
                    node.role(),
                    node.bounds()
                ));
            }
            if node.role() == Role::Slider
                && node.numeric_value().is_none()
                && node.value().is_none()
            {
                problems.push(format!(
                    "{prefix}-{}: slider {:?} without a value",
                    cases[case],
                    node.label()
                ));
            }
        }
        problems
    }

    #[test]
    fn resizing_to_the_minimum_width_and_back_keeps_controls_in_the_window() {
        use egui::accesskit::Action;
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        let mut outside = Vec::new();
        // The arrangement fits its window; mixer strips scroll, and its docked Master is covered by
        // `mixer_master_stays_docked_and_track_meters_line_up_at_both_widths`.
        arrangement_fixture(&mut app, "arrangement-selected");
        for width in [1024.0, 760.0, 1024.0, 760.0] {
            let mut tree = None;
            for _ in 0..3 {
                let output = ctx.run_ui(
                    egui::RawInput {
                        screen_rect: Some(egui::Rect::from_min_size(
                            egui::Pos2::ZERO,
                            egui::vec2(width, 480.0),
                        )),
                        ..Default::default()
                    },
                    |ui| app.main_surface(ui, &ctx),
                );
                tree = output.platform_output.accesskit_update;
            }
            for (_, node) in tree.unwrap().nodes {
                let interactive =
                    node.supports_action(Action::Click) || node.supports_action(Action::Focus);
                if let Some(bounds) = node.bounds().filter(|_| interactive)
                    && (bounds.x0 < -0.5 || bounds.x1 > f64::from(width) + 0.5)
                {
                    outside.push(format!(
                        "{width}: {:?} {:?} {:?} {:?}",
                        node.role(),
                        node.label(),
                        node.value(),
                        bounds
                    ));
                }
            }
        }
        assert!(
            outside.is_empty(),
            "controls outside the window: {outside:#?}"
        );
    }

    #[test]
    fn every_gallery_control_has_an_accessible_name() {
        let mut problems = Vec::new();
        for (prefix, cases) in STAGES {
            for case in 0..cases.len() {
                problems.extend(unnamed(prefix, cases, case));
            }
        }
        assert!(
            problems.is_empty(),
            "{} unnamed controls:\n{}",
            problems.len(),
            problems.join("\n")
        );
    }

    #[test]
    fn arrangement_and_roll_each_paint_one_continuous_playhead() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        editing_fixture(&mut app, "arrangement-five");
        let lower = app.view.project.midi.clips(1)[0].id();
        app.piano_roll
            .open(lower, app.view.project.midi.find_clip(lower).unwrap().1);
        app.piano_roll_open = true;
        let mut output = None;
        for _ in 0..3 {
            output = Some(ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 1000.0),
                    )),
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            ));
        }
        let playheads: Vec<_> = output
            .unwrap()
            .shapes
            .into_iter()
            .filter_map(|clipped| match clipped.shape {
                egui::Shape::LineSegment { points, stroke }
                    if stroke.color == crate::theme::ACCENT
                        && points[0].x == points[1].x
                        && (points[1].y - points[0].y).abs() > 60.0 =>
                {
                    Some((points[0].y.min(points[1].y), points[0].y.max(points[1].y)))
                }
                _ => None,
            })
            .collect();
        assert_eq!(
            playheads.len(),
            2,
            "one playhead per surface: {playheads:?}"
        );
        let tracks = 5.0 * f32::from(clef_model::project::DEFAULT_TRACK_HEIGHT);
        assert!(
            playheads.iter().any(|(top, bottom)| bottom - top > tracks),
            "the arrangement playhead runs through every track to the Master row"
        );
    }

    #[test]
    fn t46_buses_dock_above_the_master_row_and_stay_while_tracks_scroll() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        editing_fixture(&mut app, "arrangement-five");
        // Buses anywhere in the project order still dock below every track.
        for (at, id, name) in [(1, 90, "Drum Bus"), (4, 91, "Verb Bus")] {
            let mut bus = app.view.project.tracks[0].clone();
            bus.id = id;
            bus.name = name.into();
            bus.kind = clef_model::project::TrackKind::Bus;
            bus.plugin = None;
            app.view.project.tracks.insert(at, bus);
        }
        let render = |app: &mut App, height: f32| {
            let mut update = None;
            for _ in 0..2 {
                update = ctx
                    .run_ui(
                        egui::RawInput {
                            screen_rect: Some(egui::Rect::from_min_size(
                                egui::Pos2::ZERO,
                                egui::vec2(1024.0, height),
                            )),
                            ..Default::default()
                        },
                        |ui| app.main_surface(ui, &ctx),
                    )
                    .platform_output
                    .accesskit_update;
            }
            let tree = update.unwrap();
            let top = |label: &str| {
                tree.nodes.iter().find_map(|(_, node)| {
                    (node.label() == Some(label))
                        .then(|| node.bounds())
                        .flatten()
                        .map(|rect| rect.y0)
                })
            };
            let tracks: Vec<_> = app
                .view
                .project
                .tracks
                .iter()
                .filter(|track| track.is_instrument())
                .filter_map(|track| {
                    tree.nodes.iter().find_map(|(_, node)| {
                        node.label()
                            .is_some_and(|label| label.starts_with(&format!("{}\n", track.name)))
                            .then(|| node.bounds())
                            .flatten()
                            .map(|rect| rect.y0)
                    })
                })
                .collect();
            let master = top("Master stereo level").expect("Master meter");
            let verb = top("Verb Bus\nBus");
            assert!(
                verb.is_none_or(|verb| verb < master),
                "the Master row stays last: {verb:?} / {master}"
            );
            (top("Drum Bus\nBus"), verb, tracks)
        };
        // Tall enough for every track: the buses sit below all of them.
        let (drum, verb, tracks) = render(&mut app, 1000.0);
        let (drum, verb) = (drum.expect("Drum Bus row"), verb.expect("Verb Bus row"));
        assert!(drum < verb, "buses keep project order");
        assert_eq!(tracks.len(), 5);
        assert!(
            tracks.iter().all(|&track| track < drum),
            "buses dock below the tracks: {tracks:?} / {drum}"
        );
        // Short: the tracks scroll under a dock that stays put.
        let (docked, _, _) = render(&mut app, 520.0);
        app.arrangement_ui.v_offset = 10_000.0;
        let (scrolled, _, _) = render(&mut app, 520.0);
        assert!(docked.is_some());
        assert_eq!(scrolled, docked, "the dock does not scroll with the tracks");
        app.arrangement_ui.track_search = "verb".into();
        let (drum, verb, _) = render(&mut app, 1000.0);
        assert!(drum.is_none() && verb.is_some(), "search filters buses");
    }

    #[test]
    fn pointer_hover_and_click_open_the_effect_picker_at_the_visible_gap() {
        for width in [760.0, 1024.0] {
            let ctx = egui::Context::default();
            ctx.enable_accesskit();
            let mut app = App::new(ctx.clone(), PathBuf::new());
            insert_fixture(&mut app, "populated");
            app.catalog.effects = vec![app.view.project.tracks[0].inserts[0].plugin.clone()];
            let original = app.view.project.clone();
            let render = |app: &mut App, events| {
                ctx.run_ui(
                    egui::RawInput {
                        screen_rect: Some(egui::Rect::from_min_size(
                            egui::Pos2::ZERO,
                            egui::vec2(width, 768.0),
                        )),
                        events,
                        ..Default::default()
                    },
                    |ui| app.main_surface(ui, &ctx),
                )
            };
            let _ = render(&mut app, vec![]);
            let tree = render(&mut app, vec![])
                .platform_output
                .accesskit_update
                .unwrap();
            assert!(tree.nodes.iter().any(|(_, node)| {
                node.label() == Some("Strings, Plugin Glass Strings, Open instrument editor")
            }));
            let gap = tree
                .nodes
                .iter()
                .find_map(|(_, node)| {
                    (node.label() == Some("Strings, insert effect before Stereo Delay"))
                        .then(|| node.bounds())
                        .flatten()
                })
                .expect("insertion gap is accessible");
            let pos = egui::pos2(
                ((gap.x0 + gap.x1) / 2.0) as f32,
                ((gap.y0 + gap.y1) / 2.0) as f32,
            );
            let hovered = render(&mut app, vec![egui::Event::PointerMoved(pos)]);
            assert!(hovered.shapes.iter().any(|shape| matches!(&shape.shape,
                egui::Shape::LineSegment { points, stroke }
                    if stroke.color == crate::theme::ACCENT && stroke.width == 3.0
                        && (points[0].y - pos.y).abs() < 1.0
            )));
            for pressed in [true, false] {
                let clicked = render(
                    &mut app,
                    vec![egui::Event::PointerButton {
                        pos,
                        button: egui::PointerButton::Primary,
                        pressed,
                        modifiers: egui::Modifiers::NONE,
                    }],
                );
                if !pressed {
                    assert!(
                        clicked
                            .platform_output
                            .accesskit_update
                            .unwrap()
                            .nodes
                            .iter()
                            .any(|(_, node)| node.label() == Some("Tape EQ · VST3"))
                    );
                }
            }
            let _ = render(
                &mut app,
                vec![egui::Event::Key {
                    key: egui::Key::Escape,
                    physical_key: None,
                    pressed: true,
                    repeat: false,
                    modifiers: egui::Modifiers::NONE,
                }],
            );
            assert_eq!(app.view.project, original);
        }
    }

    #[test]
    fn the_editor_toggle_opens_the_selected_roll_from_the_mixer_and_closes_it_again() {
        let mut app = App::new(egui::Context::default(), PathBuf::new());
        session_fixture(&mut app, "mixer");
        assert!(app.mixer_ui.open);
        assert!(app.command_available(crate::Command::ShowEditor, false));
        app.toggle_editor();
        assert!(!app.mixer_ui.open, "Editor leaves the mixer");
        let clip = app
            .arrangement_ui
            .open_roll
            .take()
            .expect("a roll is requested");
        assert!(app.arrangement_ui.selected.contains(&clip));
        app.piano_roll_open = true;
        app.toggle_editor();
        assert!(!app.piano_roll_open, "a second press closes the roll");
        assert_eq!(app.arrangement_ui.open_roll, None);
    }

    #[test]
    fn the_lower_panel_docks_one_view_and_full_height_hides_the_arrangement() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        session_fixture(&mut app, "editor");
        let clip = app.arrangement_ui.open_roll.take().unwrap();
        app.arrangement_ui.open_roll = Some(clip);
        let labels = |app: &mut App, events: Vec<egui::Event>| {
            let render = |app: &mut App, events| {
                ctx.run_ui(
                    egui::RawInput {
                        screen_rect: Some(egui::Rect::from_min_size(
                            egui::Pos2::ZERO,
                            egui::vec2(1024.0, 768.0),
                        )),
                        events,
                        ..Default::default()
                    },
                    |ui| app.main_surface(ui, &ctx),
                )
            };
            let _ = render(app, events);
            let tree = render(app, vec![])
                .platform_output
                .accesskit_update
                .unwrap();
            tree.nodes
                .iter()
                .filter_map(|(_, node)| {
                    let label = node.label()?.to_owned();
                    Some((label, node.bounds()?))
                })
                .collect::<Vec<_>>()
        };
        let has = |labels: &[(String, egui::accesskit::Rect)], label: &str| {
            labels.iter().any(|(item, _)| item == label)
        };
        let docked = labels(&mut app, vec![]);
        assert!(app.piano_roll_open);
        assert!(
            has(&docked, "Find tracks"),
            "half height keeps the arrangement"
        );
        assert!(has(&docked, "Detach into Own Window"));
        assert!(has(&docked, "Full Height"));
        // Opening the mixer takes the editor's place (S1).
        app.dispatch_mixer(crate::Command::ShowMixer);
        assert!(app.mixer_ui.open && !app.piano_roll_open);
        // Full height hides the tool row and the arrangement (S2).
        app.dispatch(crate::Command::TogglePanelFull, &ctx);
        let full = labels(&mut app, vec![]);
        assert!(!has(&full, "Find tracks"));
        assert!(has(&full, "Half Height"));
        assert!(
            !app.enabled(crate::Command::SelectAllClips),
            "clip commands wait while the arrangement is hidden"
        );
        app.dispatch(crate::Command::TogglePanelFull, &ctx);
        assert!(app.enabled(crate::Command::SelectAllClips));
        // The panel's Close closes the mixer.
        let close = docked_close(&labels(&mut app, vec![]));
        let click = |pressed| egui::Event::PointerButton {
            pos: close,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        let _ = labels(&mut app, vec![click(true)]);
        let _ = labels(&mut app, vec![click(false)]);
        assert!(!app.mixer_ui.open);
    }

    /// T41 round 4: the instrument chosen in New Tracks stays chosen until Create.
    #[test]
    fn new_tracks_keeps_the_chosen_instrument() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        session_fixture(&mut app, "arrangement");
        app.catalog.plugins = vec![
            gallery_plugin("Pad", "VST3"),
            gallery_plugin("Strings", "CLAP"),
        ];
        app.new_tracks = Some(crate::NewTracks::default());
        let frame = |app: &mut App, events: Vec<egui::Event>| {
            let out = ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 768.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| {
                    app.main_surface(ui, &ctx);
                    app.new_tracks_window(&ctx);
                },
            );
            out.platform_output
                .accesskit_update
                .unwrap()
                .nodes
                .iter()
                .filter_map(|(_, n)| Some((n.label()?.to_owned(), n.bounds()?)))
                .collect::<Vec<_>>()
        };
        let at = |labels: &[(String, egui::accesskit::Rect)], name: &str| {
            let (_, r) = labels
                .iter()
                .find(|(l, _)| l.starts_with(name))
                .unwrap_or_else(|| panic!("{name}: {labels:?}"));
            egui::pos2(((r.x0 + r.x1) / 2.0) as f32, ((r.y0 + r.y1) / 2.0) as f32)
        };
        let click = |pos, pressed| egui::Event::PointerButton {
            pos,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        frame(&mut app, vec![]);
        let labels = frame(&mut app, vec![]);
        let menu = at(&labels, "Instrument: None");
        frame(
            &mut app,
            vec![egui::Event::PointerMoved(menu), click(menu, true)],
        );
        frame(&mut app, vec![click(menu, false)]);
        let labels = frame(&mut app, vec![]);
        let item = at(&labels, "Pad · VST3");
        frame(
            &mut app,
            vec![egui::Event::PointerMoved(item), click(item, true)],
        );
        frame(&mut app, vec![click(item, false)]);
        frame(&mut app, vec![]);
        let _ = labels;
        assert_eq!(
            app.new_tracks
                .as_ref()
                .unwrap()
                .plugin
                .as_ref()
                .map(|p| p.name.as_str()),
            Some("Pad")
        );
        // T41 round 6: the menu opens with its search field focused; typing filters, the arrows
        // move the highlight and Return picks and closes the menu.
        let key = |key| egui::Event::Key {
            key,
            physical_key: None,
            pressed: true,
            repeat: false,
            modifiers: egui::Modifiers::NONE,
        };
        let labels = frame(&mut app, vec![]);
        let menu = at(&labels, "Instrument: Pad");
        frame(
            &mut app,
            vec![egui::Event::PointerMoved(menu), click(menu, true)],
        );
        frame(&mut app, vec![click(menu, false)]);
        frame(&mut app, vec![]);
        frame(&mut app, vec![egui::Event::Text("s".into())]);
        frame(&mut app, vec![key(egui::Key::ArrowDown)]);
        frame(&mut app, vec![key(egui::Key::Enter)]);
        let labels = frame(&mut app, vec![]);
        let dialog = app.new_tracks.as_ref().unwrap();
        assert_eq!(
            dialog.plugin.as_ref().map(|p| p.name.as_str()),
            Some("Strings"),
            "\"s\" matches Strings and the VST3/CLAP formats; ↓ moves past the first match"
        );
        assert!(dialog.search.is_empty());
        assert!(
            !labels
                .iter()
                .any(|(label, _)| label == "Search instruments"),
            "the menu closed"
        );
    }

    /// T41 round 4: a debug build outlines in red every widget whose ID changed at the same
    /// rect between two frames. Toggling Full height and selecting another track (each track
    /// with its own inserts) must move no ID in the editor lanes or the drawer's strips.
    #[test]
    fn full_height_and_track_selection_keep_widget_ids() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        session_fixture(&mut app, "editor");
        for (n, track) in app.view.project.tracks.iter_mut().enumerate() {
            track.inserts = (0..2)
                .map(|k| clef_model::project::Insert {
                    id: 1_000 + 10 * n as u64 + k,
                    plugin: gallery_plugin(&format!("Effect {n}{k}"), "VST3"),
                    bypassed: false,
                    state: Default::default(),
                })
                .collect();
        }
        // The rects egui's `warn_if_rect_changes_id` outlined in this frame.
        let flagged = |app: &mut App| {
            fn red(shape: &egui::Shape, found: &mut Vec<egui::Rect>) {
                match shape {
                    egui::Shape::Vec(shapes) => shapes.iter().for_each(|s| red(s, found)),
                    egui::Shape::Rect(rect) if rect.stroke.color == egui::Color32::RED => {
                        found.push(rect.rect);
                    }
                    _ => {}
                }
            }
            let output = ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1280.0, 800.0),
                    )),
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            );
            let mut found = Vec::new();
            for clipped in &output.shapes {
                red(&clipped.shape, &mut found);
            }
            found
        };
        assert!(flagged(&mut app).is_empty());
        assert!(flagged(&mut app).is_empty());
        for _ in 0..2 {
            app.dispatch(crate::Command::TogglePanelFull, &ctx);
            assert_eq!(flagged(&mut app), [], "Full height toggled");
        }
        let ids: Vec<u64> = app.view.project.tracks.iter().map(|t| t.id).collect();
        for id in ids {
            app.view.selected = Some(id);
            assert_eq!(flagged(&mut app), [], "track {id} selected");
        }
    }

    /// Drives the whole app (every window and dialog) through the state changes a user makes
    /// and returns each one after which egui painted a debug warning: the 2-pixel red outline
    /// of `warn_if_rect_changes_id` (a rect whose every widget ID changed between two frames)
    /// or an ID-clash message. `all` sweeps every gallery case; otherwise one or two per stage.
    fn widget_id_warnings(all: bool) -> Vec<String> {
        use crate::Command::*;
        type Fixture = fn(&mut App, &str);
        let stages: &[(&str, Fixture, &[&str])] = &[
            ("t09", arrangement_fixture, ARRANGEMENT_CASES),
            ("t10", piano_roll_fixture, ROLL_CASES),
            ("t11", mixer_fixture, MIXER_CASES),
            ("t12", insert_fixture, INSERT_CASES),
            ("t15", routing_fixture, ROUTING_CASES),
            ("t40", editing_fixture, EDITING_CASES),
            ("t41", session_fixture, SESSION_CASES),
            ("t14", audio_fixture, AUDIO_CASES),
            ("t27", takes_fixture, TAKES_CASES),
        ];
        let commands = [
            ShowMixer,
            ShowEditor,
            ToggleLeftDrawer,
            TogglePanelFull,
            TogglePanelDetach,
            WiderTrackColumn,
            NarrowerTrackColumn,
            NewTracks,
            ProjectFormat,
            EditHistory,
            Settings,
            TrackDiagnostics,
            Commands,
            Palette,
            Instrument,
            Editor,
            CloseEditor,
            Rename,
            RenameProject,
            NextTrack,
            PreviousTrack,
            ShowTakeLanes,
            RenameTake,
            EditTake,
            SoloTake,
            EditingSettings,
            TempoMap,
            TransportSettings,
            ToggleLoop,
            TogglePunch,
            ToggleClick,
            ToggleCountIn,
            FitArrangementWidth,
            FitArrangementHeight,
            FitRollWidth,
            FitRollHeight,
            MixerNext,
            MixerPrevious,
            InsertAdd,
            ArmTrack,
            ImportAudio,
            SelectAllClips,
        ];
        let mut report = std::collections::BTreeMap::<String, Vec<String>>::new();
        for (prefix, fixture, cases) in stages {
            for case in *cases {
                const QUICK: &[&str] = &[
                    "t09-arrangement-selected",
                    "t10-dock",
                    "t11-stopped",
                    "t12-populated",
                    "t15-buses",
                    "t40-arrangement-five",
                    "t41-editor",
                    "t41-mixer",
                    "t14-audio-parts",
                    "t27-takes-lanes",
                ];
                if !all && !QUICK.contains(&format!("{prefix}-{case}").as_str()) {
                    continue;
                }
                let ctx = egui::Context::default();
                crate::theme::install_fonts(&ctx);
                let mut app = App::new(ctx.clone(), PathBuf::new());
                fixture(&mut app, case);
                let run = |app: &mut App, events: Vec<egui::Event>| {
                    fn red(shape: &egui::Shape, found: &mut Vec<String>) {
                        match shape {
                            egui::Shape::Vec(shapes) => shapes.iter().for_each(|s| red(s, found)),
                            egui::Shape::Rect(rect)
                                if rect.stroke.color == egui::Color32::RED
                                    && rect.fill == egui::Color32::TRANSPARENT =>
                            {
                                found.push(format!("rect-id {:?}", rect.rect));
                            }
                            egui::Shape::Text(text) if text.galley.text().contains(" ID ") => {
                                found.push(format!("clash {}", text.galley.text()));
                            }
                            _ => {}
                        }
                    }
                    let output = ctx.run_ui(
                        egui::RawInput {
                            screen_rect: Some(egui::Rect::from_min_size(
                                egui::Pos2::ZERO,
                                egui::vec2(1280.0, 800.0),
                            )),
                            events,
                            ..Default::default()
                        },
                        |ui| app.surface(ui),
                    );
                    let mut found = Vec::new();
                    for clipped in &output.shapes {
                        red(&clipped.shape, &mut found);
                    }
                    found
                };
                let mut note = |what: String, found: Vec<String>| {
                    if !found.is_empty() {
                        report.entry(what).or_default().extend(found);
                    }
                };
                for n in 0..3 {
                    let found = run(&mut app, vec![]);
                    if n > 0 {
                        note(format!("{prefix}-{case} steady"), found);
                    }
                }
                let escape = || {
                    vec![egui::Event::Key {
                        key: egui::Key::Escape,
                        physical_key: None,
                        pressed: true,
                        repeat: false,
                        modifiers: Default::default(),
                    }]
                };
                for command in commands {
                    for round in 0..2 {
                        if !app.enabled(command) {
                            continue;
                        }
                        app.dispatch(command, &ctx);
                        for _ in 0..2 {
                            let found = run(&mut app, vec![]);
                            note(format!("{prefix}-{case} {command:?} #{round}"), found);
                        }
                        let found = run(&mut app, escape());
                        note(format!("{prefix}-{case} {command:?} #{round} esc"), found);
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} {command:?} #{round} esc"), found);
                    }
                }
                // Model-side view changes the session would answer with.
                let tracks: Vec<u64> = app.view.project.tracks.iter().map(|t| t.id).collect();
                for (index, id) in tracks.iter().enumerate() {
                    for round in 0..2 {
                        let lanes = &mut app.view.project.tracks[index].take_lanes;
                        lanes.visible = !lanes.visible;
                        for _ in 0..2 {
                            let found = run(&mut app, vec![]);
                            note(format!("{prefix}-{case} lanes track {id} #{round}"), found);
                        }
                    }
                    app.view.selected = Some(*id);
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} select track {id}"), found);
                    }
                }
                for round in 0..2 {
                    app.view.recording = !app.view.recording;
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} recording #{round}"), found);
                    }
                }
                for index in 0..app.view.project.tracks.len() {
                    let kept = std::mem::take(&mut app.view.project.tracks[index].inserts);
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} inserts cleared"), found);
                    }
                    app.view.project.tracks[index].inserts = kept;
                    app.view.project.tracks[index]
                        .inserts
                        .push(clef_model::project::Insert {
                            id: 90_000 + index as u64,
                            plugin: gallery_plugin("Probe", "VST3"),
                            bypassed: false,
                            state: Default::default(),
                        });
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} insert added"), found);
                    }
                }
                if app.view.project.tracks.len() > 2 {
                    let id = app.view.project.tracks[1].id;
                    app.view.project.tracks.remove(1);
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} remove second track {id}"), found);
                    }
                }
                if !app.view.project.tracks.is_empty() {
                    app.view.project.tracks.remove(0);
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} remove first track"), found);
                    }
                }
                while app.view.project.tracks.len() > 1 {
                    app.view.project.tracks.pop();
                    for _ in 0..2 {
                        let found = run(&mut app, vec![]);
                        note(format!("{prefix}-{case} remove last track"), found);
                    }
                }
            }
        }
        // The startup surface and the history window, moving from each case to the next.
        for (prefix, cases) in [("t07", CASES), ("t08", HISTORY_CASES)] {
            let ctx = egui::Context::default();
            crate::theme::install_fonts(&ctx);
            let mut gallery = Gallery {
                app: App::new(ctx.clone(), PathBuf::new()),
                output: PathBuf::new(),
                width: 1280,
                scale: 1,
                prefix,
                cases,
                frames: 0,
                case: 0,
                specimens: crate::primitives::specimens::Specimens::for_screenshots(),
                result: Default::default(),
            };
            for (case, name) in cases.iter().enumerate() {
                gallery.case = case;
                gallery.install(&ctx);
                gallery.app.view.project_open = prefix == "t08";
                for n in 0..3 {
                    let output = ctx.run_ui(
                        egui::RawInput {
                            screen_rect: Some(egui::Rect::from_min_size(
                                egui::Pos2::ZERO,
                                egui::vec2(1280.0, 800.0),
                            )),
                            ..Default::default()
                        },
                        |ui| gallery.app.surface(ui),
                    );
                    let red = output.shapes.iter().filter(|c| matches!(&c.shape, egui::Shape::Rect(r) if r.stroke.color == egui::Color32::RED && r.fill == egui::Color32::TRANSPARENT)).count();
                    if red > 0 {
                        report
                            .entry(format!("{prefix}-{} frame {n}", name))
                            .or_default()
                            .push(format!("{red} rects"));
                    }
                }
            }
        }
        report
            .into_iter()
            .map(|(what, found)| format!("{what}: {}", found.join(", ")))
            .collect()
    }

    /// The rule in `docs/UI/contract.md` ("Stable widget IDs"): no state change may make egui
    /// outline a widget in red or report an ID clash.
    #[test]
    fn state_changes_keep_widget_ids() {
        assert_eq!(widget_id_warnings(false), Vec::<String>::new());
    }

    /// The same sweep over every gallery case (about a minute in a debug build).
    #[test]
    #[ignore = "slow: run after changing layout scopes, lists or panels"]
    fn state_changes_keep_widget_ids_in_every_gallery_case() {
        assert_eq!(widget_id_warnings(true), Vec::<String>::new());
    }

    /// T43: failures from one request share one modal notice, which OK dismisses; the track's
    /// inspector keeps the reason.
    #[test]
    fn t43_load_failures_share_one_notice() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        session_fixture(&mut app, "");
        let ids: Vec<u64> = app
            .view
            .project
            .tracks
            .iter()
            .map(|t| t.id)
            .take(3)
            .collect();
        app.view.load_failures = ids
            .iter()
            .enumerate()
            .map(|(index, &track)| clef_session::LoadFailure {
                sequence: index as u64 + 1,
                track,
                instrument: "Kontakt 7 · VST3".into(),
                reason: "unsupported layout".into(),
            })
            .collect();
        app.view.tracks.retain(|t| t.id != ids[0]);
        app.view.tracks.push(clef_session::TrackView {
            id: ids[0],
            status: "Empty".into(),
            load_error: "Could not load Kontakt 7 · VST3: unsupported layout".into(),
            ..Default::default()
        });
        app.view.selected = Some(ids[0]);
        app.take_load_failures();
        app.take_load_failures();
        assert_eq!(app.load_notice.len(), 3, "each failure is taken once");
        let frame = |app: &mut App, events: Vec<egui::Event>| {
            let out = ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1280.0, 800.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| {
                    app.main_surface(ui, &ctx);
                    app.load_failure_notice(&ctx);
                },
            );
            out.platform_output
                .accesskit_update
                .map(|update| {
                    update
                        .nodes
                        .iter()
                        .filter_map(|(_, node)| {
                            let text = node.label().or_else(|| node.value())?;
                            Some((text.to_owned(), node.bounds()?))
                        })
                        .collect::<Vec<_>>()
                })
                .unwrap_or_default()
        };
        frame(&mut app, vec![]);
        let labels = frame(&mut app, vec![]);
        let has = |text: &str| labels.iter().any(|(label, _)| label.contains(text));
        assert!(has("Some instruments could not load"));
        assert!(has("Could not load Kontakt 7 · VST3: unsupported layout"));
        let (_, ok) = labels
            .iter()
            .find(|(label, _)| label.starts_with("OK"))
            .expect("OK button");
        let pos = egui::pos2(
            ((ok.x0 + ok.x1) / 2.0) as f32,
            ((ok.y0 + ok.y1) / 2.0) as f32,
        );
        let click = |pressed| egui::Event::PointerButton {
            pos,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        frame(&mut app, vec![egui::Event::PointerMoved(pos), click(true)]);
        frame(&mut app, vec![click(false)]);
        assert!(app.load_notice.is_empty());
    }

    /// The centre of the lower panel's Close control.
    fn docked_close(labels: &[(String, egui::accesskit::Rect)]) -> egui::Pos2 {
        let (_, rect) = labels
            .iter()
            .filter(|(label, _)| label == "Close")
            .max_by(|a, b| a.1.x0.total_cmp(&b.1.x0))
            .expect("a Close control");
        egui::pos2(
            ((rect.x0 + rect.x1) / 2.0) as f32,
            ((rect.y0 + rect.y1) / 2.0) as f32,
        )
    }

    #[test]
    fn the_status_row_puts_errors_before_recording_and_messages() {
        let mut app = App::new(egui::Context::default(), PathBuf::new());
        session_fixture(&mut app, "session");
        app.view.message = "Saved".into();
        app.view.record_unavailable = Some("Arm an instrument track to record");
        assert_eq!(app.status_message(), ("Saved".into(), false));
        app.view.message.clear();
        app.status.clear();
        assert_eq!(
            app.status_message(),
            ("Arm an instrument track to record".into(), false)
        );
        app.view.recording = true;
        assert_eq!(
            app.status_message(),
            ("Preparing MIDI recording".into(), true)
        );
        app.view.history_message = "History unavailable".into();
        assert_eq!(app.status_message(), ("History unavailable".into(), true));
    }

    #[test]
    fn mixer_master_stays_docked_and_track_meters_line_up_at_both_widths() {
        for width in [760.0, 1024.0] {
            let ctx = egui::Context::default();
            ctx.enable_accesskit();
            let mut app = App::new(ctx.clone(), PathBuf::new());
            for case in [
                "long-bank",
                "header",
                "header-empty",
                "header-long",
                "header-dock",
            ] {
                mixer_fixture(&mut app, case);
                let height = if case == "header-dock" { 480.0 } else { 640.0 };
                let render = |app: &mut App, events| {
                    let input = egui::RawInput {
                        screen_rect: Some(egui::Rect::from_min_size(
                            egui::Pos2::ZERO,
                            egui::vec2(width, height),
                        )),
                        events,
                        ..Default::default()
                    };
                    ctx.run_ui(input, |ui| {
                        app.main_surface(ui, &ctx);
                    })
                };
                let _ = render(&mut app, vec![]);
                let tree = render(&mut app, vec![])
                    .platform_output
                    .accesskit_update
                    .unwrap();
                let bounds = |label| {
                    tree.nodes
                        .iter()
                        .find_map(|(_, node)| {
                            (node.label() == Some(label) || node.value() == Some(label))
                                .then(|| node.bounds())
                                .flatten()
                        })
                        .unwrap_or_else(|| panic!("missing {label} at {width} points in {case}"))
                };
                if case == "long-bank" {
                    let master = bounds("Master Fader");
                    let pan = bounds("Strings Pan");
                    let width_knob = bounds("Strings Width");
                    let master_name = bounds("Master");
                    assert!(master.x0 > f64::from(width) - 110.0 && master.x1 < f64::from(width));
                    // T12 insert sections make the strip taller than the 640-point stage;
                    // the mixer scrolls vertically, so compare the docked rows instead.

                    assert!(master_name.y1 > master.y1);
                    assert_eq!(pan.y0, width_knob.y0);
                    assert!(pan.x1 <= width_knob.x0);
                    assert_eq!(bounds("Strings Fader").y0, master.y0);
                } else if case == "header" {
                    let strings = bounds("Strings stereo level · Clipped");
                    let piano = bounds("Piano stereo level");
                    assert_eq!(strings.x1, piano.x1);
                    assert_eq!(
                        strings.x1 - strings.x0,
                        f64::from(crate::theme::HEADER_METER)
                    );
                    assert_eq!(strings.y1 - strings.y0, 44.0);
                    assert!(bounds("Arm Strings for MIDI recording").x1 < strings.x0);
                    let master = bounds("Master stereo level");
                    assert_eq!(master.x1, strings.x1);
                    assert!(master.y0 > piano.y1 && master.y1 < 640.0);
                } else {
                    let master = bounds("Master stereo level");
                    assert_eq!(master.y1 - master.y0, 44.0);
                    assert!(master.y0 > 0.0 && master.y1 < f64::from(height));
                    if case != "header-long" {
                        continue;
                    }
                    let before = bounds("Strings stereo level · Clipped");
                    let hover = egui::Event::PointerMoved(egui::pos2(
                        before.x0 as f32 - 20.0,
                        before.y0 as f32 + 10.0,
                    ));
                    let wheel = egui::Event::MouseWheel {
                        unit: egui::MouseWheelUnit::Point,
                        delta: egui::vec2(0.0, -100.0),
                        phase: egui::TouchPhase::Move,
                        modifiers: egui::Modifiers::NONE,
                    };
                    let _ = render(&mut app, vec![hover.clone()]);
                    let _ = render(&mut app, vec![hover, wheel]);
                    let tree = render(&mut app, vec![])
                        .platform_output
                        .accesskit_update
                        .unwrap();
                    let find = |label| {
                        tree.nodes.iter().find_map(|(_, node)| {
                            (node.label() == Some(label))
                                .then(|| node.bounds())
                                .flatten()
                        })
                    };
                    assert_eq!(find("Master stereo level"), Some(master));
                    assert!(
                        find("Strings stereo level · Clipped")
                            .is_none_or(|after| after.y0 < before.y0)
                    );
                }
            }
        }
    }

    #[test]
    fn startup_accessible_controls_fit_both_review_widths() {
        for width in [760.0, 1024.0] {
            let ctx = egui::Context::default();
            ctx.enable_accesskit();
            let mut app = App::new(ctx.clone(), PathBuf::new());
            for (case, labels) in [
                (
                    "startup-missing",
                    &[
                        "Not found",
                        "Locate…",
                        "Remove from Recent Projects",
                        "Open Other…",
                        "New Project",
                    ][..],
                ),
                (
                    "startup-incompatible",
                    &["Open", "Remove from Recent Projects", "Open Other…"][..],
                ),
                (
                    "recovery-ready",
                    &["Recover Unsaved Work?", "Later", "Discard…", "Recover"][..],
                ),
            ] {
                app.view = fixture(case);
                app.startup = Startup::default();
                app.startup.update(&app.view);
                let bounds = egui::Rect::from_min_size(egui::Pos2::ZERO, egui::vec2(width, 640.0));
                let render = || egui::RawInput {
                    screen_rect: Some(bounds),
                    ..Default::default()
                };
                let _ = ctx.run_ui(render(), |ui| app.startup_surface(ui, &ctx));
                let frame = ctx.run_ui(render(), |ui| app.startup_surface(ui, &ctx));
                let tree = frame.platform_output.accesskit_update.unwrap();
                for label in labels {
                    let node = tree
                        .nodes
                        .iter()
                        .map(|(_, n)| n)
                        .find(|node| {
                            node.label()
                                .or_else(|| node.value())
                                .is_some_and(|name| name == *label)
                        })
                        .unwrap_or_else(|| {
                            panic!("missing accessible control {label} at {width}: {case}")
                        });
                    let rect = node.bounds().unwrap();
                    assert!(
                        rect.x0 >= 0.0
                            && rect.y0 >= 0.0
                            && rect.x1 <= width as f64
                            && rect.y1 <= 640.0,
                        "{label} overflows {width}"
                    );
                    if *label == "Open" {
                        assert!(node.is_disabled(), "an incompatible project cannot open");
                    }
                }
            }
        }
    }

    #[test]
    fn t15_mixer_exposes_bus_sends_output_and_panel_controls_at_both_widths() {
        for width in [760.0, 1024.0] {
            let ctx = egui::Context::default();
            ctx.enable_accesskit();
            let mut app = App::new(ctx.clone(), PathBuf::new());
            routing_fixture(&mut app, "buses");
            app.mixer_ui.open = true;
            // The mixer at full height without the drawer: the whole workspace (T41 S2).
            app.panel.full = true;
            app.left_drawer_hidden = true;
            let render = |app: &mut App, events| {
                ctx.run_ui(
                    egui::RawInput {
                        screen_rect: Some(egui::Rect::from_min_size(
                            egui::Pos2::ZERO,
                            egui::vec2(width, 900.0),
                        )),
                        events,
                        ..Default::default()
                    },
                    |ui| app.main_surface(ui, &ctx),
                )
            };
            let _ = render(&mut app, vec![]);
            let tree = render(&mut app, vec![])
                .platform_output
                .accesskit_update
                .unwrap();
            let find = |label: &str| {
                tree.nodes
                    .iter()
                    .find_map(|(_, node)| {
                        (node.label() == Some(label) || node.value() == Some(label))
                            .then(|| node.bounds())
                            .flatten()
                    })
                    .unwrap_or_else(|| panic!("missing {label} at {width} points"))
            };
            let bus = find("Reverb");
            let send = find("Strings Send");
            let add_send = find("Strings, Add send…");
            let add_effect = find("Strings, Add audio effect…");
            // T41 round 3: "+ Bus" left the mixer (S4); its panel controls sit in view (S2).
            let add_bus = find("Detach into Own Window");
            assert!(bus.x0 >= 0.0 && bus.x1 <= f64::from(width));
            assert!(send.x0 >= bus.x1.min(send.x0) && send.x1 <= f64::from(width));
            assert!(add_send.x0 >= 0.0 && add_send.x1 <= f64::from(width));
            assert!(add_bus.x0 >= 0.0 && add_bus.x1 <= f64::from(width));
            assert!(
                (add_send.height() - add_effect.height()).abs() < 1.0,
                "Add send is {:.1} high, Add effect is {:.1} high at {width} points",
                add_send.height(),
                add_effect.height()
            );
            let find_prefix = |prefixes: &[&str]| {
                tree.nodes
                    .iter()
                    .find_map(|(_, node)| {
                        let label = node.label()?;
                        prefixes
                            .iter()
                            .any(|prefix| label.starts_with(prefix))
                            .then(|| node.bounds())
                            .flatten()
                    })
                    .unwrap_or_else(|| panic!("missing {prefixes:?} at {width} points"))
            };
            let slot = find_prefix(&["Strings, Plugin "]);
            let power = find_prefix(&["Strings, Bypass Plugin ", "Strings, Enable Plugin "]);
            let power_center = (power.x0 + power.x1) / 2.0;
            let frame_right = add_send.x1 + f64::from(crate::theme::MIX_PADDING[1]);
            let slot_end = (slot.x1 + frame_right) / 2.0;
            assert!(
                (power_center - slot_end).abs() < 1.0,
                "bypass is not centred between slot and strip edge at {width} points: slot={slot:?} power={power:?} add_send={add_send:?} power_center={power_center} slot_end={slot_end}"
            );
            assert!(
                (power.width() - 14.0).abs() < 1.0,
                "insert bypass keeps too much horizontal padding: {power:?}"
            );
            let send_bypass =
                find_prefix(&["Strings, Bypass Send to ", "Strings, Enable Send to "]);
            assert!(
                (send_bypass.width() - 14.0).abs() < 1.0
                    && (send_bypass.height() - 16.0).abs() < 1.0,
                "send bypass is not the compact glyph: {send_bypass:?}"
            );
        }
    }

    #[test]
    fn t15_buses_dock_right_and_strips_keep_one_width_and_height() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        routing_fixture(&mut app, "buses");
        app.mixer_ui.open = true;
        // The mixer at full height without the drawer: the whole workspace (T41 S2).
        app.panel.full = true;
        app.left_drawer_hidden = true;
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 900.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        let _ = render(&mut app, vec![]);
        let tree = render(&mut app, vec![])
            .platform_output
            .accesskit_update
            .unwrap();
        let bounds = |label: &str| {
            tree.nodes
                .iter()
                .filter_map(|(_, node)| {
                    (node.label() == Some(label) || node.value() == Some(label))
                        .then(|| node.bounds())
                        .flatten()
                })
                .collect::<Vec<_>>()
        };
        let strings = bounds("Strings Fader")[0];
        let piano = bounds("Piano Fader")[0];
        let drum_bus = bounds("Reverb Fader")[0];
        let master = bounds("Master Fader")[0];
        assert!((piano.x0 - strings.x0 - 93.0).abs() < 1.0);
        assert!(drum_bus.x0 > piano.x1);
        assert!(master.x0 > drum_bus.x0);
        assert!((drum_bus.y0 - strings.y0).abs() < 1.0);
        assert!((master.y0 - strings.y0).abs() < 1.0);
    }

    #[test]
    fn t15_mixer_strip_click_selects_the_channel_and_reveals_it() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        routing_fixture(&mut app, "buses");
        app.mixer_ui.open = true;
        // The mixer at full height without the drawer: the whole workspace (T41 S2).
        app.panel.full = true;
        app.left_drawer_hidden = true;
        app.view.selected = Some(2);
        app.mixer_ui.follow_instrument_selection(Some(2));
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 900.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        let _ = render(&mut app, vec![]);
        let tree = render(&mut app, vec![])
            .platform_output
            .accesskit_update
            .unwrap();
        let send = tree
            .nodes
            .iter()
            .find_map(|(_, node)| {
                (node.label() == Some("Strings Send") || node.value() == Some("Strings Send"))
                    .then(|| node.bounds())
                    .flatten()
            })
            .unwrap();
        let pos = egui::pos2(
            (send.x0 + send.x1) as f32 / 2.0,
            (send.y0 + send.y1) as f32 / 2.0,
        );
        for pressed in [true, false] {
            let _ = render(
                &mut app,
                vec![egui::Event::PointerButton {
                    pos,
                    button: egui::PointerButton::Primary,
                    pressed,
                    modifiers: egui::Modifiers::NONE,
                }],
            );
        }
        assert_eq!(app.track_focus, Some(1));
        assert_eq!(app.mixer_ui.reveal, None);
    }

    #[test]
    fn t15_send_bypass_glyph_click_reaches_the_session() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        routing_fixture(&mut app, "buses");
        app.mixer_ui.open = true;
        // The mixer at full height without the drawer: the whole workspace (T41 S2).
        app.panel.full = true;
        app.left_drawer_hidden = true;
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 900.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        let _ = render(&mut app, vec![]);
        let tree = render(&mut app, vec![])
            .platform_output
            .accesskit_update
            .unwrap();
        let glyph = tree
            .nodes
            .iter()
            .find_map(|(_, node)| {
                node.label()
                    .is_some_and(|label| label.contains("Bypass Send to"))
                    .then(|| node.bounds())
                    .flatten()
            })
            .expect("send bypass glyph");
        let pos = egui::pos2(
            (glyph.x0 + glyph.x1) as f32 / 2.0,
            (glyph.y0 + glyph.y1) as f32 / 2.0,
        );
        app.actions_in_flight = 0;
        app.busy_since = None;
        let _ = render(&mut app, vec![egui::Event::PointerMoved(pos)]);
        for pressed in [true, false] {
            let _ = render(
                &mut app,
                vec![egui::Event::PointerButton {
                    pos,
                    button: egui::PointerButton::Primary,
                    pressed,
                    modifiers: egui::Modifiers::NONE,
                }],
            );
        }
        assert_eq!(app.actions_in_flight, 1, "the bypass click sends one edit");
    }

    #[test]
    fn t15_add_send_menu_can_create_a_bus_or_pick_an_existing_one() {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        routing_fixture(&mut app, "buses");
        app.mixer_ui.open = true;
        // The mixer at full height without the drawer: the whole workspace (T41 S2).
        app.panel.full = true;
        app.left_drawer_hidden = true;
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 900.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        let _ = render(&mut app, vec![]);
        let tree = render(&mut app, vec![])
            .platform_output
            .accesskit_update
            .unwrap();
        let add_send = tree
            .nodes
            .iter()
            .find_map(|(_, node)| {
                (node.label() == Some("Strings, Add send…")
                    || node.value() == Some("Strings, Add send…"))
                .then(|| node.bounds())
                .flatten()
            })
            .unwrap();
        let pos = egui::pos2(
            (add_send.x0 + add_send.x1) as f32 / 2.0,
            (add_send.y0 + add_send.y1) as f32 / 2.0,
        );
        for pressed in [true, false] {
            let _ = render(
                &mut app,
                vec![egui::Event::PointerButton {
                    pos,
                    button: egui::PointerButton::Primary,
                    pressed,
                    modifiers: egui::Modifiers::NONE,
                }],
            );
        }
        let _ = render(&mut app, vec![]);
        let tree = render(&mut app, vec![])
            .platform_output
            .accesskit_update
            .unwrap();
        let mut labels = Vec::new();
        for (_, node) in &tree.nodes {
            labels.extend(node.label().map(str::to_owned));
            labels.extend(node.value().map(str::to_owned));
        }
        assert!(
            labels.iter().any(|label| label == "New Bus Send…"),
            "new-send action missing: {labels:?}"
        );
        assert!(
            labels.iter().any(|label| label == "Reverb"),
            "existing bus entries missing: {labels:?}"
        );
    }

    #[test]
    fn later_preserves_recovery_and_recovered_and_read_only_projects_offer_save_as() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        app.view = fixture("recovery-ready");
        app.startup.update(&app.view);
        assert!(app.enabled(crate::Command::RecoverProject));
        app.dispatch_startup(crate::Command::RecoveryLater, &ctx);
        assert!(app.enabled(crate::Command::ShowRecovery));
        assert_eq!(app.view.recoveries.len(), 2);
        let mut relaunched = Startup::default();
        relaunched.update(&app.view);
        assert!(relaunched.command_available(crate::Command::RecoverProject, &app.view));

        let original = app.view.recoveries[0].original.clone().unwrap();
        app.view.project_open = true;
        app.view.recovered_from = Some(original.clone());
        app.save(false);
        let picker = app.file.take().unwrap();
        assert!(matches!(picker.mode, crate::FileMode::Save));
        assert_eq!(picker.name, "Evening Sketch No. 4-recovered.clef");

        app.view.recovered_from = None;
        app.view.path = Some(original);
        app.view.read_only = true;
        app.save(false);
        let picker = app.file.take().unwrap();
        assert!(matches!(picker.mode, crate::FileMode::Save));
        assert_eq!(picker.name, "Evening Sketch No. 4-copy.clef");
    }

    #[test]
    fn selected_recent_row_carries_open_and_remove_and_the_chooser_keeps_open_other() {
        for (label, sent) in [("Open", 1), ("Remove from Recent Projects", 1)] {
            let ctx = egui::Context::default();
            ctx.enable_accesskit();
            let mut app = App::new(ctx.clone(), PathBuf::new());
            app.view = fixture("startup-recent");
            app.startup.update(&app.view);
            let bounds = egui::Rect::from_min_size(egui::Pos2::ZERO, egui::vec2(1024.0, 640.0));
            let frame = |app: &mut App, events: Vec<egui::Event>| {
                ctx.run_ui(
                    egui::RawInput {
                        screen_rect: Some(bounds),
                        events,
                        ..Default::default()
                    },
                    |ui| app.startup_surface(ui, &ctx),
                )
            };
            let _ = frame(&mut app, vec![]);
            let tree = frame(&mut app, vec![])
                .platform_output
                .accesskit_update
                .unwrap();
            let named = |name: &str| {
                tree.nodes
                    .iter()
                    .filter(|(_, node)| node.label() == Some(name))
                    .map(|(_, node)| node.bounds().unwrap())
                    .collect::<Vec<_>>()
            };
            assert_eq!(named("Open").len(), 1, "only the selected row offers Open");
            assert_eq!(named("Open Other…").len(), 1);
            assert!(named("Open…").is_empty(), "the old label is gone");
            let target = named(label)[0];
            let point = egui::pos2(
                ((target.x0 + target.x1) / 2.0) as f32,
                ((target.y0 + target.y1) / 2.0) as f32,
            );
            let press = |pressed| egui::Event::PointerButton {
                pos: point,
                button: egui::PointerButton::Primary,
                pressed,
                modifiers: egui::Modifiers::NONE,
            };
            let _ = frame(&mut app, vec![egui::Event::PointerMoved(point)]);
            let _ = frame(&mut app, vec![press(true)]);
            let _ = frame(&mut app, vec![press(false)]);
            assert_eq!(app.actions_in_flight, sent, "{label} runs its command");
            assert_eq!(
                app.startup.selected.as_ref(),
                Some(&app.view.recents[0].path),
                "{label} acts on the selected project"
            );
        }
    }

    #[test]
    fn chooser_keyboard_selects_and_opens_the_selected_recent_project() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::new());
        app.view = fixture("startup-missing");
        app.startup.update(&app.view);
        assert!(!app.enabled(crate::Command::OpenRecent));
        for key in [egui::Key::ArrowDown, egui::Key::Enter] {
            let _ = ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(760.0, 640.0),
                    )),
                    events: vec![egui::Event::Key {
                        key,
                        physical_key: None,
                        pressed: true,
                        repeat: false,
                        modifiers: egui::Modifiers::NONE,
                    }],
                    ..Default::default()
                },
                |ui| app.startup_surface(ui, &ctx),
            );
        }
        assert_eq!(
            app.startup.selected.as_ref(),
            Some(&app.view.recents[1].path)
        );
        assert_eq!(app.actions_in_flight, 1);
    }
}
