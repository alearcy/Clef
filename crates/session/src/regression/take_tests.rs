//! T20 regression scenarios (take): audio slip and Solo Take (M63), audio Take to
//! New Track and Delete Take (M66), and the MIDI lane comp plus Edit Take workflow (M28).
//!
//! Every behavior under test runs through `Session::apply`. Fixtures are written as project
//! packages with integer 24-bit media, then opened through the session; audio is rendered by
//! the device-free manual engine and compared with exact decoded-PCM oracles.
use super::*;
use clef_model::audio::{
    AudioPart, Media, PartEdit, Takes,
    fade::{Fade, db_gain},
    takes::{Region, Take as AudioTake},
};
use clef_model::midi::{ClipEdit, CompEdit, Event, EventChange, Message};
use clef_model::mixer::{Control, Target};
use clef_model::project::{AudioTrack, ChannelFormat};

const RATE: u32 = 48_000;
/// Frames of each media file and of the part window.
const PART: u64 = 2048;
/// Frames rendered per check: the part, its silent tail and partition remainders.
const RENDER: usize = 4096;
/// Output frames before song frame 0 when the manual engine plays an audio-only session from
/// the start at 48 kHz. Pinned, not measured per run, so an alignment change fails the oracle.
const LEAD: u64 = 768;
/// An uneven partition, so block boundaries never line up with part or slip edges.
const PARTITION: usize = 73;
const TRACK: u64 = 1;
const MEDIA_A: u64 = 2;
const MEDIA_B: u64 = 3;
const PART_ID: u64 = 4;
/// Take 2's slip in the fixtures that start slipped (M66).
const SLIP_B: i64 = 100;

/// Take 1's media: a rising ramp, right channel inverted at half level.
fn pattern_a(frame: u64) -> [i32; 2] {
    let value = (frame as i32 + 1) * 64;
    [value, -value / 2]
}

/// Take 2's media: a different, non-monotonic pattern with the opposite polarity.
fn pattern_b(frame: u64) -> [i32; 2] {
    let value = ((frame * 37 % 509) as i32 + 1) * 256;
    [-value, value]
}

/// The engine's decoded sample at a clip gain: 24-bit integer scaled by 2^-23 (exact), then
/// one f32 multiply by the clip level, as the disk reader does. Unity gain is exact.
fn decoded(sample: [i32; 2], gain: i16) -> Frame {
    let scale = 1.0 / (1_i64 << 23) as f32;
    let level = db_gain(gain) as f32;
    sample.map(|value| value as f32 * scale * level)
}

/// What a take plays at content frame `frame` of the part window (silence where slip moved
/// its audio away).
fn take_frame(pattern: fn(u64) -> [i32; 2], slip: i64, gain: i16, frame: u64) -> Frame {
    let source = frame as i64 - slip;
    if (0..PART as i64).contains(&source) {
        decoded(pattern(source as u64), gain)
    } else {
        [0.0; 2]
    }
}

/// The full render of one audio track playing `content` over the part window from song 0,
/// after the engine's fixed play-start lead.
fn expected(content: impl Fn(u64) -> Frame) -> Vec<Frame> {
    (0..RENDER as u64)
        .map(|frame| {
            if (LEAD..LEAD + PART).contains(&frame) {
                content(frame - LEAD)
            } else {
                [0.0; 2]
            }
        })
        .collect()
}

fn write_wav(path: &Path, pattern: fn(u64) -> [i32; 2]) {
    let mut wav = hound::WavWriter::create(
        path,
        hound::WavSpec {
            channels: 2,
            sample_rate: RATE,
            bits_per_sample: 24,
            sample_format: hound::SampleFormat::Int,
        },
    )
    .unwrap();
    for frame in 0..PART {
        for sample in pattern(frame) {
            wav.write_sample(sample).unwrap();
        }
    }
    wav.finalize().unwrap();
}

