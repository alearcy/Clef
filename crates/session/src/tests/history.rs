use super::*;

#[test]
fn track_automation_is_saved_and_undo_restores_the_manual_lane() {
    use clef_model::mixer::automation::{Parameter, Point};
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: clef_model::project::TrackKind::Audio(Default::default()),
            count: 1,
            name: "Automation".into(),
            plugin: None,
        })
        .unwrap();
    let track = session.view.project.tracks[0].id;
    let epoch = session.view.project_epoch;
    let cursor = session.view.edit_history.cursor;
    let parameter = Parameter::Volume;
    session
        .apply(Action::WriteAutomation {
            epoch,
            track,
            parameter,
            points: vec![
                Point {
                    tick: 120,
                    value: 0,
                },
                Point {
                    tick: 240,
                    value: -80,
                },
            ],
        })
        .unwrap();
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    let version = session.view.edit_history.version;
    session
        .apply(Action::SeekHistory {
            version,
            target: cursor,
        })
        .unwrap();
    assert!(
        session
            .track(track)
            .unwrap()
            .automation
            .lane(parameter)
            .is_empty()
    );
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: cursor + 1,
        })
        .unwrap();
    let path = directory.0.join("Automation.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    session.apply(Action::Open(path)).unwrap();
    let lane = session.track(track).unwrap().automation.lane(parameter);
    assert_eq!(lane.value_at(119), None);
    assert_eq!(lane.value_at(180), Some(-40.0));
    assert_eq!(lane.value_at(2_000), Some(-80.0));
}

