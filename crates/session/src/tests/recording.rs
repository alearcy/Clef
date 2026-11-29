use super::*;

#[test]
#[ignore = "requires built Clef with the VST3 TestSynth and CLAP MIDI test fixtures"]
fn native_t10_delivers_mapped_and_raw_cc_to_isolated_instruments() {
    let (directory, _) = isolated();
    let synth = scan_test_synth(&directory.0)
        .into_iter()
        .find(|plugin| plugin.name == "VST3 Host Test Synth")
        .unwrap();
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let bundle = root.join("validation-output/fixtures/ClefLatencyCLAP.clap");
    let result = directory.0.join("clap-scan.json");
    assert!(
        std::process::Command::new(test_executable())
            .arg("scan-bundle")
            .arg(bundle)
            .arg(&result)
            .status()
            .unwrap()
            .success()
    );
    let clap: Vec<Plugin> = serde_json::from_slice(&std::fs::read(result).unwrap()).unwrap();
    let render = |plugin: &Plugin, cc, value| {
        let mut instrument =
            Instrument::load_selected(&test_executable(), &plugin.path, &plugin.id, 48_000, None)
                .unwrap();
        instrument.start(true).unwrap();
        let position = clef_engine::sequence::START;
        let control = protocol::Midi {
            offset: 0,
            bytes: [0xb0, cc, value],
        };
        let attack = protocol::Midi {
            offset: 5,
            bytes: [0x90, 60, 100],
        };
        let mut frames = instrument
            .process(position, &[control, attack], 128)
            .unwrap()
            .0;
        for block in 1..64 {
            frames.extend(
                instrument
                    .process(position + 128 * block, &[], 128)
                    .unwrap()
                    .0,
            );
        }
        frames
    };
    let low = render(&synth, 74, 5);
    let high = render(&synth, 74, 120);
    let difference = low
        .iter()
        .zip(&high)
        .map(|(a, b)| (a[0] - b[0]).abs())
        .fold(0.0_f32, f32::max);
    assert!(difference > 0.001, "VST3 CC74 difference: {difference}");
    assert!((render(&clap[0], 11, 127)[5][0] - 0.25).abs() < 0.0001);
    assert_eq!(render(&clap[0], 11, 0)[5][0], 0.0);
}
#[test]
#[ignore = "requires rebuilt Clef and TestSynth, a CoreAudio output and CoreMIDI virtual source"]
fn native_t06_records_routes_reopens_and_plays_an_instrument_clip() {
    use midir::os::unix::VirtualOutput;
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let name = format!("Clef T06 fixture {}", std::process::id());
    let mut source = midir::MidiOutput::new(&name)
        .unwrap()
        .create_virtual(&name)
        .unwrap();
    let devices = Devices::enumerate().unwrap();
    let midi = devices
        .midi
        .iter()
        .find(|(_, label)| label == &name)
        .unwrap()
        .0
        .clone();
    let mut settings = saved_output(root);
    settings.midi = midi;
    devices.validate(&settings).unwrap();
    session.view.project.audio = Some(settings);

    let synth = scan_test_synth(&directory.0)
        .into_iter()
        .find(|plugin| plugin.name == "VST3 Host Test Synth")
        .unwrap();
    for _ in 0..2 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    for track in &mut session.view.project.tracks {
        track.plugin = Some(synth.clone());
    }
    fn wait(session: &mut Session, condition: impl Fn(&Session) -> bool) {
        let deadline = Instant::now() + Duration::from_secs(8);
        loop {
            session.poll();
            if condition(session) {
                return;
            }
            assert!(Instant::now() < deadline, "{}", session.view.message);
            std::thread::sleep(Duration::from_millis(5));
        }
    }
    session.apply(Action::SelectTrack(1, None)).unwrap();
    session.start_audio().unwrap();
    wait(&mut session, |s| s.ready(1));
    session.apply(Action::Editor(1, true)).unwrap();
    wait(&mut session, |s| s.view.editor);
    session
        .apply(Action::Transport(TransportAction::Arm(2)))
        .unwrap();
    wait(&mut session, |s| s.ready(2));
    assert_eq!(session.view.selected, Some(1));
    assert_eq!(session.live_target(), Some(2));
    session
        .apply(Action::Transport(TransportAction::ToggleCountIn))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    wait(&mut session, |s| {
        s.view.transport.phase == TransportPhase::CountingIn
    });
    source.send(&[0x90, 55, 64]).unwrap();
    source.send(&[0x80, 55, 0]).unwrap();
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    wait(&mut session, |s| !s.view.recording);
    assert!(session.view.project.midi.clips(2).is_empty());
    session
        .apply(Action::Transport(TransportAction::ToggleCountIn))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::SetRecordMode(
            Mode::NewTake,
        )))
        .unwrap();
    session
        .apply(Action::Transport(TransportAction::SetLoopRange([0, 960])))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::ToggleLoop))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    wait(&mut session, |s| s.view.recording_region.is_some());
    session.last_checkpoint = Instant::now() - AUTOSAVE_INTERVAL;
    session.poll_autosave(Instant::now());
    assert!(session.checkpoint.is_some());
    source.send(&[0xb0, 1, 42]).unwrap();
    source.send(&[0x90, 60, 64]).unwrap();
    wait(&mut session, |s| {
        s.view.recording_notes.as_ref().is_some_and(|notes| {
            notes
                .current
                .iter()
                .any(|note| note.key == 60 && note.end.is_none())
        })
    });
    std::thread::sleep(Duration::from_millis(100));
    source.send(&[0x80, 60, 19]).unwrap();
    wait(&mut session, |s| {
        s.view.recording_notes.as_ref().is_some_and(|notes| {
            notes
                .current
                .iter()
                .any(|note| note.key == 60 && note.end.is_some_and(|end| end > note.start))
        })
    });
    wait(&mut session, |s| {
        s.view.recording_notes.as_ref().is_some_and(|notes| {
            notes.current.is_empty() && notes.previous.iter().any(|note| note.key == 60)
        })
    });
    source.send(&[0x90, 65, 62]).unwrap();
    wait(&mut session, |s| {
        s.view.recording_notes.as_ref().is_some_and(|notes| {
            notes
                .current
                .iter()
                .any(|note| note.key == 65 && note.end.is_none())
                && notes.previous.iter().any(|note| note.key == 60)
        })
    });
    std::thread::sleep(Duration::from_millis(60));
    source.send(&[0x80, 65, 23]).unwrap();
    wait(&mut session, |s| {
        s.view.recording_notes.as_ref().is_some_and(|notes| {
            notes
                .current
                .iter()
                .any(|note| note.key == 65 && note.end.is_some())
                && notes.previous.iter().any(|note| note.key == 60)
        })
    });
    std::thread::sleep(Duration::from_millis(50));
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    wait(&mut session, |s| !s.view.recording);
    assert!(session.view.recording_notes.is_none());
    assert!(session.checkpoint_take);
    assert!(session.view.editor && session.view.active);
    session.finish_checkpoint();
    session.poll_autosave(Instant::now());
    session.finish_checkpoint();
    assert_eq!(
        session.journal.as_ref().unwrap().recover().unwrap().midi,
        session.view.project.midi
    );
    let clips = session.view.project.midi.clips(2);
    assert_eq!(clips.len(), 1, "{}", session.view.message);
    assert_eq!(clips[0].takes.len(), 2);
    assert!(clips[0].takes[0].events.iter().any(|event| matches!(
        event.message,
        clef_model::midi::Message::Note {
            key: 60,
            velocity: 64,
            release: 19,
            ..
        }
    )));
    assert!(clips[0].active_events().any(|event| matches!(
        event.message,
        clef_model::midi::Message::Note {
            key: 65,
            release: 23,
            ..
        }
    )));
    assert!(session.view.project.midi.clips(1).is_empty());
    let recorded = session.view.project.midi.clips(2).to_vec();
    let recorded_revision = session.view.edit_history.cursor;
    assert_eq!(
        session.view.edit_history.labels[recorded_revision - 1],
        "Record MIDI"
    );
    seek(&mut session, recorded_revision - 1).unwrap();
    assert!(session.view.project.midi.clips(2).is_empty());
    seek(&mut session, recorded_revision).unwrap();
    assert_eq!(session.view.project.midi.clips(2), recorded);
    let received = |s: &Session, id| {
        s.runtimes[&id]
            .broker
            .as_ref()
            .unwrap()
            .stats
            .midi_received
            .load(Ordering::Relaxed)
    };
    assert_eq!(received(&session, 1), 0);
    assert!(received(&session, 2) >= 3);
    session
        .apply(Action::Transport(TransportAction::Arm(2)))
        .unwrap();
    source.send(&[0x90, 62, 64]).unwrap();
    wait(&mut session, |s| received(s, 1) > 0);
    source.send(&[0x80, 62, 0]).unwrap();

    let path = directory.0.join("Recorded.clef");
    let expected = session.view.project.midi.clone();
    save(&mut session, path.clone(), false, false).unwrap();
    session.apply(Action::Open(path)).unwrap();
    assert_eq!(session.view.project.midi, expected);
    assert!(!session.view.active);
    assert_eq!(session.view.armed, None);
    session.start_audio().unwrap();
    session
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let stats = |s: &Session| {
        s.runtimes
            .get(&2)?
            .broker
            .as_ref()
            .map(|broker| broker.stats.clone())
    };
    wait(&mut session, |s| {
        stats(s).is_some_and(|stats| {
            stats.playback_blocks.load(Ordering::Relaxed) >= 2
                && f32::from_bits(stats.peak.load(Ordering::Relaxed)) > 0.00001
        })
    });
    let stats = stats(&session).unwrap();
    assert_eq!(stats.midi_received.load(Ordering::Relaxed), 0);
    assert_eq!(stats.playback_dropped.load(Ordering::Relaxed), 0);
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    wait(&mut session, |s| {
        s.view.transport.phase == TransportPhase::Stopped && !s.view.transport.pending
    });

    // T09: publish edited MIDI to the other live worker and play only its repeated segment.
    let clip = session.view.project.midi.clips(2)[0].id();
    let edit = |session: &mut Session, edit| {
        session.apply(Action::EditClips {
            expected: session.view.project.midi.clone(),
            edit,
        })
    };
    edit(
        &mut session,
        ClipEdit::Move {
            destinations: vec![(clip, 1)],
            delta: 0,
        },
    )
    .unwrap();
    edit(
        &mut session,
        ClipEdit::Resize {
            clip,
            end: 1_920,
            repeat: true,
        },
    )
    .unwrap();
    assert!(session.view.project.midi.clips(2).is_empty());
    assert!(
        session.view.project.midi.clips(1)[0]
            .active_events()
            .any(|event| event.tick >= 960)
    );
    assert!(session.view.project.timeline.looping);
    session
        .apply(Action::Transport(TransportAction::ToggleLoop))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::Locate(960)))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    wait(&mut session, |s| {
        s.runtimes[&1].broker.as_ref().is_some_and(|broker| {
            broker.stats.playback_blocks.load(Ordering::Relaxed) >= 2
                && f32::from_bits(broker.stats.peak.load(Ordering::Relaxed)) > 0.00001
        })
    });
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    wait(&mut session, |s| {
        s.view.transport.phase == TransportPhase::Stopped && !s.view.transport.pending
    });
    seek(&mut session, 0).unwrap();
    assert_eq!(session.view.project.midi.clips(2), expected.clips(2));
    assert!(session.view.project.midi.clips(1).is_empty());
    session
        .apply(Action::Transport(TransportAction::ToggleLoop))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);

    session
        .apply(Action::Transport(TransportAction::Arm(2)))
        .unwrap();
    for mode in [Mode::Merge, Mode::Replace] {
        session
            .apply(Action::Transport(TransportAction::Locate(0)))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::SetRecordMode(mode)))
            .unwrap();
        session
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        wait(&mut session, |s| s.view.recording_region.is_some());
        source.send(&[0x90, 70, 48]).unwrap();
        std::thread::sleep(Duration::from_millis(30));
        source.send(&[0x80, 70, 0]).unwrap();
        wait(&mut session, |s| {
            s.view
                .recording_notes
                .as_ref()
                .is_some_and(|notes| notes.previous.iter().any(|note| note.key == 70))
        });
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        wait(&mut session, |s| !s.view.recording);
    }
    let before_recovery = session.view.project.midi.clone();
    session
        .apply(Action::Transport(TransportAction::ToggleLoop))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::Locate(0)))
        .unwrap();
    wait(&mut session, |s| !s.view.transport.pending);
    session
        .apply(Action::Transport(TransportAction::SetRecordMode(
            Mode::Replace,
        )))
        .unwrap();
    session
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    wait(&mut session, |s| s.view.recording_region.is_some());
    source.send(&[0x90, 67, 62]).unwrap();
    std::thread::sleep(Duration::from_millis(50));
    source.send(&[0x80, 67, 17]).unwrap();
    wait(&mut session, |s| {
        s.recording
            .as_ref()
            .is_some_and(|take| take.input.len() >= 2)
    });
    drop(source);
    session.last_devices = Instant::now() - Duration::from_secs(3);
    wait(&mut session, |s| !s.view.active && !s.view.recording);
    let recovered = &session.view.project.midi.clips(2)[0];
    let original = &before_recovery.clips(2)[0];
    assert_eq!(
        recovered.active_events().collect::<Vec<_>>(),
        original.active_events().collect::<Vec<_>>()
    );
    assert_eq!(
        recovered.takes.len(),
        original.takes.len() + 1,
        "{}",
        session.view.message
    );
    assert!(recovered.takes.last().unwrap().events.iter().any(|event| {
        matches!(
            event.message,
            clef_model::midi::Message::Note { key: 67, .. }
        )
    }));
    assert!(session.view.message.contains("Recording interrupted"));
    session.stop().unwrap();
}
