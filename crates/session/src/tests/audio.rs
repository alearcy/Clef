use super::*;

/// T41 round 4: audio starting at another rate clears the track runtimes, so it must not
/// start while an instrument load (New Tracks, Choose Instrument) is still in flight.
#[test]
fn automatic_audio_start_waits_for_instrument_loads() {
    let (_directory, mut session) = isolated();
    session.auto_audio = true;
    session.apply(Action::New).unwrap();
    session.runtimes.entry(1).or_default().loading = true;
    session.poll();
    assert!(session.engine.is_none());
    assert!(
        session.audio_pending,
        "audio still starts once the load ends"
    );
}
#[test]
#[ignore = "requires an audio output device"]
fn native_t14_audio_track_plays_its_part_from_disk() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(clef_model::project::AudioTrack {
                format: clef_model::project::ChannelFormat::Stereo,
                ..Default::default()
            }),
            count: 1,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let id = session.view.project.tracks[0].id;
    let package = directory.0.join("Playback.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    session.start_audio().unwrap();
    let rate = session.engine.as_ref().unwrap().rate();
    let spec = hound::WavSpec {
        channels: 2,
        sample_rate: rate,
        bits_per_sample: 24,
        sample_format: hound::SampleFormat::Int,
    };
    let frames = u64::from(rate) * 2;
    let mut writer =
        hound::WavWriter::create(package.join("Audio").join("Take.wav"), spec).unwrap();
    for _ in 0..frames * 2 {
        writer.write_sample(4_194_304_i32).unwrap(); // 0.5 full scale
    }
    writer.finalize().unwrap();
    add_audio_part(&mut session, id);
    let parts = Arc::make_mut(&mut session.view.project.audio_parts);
    parts.media[0].channels = 2;
    parts.media[0].rate = rate;
    parts.media[0].frames = frames;
    parts.tracks.get_mut(&id).unwrap()[0].frames = frames;
    session.refresh_missing_media();
    session.sync_audio_tracks().unwrap();
    session
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let stats = session
        .engine
        .as_ref()
        .unwrap()
        .clock
        .tracks
        .iter()
        .find(|stats| stats.id.load(Ordering::Acquire) == id)
        .unwrap()
        .clone();
    let deadline = Instant::now() + Duration::from_secs(5);
    let mut peak = 0.0;
    while Instant::now() < deadline && peak < 0.45 {
        session.poll();
        peak = f32::from_bits(stats.peak.load(Ordering::Relaxed));
        std::thread::sleep(Duration::from_millis(10));
    }
    let late = stats.disk_late.load(Ordering::Relaxed);
    let _ = session.stop();
    assert!((0.45..=0.55).contains(&peak), "peak {peak}, late {late}");
    eprintln!("T14 playback: peak {peak}, late blocks {late}");
}
#[test]
#[ignore = "requires an audio device with inputs as the default output"]
fn native_t14_records_an_armed_audio_track_from_the_input() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(clef_model::project::AudioTrack {
                input: Some(0),
                ..Default::default()
            }),
            count: 1,
            name: "Mic".into(),
            plugin: None,
        })
        .unwrap();
    let id = session.view.project.tracks[0].id;
    // The user's order: audio runs and the track is armed before the first save.
    session.start_audio().unwrap();
    session.apply(Action::ArmAudio(id, true)).unwrap();
    let package = directory.0.join("Record.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    assert!(session.engine.is_some(), "saving restarts audio");
    assert!(
        session.view.audio_armed.contains(&id),
        "the arm survives the save"
    );
    assert_eq!(session.record_unavailable(), None);
    std::thread::sleep(Duration::from_millis(300));
    session
        .apply(Action::Transport(TransportAction::Record))
        .unwrap();
    let recording = session
        .audio_recording
        .as_ref()
        .expect("an audio take runs");
    assert_eq!(
        (recording.tracks.as_slice(), recording.silence),
        ([id].as_slice(), (0, None)),
        "the armed track is silent from the record position on"
    );
    let started = Instant::now();
    while started.elapsed() < Duration::from_millis(1500) {
        session.poll();
        std::thread::sleep(Duration::from_millis(10));
    }
    session
        .apply(Action::Transport(TransportAction::Stop))
        .unwrap();
    let deadline = Instant::now() + Duration::from_secs(5);
    while session.audio_recording.is_some() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(10));
    }
    let rate = session.engine.as_ref().unwrap().rate();
    let _ = session.stop();
    let parts = session.view.project.audio_parts.clone();
    let media = parts.media.first().expect("a recorded file");
    let seconds = media.frames as f64 / f64::from(rate);
    eprintln!(
        "recorded {} · {seconds:.2} s · parts {:?}",
        media.file,
        parts.parts(id)
    );
    assert_eq!(media.file, "Mic 01.wav");
    assert!((1.0..=2.0).contains(&seconds), "{seconds}");
    assert!(package.join("Audio").join("Mic 01.wav").is_file());
    assert_eq!(parts.parts(id).len(), 1);
    assert_eq!(
        *session.view.edit_history.labels.last().unwrap(),
        "Record Audio"
    );
    assert!(session.view.take_stopped.is_none());
}
#[test]
fn count_in_bars_and_punch_change_the_timeline_and_reject_invalid_values() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let transport = |action| Action::Transport(action);
    session
        .apply(transport(TransportAction::SetCountIn(2)))
        .unwrap();
    assert_eq!(session.view.project.timeline.count_in, 2);
    session
        .apply(transport(TransportAction::ToggleCountIn))
        .unwrap();
    assert_eq!(session.view.project.timeline.count_in, 0);
    session
        .apply(transport(TransportAction::ToggleCountIn))
        .unwrap();
    assert_eq!(session.view.project.timeline.count_in, 1);
    assert!(
        session
            .apply(transport(TransportAction::SetCountIn(3)))
            .is_err()
    );
    session
        .apply(transport(TransportAction::TogglePunch))
        .unwrap();
    session
        .apply(transport(TransportAction::SetPunchRange([960, 3840])))
        .unwrap();
    let timeline = &session.view.project.timeline;
    assert!(timeline.punch);
    assert_eq!(timeline.punch_range, [960, 3840]);
    assert!(
        session
            .apply(transport(TransportAction::SetPunchRange([960, 960])))
            .is_err()
    );
    // Recording audio needs a saved package; Record says so instead of starting.
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 1,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let id = session.view.project.tracks[0].id;
    session.apply(Action::ArmAudio(id, true)).unwrap();
    assert_eq!(
        session.audio_record_unavailable().as_deref(),
        Some("Save the project before recording audio.")
    );
}
#[test]
fn recovered_package_project_keeps_resolving_its_media() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let audio_track = || Action::AddTracks {
        kind: TrackKind::Audio(Default::default()),
        count: 1,
        name: String::new(),
        plugin: None,
    };
    session.apply(audio_track()).unwrap();
    let id = session.view.project.tracks[0].id;
    add_audio_part(&mut session, id);
    let package = directory.0.join("Crashed.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    wav(&package.join("Audio").join("Take.wav"), 48_000, 1, 48_000);
    session.apply(audio_track()).unwrap();
    session.poll_autosave(session.last_checkpoint + AUTOSAVE_INTERVAL);
    session.finish_checkpoint();
    drop(session);

    let mut session =
        Session::with_registry(directory.0.join("quarantine.json"), test_executable());
    session.load_history();
    let entry = session.view.recoveries[0].id.clone();
    session.apply(Action::Recover(entry)).unwrap();
    assert!(session.view.path.is_none());
    // R5: the recovered copy reads the media from the package it came from; the
    // arrangement's waveforms and the disk brokers both resolve through this.
    assert_eq!(session.view.media_package(), Some(package));
    assert!(session.view.missing_media.is_empty());
}
#[test]
fn relink_accepts_a_matching_file_and_conversion_moves_media_to_the_device_rate() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 1,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let id = session.view.project.tracks[0].id;
    add_audio_part(&mut session, id); // Take.wav, mono, 48 kHz, 48 000 frames
    let package = directory.0.join("Relink.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    let media = session.view.project.audio_parts.media[0].id;
    assert_eq!(session.view.missing_media, [media].into());

    // R32: another channel count is refused; the matching file is copied in.
    let stereo = directory.0.join("Stereo.wav");
    wav(&stereo, 48_000, 2, 48_000);
    assert!(session.apply(Action::RelinkMedia(media, stereo)).is_err());
    assert!(!package.join("Audio").join("Take.wav").exists());
    let found = directory.0.join("Found.wav");
    wav(&found, 48_000, 1, 48_000);
    session.apply(Action::RelinkMedia(media, found)).unwrap();
    assert!(package.join("Audio").join("Take.wav").is_file());
    assert!(session.view.missing_media.is_empty());

    // U7: the device now runs at 44.1 kHz; Convert copies the media at that rate.
    session.worker_rate = 44_100;
    session.apply(Action::ConvertMedia).unwrap();
    let deadline = Instant::now() + Duration::from_secs(20);
    while session.view.import.is_some() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(5));
    }
    let converted = session.view.project.audio_parts.media[0].clone();
    assert_eq!(
        (converted.file.as_str(), converted.rate),
        ("Take 44.1k.wav", 44_100)
    );
    assert!((44_000..=44_200).contains(&converted.frames));
    let part = &session.view.project.audio_parts.parts(id)[0];
    assert_eq!(part.frames, converted.frames.min(44_100));
    assert!(
        package.join("Audio").join("Take.wav").is_file(),
        "the original stays"
    );
    assert_eq!(
        *session.view.edit_history.labels.last().unwrap(),
        "Convert Audio"
    );
}
#[test]
fn audio_glue_renders_gaps_and_commits_one_undo_step() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 1,
            name: "Glue test".into(),
            plugin: None,
        })
        .unwrap();
    let track = session.view.project.tracks[0].id;
    session.worker_rate = 48_000;
    let package = directory.0.join("Glue.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    wav(&package.join("Audio/Take.wav"), 48_000, 1, 48_000);
    add_audio_part(&mut session, track);
    let id = session.view.project.next_id;
    session.view.project.next_id += 1;
    let parts = Arc::make_mut(&mut session.view.project.audio_parts);
    let row = parts.tracks.get_mut(&track).unwrap();
    row[0].frames = 100;
    row.push(clef_model::audio::AudioPart {
        id,
        start: 16,
        ..row[0].clone()
    });
    let before = session.view.project.audio_parts.clone();
    let ids: Vec<_> = before.parts(track).iter().map(|part| part.id).collect();
    let cursor = session.view.edit_history.cursor;
    let wait = |session: &mut Session| {
        let deadline = Instant::now() + Duration::from_secs(5);
        while session.view.import.is_some() && Instant::now() < deadline {
            session.poll();
            std::thread::sleep(Duration::from_millis(5));
        }
        assert!(session.view.import.is_none());
    };
    session
        .apply(Action::GlueAudioParts {
            track,
            parts: ids.clone(),
        })
        .unwrap();
    session.apply(Action::CancelImport).unwrap();
    wait(&mut session);
    assert_eq!(session.view.project.audio_parts, before);
    assert_eq!(session.view.edit_history.cursor, cursor);
    assert!(!package.join("Audio/Glued Audio.wav").exists());
    session
        .apply(Action::GlueAudioParts { track, parts: ids })
        .unwrap();
    wait(&mut session);
    let rendered = &session.view.project.audio_parts;
    assert_eq!(rendered.parts(track).len(), 1, "{}", session.view.message);
    let part = &rendered.parts(track)[0];
    let media = rendered.media(part.media).unwrap();
    let mut reader = hound::WavReader::open(package.join("Audio").join(&media.file)).unwrap();
    let samples: Vec<_> = reader
        .samples::<f32>()
        .map(|sample| sample.unwrap())
        .collect();
    assert_eq!(samples.len(), 500);
    assert!(samples[100..400].iter().all(|sample| *sample == 0.0));
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: cursor,
        })
        .unwrap();
    assert_eq!(session.view.project.audio_parts, before);
}

