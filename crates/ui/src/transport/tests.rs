use super::*;
use std::{path::PathBuf, time::Instant};

#[test]
fn the_rate_readout_shows_kilohertz_and_hides_while_audio_is_off() {
    assert_eq!(rate_label(0), None);
    assert_eq!(rate_label(48_000).as_deref(), Some("48 kHz"));
    assert_eq!(rate_label(44_100).as_deref(), Some("44.1 kHz"));
    assert_eq!(rate_label(96_000).as_deref(), Some("96 kHz"));
}

#[test]
fn take_lanes_and_chip_render_at_both_widths() {
    use clef_model::{
        midi::{Event, Message},
        project::Track,
    };
    for width in [760.0, 1024.0] {
        let context = egui::Context::default();
        context.enable_accesskit();
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.selected = Some(1);
        app.view.project.tracks.push(Track {
            midi_input: Default::default(),
            colour: None,
            id: 1,
            name: "Strings".into(),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: clef_model::project::TakeLanes {
                visible: true,
                lanes: vec![Default::default(), Default::default()],
            },
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        });
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .record(
                1,
                Mode::NewTake,
                [0, 1920],
                vec![
                    vec![Event {
                        tick: 30,
                        order: 0,
                        message: Message::Note {
                            channel: 0,
                            key: 60,
                            velocity: 90,
                            end: 200,
                            release: 10,
                            release_order: 1,
                        },
                    }],
                    vec![Event {
                        tick: 900,
                        order: 0,
                        message: Message::Note {
                            channel: 0,
                            key: 62,
                            velocity: 90,
                            end: 1100,
                            release: 10,
                            release_order: 2,
                        },
                    }],
                ],
                false,
            )
            .unwrap();
        let output = context.run_ui(
            egui::RawInput {
                screen_rect: Some(egui::Rect::from_min_size(
                    egui::Pos2::ZERO,
                    egui::vec2(width, 720.0),
                )),
                ..Default::default()
            },
            |ui| {
                egui::Frame::new().inner_margin(12.0).show(ui, |ui| {
                    app.main_surface(ui, &context);
                });
            },
        );
        let tree = output.platform_output.accesskit_update.unwrap();
        let labels: Vec<String> = tree
            .nodes
            .iter()
            .filter_map(|(_, node)| {
                node.label()
                    .or_else(|| node.value())
                    .map(|label| label.to_owned())
            })
            .collect();
        assert!(
            labels
                .iter()
                .any(|label| label.contains("Take lanes, 2 takes")),
            "missing take chip at {width}: {labels:?}"
        );
        assert!(
            labels.iter().any(|label| label.starts_with("Take 1,")),
            "missing first take lane at {width}: {labels:?}"
        );
        assert!(
            labels.iter().any(|label| label.starts_with("Take 2,")),
            "missing second take lane at {width}: {labels:?}"
        );
    }
}

#[test]
fn record_controls_and_clips_fit_both_workspace_widths() {
    use clef_model::{
        Plugin,
        midi::{Event, Message},
        project::Track,
    };
    for width in [760.0, 1024.0] {
        let context = egui::Context::default();
        context.enable_accesskit();
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.active = true;
        // The longest mode label is the widest chip.
        app.view.project.record_mode = Mode::NewTake;
        app.view.selected = Some(1);
        app.view.armed = [1].into();
        app.view.project.tracks.push(Track {
            midi_input: Default::default(),
            colour: None,
            id: 1,
            name: "Lead".into(),
            plugin: Some(Plugin {
                id: "test".into(),
                name: "Test instrument".into(),
                format: "VST3".into(),
                path: "/fixture.vst3".into(),
            }),
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: Default::default(),
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        });
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .record(
                1,
                Mode::NewTake,
                [0, 1920],
                vec![
                    vec![Event {
                        tick: 30,
                        order: 0,
                        message: Message::Control([0xb0, 1, 21]),
                    }],
                    vec![Event {
                        tick: 70,
                        order: 0,
                        message: Message::Control([0xb0, 1, 29]),
                    }],
                ],
                false,
            )
            .unwrap();
        for phase in [
            TransportPhase::Stopped,
            TransportPhase::CountingIn,
            TransportPhase::Playing,
        ] {
            app.view.transport.phase = phase;
            app.view.recording = phase != TransportPhase::Stopped;
            app.view.recording_region = (phase == TransportPhase::Playing).then_some([0, 960]);
            let output = context.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(width, 640.0),
                    )),
                    ..Default::default()
                },
                |ui| {
                    egui::Frame::new().inner_margin(12.0).show(ui, |ui| {
                        app.main_surface(ui, &context);
                    });
                },
            );
            let record_color = if phase == TransportPhase::Stopped {
                crate::theme::TEXT
            } else {
                crate::theme::DANGER
            };
            assert!(output.shapes.iter().any(|shape| matches!(
                &shape.shape,
                egui::Shape::Circle(circle)
                    if circle.radius == crate::theme::TOOL_GLYPH * 0.4
                        && circle.fill == record_color
            )));
            let tree = output.platform_output.accesskit_update.unwrap();
            let find = |label: &str| {
                tree.nodes
                    .iter()
                    .find_map(|(_, node)| {
                        node.label()
                            .or_else(|| node.value())
                            .filter(|name| name.starts_with(label))
                            .map(|_| node)
                    })
                    .unwrap_or_else(|| {
                        panic!("missing accessible label {label} at {width}: {phase:?}")
                    })
            };
            let stop = find("Stop");
            let record = find("Record MIDI");
            assert_eq!(stop.is_disabled(), phase == TransportPhase::Stopped);
            assert_eq!(record.is_disabled(), phase != TransportPhase::Stopped);
            let mode = find(if width < 860.0 {
                "MIDI REC"
            } else {
                "MIDI REC: New take"
            });
            let labels = [
                stop,
                record,
                mode,
                find("Transport Settings"),
                find("Lead, MIDI clip"),
            ];
            for node in labels {
                let bounds = node.bounds().unwrap();
                assert!(
                    bounds.x0 >= 0.0 && bounds.x1 <= f64::from(width),
                    "out of frame at {width}: {:?} {:?}",
                    node.label(),
                    bounds
                );
            }
            let arm = find(if phase == TransportPhase::Playing {
                "Recording MIDI on Lead"
            } else {
                "Disarm Lead"
            });
            assert_eq!(arm.is_disabled(), app.view.recording);
            let focus = egui::accesskit::Action::Focus;
            let click = egui::accesskit::Action::Click;
            for control in if phase == TransportPhase::Stopped {
                vec![record, mode, arm]
            } else {
                vec![stop]
            } {
                assert!(
                    control.supports_action(focus),
                    "{:?} at {width}",
                    control.label()
                );
                assert!(control.supports_action(click));
            }
            assert!(find("Lead, MIDI clip").supports_action(focus));
            let (stop, record, mode) = (
                stop.bounds().unwrap(),
                record.bounds().unwrap(),
                mode.bounds().unwrap(),
            );
            assert!(stop.x1 <= record.x0 && record.x1 <= mode.x0);
            assert_eq!(stop.y0, record.y0);
            assert_eq!(record.y0 + record.y1, mode.y0 + mode.y1);
        }
    }
}

