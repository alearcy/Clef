//! T20: app-level egui regressions for historical manual checks M13 (pointer loop locators),
//! M68 (take gain and fade previews, lane validation) and M59 (recovered part waveform).
//!
//! Each test drives the whole app surface with raw pointer and keyboard input against the real
//! session backend, and asserts what reaches the session (its edit history and project) and what
//! the surface paints or exposes to accessibility while a gesture is in progress.
use super::*;
use clef_model::{
    audio::{AudioPart, Fade, Media, Region, Takes, takes::Take},
    project::{AudioTrack, ChannelFormat, PACKAGE_AUDIO, Project, TemporaryDirectory, TrackKind},
    timeline::QUARTER,
};
use egui::{Event, PointerButton, Pos2, Rect, pos2};

const SCREEN: [f32; 2] = [1280.0, 800.0];
const RATE: u32 = 48_000;

/// One accessibility node of a frame: its label, bounds and numeric value.
struct Node {
    label: String,
    bounds: Rect,
    value: Option<f64>,
}

struct Harness {
    ctx: egui::Context,
    app: App,
    /// Input time in seconds: one 60 Hz frame per call, so click timing is deterministic.
    time: f64,
    /// Declared last: the backend stops before the project directory is removed.
    directory: TemporaryDirectory,
}

impl Harness {
    fn new() -> Self {
        let ctx = egui::Context::default();
        ctx.enable_accesskit();
        theme::install_fonts(&ctx);
        let app = App::new(ctx.clone(), PathBuf::new());
        Self {
            ctx,
            app,
            time: 0.0,
            directory: TemporaryDirectory::new("t20-ui").expect("a temporary project directory"),
        }
    }

    /// One frame of the whole app, after taking the session's replies.
    fn frame(&mut self, events: Vec<Event>) -> egui::FullOutput {
        self.app.poll(&self.ctx);
        self.time += 1.0 / 60.0;
        let app = &mut self.app;
        self.ctx.run_ui(
            egui::RawInput {
                time: Some(self.time),
                screen_rect: Some(Rect::from_min_size(Pos2::ZERO, SCREEN.into())),
                events,
                ..Default::default()
            },
            |ui| app.surface(ui),
        )
    }

    /// Draw frames until `done` holds (the session answers on its own thread).
    fn wait(&mut self, what: &str, done: impl Fn(&App) -> bool) -> egui::FullOutput {
        let deadline = Instant::now() + Duration::from_secs(10);
        loop {
            let output = self.frame(Vec::new());
            if done(&self.app) {
                return output;
            }
            assert!(
                Instant::now() < deadline,
                "timed out waiting for {what}; status: {}; session: {}",
                self.app.status,
                self.app.view.message
            );
            std::thread::sleep(Duration::from_millis(10));
        }
    }

    /// Let a second pass, so the next clicks do not extend an earlier click count.
    fn rest(&mut self) {
        self.time += 1.0;
    }

    fn idle(&mut self) -> egui::FullOutput {
        self.wait("the session to finish", |app| app.busy_since.is_none())
    }

    fn open(&mut self, path: &std::path::Path) {
        self.app.send(Action::Open(path.to_path_buf()));
        self.wait("the project to open", |app| {
            app.busy_since.is_none() && app.view.project_open
        });
        assert_eq!(self.app.view.path.as_deref(), Some(path));
    }

    fn cursor(&self) -> usize {
        self.app.view.edit_history.cursor
    }

    fn labels(&self) -> Vec<&'static str> {
        let history = &self.app.view.edit_history;
        history.labels[..history.cursor].to_vec()
    }

    /// The node whose label satisfies `matches` in the frame `output`.
    fn node(output: &egui::FullOutput, matches: impl Fn(&str) -> bool) -> Option<Node> {
        let tree = output.platform_output.accesskit_update.as_ref()?;
        tree.nodes.iter().find_map(|(_, node)| {
            let label = node.label()?;
            let bounds = node.bounds()?;
            matches(label).then(|| Node {
                label: label.to_string(),
                bounds: Rect::from_min_max(
                    pos2(bounds.x0 as f32, bounds.y0 as f32),
                    pos2(bounds.x1 as f32, bounds.y1 as f32),
                ),
                value: node.numeric_value(),
            })
        })
    }

    /// Draw frames until a node matches; panics with `what` otherwise.
    fn find(&mut self, what: &str, matches: impl Fn(&str) -> bool) -> Node {
        for _ in 0..5 {
            let output = self.frame(Vec::new());
            if let Some(node) = Self::node(&output, &matches) {
                return node;
            }
        }
        panic!("no accessible node for {what}");
    }
}

