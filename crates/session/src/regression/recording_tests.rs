use super::*;
use clef_model::project::{AudioTrack, ChannelFormat, Monitor};

fn recording_fixture(rate: u32) -> (Harness, clef_engine::input::Synthetic, Vec<u64>, PathBuf) {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    harness.apply(Action::New).unwrap();
    harness
        .apply(Action::AddAudioTracks {
            count: 2,
            name: "Group".into(),
            format: ChannelFormat::Stereo,
            next_free: false,
        })
        .unwrap();
    let tracks: Vec<_> = harness
        .snapshot()
        .project
        .tracks
        .iter()
        .map(|t| t.id)
        .collect();
    for id in &tracks {
        harness
            .apply(Action::SetAudioTrack(
                *id,
                AudioTrack {
                    format: ChannelFormat::Stereo,
                    input: Some(0),
                    monitor: Monitor::Off,
                },
            ))
            .unwrap();
    }
    let path = harness.root().join("Recording.clef");
    harness
        .apply(Action::Save {
            path: path.clone(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    harness.start(rate).unwrap();
    let mut source = harness.synthetic_input(2).unwrap();
    source.write(&[0.0; 256]).unwrap();
    harness.advance(128).unwrap();
    for id in &tracks {
        harness.apply(Action::ArmAudio(*id, true)).unwrap();
    }
    (harness, source, tracks, path)
}

fn feed(harness: &mut Harness, source: &mut clef_engine::input::Synthetic, frames: usize) {
    let mut block = Vec::with_capacity(256);
    for _ in 0..128 {
        block.extend([0.125, -0.25]);
    }
    let mut remaining = frames;
    while remaining > 0 {
        let count = remaining.min(128);
        source.write(&block[..count * 2]).unwrap();
        harness.advance(count).unwrap();
        remaining -= count;
    }
}

#[test]
fn synthetic_group_recording_has_exact_media_waveforms_and_one_undo_step() {
    for rate in [44100, 48000] {
        let (mut harness, mut source, tracks, path) = recording_fixture(rate);
        let before = harness.snapshot().project.audio_parts.clone();
        let cursor = harness.snapshot().edit_history.cursor;
        harness
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        feed(&mut harness, &mut source, 8192);
        harness
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        feed(&mut harness, &mut source, 512);
        harness
            .wait(Duration::from_secs(5), |s| !s.recording)
            .unwrap();
        let parts = harness.snapshot().project.audio_parts.clone();
        assert_eq!(parts.media.len(), 2);
        assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
        for id in &tracks {
            assert_eq!(parts.tracks[id].len(), 1);
        }
        for media in &parts.media {
            assert_eq!(media.frames, 8192);
            assert_eq!(media.rate, rate);
            let mut wav =
                hound::WavReader::open(path.join(project::PACKAGE_AUDIO).join(&media.file))
                    .unwrap();
            assert_eq!(wav.duration(), 8192);
            let samples: Vec<_> = wav.samples::<i32>().map(|s| s.unwrap()).collect();
            for frame in samples.as_chunks::<2>().0 {
                assert_eq!(*frame, [1048576, -2097152]);
            }
            let peaks = crate::load_peaks(&path, &media.file, &AtomicBool::new(false)).unwrap();
            assert_eq!(peaks.frames, 8192);
            assert_eq!(peaks.channels, 2);
            assert!(peaks.levels.iter().all(|level| !level.is_empty()));
        }
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor,
            })
            .unwrap();
        assert_eq!(harness.snapshot().project.audio_parts, before);
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor + 1,
            })
            .unwrap();
        assert_eq!(harness.snapshot().project.audio_parts, parts);
        harness.stop().unwrap();
    }
}

