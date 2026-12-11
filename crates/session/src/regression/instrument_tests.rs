//! T20 regression scenarios (instrument): T35 offline templates and instrument bypass.
//!
//! The deterministic latency fixture instrument writes one `[0.25; 2]` impulse per note-on. Its
//! raw component state is a little-endian `u32` latency of 0 or 257 samples. Every track here is
//! panned hard so its impulse reaches one channel at unity. At 48 kHz and 120 BPM one tick is 25
//! frames. In this instrument-only graph without inserts, Play issued right after the manual
//! engine starts reaches the output 768 frames after the first played frame, plus the largest
//! compensated instrument latency (the T20 reference session, with inserts and an audio track,
//! measures 1280). Every compared pass starts on a freshly started engine; workers persist
//! across the restart.
use super::*;
use clef_model::midi::{Event, Message};
use clef_model::project::Track as ProjectTrack;
use std::collections::BTreeSet;

const RATE: u32 = 48000;
const PARTITION: usize = 73;
const LEAD: usize = 768;
const FRAMES_PER_TICK: usize = 25;
const IMPULSE: f32 = 0.25;
const LATENCY: usize = 257;

fn executable() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../../target/debug/clef")
}

fn fixture_instrument() -> Plugin {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    Plugin {
        path: root
            .join("validation-output/fixtures/ClefLatencyVST3.vst3")
            .canonicalize()
            .expect("build and bundle ClefLatencyVST3 first; see scripts/t20_regression.py"),
        id: "5445535453594E5453494E4700000001".into(),
        name: "Clef Latency".into(),
        format: "VST3".into(),
    }
}

/// An instrument track with the fixture, a raw legacy latency state and notes at `ticks`.
fn instrument_track(
    project: &mut Project,
    id: u64,
    pan: i16,
    latency: u32,
    offline: bool,
    ticks: &[u64],
) {
    let mut track = ProjectTrack {
        id,
        name: format!("Instrument {id}"),
        plugin: Some(fixture_instrument()),
        colour: None,
        instrument_bypassed: false,
        instrument_offline: offline,
        midi_input: Default::default(),
        record_mode: Default::default(),
        kind: TrackKind::Instrument,
        output: None,
        sends: vec![],
        mix: Default::default(),
        automation: Default::default(),
        inserts: vec![],
        take_lanes: Default::default(),
        state: Arc::from(latency.to_le_bytes()),
    };
    track.mix.level.pan = pan;
    project.tracks.push(track);
    let events = ticks
        .iter()
        .map(|&tick| Event {
            tick,
            order: 0,
            message: Message::Note {
                channel: 0,
                key: 60,
                velocity: 100,
                end: tick + 12,
                release: 0,
                release_order: 1,
            },
        })
        .collect();
    Arc::make_mut(&mut project.midi)
        .record(id, Mode::Merge, [0, 960], vec![events], false)
        .unwrap();
}

fn save_fixture(harness: &Harness, project: &Project, name: &str) -> PathBuf {
    let path = harness.root().join(name);
    project.save_package(&path, false, None).unwrap();
    path
}

fn engine_aligned(harness: &Harness) -> bool {
    harness
        .session
        .engine
        .as_ref()
        .is_some_and(|engine| engine.aligned())
}

/// Wait for the load of `id` without advancing the engine, then advance the stopped engine until
/// the graph has realigned to it. The fixture announces a latency change once it has processed
/// one second of audio in realtime mode, so its process time is kept below that.
fn advance_until_ready(harness: &mut Harness, id: u64) {
    harness
        .wait(Duration::from_secs(20), |view| {
            view.state(id).is_some_and(|track| !track.loading)
        })
        .unwrap();
    let deadline = Instant::now() + Duration::from_secs(20);
    while !(harness.session.ready(id) && engine_aligned(harness)) {
        harness.advance(128).unwrap();
        assert!(
            Instant::now() < deadline,
            "instrument {id} not ready and aligned: status {:?}, message {}",
            harness.snapshot().state(id).map(|track| &track.status),
            harness.snapshot().message
        );
    }
}

fn play(harness: &mut Harness, frames: usize) -> Vec<Frame> {
    harness
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    advance_by(harness, frames)
}