fn region(media: u64) -> Region {
    Region {
        media,
        offset: 0,
        at: 0,
        frames: PART,
        gain: 0,
        fade_in: Fade::NONE,
        fade_out: Fade::NONE,
    }
}

/// A stereo audio track whose one part has two takes: take 1 plays media A and is the comp,
/// take 2 plays media B slipped by `slip_b`. The part uses `clip_gain`.
fn audio_takes_package(harness: &mut Harness, slip_b: i64, clip_gain: i16) -> PathBuf {
    let mut project = Project::default();
    project.tracks.push(clef_model::project::Track {
        id: TRACK,
        name: "Vocal".into(),
        plugin: None,
        colour: None,
        instrument_bypassed: false,
        instrument_offline: false,
        midi_input: Default::default(),
        record_mode: Default::default(),
        kind: TrackKind::Audio(AudioTrack {
            format: ChannelFormat::Stereo,
            ..Default::default()
        }),
        output: None,
        sends: vec![],
        mix: Default::default(),
        automation: Default::default(),
        inserts: vec![],
        take_lanes: Default::default(),
        state: Default::default(),
    });
    let parts = Arc::make_mut(&mut project.audio_parts);
    for (id, file) in [(MEDIA_A, "A.wav"), (MEDIA_B, "B.wav")] {
        parts.media.push(Media {
            id,
            file: file.into(),
            channels: 2,
            rate: RATE,
            frames: PART,
        });
    }
    parts.tracks.insert(
        TRACK,
        vec![AudioPart {
            id: PART_ID,
            media: MEDIA_A,
            start: 0,
            offset: 0,
            frames: PART,
            gain: clip_gain,
            takes: Some(Box::new(Takes::new(
                vec![
                    AudioTake {
                        regions: vec![region(MEDIA_A)],
                        slip: 0,
                    },
                    AudioTake {
                        regions: vec![region(MEDIA_B)],
                        slip: slip_b,
                    },
                ],
                0,
            ))),
            ..Default::default()
        }],
    );
    project.next_id = PART_ID + 1;
    let path = harness.root().join("Takes.clef");
    project.save_package(&path, false, None).unwrap();
    let audio = path.join(project::PACKAGE_AUDIO);
    write_wav(&audio.join("A.wav"), pattern_a);
    write_wav(&audio.join("B.wav"), pattern_b);
    harness.apply(Action::Open(path.clone())).unwrap();
    assert!(!harness.snapshot().dirty, "fixture opens clean");
    path
}

/// Start fresh workers, play from the song start in uneven blocks, and stop.
fn render(harness: &mut Harness) -> Vec<Frame> {
    harness.start(RATE).unwrap();
    harness
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let mut audio = Vec::with_capacity(RENDER);
    while audio.len() < RENDER {
        audio.extend(
            harness
                .advance(PARTITION.min(RENDER - audio.len()))
                .unwrap(),
        );
    }
    harness.stop().unwrap();
    audio
}

fn seek(harness: &mut Harness, target: usize) {
    let version = harness.snapshot().edit_history.version;
    harness
        .apply(Action::SeekHistory { version, target })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, target);
}

fn last_label(harness: &Harness) -> Option<&'static str> {
    harness.snapshot().edit_history.labels.last().copied()
}

