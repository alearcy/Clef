use super::*;
use egui::{Event, PointerButton, RawInput, pos2, vec2};

#[test]
fn a_reorder_drag_opens_a_gap_at_the_drop_slot_and_drops_before_that_track() {
    let blocks = [(1, 40.0), (2, 40.0), (3, 60.0)];
    let still = RowLayout::new(&blocks, 100.0, None, Some(150.0));
    assert_eq!(still.dragged, None);
    assert_eq!(still.target(3), (180.0, 60.0));
    // Track 1 grabbed 10 points below its top, pointer moved to 155: its centre (165)
    // passes track 2's middle (120) but not track 3's (170), so 2 moves up and 1 drops
    // before 3.
    let drag = Reorder {
        track: 1,
        press: 110.0,
        grab: 10.0,
        active: true,
    };
    let layout = RowLayout::new(&blocks, 100.0, Some(drag), Some(155.0));
    assert_eq!(layout.target(2), (100.0, 40.0));
    assert_eq!(layout.target(3), (180.0, 60.0));
    assert_eq!(layout.target(1), (145.0, 40.0));
    assert_eq!(layout.drop_after(1), Some((1, Some(3))));
    let last = RowLayout::new(&blocks, 100.0, Some(drag), Some(400.0));
    assert_eq!(last.drop_after(1), Some((1, None)));
    assert_eq!(
        reordered(&blocks, 1, Some(3)),
        vec![(2, 40.0), (1, 40.0), (3, 60.0)]
    );
    assert_eq!(
        reordered(&blocks, 1, None),
        vec![(2, 40.0), (3, 60.0), (1, 40.0)]
    );
}

#[test]
fn track_search_filters_by_name_ignoring_case() {
    let mut ui = ArrangementUi::default();
    assert!(ui.matches("Strings"), "an empty search shows every track");
    ui.track_search = " str ".into();
    assert!(ui.matches("Strings"));
    assert!(ui.matches("Low STRINGS"));
    assert!(!ui.matches("Horns"));
}

#[test]
fn a_fit_toggles_back_and_a_manual_zoom_ends_it() {
    let mut fit = FitToggle::<(u64, u32), u32>::default();
    assert!(!fit.active());
    assert_eq!(fit.press(), None, "the first press fits");
    fit.fitted((480, 96_000), 40_000);
    fit.track(40_000);
    assert!(fit.active(), "lit while the fitted zoom holds");
    assert_eq!(
        fit.press(),
        Some((480, 96_000)),
        "the second press restores"
    );
    assert!(!fit.active());
    fit.fitted((0, 96_000), 40_000);
    fit.track(50_000);
    assert!(!fit.active(), "a manual zoom ends the fit");
    assert_eq!(fit.press(), None, "and the next press fits again");
}

struct Harness {
    context: egui::Context,
    ui: ArrangementUi,
    model: Arrangement,
    tracks: Vec<Track>,
    cursor: egui::CursorIcon,
}

impl Harness {
    fn new() -> Self {
        let mut model = Arrangement::default();
        model
            .edit(
                &ClipEdit::Create {
                    track: 1,
                    start: 0,
                    end: 1_920,
                },
                [1, 2].into_iter(),
            )
            .unwrap();
        let tracks = (1..=2)
            .map(|id| Track {
                midi_input: Default::default(),
                colour: None,
                id,
                name: format!("Track {id}"),
                plugin: None,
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
            })
            .collect();
        Self {
            context: egui::Context::default(),
            ui: ArrangementUi::default(),
            model,
            tracks,
            cursor: egui::CursorIcon::Default,
        }
    }