fn button(pos: Pos2, pressed: bool) -> Event {
    Event::PointerButton {
        pos,
        button: PointerButton::Primary,
        pressed,
        modifiers: Modifiers::NONE,
    }
}

fn key(key: Key) -> Event {
    Event::Key {
        key,
        physical_key: None,
        pressed: true,
        repeat: false,
        modifiers: Modifiers::NONE,
    }
}

/// Painted text of a frame.
fn texts(output: &egui::FullOutput) -> Vec<String> {
    fn walk(shape: &egui::Shape, found: &mut Vec<String>) {
        match shape {
            egui::Shape::Text(text) => found.push(text.galley.text().to_owned()),
            egui::Shape::Vec(shapes) => shapes.iter().for_each(|s| walk(s, found)),
            _ => {}
        }
    }
    let mut found = Vec::new();
    for clipped in &output.shapes {
        walk(&clipped.shape, &mut found);
    }
    found
}

/// 16-bit PCM WAV bytes of a 220 Hz tone at `RATE`. Without `finished`, the RIFF and data
/// sizes are left zero, as a recording that was never finalized leaves them (T14 R8).
fn wav(frames: u32, finished: bool) -> Vec<u8> {
    let data = frames * 2;
    let size = |value: u32| if finished { value } else { 0 };
    let mut bytes = Vec::new();
    bytes.extend_from_slice(b"RIFF");
    bytes.extend_from_slice(&size(36 + data).to_le_bytes());
    bytes.extend_from_slice(b"WAVEfmt ");
    bytes.extend_from_slice(&16u32.to_le_bytes());
    bytes.extend_from_slice(&1u16.to_le_bytes()); // PCM
    bytes.extend_from_slice(&1u16.to_le_bytes()); // mono
    bytes.extend_from_slice(&RATE.to_le_bytes());
    bytes.extend_from_slice(&(RATE * 2).to_le_bytes());
    bytes.extend_from_slice(&2u16.to_le_bytes());
    bytes.extend_from_slice(&16u16.to_le_bytes());
    bytes.extend_from_slice(b"data");
    bytes.extend_from_slice(&size(data).to_le_bytes());
    for frame in 0..frames {
        let phase = frame as f32 * 220.0 / RATE as f32 * std::f32::consts::TAU;
        let sample = (phase.sin() * 0.6 * f32::from(i16::MAX)) as i16;
        bytes.extend_from_slice(&sample.to_le_bytes());
    }
    bytes
}

/// A mono audio track "Vox" with ID 1.
fn vox() -> clef_model::project::Track {
    clef_model::project::Track {
        colour: Some(clef_model::project::TRACK_COLOURS[4]),
        id: 1,
        name: "Vox".into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        midi_input: Default::default(),
        record_mode: Default::default(),
        take_lanes: Default::default(),
        mix: Default::default(),
        inserts: Vec::new(),
        kind: TrackKind::Audio(AudioTrack {
            format: ChannelFormat::Mono,
            ..Default::default()
        }),
        output: None,
        sends: Vec::new(),
        state: Default::default(),
    }
}

/// Save `project` as the package `name` in the harness directory.
fn package(harness: &Harness, name: &str, project: &Project) -> PathBuf {
    let path = harness.directory.0.join(name);
    project
        .save_package(&path, false, None)
        .expect("the fixture package saves");
    std::fs::create_dir_all(path.join(PACKAGE_AUDIO)).unwrap();
    path
}