#[test]
fn mixer_preview_is_transient_and_commit_has_one_undo_entry() {
    use clef_model::mixer::{Control, Target};
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let target = Target::Track(1);
    let initial = session.view.edit_history.cursor;
    let change = MixChange {
        epoch: session.view.project_epoch,
        target,
        control: Control::Gain,
        value: 80,
    };
    session.apply(Action::PreviewMix(Some(change))).unwrap();
    session
        .apply(Action::PreviewMix(Some(MixChange {
            value: 100,
            ..change
        })))
        .unwrap();
    assert_eq!(session.view.project.mix(target).unwrap().trim, 0);
    assert_eq!(session.view.edit_history.cursor, initial);
    session.apply(Action::PreviewMix(None)).unwrap();
    session.apply(Action::CommitMix(change)).unwrap();
    assert_eq!(session.view.project.mix(target).unwrap().trim, 80);
    assert_eq!(session.view.edit_history.cursor, initial + 1);
    seek(&mut session, initial).unwrap();
    assert_eq!(session.view.project.mix(target).unwrap().trim, 0);
    seek(&mut session, initial + 1).unwrap();
    assert_eq!(session.view.project.mix(target).unwrap().trim, 80);
    assert!(
        session
            .apply(Action::CommitMix(MixChange {
                epoch: change.epoch.wrapping_add(1),
                value: 0,
                ..change
            }))
            .is_err()
    );
    assert_eq!(session.view.project.mix(target).unwrap().trim, 80);
}
#[test]
fn arrangement_edit_history_is_atomic_and_view_settings_round_trip() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let apply = |session: &mut Session, edit| {
        session.apply(Action::EditClips {
            expected: session.view.project.midi.clone(),
            edit,
        })
    };
    apply(
        &mut session,
        ClipEdit::Create {
            track: 1,
            start: 0,
            end: 960,
        },
    )
    .unwrap();
    let id = session.view.clip_edit_selection.as_ref().unwrap()[0];
    let settings = ArrangementView {
        track_height: 44,
        snap: clef_model::midi::Snap::Sixteenth,
        offset: 240,
        zoom_milli: 72_000,
    };
    session.apply(Action::ArrangementView(settings)).unwrap();
    let path = directory.0.join("Arrangement.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let saved_cursor = session.view.edit_history.cursor;
    let old = session.view.project.midi.clone();
    apply(
        &mut session,
        ClipEdit::Move {
            destinations: vec![(id, 2)],
            delta: 240,
        },
    )
    .unwrap();
    assert!(
        session
            .apply(Action::EditClips {
                expected: old,
                edit: ClipEdit::Delete(vec![id])
            })
            .is_err()
    );
    assert_eq!(session.view.edit_history.labels.last(), Some(&"Move Clips"));
    assert_eq!(session.view.project.midi.find_clip(id).unwrap().0, 2);
    seek(&mut session, saved_cursor).unwrap();
    assert!(!session.view.dirty);
    assert_eq!(session.view.project.midi.find_clip(id).unwrap().0, 1);
    seek(&mut session, saved_cursor + 1).unwrap();
    assert_eq!(session.view.project.midi.find_clip(id).unwrap().0, 2);
    session.apply(Action::Open(path)).unwrap();
    assert_eq!(session.view.project.arrangement_view, settings);
    assert_eq!(session.view.project.midi.find_clip(id).unwrap().0, 1);
}
#[test]
fn history_seeks_across_track_edits_and_preserves_saved_revision() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session
        .apply(Action::AddTrack(Some((1, "Strings".into()))))
        .unwrap();
    let saved = directory.0.join("Saved.clef");
    save(&mut session, saved.clone(), false, false).unwrap();
    let at_save = session.view.edit_history.cursor;
    assert_eq!(
        session.view.edit_history.labels,
        ["Add Track", "Rename Track", "Add Track"]
    );
    session.apply(Action::MoveTrack(2, -1)).unwrap();
    session.apply(Action::RemoveTracks(vec![1])).unwrap();

    seek(&mut session, at_save).unwrap();
    assert_eq!(
        session.view.project.tracks,
        Project::read(&saved).unwrap().tracks
    );
    assert!(!session.view.dirty);
    let stale = session.view.edit_history.version;
    let copy = directory.0.join("Copy.clef");
    save(&mut session, copy.clone(), false, false).unwrap();
    assert_eq!(session.view.edit_history.labels.len(), 5);
    seek(&mut session, 5).unwrap();
    assert_eq!(
        session
            .view
            .project
            .tracks
            .iter()
            .map(|track| track.id)
            .collect::<Vec<_>>(),
        [2]
    );
    assert!(session.view.dirty);
    assert!(
        session
            .apply(Action::SeekHistory {
                version: stale,
                target: at_save
            })
            .is_err()
    );
    seek(&mut session, at_save).unwrap();
    session.apply(Action::MoveTrack(2, 0)).unwrap();
    assert_eq!(session.view.edit_history.labels.len(), 5);
    session.apply(Action::Rename(2, "Piano".into())).unwrap();
    assert_eq!(session.view.edit_history.labels.len(), 4);
    assert!(seek(&mut session, 5).is_err());
    assert!(
        session
            .apply(Action::Open(directory.0.join("Missing.clef")))
            .is_err()
    );
    assert_eq!(session.view.edit_history.labels.len(), 4);
    session.apply(Action::Open(copy)).unwrap();
    assert!(session.view.edit_history.labels.is_empty());
    assert!(!session.view.dirty);
}
#[test]
fn a_piano_roll_gesture_is_one_persisted_undo_step() {
    use clef_model::midi::{Event, EventChange, Message};
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session
        .apply(Action::EditClips {
            expected: session.view.project.midi.clone(),
            edit: ClipEdit::Create {
                track: 1,
                start: 0,
                end: 960,
            },
        })
        .unwrap();
    let cursor = session.view.edit_history.cursor;
    let before = session.view.project.midi.clone();
    let clip = before.clips(1)[0].id();
    let edit = ClipEdit::EditEvents {
        take: None,
        clip,
        label: "Draw MIDI Events",
        changes: vec![
            EventChange::Insert(Event {
                tick: 120,
                order: 0,
                message: Message::Note {
                    channel: 1,
                    key: 60,
                    velocity: 92,
                    end: 240,
                    release: 0,
                    release_order: 0,
                },
            }),
            EventChange::Insert(Event {
                tick: 120,
                order: 0,
                message: Message::CurvedControl {
                    bytes: [0xb1, 11, 75],
                    bend: -25,
                },
            }),
        ],
    };
    session
        .apply(Action::EditClips {
            expected: before.clone(),
            edit: edit.clone(),
        })
        .unwrap();
    let after = session.view.project.midi.clone();
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    assert!(
        session
            .apply(Action::EditClips {
                expected: before.clone(),
                edit
            })
            .is_err()
    );
    seek(&mut session, cursor).unwrap();
    assert_eq!(session.view.project.midi, before);
    seek(&mut session, cursor + 1).unwrap();
    assert_eq!(session.view.project.midi, after);
    let path = directory.0.join("Piano Roll.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    assert_eq!(Project::read(&path).unwrap().midi, after);
}
#[test]
fn history_preserves_unrelated_settings_and_checks_transport() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let old_range = session.view.project.timeline.loop_range;
    let range = old_range.map(|tick| tick + 960);
    session
        .apply(Action::Transport(TransportAction::SetLoopRange(range)))
        .unwrap();
    session
        .apply(Action::Transport(TransportAction::ToggleClick))
        .unwrap();
    let click = session.view.project.timeline.click;
    session.view.transport.phase = TransportPhase::Playing;
    assert!(seek(&mut session, 0).is_err());
    session.view.transport.phase = TransportPhase::Stopped;
    session.view.transport.pending = true;
    assert!(seek(&mut session, 0).is_err());
    session.view.transport.pending = false;
    session.view.recording = true;
    assert!(seek(&mut session, 0).is_err());
    session.view.recording = false;
    seek(&mut session, 0).unwrap();
    assert_eq!(session.view.project.timeline.loop_range, old_range);
    assert_eq!(session.view.project.timeline.click, click);
    assert!(session.view.dirty);
    seek(&mut session, 1).unwrap();
    assert_eq!(session.view.project.timeline.loop_range, range);
}
#[test]
fn history_restores_removed_midi_and_unavailable_instrument() {
    use clef_model::midi::{Event, Message};
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let identity = plugin(directory.0.join("Missing.vst3"), "missing");
    let track = &mut session.view.project.tracks[0];
    track.plugin = Some(identity.clone());
    track.state = vec![42].into();
    let midi = Arc::make_mut(&mut session.view.project.midi);
    midi.record(
        1,
        Mode::NewTake,
        [0, 960],
        vec![vec![Event {
            tick: 0,
            order: 0,
            message: Message::Control([0xb0, 1, 64]),
        }]],
        false,
    )
    .unwrap();
    let expected = session.view.project.clone();
    session.quarantine(identity, "fixture quarantine".into());
    session.apply(Action::RemoveTracks(vec![1])).unwrap();
    assert!(session.view.project.midi.tracks.is_empty());
    seek(&mut session, 1).unwrap();
    assert_eq!(session.view.project, expected);
    assert!(session.jobs.is_empty());
    assert!(session.view.tracks[0].status == "Quarantined");
    seek(&mut session, 2).unwrap();
    assert!(session.view.project.tracks.is_empty());
    assert!(session.view.project.midi.tracks.is_empty());
}
#[test]
fn history_seek_is_atomic_when_an_instrument_has_unjournaled_changes() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let before = InstrumentState::from(&session.view.project.tracks[0]);
    session.view.project.tracks[0].plugin =
        Some(plugin(directory.0.join("Missing.vst3"), "missing"));
    session.view.project.tracks[0].state = vec![1].into();
    let after = InstrumentState::from(&session.view.project.tracks[0]);
    session.record_edit(Edit::Instrument {
        id: 1,
        before,
        after,
        editor: false,
    });
    session.apply(Action::Rename(1, "Piano".into())).unwrap();
    seek(&mut session, 0).unwrap();
    assert!(session.view.project.tracks.is_empty());
    seek(&mut session, 3).unwrap();
    assert_eq!(session.view.project.tracks[0].state[..], [1]);
    session.view.project.tracks[0].state = vec![2].into();
    assert!(seek(&mut session, 0).is_err());
    assert_eq!(session.view.edit_history.cursor, 3);
    assert_eq!(session.view.project.tracks[0].name, "Piano");
    assert_eq!(session.view.project.tracks[0].state[..], [2]);
}
#[test]
fn t27_audio_edits_are_undo_steps_and_a_comp_edit_or_undo_ends_the_solo() {
    use clef_model::audio::PartEdit;
    let (directory, mut session) = isolated();
    let (track, part) = audio_takes_track(&mut session);
    // Shown take lanes are part of an audio track's valid state (every edit validates).
    session
        .apply(Action::TrackView {
            track,
            lanes: clef_model::project::TakeLanes {
                visible: true,
                lanes: Vec::new(),
            },
        })
        .unwrap();
    let cursor = session.edits.cursor();
    let fade = PartEdit::Fade {
        part,
        out: false,
        frames: 4_800,
    };
    session.apply(Action::EditAudioParts(fade.clone())).unwrap();
    assert_eq!(session.edits.cursor(), cursor + 1);
    session.apply(Action::EditAudioParts(fade)).unwrap();
    assert_eq!(session.edits.cursor(), cursor + 1, "no change, no step");
    session
        .apply(Action::SoloTake {
            track,
            take: Some(1),
        })
        .unwrap();
    assert_eq!(session.view.solo_takes.get(&track), Some(&1));
    assert_eq!(session.edits.cursor(), cursor + 1, "solo is not an edit");
    assert!(
        session
            .apply(Action::SoloTake {
                track,
                take: Some(2)
            })
            .is_err()
    );
    session
        .apply(Action::EditAudioParts(PartEdit::Comp {
            track,
            range: [0, 24_000],
            take: 1,
        }))
        .unwrap();
    assert!(
        session.view.solo_takes.is_empty(),
        "a comp edit ends the solo"
    );
    session
        .apply(Action::SoloTake {
            track,
            take: Some(0),
        })
        .unwrap();
    seek(&mut session, cursor).unwrap();
    assert!(session.view.solo_takes.is_empty(), "undo ends the solo");
    let restored = &session.view.project.audio_parts.parts(track)[0];
    assert_eq!(restored.fade_in.frames, 0);
    assert_eq!(restored.take_count(), 2);

    session
        .apply(Action::AudioTakeToNewTrack { track, take: 1 })
        .unwrap();
    let tracks = &session.view.project.tracks;
    assert_eq!(tracks.len(), 2);
    assert_eq!(tracks[1].name, "Take 2");
    let copy = session.view.project.audio_parts.parts(tracks[1].id);
    assert_eq!(
        (
            copy.len(),
            copy[0].start_frame(&session.audio_grid().unwrap())
        ),
        (1, 100)
    );
    assert!(copy[0].takes.is_none());
    seek(&mut session, cursor).unwrap();
    assert_eq!(session.view.project.tracks.len(), 1);

    session
        .apply(Action::Transport(TransportAction::SetAudioRecordMode(
            Mode::NewTake,
        )))
        .unwrap();
    assert_eq!(session.view.project.audio_record_mode, Mode::NewTake);
    assert_eq!(
        session.view.project.record_mode,
        Mode::Merge,
        "MIDI keeps its own"
    );
    session.apply(Action::SetAntiClick(true)).unwrap();
    assert!(session.view.anti_click);
    assert!(
        editing::Editing::read(directory.0.join("editing.json"))
            .0
            .anti_click
    );
}
#[test]
fn audio_tracks_are_sources_without_instruments_and_removal_undoes_their_parts() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session
        .apply(Action::AddTracks {
            kind: TrackKind::Audio(Default::default()),
            count: 2,
            name: String::new(),
            plugin: None,
        })
        .unwrap();
    let tracks = &session.view.project.tracks;
    assert_eq!(
        tracks.iter().map(|t| t.name.as_str()).collect::<Vec<_>>(),
        ["Audio 1", "Audio 2"]
    );
    assert!(tracks.iter().all(|t| t.is_audio() && t.is_source()));
    let id = tracks[0].id;
    let plugin = plugin(
        PathBuf::from("/Library/Audio/Plug-Ins/VST3/Synth.vst3"),
        "synth",
    );
    assert!(session.request_load(id, Some(plugin)).is_err());

    add_audio_part(&mut session, id);
    session.view.project.validate().unwrap();
    let with_parts = session.view.project.clone();
    session.apply(Action::RemoveTracks(vec![id])).unwrap();
    assert!(session.view.project.audio_parts.parts(id).is_empty());
    let cursor = session.view.edit_history.cursor;
    seek(&mut session, cursor - 1).unwrap();
    assert_eq!(session.view.project.audio_parts, with_parts.audio_parts);
    assert_eq!(session.view.project.tracks, with_parts.tracks);
}
#[test]
fn import_converts_onto_a_new_audio_track_reports_refusals_and_undoes_in_one_step() {
    let (directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    let unsaved = session.apply(Action::ImportAudio {
        files: vec![directory.0.join("x.wav")],
        track: None,
        at: 0,
    });
    assert!(unsaved.is_err(), "media live in a saved package");
    let package = directory.0.join("Import.clef");
    save(&mut session, package.clone(), false, false).unwrap();
    session.worker_rate = 48_000;
    let source = directory.0.join("Source.wav");
    let spec = hound::WavSpec {
        channels: 2,
        sample_rate: 44_100,
        bits_per_sample: 16,
        sample_format: hound::SampleFormat::Int,
    };
    let mut writer = hound::WavWriter::create(&source, spec).unwrap();
    for _ in 0..22_050 * 2 {
        writer.write_sample(8_000_i16).unwrap();
    }
    writer.finalize().unwrap();
    let notes = directory.0.join("Notes.txt");
    std::fs::write(&notes, b"not audio").unwrap();
    session
        .apply(Action::ImportAudio {
            files: vec![source, notes],
            track: None,
            at: 1920,
        })
        .unwrap();
    assert!(session.view.import.is_some());
    let deadline = Instant::now() + Duration::from_secs(20);
    while session.view.import.is_some() && Instant::now() < deadline {
        session.poll();
        std::thread::sleep(Duration::from_millis(5));
    }
    let report = session.view.import_report.clone().unwrap();
    assert_eq!(report.imported, 1);
    assert_eq!(
        report.refused,
        [("Notes.txt".to_string(), "Unsupported format".to_string())]
    );
    let track = session.view.project.tracks.last().unwrap().clone();
    assert_eq!(track.name, "Source");
    assert_eq!(
        track.kind.audio().unwrap().format,
        clef_model::project::ChannelFormat::Stereo
    );
    let parts = session.view.project.audio_parts.clone();
    let media = &parts.media[0];
    assert_eq!(
        (media.file.as_str(), media.rate, media.channels),
        ("Source.wav", 48_000, 2)
    );
    assert!(
        (23_900..=24_100).contains(&media.frames),
        "{}",
        media.frames
    );
    assert_eq!(parts.parts(track.id)[0].start, 1920);
    assert!(package.join("Audio").join("Source.wav").is_file());
    assert!(package.join("Peaks").join("Source.wav.peaks").is_file());
    assert!(session.view.missing_media.is_empty());
    assert_eq!(
        *session.view.edit_history.labels.last().unwrap(),
        "Import Audio"
    );

    let cursor = session.view.edit_history.cursor;
    seek(&mut session, cursor - 1).unwrap();
    assert!(session.view.project.tracks.iter().all(|t| t.id != track.id));
    assert!(session.view.project.audio_parts.media.is_empty());
    seek(&mut session, cursor).unwrap();
    assert_eq!(session.view.project.audio_parts, parts);
    assert_eq!(session.view.project.tracks.last().unwrap(), &track);
}
#[test]
fn audio_part_edits_are_one_undo_step_and_new_tracks_take_the_next_free_inputs() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    // No input runs, so the channel count is unknown and inputs keep counting up.
    session
        .apply(Action::AddAudioTracks {
            count: 2,
            name: "Vox".into(),
            format: clef_model::project::ChannelFormat::Mono,
            next_free: true,
        })
        .unwrap();
    session
        .apply(Action::AddAudioTracks {
            count: 2,
            name: String::new(),
            format: clef_model::project::ChannelFormat::Stereo,
            next_free: true,
        })
        .unwrap();
    let inputs: Vec<_> = session
        .view
        .project
        .tracks
        .iter()
        .map(|t| (t.name.clone(), t.kind.audio().unwrap().input))
        .collect();
    assert_eq!(
        inputs,
        [
            ("Vox 1".into(), Some(0)),
            ("Vox 2".into(), Some(1)),
            ("Audio 3".into(), Some(2)),
            ("Audio 4".into(), Some(4)),
        ],
        "stereo pairs start on the next free even channel after the used ones"
    );
    let id = session.view.project.tracks[0].id;
    add_audio_part(&mut session, id);
    let part = session.view.project.audio_parts.parts(id)[0].id;
    session
        .apply(Action::EditAudioParts(clef_model::audio::PartEdit::Split {
            parts: vec![part],
            tick: 480,
        }))
        .unwrap();
    assert_eq!(session.view.project.audio_parts.parts(id).len(), 2);
    assert_eq!(
        *session.view.edit_history.labels.last().unwrap(),
        "Split Audio Parts"
    );
    let cursor = session.view.edit_history.cursor;
    seek(&mut session, cursor - 1).unwrap();
    assert_eq!(session.view.project.audio_parts.parts(id).len(), 1);
}
#[test]
fn audio_track_settings_change_as_one_undo_step_each() {
    let (_directory, mut session) = isolated();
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
    let before = session.view.project.tracks[0].kind.audio().unwrap();
    let stereo = clef_model::project::AudioTrack {
        format: clef_model::project::ChannelFormat::Stereo,
        input: Some(2),
        monitor: clef_model::project::Monitor::On,
    };
    session.apply(Action::SetAudioTrack(id, stereo)).unwrap();
    assert_eq!(session.view.project.tracks[0].kind.audio(), Some(stereo));
    assert_eq!(
        *session.view.edit_history.labels.last().unwrap(),
        "Change Audio Input"
    );
    let cursor = session.view.edit_history.cursor;
    seek(&mut session, cursor - 1).unwrap();
    assert_eq!(session.view.project.tracks[0].kind.audio(), Some(before));
    let bus_like = session.apply(Action::SetAudioTrack(id + 100, stereo));
    assert!(bus_like.is_err());
    let invalid = clef_model::project::AudioTrack {
        input: Some(5000),
        ..stereo
    };
    assert!(session.apply(Action::SetAudioTrack(id, invalid)).is_err());
}
#[test]
fn removing_several_tracks_is_one_undo_step_that_restores_order_and_clips() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    for _ in 0..4 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    session
        .apply(Action::EditClips {
            expected: session.view.project.midi.clone(),
            edit: ClipEdit::Create {
                track: 3,
                start: 0,
                end: 960,
            },
        })
        .unwrap();
    let before = session.view.project.clone();
    let cursor = session.view.edit_history.cursor;
    session.apply(Action::SelectTrack(3, None)).unwrap();
    session.apply(Action::RemoveTracks(vec![3, 1])).unwrap();
    let ids: Vec<u64> = session.view.project.tracks.iter().map(|t| t.id).collect();
    assert_eq!(ids, [2, 4]);
    assert!(session.view.project.midi.clips(3).is_empty());
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    assert_eq!(
        session.view.edit_history.labels.last(),
        Some(&"Remove Tracks")
    );
    assert_eq!(
        session.view.selected,
        Some(2),
        "the track in the first removed place"
    );
    seek(&mut session, cursor).unwrap();
    assert_eq!(session.view.project.tracks, before.tracks);
    assert_eq!(session.view.project.midi, before.midi);
    seek(&mut session, cursor + 1).unwrap();
    let ids: Vec<u64> = session.view.project.tracks.iter().map(|t| t.id).collect();
    assert_eq!(ids, [2, 4]);
}
#[test]
fn add_send_to_new_bus_is_one_undo_step() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    let source = session.view.project.tracks[0].id;
    session.apply(Action::AddBusSend { track: source }).unwrap();
    let bus = session.view.project.tracks.last().unwrap().id;
    assert!(session.view.project.tracks.last().unwrap().is_bus());
    let send = session.view.project.tracks[0].sends[0].clone();
    assert_eq!(send.target, bus);
    assert_eq!(send.id, bus + 1);
    assert_eq!(session.view.selected, Some(source));
    let history = session.view.edit_history.clone();
    assert_eq!(history.labels.last(), Some(&"New Bus Send"));
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor - 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks.len(), 1);
    assert!(session.view.project.tracks[0].sends.is_empty());
    let history = session.view.edit_history.clone();
    session
        .apply(Action::SeekHistory {
            version: history.version,
            target: history.cursor + 1,
        })
        .unwrap();
    assert!(session.view.project.tracks.last().unwrap().is_bus());
    assert_eq!(session.view.project.tracks[0].sends, vec![send]);
}
#[test]
fn record_modes_use_track_overrides_and_are_undoable() {
    let (_directory, mut session) = isolated();
    session.apply(Action::New).unwrap();
    session.apply(Action::AddTrack(None)).unwrap();
    session
        .apply(Action::Transport(TransportAction::SetRecordMode(
            Mode::NewTake,
        )))
        .unwrap();
    session
        .apply(Action::Transport(TransportAction::SetTrackRecordMode(
            1,
            TrackMode::Replace,
        )))
        .unwrap();
    assert_eq!(session.view.project.record_mode, Mode::NewTake);
    assert_eq!(
        session.view.project.tracks[0].record_mode,
        TrackMode::Replace
    );
    assert_eq!(session.view.project.midi.mode, Mode::Merge);
    let cursor = session.view.edit_history.cursor;
    assert_eq!(cursor, 3);
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: 2,
        })
        .unwrap();
    assert_eq!(
        session.view.project.tracks[0].record_mode,
        TrackMode::Global
    );
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: 1,
        })
        .unwrap();
    assert_eq!(session.view.project.record_mode, Mode::Merge);
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: 3,
        })
        .unwrap();
    assert_eq!(session.view.project.record_mode, Mode::NewTake);
    assert_eq!(
        session.view.project.tracks[0].record_mode,
        TrackMode::Replace
    );
}
#[test]
fn comp_actions_are_one_step_and_take_to_new_track_is_undoable() {
    let (_directory, mut session) = isolated();
    take_fixture(&mut session);
    let expected = session.view.project.midi.clone();
    let cursor = session.view.edit_history.cursor;
    session
        .apply(Action::CompEdit {
            expected,
            track: 1,
            lane: 0,
            edit: CompEdit::UseWholeTake,
        })
        .unwrap();
    assert_eq!(session.view.edit_history.cursor, cursor + 1);
    assert_eq!(
        session.view.edit_history.labels.last().copied(),
        Some("Use whole take")
    );
    let clip = &session.view.project.midi.clips(1)[0];
    assert_eq!(clip.sections.len(), 1);
    assert_eq!(clip.sections[0].take, clip.takes[0].id);
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: cursor,
        })
        .unwrap();
    let clip = &session.view.project.midi.clips(1)[0];
    assert_eq!(clip.sections.last().unwrap().take, clip.takes[1].id);

    let expected = session.view.project.midi.clone();
    session
        .apply(Action::TakeToNewTrack {
            expected,
            track: 1,
            lane: 1,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks.len(), 2);
    assert!(session.view.project.tracks[1].plugin.is_none());
    assert_eq!(session.view.project.midi.clips(2).len(), 1);
    assert_eq!(
        session.view.edit_history.labels.last().copied(),
        Some("Take to New Track")
    );
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target: cursor,
        })
        .unwrap();
    assert_eq!(session.view.project.tracks.len(), 1);
    assert!(session.view.project.midi.clips(2).is_empty());
}
#[test]
fn comp_edits_apply_while_the_transport_plays() {
    let (_directory, mut session) = isolated();
    take_fixture(&mut session);
    session.view.transport.phase = TransportPhase::Playing;
    let expected = session.view.project.midi.clone();
    session
        .apply(Action::CompEdit {
            expected,
            track: 1,
            lane: 0,
            edit: CompEdit::UseWholeTake,
        })
        .unwrap();
    let clip = &session.view.project.midi.clips(1)[0];
    assert_eq!(clip.sections.len(), 1);
    assert_eq!(clip.sections[0].take, clip.takes[0].id);
    session.view.transport.phase = TransportPhase::Stopped;
    let target = session.view.edit_history.cursor - 1;
    session
        .apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target,
        })
        .unwrap();
    assert_eq!(
        session.view.project.midi.clips(1)[0]
            .sections
            .last()
            .unwrap()
            .take,
        session.view.project.midi.clips(1)[0].takes[1].id
    );
}
#[test]
fn take_lane_view_state_is_saved_but_not_undoable() {
    let (directory, mut session) = isolated();
    take_fixture(&mut session);
    let lanes = TakeLanes {
        visible: true,
        lanes: vec![clef_model::project::TakeLane {
            name: Some("Close".into()),
            height: 64,
        }],
    };
    let cursor = session.view.edit_history.cursor;
    session
        .apply(Action::TrackView {
            track: 1,
            lanes: lanes.clone(),
        })
        .unwrap();
    assert_eq!(session.view.project.tracks[0].take_lanes, lanes);
    assert_eq!(session.view.edit_history.cursor, cursor);
    assert!(session.view.dirty);
    let path = directory.0.join("Takes.clef");
    save(&mut session, path.clone(), false, false).unwrap();
    let expected = session.view.project.clone();
    session.apply(Action::New).unwrap();
    session.apply(Action::Open(path)).unwrap();
    assert_eq!(session.view.project, expected);
    assert_eq!(session.view.project.tracks[0].take_lanes, lanes);
}