    fn frame(&mut self, events: Vec<Event>, modifiers: Modifiers) -> Option<ClipEdit> {
        let timeline = Timeline::default();
        let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, self.ui.settings.snap);
        let lanes: Vec<_> = self
            .tracks
            .iter()
            .enumerate()
            .map(|(index, track)| {
                let rect =
                    Rect::from_min_size(pos2(30.0, 100.0 + 44.0 * index as f32), vec2(480.0, 44.0));
                Lane {
                    track: track.id,
                    rect,
                    visible: rect,
                    colour: crate::theme::PEACOCK,
                }
            })
            .collect();
        let mut result = None;
        let output = self.context.run_ui(
            RawInput {
                events,
                modifiers,
                ..Default::default()
            },
            |ui| {
                for (&lane, track) in lanes.iter().zip(&self.tracks) {
                    self.ui.lane(
                        ui,
                        lane,
                        LaneInput {
                            viewport: &viewport,
                            timeline: &timeline,
                            arrangement: &self.model,
                            track,
                            enabled: true,
                            playhead: 960,
                        },
                        |_| ("Clip command", String::new()),
                    );
                }
                result = self
                    .ui
                    .finish_frame(ui, &lanes, &viewport, &timeline, &self.model, true)
                    .unwrap();
            },
        );
        self.cursor = output.platform_output.cursor_icon;
        result
    }

    fn drag(&mut self, from: Pos2, to: Pos2, modifiers: Modifiers) -> ClipEdit {
        self.frame(vec![Event::PointerMoved(from)], modifiers);
        self.frame(
            vec![Event::PointerButton {
                pos: from,
                button: PointerButton::Primary,
                pressed: true,
                modifiers,
            }],
            modifiers,
        );
        assert!(
            self.frame(vec![Event::PointerMoved(to)], modifiers)
                .is_none()
        );
        self.frame(
            vec![Event::PointerButton {
                pos: to,
                button: PointerButton::Primary,
                pressed: false,
                modifiers,
            }],
            modifiers,
        )
        .unwrap()
    }
}

#[test]
fn double_clicking_a_selected_clip_opens_the_entire_selection() {
    let mut harness = Harness::new();
    harness
        .model
        .edit(
            &ClipEdit::Create {
                track: 2,
                start: 0,
                end: 960,
            },
            [1, 2].into_iter(),
        )
        .unwrap();
    let first = harness.model.clips(1)[0].id();
    let second = harness.model.clips(2)[0].id();
    harness.ui.selected = BTreeSet::from([first, second]);
    let point = pos2(70.0, 120.0);
    harness.frame(vec![Event::PointerMoved(point)], Modifiers::NONE);
    for _ in 0..2 {
        for pressed in [true, false] {
            harness.frame(
                vec![Event::PointerButton {
                    pos: point,
                    button: PointerButton::Primary,
                    pressed,
                    modifiers: Modifiers::NONE,
                }],
                Modifiers::NONE,
            );
        }
    }
    assert_eq!(harness.ui.open_roll, Some(first));
    assert_eq!(harness.ui.selected, BTreeSet::from([first, second]));
}

#[test]
fn pointer_uses_distinct_edge_targets_and_option_bypasses_snap() {
    let mut harness = Harness::new();
    harness.frame(Vec::new(), Modifiers::NONE);
    for modifiers in [Modifiers::ALT, Modifiers::NONE] {
        let from = pos2(215.0, 108.0);
        harness.frame(vec![Event::PointerMoved(from)], modifiers);
        assert_eq!(harness.cursor, egui::CursorIcon::ResizeHorizontal);
        let upper = harness.drag(from, pos2(278.0, 108.0), modifiers);
        assert!(matches!(
            upper,
            ClipEdit::Resize {
                end: 3_840,
                repeat: true,
                ..
            }
        ));
    }
    let lower = harness.drag(pos2(219.0, 135.0), pos2(278.0, 135.0), Modifiers::NONE);
    assert!(matches!(
        lower,
        ClipEdit::Resize {
            end: 2_880,
            repeat: false,
            ..
        }
    ));
    let free = harness.drag(pos2(219.0, 135.0), pos2(278.0, 135.0), Modifiers::ALT);
    assert!(matches!(
        free,
        ClipEdit::Resize {
            end: 2_480,
            repeat: false,
            ..
        }
    ));
}

#[test]
fn pointer_move_uses_a_shared_time_and_track_delta() {
    let mut harness = Harness::new();
    harness.frame(Vec::new(), Modifiers::NONE);
    let id = harness.model.clips(1)[0].id();
    harness.frame(
        vec![Event::PointerMoved(pos2(80.0, 120.0))],
        Modifiers::NONE,
    );
    assert_eq!(harness.cursor, egui::CursorIcon::Grab);
    let edit = harness.drag(pos2(80.0, 120.0), pos2(176.0, 163.0), Modifiers::NONE);
    assert!(
        matches!(edit, ClipEdit::Move { destinations, delta: 960 } if destinations == vec![(id, 2)])
    );
}

