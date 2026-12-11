use super::*;
use egui::{Event as InputEvent, PointerButton, RawInput};

#[test]
fn pointer_selection_targets_the_owning_clip_for_keyboard_edit_and_audition() {
    let mut view = Snapshot::default();
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    let source = Event {
        tick: 120,
        order: 1,
        message: Message::Note {
            channel: 2,
            key: 60,
            velocity: 83,
            end: 480,
            release: 0,
            release_order: 2,
        },
    };
    model
        .record(
            1,
            clef_model::midi::Mode::Merge,
            [0, 960],
            vec![vec![source]],
            false,
        )
        .unwrap();
    let clip = view.project.midi.clips(1).first().unwrap();
    let clip_id = clip.id();
    let mut roll = PianoRoll::default();
    roll.open(clip_id, clip);
    roll.row = 9.0;
    roll.v_scroll = 576.0;
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let timeline = &view.project.timeline;
    let time = timeline::Viewport::with_snap(timeline, 0, 96.0, 480.0, Snap::Sixteenth);
    let lane = LaneContext {
        time: &time,
        timeline,
        clip,
        width: 480.0,
        playhead: 160,
        enabled: true,
        colour: theme::PEACOCK,
    };
    let mut point = Pos2::ZERO;
    let mut run = |roll: &mut PianoRoll, events, modifiers| {
        let mut action = None;
        let output = context.run_ui(
            RawInput {
                events,
                modifiers,
                ..Default::default()
            },
            |ui| {
                let origin = ui.next_widget_position();
                point = egui::pos2(
                    origin.x + theme::ROLL_KEYBED + time.x(240),
                    origin.y + theme::ROLL_LANE_HEIGHT * (1.0 - 12.5 / 16.0),
                );
                action = roll
                    .pitch_editor(ui, &lane, &view, theme::ROLL_LANE_HEIGHT, &[])
                    .0;
            },
        );
        (action, point, output.platform_output.cursor_icon)
    };
    let (_, point, _) = run(&mut roll, Vec::new(), Modifiers::NONE);
    let (_, _, cursor) = run(
        &mut roll,
        vec![InputEvent::PointerMoved(point)],
        Modifiers::NONE,
    );
    assert_eq!(cursor, egui::CursorIcon::Grab);
    for pressed in [true, false] {
        let (action, _, _) = run(
            &mut roll,
            vec![InputEvent::PointerButton {
                pos: point,
                button: PointerButton::Primary,
                pressed,
                modifiers: Modifiers::NONE,
            }],
            Modifiers::NONE,
        );
        if !pressed {
            assert!(
                matches!(action, Some(Action::Audition { clip, channel: 2, key: 60, velocity: 83 }) if clip == clip_id)
            );
        }
    }
    let (action, _, _) = run(
        &mut roll,
        vec![InputEvent::Key {
            key: Key::ArrowRight,
            physical_key: None,
            pressed: true,
            repeat: false,
            modifiers: Modifiers::NONE,
        }],
        Modifiers::NONE,
    );
    let Some(Action::EditClips {
        edit: ClipEdit::EditEvents { clip, changes, .. },
        ..
    }) = action
    else {
        panic!("keyboard move did not dispatch");
    };
    assert_eq!(clip, clip_id);
    assert!(matches!(
        changes.as_slice(),
        [EventChange::Replace(
            _,
            Event {
                tick: 360,
                message: Message::Note { end: 720, .. },
                ..
            }
        )]
    ));
    roll.pending = None;
    let (action, _, _) = run(
        &mut roll,
        vec![InputEvent::Key {
            key: Key::ArrowRight,
            physical_key: None,
            pressed: true,
            repeat: false,
            modifiers: Modifiers::ALT,
        }],
        Modifiers::ALT,
    );
    let Some(Action::EditClips {
        edit: ClipEdit::EditEvents { changes, .. },
        ..
    }) = action
    else {
        panic!("Option bypass move did not dispatch");
    };
    assert!(matches!(
        changes.as_slice(),
        [EventChange::Replace(_, Event { tick: 121, .. })]
    ));
    roll.pending = None;
    // Four points from the end is inside the widened target and outside the previous one.
    let edge = point + egui::vec2(time.x(480) - time.x(240) - 4.0, 0.0);
    let end = edge + egui::vec2(12.0, 0.0);
    let press = |pos, pressed| InputEvent::PointerButton {
        pos,
        button: PointerButton::Primary,
        pressed,
        modifiers: Modifiers::ALT,
    };
    let (_, _, cursor) = run(
        &mut roll,
        vec![InputEvent::PointerMoved(edge)],
        Modifiers::ALT,
    );
    assert_eq!(cursor, egui::CursorIcon::ResizeHorizontal);
    run(&mut roll, vec![press(edge, true)], Modifiers::ALT);
    let (action, _, cursor) = run(
        &mut roll,
        vec![InputEvent::PointerMoved(end)],
        Modifiers::ALT,
    );
    assert!(action.is_none());
    assert_eq!(cursor, egui::CursorIcon::ResizeHorizontal);
    let (action, _, _) = run(&mut roll, vec![press(end, false)], Modifiers::ALT);
    assert!(matches!(action, Some(Action::EditClips {
        edit: ClipEdit::EditEvents { changes, .. }, ..
    }) if matches!(changes.as_slice(), [EventChange::Replace(_, Event {
        tick: 120, message: Message::Note { end: 600, .. }, ..
    })])));
}