fn save_as(harness: &mut Harness, name: &str) -> PathBuf {
    let path = harness.root().join(name);
    harness
        .apply(Action::Save {
            path: path.clone(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    path
}

/// A committed mixer mute gesture in the open project.
fn mute(harness: &Harness, track: u64, value: i16) -> Action {
    Action::CommitMix(MixChange {
        epoch: harness.snapshot().project_epoch,
        target: Target::Track(track),
        control: Control::Mute,
        value,
    })
}

fn part(harness: &Harness, track: u64) -> AudioPart {
    let parts = harness.snapshot().project.audio_parts.parts(track);
    assert_eq!(parts.len(), 1, "track {track} part count");
    parts[0].clone()
}

#[test]
fn audio_slip_and_solo_take_render_exactly_and_survive_history_and_reopen() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    audio_takes_package(&mut harness, 0, 0);
    let opened = harness.snapshot().project.clone();
    let cursor = harness.snapshot().edit_history.cursor;
    let baseline = expected(|frame| take_frame(pattern_a, 0, 0, frame));
    compare_pcm(&baseline, &render(&mut harness)).expect("opened comp plays take 1");

    // Slip: one undo step that moves take 1's audio inside the part, not the part or comp.
    harness
        .apply(Action::EditAudioParts(PartEdit::Slip {
            part: PART_ID,
            take: 0,
            frames: 100,
        }))
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(last_label(&harness), Some("Slip take"));
    let slipped_part = part(&harness, TRACK);
    let takes = slipped_part.takes.as_ref().unwrap();
    assert_eq!(takes.takes[0].slip, 100);
    assert_eq!(takes.takes[1].slip, 0);
    assert_eq!(
        takes.sections,
        opened.audio_parts.parts(TRACK)[0]
            .takes
            .as_ref()
            .unwrap()
            .sections,
        "slip keeps the comp"
    );
    assert_eq!(
        (slipped_part.start, slipped_part.offset, slipped_part.frames),
        (0, 0, PART),
        "slip keeps the part window"
    );
    let slipped = expected(|frame| take_frame(pattern_a, 100, 0, frame));
    compare_pcm(&slipped, &render(&mut harness)).expect("slipped take 1");
    let edited = harness.snapshot().project.clone();
    let dirty = harness.snapshot().dirty;

    // Solo Take: view state only. The comp, the history and the dirty state stay.
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    assert_eq!(harness.snapshot().solo_takes.get(&TRACK), Some(&1));
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(
        harness.snapshot().project,
        edited,
        "solo leaves the project"
    );
    assert_eq!(harness.snapshot().dirty, dirty);
    let soloed = expected(|frame| take_frame(pattern_b, 0, 0, frame));
    compare_pcm(&soloed, &render(&mut harness)).expect("solo plays take 2 over the comp");
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: None,
        })
        .unwrap();
    assert!(
        harness.snapshot().solo_takes.is_empty(),
        "toggling ends the solo"
    );
    compare_pcm(&slipped, &render(&mut harness)).expect("ended solo plays the comp");

    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    // Undo ends Solo Take. Redo restores the slip and its rendered result.
    for (target, state, pcm, stage) in [
        (cursor, &opened, &baseline, "undo slip"),
        (cursor + 1, &edited, &slipped, "redo slip"),
    ] {
        seek(&mut harness, target);
        assert!(harness.snapshot().solo_takes.is_empty());
        assert_eq!(
            harness.snapshot().project.audio_parts,
            state.audio_parts,
            "{stage} state"
        );
        compare_pcm(pcm, &render(&mut harness)).unwrap_or_else(|e| panic!("{stage}: {e}"));
    }

    // Save ends the solo and never stores it; reopen restores state and audio.
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    let saved = save_as(&mut harness, "Edited.clef");
    assert!(
        harness.snapshot().solo_takes.is_empty(),
        "save ends the solo"
    );
    let persisted = Project::read(&saved).unwrap();
    assert_eq!(persisted.audio_parts, edited.audio_parts);
    harness.apply(Action::Open(saved)).unwrap();
    assert!(
        harness.snapshot().solo_takes.is_empty(),
        "reopen has no solo"
    );
    assert_eq!(harness.snapshot().project, persisted);
    compare_pcm(&slipped, &render(&mut harness)).expect("reopened slip");
}