#[test]
fn a_narrow_or_clipped_midi_clip_keeps_its_body_target() {
    let harness = Harness::new();
    let timeline = Timeline::default();
    let clip = &harness.model.clips(1)[0];
    let lane = Rect::from_min_size(pos2(0.0, 0.0), vec2(200.0, 44.0));
    let narrow = Viewport::new(&timeline, 0, 6.0, lane.width());
    assert_eq!(narrow.edge_target(lane, lane, clip, pos2(11.0, 15.0)), None);
    let viewport = Viewport::new(&timeline, 0, 48.0, lane.width());
    let clipped = Rect::from_min_max(lane.min, pos2(95.0, lane.bottom()));
    assert_eq!(
        viewport.edge_target(lane, clipped, clip, pos2(94.0, 15.0)),
        None
    );
}
#[test]
fn take_lane_menu_opens_with_the_shared_popup() {
    use clef_model::midi::{Event, Message, Mode};
    use egui::{RawInput, pos2, vec2};
    let mut model = Arrangement::default();
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end: tick + 100,
            release: 12,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 60)], vec![note(500, 62)]],
            false,
        )
        .unwrap();
    let track = Track {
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
        take_lanes: TakeLanes {
            visible: true,
            lanes: Vec::new(),
        },
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    };
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    context.enable_accesskit();
    let mut editor = ArrangementUi::default();
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let header = Rect::from_min_size(pos2(0.0, 100.0), vec2(160.0, 40.0));
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 40.0));
    let point = pos2(header.right() - 15.0, header.center().y);
    let mut labels = Vec::new();
    for (events, capture) in [
        (vec![egui::Event::PointerMoved(point)], false),
        (
            vec![egui::Event::PointerButton {
                pos: point,
                button: egui::PointerButton::Primary,
                pressed: true,
                modifiers: Modifiers::NONE,
            }],
            false,
        ),
        (
            vec![egui::Event::PointerButton {
                pos: point,
                button: egui::PointerButton::Primary,
                pressed: false,
                modifiers: Modifiers::NONE,
            }],
            true,
        ),
        (Vec::new(), true),
    ] {
        let output = context.run_ui(
            RawInput {
                events,
                modifiers: Modifiers::NONE,
                ..Default::default()
            },
            |ui| {
                let _ = editor.take_lane(
                    ui,
                    TakeLaneInput {
                        viewport: &viewport,
                        timeline: &timeline,
                        arrangement: &model,
                        track: &track,
                        row: TakeLaneRow {
                            track: 1,
                            lane: 0,
                            header,
                            band,
                        },
                        enabled: true,
                        audio: None,
                    },
                );
            },
        );
        if capture && let Some(tree) = output.platform_output.accesskit_update {
            labels.extend(tree.nodes.iter().filter_map(|(_, node)| {
                node.label()
                    .or_else(|| node.value())
                    .map(|label| label.to_owned())
            }));
        }
    }
    assert!(
        labels.iter().any(|label| label == "Use Whole Take"),
        "take menu did not open: {labels:?}"
    );
}

#[test]
fn dragging_on_an_audio_take_lane_comps_the_range() {
    use egui::{RawInput, pos2, vec2};
    let model = Arrangement::default();
    let track = Track {
        midi_input: Default::default(),
        colour: None,
        id: 1,
        name: "Vox".into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: TakeLanes {
            visible: true,
            lanes: Vec::new(),
        },
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    };
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let mut editor = ArrangementUi::default();
    editor.settings.snap = Snap::Off;
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let header = Rect::from_min_size(pos2(0.0, 100.0), vec2(160.0, 48.0));
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 48.0));
    let (from, to) = (pos2(200.0, 120.0), pos2(300.0, 120.0));
    let press = |pos, pressed| egui::Event::PointerButton {
        pos,
        button: egui::PointerButton::Primary,
        pressed,
        modifiers: Modifiers::NONE,
    };
    let mut result = None;
    for events in [
        vec![egui::Event::PointerMoved(from)],
        vec![press(from, true)],
        vec![egui::Event::PointerMoved(pos2(250.0, 120.0))],
        vec![egui::Event::PointerMoved(to)],
        vec![press(to, false)],
    ] {
        let _ = context.run_ui(
            RawInput {
                events,
                ..Default::default()
            },
            |ui| {
                let action = editor.take_lane(
                    ui,
                    TakeLaneInput {
                        viewport: &viewport,
                        timeline: &timeline,
                        arrangement: &model,
                        track: &track,
                        row: TakeLaneRow {
                            track: 1,
                            lane: 1,
                            header,
                            band,
                        },
                        enabled: true,
                        audio: Some(AudioLane {
                            strips: Vec::new(),
                            parts: vec![(7, 0, 7_680)],
                            active: Vec::new(),
                            cuts: Vec::new(),
                            solo: false,
                            other_solo: false,
                            linked: 1,
                        }),
                    },
                );
                if action.is_some() {
                    result = action;
                }
            },
        );
    }
    assert!(
        matches!(
            result,
            Some(TakeAction::Comp {
                track: 1,
                lane: 1,
                edit: CompEdit::SelectRange { start, end },
            }) if start < end
        ),
        "a drag on an audio take lane comps"
    );
}

