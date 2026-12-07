//! T52: one record pass, one undo step.
use super::*;
use clef_engine::take::{Outcome, Recorded, Segment, Stopped};

const RATE: u32 = 48_000;

/// A new project with an instrument track and a mono audio track; returns their IDs.
fn instrument_and_audio(session: &mut Session) -> (u64, u64) {
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session
        .apply(Action::AddAudioTracks {
            count: 1,
            name: "Mic".into(),
            format: clef_model::project::ChannelFormat::Mono,
            next_free: false,
        })
        .unwrap();
    let tracks = &session.view.project.tracks;
    (tracks[0].id, tracks[1].id)
}

/// A MIDI capture into `target` that is still running: the pass is not finished.
fn running_capture(session: &Session, target: u64) -> Capture {
    Capture {
        targets: vec![CaptureTarget {
            id: target,
            mode: Mode::Merge,
            baseline: std::array::from_fn(|_| [0; 3]),
            preview_key: None,
            preview: None,
        }],
        map: SampleMap::new(&session.view.project.timeline, RATE).unwrap(),
        input: Vec::new(),
        window: None,
        interruption: None,
        stopping: true,
    }
}

/// The MIDI capture of the pass finishes as `finish_recording` ends it: its notes, if any, are
/// placed on `track` and held for the pass, which is then committed if nothing else runs.
fn finish_midi(session: &mut Session, track: u64, notes: bool) -> Option<bool> {
    session.recording = None;
    if notes {
        let mut candidate = (*session.view.project.midi).clone();
        candidate
            .record(
                track,
                Mode::Merge,
                [0, 960],
                vec![vec![note(100, 200, 60)]],
                false,
            )
            .unwrap();
        session.record_pass.midi = ClipChange::new(
            track,
            session.view.project.midi.clips(track),
            candidate.clips(track),
        )
        .into_iter()
        .collect();
        session.view.project.midi = Arc::new(candidate);
    }
    session.commit_record_pass()
}

/// The audio take of `track` finishes with `frames` written, or stopped early.
fn finish_audio(session: &mut Session, track: u64, frames: u64, stopped: Option<Stopped>) {
    let map = SampleMap::new(&session.view.project.timeline, RATE).unwrap();
    let outcome = Outcome {
        tracks: (frames > 0)
            .then(|| Recorded {
                track,
                file: format!("Mic {}.wav", session.view.project.next_id),
                channels: 1,
                frames,
                segments: vec![Segment {
                    pass: 0,
                    song: 0,
                    offset: 0,
                    frames,
                }],
            })
            .into_iter()
            .collect(),
        stopped,
    };
    session
        .finish_audio_take(outcome, &map, RATE, &HashMap::new())
        .unwrap();
}

/// A record pass has started: MIDI is capturing on `keys` and an audio take runs.
fn start_pass(session: &mut Session, keys: u64) {
    session.recording = Some(running_capture(session, keys));
    session.view.recording = true;
}

fn labels(session: &mut Session) -> Vec<&'static str> {
    session.refresh();
    session.view.edit_history.labels.clone()
}

#[test]
fn a_mixed_record_pass_is_one_record_step_undone_and_redone_whole() {
    let (_directory, mut session) = isolated();
    let (keys, mic) = instrument_and_audio(&mut session);
    let before = labels(&mut session);
    let (midi, audio) = (
        session.view.project.midi.clips(keys).to_vec(),
        session.view.project.audio_parts.clone(),
    );

    start_pass(&mut session, keys);
    finish_audio(&mut session, mic, 24_000, None);
    // The audio finished first; the MIDI capture still runs, so nothing is committed.
    assert!(session.view.recording);
    assert!(!session.history_available());
    assert_eq!(labels(&mut session), before);
    assert_eq!(finish_midi(&mut session, keys, true), Some(true));

    assert!(!session.view.recording);
    let after = labels(&mut session);
    assert_eq!(after.len(), before.len() + 1);
    assert_eq!(after.last(), Some(&"Record"));
    let (recorded_midi, recorded_audio) = (
        session.view.project.midi.clips(keys).to_vec(),
        session.view.project.audio_parts.clone(),
    );
    assert_eq!(recorded_midi.len(), 1);
    assert_eq!(recorded_audio.parts(mic).len(), 1);

    // One Undo removes the whole pass; one Redo restores all of it.
    seek(&mut session, before.len()).unwrap();
    assert_eq!(session.view.project.midi.clips(keys), midi);
    assert_eq!(session.view.project.audio_parts, audio);
    seek(&mut session, after.len()).unwrap();
    assert_eq!(session.view.project.midi.clips(keys), recorded_midi);
    assert_eq!(session.view.project.audio_parts, recorded_audio);
}

#[test]
fn single_kind_passes_keep_their_names() {
    let (_directory, mut session) = isolated();
    let (keys, mic) = instrument_and_audio(&mut session);
    session.view.recording = true;
    finish_audio(&mut session, mic, 24_000, None);
    assert!(!session.view.recording);
    assert_eq!(labels(&mut session).last(), Some(&"Record Audio"));

    start_pass(&mut session, keys);
    assert_eq!(finish_midi(&mut session, keys, true), Some(true));
    assert_eq!(labels(&mut session).last(), Some(&"Record MIDI"));
}