#[test]
fn unrelated_buttons_keep_their_paint_while_commands_are_waiting() {
    let context = egui::Context::default();
    let mut app = App::new(context.clone(), PathBuf::new());
    app.view.project_open = true;
    app.view.active = true;
    let frame = |app: &App| {
        context
            .run_ui(egui::RawInput::default(), |ui| {
                app.button(ui, Command::AddTrack);
                app.transport_tool(ui, Command::ToggleClick, Icon::Metronome, false);
                app.transport_tool(ui, Command::Stop, Icon::Stop, false);
            })
            .shapes
    };
    let idle = frame(&app);
    app.busy_since = Some(Instant::now());
    app.busy_visible = true;
    assert!(!app.enabled(Command::AddTrack));
    assert_eq!(frame(&app), idle);

    app.busy_since = None;
    app.busy_visible = false;
    app.view.transport.pending = true;
    assert!(!app.enabled(Command::ToggleClick));
    assert!(!app.enabled(Command::Stop));
    assert_eq!(frame(&app), idle);

    app.view.transport.play_pending = true;
    assert!(app.enabled(Command::Stop));
    assert!(matches!(app.play_stop_command(), Command::Stop));
}

#[test]
fn the_track_column_keeps_its_range_and_leaves_room_for_the_lanes() {
    assert_eq!(header_width(1024.0, None), 220.0);
    assert_eq!(header_width(500.0, None), 176.0);
    assert_eq!(header_width(1400.0, Some(320.0)), 320.0);
    assert_eq!(header_width(1400.0, Some(900.0)), 400.0);
    assert_eq!(header_width(1400.0, Some(20.0)), 160.0);
    // A narrow window keeps 240 points of lanes, never below the minimum column.
    assert_eq!(header_width(600.0, Some(400.0)), 360.0);
    assert_eq!(header_width(300.0, Some(400.0)), 160.0);
}

#[test]
fn the_format_readout_reads_kilohertz_and_bits_as_digits() {
    use clef_model::project::BitDepth;
    assert_eq!(rate_digits(48_000), "48.0");
    assert_eq!(rate_digits(44_100), "44.1");
    assert_eq!(rate_digits(0), "--.-");
    assert_eq!(bit_digits(BitDepth::Int24), ("24", "bit"));
    assert_eq!(bit_digits(BitDepth::Float32), ("32", "float"));
}

#[test]
fn fit_width_shows_a_four_minute_song_whole() {
    // Four minutes at 120 BPM are 480 quarters; fitted, they span the lane and no more.
    let end = 480 * clef_model::timeline::QUARTER;
    for lane in [700.0, 1400.0, 2400.0] {
        let zoom = fitted_zoom_milli(lane, end) as f32 / 1_000.0;
        assert!(
            (480.0 * zoom - lane).abs() <= 1.0,
            "zoom {zoom} at lane {lane}"
        );
    }
    // An empty arrangement and a very long one stay inside the zoom range.
    assert_eq!(fitted_zoom_milli(1400.0, 0), 240_000);
    assert_eq!(fitted_zoom_milli(1400.0, u64::MAX / 2), 1_000);
}