#[test]
fn take_lane_draws_note_marks_for_the_take() {
    use clef_model::midi::{Event, Message, Mode};
    use egui::{pos2, vec2};
    let mut model = Arrangement::default();
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end: tick + 100,
            release: 12,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 60), note(300, 72)], vec![note(500, 62)]],
            false,
        )
        .unwrap();
    let clip = &model.clips(1)[0];
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 40.0));
    let first = take_note_rects(clip, 0, band, &viewport);
    assert_eq!(first.len(), 2);
    assert!(!first[0].1, "the inactive take stays dimmed");
    assert!(
        (first[0].0.center().y - first[1].0.center().y).abs() > 15.0,
        "pitch spread should follow the take's notes"
    );
    let second = take_note_rects(clip, 1, band, &viewport);
    assert_eq!(second.len(), 1);
    assert!(second[0].1, "the comp take is drawn active");
    assert!(band.contains_rect(first[0].0));
    assert!(band.contains_rect(second[0].0));
}

#[test]
fn double_clicking_a_lane_clip_opens_that_take() {
    use clef_model::midi::{Event, Message, Mode};
    use egui::{RawInput, pos2, vec2};
    let mut model = Arrangement::default();
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end: tick + 100,
            release: 12,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 60)], vec![note(500, 62)]],
            false,
        )
        .unwrap();
    let id = model.clips(1)[0].id();
    let track = Track {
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
        take_lanes: TakeLanes {
            visible: true,
            lanes: Vec::new(),
        },
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    };
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let mut editor = ArrangementUi::default();
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let header = Rect::from_min_size(pos2(0.0, 100.0), vec2(160.0, 40.0));
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 40.0));
    let point = pos2(band.left() + viewport.x(600), 120.0);
    let mut action = None;
    let mut frame = |events: Vec<egui::Event>, action: &mut Option<TakeAction>| {
        let _ = context.run_ui(
            RawInput {
                events,
                modifiers: Modifiers::NONE,
                ..Default::default()
            },
            |ui| {
                *action = editor.take_lane(
                    ui,
                    TakeLaneInput {
                        viewport: &viewport,
                        timeline: &timeline,
                        arrangement: &model,
                        track: &track,
                        row: TakeLaneRow {
                            track: 1,
                            lane: 0,
                            header,
                            band,
                        },
                        enabled: true,
                        audio: None,
                    },
                );
            },
        );
    };
    frame(vec![egui::Event::PointerMoved(point)], &mut action);
    for _ in 0..2 {
        for pressed in [true, false] {
            frame(
                vec![egui::Event::PointerButton {
                    pos: point,
                    button: egui::PointerButton::Primary,
                    pressed,
                    modifiers: Modifiers::NONE,
                }],
                &mut action,
            );
        }
    }
    assert!(matches!(
        action,
        Some(TakeAction::EditTake {
            track: 1,
            lane: 0,
            clip: Some(clip),
        }) if clip == id
    ));
}