#[test]
fn legacy_take_gains_are_discarded_while_clip_gain_survives_open_save_and_flatten() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    let clip_gain = -60;
    let path = audio_takes_package(&mut harness, 0, clip_gain);
    let baseline = render(&mut harness);
    compare_pcm(
        &expected(|frame| take_frame(pattern_a, 0, clip_gain, frame)),
        &baseline,
    )
    .expect("the comp applies clip gain");

    // Insert the retired field into a package's JSON metadata without changing its media.
    let state_path = path.join(project::PACKAGE_STATE);
    let state = std::fs::read(&state_path).unwrap();
    let metadata_end = 16 + u32::from_le_bytes(state[8..12].try_into().unwrap()) as usize;
    let mut metadata: serde_json::Value = serde_json::from_slice(&state[16..metadata_end]).unwrap();
    metadata["audio_parts"]["take_gains"] = serde_json::json!({ TRACK.to_string(): [120, -180] });
    let metadata = serde_json::to_vec(&metadata).unwrap();
    let mut legacy = state[..16].to_vec();
    legacy[8..12].copy_from_slice(&(metadata.len() as u32).to_le_bytes());
    legacy.extend_from_slice(&metadata);
    legacy.extend_from_slice(&state[metadata_end..]);
    std::fs::write(&state_path, &legacy).unwrap();

    harness.apply(Action::Open(path)).unwrap();
    assert_eq!(std::fs::read(&state_path).unwrap(), legacy);
    assert_eq!(part(&harness, TRACK).gain, clip_gain);
    compare_pcm(&baseline, &render(&mut harness)).expect("legacy comp ignores take gain");
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    compare_pcm(
        &expected(|frame| take_frame(pattern_b, 0, clip_gain, frame)),
        &render(&mut harness),
    )
    .expect("legacy Solo Take ignores take gain and applies clip gain");

    let saved = save_as(&mut harness, "Migrated.clef");
    let state = std::fs::read(saved.join(project::PACKAGE_STATE)).unwrap();
    let metadata_end = 16 + u32::from_le_bytes(state[8..12].try_into().unwrap()) as usize;
    let metadata: serde_json::Value = serde_json::from_slice(&state[16..metadata_end]).unwrap();
    assert!(metadata["audio_parts"].get("take_gains").is_none());
    harness.apply(Action::Open(saved)).unwrap();
    compare_pcm(&baseline, &render(&mut harness)).expect("migrated comp renders identically");
    harness
        .apply(Action::EditAudioParts(PartEdit::Flatten { track: TRACK }))
        .unwrap();
    assert!(part(&harness, TRACK).takes.is_none());
    compare_pcm(&baseline, &render(&mut harness)).expect("flatten preserves the comp");
}

