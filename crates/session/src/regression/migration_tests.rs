use super::*;
use clef_model::{midi::Mode, project::TrackMode};
use std::fs;

fn fixtures() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../../fixtures/t20/migration")
}

fn save_as(harness: &mut Harness, path: PathBuf) -> Result<()> {
    harness.apply(Action::Save {
        path,
        replace: false,
        track_name: None,
        use_retained: vec![],
    })
}

#[test]
fn legacy_projects_migrate_through_session_without_rewriting_source() {
    let mut harness = Harness::new("unused-without-plugins".into()).unwrap();
    for version in 1..=8 {
        let name = format!("legacy-v{version}.clef");
        let original = fs::read(fixtures().join(&name)).unwrap();
        let source = harness.root().join(&name);
        fs::write(&source, &original).unwrap();
        harness.apply(Action::Open(source.clone())).unwrap();
        let opened = &harness.snapshot().project;
        let track = &opened.tracks[0];
        let id = if version == 1 { 1 } else { 14 };
        assert_eq!(opened.version, project::PROJECT_VERSION, "{name}");
        assert_eq!(track.id, id, "{name} track ID");
        assert_eq!(opened.next_id, id + 1, "{name} next ID");
        assert_eq!(track.kind, TrackKind::Instrument, "{name} track kind");
        assert_eq!(track.output, None, "{name} default output");
        assert!(track.sends.is_empty() && track.inserts.is_empty(), "{name}");
        assert!(track.colour.is_some(), "{name} default colour");
        assert_eq!(track.record_mode, TrackMode::Global, "{name}");
        assert!(!track.take_lanes.visible, "{name}");
        assert_eq!(opened.format, project::ProjectFormat::default(), "{name}");
        assert_eq!(
            opened.arrangement_view,
            project::ArrangementView::default(),
            "{name}"
        );
        assert_eq!(
            opened.piano_roll_view,
            project::PianoRollView::default(),
            "{name}"
        );
        assert_eq!(opened.midi.mode, Mode::Merge, "{name} embedded MIDI mode");
        assert_eq!(
            opened.record_mode,
            if version == 2 {
                Mode::Replace
            } else {
                Mode::Merge
            },
            "{name} migrated global MIDI mode"
        );
        assert_eq!(
            opened
                .audio
                .as_ref()
                .map(|settings| settings.device.as_str()),
            (version >= 5).then_some("Legacy device"),
            "{name} project audio override"
        );
        if version == 1 {
            let plugin = track.plugin.as_ref().unwrap();
            assert_eq!(plugin.id, "legacy");
            assert_eq!(plugin.path, PathBuf::from("/fixture/Legacy.vst3"));
            assert_eq!(&*track.state, [0, 255, 42], "{name} opaque state");
        }
        harness
            .apply(Action::Rename(id, "Migrated track".into()))
            .unwrap();
        let expected = harness.snapshot().project.clone();
        let destination = harness.root().join(format!("migrated-v{version}.clef"));
        save_as(&mut harness, destination.clone()).unwrap();
        assert!(destination.join(project::PACKAGE_STATE).is_file());
        harness.apply(Action::Open(destination)).unwrap();
        assert_eq!(
            harness.snapshot().project,
            expected,
            "{name} reopened state"
        );
        assert_eq!(fs::read(source).unwrap(), original, "{name} source bytes");
    }
}

fn render(harness: &mut Harness) -> Vec<Frame> {
    harness.start(48_000).unwrap();
    harness
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let mut pcm = Vec::new();
    while pcm.len() < 4096 {
        pcm.extend(harness.advance(73.min(4096 - pcm.len())).unwrap());
    }
    harness.stop().unwrap();
    pcm
}

#[test]
fn package_migration_preserves_exact_media_and_rejected_operations_are_atomic() {
    let mut harness = Harness::new("unused-without-plugins".into()).unwrap();
    let fixture = fixtures().join("audio-v9.clef");
    let project_bytes = fs::read(fixture.join(project::PACKAGE_STATE)).unwrap();
    let media_path = Path::new(project::PACKAGE_AUDIO).join("Pulse.wav");
    let media_bytes = fs::read(fixture.join(&media_path)).unwrap();
    let source = harness.root().join("Source.clef");
    fs::create_dir_all(source.join(project::PACKAGE_AUDIO)).unwrap();
    fs::write(source.join(project::PACKAGE_STATE), &project_bytes).unwrap();
    fs::write(source.join(&media_path), &media_bytes).unwrap();
    harness.apply(Action::Open(source.clone())).unwrap();
    let original = render(&mut harness);
    let active: Vec<_> = original
        .iter()
        .enumerate()
        .filter(|(_, frame)| **frame != [0.0; 2])
        .collect();
    // The dry graph contributes 768 frames of transport lead before the media starts.
    assert_eq!(active, [(768 + 1024, &[0.25, -0.25])], "source PCM impulse");

    harness
        .apply(Action::Rename(4, "Edited audio".into()))
        .unwrap();
    let edited = harness.snapshot().project.clone();
    let history = harness.snapshot().edit_history.cursor;
    for (name, message) in [
        ("invalid-v1-bus.clef", "unknown field `kind`"),
        ("future.clef", "unsupported Clef project version"),
    ] {
        let invalid = harness.root().join(name);
        fs::copy(fixtures().join(name), &invalid).unwrap();
        let error = harness.apply(Action::Open(invalid)).unwrap_err();
        assert!(error.to_string().contains(message), "{name}: {error}");
        assert_eq!(harness.snapshot().path.as_ref(), Some(&source));
        assert_eq!(harness.snapshot().project, edited);
        assert_eq!(harness.snapshot().edit_history.cursor, history);
        assert!(harness.snapshot().dirty);
    }

    let occupied = harness.root().join("Occupied.clef");
    fs::write(&occupied, b"existing bytes").unwrap();
    assert!(save_as(&mut harness, occupied.clone()).is_err());
    assert_eq!(fs::read(occupied).unwrap(), b"existing bytes");
    assert_eq!(harness.snapshot().project, edited);
    assert_eq!(harness.snapshot().path.as_ref(), Some(&source));
    assert_eq!(harness.snapshot().edit_history.cursor, history);
    assert!(harness.snapshot().dirty);

    let destination = harness.root().join("Migrated audio.clef");
    save_as(&mut harness, destination.clone()).unwrap();
    assert_eq!(
        fs::read(destination.join(&media_path)).unwrap(),
        media_bytes
    );
    harness.apply(Action::Open(destination)).unwrap();
    assert_eq!(harness.snapshot().project, edited);
    compare_pcm(&original, &render(&mut harness)).unwrap();
    assert_eq!(
        fs::read(source.join(project::PACKAGE_STATE)).unwrap(),
        project_bytes
    );
    assert_eq!(fs::read(source.join(&media_path)).unwrap(), media_bytes);
}