/// M13 (T05) pointer part: drags on the arrangement's Loop locator band resize, draw and move
/// the loop range. Each gesture previews on the band while the pointer moves, sends nothing
/// until release, and reaches the session as one Loop edit with beat-snapped ticks.
#[test]
fn t20_m13_pointer_loop_locator_drags_reach_the_session_as_one_edit_each() {
    let mut harness = Harness::new();
    harness.app.send(Action::New);
    harness.wait("a new project", |app| {
        app.busy_since.is_none() && app.view.project_open
    });
    let view = harness.app.view.project.arrangement_view;
    let timeline = harness.app.view.project.timeline.clone();
    assert_eq!(timeline.loop_range, [0, 16 * QUARTER], "default loop range");
    assert!(!timeline.looping);
    let band = harness
        .find("the Loop locator band", |label| label == "Loop locators")
        .bounds;
    let zoom = view.zoom_milli as f32 / 1_000.0;
    // The band's x of a (fractional) beat at the arrangement's zoom and scroll.
    let x = |beats: f32| band.left() + (beats * QUARTER as f32 - view.offset as f32) * zoom / 960.0;
    assert!(
        x(16.0) + 8.0 < band.right(),
        "the default loop end is on screen"
    );
    let y = band.center().y;
    // The locator lines the band paints (2-point verticals in the band, accent while off).
    let locators = |output: &egui::FullOutput| -> Vec<f32> {
        let mut found: Vec<f32> = output
            .shapes
            .iter()
            .filter_map(|clipped| match &clipped.shape {
                egui::Shape::LineSegment { points, stroke }
                    if stroke.width == 2.0
                        && stroke.color == theme::ACCENT
                        && points[0].x == points[1].x
                        && band.y_range().contains(points[0].y.max(points[1].y) - 0.5) =>
                {
                    Some(points[0].x)
                }
                _ => None,
            })
            .collect();
        found.sort_by(f32::total_cmp);
        found.dedup();
        found
    };
    let close = |shown: Vec<f32>, expected: [f32; 2]| {
        shown.len() == 2
            && (shown[0] - expected[0]).abs() < 0.6
            && (shown[1] - expected[1]).abs() < 0.6
    };
    // (gesture, press, pointer path, expected range in ticks).
    let gestures: [(&str, f32, [f32; 2], [u64; 2]); 4] = [
        // The right locator, released near beat 8 (8.3 snaps to 8).
        ("resize right", 16.0, [12.0, 8.3], [0, 8 * QUARTER]),
        // The left locator, released near beat 2 (2.2 snaps to 2).
        ("resize left", 0.0, [1.0, 2.2], [2 * QUARTER, 8 * QUARTER]),
        // A press outside the range draws a new one from beat 10 to beat 14.
        ("draw", 10.1, [12.0, 13.7], [10 * QUARTER, 14 * QUARTER]),
        // A press inside the range moves it by the pointer's two beats.
        ("move", 11.0, [12.0, 13.0], [12 * QUARTER, 16 * QUARTER]),
    ];
    for (step, (name, press, path, expected)) in gestures.into_iter().enumerate() {
        let before = harness.cursor();
        // At the view's start the track-column divider (6 points centred on the lanes' left
        // edge) overlaps the band; the left locator's 5-point target is reached past it.
        let from = pos2(x(press) + if press == 0.0 { 4.0 } else { 0.0 }, y);
        harness.frame(vec![Event::PointerMoved(from)]);
        harness.frame(vec![button(from, true)]);
        let mut preview = Vec::new();
        for beats in path {
            let output = harness.frame(vec![Event::PointerMoved(pos2(x(beats), y))]);
            preview = locators(&output);
            assert_eq!(
                harness.app.actions_in_flight, 0,
                "{name}: nothing is sent while the pointer moves"
            );
        }
        let shown = [x(expected[0] as f32 / 960.0), x(expected[1] as f32 / 960.0)];
        assert!(
            close(preview.clone(), shown),
            "{name}: the band previews the snapped range {shown:?}, painted {preview:?}"
        );
        harness.frame(vec![button(pos2(x(path[1]), y), false)]);
        assert_eq!(
            harness.app.actions_in_flight, 1,
            "{name}: the release sends one edit"
        );
        let output = harness.idle();
        assert_eq!(
            harness.app.view.project.timeline.loop_range, expected,
            "{name}: session loop range"
        );
        assert_eq!(
            harness.cursor(),
            before + 1,
            "{name}: one undo step ({:?})",
            harness.labels()
        );
        assert_eq!(harness.cursor(), step + 1);
        let painted = locators(&output);
        assert!(
            close(painted.clone(), shown),
            "{name}: the band shows the session's range {shown:?}, painted {painted:?}"
        );
    }
    assert!(
        harness
            .labels()
            .iter()
            .all(|label| *label == harness.labels()[0]),
        "every step is the same Loop edit: {:?}",
        harness.labels()
    );
}