fn advance_by(harness: &mut Harness, frames: usize) -> Vec<Frame> {
    let mut audio = Vec::with_capacity(frames);
    while audio.len() < frames {
        audio.extend(
            harness
                .advance(PARTITION.min(frames - audio.len()))
                .unwrap(),
        );
    }
    audio
}

/// One pass from the timeline start on a freshly started engine; existing workers re-attach.
fn render(harness: &mut Harness, frames: usize) -> Vec<Frame> {
    harness.start(RATE).unwrap();
    let audio = play(harness, frames);
    harness.stop().unwrap();
    audio
}

/// Silence with one hard-panned impulse per audible note.
fn impulses(frames: usize, notes: &[(u64, usize)]) -> Vec<Frame> {
    let mut expected = vec![[0.0; 2]; frames];
    for &(frame, channel) in notes {
        expected[frame as usize][channel] += IMPULSE;
    }
    expected
}

/// Every audible frame, so a mismatch shows where each impulse actually landed.
fn nonzero(audio: &[Frame]) -> Vec<(usize, Frame)> {
    audio
        .iter()
        .enumerate()
        .filter(|(_, frame)| frame.iter().any(|sample| *sample != 0.0))
        .map(|(index, frame)| (index, *frame))
        .collect()
}

fn output_frame(tick: u64, latency: usize) -> u64 {
    (LEAD + latency + tick as usize * FRAMES_PER_TICK) as u64
}

fn workers(harness: &Harness) -> BTreeSet<u64> {
    harness.session.runtimes.keys().copied().collect()
}

#[test]
#[ignore = "requires built Clef, bundled latency fixtures, macOS WindowServer and Unix sockets"]
fn offline_template_brings_instruments_online_one_at_a_time_with_exact_audio() {
    const FRAMES: usize = 6000;
    // Notes at ticks 48, 96 and 144; track 3 restores a 257-sample latency state.
    let tracks: [(u64, u32, u64); 3] = [(1, 0, 48), (2, 0, 96), (3, LATENCY as u32, 144)];
    let mut harness = Harness::new(executable()).unwrap();
    let mut project = Project::default();
    for (id, latency, tick) in tracks {
        instrument_track(&mut project, id, -100, latency, true, &[tick]);
    }
    project.next_id = 4;
    let template = save_fixture(&harness, &project, "Offline template.clef");
    let saved_states: Vec<_> = project.tracks.iter().map(|t| t.state.clone()).collect();

    harness.apply(Action::Open(template)).unwrap();
    for (id, ..) in tracks {
        assert_eq!(harness.snapshot().state(id).unwrap().status, "Offline");
    }
    assert!(
        workers(&harness).is_empty(),
        "opening loaded an offline track"
    );
    // Enable Audio and Play (the regression start uses the same preparation and preload path).
    compare_pcm(&vec![[0.0; 2]; FRAMES], &render(&mut harness, FRAMES))
        .expect("an all-offline template plays silence");
    assert!(
        workers(&harness).is_empty(),
        "audio or Play loaded an offline track"
    );

    let mut online = BTreeSet::new();
    for (step, (id, ..)) in tracks.into_iter().enumerate() {
        harness.start(RATE).unwrap();
        assert_eq!(
            workers(&harness),
            online,
            "enabling audio before step {step} loads only online tracks"
        );
        harness.apply(Action::SelectTrack(id, None)).unwrap();
        assert!(
            !workers(&harness).contains(&id),
            "selecting offline track {id} loaded it"
        );
        let cursor = harness.snapshot().edit_history.cursor;
        let epoch = harness.snapshot().project_epoch;
        harness
            .apply(Action::InstrumentOffline {
                epoch,
                id,
                offline: false,
            })
            .unwrap();
        assert_eq!(
            harness.snapshot().edit_history.cursor,
            cursor + 1,
            "Bring Online of track {id} is one history step"
        );
        online.insert(id);
        // Bringing the selected track online loads it from its saved state on the live engine.
        advance_until_ready(&mut harness, id);

        assert_eq!(workers(&harness), online, "workers after step {step}");
        for (other, ..) in tracks {
            let view = harness.snapshot().state(other).unwrap();
            let track = harness
                .snapshot()
                .project
                .tracks
                .iter()
                .find(|track| track.id == other)
                .unwrap();
            if online.contains(&other) {
                assert!(harness.session.ready(other), "track {other} not ready");
                assert_eq!(view.status, "Ready", "track {other} after step {step}");
                assert!(!track.instrument_offline);
            } else {
                assert_eq!(view.status, "Offline", "track {other} after step {step}");
                assert!(track.instrument_offline);
            }
        }
        let states: Vec<_> = harness
            .snapshot()
            .project
            .tracks
            .iter()
            .map(|t| t.state.clone())
            .collect();
        assert_eq!(
            states, saved_states,
            "saved plugin states after step {step}"
        );
        harness.stop().unwrap();

        // The restored 257-sample state of track 3 delays the whole compensated mix.
        let latency = if online.contains(&3) { LATENCY } else { 0 };
        let notes: Vec<_> = tracks
            .iter()
            .filter(|(id, ..)| online.contains(id))
            .map(|&(_, _, tick)| (output_frame(tick, latency), 0))
            .collect();
        let audio = render(&mut harness, FRAMES);
        compare_pcm(&impulses(FRAMES, &notes), &audio).unwrap_or_else(|error| {
            panic!(
                "online tracks {online:?}: {error}; nonzero frames {:?}",
                nonzero(&audio)
            )
        });
        assert_eq!(
            workers(&harness),
            online,
            "workers after the step {step} pass"
        );
    }
    // The worker of track 3 holds the restored 257-sample state, not the fixture default.
    let restored = harness.session.capture_track_state(3).unwrap();
    let default = harness.session.capture_track_state(1).unwrap();
    assert_ne!(
        restored, default,
        "track 3 restored its saved latency state"
    );
}