/// R4: a part that failed contributes what it kept; a part that kept nothing leaves the step
/// to the other part's kind; a pass that kept nothing adds no step.
#[test]
fn a_failed_part_of_a_mixed_pass_keeps_what_it_wrote_in_the_one_step() {
    let (_directory, mut session) = isolated();
    let (keys, mic) = instrument_and_audio(&mut session);
    let before = labels(&mut session).len();

    // The disk filled after half a second: the written audio and all the MIDI, one step.
    start_pass(&mut session, keys);
    finish_audio(&mut session, mic, 24_000, Some(Stopped::DiskFull));
    assert!(session.view.take_stopped.is_some(), "the T14 notice stays");
    assert_eq!(labels(&mut session).len(), before);
    finish_midi(&mut session, keys, true);
    let history = labels(&mut session);
    assert_eq!(history.len(), before + 1);
    assert_eq!(history.last(), Some(&"Record"));
    seek(&mut session, before).unwrap();
    assert!(session.view.project.midi.clips(keys).is_empty());
    assert!(session.view.project.audio_parts.parts(mic).is_empty());
    seek(&mut session, before + 1).unwrap();
    assert_eq!(session.view.project.audio_parts.parts(mic).len(), 1);

    // The take failed before writing anything: the MIDI alone.
    session.view.take_stopped = None;
    start_pass(&mut session, keys);
    finish_audio(&mut session, mic, 0, Some(Stopped::Overrun));
    finish_midi(&mut session, keys, true);
    assert_eq!(labels(&mut session).last(), Some(&"Record MIDI"));

    // No MIDI was played: the audio alone.
    start_pass(&mut session, keys);
    finish_audio(&mut session, mic, 24_000, None);
    assert_eq!(finish_midi(&mut session, keys, false), Some(true));
    assert_eq!(labels(&mut session).last(), Some(&"Record Audio"));

    // Neither kept anything: no step, and the recording still ends.
    let count = labels(&mut session).len();
    start_pass(&mut session, keys);
    finish_audio(&mut session, mic, 0, Some(Stopped::DiskFull));
    assert_eq!(finish_midi(&mut session, keys, false), None);
    assert!(!session.view.recording);
    assert_eq!(labels(&mut session).len(), count);
}

/// R3 on a real take: the MIDI capture is done at Stop, the audio take writer is still
/// finishing. The history stays unavailable, with no entry, until the take is committed;
/// then the pass is one `Record` step.
#[test]
fn the_history_waits_for_the_audio_take_of_a_mixed_pass() {
    use clef_model::project::{AudioTrack, ChannelFormat, Monitor};
    let directory = crate::project::TemporaryDirectory::new("t52-pass").unwrap();
    let mut session = Session::test_instance(&directory.0, test_executable(), RATE, 256);
    session
        .set_synthetic_input(clef_engine::input::SyntheticAudio {
            channels: 2,
            signal: Arc::new(|frame, channel| ((frame + channel as u64) % 100) as f32 / 200.0),
        })
        .unwrap();
    let (keys, mic) = instrument_and_audio(&mut session);
    session
        .apply(Action::SetAudioTrack(
            mic,
            AudioTrack {
                format: ChannelFormat::Mono,
                input: Some(0),
                monitor: Monitor::Off,
            },
        ))
        .unwrap();
    save(&mut session, directory.0.join("Pass.clef"), false, false).unwrap();
    let deadline = Instant::now() + Duration::from_secs(10);
    let advance = |session: &mut Session, callbacks: usize, service: bool| {
        for _ in 0..callbacks {
            let driver = session.manual_driver().expect("audio runs");
            driver.lock().unwrap().advance(256).unwrap();
            if service {
                session.service();
            }
            assert!(Instant::now() < deadline, "the driver stalled");
        }
    };
    while session.pending_work().is_some() {
        session.service();
        std::thread::sleep(Duration::from_millis(1));
        assert!(Instant::now() < deadline, "audio did not start");
    }
    session.apply(Action::ArmAudio(mic, true)).unwrap();
    // The input must have delivered audio before a take can start.
    advance(&mut session, 4, true);
    let before = labels(&mut session);
    session
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    // Record waits for latency alignment, which the driver's callbacks deliver.
    while session.engine_waiting().is_some() {
        advance(&mut session, 1, true);
    }
    assert!(
        session.audio_recording.is_some(),
        "{}",
        session.view.message
    );
    advance(&mut session, 40, true);
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    // The Stop reaches the engine; the session has not polled the take since.
    advance(&mut session, 4, false);

    // A MIDI capture of the same pass is done at Stop; the audio take is not committed yet.
    assert_eq!(finish_midi(&mut session, keys, true), None);
    assert!(session.audio_recording.is_some());
    assert!(session.view.recording);
    assert!(!session.history_available());
    assert_eq!(labels(&mut session), before, "no entry yet");
    assert!(seek(&mut session, 0).is_err(), "the history is unavailable");

    while session.view.recording {
        session.service();
        std::thread::sleep(Duration::from_millis(1));
        assert!(Instant::now() < deadline, "the take did not finish");
    }
    let after = labels(&mut session);
    assert_eq!(after.len(), before.len() + 1, "{after:?}");
    assert_eq!(after.last(), Some(&"Record"));
    assert!(session.history_available());
    let recorded = session.view.project.audio_parts.clone();
    assert_eq!(recorded.parts(mic).len(), 1, "the take is placed");
    assert_eq!(session.view.project.midi.clips(keys).len(), 1);

    seek(&mut session, before.len()).unwrap();
    assert!(session.view.project.audio_parts.parts(mic).is_empty());
    assert!(session.view.project.midi.clips(keys).is_empty());
    seek(&mut session, after.len()).unwrap();
    assert_eq!(session.view.project.audio_parts, recorded);
    assert_eq!(session.view.project.midi.clips(keys).len(), 1);
}