/// An audio track whose one part (ID 3) has two takes of `Vox.wav`, with take lanes shown.
fn takes_package(harness: &Harness) -> PathBuf {
    let mut project = Project::default();
    let mut track = vox();
    track.take_lanes.visible = true;
    project.tracks.push(track);
    let frames = 2 * u64::from(RATE);
    let parts = std::sync::Arc::make_mut(&mut project.audio_parts);
    parts.media.push(Media {
        id: 2,
        file: "Vox.wav".into(),
        channels: 1,
        rate: RATE,
        frames,
    });
    let region = Region {
        media: 2,
        offset: 0,
        at: 0,
        frames,
        gain: 0,
        fade_in: Fade::NONE,
        fade_out: Fade::NONE,
    };
    let take = || Take {
        regions: vec![region.clone()],
        slip: 0,
    };
    parts.tracks.insert(
        1,
        vec![AudioPart {
            id: 3,
            media: 2,
            start: 0,
            offset: 0,
            frames,
            takes: Some(Box::new(Takes::new(vec![take(), take()], 0))),
            ..Default::default()
        }],
    );
    project.next_id = 4;
    let path = package(harness, "Takes.clef", &project);
    std::fs::write(
        path.join(PACKAGE_AUDIO).join("Vox.wav"),
        wav(RATE * 2, true),
    )
    .unwrap();
    path
}

