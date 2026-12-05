use super::*;

#[test]
fn new_tracks_adds_numbered_tracks_of_one_kind_and_refuses_past_the_limit() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 3,
            name: "Strings".into(),
            plugin: None,
        })
        .unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Bus,
            count: 1,
            name: " Reverb ".into(),
            plugin: None,
        })
        .unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 1,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let names: Vec<_> = session
        .view
        .project
        .tracks
        .iter()
        .map(|track| (track.name.as_str(), track.is_bus()))
        .collect();
    assert_eq!(
        names,
        [
            ("Strings 1", false),
            ("Strings 2", false),
            ("Strings 3", false),
            ("Reverb", true),
            ("Instrument 4", false),
        ]
    );
    let before = session.view.project.tracks.len();
    assert!(
        session
            .apply(Action::AddTracks {
                kind: TrackKind::Instrument,
                count: crate::project::MAX_TRACKS,
                name: String::new(),
                plugin: None,
            })
            .is_err()
    );
    assert_eq!(
        session.view.project.tracks.len(),
        before,
        "a refused request adds nothing"
    );
}
#[test]
fn unchanged_idle_snapshots_do_not_repaint_but_commands_still_complete() {
    let directory = crate::project::TemporaryDirectory::new("t04-backend").unwrap();
    let backend = Backend::spawn_in(&directory.0, PathBuf::new(), || {});
    let (_, completed) = backend
        .receive
        .recv_timeout(Duration::from_secs(3))
        .unwrap();
    assert_eq!(completed, None);
    assert!(matches!(
        backend.receive.recv_timeout(Duration::from_millis(120)),
        Err(mpsc::RecvTimeoutError::Timeout)
    ));

    backend
        .send
        .send(Action::Transport(TransportAction::Locate(0)))
        .unwrap();
    let (_, completed) = backend
        .receive
        .recv_timeout(Duration::from_secs(3))
        .unwrap();
    assert_eq!(completed, Some(true));
}
#[test]
fn volatile_diagnostics_refresh_at_most_once_per_second() {
    let processed = std::sync::atomic::AtomicU64::new(0);
    let read = || {
        format!(
            "processed {} blocks",
            processed.fetch_add(1, Ordering::Relaxed)
        )
    };
    let mut volatile = Volatile::default();
    let start = Instant::now();
    let first = volatile.due(start);
    assert!(first);
    assert_eq!(volatile.track(first, 1, read), "processed 0 blocks");
    // The engine counter keeps moving, but polls inside one second publish the same text.
    for poll in 1..33 {
        let due = volatile.due(start + Duration::from_millis(30 * poll));
        assert!(!due);
        assert_eq!(volatile.track(due, 1, read), "processed 0 blocks");
    }
    // A newly attached track is shown immediately.
    assert_eq!(volatile.track(false, 2, read), "processed 1 blocks");
    let due = volatile.due(start + VOLATILE_INTERVAL);
    assert!(due);
    assert_eq!(volatile.track(due, 1, read), "processed 2 blocks");
}
#[test]
fn idle_polls_inside_one_second_publish_no_new_view() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.poll();
    let view = session.view.for_ui();
    for _ in 0..3 {
        session.poll();
        session.poll_autosave(Instant::now());
        assert!(session.view.for_ui() == view);
    }
}
#[test]
fn send_level_previews_are_transient_and_the_commit_is_one_edit() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddBusSend { track: 1 }).unwrap();
    let epoch = session.view.project_epoch;
    let send = session.view.project.tracks[0].sends[0].clone();
    let cursor = session.view.edit_history.cursor;
    session.view.dirty = false;
    let preview = |level| Action::Send {
        epoch,
        track: 1,
        edit: SendEdit::PreviewLevel { id: send.id, level },
    };
    session.apply(preview(-100)).unwrap();
    session.apply(preview(-90)).unwrap();
    assert_eq!(session.view.project.tracks[0].sends[0], send);
    assert!(!session.view.dirty);
    assert_eq!(session.view.edit_history.cursor, cursor);
    assert_eq!(session.send_preview.map(|preview| preview.level), Some(-90));
    session
        .apply(Action::Send {
            epoch,
            track: 1,
            edit: SendEdit::CommitLevel {
                id: send.id,
                level: -90,
            },
        })
        .unwrap();
    assert!(session.send_preview.is_none());
    assert_eq!(session.view.project.tracks[0].sends[0].level, -90);
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    seek(&mut session, cursor).unwrap();
    assert_eq!(session.view.project.tracks[0].sends[0].level, send.level);

    session.apply(preview(-80)).unwrap();
    session
        .apply(Action::Send {
            epoch,
            track: 1,
            edit: SendEdit::CancelPreview,
        })
        .unwrap();
    assert!(session.send_preview.is_none());
    assert_eq!(session.view.project.tracks[0].sends[0].level, send.level);
    session.apply(preview(-70)).unwrap();
    session.apply(Action::New).unwrap();
    assert!(session.send_preview.is_none());
    assert!(SendEdit::CancelPreview.is_preview());
    assert!(!SendEdit::CommitLevel { id: 1, level: 0 }.is_preview());
}
#[test]
fn arrangement_scroll_and_zoom_never_start_an_autosave() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let view = ArrangementView {
        track_height: 44,
        snap: clef_model::midi::Snap::Sixteenth,
        offset: 960,
        zoom_milli: 48_000,
    };
    session.apply(Action::ArrangementView(view)).unwrap();
    assert_eq!(session.view.project.arrangement_view, view);
    assert!(!session.view.dirty);
    session.poll_autosave(session.last_checkpoint + AUTOSAVE_INTERVAL);
    assert!(session.checkpoint.is_none() && session.journal.is_none());
    // The view is saved with the next real autosave.
    session.apply(Action::AddTrack(None)).unwrap();
    session.poll_autosave(session.last_checkpoint + AUTOSAVE_INTERVAL);
    session.finish_checkpoint();
    let recovered = session.journal.as_ref().unwrap().recover().unwrap();
    assert_eq!(recovered.arrangement_view, view);
}
#[test]
fn new_tracks_take_cycling_colours_and_the_roll_view_is_view_state() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    for _ in 0..3 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    let colours: Vec<_> = session
        .view
        .project
        .tracks
        .iter()
        .map(|track| track.colour)
        .collect();
    assert_eq!(
        colours,
        clef_model::project::TRACK_COLOURS[..3]
            .iter()
            .copied()
            .map(Some)
            .collect::<Vec<_>>()
    );
    let path = directory.0.join("Roll.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let roll = clef_model::project::PianoRollView {
        zoom_milli: 150_000,
        row_height: 20,
    };
    session.apply(Action::PianoRollView(roll)).unwrap();
    session.refresh();
    assert!(session.view.view_unsaved && !session.view.dirty);
    assert!(
        session
            .apply(Action::PianoRollView(clef_model::project::PianoRollView {
                row_height: 30,
                ..roll
            }))
            .is_err()
    );
    session.apply(Action::SaveViewBeforeClose).unwrap();
    let saved = Project::read(&path).unwrap();
    assert_eq!(saved.piano_roll_view, roll);
    assert_eq!(
        saved.tracks[2].colour,
        Some(clef_model::project::TRACK_COLOURS[2])
    );
}
#[test]
fn a_view_only_change_is_saved_silently_when_leaving_a_clean_saved_project() {
    let (directory, mut session) = isolated();
    let view = ArrangementView {
        track_height: 44,
        snap: clef_model::midi::Snap::Sixteenth,
        offset: 960,
        zoom_milli: 48_000,
    };
    // Untitled: nothing is written.
    session.apply(Action::New).unwrap();
    session.apply(Action::ArrangementView(view)).unwrap();
    session.refresh();
    assert!(!session.view.view_unsaved);
    session.apply(Action::SaveViewBeforeClose).unwrap();

    let path = directory.0.join("View.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let initial = view;
    let scrolled = ArrangementView {
        offset: 1920,
        ..view
    };
    session.apply(Action::ArrangementView(scrolled)).unwrap();
    session.refresh();
    assert!(session.view.view_unsaved && !session.view.dirty);
    session.apply(Action::SaveViewBeforeClose).unwrap();
    assert_eq!(Project::read(&path).unwrap().arrangement_view, scrolled);
    session.refresh();
    assert!(!session.view.view_unsaved);

    // New also writes the view first; the saved file is then reopened with it.
    session.apply(Action::ArrangementView(initial)).unwrap();
    session.apply(Action::New).unwrap();
    assert_eq!(Project::read(&path).unwrap().arrangement_view, initial);
    session.apply(Action::Open(path.clone())).unwrap();
    assert_eq!(session.view.project.arrangement_view, initial);

    // A dirty project keeps the prompt path: leaving without saving writes nothing.
    session.apply(Action::ArrangementView(scrolled)).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    assert!(session.view.dirty);
    session.apply(Action::New).unwrap();
    assert_eq!(Project::read(&path).unwrap().arrangement_view, initial);
}
#[test]
fn rename_project_moves_the_package_and_refuses_clashes() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    assert!(session.apply(Action::RenameProject("Song".into())).is_err());
    let package = directory.0.join("Draft.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    std::fs::create_dir(directory.0.join("Taken.clef")).unwrap();
    for bad in ["", "  ", ".hidden", "a/b", "Taken", "Taken.clef"] {
        assert!(
            session.apply(Action::RenameProject(bad.into())).is_err(),
            "{bad:?}"
        );
    }
    assert_eq!(session.view.path.as_ref(), Some(&package));
    session
        .apply(Action::RenameProject(" Song One.CLEF ".into()))
        .unwrap();
    let renamed = directory.0.join("Song One.clef");
    assert_eq!(session.view.path.as_ref(), Some(&renamed));
    assert!(clef_model::project::is_package(&renamed) && !package.exists());
    let listed = |path: &PathBuf| {
        let path = path.canonicalize().unwrap_or_else(|_| path.clone());
        session
            .view
            .recents
            .iter()
            .any(|recent| recent.path == path)
    };
    assert!(listed(&renamed), "{}", session.view.history_message);
    assert!(
        !session
            .view
            .recents
            .iter()
            .any(|recent| !recent.path.exists())
    );
    // The renamed project still saves in place.
    session.view.dirty = true;
    save(&mut session, renamed.clone(), true, false).unwrap();
    assert!(!session.view.dirty);
}
#[test]
fn save_writes_a_package_and_converts_an_opened_single_file() {
    let (directory, mut session) = isolated();
    session.apply(Action::AddTrack(None)).unwrap();
    let package = directory.0.join("Package.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    assert!(clef_model::project::is_package(&package));
    let expected = session.view.project.clone();
    session.apply(Action::New).unwrap();
    session.apply(Action::Open(package.clone())).unwrap();
    assert_eq!(session.view.project, expected);
    assert!(recovery::probe(&package) == RecentStatus::Ready);

    // A project saved by an earlier build is a single file: it opens unchanged and
    // becomes a package on its first save (T14 R2).
    let legacy = directory.0.join("Legacy.clef");
    expected.save(&legacy, false).unwrap();
    session.apply(Action::Open(legacy.clone())).unwrap();
    assert_eq!(session.view.project, expected);
    assert!(legacy.is_file());
    session
        .apply(Action::Rename(
            session.view.project.tracks[0].id,
            "Lead".into(),
        ))
        .unwrap();
    save(&mut session, legacy.clone(), true, false).unwrap();
    assert!(clef_model::project::is_package(&legacy));
    assert_eq!(Project::read(&legacy).unwrap().tracks[0].name, "Lead");
    assert!(!session.view.dirty);
}
#[test]
fn stable_ids_survive_reorder_removal_and_reopen_without_workers() {
    let (directory, mut session) = isolated();
    for _ in 0..8 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    session.apply(Action::Rename(1, "Piano".into())).unwrap();
    session.apply(Action::MoveTrack(1, 7)).unwrap();
    assert_eq!(session.view.project.tracks[7].id, 1);
    session.apply(Action::RemoveTracks(vec![4])).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    assert_eq!(session.view.selected, Some(9));
    let path = directory.0.join("Session.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let expected = session.view.project.clone();
    session.apply(Action::New).unwrap();
    session.apply(Action::Open(path)).unwrap();
    assert_eq!(session.view.project, expected);
    assert!(session.runtimes.is_empty());
    assert!(session.jobs.is_empty());
    assert!(!session.view.active);
    assert!(!session.view.dirty);
    let before = session.view.project.clone();
    assert!(
        session
            .apply(Action::Open(directory.0.join("missing.clef")))
            .is_err()
    );
    assert_eq!(session.view.project, before);
}
#[test]
fn buses_outputs_sends_and_bus_removal_refusal_round_trip_without_workers() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddBus { assign: Some(1) }).unwrap();
    assert_eq!(session.view.project.tracks[2].kind, TrackKind::Bus);
    assert_eq!(session.view.project.tracks[0].output, Some(3));
    let history = session.view.edit_history.clone();
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor - 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks.len(), 2);
    assert_eq!(session.view.project.tracks[0].output, None);
    let history = session.view.edit_history.clone();
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor + 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks[2].kind, TrackKind::Bus);
    assert_eq!(session.view.project.tracks[0].output, Some(3));
    let epoch = session.view.project_epoch;
    session
        .apply(Action::SetOutput {
            epoch,
            track: 2,
            output: Some(3),
        })
        .unwrap();
    session
        .apply(Action::Send {
            epoch,
            track: 2,
            edit: SendEdit::Add { target: 3 },
        })
        .unwrap();
    let send = session.view.project.tracks[1].sends[0].id;
    assert!(session.view.project.tracks[1].sends[0].enabled);
    for enabled in [false, true] {
        session
            .apply(Action::Send {
                epoch,
                track: 2,
                edit: SendEdit::SetEnabled { id: send, enabled },
            })
            .unwrap();
        assert_eq!(session.view.project.tracks[1].sends[0].enabled, enabled);
    }
    let silence = session.view.project.tracks[1].sends[0].level;
    session
        .apply(Action::Send {
            epoch,
            track: 2,
            edit: SendEdit::PreviewLevel {
                id: send,
                level: -120,
            },
        })
        .unwrap();
    session
        .apply(Action::Send {
            epoch,
            track: 2,
            edit: SendEdit::CommitLevel {
                id: send,
                level: -120,
            },
        })
        .unwrap();
    assert_eq!(session.view.project.tracks[1].sends[0].level, -120);
    let history = session.view.edit_history.clone();
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor - 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks[1].sends[0].level, silence);
    let history = session.view.edit_history.clone();
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor + 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks[1].sends[0].level, -120);
    assert_eq!(
        session
            .apply(Action::Send {
                epoch,
                track: 2,
                edit: SendEdit::Add { target: 3 },
            })
            .unwrap_err()
            .to_string(),
        "This track already sends to that bus."
    );
    let path = directory.0.join("Routing.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let expected = session.view.project.clone();
    let reopened = Session::with_registry(directory.0.join("quarantine.json"), test_executable());
    let mut reopened = reopened;
    reopened.apply(Action::Open(path)).unwrap();
    assert_eq!(reopened.view.project, expected);
    assert!(reopened.view.project.tracks[2].is_bus());

    assert!(session.apply(Action::RemoveTracks(vec![3])).is_err());
    assert_eq!(
        session
            .apply(Action::RemoveTracks(vec![3]))
            .unwrap_err()
            .to_string(),
        "Bus still has 2 sources. Reassign them before removing it."
    );
    session
        .apply(Action::Send {
            epoch,
            track: 2,
            edit: SendEdit::Remove { id: send },
        })
        .unwrap();
    session
        .apply(Action::SetOutput {
            epoch,
            track: 1,
            output: None,
        })
        .unwrap();
    session
        .apply(Action::SetOutput {
            epoch,
            track: 2,
            output: None,
        })
        .unwrap();
    session.apply(Action::RemoveTracks(vec![3])).unwrap();
    assert_eq!(session.view.project.tracks.len(), 2);
}
#[test]
fn a_bus_is_removed_with_its_sources_but_not_without_them() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddBus { assign: Some(1) }).unwrap();
    let bus = session.view.project.tracks.last().unwrap().id;
    assert!(session.apply(Action::RemoveTracks(vec![bus, 2])).is_err());
    assert_eq!(session.view.project.tracks.len(), 3, "refused as a whole");
    session.apply(Action::RemoveTracks(vec![bus, 1])).unwrap();
    let ids: Vec<u64> = session.view.project.tracks.iter().map(|t| t.id).collect();
    assert_eq!(ids, [2]);
}
#[test]
fn external_changes_and_competing_save_locks_preserve_disk_and_dirty_state() {
    let (directory, mut session) = isolated();
    session.apply(Action::AddTrack(None)).unwrap();
    let path = directory.0.join("Session.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    // T14: another session locks the package's state file.
    let state = clef_model::project::state_path(&path);
    let file = std::fs::OpenOptions::new()
        .read(true)
        .write(true)
        .open(&state)
        .unwrap();
    file.lock().unwrap();
    session.apply(Action::Rename(1, "Unsaved".into())).unwrap();
    assert!(save(&mut session, path.clone(), true, false).is_err());
    assert!(session.view.dirty);
    assert_eq!(Project::read(&path).unwrap().tracks[0].name, "Instrument 1");
    drop(file);
    let mut external = Project::read(&path).unwrap();
    external.tracks[0].name = "External".into();
    external.save(&state, true).unwrap();
    assert!(save(&mut session, path.clone(), true, false).is_err());
    assert_eq!(Project::read(&path).unwrap(), external);
}
#[test]
fn invalid_names_and_identity_operations_are_atomic_and_ui_omits_blobs() {
    let (_, mut session) = isolated();
    session.apply(Action::AddTrack(None)).unwrap();
    assert!(session.apply(Action::Rename(1, "  ".into())).is_err());
    assert!(session.apply(Action::SelectTrack(99, None)).is_err());
    assert!(session.apply(Action::MoveTrack(1, -1)).is_err());
    session.view.project.tracks[0].state = vec![42; 1024].into();
    assert!(session.view.for_ui().project.tracks[0].state.is_empty());
    assert_eq!(session.view.project.tracks[0].state.len(), 1024);
}
#[test]
fn unsupported_configuration_and_missing_devices_are_rejected() {
    let devices = Devices {
        inputs: Vec::new(),
        audio: vec![AudioDevice {
            id: "device".into(),
            name: "Test".into(),
            configurations: vec![AudioRange {
                channels: 2,
                min_rate: 44100,
                max_rate: 48000,
                buffer: SupportedBufferSize::Range { min: 32, max: 512 },
            }],
            current_rate: Some(48000),
        }],
        midi: vec![("midi".into(), "Keyboard".into())],
        default_output: None,
    };
    let mut settings = AudioSettings {
        device: "device".into(),
        midi: vec!["midi".into()],
        ..Default::default()
    };
    assert!(devices.validate(&settings).is_ok());
    settings.rate = 96000;
    assert!(devices.validate(&settings).is_err());
    settings.rate = 48000;
    settings.buffer = 1024;
    assert!(devices.validate(&settings).is_err());
    settings.buffer = 128;
    // T53: a missing enabled MIDI input is reported when audio starts; the others open.
    settings.midi = vec!["missing".into()];
    assert!(devices.validate(&settings).is_ok());
}