#[test]
fn a_short_note_moves_and_a_clipped_note_never_resizes_at_the_viewport_edge() {
    let rect = |left, right| Rect::from_min_max(egui::pos2(left, 0.0), egui::pos2(right, 10.0));
    let visible = rect(0.0, 100.0);
    assert!(matches!(
        NoteDrag::at(rect(20.0, 28.0), visible, egui::pos2(21.0, 5.0)),
        NoteDrag::Move
    ));
    assert!(matches!(
        NoteDrag::at(rect(-2.0, 20.0), visible, egui::pos2(0.5, 5.0)),
        NoteDrag::Move
    ));
    assert!(matches!(
        NoteDrag::at(rect(20.0, 32.0), visible, egui::pos2(24.5, 5.0)),
        NoteDrag::Move
    ));
    assert!(matches!(
        NoteDrag::at(rect(20.0, 32.0), visible, egui::pos2(23.5, 5.0)),
        NoteDrag::Resize(HorizontalEdge::Left)
    ));
}

#[test]
fn the_keybed_auditions_the_focused_pitch_from_the_keyboard() {
    let mut view = Snapshot::default();
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    model
        .record(
            1,
            clef_model::midi::Mode::Merge,
            [0, 960],
            vec![vec![Event {
                tick: 120,
                order: 1,
                message: Message::Note {
                    channel: 2,
                    key: 60,
                    velocity: 83,
                    end: 480,
                    release: 0,
                    release_order: 2,
                },
            }]],
            false,
        )
        .unwrap();
    let clip = view.project.midi.clips(1).first().unwrap();
    let clip_id = clip.id();
    let mut roll = PianoRoll::default();
    roll.open(clip_id, clip);
    roll.row = 9.0;
    roll.v_scroll = 576.0;
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let timeline = &view.project.timeline;
    let time = timeline::Viewport::with_snap(timeline, 0, 96.0, 480.0, Snap::Sixteenth);
    let lane = LaneContext {
        time: &time,
        timeline,
        clip,
        width: 480.0,
        playhead: 160,
        enabled: true,
        colour: theme::PEACOCK,
    };
    let run = |roll: &mut PianoRoll, events, modifiers| {
        let mut action = None;
        let mut origin = Pos2::ZERO;
        let _ = context.run_ui(
            RawInput {
                events,
                modifiers,
                ..Default::default()
            },
            |ui| {
                origin = ui.next_widget_position();
                action = roll
                    .pitch_editor(ui, &lane, &view, theme::ROLL_LANE_HEIGHT, &[])
                    .0;
            },
        );
        (action, origin)
    };
    let (_, origin) = run(&mut roll, Vec::new(), Modifiers::NONE);
    let keys = egui::pos2(origin.x + theme::ROLL_KEYBED * 0.5, origin.y + 9.0 * 7.5);
    run(
        &mut roll,
        vec![InputEvent::PointerMoved(keys)],
        Modifiers::NONE,
    );
    for pressed in [true, false] {
        run(
            &mut roll,
            vec![InputEvent::PointerButton {
                pos: keys,
                button: PointerButton::Primary,
                pressed,
                modifiers: Modifiers::NONE,
            }],
            Modifiers::NONE,
        );
    }
    let enter = InputEvent::Key {
        key: Key::Enter,
        physical_key: None,
        pressed: true,
        repeat: false,
        modifiers: Modifiers::NONE,
    };
    let (action, _) = run(&mut roll, vec![enter.clone()], Modifiers::NONE);
    assert!(
        matches!(action, Some(Action::Audition { clip, channel: 2, key: 56, velocity: 96 }) if clip == clip_id),
        "Enter auditions the keybed cursor on the clip channel"
    );
    let up = InputEvent::Key {
        key: Key::ArrowUp,
        physical_key: None,
        pressed: true,
        repeat: false,
        modifiers: Modifiers::NONE,
    };
    let (action, _) = run(&mut roll, vec![up, enter], Modifiers::NONE);
    assert!(
        matches!(action, Some(Action::Audition { key: 57, .. })),
        "arrows move the keybed cursor"
    );
}

