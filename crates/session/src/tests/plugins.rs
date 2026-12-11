use super::*;

/// T43: a failed instrument load is reported once per track, names the instrument in the
/// track's view until another load starts, and leaves the track empty.
#[test]
#[ignore = "requires built Clef (the plugin worker)"]
fn native_t43_failed_loads_are_reported_per_track() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let broken = Plugin {
        path: directory.0.join("Missing.vst3"),
        id: "00000000000000000000000000000000".into(),
        name: "Missing".into(),
        format: "VST3".into(),
    };
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 3,
            name: String::new(),
            plugin: Some(broken),
        })
        .unwrap();
    let deadline = Instant::now() + Duration::from_secs(20);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(20));
    }
    session.poll();
    assert_eq!(
        session.view.load_failures.len(),
        3,
        "{}",
        session.view.message
    );
    let sequences: Vec<_> = session
        .view
        .load_failures
        .iter()
        .map(|f| f.sequence)
        .collect();
    assert_eq!(sequences, [1, 2, 3]);
    for track in &session.view.project.tracks {
        assert!(track.plugin.is_none());
        let state = session.view.state(track.id).unwrap();
        assert!(
            state
                .load_error
                .starts_with("Could not load Missing · VST3: "),
            "{}",
            state.load_error
        );
    }
}
/// T43: the multi-bus fixtures (four outputs, 0 main, plus a sidechain input) and their mono
/// main variants load as instruments in both formats; a note is heard on the main output
/// only (the auxiliary outputs carry 0.9), mono main plays on both sides, and the sidechain
/// arrives silent (the fixtures fail the block otherwise).
#[test]
#[ignore = "requires built Clef and the bundled T43 fixtures (scripts/t43_bundle_multi_bus_fixtures.py)"]
fn native_t43_multi_bus_fixtures_play_their_main_output() {
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    for (bundle, id) in [
        ("ClefMultiBusVST3.vst3", "434C45464D554C544942555300000001"),
        ("ClefMonoMainVST3.vst3", "434C45464D554C544942555300000002"),
        ("ClefMultiBusCLAP.clap", "dev.clef.multi-bus-fixture"),
        ("ClefMonoMainCLAP.clap", "dev.clef.mono-main-fixture"),
    ] {
        let path = root.join("validation-output/fixtures").join(bundle);
        let mut instrument = Instrument::load_selected(&test_executable(), &path, id, 48_000, None)
            .unwrap_or_else(|error| panic!("{bundle}: {error}"));
        instrument.start(false).unwrap();
        let note = protocol::Midi {
            offset: 3,
            bytes: [0x90, 60, 100],
        };
        let frames = instrument
            .process(0, &[note], 128)
            .unwrap_or_else(|error| panic!("{bundle}: {error}"))
            .0;
        assert_eq!(frames.len(), 128, "{bundle}");
        for (index, frame) in frames.iter().enumerate() {
            let expected = if index == 3 { 0.25 } else { 0.0 };
            assert_eq!(*frame, [expected; 2], "{bundle} frame {index}");
        }
    }
}
/// T43: multi-output and sidechain VST3 instruments from the user's installation load and
/// activate with audio running; bundles that are not installed are skipped.
#[test]
#[ignore = "requires built Clef, installed commercial VST3 instruments, an audio output and WindowServer"]
fn native_t43_installed_multi_bus_instruments_load() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.start_audio().unwrap();
    let mut tried = 0;
    for bundle in ["Kontakt 7", "Opus", "SINE Player", "Falcon"] {
        let path = std::path::PathBuf::from(format!("/Library/Audio/Plug-Ins/VST3/{bundle}.vst3"));
        if !path.exists() {
            continue;
        }
        let catalog = directory.0.join(format!("{bundle}.json"));
        let scan = std::process::Command::new(test_executable())
            .arg("scan-bundle")
            .arg(&path)
            .arg(&catalog)
            .status()
            .unwrap();
        assert!(scan.success(), "{bundle} scan");
        let plugins: Vec<Plugin> =
            serde_json::from_slice(&std::fs::read(&catalog).unwrap()).unwrap();
        let plugin = plugins.into_iter().next().unwrap();
        session
            .apply(Action::AddTracks {
                kind: TrackKind::Instrument,
                count: 1,
                name: bundle.into(),
                plugin: Some(plugin.clone()),
            })
            .unwrap();
        let deadline = Instant::now() + Duration::from_secs(120);
        while !session.jobs.is_empty() && Instant::now() < deadline {
            session.poll();
            std::thread::sleep(Duration::from_millis(20));
        }
        let track = session.view.project.tracks.last().unwrap();
        assert_eq!(
            track.plugin.as_ref(),
            Some(&plugin),
            "{bundle}: {}",
            session.view.message
        );
        tried += 1;
    }
    assert!(tried > 0, "no listed instrument is installed");
}
#[test]
#[ignore = "requires built Clef, TestSynth and native worker WindowServer access"]
fn native_new_tracks_loads_the_chosen_instrument_on_each_track() {
    let (directory, mut session) = isolated();
    let synth = scan_test_synth(&directory.0)
        .into_iter()
        .find(|plugin| plugin.name == "VST3 Host Test Synth")
        .unwrap();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 2,
            name: String::new(),
            plugin: Some(synth.clone()),
        })
        .unwrap();
    let deadline = Instant::now() + Duration::from_secs(10);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(session.jobs.is_empty());
    for track in &session.view.project.tracks {
        assert_eq!(
            track.plugin.as_ref(),
            Some(&synth),
            "{}: {}",
            track.name,
            session.view.message
        );
    }
    let last = session.view.project.tracks.last().unwrap().id;
    assert_eq!(
        session
            .runtimes
            .iter()
            .filter_map(|(&id, r)| r.editor.then_some(id))
            .collect::<Vec<_>>(),
        [last],
        "{}",
        session.view.message
    );
    session.apply(Action::Editor(last, false)).unwrap();
    assert_eq!(session.view.edit_history.labels.len(), 4);
}
#[test]
#[ignore = "requires built Clef, TestSynth and native worker WindowServer access"]
fn native_t08_replacement_restores_an_isolated_workers_captured_state() {
    let (directory, mut session) = isolated();
    let instruments = scan_test_synth(&directory.0);
    let first = instruments
        .iter()
        .find(|plugin| plugin.name == "VST3 Host Test Synth")
        .unwrap()
        .clone();
    let second = instruments
        .into_iter()
        .find(|plugin| plugin.name == "VST3 Host Test Synth (Single)")
        .unwrap();
    let settle = |session: &mut Session| {
        let deadline = Instant::now() + Duration::from_secs(10);
        while !session.jobs.is_empty() && Instant::now() < deadline {
            session.poll();
            std::thread::sleep(Duration::from_millis(20));
        }
        assert!(session.jobs.is_empty());
    };
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::Select(1, first.clone())).unwrap();
    settle(&mut session);
    assert!(session.runtimes[&1].editor, "{}", session.view.message);
    session.apply(Action::Editor(1, false)).unwrap();
    assert_eq!(
        session.view.edit_history.labels,
        ["Add Track", "Assign Instrument"]
    );
    let runtime = session.runtimes.get_mut(&1).unwrap();
    // Use the deterministic worker to simulate a snapshot-capable editor changing opaque state.
    runtime.instrument =
        Some(Instrument::load(&test_executable(), std::path::Path::new("@fixture"), None).unwrap());
    let worker = runtime.instrument.as_mut().unwrap();
    runtime.editor = true;
    runtime.editor_before = Some(worker.save().unwrap());
    worker
        .call(protocol::Request::FixtureEdit { value: 73 })
        .unwrap();
    session.finish_track_editor(1).unwrap();
    session.apply(Action::Select(1, second.clone())).unwrap();
    settle(&mut session);
    assert!(!session.runtimes[&1].editor);
    assert!(!session.view.message.contains("editor unavailable"));
    assert_eq!(
        session.view.edit_history.labels,
        [
            "Add Track",
            "Assign Instrument",
            "Edit Instrument State",
            "Replace Instrument",
        ]
    );
    seek(&mut session, 3).unwrap();
    assert_eq!(session.track(1).unwrap().plugin.as_ref(), Some(&first));
    assert_eq!(session.track(1).unwrap().state[..], [73]);
    seek(&mut session, 2).unwrap();
    assert_ne!(session.track(1).unwrap().state[..], [73]);
    seek(&mut session, 4).unwrap();
    assert_eq!(session.track(1).unwrap().plugin.as_ref(), Some(&second));

    session.request_load(1, None).unwrap();
    settle(&mut session);
    assert!(session.runtimes[&1].instrument.is_some());
    assert!(!session.runtimes[&1].editor);
    let previous = session.track(1).unwrap().clone();
    session
        .apply(Action::Select(
            1,
            plugin(PathBuf::from("/missing-t08.vst3"), "invalid"),
        ))
        .unwrap();
    settle(&mut session);
    assert_eq!(session.track(1).unwrap(), &previous);
    assert_eq!(session.view.edit_history.cursor, 4);
    assert_eq!(session.view.edit_history.labels.len(), 4);
    session.apply(Action::Select(1, first)).unwrap();
    settle(&mut session);
    assert!(session.runtimes[&1].editor, "{}", session.view.message);
}
#[test]
fn autosave_uses_retained_state_and_keeps_failed_transitions_recoverable() {
    let directory = project::TemporaryDirectory::new("t07-session").unwrap();
    let new_session =
        || Session::with_registry(directory.0.join("quarantine.json"), PathBuf::new());
    let mut session = new_session();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let track = &mut session.view.project.tracks[0];
    track.plugin = Some(Plugin {
        id: "fixture".into(),
        name: "Fixture".into(),
        format: "CLAP".into(),
        path: "/Fixture.clap".into(),
    });
    track.state = vec![7, 9].into();
    let project = session.view.project.clone();
    session.view.recording = true;
    session.view.editor = true;
    session.view.transport.phase = TransportPhase::Playing;
    let start = session.last_checkpoint;
    session.poll_autosave(start + AUTOSAVE_INTERVAL - Duration::from_secs(1));
    assert!(session.journal.is_none());
    session.poll_autosave(start + AUTOSAVE_INTERVAL);
    session.finish_checkpoint();
    assert!(session.view.dirty && session.view.editor && session.view.recording);
    assert_eq!(session.view.transport.phase, TransportPhase::Playing);
    assert_eq!(
        session.journal.as_ref().unwrap().recover().unwrap(),
        project
    );
    session.checkpoint_take = true;
    session.poll_autosave(start + AUTOSAVE_INTERVAL + Duration::from_secs(1));
    assert!(session.checkpoint.is_some());
    session.finish_checkpoint();
    drop(session);

    let mut session = new_session();
    session.load_history();
    let id = session.view.recoveries[0].id.clone();
    session.apply(Action::Recover(id)).unwrap();
    assert!(session.view.dirty && session.view.project_open && session.view.path.is_none());
    assert_eq!(session.view.project, project);
    assert!(
        session
            .apply(Action::Open(directory.0.join("missing.clef")))
            .is_err()
    );
    let missing_parent = directory.0.join("missing").join("copy.clef");
    assert!(save(&mut session, missing_parent, false, false).is_err());
    assert_eq!(
        session.journal.as_ref().unwrap().recover().unwrap(),
        project
    );
    let copy = directory.0.join("copy.clef");
    save(&mut session, copy.clone(), false, false).unwrap();
    assert!(!session.view.dirty);
    assert_eq!(Project::read(&copy).unwrap(), project);
    assert!(
        session
            .history
            .as_ref()
            .unwrap()
            .recoveries()
            .unwrap()
            .is_empty()
    );

    session.apply(Action::Rename(1, "Unsaved".into())).unwrap();
    session.start_checkpoint().unwrap();
    session.apply(Action::DiscardBeforeClose).unwrap();
    assert!(
        session
            .history
            .as_ref()
            .unwrap()
            .recoveries()
            .unwrap()
            .is_empty()
    );
    assert_eq!(Project::read(&copy).unwrap(), project);
}
#[test]
fn plugin_paths_are_cached_and_rechecked_on_the_rescan_cadence() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let bundle = directory.0.join("Late.vst3");
    session.view.project.tracks[0].plugin = Some(plugin(bundle.clone(), "late"));
    session.poll();
    assert!(session.view.state(1).unwrap().missing);
    assert_eq!(session.view.state(1).unwrap().status, "Missing");
    std::fs::create_dir(&bundle).unwrap();
    session.poll();
    assert!(
        session.view.state(1).unwrap().missing,
        "refresh must not touch the filesystem"
    );
    session.paths.checked = Some(Instant::now() - RESCAN_INTERVAL);
    session.poll();
    assert!(!session.view.state(1).unwrap().missing);
    assert_ne!(session.view.state(1).unwrap().status, "Missing");
}
#[test]
#[ignore = "requires an audio input device separate from the default output"]
fn native_t14_drift_correction_holds_a_separate_input_against_the_real_output() {
    let devices = clef_audio_io::Devices::enumerate().unwrap();
    let output = devices.default_output.clone().unwrap();
    let input = devices
        .inputs
        .iter()
        .filter(|input| input.id != output && (input.min_rate..=input.max_rate).contains(&48_000))
        .max_by_key(|input| input.channels)
        .expect("a separate input device at 48 kHz")
        .clone();
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.view.project.audio = Some(clef_model::project::AudioSettings {
        device: output,
        input: input.id.clone(),
        rate: 48_000,
        buffer: 256,
        ..Default::default()
    });
    session.start_audio().unwrap();
    let engine = session.engine.as_ref().unwrap();
    let capture = engine.input.as_ref().expect("input running");
    assert!(capture.separate);
    std::thread::sleep(Duration::from_secs(3));
    let stats = &capture.stats;
    let underruns = stats.underruns.load(Ordering::Relaxed);
    let mut ratios = Vec::new();
    for _ in 0..10 {
        std::thread::sleep(Duration::from_millis(500));
        ratios.push(f32::from_bits(stats.ratio.load(Ordering::Relaxed)));
    }
    let late = stats.underruns.load(Ordering::Relaxed) - underruns;
    let latency = engine.monitor_latency(false).unwrap();
    eprintln!(
        "{} → default output: ratios {ratios:?}, underruns in 5 s {late}, monitor latency {latency} frames",
        input.name
    );
    let _ = session.stop();
    assert!(
        ratios.iter().all(|r| (0.9955..=1.0045).contains(r)),
        "the corrector settles inside its range"
    );
    assert!(late <= 2, "the output callback keeps its input");
}
#[test]
fn save_keeps_unloaded_missing_and_quarantined_state_and_requires_loss_consent() {
    let (directory, mut session) = isolated();
    for _ in 0..3 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    for track in &mut session.view.project.tracks {
        track.plugin = Some(plugin(
            directory.0.join(format!("{}.vst3", track.id)),
            "same",
        ));
        track.state = vec![track.id as u8, 0, 255].into();
    }
    let identity = session.view.project.tracks[0].plugin.clone().unwrap();
    session.runtimes.insert(
        1,
        Runtime {
            touched: true,
            ..Default::default()
        },
    );
    session.quarantine(identity.clone(), "deliberate crash".into());
    assert!(session.runtimes[&1].lost);
    let path = directory.0.join("Preserved.clef");
    assert!(save(&mut session, path.clone(), false, false).is_err());
    assert!(!path.exists());
    let expected = session.view.project.clone();
    save(&mut session, path.clone(), false, true).unwrap();
    assert_eq!(Project::read(&path).unwrap(), expected);
    let reopened = Session::with_registry(directory.0.join("quarantine.json"), test_executable());
    assert!(reopened.blocked(&identity));
    session.apply(Action::Reactivate(identity.clone())).unwrap();
    assert!(!session.blocked(&identity));
    assert!(session.runtimes.values().all(|r| r.instrument.is_none()));
    assert!(!session.view.active);
}
#[test]
fn quarantine_covers_matching_instances_but_preserves_other_identities() {
    let (directory, mut session) = isolated();
    for _ in 0..3 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    let identity = plugin(directory.0.join("Synth.vst3"), "entry-a");
    session.view.project.tracks[0].plugin = Some(identity.clone());
    session.view.project.tracks[1].plugin = Some(identity.clone());
    session.view.project.tracks[2].plugin = Some(plugin(identity.path.clone(), "entry-b"));
    session.quarantine(identity.clone(), "crash".into());
    session.refresh();
    assert_eq!(session.view.state(1).unwrap().status, "Quarantined");
    assert_eq!(session.view.state(2).unwrap().status, "Quarantined");
    assert_eq!(session.view.state(3).unwrap().status, "Missing");
    assert!(session.request_load(1, None).is_err());
    assert!(session.jobs.is_empty());
    session.apply(Action::Reactivate(identity)).unwrap();
    assert!(
        quarantine::read(&directory.0.join("quarantine.json"))
            .unwrap()
            .is_empty()
    );
}
#[test]
fn cancelled_or_obsolete_load_completion_cannot_quarantine_or_replace_current_tracks() {
    let (directory, mut session) = isolated();
    session.apply(Action::AddTrack(None)).unwrap();
    let identity = plugin(directory.0.join("Old.vst3"), "old");
    let (tx, rx) = mpsc::channel();
    tx.send(Err("plugin worker exited".into())).unwrap();
    session.jobs.push(LoadJob {
        open_editor: true,
        id: 1,
        generation: 0,
        request: 0,
        plugin: identity,
        replacement: true,
        cancel: Arc::new(AtomicBool::new(false)),
        receive: rx,
        thread: None,
    });
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.poll();
    assert!(session.view.project.tracks[0].plugin.is_none());
    assert!(session.view.quarantine.is_empty());
    assert!(session.jobs.is_empty());
}
#[test]
fn retained_state_consent_does_not_cover_a_later_failure() {
    let (directory, mut session) = isolated();
    session.apply(Action::AddTrack(None)).unwrap();
    let identity = plugin(directory.0.join("Crash.vst3"), "crash");
    session.view.project.tracks[0].plugin = Some(identity.clone());
    session.runtimes.insert(
        1,
        Runtime {
            touched: true,
            ..Default::default()
        },
    );
    session.quarantine(identity.clone(), "first crash".into());
    let consent = vec![(1, session.runtimes[&1].request)];
    session.quarantine(identity, "second crash".into());
    let path = directory.0.join("RequiresNewConsent.clef");
    assert!(
        session
            .apply(Action::Save {
                path: path.clone(),
                replace: false,
                track_name: None,
                use_retained: consent
            })
            .is_err()
    );
    assert!(!path.exists());
}
#[test]
#[ignore = "requires built Clef, two owned deterministic fixture workers and WindowServer"]
fn native_nth_capture_failure_preserves_disk_and_previous_successful_capture() {
    let (directory, mut session) = isolated();
    for index in 0..2 {
        session.apply(Action::AddTrack(None)).unwrap();
        let path = directory.0.join(format!("Fixture{index}.vst3"));
        std::fs::create_dir(&path).unwrap();
        session.view.project.tracks[index].plugin = Some(plugin(path, &format!("fixture-{index}")));
        session.runtimes.insert(
            index as u64 + 1,
            Runtime {
                instrument: Some(
                    Instrument::load(&test_executable(), std::path::Path::new("@fixture"), None)
                        .unwrap(),
                ),
                ..Default::default()
            },
        );
    }
    let path = directory.0.join("Coherent.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let before = Project::read(&path).unwrap();
    session
        .runtimes
        .get_mut(&1)
        .unwrap()
        .instrument
        .as_mut()
        .unwrap()
        .call(crate::protocol::Request::FixtureEdit { value: 99 })
        .unwrap();
    let runtime = session.runtimes.get_mut(&2).unwrap();
    runtime.touched = true;
    let bad = runtime.instrument.as_mut().unwrap();
    bad.start(false).unwrap();
    bad.call(crate::protocol::Request::FixtureFault { hang: false })
        .unwrap();
    assert!(bad.process(0, &[], 128).is_err());
    assert!(save(&mut session, path.clone(), true, false).is_err());
    assert_eq!(Project::read(&path).unwrap(), before);
    assert!(session.view.dirty);
    assert_eq!(session.view.project.tracks[0].state[..], [99]);
    session.poll();
    assert_eq!(session.view.state(2).unwrap().status, "Quarantined");
    assert!(session.runtimes[&1].instrument.is_some());
}
#[test]
#[ignore = "requires saved commercial T03 projects, T02 state fixtures, built Clef and WindowServer"]
fn commercial_changed_state_survives_multitrack_save_and_lazy_reopen() {
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (directory, mut session) = isolated();
    let cases = [
        (
            "T03-GUI-ZebraHZ-VST3.clef",
            "zebrahz-vst3-preset-change-master40.state",
        ),
        (
            "T03-GUI-ZebraHZ-CLAP.clef",
            "zebrahz-clap-preset-change-master40.state",
        ),
        ("T03-GUI-Pianoverse.clef", "pianoverse-AA-Y7-width65.state"),
    ];
    for (index, (project, state)) in cases.iter().enumerate() {
        session.apply(Action::AddTrack(None)).unwrap();
        let imported = Project::read(&root.join("validation-output").join(project)).unwrap();
        session.view.project.tracks[index].plugin = imported.tracks[0].plugin.clone();
        session.view.project.tracks[index].state =
            crate::files::read_state(&root.join("validation-output/states").join(state))
                .unwrap()
                .into();
        let id = index as u64 + 1;
        session.request_load(id, None).unwrap();
    }
    let deadline = Instant::now() + Duration::from_secs(120);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(session.jobs.is_empty());
    assert_eq!(
        session
            .runtimes
            .values()
            .filter(|r| r.instrument.is_some())
            .count(),
        3,
        "{}",
        session.view.message
    );
    for runtime in session.runtimes.values_mut() {
        runtime.instrument.as_mut().unwrap().editor(true).unwrap();
        runtime.editor = true;
        runtime.touched = true;
        runtime.instrument.as_mut().unwrap().editor(false).unwrap();
        runtime.editor = false;
    }
    for runtime in session.runtimes.values_mut() {
        runtime.instrument.as_mut().unwrap().stop().unwrap();
    }
    let expected: Vec<_> = (1..=3)
        .map(|id| {
            session
                .runtimes
                .get_mut(&id)
                .unwrap()
                .instrument
                .as_mut()
                .unwrap()
                .save()
                .unwrap()
        })
        .collect();
    let path = directory.0.join("Commercial.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    for (track, state) in session.view.project.tracks.iter().zip(&expected) {
        assert_eq!(&track.state[..], &state[..]);
    }
    session.apply(Action::New).unwrap();
    session.apply(Action::Open(path)).unwrap();
    assert!(session.runtimes.is_empty());
    for id in 1..=3 {
        session.apply(Action::SelectTrack(id, None)).unwrap();
    }
    let deadline = Instant::now() + Duration::from_secs(120);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(session.jobs.is_empty());
    for (id, state) in (1..=3).zip(expected) {
        session
            .runtimes
            .get_mut(&id)
            .unwrap()
            .instrument
            .as_mut()
            .unwrap()
            .stop()
            .unwrap();
        assert_eq!(
            session
                .runtimes
                .get_mut(&id)
                .unwrap()
                .instrument
                .as_mut()
                .unwrap()
                .save()
                .unwrap(),
            state
        );
    }
    assert!(!session.view.active);
    assert!(!session.view.dirty);
    std::fs::write(root.join("validation-output/T04-commercial-roundtrip.json"),serde_json::to_vec_pretty(&serde_json::json!({"passed":true,"tracks":3,"formats":["ZebraHZ VST3","ZebraHZ CLAP","Pianoverse VST3"],"scope":"Changed state roundtrip, lazy reopen, original editor lifecycle; no listening claim"})).unwrap()).unwrap();
}
#[test]
#[ignore = "requires explicitly rebuilt/bundled VST3/CLAP latency fixtures, saved EVO output and WindowServer"]
fn native_multitrack_latency_notifications_rebuild_compensation_without_worker_failure() {
    use midir::os::unix::VirtualOutput;
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (directory, mut session) = isolated();
    let name = format!("Clef T04 latency {}", std::process::id());
    let mut source = midir::MidiOutput::new(&name)
        .unwrap()
        .create_virtual(&name)
        .unwrap();
    session.view.project.audio = Some(saved_output(root));
    session.view.project.audio.as_mut().unwrap().rate = 48000;
    session.view.project.audio.as_mut().unwrap().buffer = 128;
    session.view.project.audio.as_mut().unwrap().midi = vec![
        Devices::enumerate()
            .unwrap()
            .midi
            .iter()
            .find(|(_, n)| n.contains(&name))
            .unwrap()
            .0
            .clone(),
    ];
    for (index, bundle) in ["ClefLatencyVST3.vst3", "ClefLatencyCLAP.clap"]
        .iter()
        .enumerate()
    {
        session.apply(Action::AddTrack(None)).unwrap();
        let bundle = root.join("validation-output/fixtures").join(bundle);
        let report = directory.0.join(format!("scan-{index}.json"));
        assert!(
            std::process::Command::new(test_executable())
                .arg("scan-bundle")
                .arg(&bundle)
                .arg(&report)
                .status()
                .unwrap()
                .success()
        );
        let entries: Vec<Plugin> = serde_json::from_slice(&std::fs::read(report).unwrap()).unwrap();
        session.view.project.tracks[index].plugin = Some(entries[0].clone());
        session.request_load(index as u64 + 1, None).unwrap();
    }
    let deadline = Instant::now() + Duration::from_secs(60);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(10));
    }
    assert!(session.jobs.is_empty());
    session.view.selected = Some(1);
    session.start_audio().unwrap();
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline {
        session.poll();
        if session.engine.as_ref().is_some_and(|e| {
            e.clock
                .tracks
                .iter()
                .filter(|s| s.id.load(Ordering::Relaxed) != 0)
                .count()
                == 2
                && e.clock
                    .tracks
                    .iter()
                    .filter(|s| s.id.load(Ordering::Relaxed) != 0)
                    .all(|s| s.latency.load(Ordering::Relaxed) == 257)
        }) {
            break;
        }
        std::thread::sleep(Duration::from_millis(10));
    }
    assert!(session.view.active, "{}", session.view.message);
    let engine = session.engine.as_ref().unwrap();
    assert_eq!(engine.clock.latency.load(Ordering::Relaxed), 257);
    assert!(
        engine
            .clock
            .tracks
            .iter()
            .filter(|s| s.id.load(Ordering::Relaxed) != 0)
            .all(|s| s.latency.load(Ordering::Relaxed) == 257 && !s.failed.load(Ordering::Relaxed))
    );
    for id in 1..=2 {
        session.apply(Action::SelectTrack(id, None)).unwrap();
        std::thread::sleep(Duration::from_millis(30));
        source.send(&[0x90, 60, 80]).unwrap();
        std::thread::sleep(Duration::from_millis(80));
        source.send(&[0x80, 60, 0]).unwrap();
    }
    std::thread::sleep(Duration::from_millis(80));
    session.poll();
    let engine = session.engine.as_ref().unwrap();
    let rows:Vec<_>=engine.clock.tracks.iter().filter(|s|s.id.load(Ordering::Relaxed)!=0).map(|s|serde_json::json!({"id":s.id.load(Ordering::Relaxed),"latency":s.latency.load(Ordering::Relaxed),"blocks":s.processed.load(Ordering::Relaxed),"misses":s.misses.load(Ordering::Relaxed),"transition_frames":s.transition_frames.load(Ordering::Relaxed),"stale":s.stale.load(Ordering::Relaxed),"midi":s.midi_received.load(Ordering::Relaxed),"delivered":s.midi_delivered.load(Ordering::Relaxed),"peak":f32::from_bits(s.peak.load(Ordering::Relaxed))})).collect();
    assert_eq!(rows.len(), 2);
    let report = serde_json::json!({"summary":engine.summary(),"device":session.view.project.audio,"tracks":rows,"passed":rows.iter().all(|r|r["peak"].as_f64().unwrap()>0.0)});
    std::fs::write(
        root.join("validation-output/T04-latency-notifications.json"),
        serde_json::to_vec_pretty(&report).unwrap(),
    )
    .unwrap();
    eprintln!("{report}");
    assert!(
        rows.iter().all(|r| r["peak"].as_f64().unwrap() > 0.0),
        "latency paths: {rows:?}"
    );
    session.stop().unwrap();
}
#[test]
#[ignore = "requires generated T04-Review.clef, eight commercial workers, saved output device, virtual MIDI and WindowServer"]
fn native_eight_commercial_instruments_process_independently() {
    use midir::os::unix::VirtualOutput;
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (_, mut session) = isolated();
    session.view.project = Project::read(&root.join("validation-output/T04-Review.clef")).unwrap();
    let name = format!("Clef T04 commercial {}", std::process::id());
    let mut source = midir::MidiOutput::new(&name)
        .unwrap()
        .create_virtual(&name)
        .unwrap();
    session.view.project.audio.as_mut().unwrap().midi = vec![
        Devices::enumerate()
            .unwrap()
            .midi
            .iter()
            .find(|(_, n)| n.contains(&name))
            .unwrap()
            .0
            .clone(),
    ];
    for id in 1..=8 {
        session.request_load(id, None).unwrap();
    }
    let deadline = Instant::now() + Duration::from_secs(120);
    while !session.jobs.is_empty() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(session.jobs.is_empty());
    assert_eq!(
        session
            .runtimes
            .values()
            .filter(|r| r.instrument.is_some())
            .count(),
        8,
        "{}",
        session.view.message
    );
    session.view.selected = Some(1);
    session.start_audio().unwrap();
    std::thread::sleep(Duration::from_millis(500));
    let warmup:Vec<_>=session.engine.as_ref().unwrap().clock.tracks.iter().filter(|s|s.id.load(Ordering::Relaxed)!=0).map(|s|serde_json::json!({"id":s.id.load(Ordering::Relaxed),"misses":s.misses.load(Ordering::Relaxed),"transition_frames":s.transition_frames.load(Ordering::Relaxed)})).collect();
    let observation_start = session
        .engine
        .as_ref()
        .unwrap()
        .clock
        .played
        .load(Ordering::Relaxed);
    for stats in &session.engine.as_ref().unwrap().clock.tracks {
        stats.misses.store(0, Ordering::Relaxed);
        stats.transition_frames.store(0, Ordering::Relaxed);
    }
    for id in 1..=8 {
        session.apply(Action::SelectTrack(id, None)).unwrap();
        std::thread::sleep(Duration::from_millis(80));
        source.send(&[0x90, 60, 50]).unwrap();
        std::thread::sleep(Duration::from_millis(180));
        source.send(&[0x80, 60, 0]).unwrap();
        std::thread::sleep(Duration::from_millis(200));
        session.poll();
    }
    let engine = session
        .engine
        .as_ref()
        .expect("healthy engine must continue");
    let rows:Vec<_>=engine.clock.tracks.iter().filter(|s|s.id.load(Ordering::Relaxed)!=0).map(|s|serde_json::json!({
        "id":s.id.load(Ordering::Relaxed),"blocks":s.processed.load(Ordering::Relaxed),"midi":s.midi_received.load(Ordering::Relaxed),
        "peak":f32::from_bits(s.peak.load(Ordering::Relaxed)),"misses":s.misses.load(Ordering::Relaxed),"transition_frames":s.transition_frames.load(Ordering::Relaxed),
        "max_rpc_us":s.max_rpc_us.load(Ordering::Relaxed),"max_worker_us":s.max_worker_us.load(Ordering::Relaxed),"latency":s.latency.load(Ordering::Relaxed)})).collect();
    let report = serde_json::json!({"summary":engine.summary(),"device":session.view.project.audio,"tracks":rows,"warmup_ms":500,"warmup_counters":warmup,"observation_start_frame":observation_start,"miss_counter_scope":"Reset after warm-up; block counts and maxima are lifetime values",
        "scope":"Native processing and virtual MIDI; not physical keyboard or listening acceptance"});
    std::fs::write(
        root.join("validation-output/T04-eight-commercial.json"),
        serde_json::to_vec_pretty(&report).unwrap(),
    )
    .unwrap();
    eprintln!("{report}");
    assert_eq!(rows.len(), 8);
    assert!(rows.iter().all(|r| r["blocks"].as_u64().unwrap() > 0
        && r["midi"].as_u64().unwrap() > 0
        && r["peak"].as_f64().unwrap() > 0.000001));
    session.stop().unwrap();
}
#[test]
#[ignore = "opens saved T03 audio output, creates owned virtual MIDI and eight fixture workers; build Clef first"]
fn native_multitrack_fixture_routing_and_failure_isolation() {
    use midir::os::unix::VirtualOutput;
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (directory, mut session) = isolated();
    let name = format!("Clef T04 fixture {}", std::process::id());
    let mut source = midir::MidiOutput::new(&name)
        .unwrap()
        .create_virtual(&name)
        .unwrap();
    let devices = Devices::enumerate().unwrap();
    let midi = devices
        .midi
        .iter()
        .find(|(_, label)| label.contains(&name))
        .unwrap()
        .0
        .clone();
    session.view.project.audio = Some(saved_output(root));
    session.view.project.audio.as_mut().unwrap().midi = vec![midi];
    for index in 0..8 {
        session.apply(Action::AddTrack(None)).unwrap();
        let identity = directory.0.join(format!("Fixture{index}.vst3"));
        std::fs::create_dir(&identity).unwrap();
        session.view.project.tracks[index].plugin =
            Some(plugin(identity, &format!("fixture-{index}")));
        let instrument =
            Instrument::load(&test_executable(), std::path::Path::new("@fixture"), None).unwrap();
        session.runtimes.insert(
            index as u64 + 1,
            Runtime {
                instrument: Some(instrument),
                ..Default::default()
            },
        );
    }
    session.apply(Action::SelectTrack(1, None)).unwrap();
    session.start_audio().unwrap();
    for _ in 0..20 {
        source.send(&[0x90, 60, 80]).unwrap();
        std::thread::sleep(Duration::from_millis(10));
        source.send(&[0x80, 60, 0]).unwrap();
    }
    assert!(
        session.runtimes[&1]
            .broker
            .as_ref()
            .unwrap()
            .stats
            .midi_received
            .load(Ordering::Relaxed)
            > 0
    );
    assert!(
        session
            .runtimes
            .iter()
            .filter(|(id, _)| **id != 1)
            .all(|(_, r)| r
                .broker
                .as_ref()
                .unwrap()
                .stats
                .midi_received
                .load(Ordering::Relaxed)
                == 0)
    );
    let old_received = session.runtimes[&1]
        .broker
        .as_ref()
        .unwrap()
        .stats
        .midi_received
        .load(Ordering::Relaxed);
    session.apply(Action::SelectTrack(3, None)).unwrap();
    for _ in 0..20 {
        source.send(&[0x90, 62, 80]).unwrap();
        std::thread::sleep(Duration::from_millis(10));
        source.send(&[0x80, 62, 0]).unwrap();
    }
    std::thread::sleep(Duration::from_millis(30));
    assert_eq!(
        session.runtimes[&1]
            .broker
            .as_ref()
            .unwrap()
            .stats
            .midi_received
            .load(Ordering::Relaxed),
        old_received
    );
    assert!(
        session.runtimes[&3]
            .broker
            .as_ref()
            .unwrap()
            .stats
            .midi_received
            .load(Ordering::Relaxed)
            > 0
    );
    let initial:Vec<_>=session.engine.as_ref().unwrap().clock.tracks.iter().filter(|s|s.id.load(Ordering::Relaxed)!=0).map(|s|serde_json::json!({"id":s.id.load(Ordering::Relaxed),"blocks":s.processed.load(Ordering::Relaxed),"max_rpc_us":s.max_rpc_us.load(Ordering::Relaxed),"misses":s.misses.load(Ordering::Relaxed)})).collect();
    assert_eq!(initial.len(), 8);
    assert!(initial.iter().all(|s| s["blocks"].as_u64().unwrap() > 0));
    session.apply(Action::SelectTrack(1, None)).unwrap();
    // A hung worker must not block the other seven paths or stop the device.
    session
        .runtimes
        .get_mut(&2)
        .unwrap()
        .instrument
        .as_mut()
        .unwrap()
        .call(crate::protocol::Request::FixtureFault { hang: true })
        .unwrap();
    for _ in 0..130 {
        source.send(&[0x90, 60, 80]).unwrap();
        std::thread::sleep(Duration::from_millis(10));
        source.send(&[0x80, 60, 0]).unwrap();
        session.poll();
    }
    assert!(session.view.active);
    assert_eq!(session.view.state(2).unwrap().status, "Quarantined");
    assert!(session.runtimes[&1].instrument.is_some());
    let clock = &session.engine.as_ref().unwrap().clock;
    let report = serde_json::json!({"device":session.view.project.audio,"summary":session.engine.as_ref().unwrap().summary(),
        "initial_eight_workers":initial,
        "healthy_tracks":session.runtimes.values().filter(|r|r.instrument.is_some()).count(),
        "tracks":clock.tracks.iter().filter(|s|s.id.load(Ordering::Relaxed)!=0).map(|s|serde_json::json!({
            "id":s.id.load(Ordering::Relaxed),"blocks":s.processed.load(Ordering::Relaxed),"midi":s.midi_received.load(Ordering::Relaxed),
            "peak":f32::from_bits(s.peak.load(Ordering::Relaxed)),"misses":s.misses.load(Ordering::Relaxed),"transition_frames":s.transition_frames.load(Ordering::Relaxed),"max_rpc_us":s.max_rpc_us.load(Ordering::Relaxed),"max_worker_us":s.max_worker_us.load(Ordering::Relaxed)})).collect::<Vec<_>>()});
    assert_eq!(report["healthy_tracks"], 7);
    assert!(
        report["tracks"]
            .as_array()
            .unwrap()
            .iter()
            .all(|s| s["blocks"].as_u64().unwrap() > 0)
    );
    assert!(
        report["tracks"]
            .as_array()
            .unwrap()
            .iter()
            .any(|s| s["peak"].as_f64().unwrap() > 0.0)
    );
    std::fs::write(
        root.join("validation-output/T04-native-fixture.json"),
        serde_json::to_vec_pretty(&report).unwrap(),
    )
    .unwrap();
    eprintln!("{report}");
    let missing_id = session.view.project.audio.as_ref().unwrap().midi.clone();
    drop(source);
    std::thread::sleep(Duration::from_millis(2100));
    session.poll();
    // T39: MIDI is optional; losing it is reported and audio keeps running.
    assert!(session.view.active);
    assert!(session.engine.is_some());
    assert_eq!(
        session.view.project.audio.as_ref().unwrap().midi,
        missing_id
    );
    assert!(
        session.view.message.contains("MIDI input is unavailable"),
        "{}",
        session.view.message
    );
    session.stop().unwrap();
}
#[test]
fn engine_start_preloads_every_playable_instrument_and_play_waits_for_loads() {
    let (directory, mut session) = isolated();
    while session.view.project.tracks.len() < 4 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    let present = directory.0.join("Present.vst3");
    std::fs::write(&present, b"").unwrap();
    let quarantined = directory.0.join("Quarantined.vst3");
    std::fs::write(&quarantined, b"").unwrap();
    let tracks = &mut session.view.project.tracks;
    tracks[0].plugin = Some(plugin(present.clone(), "present"));
    tracks[1].plugin = Some(plugin(present, "offline"));
    tracks[1].instrument_offline = true;
    tracks[2].plugin = Some(plugin(quarantined.clone(), "quarantined"));
    tracks[3].plugin = Some(plugin(directory.0.join("Missing.vst3"), "missing"));
    session.view.quarantine.push(Entry {
        plugin: plugin(quarantined, "quarantined"),
        reason: "test".into(),
        time: 0,
        effect: false,
    });
    let ids: Vec<_> = session.view.project.tracks.iter().map(|t| t.id).collect();
    assert!(!session.play_waiting());
    assert!(session.preload_instruments().is_empty());
    let loading = |s: &Session, id| s.runtimes.get(&id).is_some_and(|r| r.loading);
    assert!(
        loading(&session, ids[0]),
        "playable track loads in the background"
    );
    for id in &ids[1..] {
        assert!(
            !loading(&session, *id),
            "offline, quarantined and missing tracks stay idle"
        );
    }
    assert!(
        session.play_waiting(),
        "Play waits while a track is loading"
    );
    let deadline = Instant::now() + Duration::from_secs(10);
    while loading(&session, ids[0]) && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(5));
    }
    assert!(!loading(&session, ids[0]));
    assert!(!session.play_waiting(), "a failed load ends the wait");
    assert!(session.preload_instruments().is_empty());
}
#[test]
#[ignore = "requires local validation-output/T12-listening-v2.clef, its plugins, the saved output device and WindowServer"]
fn native_t12_first_play_starts_on_an_aligned_graph() {
    let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
    let (_directory, mut session) = isolated();
    session
        .apply(Action::Open(
            root.join("validation-output/T12-listening-v2.clef"),
        ))
        .unwrap();
    session.start_audio().unwrap();
    // Press Play at once, as a user would right after opening.
    session
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let mut passes = Vec::new();
    for pass in 0..2 {
        let deadline = Instant::now() + Duration::from_secs(60);
        while session.view.transport.phase != TransportPhase::Playing {
            assert!(Instant::now() < deadline, "{}", session.view.message);
            session.poll();
            std::thread::sleep(Duration::from_millis(2));
        }
        let clock = session.engine.as_ref().unwrap().clock.clone();
        let start = clock.transitions.load(Ordering::Relaxed);
        let latency = clock.latency.load(Ordering::Relaxed);
        // Covers the T12 CLAP fixture's one-time restart after 48 000 processed samples.
        let end = Instant::now() + Duration::from_millis(2500);
        while Instant::now() < end {
            session.poll();
            std::thread::sleep(Duration::from_millis(5));
        }
        let transitions = clock.transitions.load(Ordering::Relaxed) - start;
        assert_eq!(clock.latency.load(Ordering::Relaxed), latency);
        passes.push(transitions);
        eprintln!("pass {pass}: {transitions} transition frames, latency {latency}");
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        for _ in 0..100 {
            session.poll();
            std::thread::sleep(Duration::from_millis(10));
        }
        if pass == 0 {
            session
                .apply(Action::Transport(TransportAction::Play))
                .unwrap();
        }
    }
    assert!(
        passes[0] <= passes[1] + protocol::BLOCK as u64,
        "first Play must not realign more than a later Play: {passes:?}"
    );
}
