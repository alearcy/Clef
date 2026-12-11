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
const EDIT_TOOL_CASES: &[&str] = &["arrangement", "edit", "empty", "automation"];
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
/// T53: the enabled MIDI inputs, a track's route, and two MIDI tracks recording at once.
const MIDI_CASES: &[&str] = &["midi-settings", "midi-inspector", "midi-recording"];
const DRAG_HANDLE_CASES: &[&str] = &[
    "roll-selected",
    "roll-edge",
    "roll-low-zoom",
    "midi-repeat",
    "audio-trim",
    "loop-edge",
    "punch-move",
    "roll-resize",
];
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
        if self.prefix == "t59" {
            use crate::edit_tools::EditTool;
            session_fixture(
                &mut self.app,
                if case == "edit" {
                    "editor"
                } else if case == "empty" {
                    "no-clip"
                } else {
                    "session"
                },
            );
            self.app.edit_tool = match case {
                "edit" => EditTool::Glue,
                "empty" | "automation" => EditTool::Curve,
                _ => EditTool::Pointer,
            };
            if case == "empty" {
                self.app.view.selected = None;
            }
            if case == "automation" {
                use clef_model::mixer::automation::{Parameter, Point};
                let track = &mut self.app.view.project.tracks[0];
                for (parameter, points) in [
                    (Parameter::Volume, [(240, -100), (840, -30), (1_440, -150)]),
                    (Parameter::Pan, [(480, -50), (960, 50), (1_440, 0)]),
                ] {
                    track
                        .automation
                        .lane_mut(parameter)
                        .replace(
                            parameter,
                            points
                                .into_iter()
                                .map(|(tick, value)| Point { tick, value })
                                .collect(),
                        )
                        .unwrap();
                }
            }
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
        if self.prefix == "t53" {
            egui::Popup::close_all(ctx);
            midi_fixture(&mut self.app, case);
            self.frames = 0;
            return;
        }
        if self.prefix == "t55" {
            if case.starts_with("roll-") {
                editing_fixture(&mut self.app, "roll-rows-24");
                if case == "roll-low-zoom" {
                    self.app.view.project.piano_roll_view.zoom_milli = 12_000;
                }
            } else {
                takes_fixture(&mut self.app, "takes-fades");
                let timeline = &mut self.app.view.project.timeline;
                timeline.loop_range = [480, 2_400];
                timeline.looping = true;
                timeline.punch_range = [960, 2_880];
                timeline.punch = true;
            }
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
            view.armed = [1].into();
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

    fn raw_input_hook(&mut self, _: &egui::Context, input: &mut egui::RawInput) {
        if self.prefix != "t55" || self.case == self.cases.len() {
            return;
        }
        let left = if self.width == 1024 { 452.0 } else { 408.0 };
        let note_y = input
            .screen_rect
            .map_or(229.0, |rect| 229.0 + (rect.height() - 768.0) / 2.0);
        let (point, clicks, drag) = match self.cases[self.case] {
            "roll-selected" => (egui::pos2(238.0, note_y), true, false),
            "roll-edge" => (egui::pos2(256.0, note_y), false, false),
            "roll-resize" => (egui::pos2(256.0, note_y), false, true),
            "roll-low-zoom" => (egui::pos2(89.0, note_y), false, false),
            "midi-repeat" => (egui::pos2(left + 139.0, 522.0), false, false),
            "audio-trim" => (egui::pos2(left + 55.0, 454.0), false, false),
            "loop-edge" => (egui::pos2(left + 120.0, 205.0), false, false),
            "punch-move" => (egui::pos2(left + 96.0, 215.0), false, false),
            _ => return,
        };
        // These positions exercise the production hit testing against the fixed gallery fixtures.
        let point = if drag && self.frames >= 3 {
            point + egui::vec2(36.0, 0.0)
        } else {
            point
        };
        input.events.push(egui::Event::PointerMoved(point));
        if (clicks || drag) && self.frames == 2 || clicks && self.frames == 3 {
            input.events.push(egui::Event::PointerButton {
                pos: point,
                button: egui::PointerButton::Primary,
                pressed: self.frames == 2,
                modifiers: egui::Modifiers::NONE,
            });
        }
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
        } else if matches!(self.prefix, "t40" | "t55") && self.cases[self.case].starts_with("roll-")
        {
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
            "t08"
                | "t09"
                | "t10"
                | "t11"
                | "t12"
                | "t14"
                | "t15"
                | "t27"
                | "t34"
                | "t40"
                | "t41"
                | "t53"
                | "t55"
                | "t59"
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
            if matches!(self.prefix, "t27" | "t53") {
                self.app.settings(&ctx);
            }
            if self.prefix == "t53" {
                self.app.midi_input_window(&ctx);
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

pub fn render_edit_toolbar(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t59", EDIT_TOOL_CASES)
}

pub fn render_midi(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t53", MIDI_CASES)
}

pub fn render_drag_handles(output: PathBuf, width: u32, scale: u32) -> Result<()> {
    render(output, width, scale, "t55", DRAG_HANDLE_CASES)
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
    } else if matches!(
        prefix,
        "t11" | "t12" | "t41" | "t14" | "t27" | "t53" | "t55" | "t59"
    ) {
        768.0
    } else {
        640.0
    };
    let result = std::sync::Arc::new(std::sync::Mutex::new(None));
    let completion = result.clone();
    let mut viewport = egui::ViewportBuilder::default()
        .with_inner_size([(width * scale) as f32, height * scale as f32]);
    if prefix == "t55" {
        viewport = viewport.with_clamp_size_to_monitor_size(false);
    }
    eframe::run_native(
        "Clef Gallery",
        eframe::NativeOptions {
            viewport,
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
mod tests;