#[test]
fn the_value_lane_inserts_a_point_at_the_playhead_from_the_keyboard() {
    let mut view = Snapshot::default();
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    model
        .record(
            1,
            clef_model::midi::Mode::Merge,
            [0, 960],
            vec![vec![Event {
                tick: 0,
                order: 0,
                message: Message::CurvedControl {
                    bytes: [0xb0, 11, 40],
                    bend: 0,
                },
            }]],
            false,
        )
        .unwrap();
    let clip = view.project.midi.clips(1).first().unwrap();
    let timeline = &view.project.timeline;
    let time = timeline::Viewport::with_snap(timeline, 0, 96.0, 480.0, Snap::Sixteenth);
    let lane = LaneContext {
        time: &time,
        timeline,
        clip,
        width: 480.0,
        playhead: 240,
        enabled: true,
        colour: theme::PEACOCK,
    };
    let events = clip
        .roll_events([clip.start, clip.end])
        .into_iter()
        .filter(|event| matches!(event.source.message, Message::CurvedControl { .. }))
        .collect::<Vec<_>>();
    let roll = PianoRoll::default();
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let mut inserted = None;
    let _ = context.run_ui(
        RawInput {
            events: vec![InputEvent::Key {
                key: Key::Enter,
                physical_key: None,
                pressed: true,
                repeat: false,
                modifiers: Modifiers::NONE,
            }],
            ..Default::default()
        },
        |ui| {
            inserted = roll.insert_point(ui, &lane, &events);
        },
    );
    assert_eq!(
        inserted,
        Some((240, 40)),
        "Enter adds a point at the playhead holding the value in force"
    );
}

#[test]
fn co_located_lanes_get_distinct_names_and_labels() {
    let mut view = Snapshot::default();
    view.project.tracks.push(Track {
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
        take_lanes: Default::default(),
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    });
    view.project.tracks.push(Track {
        midi_input: Default::default(),
        colour: None,
        id: 2,
        name: "Piano".into(),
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
    });
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    let note = |tick, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 96,
            end: tick + 120,
            release: 0,
            release_order: 1,
        },
    };
    model
        .record(
            1,
            clef_model::midi::Mode::Merge,
            [0, 480],
            vec![vec![note(0, 60)]],
            false,
        )
        .unwrap();
    model
        .record(
            2,
            clef_model::midi::Mode::Merge,
            [960, 1_440],
            vec![vec![note(960, 64)]],
            false,
        )
        .unwrap();
    let upper = model.clips(2)[0].id();
    model
        .edit(
            &ClipEdit::Move {
                destinations: vec![(upper, 1)],
                delta: -960,
            },
            [1, 2].into_iter(),
        )
        .unwrap();
    let clips = model
        .clips(1)
        .iter()
        .map(|clip| (1, clip))
        .collect::<Vec<_>>();
    assert_eq!(clips.len(), 2);
    let names = lane_names(&view.project.tracks, &Timeline::default(), &clips);
    assert_eq!(names.len(), 2);
    assert_ne!(names[0], names[1], "co-located lanes need distinct names");
    assert!(names[0].starts_with("Strings · 1.1"));
}

