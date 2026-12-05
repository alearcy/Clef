//! T53: several MIDI tracks recorded in one pass, each from its own synthetic input and
//! channel.
//!
//! Two synthetic MIDI inputs, "keys-in" (input 0) and "pads-in" (input 1), feed four
//! TestSynth tracks: Keys (keys-in, all channels), Drums (pads-in, channel 10, Replace),
//! Both (all inputs, channel 1) and Layer (all inputs and channels, not armed). One pass from
//! bar 2 records the three armed tracks; each must hold exactly the messages its route
//! accepts, at the ticks heard, and Layer nothing. The pass is one `Record MIDI` step that
//! Undo removes from every track and Redo restores. The result renders against its reference.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_silent_tail,
    midi_recording::clips,
    recording::{
        self, BAR_FRAMES, BUFFER, Heard, InputPlan, RATE, Start, bar, set_mute, transport,
    },
    steps::{add_instrument, new_project, play_from_start, stop},
};
use crate::{fixtures::Fixture, instance::Instance, wav::Result};
use clef_model::project::{MidiRoute, TrackMode};
use clef_session::{Action, TransportAction};

pub const SCENARIO: Scenario = Scenario {
    name: "multi-midi",
    summary: "Three MIDI tracks recorded in one pass from two synthetic inputs, each by its \
              input and channel route, one undo step, then rendered",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const SEED: u64 = 0x7420_0053;
/// The final render: bars 1–4; the content ends in bar 2.
const FRAMES: usize = 4 * BAR_FRAMES as usize;
const SILENT_TAIL: usize = 4_096;
const KEYS_IN: u8 = 0;
const PADS_IN: u8 = 1;

fn variants() -> Vec<Variant> {
    [Partition::Fixed, Partition::Uneven]
        .map(|partition| Variant {
            rate: RATE,
            buffer: BUFFER,
            partition,
            case: "",
            seed: SEED,
            frames: FRAMES,
        })
        .into()
}

fn route(
    instance: &mut Instance,
    track: u64,
    device: Option<&str>,
    channel: Option<u8>,
) -> Result<()> {
    instance.apply(
        "set MIDI input",
        Action::SetMidiInput(
            track,
            MidiRoute {
                device: device.map(Into::into),
                channel,
            },
        ),
    )
}

/// The messages of the pass, by song frame after the downbeat: `(input, frame, bytes)`.
const PASS: [(u8, u64, [u8; 3]); 9] = [
    // Channel 1 on keys-in: Keys (all channels) and Both (channel 1, any input).
    (KEYS_IN, 3_000, [0x90, 60, 100]),
    (KEYS_IN, 9_000, [0x80, 60, 0]),
    // Channel 10 on pads-in: Drums only.
    (PADS_IN, 12_000, [0x99, 36, 100]),
    (PADS_IN, 15_000, [0x89, 36, 0]),
    // Channel 1 on pads-in: Both only.
    (PADS_IN, 18_000, [0x90, 64, 100]),
    (PADS_IN, 24_000, [0x80, 64, 0]),
    // Channel 10 on keys-in: Keys only (Drums listens to pads-in).
    (KEYS_IN, 27_000, [0x99, 38, 100]),
    (KEYS_IN, 30_000, [0x89, 38, 0]),
    // A controller on channel 1 of keys-in: Keys and Both.
    (KEYS_IN, 33_000, [0xb0, 1, 64]),
];

fn note(tick: u64, key: u8, end: u64) -> String {
    format!("{tick} note {key} v100 to {end}")
}

/// What each armed track must hold after the pass: one clip, one take of these events.
fn expected(heard: &Heard) -> Result<[(&'static str, Vec<String>); 3]> {
    let tick = |song: u64| recording::expected_tick(heard, heard.output(0, heard.s0 + song));
    Ok([
        (
            "Keys",
            vec![
                note(tick(3_000)?, 60, tick(9_000)?),
                note(tick(27_000)?, 38, tick(30_000)?),
                format!("{} control [176, 1, 64]", tick(33_000)?),
            ],
        ),
        ("Drums", vec![note(tick(12_000)?, 36, tick(15_000)?)]),
        (
            "Both",
            vec![
                note(tick(3_000)?, 60, tick(9_000)?),
                note(tick(18_000)?, 64, tick(24_000)?),
                format!("{} control [176, 1, 64]", tick(33_000)?),
            ],
        ),
    ])
}

/// Each track's events: its one clip's one take, or nothing when it has no clip.
fn events(instance: &Instance, track: u64) -> Result<Vec<String>> {
    let clips = clips(&instance.session.view.project, track);
    match clips.as_slice() {
        [] => Ok(Vec::new()),
        [clip] if clip.takes.len() == 1 => Ok(clip.takes[0].clone()),
        _ => Err(
            format!("track {track}: expected at most one clip of one take, found {clips:?}").into(),
        ),
    }
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    instance.use_synthetic_midi_inputs(&["keys-in", "pads-in"])?;
    new_project(instance)?;
    recording::timeline(instance)?;
    let keys = add_instrument(instance, context, Fixture::TestSynth, "Keys")?;
    let drums = add_instrument(instance, context, Fixture::TestSynth, "Drums")?;
    let both = add_instrument(instance, context, Fixture::TestSynth, "Both")?;
    let layer = add_instrument(instance, context, Fixture::TestSynth, "Layer")?;
    route(instance, keys, Some("keys-in"), None)?;
    route(instance, drums, Some("pads-in"), Some(10))?;
    route(instance, both, None, Some(1))?;
    transport(
        instance,
        "Drums record mode Replace",
        TransportAction::SetTrackRecordMode(drums, TrackMode::Replace),
    )?;
    let tracks = [
        ("Keys", keys),
        ("Drums", drums),
        ("Both", both),
        ("Layer", layer),
    ];
    for (name, id) in tracks {
        set_mute(instance, id, true)?;
        if id != layer {
            transport(instance, &format!("arm {name}"), TransportAction::Arm(id))?;
        }
    }
    // Layer is selected but not armed: with armed tracks, live MIDI does not reach it.
    instance.apply("select Layer", Action::SelectTrack(layer, None))?;
    if instance.session.view.armed.len() != 3 {
        return Err(format!(
            "armed {:?}, expected three tracks",
            instance.session.view.armed
        )
        .into());
    }

    let before = instance.session.view.edit_history.labels.len();
    let pass = recording::record_inputs(
        instance,
        &variant.partition.sizes(variant.buffer),
        Start {
            tick: bar(2),
            count_in: 0,
            looped: None,
            pre: &[],
        },
        |heard| {
            let at = |song: u64| heard.output(0, heard.s0 + song);
            InputPlan {
                midi: PASS
                    .iter()
                    .map(|&(input, song, bytes)| (input, at(song), bytes))
                    .collect(),
                stop: at(BAR_FRAMES),
            }
        },
    )?;
    recording::expect_one_step(instance, before, "Record MIDI")?;
    let expected = expected(&pass.heard)?;
    for ((name, want), id) in expected.iter().zip([keys, drums, both]) {
        let found = events(instance, id)?;
        if &found != want {
            return Err(format!("{name}: recorded {found:?}, expected {want:?}").into());
        }
    }
    if !events(instance, layer)?.is_empty() {
        return Err("Layer is not armed and must record nothing".into());
    }
    let recorded = instance.session.view.project.midi.clone();

    // One Undo removes the pass from every track; one Redo restores all of it.
    let history = &instance.session.view.edit_history;
    let version = history.version;
    instance.apply(
        "undo",
        Action::SeekHistory {
            version,
            target: before,
        },
    )?;
    for (name, id) in tracks {
        if !events(instance, id)?.is_empty() {
            return Err(format!("{name} keeps MIDI after Undo").into());
        }
    }
    let version = instance.session.view.edit_history.version;
    instance.apply(
        "redo",
        Action::SeekHistory {
            version,
            target: before + 1,
        },
    )?;
    if instance.session.view.project.midi != recorded {
        return Err("Redo did not restore the whole pass".into());
    }

    let report = serde_json::json!({
        "run": pass,
        "history": instance.session.view.edit_history.labels,
        "clips": tracks.map(|(name, id)| (name, clips(&instance.session.view.project, id))),
        "message": instance.session.view.message,
    });

    // The result, unmuted and without the click.
    for (_, id) in tracks {
        set_mute(instance, id, false)?;
    }
    transport(instance, "click off", TransportAction::ToggleClick)?;
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, "result")?;
    Ok(Rendered {
        audio: Some(audio),
        state: report,
    })
}