fn render_saved_snapshot(harness: &mut Harness, rate: u32, name: &str) -> Vec<Frame> {
    let path = harness.root().join(format!("{name}.clef"));
    harness
        .apply(Action::Save {
            path: path.clone(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    let mut reader = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    reader.apply(Action::Open(path)).unwrap();
    reader.start(rate).unwrap();
    reader
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let mut audio = Vec::new();
    while audio.len() < 4096 {
        audio.extend(reader.advance(73.min(4096 - audio.len())).unwrap());
    }
    reader.stop().unwrap();
    audio
}

#[test]
fn count_in_loop_punch_and_record_modes_feed_grouped_comp_fades_and_flatten() {
    use clef_model::audio::PartEdit;
    for rate in [44100, 48000] {
        for mode in [Mode::Merge, Mode::Replace, Mode::NewTake] {
            let (mut harness, mut source, tracks, path) = recording_fixture(rate);
            for action in [
                TransportAction::SetCountIn(1),
                TransportAction::SetLoopRange([0, 96]),
                TransportAction::ToggleLoop,
                TransportAction::SetPunchRange([24, 72]),
                TransportAction::TogglePunch,
                TransportAction::SetAudioRecordMode(mode),
            ] {
                harness.apply(Action::Transport(action)).unwrap();
                feed(&mut harness, &mut source, 128);
            }
            let map = SampleMap::new(&harness.snapshot().project.timeline, rate).unwrap();
            let punch = [map.sample_at(24), map.sample_at(72)];
            let expected_frames = 2 * (punch[1] - punch[0]);
            let cursor = harness.snapshot().edit_history.cursor;
            harness
                .apply(Action::Transport(TransportAction::Record))
                .unwrap();
            // One 4/4 count-in at 120 BPM, followed by exactly two 96-tick loop passes.
            feed(
                &mut harness,
                &mut source,
                rate as usize * 2 + rate as usize / 10,
            );
            harness
                .apply(Action::Transport(TransportAction::Stop))
                .unwrap();
            feed(&mut harness, &mut source, 512);
            harness
                .wait(Duration::from_secs(5), |s| !s.recording)
                .unwrap();
            assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
            let recorded = harness.snapshot().project.audio_parts.clone();
            assert_eq!(recorded.media.len(), 2);
            for media in &recorded.media {
                assert_eq!(media.frames, expected_frames, "{rate} {mode:?}");
                let mut wav =
                    hound::WavReader::open(path.join(project::PACKAGE_AUDIO).join(&media.file))
                        .unwrap();
                assert_eq!(u64::from(wav.duration()), expected_frames);
                let samples: Vec<_> = wav.samples::<i32>().map(|s| s.unwrap()).collect();
                for frame in samples.as_chunks::<2>().0 {
                    assert_eq!(*frame, [1048576, -2097152]);
                }
            }
            for id in &tracks {
                let parts = &recorded.tracks[id];
                match mode {
                    Mode::Merge => {
                        assert_eq!(parts.len(), 2);
                        assert_eq!(parts.iter().filter(|p| p.muted).count(), 1);
                    }
                    Mode::Replace => assert_eq!(parts.len(), 1),
                    Mode::NewTake => {
                        assert_eq!(parts.len(), 1);
                        assert_eq!(parts[0].take_count(), 2);
                    }
                }
            }
            if mode == Mode::NewTake {
                let group = recorded.tracks[&tracks[0]][0].group().unwrap();
                assert_eq!(recorded.tracks[&tracks[1]][0].group(), Some(group));
                harness
                    .apply(Action::Transport(TransportAction::ToggleLoop))
                    .unwrap();
                harness
                    .apply(Action::EditAudioParts(PartEdit::Comp {
                        track: tracks[0],
                        range: [punch[0], map.sample_at(48)],
                        take: 0,
                    }))
                    .unwrap();
                for id in &tracks {
                    let part = harness.snapshot().project.audio_parts.tracks[id][0].id;
                    harness
                        .apply(Action::EditAudioParts(PartEdit::Fade {
                            part,
                            out: false,
                            frames: 64,
                        }))
                        .unwrap();
                }
                let comp = harness.snapshot().project.audio_parts.clone();
                let before = render_saved_snapshot(&mut harness, rate, "Comp");
                let at = harness.snapshot().edit_history.cursor;
                harness
                    .apply(Action::EditAudioParts(PartEdit::Flatten {
                        track: tracks[0],
                    }))
                    .unwrap();
                assert_eq!(harness.snapshot().edit_history.cursor, at + 1);
                assert!(
                    harness
                        .snapshot()
                        .project
                        .audio_parts
                        .tracks
                        .values()
                        .flatten()
                        .all(|p| p.takes.is_none())
                );
                let flat = render_saved_snapshot(&mut harness, rate, "Flat");
                compare_pcm(&before, &flat).unwrap();
                assert!(flat.iter().flatten().any(|s| *s != 0.0));
                let version = harness.snapshot().edit_history.version;
                harness
                    .apply(Action::SeekHistory {
                        version,
                        target: at,
                    })
                    .unwrap();
                assert_eq!(harness.snapshot().project.audio_parts, comp);
                let restored = render_saved_snapshot(&mut harness, rate, "Restored");
                compare_pcm(&before, &restored).unwrap();
            }
            harness.stop().unwrap();
        }
    }
}

#[test]
#[ignore = "disposable subprocess helper; invoked by the forced-recovery parent with a private ready path"]
fn interrupted_recording_child() {
    let ready = std::env::var_os("CLEF_T20_CHILD_READY")
        .expect("only run through the forced-recovery parent");
    let (mut harness, mut source, _, path) = recording_fixture(48000);
    harness
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    feed(&mut harness, &mut source, 16384);
    let deadline = Instant::now() + Duration::from_secs(5);
    while harness
        .session
        .audio_recording
        .as_ref()
        .unwrap()
        .written_for_regression()
        < 10000
    {
        assert!(
            Instant::now() < deadline,
            "recording writer did not consume synthetic input"
        );
        std::thread::sleep(Duration::from_millis(1));
    }
    let temporary = PathBuf::from(&ready).with_extension("partial");
    std::fs::write(
        &temporary,
        serde_json::to_vec(&serde_json::json!({"root":harness.root(),"project":path})).unwrap(),
    )
    .unwrap();
    std::fs::rename(temporary, ready).unwrap();
    // Parent terminates this process while the real take writer is active. Bound orphan lifetime.
    std::thread::sleep(Duration::from_secs(20));
    panic!("parent failed to terminate disposable recording child");
}

struct ChildGuard(std::process::Child);
impl Drop for ChildGuard {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}

#[test]
fn forced_termination_recovers_real_capture_without_changing_the_saved_project() {
    let directory = project::TemporaryDirectory::new("t20-recovery-parent").unwrap();
    let ready = directory.0.join("ready.json");
    let child = std::process::Command::new(std::env::current_exe().unwrap())
        .args([
            "--ignored",
            "--exact",
            "regression::recording_tests::interrupted_recording_child",
            "--nocapture",
        ])
        .env("CLEF_T20_CHILD_READY", &ready)
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::piped())
        .spawn()
        .unwrap();
    let mut child = ChildGuard(child);
    let deadline = Instant::now() + Duration::from_secs(10);
    while !ready.exists() {
        assert!(
            child.0.try_wait().unwrap().is_none(),
            "recording child exited before ready"
        );
        assert!(
            Instant::now() < deadline,
            "recording child readiness timed out"
        );
        std::thread::sleep(Duration::from_millis(1));
    }
    let info: serde_json::Value = serde_json::from_slice(&std::fs::read(ready).unwrap()).unwrap();
    let path = PathBuf::from(info["project"].as_str().unwrap());
    let root = PathBuf::from(info["root"].as_str().unwrap());
    let _cleanup = project::TemporaryDirectory(root);
    let saved = std::fs::read(project::state_path(&path)).unwrap();
    child.0.kill().unwrap();
    assert!(!child.0.wait().unwrap().success());
    let found = clef_engine::take::interrupted(&path.join(project::PACKAGE_AUDIO));
    assert_eq!(found.len(), 2);
    let expected: Vec<_> = found
        .iter()
        .map(|f| (f.info.file.clone(), f.frames))
        .collect();
    assert!(expected.iter().all(|(_, frames)| *frames > 0));
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    harness.apply(Action::Open(path.clone())).unwrap();
    assert_eq!(harness.snapshot().interrupted.len(), 2);
    let cursor = harness.snapshot().edit_history.cursor;
    harness.apply(Action::RecoverInterrupted).unwrap();
    assert!(harness.snapshot().interrupted.is_empty());
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(std::fs::read(project::state_path(&path)).unwrap(), saved);
    for (name, frames) in expected {
        let mut wav =
            hound::WavReader::open(path.join(project::PACKAGE_AUDIO).join(&name)).unwrap();
        assert_eq!(u64::from(wav.duration()), frames);
        let samples: Vec<_> = wav.samples::<i32>().map(|s| s.unwrap()).collect();
        for frame in samples.as_chunks::<2>().0 {
            assert_eq!(*frame, [1048576, -2097152]);
        }
        let peaks = crate::load_peaks(&path, &name, &AtomicBool::new(false)).unwrap();
        assert_eq!(peaks.frames, frames);
    }
    let version = harness.snapshot().edit_history.version;
    harness
        .apply(Action::SeekHistory {
            version,
            target: cursor,
        })
        .unwrap();
    assert!(harness.snapshot().project.audio_parts.media.is_empty());
    assert_eq!(std::fs::read(project::state_path(&path)).unwrap(), saved);
}

#[test]
#[ignore = "requires built Clef, rebuilt default TestSynth, macOS WindowServer and Unix sockets"]
fn native_synthetic_midi_uses_real_capture_routing_modes_history_and_reopen() {
    use clef_model::midi::{Event, Message};
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    let plugin = Plugin {
        path: root
            .join("vendor/rust-vst3-host/test_plugins/TestSynth.vst3")
            .canonicalize()
            .unwrap(),
        id: "5445535453594E5450524F4300000001".into(),
        name: "TestSynth".into(),
        format: "VST3".into(),
    };
    for mode in [Mode::Merge, Mode::Replace, Mode::NewTake] {
        let mut harness = Harness::new(root.join("target/debug/clef")).unwrap();
        let mut project = Project::default();
        for id in 1..=2 {
            project.tracks.push(
                serde_json::from_value(
                    serde_json::json!({"id":id,"name":format!("Instrument {id}"),"plugin":plugin}),
                )
                .unwrap(),
            );
        }
        project.next_id = 3;
        Arc::make_mut(&mut project.midi)
            .record(
                2,
                Mode::Merge,
                [0, 960],
                vec![vec![Event {
                    tick: 0,
                    order: 0,
                    message: Message::Note {
                        channel: 0,
                        key: 55,
                        velocity: 80,
                        end: 20,
                        release: 0,
                        release_order: 1,
                    },
                }]],
                false,
            )
            .unwrap();
        let fixture = harness.root().join("Midi.clef");
        project.save(&fixture, false).unwrap();
        harness.apply(Action::Open(fixture)).unwrap();
        harness.start(48000).unwrap();
        harness
            .apply(Action::Transport(TransportAction::Arm(2)))
            .unwrap();
        harness
            .apply(Action::Transport(TransportAction::SetRecordMode(mode)))
            .unwrap();
        assert_eq!(harness.snapshot().selected, Some(1));
        assert!(harness.midi([0xb0, 1, 48]).unwrap());
        harness.advance(512).unwrap();
        let before = harness.snapshot().project.midi.clone();
        let cursor = harness.snapshot().edit_history.cursor;
        harness
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        harness.advance(1024).unwrap();
        let engine = harness.session.engine.as_ref().unwrap();
        let window = engine.recording_window().unwrap();
        let on = engine.clock.played.load(Ordering::Acquire);
        let map = SampleMap::new(&harness.snapshot().project.timeline, 48000).unwrap();
        let tick = map.tick_at(on - window.start + window.origin);
        let end = map.tick_at(on + 128 - window.start + window.origin);
        assert!(harness.midi([0x90, 60, 100]).unwrap());
        harness.advance(128).unwrap();
        assert!(harness.midi([0x80, 60, 12]).unwrap());
        harness.advance(512).unwrap();
        harness
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        harness.advance(128).unwrap();
        harness
            .wait(Duration::from_secs(5), |s| !s.recording)
            .unwrap();
        assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
        let after = harness.snapshot().project.midi.clone();
        let events: Vec<_> = after
            .clips(2)
            .iter()
            .flat_map(|c| &c.takes)
            .flat_map(|t| &t.events)
            .collect();
        assert!(events.iter().any(|e|e.tick==tick && matches!(e.message,Message::Note{key:60,velocity:100,end:stop,release:12,..} if stop==end)));
        assert!(
            events
                .iter()
                .any(|e| e.message.control() == Some([0xb0, 1, 48]))
        );
        let old_present = events
            .iter()
            .any(|e| matches!(e.message, Message::Note { key: 55, .. }));
        assert_eq!(old_present, mode != Mode::Replace);
        if mode == Mode::NewTake {
            assert!(after.clips(2).iter().any(|c| c.takes.len() >= 2));
        }
        for (id, runtime) in &harness.session.runtimes {
            let received = runtime
                .broker
                .as_ref()
                .unwrap()
                .stats
                .midi_received
                .load(Ordering::Acquire);
            assert_eq!(received, if *id == 2 { 3 } else { 0 });
        }
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor,
            })
            .unwrap();
        let undone = &harness.snapshot().project.midi;
        assert_eq!(undone.tracks, before.tracks, "{mode:?} undo clip state");
        assert_eq!(undone.mode, before.mode, "{mode:?} undo arrangement mode");
        // History restores clips while the take allocator keeps its high-water mark.
        assert_eq!(
            serde_json::to_value(undone).unwrap()["next_take"],
            serde_json::to_value(&after).unwrap()["next_take"],
            "{mode:?} undo take allocator"
        );
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor + 1,
            })
            .unwrap();
        assert_eq!(harness.snapshot().project.midi, after);
        let saved = harness.root().join("Recorded.clef");
        harness
            .apply(Action::Save {
                path: saved.clone(),
                replace: false,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        harness.apply(Action::Open(saved)).unwrap();
        assert_eq!(harness.snapshot().project.midi, after);
        harness.start(48000).unwrap();
        harness
            .apply(Action::Transport(TransportAction::Play))
            .unwrap();
        let audio = harness.advance(4096).unwrap();
        assert!(audio.iter().flatten().any(|sample| sample.abs() > 0.001));
        harness.stop().unwrap();
    }
}