#[test]
fn a_trimmed_note_resizes_from_its_visible_end() {
    let trimmed = Event {
        tick: 0,
        order: 0,
        message: Message::Note {
            channel: 0,
            key: 60,
            velocity: 96,
            end: 144,
            release: 0,
            release_order: 1,
        },
    };
    let bounds = [0, 96];
    let shortened = note_shift(
        trimmed,
        bounds,
        -24,
        0,
        NoteDrag::Resize(HorizontalEdge::Right),
    )
    .unwrap();
    assert!(matches!(shortened.message, Message::Note { end: 72, .. }));
    let held = note_shift(
        trimmed,
        bounds,
        24,
        0,
        NoteDrag::Resize(HorizontalEdge::Right),
    )
    .unwrap();
    assert!(matches!(held.message, Message::Note { end: 96, .. }));
}

#[test]
fn quantize_strength_moves_note_starts_a_matching_fraction_toward_the_grid() {
    let timeline = Timeline::default();
    for (tick, expected) in [(130, [0, 55, 110]), (350, [0, -55, -110])] {
        let shifts =
            [0, 50, 100].map(|strength| quantize_shift(&timeline, Snap::Sixteenth, tick, strength));
        assert_eq!(shifts, expected, "sixteenth quantize at tick {tick}");
    }
    assert_eq!(
        quantize_shift(&timeline, Snap::Off, 130, 100),
        0,
        "the free grid keeps the pointer tick"
    );
}

#[test]
fn transpose_and_moves_stay_inside_midi_and_source_bounds() {
    let note = Event {
        tick: 0,
        order: 0,
        message: Message::Note {
            channel: 0,
            key: 125,
            velocity: 100,
            end: 480,
            release: 0,
            release_order: 1,
        },
    };
    let bounds = [0, 960];
    let up = note_shift(note, bounds, 0, 10, NoteDrag::Move).unwrap();
    assert!(matches!(
        up.message,
        Message::Note {
            key: 127,
            end: 480,
            ..
        }
    ));
    let back = note_shift(note, bounds, -600, 0, NoteDrag::Move).unwrap();
    assert_eq!((back.tick, value(back)), (0, 100));
    assert!(matches!(back.message, Message::Note { end: 480, .. }));
    let forward = note_shift(note, bounds, 2_000, 0, NoteDrag::Move).unwrap();
    assert!(matches!(forward.message, Message::Note { end: 960, .. }));
    assert_eq!(forward.tick, 480);
    let shrunk = note_shift(
        note,
        bounds,
        2_000,
        0,
        NoteDrag::Resize(HorizontalEdge::Right),
    )
    .unwrap();
    assert!(matches!(shrunk.message, Message::Note { end: 960, .. }));
    let raised = note_shift(
        note,
        bounds,
        -600,
        0,
        NoteDrag::Resize(HorizontalEdge::Left),
    )
    .unwrap();
    assert_eq!(raised.tick, 0);
}

