use super::*;

pub(super) fn piano_roll_fixture(app: &mut App, case: &str) {
    use clef_model::midi::EventChange;
    arrangement_fixture(
        app,
        if matches!(case, "dock" | "multiple") {
            "arrangement-selected"
        } else {
            ""
        },
    );
    app.piano_roll = Default::default();
    app.piano_roll_open = true;
    let model = std::sync::Arc::make_mut(&mut app.view.project.midi);
    let id = model.clips(1)[0].id();
    let cc = if case == "switch-cc" { 64 } else { 11 };
    let mut changes = Vec::new();
    for (index, value) in [12, 100, 55, 124].into_iter().enumerate() {
        let bytes = [0xb0, cc, value];
        let message = if cc == 64 {
            Message::Control(bytes)
        } else {
            Message::CurvedControl {
                bytes,
                bend: if case == "curved-cc" { 66 } else { 0 },
            }
        };
        changes.push(EventChange::Insert(Event {
            tick: index as u64 * 720,
            order: 0,
            message,
        }));
    }
    if case == "empty" {
        changes = model.clips(1)[0]
            .roll_events([0, 2_880])
            .into_iter()
            .map(|event| EventChange::Remove(event.id))
            .collect();
    }
    model
        .edit(
            &ClipEdit::EditEvents {
                clip: id,
                label: "Edit MIDI Events",
                take: None,
                changes,
            },
            [1, 2].into_iter(),
        )
        .unwrap();
    app.view.edit_history.available = case != "unavailable";
    app.piano_roll.gallery_state(case, &model.clips(1)[0]);
}
/// T40 editing-surface cases: five adjacent tracks at three heights, and the one-grid roll.
pub(super) fn editing_fixture(app: &mut App, case: &str) {
    if let Some(rows) = case.strip_prefix("roll-") {
        piano_roll_fixture(app, if rows == "empty" { "empty" } else { "single" });
        app.view.project.piano_roll_view.row_height = match rows {
            "rows-6" => 6,
            "rows-24" => 24,
            _ => clef_model::project::DEFAULT_ROW_HEIGHT,
        };
        return;
    }
    arrangement_fixture(app, "");
    let names = ["Bass", "Pads", "Drums"];
    for (index, name) in names.into_iter().enumerate() {
        let id = 3 + index as u64;
        let mut track = app.view.project.tracks[1].clone();
        track.id = id;
        track.name = name.into();
        track.colour = Some(clef_model::project::next_track_colour(id as usize - 1));
        app.view.project.tracks.push(track);
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .record(
                id,
                Mode::Merge,
                [index as u64 * 960, index as u64 * 960 + 1_920],
                vec![vec![Event {
                    tick: index as u64 * 960,
                    order: 0,
                    message: Message::Note {
                        channel: 0,
                        key: 48 + index as u8 * 5,
                        velocity: 96,
                        end: index as u64 * 960 + 960,
                        release: 0,
                        release_order: 1,
                    },
                }]],
                false,
            )
            .unwrap();
    }
    app.view.project.next_id = 6;
    app.view.project.arrangement_view.track_height = match case {
        "arrangement-height-24" => 24,
        "arrangement-height-160" => 160,
        _ => clef_model::project::DEFAULT_TRACK_HEIGHT,
    };
    app.arrangement_ui.settings = app.view.project.arrangement_view;
}
/// T41: five tracks with audio running, plus the state each session case shows.
pub(super) fn session_fixture(app: &mut App, case: &str) {
    app.arrangement_ui = Default::default();
    app.piano_roll_open = false;
    editing_fixture(app, "");
    app.view.active = true;
    app.view.rate = 48_000;
    app.view.actual = "requested 256 frames · actual 256–256 frames · lead 1024 samples · \
        plugin latency 0 samples · clipped samples 0"
        .into();
    app.panel = Default::default();
    app.left_drawer_hidden = false;
    app.mixer_ui.open = matches!(case, "mixer" | "mixer-full" | "empty");
    app.panel.full = case == "mixer-full";
    if case == "search" {
        app.arrangement_ui.track_search = "pa".into();
    }
    if matches!(case, "editor" | "functions") {
        app.toggle_editor();
    }
    app.piano_roll
        .gallery_functions((case == "functions").then_some([true, false, true]));
    if case == "no-clip" {
        app.arrangement_ui.selected.clear();
        app.piano_roll_open = true;
    }
    if case == "rulers" {
        app.view.project.format.second_ruler = Some(clef_model::project::SecondCounter::Time);
        app.arrangement_ui.track_column = Some(300.0);
    }
    if case == "empty" {
        app.view
            .project
            .tracks
            .retain(|track| !track.is_instrument());
        app.view.selected = None;
        app.arrangement_ui.selected.clear();
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .tracks
            .clear();
    }
    if case == "fit" {
        app.arrangement_ui.fit = Some(crate::arrangement::Fit::Height);
    }
}
/// T14: three audio tracks under the session fixture: a stereo part with its waveform and a
/// covered muted part, a missing file, and a file at another rate than the device.
pub(super) fn audio_fixture(app: &mut App, case: &str) {
    app.new_tracks = None;
    app.import_ui = Default::default();
    app.audio_parts_ui = Default::default();
    use clef_model::{
        audio::{AudioPart, Media},
        project::{AudioTrack, ChannelFormat, TrackKind},
    };
    session_fixture(app, "session");
    let project = &mut app.view.project;
    let base = project.next_id;
    project.next_id += 20;
    let template = project.tracks[0].clone();
    let audio = |id: u64, name: &str, colour: usize, format| clef_model::project::Track {
        id,
        name: name.into(),
        plugin: None,
        kind: TrackKind::Audio(AudioTrack {
            format,
            input: Some(0),
            ..Default::default()
        }),
        colour: Some(clef_model::project::TRACK_COLOURS[colour]),
        state: Default::default(),
        inserts: Vec::new(),
        ..template.clone()
    };
    project
        .tracks
        .insert(0, audio(base, "Vocal", 4, ChannelFormat::Stereo));
    project
        .tracks
        .insert(1, audio(base + 1, "Guitar", 5, ChannelFormat::Mono));
    project
        .tracks
        .insert(2, audio(base + 2, "Room", 6, ChannelFormat::Stereo));
    // T14 U1–U3: Vocal armed with Auto monitoring now, Guitar monitoring On, Room's input
    // missing from the device.
    let set = |track: &mut clef_model::project::Track, input, monitor| {
        if let TrackKind::Audio(audio) = &mut track.kind {
            audio.input = input;
            audio.monitor = monitor;
        }
    };
    set(
        &mut project.tracks[0],
        Some(0),
        clef_model::project::Monitor::Auto,
    );
    set(
        &mut project.tracks[1],
        Some(2),
        clef_model::project::Monitor::On,
    );
    set(
        &mut project.tracks[2],
        Some(22),
        clef_model::project::Monitor::Off,
    );
    let rate = 48_000;
    let media = |id, file: &str, channels, frames, rate| Media {
        id,
        file: file.into(),
        channels,
        rate,
        frames,
    };
    let part = |id, media, start, frames, muted| AudioPart {
        id,
        media,
        start,
        offset: 0,
        frames,
        muted,
        ..AudioPart::default()
    };
    let parts = std::sync::Arc::make_mut(&mut project.audio_parts);
    parts.media = vec![
        media(base + 3, "Vocal 01.wav", 2, 192_000, rate),
        media(base + 4, "Vocal 02.wav", 2, 96_000, rate),
        media(base + 5, "Guitar 01.wav", 1, 144_000, rate),
        media(base + 6, "Room.wav", 2, 200_000, 44_100),
    ];
    parts.tracks.insert(
        base,
        vec![
            part(base + 7, base + 4, 960, 96_000, true),
            part(base + 8, base + 3, 0, 192_000, false),
        ],
    );
    parts.tracks.insert(
        base + 1,
        vec![part(base + 9, base + 5, 1920, 144_000, false)],
    );
    parts
        .tracks
        .insert(base + 2, vec![part(base + 10, base + 6, 0, 200_000, false)]);
    app.view.input_channels = 8;
    app.view.audio_armed = [base].into();
    app.view.monitoring = [(base, 107), (base + 1, 107)].into();
    app.view.unavailable_inputs = [base + 2].into();
    app.view.missing_media = [base + 5].into();
    app.view.unavailable_media = [base + 6].into();
    app.view.selected = Some(base);
    // Synthetic peaks: a phrase with a swell, the two channels slightly apart.
    let peaks = |frames: usize, channels: usize, seed: f32| {
        let samples: Vec<f32> = (0..frames * channels)
            .map(|index| {
                let frame = (index / channels) as f32;
                let channel = (index % channels) as f32;
                let envelope = (frame / frames as f32 * std::f32::consts::PI)
                    .sin()
                    .powf(0.7)
                    * (0.55 + 0.35 * (frame / 9_000.0 + seed).sin().abs());
                envelope * (frame * (0.031 + channel * 0.004) + seed).sin()
            })
            .collect();
        clef_session::Peaks::from_interleaved(&samples, channels)
    };
    app.waveforms
        .preload(base + 3, "Vocal 01.wav", peaks(192_000, 2, 0.3));
    app.waveforms
        .preload(base + 4, "Vocal 02.wav", peaks(96_000, 2, 1.7));
    // T14 phase 7: the selected Vocal part (it covers a muted one, so it shows the badge).
    app.audio_parts_ui.selected = [base + 8].into();
    let epoch = app.view.project_epoch;
    app.import_ui
        .answer(epoch, case != "audio-missing", case != "audio-rate");
    match case {
        "audio-recording" => {
            use clef_session::TransportPhase;
            app.view.recording = true;
            app.view.transport.phase = TransportPhase::Playing;
            app.view.audio_recording_region = Some([1920, 3600]);
            let live = clef_session::LivePeaks::default();
            let blocks: Vec<[f32; 2]> = (0..300)
                .map(|index| {
                    let level = 0.2 + 0.5 * ((index as f32) / 23.0).sin().abs();
                    [-level, level * 0.9]
                })
                .collect();
            // The region starts at tick 1920: 48 000 frames at 120 BPM.
            live.0.lock().unwrap().insert(base, (48_000, blocks));
            app.view.audio_recording_peaks = Some(live);
        }
        "audio-new-tracks" => {
            app.new_tracks = Some(crate::NewTracks {
                kind: crate::NewKind::Audio,
                count: 2,
                ..Default::default()
            });
        }
        "audio-interrupted" => {
            app.view.interrupted = vec![clef_session::InterruptedView {
                track: "Vocal".into(),
                file: "Vocal 04.wav".into(),
                length: "102.3 s".into(),
            }];
        }
        "audio-stopped" => {
            app.view.take_stopped = Some(clef_session::TakeStopped {
                heading: "Recording stopped at bar 9".into(),
                reason: "The disk is full. The take is in the project, one Undo step as usual."
                    .into(),
                rows: vec![["Vocal".into(), "Vocal 03.wav".into(), "16.0 s".into()]],
            });
        }
        _ => {}
    }
}
/// T27: the T14 audio session with a comped Vocal part of three takes (lanes open), and two
/// crossfaded parts with fades on Guitar.
pub(super) fn takes_fixture(app: &mut App, case: &str) {
    use clef_model::audio::{AudioPart, Curve, Fade, Region, Takes, takes::Take};
    audio_fixture(app, "audio-parts");
    let project = &mut app.view.project;
    let vocal = project.tracks[0].id;
    let guitar = project.tracks[1].id;
    let parts = std::sync::Arc::make_mut(&mut project.audio_parts);
    let (one, two) = (parts.media[0].id, parts.media[1].id);
    let region = |media, at, frames| Region {
        media,
        offset: 0,
        at,
        frames,
        gain: 0,
        fade_in: Fade::NONE,
        fade_out: Fade::NONE,
    };
    let mut takes = Takes::new(
        vec![
            Take {
                regions: vec![region(one, 0, 192_000)],
                slip: 0,
            },
            Take {
                regions: vec![region(two, 48_000, 96_000)],
                slip: 0,
            },
            Take {
                regions: vec![region(one, 0, 180_000)],
                slip: 2_400,
            },
        ],
        0,
    );
    takes.comp(48_000, 96_000, 1);
    takes.comp(96_000, 144_000, 2);
    takes.sections[2].cut.frames = Some(4_800);
    let list = parts.tracks.get_mut(&vocal).expect("fixture track");
    list.retain(|part| !part.muted);
    list[0].takes = Some(Box::new(takes));
    let host = list[0].id;
    // Two parts of Vocal 02 on Guitar: fades, and a crossfade where they overlap.
    let guitar_part = |id, start: u64, frames| AudioPart {
        id,
        media: two,
        start,
        frames,
        ..AudioPart::default()
    };
    let first = project.next_id;
    let mut a = guitar_part(first, 960, 72_000);
    a.fade_in = Fade::new(9_600, Curve::Convex);
    let mut b = guitar_part(first + 1, 960 + (72_000 - 12_000) / 25, 84_000);
    b.offset = 6_000;
    b.fade_out = Fade::new(14_400, Curve::SCurve);
    b.joint_in = Some(clef_model::audio::Joint::new(12_000));
    parts.tracks.insert(guitar, vec![a, b]);
    project.next_id += 2;
    app.view.missing_media.clear();
    let lanes = &mut project.tracks[0].take_lanes;
    lanes.visible = true;
    lanes.set_height(1, 64);
    lanes.set_height(2, 40);
    lanes.set_name(2, Some("Chorus best".into()));
    app.audio_parts_ui.selected = match case {
        "takes-fades" => [first].into(),
        _ => [host].into(),
    };
    if case == "takes-solo" {
        app.view.solo_takes = [(vocal, 1)].into();
    }
    if case == "takes-settings" {
        app.settings_open = true;
    }
}
pub(super) fn arrangement_fixture(app: &mut App, case: &str) {
    let mut view = history_fixture("history-empty");
    view.selected = Some(1);
    view.project.tracks.push(clef_model::project::Track {
        midi_input: Default::default(),
        colour: Some(clef_model::project::TRACK_COLOURS[2]),
        id: 2,
        name: "Piano".into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind: clef_model::project::TrackKind::Instrument,
        output: None,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    });
    view.project.next_id = 3;
    view.transport.audible_tick = 1_200;
    let arrangement = std::sync::Arc::make_mut(&mut view.project.midi);
    let notes = |start, pitches: &[u8]| {
        pitches
            .iter()
            .enumerate()
            .map(|(i, &key)| Event {
                tick: start + i as u64 * 360,
                order: i as u32,
                message: Message::Note {
                    channel: 0,
                    key,
                    velocity: 96,
                    end: start + i as u64 * 360 + 480,
                    release: 0,
                    release_order: 12 + i as u32,
                },
            })
            .collect::<Vec<_>>()
    };
    arrangement
        .record(
            1,
            Mode::Merge,
            [0, 2_880],
            vec![notes(0, &[55, 57, 62, 60, 65, 62, 57])],
            false,
        )
        .unwrap();
    arrangement
        .record(
            2,
            Mode::Merge,
            [960, 3_840],
            vec![notes(960, &[60, 64, 67, 64, 69, 64, 60])],
            false,
        )
        .unwrap();
    let lower = arrangement.clips(1)[0].id();
    let upper = arrangement.clips(2)[0].id();
    app.arrangement_ui = Default::default();
    if matches!(case, "arrangement-overlap" | "arrangement-menu") {
        arrangement
            .edit(
                &ClipEdit::Move {
                    destinations: vec![(upper, 1)],
                    delta: 0,
                },
                [1, 2].into_iter(),
            )
            .unwrap();
        app.arrangement_ui.selected.insert(upper);
    } else {
        app.arrangement_ui.selected.insert(lower);
    }
    if case == "arrangement-selected" {
        app.arrangement_ui.selected.insert(upper);
    }
    if case == "arrangement-repeat" {
        arrangement
            .edit(
                &ClipEdit::Resize {
                    clip: lower,
                    end: 5_760,
                    repeat: true,
                },
                [1, 2].into_iter(),
            )
            .unwrap();
    }
    if matches!(
        case,
        "arrangement-snap-preview" | "arrangement-free-preview"
    ) {
        view.project.arrangement_view.snap = if case == "arrangement-free-preview" {
            Snap::Off
        } else {
            Snap::Eighth
        };
        app.arrangement_ui.pending = Some(ClipEdit::Resize {
            clip: lower,
            end: if case == "arrangement-free-preview" {
                4_560
            } else {
                4_320
            },
            repeat: false,
        });
    }
    if case == "arrangement-zoomed" {
        view.project.arrangement_view.offset = 900;
        view.project.arrangement_view.zoom_milli = 150_000;
    }
    if case == "arrangement-menu" {
        app.arrangement_ui.gallery_menu = Some(1);
    }
    app.confirm = (case == "arrangement-split-confirm").then(|| {
        crate::Confirm::SplitClips(
            view.project.midi.clone(),
            ClipEdit::Split {
                clips: vec![lower],
                tick: 1_200,
                confirmed: true,
            },
        )
    });
    app.arrangement_ui.settings = view.project.arrangement_view;
    app.status.clear();
    app.rename = "Strings".into();
    if case == "arrangement-refused" {
        let reason = std::sync::Arc::make_mut(&mut view.project.midi)
            .edit(
                &ClipEdit::Move {
                    destinations: vec![(lower, 1)],
                    delta: -960,
                },
                [1, 2].into_iter(),
            )
            .unwrap_err();
        view.message = reason.to_string();
    }
    app.view = view;
}
pub(super) fn mixer_fixture(app: &mut App, case: &str) {
    use clef_session::Meter;
    arrangement_fixture(app, "arrangement-selected");
    app.mixer_ui.open = case == "header-dock" || !case.starts_with("header");
    // The mixer at full height without the drawer: the whole workspace (T41 S2).
    app.panel.full = app.mixer_ui.open && case != "header-dock";
    app.left_drawer_hidden = app.panel.full;
    app.piano_roll_open = false;
    let view = &mut app.view;
    view.active = !matches!(case, "empty" | "stopped" | "header-empty");
    if matches!(case, "empty" | "header-empty") {
        view.project.tracks.clear();
        view.project.midi = Default::default();
        view.selected = None;
    }
    if view.active {
        view.transport.phase = clef_session::TransportPhase::Playing;
        view.project.tracks[0].mix.solo = true;
        view.project.tracks[0].mix.trim = 25;
        view.project.tracks[0].mix.level.pan = -23;
        view.project.tracks[0].mix.width = 142;
        view.project.tracks[1].mix.mute = true;
        view.track_meters.insert(
            1,
            Meter {
                level: [-35, -97],
                hold: [12, -72],
                clipped: true,
            },
        );
        view.master_meter = Meter {
            level: [-9, -60],
            hold: [-4, -50],
            clipped: false,
        };
    }
    if let Some(track) = view.project.tracks.get_mut(0) {
        track
            .plugin
            .get_or_insert_with(|| gallery_plugin("Glass Strings", "VST3"));
    }
    if let Some(track) = view.project.tracks.get_mut(1) {
        track
            .plugin
            .get_or_insert_with(|| gallery_plugin("Zebra2", "VST3"));
    }
    if matches!(case, "long-bank" | "header-long" | "header-dock") {
        let template = view.project.tracks[1].clone();
        for id in 3..=16 {
            let mut track = template.clone();
            track.id = id;
            track.name = format!("Very long instrument track name {id}");
            view.project.tracks.push(track);
        }
        view.project.next_id = 17;
    }
}
pub(super) fn gallery_plugin(name: &str, format: &str) -> clef_model::Plugin {
    clef_model::Plugin {
        path: PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../../vendor/rust-vst3-host/test_plugins/TestSynth.vst3"),
        id: format!("fixture-{name}"),
        name: name.into(),
        format: format.into(),
    }
}
pub(super) fn insert_fixture(app: &mut App, case: &str) {
    use clef_model::{Plugin, project::Insert};
    use clef_session::InsertView;
    mixer_fixture(app, "stopped");
    app.mixer_ui.gallery_insert_focus = None;
    if case == "empty" {
        return;
    }
    let mut make = |name: &str, format: &str| {
        let id = app.view.project.next_id;
        app.view.project.next_id += 1;
        Insert {
            id,
            plugin: Plugin {
                path: PathBuf::from(format!("/Fixtures/{name}.{}", format.to_lowercase())),
                id: format!("fixture-{id}"),
                name: name.into(),
                format: format.into(),
            },
            bypassed: false,
            state: Default::default(),
        }
    };
    let mut eq = make("Tape EQ", "VST3");
    let delay = make("Stereo Delay", "CLAP");
    let master = make("Limiter", "VST3");
    let long: Vec<_> = if case == "long-chain" {
        (1..=9)
            .map(|i| make(&format!("Long Insert Effect Name {i}"), "CLAP"))
            .collect()
    } else {
        Vec::new()
    };
    match case {
        "vi-bypassed" => app.view.project.tracks[0].instrument_bypassed = true,
        "vi-offline" => app.view.project.tracks[0].instrument_offline = true,
        "vi-empty" => {
            app.view.project.tracks[0].plugin = None;
            app.view.project.tracks[0].inserts.clear();
            app.view.project.master_inserts.clear();
            return;
        }
        "bypassed" => eq.bypassed = true,
        "missing" => {
            app.view.inserts.insert(
                eq.id,
                InsertView {
                    missing: true,
                    ..Default::default()
                },
            );
        }
        "failed" => {
            app.view.inserts.insert(
                eq.id,
                InsertView {
                    error: "Worker exited".into(),
                    ..Default::default()
                },
            );
        }
        "late" => {
            app.view.inserts.insert(
                eq.id,
                InsertView {
                    late: Some(25),
                    ..Default::default()
                },
            );
        }
        "insertion" => app.mixer_ui.gallery_insert_focus = Some(delay.id),
        _ => {}
    }
    app.view.project.tracks[0].inserts = vec![eq, delay];
    app.view.project.tracks[0].inserts.extend(long);
    app.view.project.master_inserts.push(master);
}
pub(super) fn routing_fixture(app: &mut App, case: &str) {
    use clef_model::project::{Send, Track, TrackKind};
    use clef_session::Meter;
    mixer_fixture(app, "playing");
    app.mixer_ui.open = true;
    // The mixer at full height without the drawer: the whole workspace (T41 S2).
    app.panel.full = true;
    app.left_drawer_hidden = true;
    for track in &mut app.view.project.tracks {
        track.mix.solo = false;
        track.mix.mute = false;
    }
    app.view.project.tracks[0].output = Some(3);
    app.view.project.tracks[1].output = Some(4);
    let bus = |id, name: &str| Track {
        midi_input: Default::default(),
        colour: Some(clef_model::project::TRACK_COLOURS[4]),
        id,
        name: name.into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind: TrackKind::Bus,
        output: None,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    };
    app.view.project.tracks.push(bus(3, "Reverb"));
    app.view.project.tracks.push(bus(4, "Drum Bus"));
    app.view.project.next_id = 7;
    app.view.project.tracks[0].sends = vec![Send {
        id: 5,
        target: 4,
        level: -60,
        pre: true,
        enabled: true,
    }];
    app.view.project.tracks[1].sends = vec![Send {
        id: 6,
        target: 3,
        level: -30,
        pre: false,
        enabled: true,
    }];
    app.view.track_meters.insert(
        3,
        Meter {
            level: [-18, -21],
            hold: [-12, -16],
            clipped: false,
        },
    );
    app.view.track_meters.insert(
        4,
        Meter {
            level: [-24, -26],
            hold: [-18, -21],
            clipped: false,
        },
    );
    if case == "long-sends" {
        let mut id = 7;
        for target in [3, 4] {
            app.view.project.tracks[0].sends.push(Send {
                id,
                target,
                level: -40,
                pre: id % 2 == 0,
                enabled: true,
            });
            id += 1;
        }
        app.view.project.next_id = id;
    }
    if case == "solo" {
        app.view.project.tracks[3].mix.solo = true;
    }
    if case == "empty" {
        app.view.project.tracks[0].output = None;
        app.view.project.tracks[1].output = None;
        app.view.project.tracks[0].sends.clear();
        app.view.project.tracks[1].sends.clear();
    }
}
pub(super) fn history_fixture(case: &str) -> Snapshot {
    let mut project = clef_model::project::Project::default();
    project.tracks.push(clef_model::project::Track {
        midi_input: Default::default(),
        colour: Some(clef_model::project::TRACK_COLOURS[0]),
        id: 1,
        name: "Strings".into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind: clef_model::project::TrackKind::Instrument,
        output: None,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    });
    project.next_id = 2;
    Snapshot {
        project,
        project_open: true,
        edit_history: if case == "history-empty" {
            HistoryView {
                available: true,
                ..Default::default()
            }
        } else {
            HistoryView {
                labels: vec![
                    "Add Track",
                    "Rename Track",
                    "Edit Loop Range",
                    "Record MIDI",
                ],
                cursor: 2,
                version: 4,
                available: case != "history-locked",
            }
        },
        ..Default::default()
    }
}
pub(super) fn fixture(case: &str) -> Snapshot {
    let mut view = Snapshot {
        history_ready: case != "startup-loading",
        ..Default::default()
    };
    let time = UNIX_EPOCH + Duration::from_secs(1_795_081_600);
    let original = PathBuf::from("/Projects/Autumn/Evening Sketch No. 4.clef");
    if !matches!(case, "startup-loading" | "startup-empty") {
        for (path, status) in [
            (
                original.clone(),
                match case {
                    "startup-missing" => RecentStatus::Missing,
                    "startup-incompatible" => {
                        RecentStatus::Unavailable("Unsupported Clef project version.".into())
                    }
                    "startup-read-only" => RecentStatus::ReadOnly,
                    _ => RecentStatus::Ready,
                },
            ),
            (
                PathBuf::from(
                    "/Projects/Autumn/Revisions/Concerto for Cello and Chamber Orchestra (Piano Reduction).clef",
                ),
                RecentStatus::Ready,
            ),
        ] {
            view.recents.push(RecentProject {
                path,
                status,
                last_used: time,
            });
        }
    }
    if case.starts_with("recovery-") {
        view.recoveries.push(RecoveryEntry {
            id: "1-1".into(),
            original: Some(original),
            checkpoint: (case != "recovery-unavailable").then_some(time),
            error: matches!(case, "recovery-unavailable" | "recovery-fallback")
                .then(|| "Latest checkpoint cannot be read: unsupported project version.".into()),
        });
        if case == "recovery-ready" {
            view.recoveries.push(RecoveryEntry {
                id: "2-1".into(),
                original: None,
                checkpoint: Some(time - Duration::from_secs(180)),
                error: None,
            });
        }
    }
    view
}
/// T53: two instrument tracks with their own MIDI input routes, both armed; Settings lists
/// the enabled MIDI inputs, the inspector and the MIDI Input dialog show a route, and a pass
/// records both tracks at once.
pub(super) fn midi_fixture(app: &mut App, case: &str) {
    use clef_model::project::MidiRoute;
    use clef_session::{NoteMark, NotePreview, TransportPhase};
    arrangement_fixture(app, "");
    app.settings_open = false;
    app.midi_input_dialog = None;
    app.devices.midi = vec![
        ("keys-uid".into(), "Keystation 49".into()),
        ("pads-uid".into(), "MPD218 Pads".into()),
        ("fader-uid".into(), "nanoKONTROL2".into()),
    ];
    let enabled = vec![
        "keys-uid".to_owned(),
        "pads-uid".to_owned(),
        "lost-uid".to_owned(),
    ];
    app.settings.midi = enabled.clone();
    let view = &mut app.view;
    let mut audio = clef_model::project::AudioSettings {
        midi: enabled.clone(),
        ..Default::default()
    };
    audio.device = "Built-in Output".into();
    view.audio = Some(audio);
    view.midi_inputs = enabled
        .into_iter()
        .map(|id| {
            let open = id != "lost-uid";
            (id, open)
        })
        .collect();
    view.project.tracks[0].midi_input = MidiRoute {
        device: Some("keys-uid".into()),
        channel: None,
    };
    view.project.tracks[1].midi_input = MidiRoute {
        device: Some("pads-uid".into()),
        channel: Some(10),
    };
    view.active = true;
    view.armed = [1, 2].into();
    view.record_unavailable = None;
    view.selected = Some(2);
    match case {
        "midi-settings" => app.settings_open = true,
        "midi-inspector" => app.midi_input_dialog = Some(2),
        "midi-recording" => {
            view.recording = true;
            view.transport.phase = TransportPhase::Playing;
            view.transport.audible_tick = 3_000;
            view.recording_region = Some([1_920, 5_760]);
            let marks = |keys: &[(u64, u64, u8)]| NotePreview {
                current: keys
                    .iter()
                    .map(|&(start, end, key)| NoteMark {
                        start,
                        end: (end > 0).then_some(end),
                        key,
                    })
                    .collect(),
                previous: Vec::new(),
            };
            view.recording_notes = [
                (
                    1,
                    std::sync::Arc::new(marks(&[
                        (1_980, 2_300, 60),
                        (2_400, 2_800, 64),
                        (2_880, 0, 67),
                    ])),
                ),
                (
                    2,
                    std::sync::Arc::new(marks(&[
                        (1_920, 2_040, 36),
                        (2_400, 2_520, 38),
                        (2_880, 3_000, 36),
                    ])),
                ),
            ]
            .into();
        }
        _ => {}
    }
}