#[test]
fn take_lane_cut_drag_moves_the_cut() {
    use clef_model::midi::{Event, Message, Mode};
    use egui::{RawInput, pos2, vec2};
    let mut model = Arrangement::default();
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end: tick + 100,
            release: 12,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 60)], vec![note(500, 62)]],
            false,
        )
        .unwrap();
    model
        .comp(
            1,
            0,
            CompEdit::SelectRange { start: 0, end: 300 },
            [1].into_iter(),
        )
        .unwrap();
    let track = Track {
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
        take_lanes: TakeLanes {
            visible: true,
            lanes: Vec::new(),
        },
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    };
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let mut editor = ArrangementUi::default();
    editor.settings.snap = Snap::Off;
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let header = Rect::from_min_size(pos2(0.0, 100.0), vec2(160.0, 40.0));
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 40.0));
    let from = pos2(band.left() + viewport.x(300), 120.0);
    let to = pos2(band.left() + viewport.x(600), 120.0);
    let mut action = None;
    let mut frame =
        |events: Vec<egui::Event>, modifiers: Modifiers, action: &mut Option<TakeAction>| {
            let _ = context.run_ui(
                RawInput {
                    events,
                    modifiers,
                    ..Default::default()
                },
                |ui| {
                    *action = editor.take_lane(
                        ui,
                        TakeLaneInput {
                            viewport: &viewport,
                            timeline: &timeline,
                            arrangement: &model,
                            track: &track,
                            row: TakeLaneRow {
                                track: 1,
                                lane: 0,
                                header,
                                band,
                            },
                            enabled: true,
                            audio: None,
                        },
                    );
                },
            );
        };
    frame(
        vec![egui::Event::PointerMoved(from)],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerButton {
            pos: from,
            button: egui::PointerButton::Primary,
            pressed: true,
            modifiers: Modifiers::NONE,
        }],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerMoved(to)],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerButton {
            pos: to,
            button: egui::PointerButton::Primary,
            pressed: false,
            modifiers: Modifiers::NONE,
        }],
        Modifiers::NONE,
        &mut action,
    );
    assert!(matches!(
        action,
        Some(TakeAction::Comp {
            track: 1,
            lane: 0,
            edit: CompEdit::MoveCut {
                from: 300,
                to: 600,
                ..
            }
        })
    ));
}

#[test]
fn take_lane_drag_makes_one_comp_range_action() {
    use clef_model::midi::{Event, Message, Mode};
    use egui::{RawInput, pos2, vec2};
    let mut model = Arrangement::default();
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end: tick + 100,
            release: 12,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 60)], vec![note(500, 62)]],
            false,
        )
        .unwrap();
    let track = Track {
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
        take_lanes: TakeLanes {
            visible: true,
            lanes: Vec::new(),
        },
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    };
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let mut editor = ArrangementUi::default();
    editor.settings.snap = Snap::Off;
    let timeline = Timeline::default();
    let viewport = Viewport::with_snap(&timeline, 0, 96.0, 480.0, Snap::Off);
    let header = Rect::from_min_size(pos2(0.0, 100.0), vec2(160.0, 40.0));
    let band = Rect::from_min_size(pos2(170.0, 100.0), vec2(480.0, 40.0));
    let from = pos2(band.left() + viewport.x(100), 120.0);
    let to = pos2(band.left() + viewport.x(480), 120.0);
    let mut action = None;
    let mut frame =
        |events: Vec<egui::Event>, modifiers: Modifiers, action: &mut Option<TakeAction>| {
            let _ = context.run_ui(
                RawInput {
                    events,
                    modifiers,
                    ..Default::default()
                },
                |ui| {
                    *action = editor.take_lane(
                        ui,
                        TakeLaneInput {
                            viewport: &viewport,
                            timeline: &timeline,
                            arrangement: &model,
                            track: &track,
                            row: TakeLaneRow {
                                track: 1,
                                lane: 0,
                                header,
                                band,
                            },
                            enabled: true,
                            audio: None,
                        },
                    );
                },
            );
        };
    frame(
        vec![egui::Event::PointerMoved(from)],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerButton {
            pos: from,
            button: egui::PointerButton::Primary,
            pressed: true,
            modifiers: Modifiers::NONE,
        }],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerMoved(to)],
        Modifiers::NONE,
        &mut action,
    );
    frame(
        vec![egui::Event::PointerButton {
            pos: to,
            button: egui::PointerButton::Primary,
            pressed: false,
            modifiers: Modifiers::NONE,
        }],
        Modifiers::NONE,
        &mut action,
    );
    assert!(matches!(
        action,
        Some(TakeAction::Comp {
            track: 1,
            lane: 0,
            edit: CompEdit::SelectRange {
                start: 100,
                end: 480
            }
        })
    ));
}
