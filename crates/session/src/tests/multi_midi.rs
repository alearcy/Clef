//! T53: recording several MIDI tracks at once.
use super::*;
use clef_model::project::MidiRoute;

/// A new project with three instrument tracks; returns their IDs.
fn three_instruments(session: &mut Session) -> [u64; 3] {
    session.apply(Action::New).unwrap();
    for _ in 0..3 {
        session.apply(Action::AddTrack(None)).unwrap();
    }
    let tracks = &session.view.project.tracks;
    [tracks[0].id, tracks[1].id, tracks[2].id]
}

fn labels(session: &mut Session) -> Vec<&'static str> {
    session.refresh();
    session.view.edit_history.labels.clone()
}

#[test]
fn t53_live_midi_reaches_every_armed_track_else_the_selected_one() {
    let (_directory, mut session) = isolated();
    let [keys, drums, bass] = three_instruments(&mut session);
    session.apply(Action::SelectTrack(keys, None)).unwrap();
    assert_eq!(session.live_targets(), [keys]);
    session.view.armed.extend([drums, bass]);
    assert_eq!(session.live_targets(), [drums, bass]);
    session.view.armed.remove(&drums);
    assert_eq!(session.live_targets(), [bass]);
    session.view.armed.clear();
    assert_eq!(session.live_targets(), [keys]);

    // Routes: All / All by default; a device that is not open matches nothing; channels are
    // zero-based in the engine.
    assert_eq!(session.live_route(keys), LiveRoute::ALL);
    session
        .apply(Action::SetMidiInput(
            drums,
            MidiRoute {
                device: Some("drums".into()),
                channel: Some(10),
            },
        ))
        .unwrap();
    assert_eq!(
        session.live_route(drums),
        LiveRoute {
            input: InputFilter::Unavailable,
            channel: Some(9),
        }
    );
    session
        .apply(Action::SetMidiInput(
            bass,
            MidiRoute {
                device: None,
                channel: Some(2),
            },
        ))
        .unwrap();
    assert_eq!(
        session.live_route(bass),
        LiveRoute {
            input: InputFilter::All,
            channel: Some(1),
        }
    );
}

#[test]
fn t53_a_track_midi_input_is_one_undoable_step_on_instrument_tracks_only() {
    let (_directory, mut session) = isolated();
    let [keys, ..] = three_instruments(&mut session);
    let before = labels(&mut session).len();
    let route = MidiRoute {
        device: Some("keys".into()),
        channel: None,
    };
    session
        .apply(Action::SetMidiInput(keys, route.clone()))
        .unwrap();
    // Setting the same route again adds nothing.
    session
        .apply(Action::SetMidiInput(keys, route.clone()))
        .unwrap();
    let history = labels(&mut session);
    assert_eq!(history.len(), before + 1);
    assert_eq!(history.last(), Some(&"Change MIDI Input"));
    seek(&mut session, before).unwrap();
    assert!(session.track(keys).unwrap().midi_input.is_all());
    seek(&mut session, before + 1).unwrap();
    assert_eq!(session.track(keys).unwrap().midi_input, route);

    assert!(
        session
            .apply(Action::SetMidiInput(
                keys,
                MidiRoute {
                    device: None,
                    channel: Some(17),
                },
            ))
            .is_err()
    );
    session
        .apply(Action::AddAudioTracks {
            count: 1,
            name: "Mic".into(),
            format: clef_model::project::ChannelFormat::Mono,
            next_free: false,
        })
        .unwrap();
    let mic = session.view.project.tracks.last().unwrap().id;
    assert!(session.apply(Action::SetMidiInput(mic, route)).is_err());

    // During a pass the route of an armed track is fixed.
    session.view.armed.insert(keys);
    session.view.recording = true;
    assert!(
        session
            .apply(Action::SetMidiInput(keys, MidiRoute::default()))
            .is_err()
    );
}

#[test]
fn t53_a_pass_on_several_midi_tracks_is_one_record_midi_step() {
    let (_directory, mut session) = isolated();
    let [keys, drums, bass] = three_instruments(&mut session);
    let before = labels(&mut session);
    // The MIDI of the pass: notes on two of the three armed tracks (bass kept nothing).
    session.view.armed.extend([keys, drums, bass]);
    session.view.recording = true;
    let mut candidate = (*session.view.project.midi).clone();
    for (track, key) in [(keys, 60), (drums, 36)] {
        candidate
            .record(
                track,
                Mode::Merge,
                [0, 960],
                vec![vec![note(100, 200, key)]],
                false,
            )
            .unwrap();
    }
    session.record_pass.midi = [keys, drums, bass]
        .into_iter()
        .filter_map(|track| {
            ClipChange::new(
                track,
                session.view.project.midi.clips(track),
                candidate.clips(track),
            )
        })
        .collect();
    assert_eq!(session.record_pass.midi.len(), 2);
    session.view.project.midi = Arc::new(candidate);
    assert_eq!(session.commit_record_pass(), Some(true));

    let after = labels(&mut session);
    assert_eq!(after.len(), before.len() + 1);
    assert_eq!(after.last(), Some(&"Record MIDI"));
    seek(&mut session, before.len()).unwrap();
    assert!(session.view.project.midi.clips(keys).is_empty());
    assert!(session.view.project.midi.clips(drums).is_empty());
    seek(&mut session, after.len()).unwrap();
    assert_eq!(session.view.project.midi.clips(keys).len(), 1);
    assert_eq!(session.view.project.midi.clips(drums).len(), 1);
    assert!(session.view.project.midi.clips(bass).is_empty());
}