#[test]
fn audio_take_to_new_track_renders_the_take_and_delete_take_keeps_the_comp_with_undo_redo() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    // Take 2 is slipped.
    audio_takes_package(&mut harness, SLIP_B, 0);
    let cursor = harness.snapshot().edit_history.cursor;
    let mut states = vec![harness.snapshot().project.clone()];
    let comp = expected(|frame| take_frame(pattern_a, 0, 0, frame));
    let take_b = expected(|frame| take_frame(pattern_b, SLIP_B, 0, frame));
    compare_pcm(&comp, &render(&mut harness)).expect("opened comp plays take 1");
    // The product's own rendering of slipped take 2 on its owner track.
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    compare_pcm(&take_b, &render(&mut harness)).expect("soloed take 2 on the owner");
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: None,
        })
        .unwrap();

    // Take to New Track: one step adding an audio track below the owner with take 2 only.
    harness
        .apply(Action::AudioTakeToNewTrack {
            track: TRACK,
            take: 1,
        })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(last_label(&harness), Some("Take to New Track"));
    let tracks = &harness.snapshot().project.tracks;
    assert_eq!(tracks.len(), 2);
    assert_eq!(tracks[0].id, TRACK);
    let copy = tracks[1].clone();
    assert_eq!(copy.name, "Take 2");
    assert!(copy.plugin.is_none());
    assert_eq!(
        copy.kind.audio().map(|audio| audio.format),
        Some(ChannelFormat::Stereo)
    );
    assert_eq!(harness.snapshot().selected, Some(copy.id));
    let copied = part(&harness, copy.id);
    assert!(copied.takes.is_none(), "the copy is an ordinary part");
    assert_eq!(copied.media, MEDIA_B);
    assert_eq!(
        part(&harness, TRACK).take_count(),
        2,
        "the owner keeps both takes"
    );
    states.push(harness.snapshot().project.clone());

    // Mute the owner: the new track alone renders exactly the take as its owner played it.
    harness.apply(mute(&harness, TRACK, 1)).unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 2);
    compare_pcm(&take_b, &render(&mut harness)).expect("new track renders take 2");
    states.push(harness.snapshot().project.clone());
    harness.apply(mute(&harness, TRACK, 0)).unwrap();
    harness.apply(mute(&harness, copy.id, 1)).unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 4);
    compare_pcm(&comp, &render(&mut harness)).expect("owner alone keeps its comp");
    states.push(harness.snapshot().project.clone());

    // Delete Take 2 on the owner: its comp (take 1) is unchanged; one take leaves a plain part.
    harness
        .apply(Action::EditAudioParts(PartEdit::DeleteTake {
            track: TRACK,
            take: 1,
        }))
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 5);
    assert_eq!(last_label(&harness), Some("Delete Take"));
    let remaining = part(&harness, TRACK);
    assert_eq!(remaining.take_count(), 0, "one take left: an ordinary part");
    assert_eq!(remaining.media_ids(), vec![MEDIA_A]);
    assert_eq!(
        harness.snapshot().project.audio_parts.media.len(),
        2,
        "no media removed"
    );
    assert_eq!(part(&harness, copy.id), copied, "the copy is independent");
    compare_pcm(&comp, &render(&mut harness)).expect("owner after Delete Take");
    let deleted = harness.snapshot().project.clone();

    // Undo each step back to the opened project, then redo each forward.
    let boundaries = [
        (cursor + 4, 3, Some(&comp), "undo Delete Take"),
        (cursor + 2, 2, Some(&take_b), "undo to the muted owner"),
        (cursor + 1, 1, None, "undo the mutes"),
        (cursor, 0, Some(&comp), "undo Take to New Track"),
    ];
    for (target, state, pcm, stage) in boundaries {
        seek(&mut harness, target);
        assert_eq!(
            harness.snapshot().project.tracks,
            states[state].tracks,
            "{stage} tracks"
        );
        assert_eq!(
            harness.snapshot().project.audio_parts,
            states[state].audio_parts,
            "{stage} parts"
        );
        if let Some(pcm) = pcm {
            compare_pcm(pcm, &render(&mut harness)).unwrap_or_else(|e| panic!("{stage}: {e}"));
        }
    }
    for (target, state, stage) in [
        (cursor + 1, &states[1], "redo Take to New Track"),
        (cursor + 2, &states[2], "redo mute"),
        (cursor + 4, &states[3], "redo mutes"),
        (cursor + 5, &deleted, "redo Delete Take"),
    ] {
        seek(&mut harness, target);
        assert_eq!(
            harness.snapshot().project.tracks,
            state.tracks,
            "{stage} tracks"
        );
        assert_eq!(
            harness.snapshot().project.audio_parts,
            state.audio_parts,
            "{stage} parts"
        );
    }
    compare_pcm(&comp, &render(&mut harness)).expect("redone Delete Take");

    let saved = save_as(&mut harness, "Deleted.clef");
    let persisted = Project::read(&saved).unwrap();
    assert_eq!(persisted.tracks, deleted.tracks);
    assert_eq!(persisted.audio_parts, deleted.audio_parts);
    harness.apply(Action::Open(saved)).unwrap();
    assert_eq!(harness.snapshot().project, persisted);
    compare_pcm(&comp, &render(&mut harness)).expect("reopened after Delete Take");
    harness.apply(mute(&harness, copy.id, 0)).unwrap();
    harness.apply(mute(&harness, TRACK, 1)).unwrap();
    compare_pcm(&take_b, &render(&mut harness)).expect("reopened new track renders take 2");
}