#[test]
#[ignore = "requires built Clef, bundled latency fixtures, macOS WindowServer and Unix sockets"]
fn instrument_bypass_mutes_its_output_while_the_worker_keeps_processing() {
    use clef_engine::multitrack::TrackStats;

    const FRAMES: usize = 18000;
    // Bypass and its 240-frame ramp land between notes, several render-ahead leads away from
    // the nearest note of the bypassed track, so every impulse is wholly passed or muted.
    const BYPASS_AT: usize = 4000;
    const ENABLE_AT: usize = 10000;
    let bypassed_note = 288; // Heard at 7968 while bypassed.
    let enabled_note = 576; // Heard at 15168 after Enable.
    let other_notes = [96, 384, 480, 624];
    let mut harness = Harness::new(executable()).unwrap();
    let mut project = Project::default();
    instrument_track(
        &mut project,
        1,
        -100,
        0,
        false,
        &[bypassed_note, enabled_note],
    );
    instrument_track(&mut project, 2, 100, 0, false, &other_notes);
    project.next_id = 3;
    let source = save_fixture(&harness, &project, "Bypass.clef");
    harness.apply(Action::Open(source)).unwrap();
    let other: Vec<_> = other_notes
        .iter()
        .map(|&tick| (output_frame(tick, 0), 1))
        .collect();
    let baseline_cursor = harness.snapshot().edit_history.cursor;
    harness.start(RATE).unwrap();
    let request = harness.session.runtimes[&1].request;
    let broker_stats = |harness: &Harness| -> Arc<TrackStats> {
        harness.session.runtimes[&1]
            .broker
            .as_ref()
            .expect("track 1 is attached")
            .stats
            .clone()
    };
    let stats = broker_stats(&harness);
    let processed = |stats: &TrackStats| stats.processed.load(Ordering::Acquire);
    let peak = |stats: &TrackStats| f32::from_bits(stats.peak.load(Ordering::Acquire));
    // The same loaded worker: no new load request, no load in flight, a worker and Ready.
    let same_worker = |harness: &Harness, step: &str| {
        let runtime = &harness.session.runtimes[&1];
        assert_eq!(runtime.request, request, "{step}: track 1 reloaded");
        assert!(!runtime.loading, "{step}: track 1 is loading");
        assert!(
            runtime.instrument.is_some(),
            "{step}: track 1 has no worker"
        );
        assert_eq!(
            harness.snapshot().state(1).unwrap().status,
            "Ready",
            "{step}"
        );
    };

    let mut audio = play(&mut harness, BYPASS_AT);
    assert_eq!(peak(&stats), 0.0, "track 1 has played no note yet");
    let epoch = harness.snapshot().project_epoch;
    harness
        .apply(Action::InstrumentBypass {
            epoch,
            id: 1,
            bypassed: true,
        })
        .unwrap();
    assert!(harness.snapshot().project.tracks[0].instrument_bypassed);
    let blocks = processed(&stats);
    audio.extend(advance_by(&mut harness, ENABLE_AT - BYPASS_AT));
    same_worker(&harness, "bypassed");
    assert!(
        Arc::ptr_eq(&broker_stats(&harness), &stats),
        "bypass re-attached track 1"
    );
    assert!(harness.session.ready(1), "bypassed track 1 not ready");
    assert!(
        processed(&stats) > blocks,
        "bypassed worker stopped processing"
    );
    assert_eq!(
        peak(&stats),
        0.25,
        "bypassed worker rendered its note before the host muted it"
    );
    harness
        .apply(Action::InstrumentBypass {
            epoch,
            id: 1,
            bypassed: false,
        })
        .unwrap();
    audio.extend(advance_by(&mut harness, FRAMES - ENABLE_AT));
    same_worker(&harness, "enabled");
    assert!(
        Arc::ptr_eq(&broker_stats(&harness), &stats),
        "enable re-attached track 1"
    );
    let mut notes = other.clone();
    notes.push((output_frame(enabled_note, 0), 0));
    compare_pcm(&impulses(FRAMES, &notes), &audio)
        .expect("bypass mutes only track 1's note between Bypass and Enable");
    harness.stop().unwrap();

    // Bypass and Enable are one history step each; undo and redo restore the flag and its audio.
    let cursor = harness.snapshot().edit_history.cursor;
    assert_eq!(cursor, baseline_cursor + 2);
    let seek = |harness: &mut Harness, target| {
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory { version, target })
            .unwrap();
    };
    seek(&mut harness, cursor - 1);
    assert!(harness.snapshot().project.tracks[0].instrument_bypassed);
    same_worker(&harness, "undo Enable");
    compare_pcm(&impulses(FRAMES, &other), &render(&mut harness, FRAMES))
        .expect("undo to Bypass silences every note of track 1");
    same_worker(&harness, "bypassed pass");
    seek(&mut harness, cursor - 2);
    assert!(!harness.snapshot().project.tracks[0].instrument_bypassed);
    let mut all = other.clone();
    all.push((output_frame(bypassed_note, 0), 0));
    all.push((output_frame(enabled_note, 0), 0));
    compare_pcm(&impulses(FRAMES, &all), &render(&mut harness, FRAMES))
        .expect("undo before Bypass plays every note of track 1");
    seek(&mut harness, cursor - 1);
    assert!(harness.snapshot().project.tracks[0].instrument_bypassed);
    same_worker(&harness, "redo Bypass");

    // The bypassed flag survives save and reopen; reopening loads the worker and keeps it muted.
    let saved = harness.root().join("Bypassed.clef");
    harness
        .apply(Action::Save {
            path: saved.clone(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    let persisted = Project::read(&saved).unwrap();
    assert!(persisted.tracks[0].instrument_bypassed);
    assert!(!persisted.tracks[0].instrument_offline);
    assert!(!persisted.tracks[1].instrument_bypassed);
    harness.apply(Action::Open(saved)).unwrap();
    assert!(harness.snapshot().project.tracks[0].instrument_bypassed);
    harness.start(RATE).unwrap();
    assert!(
        harness.session.ready(1),
        "reopened bypassed track has a worker"
    );
    let stats = broker_stats(&harness);
    compare_pcm(&impulses(FRAMES, &other), &play(&mut harness, FRAMES))
        .expect("reopened bypassed track stays silent");
    assert_eq!(
        peak(&stats),
        0.25,
        "reopened bypassed worker rendered notes"
    );
    assert_eq!(harness.snapshot().state(1).unwrap().status, "Ready");
    harness.stop().unwrap();
}