/// M68 (T27): dragging a take gain slider and a fade handle previews while the pointer moves
/// and commits exactly one undo step on release; renaming a take lane through its header
/// keeps the lanes valid (blank names fall back, long names are clamped), and the edited
/// project, with its shown take lanes, still passes the validation every save and autosave
/// checkpoint runs.
#[test]
fn t20_m68_take_gain_and_fade_drags_preview_then_commit_one_edit() {
    let mut harness = Harness::new();
    let path = takes_package(&harness);
    harness.open(&path);
    assert!(harness.app.view.project.tracks[0].take_lanes.visible);
    let start = harness.cursor();

    // The take gain slider: the travel follows the pointer; the value shows while dragging.
    let slider = harness.find("take 1 gain slider", |label| {
        label.starts_with("Vox take 1 gain")
    });
    assert_eq!(slider.value, Some(0.0));
    let from = slider.bounds.center();
    // -6 dB on the -30…+12 dB travel.
    let to = pos2(
        slider.bounds.left() + slider.bounds.width() * 24.0 / 42.0,
        from.y,
    );
    harness.frame(vec![Event::PointerMoved(from)]);
    harness.frame(vec![button(from, true)]);
    harness.frame(vec![Event::PointerMoved(pos2(from.x - 4.0, from.y))]);
    let output = harness.frame(vec![Event::PointerMoved(to)]);
    let dragged = Harness::node(&output, |label| label.starts_with("Vox take 1 gain"))
        .expect("the slider while dragging");
    let shown = dragged.value.expect("a slider value");
    assert!(
        (shown + 6.0).abs() < 0.11,
        "the slider follows the pointer: {}",
        dragged.label
    );
    let readout = format!("{shown:.1} dB");
    assert!(
        texts(&output).contains(&readout),
        "the header paints the live value {readout}"
    );
    assert_eq!(harness.app.actions_in_flight, 0, "no edit while dragging");
    assert_eq!(harness.cursor(), start);
    assert!(
        harness
            .app
            .view
            .project
            .audio_parts
            .take_gains
            .get(&1)
            .is_none_or(|gains| gains.iter().all(|gain| *gain == 0)),
        "the session's gain is unchanged while dragging"
    );
    harness.frame(vec![button(to, false)]);
    assert_eq!(
        harness.app.actions_in_flight, 1,
        "the release sends one edit"
    );
    harness.idle();
    assert_eq!(harness.cursor(), start + 1, "one undo step");
    let gains = harness.app.view.project.audio_parts.take_gains.get(&1);
    assert_eq!(
        gains.and_then(|gains| gains.first()).copied(),
        Some((shown * 10.0).round() as i16),
        "the session holds the value shown at release"
    );

    // The fade-in handle at the part's top-left corner.
    let part = harness
        .find("the audio part", |label| {
            label.starts_with("Vox, audio part")
        })
        .bounds;
    let from = pos2(part.left() + 7.0, part.top() + 4.0);
    let to = pos2(part.left() + part.width() / 4.0, part.top() + 4.0);
    harness.frame(vec![Event::PointerMoved(from)]);
    harness.frame(vec![button(from, true)]);
    harness.frame(vec![Event::PointerMoved(pos2(from.x + 10.0, from.y))]);
    let output = harness.frame(vec![Event::PointerMoved(to)]);
    let preview = harness.app.audio_parts_ui.preview(1).cloned();
    let Some(clef_model::audio::PartEdit::Fade {
        part: 3,
        out: false,
        frames,
    }) = preview
    else {
        panic!("the lane previews a fade in while the pointer moves: {preview:?}");
    };
    assert!(frames > 0);
    assert!(
        texts(&output)
            .iter()
            .any(|text| text.starts_with("Fade in")),
        "the drag paints its fade readout"
    );
    assert_eq!(harness.app.actions_in_flight, 0, "no edit while dragging");
    assert_eq!(harness.cursor(), start + 1);
    let session_part = |harness: &Harness| harness.app.view.project.audio_parts.parts(1)[0].clone();
    assert_eq!(session_part(&harness).fade_in.frames, 0);
    harness.frame(vec![button(to, false)]);
    assert_eq!(
        harness.app.actions_in_flight, 1,
        "the release sends one edit"
    );
    assert!(harness.app.audio_parts_ui.preview(1).is_none());
    harness.idle();
    assert_eq!(harness.cursor(), start + 2, "one undo step");
    assert!(
        session_part(&harness).fade_in.frames > 0,
        "the session holds the fade"
    );

    // Take lane names: double-click the name, replace it, Return.
    let rename = |harness: &mut Harness, current: &str, typed: &str| {
        let name = harness
            .find("the take 1 name", |label| {
                label == format!("Rename {current}")
            })
            .bounds;
        let at = name.center();
        harness.rest();
        harness.frame(vec![Event::PointerMoved(at)]);
        harness.frame(vec![button(at, true), button(at, false)]);
        harness.frame(vec![button(at, true), button(at, false)]);
        harness.frame(Vec::new());
        let mut events = vec![key(Key::End)];
        events.extend((0..current.chars().count()).map(|_| key(Key::Backspace)));
        harness.frame(events);
        harness.frame(vec![Event::Text(typed.into())]);
        harness.frame(vec![key(Key::Enter)]);
        harness.idle();
        assert!(
            harness.app.view.message.is_empty() || !harness.app.view.message.contains("invalid"),
            "the session accepted the lanes: {}",
            harness.app.view.message
        );
    };
    rename(&mut harness, "Take 1", "Lead");
    let lanes = |harness: &Harness| harness.app.view.project.tracks[0].take_lanes.clone();
    assert_eq!(lanes(&harness).name(0), "Lead");
    // A blank name is not stored: the lane falls back to its default name.
    rename(&mut harness, "Lead", "   ");
    assert_eq!(lanes(&harness).lane(0).and_then(|l| l.name.clone()), None);
    assert_eq!(lanes(&harness).name(0), "Take 1");
    // A name past the 256-character limit is clamped, not refused.
    rename(&mut harness, "Take 1", &"x".repeat(300));
    assert_eq!(lanes(&harness).name(0), "x".repeat(256));
    lanes(&harness).validate().expect("valid take lanes");
    assert!(harness.app.view.dirty);

    // Save checks the whole project the way an autosave checkpoint does.
    let ctx = harness.ctx.clone();
    harness.app.dispatch(Command::Save, &ctx);
    harness.idle();
    assert!(
        !harness.app.view.dirty,
        "the project with shown take lanes saves: {}",
        harness.app.view.message
    );
    assert!(
        !harness.app.view.history_message.contains("Autosave failed"),
        "{}",
        harness.app.view.history_message
    );
    let saved = Project::read(&path).expect("the saved package reads back and validates");
    assert_eq!(saved.tracks[0].take_lanes, lanes(&harness));
    assert_eq!(saved.audio_parts, harness.app.view.project.audio_parts);
}

