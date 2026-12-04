//! M4: MIDI recording from synthetic live MIDI on an instrument track (TestSynth).
//!
//! Scheduled MIDI reaches the selected track through the same router as CoreMIDI, at exact
//! output frames. Merge, Replace and New take passes record over existing notes; a two-bar
//! count-in, a punch range and three loop passes follow. Each captured note and controller
//! must sit at the tick heard when it was played (the click marks it), within the record
//! boundaries; every take is one undo step. The result renders against its reference.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_silent_tail,
    recording::{
        self, BAR_FRAMES, BEAT_FRAMES, BUFFER, Heard, Plan, RATE, Run, Start, bar, frame_of,
        set_mute, transport,
    },
    steps::{add_instrument, new_project, notes, play_from_start, stop},
};
use crate::{fixtures::Fixture, instance::Instance, synth, wav::Result};
use clef_model::{
    midi::{Message, Mode},
    project::Project,
    timeline::QUARTER,
};
use clef_session::TransportAction;
use serde::Serialize;

pub const SCENARIO: Scenario = Scenario {
    name: "midi-recording",
    summary: "Synthetic live MIDI recorded in Merge, Replace and New take, with a count-in, \
              a punch range and loop passes, checked by tick at the heard position, then rendered",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const SEED: u64 = 0x7420_0005;
/// The final render: bars 1–13; the content ends in bar 11.
const FRAMES: usize = 13 * BAR_FRAMES as usize;
const SILENT_TAIL: usize = 4_096;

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

fn on(key: u8) -> [u8; 3] {
    [0x90, key, 100]
}

fn off(key: u8) -> [u8; 3] {
    [0x80, key, 0]
}

/// A summary of one clip: its range, every take's events and the comp sections.
#[derive(Debug, PartialEq, Eq, Serialize)]
pub struct ClipSummary {
    pub start: u64,
    pub end: u64,
    pub takes: Vec<Vec<String>>,
    pub sections: Vec<[u64; 3]>,
    pub active: Vec<String>,
}

fn describe(event: &clef_model::midi::Event) -> String {
    match event.message {
        Message::Note {
            key, velocity, end, ..
        } => format!("{} note {key} v{velocity} to {end}", event.tick),
        Message::Control(bytes) => format!("{} control {bytes:?}", event.tick),
        Message::CurvedControl { bytes, bend } => {
            format!("{} curved {bytes:?} bend {bend}", event.tick)
        }
    }
}

pub fn clips(project: &Project, track: u64) -> Vec<ClipSummary> {
    project
        .midi
        .clips(track)
        .iter()
        .map(|clip| ClipSummary {
            start: clip.start,
            end: clip.end,
            takes: clip
                .takes
                .iter()
                .map(|take| take.events.iter().map(describe).collect())
                .collect(),
            sections: clip
                .sections
                .iter()
                .map(|section| [section.start, section.end, section.take])
                .collect(),
            active: clip.active_events().map(describe).collect(),
        })
        .collect()
}

fn note(tick: u64, key: u8, end: u64) -> String {
    format!("{tick} note {key} v100 to {end}")
}

/// The controller baseline a take records at its start (CC 1 at 64 after the first take).
fn control(tick: u64) -> String {
    format!("{tick} control [176, 1, 64]")
}

fn clip(instance: &Instance, keys: u64, stage: &str) -> Result<ClipSummary> {
    let mut list = clips(&instance.session.view.project, keys);
    if list.len() != 1 {
        return Err(format!("{stage}: expected one clip, found {list:?}").into());
    }
    Ok(list.remove(0))
}

/// Take `index` must hold exactly `expected` besides the existing key-48 notes.
fn expect_take(
    instance: &Instance,
    keys: u64,
    stage: &str,
    index: usize,
    expected: &[String],
) -> Result<()> {
    let clip = clip(instance, keys, stage)?;
    let take: Vec<&String> = clip
        .takes
        .get(index)
        .ok_or_else(|| format!("{stage}: no take {index} in {:?}", clip.takes))?
        .iter()
        .filter(|event| !event.contains(" note 48 "))
        .collect();
    let expected: Vec<&String> = expected.iter().collect();
    if take != expected {
        return Err(format!(
            "{stage}: take {index} of {} holds {take:?}, expected {expected:?}",
            clip.takes.len()
        )
        .into());
    }
    Ok(())
}

/// The existing key-48 notes of take 0 must be there except at the start of `removed` bars.
fn expect_existing(instance: &Instance, keys: u64, stage: &str, removed: &[u64]) -> Result<()> {
    let clip = clip(instance, keys, stage)?;
    let found: Vec<&String> = clip.takes[0]
        .iter()
        .filter(|event| event.contains(" note 48 "))
        .collect();
    let expected: Vec<String> = (1..=11)
        .filter(|n| !removed.contains(n))
        .map(|n| format!("{} note 48 v90 to {}", bar(n), bar(n) + QUARTER))
        .collect();
    if found.len() != expected.len() || found.iter().zip(&expected).any(|(a, b)| *a != b) {
        return Err(format!("{stage}: existing notes {found:?}, expected {expected:?}").into());
    }
    Ok(())
}

/// Take `index` must be the last take, and the comp section over `range` must play it.
fn expect_active(
    instance: &Instance,
    keys: u64,
    stage: &str,
    range: [u64; 2],
    index: usize,
) -> Result<()> {
    let clip_view = instance.session.view.project.midi.clips(keys);
    let clip = clip_view.first().ok_or("no clip")?;
    if clip.takes.len() != index + 1 {
        return Err(format!(
            "{stage}: {} takes, expected {}",
            clip.takes.len(),
            index + 1
        )
        .into());
    }
    let id = clip.takes[index].id;
    if !clip
        .sections
        .iter()
        .any(|section| [section.start, section.end] == range && section.take == id)
    {
        return Err(format!(
            "{stage}: no section {range:?} on take {index} (id {id}): {:?}",
            clip.sections
        )
        .into());
    }
    Ok(())
}

/// One take on `keys`: the MIDI scheduled by `events` (song frames → output frames through
/// the heard positions) and Stop at `stop`.
fn take(
    instance: &mut Instance,
    variant: &Variant,
    start: Start<'_>,
    plan: impl FnOnce(&Heard) -> Plan,
) -> Result<(Run, usize)> {
    let steps = instance.session.view.edit_history.labels.len();
    let run = recording::record(
        instance,
        &variant.partition.sizes(variant.buffer),
        start,
        plan,
    )?;
    Ok((run, steps))
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    new_project(instance)?;
    recording::timeline(instance)?;
    let keys = add_instrument(instance, context, Fixture::TestSynth, "Keys")?;
    // Existing notes: key 48 for one beat at every bar start, bars 1–11.
    let existing = (1..=11)
        .map(|n| synth::note(bar(n), bar(n) + QUARTER, 0, 48, 90))
        .collect();
    notes(instance, keys, "existing notes", bar(12), existing)?;
    set_mute(instance, keys, true)?;
    transport(instance, "arm Keys", TransportAction::Arm(keys))?;
    let mut report = serde_json::Map::new();
    let mut record = |instance: &mut Instance,
                      name: &str,
                      start: Start<'_>,
                      plan: &dyn Fn(&Heard) -> Plan|
     -> Result<Run> {
        let (run, steps) = take(instance, variant, start, plan)?;
        recording::expect_one_step(instance, steps, "Record MIDI")?;
        let history = &instance.session.view.edit_history;
        report.insert(
            name.into(),
            serde_json::json!({
                "run": run,
                "history_before": steps,
                "history": history.labels,
                "cursor": history.cursor,
                "clips": clips(&instance.session.view.project, keys),
                "message": instance.session.view.message,
            }),
        );
        Ok(run)
    };

    // 1. Merge from bar 2: a note and a controller; a note in the engine's hold before the
    // downbeat and one after Stop must not be recorded.
    let merge = record(
        instance,
        "merge",
        Start {
            tick: bar(2),
            count_in: 0,
            looped: None,
            pre: &[(500, on(59)), (1_000, off(59))],
        },
        &|heard| {
            let at = |song: u64| heard.output(0, heard.s0 + song);
            let stop = at(BAR_FRAMES);
            Plan {
                midi: vec![
                    (at(3_000), on(60)),
                    (at(6_000), [0xb0, 1, 64]),
                    (at(9_000), off(60)),
                    (stop + 2_000, on(61)),
                    (stop + 4_000, off(61)),
                ],
                stop,
            }
        },
    )?;
    // The note and the controller sit at the ticks heard; nothing from the hold or after
    // Stop.
    let t = |q: u64| recording::expected_tick(&merge.heard, q);
    let at = |song: u64| merge.heard.output(0, merge.heard.s0 + song);
    let mut take0 = vec![
        note(t(at(3_000))?, 60, t(at(9_000))?),
        control(t(at(6_000))?),
    ];
    expect_take(instance, keys, "merge", 0, &take0)?;

    // 2. Replace from bar 4.
    transport(
        instance,
        "record mode Replace",
        TransportAction::SetRecordMode(Mode::Replace),
    )?;
    let replace = record(
        instance,
        "replace",
        Start {
            tick: bar(4),
            count_in: 0,
            looped: None,
            pre: &[],
        },
        &|heard| {
            let at = |song: u64| heard.output(0, heard.s0 + song);
            Plan {
                midi: vec![(at(6_000), on(62)), (at(18_000), off(62))],
                stop: at(BAR_FRAMES),
            }
        },
    )?;
    let t = |q: u64| recording::expected_tick(&replace.heard, q);
    let at = |song: u64| replace.heard.output(0, replace.heard.s0 + song);
    take0.extend([control(bar(4)), note(t(at(6_000))?, 62, t(at(18_000))?)]);
    expect_take(instance, keys, "replace", 0, &take0)?;
    expect_existing(instance, keys, "replace", &[4])?;

    // 3. New take from bar 6.
    transport(
        instance,
        "record mode New take",
        TransportAction::SetRecordMode(Mode::NewTake),
    )?;
    let new_take = record(
        instance,
        "new_take",
        Start {
            tick: bar(6),
            count_in: 0,
            looped: None,
            pre: &[],
        },
        &|heard| {
            let at = |song: u64| heard.output(0, heard.s0 + song);
            Plan {
                midi: vec![(at(12_000), on(64)), (at(24_000), off(64))],
                stop: at(BAR_FRAMES),
            }
        },
    )?;
    let t = |q: u64| recording::expected_tick(&new_take.heard, q);
    let at = |song: u64| new_take.heard.output(0, new_take.heard.s0 + song);
    let take1 = vec![control(bar(6)), note(t(at(12_000))?, 64, t(at(24_000))?)];
    expect_take(instance, keys, "new_take", 1, &take1)?;
    expect_active(instance, keys, "new_take", [bar(6), bar(7)], 1)?;

    // 4. Merge with a two-bar count-in and a punch range from bar 8 beat 2 to beat 4: a note
    // in the count-in, before the punch-in, inside the range and after the punch-out.
    transport(
        instance,
        "record mode Merge",
        TransportAction::SetRecordMode(Mode::Merge),
    )?;
    transport(instance, "count-in 2 bars", TransportAction::SetCountIn(2))?;
    transport(instance, "punch on", TransportAction::TogglePunch)?;
    transport(
        instance,
        "punch range",
        TransportAction::SetPunchRange([bar(8) + QUARTER, bar(8) + 3 * QUARTER]),
    )?;
    let count_in_punch = record(
        instance,
        "count_in_punch",
        Start {
            tick: bar(8),
            count_in: 8,
            looped: None,
            pre: &[(30_000, on(65)), (31_000, off(65))],
        },
        &|heard| {
            let at = |song: u64| heard.output(0, heard.s0 + song);
            Plan {
                midi: vec![
                    (at(3_000), on(66)),
                    (at(6_000), off(66)),
                    (at(18_000), on(67)),
                    (at(21_000), off(67)),
                    (at(40_000), on(68)),
                    (at(43_000), off(68)),
                ],
                stop: at(BAR_FRAMES),
            }
        },
    )?;
    // MIDI has no punch (T26): the notes before the punch-in and after the punch-out are
    // recorded; the note played during the count-in is not.
    let t = |q: u64| recording::expected_tick(&count_in_punch.heard, q);
    let at = |song: u64| {
        count_in_punch
            .heard
            .output(0, count_in_punch.heard.s0 + song)
    };
    take0.extend([
        control(bar(8)),
        note(t(at(3_000))?, 66, t(at(6_000))?),
        note(t(at(18_000))?, 67, t(at(21_000))?),
        note(t(at(40_000))?, 68, t(at(43_000))?),
    ]);
    expect_take(instance, keys, "count_in_punch", 0, &take0)?;
    transport(instance, "punch off", TransportAction::TogglePunch)?;
    transport(instance, "count-in off", TransportAction::SetCountIn(0))?;

    // 5. Three loop passes over bar 10 in New take mode, one note per pass, and a fourth
    // note in the pass Stop interrupts.
    transport(
        instance,
        "record mode New take",
        TransportAction::SetRecordMode(Mode::NewTake),
    )?;
    let looped = [bar(10), bar(11)];
    transport(
        instance,
        "loop range",
        TransportAction::SetLoopRange(looped),
    )?;
    transport(instance, "loop on", TransportAction::ToggleLoop)?;
    let loop_ = record(
        instance,
        "loop",
        Start {
            tick: bar(10),
            count_in: 0,
            looped: Some(looped),
            pre: &[],
        },
        &|heard| {
            let left = frame_of(bar(10));
            let mut midi = Vec::new();
            for pass in 0..4 {
                midi.push((heard.output(pass, left + BEAT_FRAMES), on(70 + pass as u8)));
                midi.push((
                    heard.output(pass, left + 2 * BEAT_FRAMES),
                    off(70 + pass as u8),
                ));
            }
            Plan {
                midi,
                stop: heard.output(3, left + 3 * BEAT_FRAMES),
            }
        },
    )?;
    // One take per pass, the interrupted fourth pass included (T06), the last one active.
    for pass in 0..4u64 {
        let start = loop_.heard.output(pass, frame_of(bar(10)) + BEAT_FRAMES);
        let end = loop_
            .heard
            .output(pass, frame_of(bar(10)) + 2 * BEAT_FRAMES);
        let tick = |q| recording::expected_tick(&loop_.heard, q);
        let events = vec![
            control(bar(10)),
            note(tick(start)?, 70 + pass as u8, tick(end)?),
        ];
        expect_take(instance, keys, "loop", 2 + pass as usize, &events)?;
    }
    expect_active(instance, keys, "loop", [bar(10), bar(11)], 5)?;
    expect_existing(instance, keys, "loop", &[4])?;
    transport(instance, "loop off", TransportAction::ToggleLoop)?;

    // The result, unmuted and without the click.
    set_mute(instance, keys, false)?;
    transport(instance, "click off", TransportAction::ToggleClick)?;
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, "result")?;
    Ok(Rendered {
        audio: Some(audio),
        state: serde_json::Value::Object(report),
    })
}