#[test]
fn switching_the_edited_clip_reveals_its_start() {
    let mut view = Snapshot::default();
    view.project.tracks = vec![
        clef_model::project::Track {
            midi_input: Default::default(),
            colour: None,
            id: 1,
            name: "One".into(),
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
        },
        clef_model::project::Track {
            midi_input: Default::default(),
            colour: None,
            id: 2,
            name: "Two".into(),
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
        },
    ];
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    for (track, start) in [(1u64, 0u64), (2, 1920)] {
        model
            .record(
                track,
                clef_model::midi::Mode::Merge,
                [start, start + 480],
                vec![vec![Event {
                    tick: start,
                    order: 1,
                    message: Message::Note {
                        channel: 2,
                        key: 60,
                        velocity: 90,
                        end: start + 240,
                        release: 0,
                        release_order: 2,
                    },
                }]],
                false,
            )
            .unwrap();
    }
    let a = view.project.midi.clips(1)[0].id();
    let b = view.project.midi.clips(2)[0].id();
    let mut roll = PianoRoll::default();
    roll.open(b, view.project.midi.find_clip(b).unwrap().1);
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let show = |roll: &mut PianoRoll, selected: &BTreeSet<ClipId>| {
        let _ = context.run_ui(
            RawInput {
                screen_rect: Some(Rect::from_min_size(Pos2::ZERO, egui::vec2(1024.0, 768.0))),
                ..Default::default()
            },
            |ui| {
                let _ = roll.show(ui, 600.0, &view, selected, true);
            },
        );
    };
    let b_only = BTreeSet::from([b]);
    show(&mut roll, &b_only);
    assert_eq!(roll.offset, 1920, "opening the later clip scrolls to it");
    let a_only = BTreeSet::from([a]);
    show(&mut roll, &a_only);
    assert_eq!(roll.active, Some(a));
    assert_eq!(
        roll.offset, 0,
        "selecting another clip must bring its start into view"
    );
}

#[test]
fn velocity_drag_keeps_the_grabbed_value_until_the_pointer_moves() {
    let rect = Rect::from_min_size(egui::pos2(0.0, 0.0), egui::vec2(480.0, 100.0));
    let grabbed_at_low_point = rect.bottom() - rect.height() * 40.0 / 127.0;
    assert_eq!(
        draw::velocity_dragged(rect, 90, grabbed_at_low_point, grabbed_at_low_point),
        90,
        "grabbing a bar below its tip must not jump to the pointer value"
    );
    let up = draw::velocity_dragged(rect, 90, grabbed_at_low_point, grabbed_at_low_point - 10.0);
    assert_eq!(up, 103, "10 points up adds about 13 velocity steps");
    let down = draw::velocity_dragged(rect, 90, grabbed_at_low_point, grabbed_at_low_point + 10.0);
    assert_eq!(down, 77, "10 points down subtracts about 13 velocity steps");
    let bottom = draw::velocity_dragged(rect, 90, 0.0, rect.height() + 10.0);
    assert_eq!(bottom, 0, "the drag clamps to the MIDI range");
}

#[test]
fn velocity_drag_previews_relative_to_the_grab_and_edits_once_on_release() {
    let mut view = Snapshot::default();
    let model = std::sync::Arc::make_mut(&mut view.project.midi);
    model
        .record(
            1,
            clef_model::midi::Mode::Merge,
            [0, 960],
            vec![vec![Event {
                tick: 0,
                order: 1,
                message: Message::Note {
                    channel: 2,
                    key: 60,
                    velocity: 83,
                    end: 480,
                    release: 0,
                    release_order: 2,
                },
            }]],
            false,
        )
        .unwrap();
    let clip = view.project.midi.clips(1).first().unwrap();
    let clip_id = clip.id();
    let mut roll = PianoRoll::default();
    roll.open(clip_id, clip);
    let context = egui::Context::default();
    crate::theme::install_fonts(&context);
    let timeline = &view.project.timeline;
    let time = timeline::Viewport::with_snap(timeline, 0, 96.0, 480.0, Snap::Sixteenth);
    let lane = LaneContext {
        time: &time,
        timeline,
        clip,
        width: 480.0,
        playhead: 0,
        enabled: true,
        colour: theme::PEACOCK,
    };
    let run = |roll: &mut PianoRoll, events| {
        let mut action = None;
        let mut rect = Rect::ZERO;
        let _ = context.run_ui(
            RawInput {
                events,
                ..Default::default()
            },
            |ui| {
                let origin = ui.next_widget_position();
                rect = Rect::from_min_size(
                    egui::pos2(
                        origin.x + theme::ROLL_KEYBED + ui.spacing().item_spacing.x,
                        origin.y,
                    ),
                    egui::vec2(480.0, theme::ROLL_CONTROLLER_HEIGHT),
                );
                action = roll.values(ui, &lane, None, &view);
            },
        );
        (action, rect)
    };
    let (_, rect) = run(&mut roll, Vec::new());
    let grabbed = draw::point(rect, &time, 0, 40);
    run(&mut roll, vec![InputEvent::PointerMoved(grabbed)]);
    run(
        &mut roll,
        vec![InputEvent::PointerButton {
            pos: grabbed,
            button: PointerButton::Primary,
            pressed: true,
            modifiers: Modifiers::NONE,
        }],
    );
    let moved = grabbed - egui::vec2(0.0, 10.0);
    let (action, _) = run(&mut roll, vec![InputEvent::PointerMoved(moved)]);
    assert!(action.is_none(), "the drag previews without committing");
    let (action, _) = run(
        &mut roll,
        vec![InputEvent::PointerButton {
            pos: moved,
            button: PointerButton::Primary,
            pressed: false,
            modifiers: Modifiers::NONE,
        }],
    );
    let Some(Action::EditClips {
        edit: ClipEdit::EditEvents { changes, .. },
        ..
    }) = action
    else {
        panic!("velocity drag did not dispatch on release");
    };
    let Some(EventChange::Replace(_, event)) = changes.first() else {
        panic!("velocity drag did not replace the note");
    };
    assert!(
        matches!(event.message, Message::Note { velocity: 103, .. }),
        "10 points up from the grabbed value 83 must land near 103, not at the pointer value"
    );
}