fn note(tick: u64, end: u64, key: u8) -> Event {
    Event {
        tick,
        order: 0,
        message: Message::Note {
            channel: 0,
            key,
            velocity: 90,
            end,
            release: 12,
            release_order: 1,
        },
    }
}

/// (tick, key) of every note a clip's comp plays, in order.
fn comp_notes(arrangement: &clef_model::midi::Arrangement, clip: usize) -> Vec<(u64, u8)> {
    let mut notes: Vec<_> = arrangement.clips(TRACK)[clip]
        .active_events()
        .filter_map(|event| match event.message {
            Message::Note { key, .. } => Some((event.tick, key)),
            _ => None,
        })
        .collect();
    notes.sort_unstable();
    notes
}

#[test]
fn midi_lane_comp_and_edit_take_workflow_survives_undo_redo_and_reopen() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    let mut project = Project::default();
    project
        .tracks
        .push(serde_json::from_value(serde_json::json!({"id": TRACK, "name": "Keys"})).unwrap());
    project.next_id = TRACK + 1;
    // Two New take passes over two clips: take 1 is the first pass, take 2 the comp.
    let midi = Arc::make_mut(&mut project.midi);
    for offset in [0, 1920] {
        midi.record(
            TRACK,
            Mode::NewTake,
            [offset, offset + 960],
            vec![
                vec![
                    note(offset + 100, offset + 200, 60),
                    note(offset + 600, offset + 700, 64),
                ],
                vec![
                    note(offset + 150, offset + 250, 62),
                    note(offset + 650, offset + 750, 65),
                ],
            ],
            false,
        )
        .unwrap();
    }
    let fixture = harness.root().join("Takes.clef");
    project.save(&fixture, false).unwrap();
    harness.apply(Action::Open(fixture)).unwrap();
    let opened = harness.snapshot().project.midi.clone();
    assert_eq!(opened.clips(TRACK).len(), 2);
    assert!(opened.clips(TRACK).iter().all(|clip| clip.takes.len() == 2));
    assert_eq!(comp_notes(&opened, 0), [(150, 62), (650, 65)]);
    assert_eq!(comp_notes(&opened, 1), [(2070, 62), (2570, 65)]);
    let cursor = harness.snapshot().edit_history.cursor;

    // Comp take 1 across both clips over ticks 480..2400 (one track-wide step).
    harness
        .apply(Action::CompEdit {
            expected: opened.clone(),
            track: TRACK,
            lane: 0,
            edit: CompEdit::SelectRange {
                start: 480,
                end: 2400,
            },
        })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(last_label(&harness), Some("Comp take"));
    let comped = harness.snapshot().project.midi.clone();
    assert_eq!(comp_notes(&comped, 0), [(150, 62), (600, 64)]);
    assert_eq!(comp_notes(&comped, 1), [(2020, 60), (2570, 65)]);
    let sections: Vec<_> = comped
        .clips(TRACK)
        .iter()
        .map(|clip| clip.sections.clone())
        .collect();

    // Edit Take on lane 1 (take 1) of the first clip: move its dimmed note 60 into the range
    // the comp plays from take 1. The edit writes into the take; the comp is unchanged.
    let clip = &comped.clips(TRACK)[0];
    let take_a = clip.takes[0].id;
    let dimmed = clip
        .roll_take_events(take_a, [0, 960])
        .into_iter()
        .find(|event| matches!(event.source.message, Message::Note { key: 60, .. }))
        .unwrap();
    assert!(!dimmed.active, "note 60 is outside take 1's comp range");
    harness
        .apply(Action::EditClips {
            expected: comped.clone(),
            edit: ClipEdit::EditEvents {
                clip: clip.id(),
                label: "Move Notes",
                take: Some(take_a),
                changes: vec![EventChange::Replace(dimmed.id, note(500, 560, 60))],
            },
        })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 2);
    assert_eq!(last_label(&harness), Some("Move Notes"));
    let moved = harness.snapshot().project.midi.clone();
    assert_eq!(comp_notes(&moved, 0), [(150, 62), (500, 60), (600, 64)]);

    // Edit Take on lane 2 (take 2) of the second clip: remove its note the comp does not play.
    let clip = &moved.clips(TRACK)[1];
    let take_b = clip.takes[1].id;
    let silent = clip
        .roll_take_events(take_b, [1920, 2880])
        .into_iter()
        .find(|event| matches!(event.source.message, Message::Note { key: 62, .. }))
        .unwrap();
    assert!(!silent.active, "take 2's note 62 is outside its comp range");
    harness
        .apply(Action::EditClips {
            expected: moved.clone(),
            edit: ClipEdit::EditEvents {
                clip: clip.id(),
                label: "Delete Note",
                take: Some(take_b),
                changes: vec![EventChange::Remove(silent.id)],
            },
        })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 3);
    let edited = harness.snapshot().project.midi.clone();
    assert_eq!(comp_notes(&edited, 1), [(2020, 60), (2570, 65)]);
    let take_b_notes: Vec<_> = edited.clips(TRACK)[1].takes[1]
        .events
        .iter()
        .map(|event| event.tick)
        .collect();
    assert_eq!(take_b_notes, [2570], "the removed note left take 2");
    let edited_sections: Vec<_> = edited
        .clips(TRACK)
        .iter()
        .map(|clip| clip.sections.clone())
        .collect();
    assert_eq!(edited_sections, sections, "Edit Take keeps the comp");

    // Undo each step, then redo to the edited result.
    for (target, state, stage) in [
        (cursor + 2, &moved, "undo take 2 edit"),
        (cursor + 1, &comped, "undo take 1 edit"),
        (cursor, &opened, "undo comp"),
        (cursor + 3, &edited, "redo all"),
    ] {
        seek(&mut harness, target);
        assert_eq!(
            harness.snapshot().project.midi.tracks,
            state.tracks,
            "{stage}"
        );
    }

    let saved = save_as(&mut harness, "Edited.clef");
    let persisted = Project::read(&saved).unwrap();
    assert_eq!(persisted.midi.tracks, edited.tracks);
    harness.apply(Action::Open(saved)).unwrap();
    assert_eq!(harness.snapshot().project, persisted);
    let reopened = &harness.snapshot().project.midi;
    assert_eq!(comp_notes(reopened, 0), [(150, 62), (500, 60), (600, 64)]);
    assert_eq!(comp_notes(reopened, 1), [(2020, 60), (2570, 65)]);
}