#[test]
fn audio_tracks_arm_independently_and_removal_disarms() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 2,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let ids: Vec<u64> = session.view.project.tracks.iter().map(|t| t.id).collect();
    assert!(
        session.apply(Action::ArmAudio(ids[0], true)).is_err(),
        "MIDI track"
    );
    session.apply(Action::ArmAudio(ids[1], true)).unwrap();
    session.apply(Action::ArmAudio(ids[2], true)).unwrap();
    assert_eq!(session.view.audio_armed, [ids[1], ids[2]].into());
    session.apply(Action::RemoveTracks(vec![ids[1]])).unwrap();
    assert_eq!(session.view.audio_armed, [ids[2]].into());
    session.apply(Action::ArmAudio(ids[2], false)).unwrap();
    assert!(session.view.audio_armed.is_empty());
}
#[test]
fn save_as_copies_media_and_open_reports_missing_files() {
    let (directory, mut session) = isolated();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 1,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let id = session.view.project.tracks[0].id;
    add_audio_part(&mut session, id);
    let first = directory.0.join("First.clef");
    save(&mut session, first.clone(), false, false).unwrap();
    // Saved before the file exists: the media is missing.
    let media = session.view.project.audio_parts.media[0].id;
    assert_eq!(session.view.missing_media, [media].into());
    std::fs::write(first.join("Audio").join("Take.wav"), b"RIFF").unwrap();
    session.apply(Action::Open(first.clone())).unwrap();
    assert!(session.view.missing_media.is_empty());

    // R4: Save As copies the referenced media into the new package.
    let copy = directory.0.join("Copy.clef");
    save(&mut session, copy.clone(), false, false).unwrap();
    assert_eq!(
        std::fs::read(copy.join("Audio").join("Take.wav")).unwrap(),
        b"RIFF"
    );
    assert!(session.view.missing_media.is_empty());

    // R31: a file removed behind Clef's back is reported on open; the project still opens.
    std::fs::remove_file(copy.join("Audio").join("Take.wav")).unwrap();
    session.apply(Action::Open(copy)).unwrap();
    assert_eq!(session.view.missing_media, [media].into());
    assert_eq!(session.view.project.audio_parts.parts(id).len(), 1);
}
#[test]
#[ignore = "opens the macOS default audio output and WindowServer"]
fn native_audio_starts_by_itself_and_settings_scope_global_or_project() {
    let (directory, mut session) = isolated();
    session.auto_audio = true;
    session.apply(Action::New).unwrap();
    session.poll();
    assert!(session.view.active, "{}", session.view.message);
    let in_use = session.view.audio.clone().unwrap();
    let devices = Devices::enumerate().unwrap();
    assert_eq!(
        Some(&in_use.device),
        devices.default_output.as_ref(),
        "first launch uses the default output"
    );
    assert!(
        !directory.0.join("audio.json").exists(),
        "nothing is written before an apply"
    );

    let mut global = in_use.clone();
    global.buffer = 256;
    session
        .apply(Action::Settings {
            audio: global.clone(),
            project: false,
        })
        .unwrap();
    assert!(session.view.active);
    assert_eq!(session.view.audio.as_ref().unwrap().buffer, 256);
    assert_eq!(session.view.audio_preferences, Some(global.clone()));
    assert_eq!(session.view.project.audio, None);
    assert!(directory.0.join("audio.json").exists());

    let mut local = global.clone();
    local.buffer = 512;
    session
        .apply(Action::Settings {
            audio: local.clone(),
            project: true,
        })
        .unwrap();
    assert_eq!(session.view.project.audio, Some(local));
    assert_eq!(session.view.audio.as_ref().unwrap().buffer, 512);
    assert_eq!(
        session.view.audio_preferences,
        Some(global.clone()),
        "an override keeps the global preferences"
    );
    assert!(session.view.dirty);

    session
        .apply(Action::Settings {
            audio: global.clone(),
            project: false,
        })
        .unwrap();
    assert_eq!(
        session.view.project.audio, None,
        "applying to all projects removes the override"
    );
    assert_eq!(session.view.audio.as_ref().unwrap().buffer, 256);
    session.stop().unwrap();
}