#[test]
fn repeated_clip_projections_get_distinct_point_focus_ids() {
    use clef_model::midi::{Arrangement, ClipEditResult, Mode};
    use std::collections::HashSet;

    let mut arrangement = Arrangement::default();
    arrangement
        .record(
            1,
            Mode::Merge,
            [0, 480],
            vec![vec![Event {
                tick: 96,
                order: 1,
                message: Message::Note {
                    channel: 2,
                    key: 60,
                    velocity: 90,
                    end: 288,
                    release: 5,
                    release_order: 2,
                },
            }]],
            false,
        )
        .unwrap();
    let clip_id = arrangement.clips(1)[0].id();
    let result = arrangement
        .edit(
            &ClipEdit::Resize {
                clip: clip_id,
                end: 1920,
                repeat: true,
            },
            [1].into_iter(),
        )
        .unwrap();
    assert_eq!(result, ClipEditResult::Applied(vec![clip_id]));
    let (_, clip) = arrangement.find_clip(clip_id).unwrap();
    let events = clip.roll_events([clip.start, clip.end]);
    assert!(events.len() > 1, "the repeat projects several points");
    assert_eq!(
        events
            .iter()
            .map(|event| event.id)
            .collect::<BTreeSet<_>>()
            .len(),
        1,
        "all projections share the source event"
    );
    let base = Id::new("piano-roll-point");
    let ids = events
        .iter()
        .map(|event| draw::point_id(base, clip_id, event.id, event.tick, None))
        .collect::<HashSet<_>>();
    assert_eq!(
        ids.len(),
        events.len(),
        "every projected point needs its own focus id"
    );
}
#[test]
fn take_view_lists_inactive_events_and_returns_to_the_comp() {
    use clef_model::midi::{Event, Message, Mode};
    let note = |tick, end, key| Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end,
            release: 10,
            release_order: key.into(),
        },
    };
    let mut model = clef_model::midi::Arrangement::default();
    model
        .record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 200, 60)], vec![note(500, 700, 62)]],
            false,
        )
        .unwrap();
    let clip = &model.clips(1)[0];
    let first = clip.takes[0].id;
    let mut roll = PianoRoll::default();
    roll.open_take_lane(&[(clip.id(), first)], 0);
    let events = roll.clip_events(clip, [0, 960]);
    assert_eq!(events.len(), 1);
    assert!(!events[0].active);
    roll.close_take();
    let events = roll.clip_events(clip, [0, 960]);
    assert_eq!(events.len(), 1);
    assert!(events[0].active);
}