/// M59 (T14.8) arranged waveform: a recording interrupted by a forced quit is offered when
/// the package opens; Recover in that notice adds the part where it was recorded, and the
/// arrangement draws the recovered part with its waveform, not a pending or missing part.
#[test]
fn t20_m59_a_recovered_recording_is_arranged_with_its_waveform() {
    let mut harness = Harness::new();
    let mut project = Project::default();
    project.tracks.push(vox());
    project.next_id = 2;
    let path = package(&harness, "Interrupted.clef", &project);
    // What a forced quit leaves: the unfinished file and its sidecar, from 1 s into the song.
    let audio = path.join(PACKAGE_AUDIO);
    std::fs::write(audio.join(".recording-1-1.wav"), wav(RATE * 2, false)).unwrap();
    std::fs::write(
        audio.join(".recording-1-1.json"),
        format!(r#"{{"track":1,"file":"Vox 01.wav","channels":1,"rate":{RATE},"start":{RATE}}}"#),
    )
    .unwrap();
    harness.open(&path);
    assert_eq!(harness.app.view.interrupted.len(), 1, "the notice lists it");
    let recover = harness
        .find("the Recover button", |label| label.starts_with("Recover"))
        .bounds
        .center();
    harness.frame(vec![Event::PointerMoved(recover)]);
    harness.frame(vec![button(recover, true)]);
    harness.frame(vec![button(recover, false)]);
    harness.idle();
    assert!(harness.app.view.interrupted.is_empty());
    assert_eq!(harness.labels(), ["Recover Recording"]);
    let parts = harness.app.view.project.audio_parts.clone();
    let [part] = parts.parts(1) else {
        panic!("one recovered part: {parts:?}");
    };
    assert_eq!(
        (part.start, part.frames),
        (2 * QUARTER, 2 * u64::from(RATE))
    );
    assert!(path.join(PACKAGE_AUDIO).join("Vox 01.wav").is_file());

    // The peaks load off the UI thread; the part reads "waveform pending" until they arrive.
    let deadline = Instant::now() + Duration::from_secs(10);
    let (node, output) = loop {
        let output = harness.frame(Vec::new());
        if let Some(node) = Harness::node(&output, |label| label.starts_with("Vox, audio part"))
            && !node.label.contains("pending")
        {
            break (node, output);
        }
        assert!(Instant::now() < deadline, "the waveform never loaded");
        std::thread::sleep(Duration::from_millis(10));
    };
    assert!(
        !node.label.contains("not found") && !node.label.contains("unavailable"),
        "{}",
        node.label
    );
    let area = node.bounds;
    // The recovered part spans beats 2 to 6 at the arrangement's zoom.
    let zoom = harness.app.view.project.arrangement_view.zoom_milli as f32 / 1_000.0;
    assert!(
        (area.width() - 4.0 * zoom).abs() < 1.0,
        "part width {}",
        area.width()
    );
    // The waveform: a mesh across the part whose envelope has real height.
    fn meshes(shape: &egui::Shape, found: &mut Vec<std::sync::Arc<egui::Mesh>>) {
        match shape {
            egui::Shape::Mesh(mesh) => found.push(mesh.clone()),
            egui::Shape::Vec(shapes) => shapes.iter().for_each(|s| meshes(s, found)),
            _ => {}
        }
    }
    let mut found = Vec::new();
    for clipped in &output.shapes {
        if clipped.clip_rect.intersects(area) {
            meshes(&clipped.shape, &mut found);
        }
    }
    let waveform = found
        .iter()
        .filter(|mesh| {
            mesh.vertices
                .iter()
                .all(|v| area.expand(1.0).contains(v.pos))
        })
        .max_by_key(|mesh| mesh.vertices.len())
        .expect("a waveform mesh inside the recovered part");
    let xs = waveform.vertices.iter().map(|v| v.pos.x);
    let (left, right) = xs.fold((f32::MAX, f32::MIN), |(l, r), x| (l.min(x), r.max(x)));
    assert!(
        left - area.left() < 2.0 && area.right() - right < 2.0,
        "the waveform spans the part: {left}..{right} in {area:?}"
    );
    let tallest = waveform
        .vertices
        .chunks(2)
        .map(|pair| (pair[1].pos.y - pair[0].pos.y).abs())
        .fold(0.0, f32::max);
    assert!(
        tallest > area.height() / 4.0,
        "the tone draws a tall envelope, not a flat line: {tallest} of {}",
        area.height()
    );
}