/// T27 R21: a solo take is unsaved view state, so an opened project plays its saved comp.
#[test]
fn opening_a_project_does_not_inherit_a_solo_take_from_the_previous_document() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    let path = audio_takes_package(&mut harness, 0, 0);
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    harness.apply(Action::Open(path)).unwrap();
    let comp = expected(|frame| take_frame(pattern_a, 0, 0, frame));
    let solo = harness.snapshot().solo_takes.clone();
    let audio = render(&mut harness);
    compare_pcm(&comp, &audio).expect("opened project plays its saved comp");
    assert!(
        solo.is_empty(),
        "opened project inherited solo takes {solo:?}"
    );
}

#[test]
fn new_project_does_not_inherit_a_solo_take_from_the_previous_document() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    audio_takes_package(&mut harness, 0, 0);
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    assert_eq!(harness.snapshot().solo_takes.get(&TRACK), Some(&1));

    harness.apply(Action::New).unwrap();

    assert!(harness.snapshot().solo_takes.is_empty());
}

#[test]
fn failed_open_keeps_the_current_projects_solo_take() {
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    audio_takes_package(&mut harness, 0, 0);
    harness
        .apply(Action::SoloTake {
            track: TRACK,
            take: Some(1),
        })
        .unwrap();
    assert_eq!(harness.snapshot().solo_takes.get(&TRACK), Some(&1));

    let missing = harness.root().join("Missing.clef");
    assert!(harness.apply(Action::Open(missing)).is_err());

    assert_eq!(harness.snapshot().solo_takes.get(&TRACK), Some(&1));
}
