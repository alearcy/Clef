//! M4: comping recorded audio takes and MIDI take lanes.
//!
//! A grouped pair of mono audio tracks and an instrument track (TestSynth) record three loop
//! passes together in New take mode from the synthetic inputs, one `Record` undo step (T52)
//! that Undo and Redo remove and restore whole. Comp edits (comp ranges, a cut
//! move, 10 ms and 0 ms cuts, a cut shape, fades, take gain, slip, MIDI comp range and cut
//! move) are one undo step each; Solo Take is view state only. Undo and redo restore state
//! and audio bit for bit. Unlink Takes, Take to New Track and Delete Take follow; Flatten must
//! render bit-identical to the comp before it; a crossfade of the flattened parts is the
//! final state, which a reopened copy of the saved package reproduces in state and audio.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_same,
    expect_silent_tail,
    recording::{
        self, BAR_FRAMES, BEAT_FRAMES, BUFFER, Heard, Plan, RATE, Start, add_mono_tracks,
        arm_audio, bar, frame_of, set_input, set_mute, transport,
    },
    steps::{add_instrument, content, new_project, play_from_start, save, stop},
};
use crate::{
    fixtures::Fixture,
    instance::Instance,
    wav::{Audio, Result},
};
use clef_model::{
    audio::{PartEdit, XShape},
    midi::{CompEdit, Mode},
    timeline::QUARTER,
};
use clef_session::{Action, PartGrid, TransportAction};

pub const SCENARIO: Scenario = Scenario {
    name: "comping",
    summary: "Comp, cut, fade, gain, slip, Solo Take, Unlink, Take to New Track, Delete Take, \
              Flatten and crossfade on recorded audio takes and MIDI take lanes, with undo, \
              redo, Flatten and reopen compared by audio",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const SEED: u64 = 0x7420_0006;
/// Renders cover bars 1–4; the takes are in bar 2.
const FRAMES: usize = 4 * BAR_FRAMES as usize;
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

fn render(instance: &mut Instance, variant: &Variant, stage: &str) -> Result<Audio> {
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, stage)?;
    Ok(audio)
}

/// Apply a content edit and require exactly one new undo step labelled `label`.
fn one_step(instance: &mut Instance, label: &str, action: Action) -> Result<()> {
    let steps = instance.session.view.edit_history.labels.len();
    instance.apply(label, action)?;
    recording::expect_one_step(instance, steps, label)
}

fn part_edit(instance: &mut Instance, edit: PartEdit) -> Result<()> {
    let label = edit.label();
    one_step(instance, label, Action::EditAudioParts(edit))
}

fn comp_edit(instance: &mut Instance, track: u64, lane: usize, edit: CompEdit) -> Result<()> {
    let expected = instance.session.view.project.midi.clone();
    one_step(
        instance,
        edit.label(),
        Action::CompEdit {
            expected,
            track,
            lane,
            edit,
        },
    )
}

/// The ID of the only part of `track`.
fn only_part(instance: &Instance, track: u64) -> Result<u64> {
    match instance.session.view.project.audio_parts.tracks.get(&track) {
        Some(parts) if parts.len() == 1 => Ok(parts[0].id),
        other => Err(format!("track {track}: expected one part, found {other:?}").into()),
    }
}

fn expect_content(instance: &Instance, stage: &str, expected: &serde_json::Value) -> Result<()> {
    let actual = content(&instance.session.view.project);
    if &actual != expected {
        return Err(format!(
            "{stage}: project content differs\nexpected {expected}\nactual   {actual}"
        )
        .into());
    }
    Ok(())
}

/// Move one history step, as Undo (`-1`) or Redo (`+1`) does.
fn step_history(instance: &mut Instance, step: isize) -> Result<()> {
    let history = &instance.session.view.edit_history;
    let target = history
        .cursor
        .checked_add_signed(step)
        .ok_or("no history step")?;
    let version = history.version;
    instance.apply(
        if step < 0 { "undo" } else { "redo" },
        Action::SeekHistory { version, target },
    )
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    instance.use_synthetic_input(variant.seed)?;
    new_project(instance)?;
    recording::timeline(instance)?;
    let pair = add_mono_tracks(instance, "Pair", 2)?;
    for (track, channel) in [(pair[0], 1), (pair[1], 2)] {
        set_input(instance, track, channel)?;
    }
    let keys = add_instrument(instance, context, Fixture::TestSynth, "Keys")?;
    for track in [pair[0], pair[1], keys] {
        set_mute(instance, track, true)?;
    }
    save(instance, "Comping.clef")?;
    let mut report = serde_json::Map::new();

    // Three loop passes over bar 2 in New take mode, audio and MIDI together.
    transport(instance, "arm Keys", TransportAction::Arm(keys))?;
    for track in &pair {
        arm_audio(instance, *track, true)?;
    }
    transport(
        instance,
        "record mode New take",
        TransportAction::SetRecordMode(Mode::NewTake),
    )?;
    transport(
        instance,
        "audio record mode New take",
        TransportAction::SetAudioRecordMode(Mode::NewTake),
    )?;
    let looped = [bar(2), bar(3)];
    transport(
        instance,
        "loop range",
        TransportAction::SetLoopRange(looped),
    )?;
    transport(instance, "loop on", TransportAction::ToggleLoop)?;
    let left = frame_of(bar(2));
    let steps = instance.session.view.edit_history.labels.len();
    let unrecorded_state = content(&instance.session.view.project);
    let run = recording::record(
        instance,
        &variant.partition.sizes(variant.buffer),
        Start {
            tick: bar(2),
            count_in: 0,
            looped: Some(looped),
            pre: &[],
        },
        |heard: &Heard| {
            let mut midi = Vec::new();
            for pass in 0..3u64 {
                for beat in 0..4u64 {
                    let key = 60 + 4 * pass as u8 + beat as u8;
                    let at = left + beat * BEAT_FRAMES + 1_000;
                    midi.push((heard.output(pass, at), [0x90, key, 100]));
                    midi.push((heard.output(pass, at + BEAT_FRAMES / 2), [0x80, key, 0]));
                }
            }
            // Stop half a beat into the fourth pass, before its first note.
            Plan {
                midi,
                stop: heard.output(3, left + BEAT_FRAMES / 2),
            }
        },
    )?;
    // T52: the pass of MIDI and audio is one `Record` step; one Undo removes all of it and
    // one Redo restores it.
    recording::expect_one_step(instance, steps, "Record")?;
    let pass_state = content(&instance.session.view.project);
    step_history(instance, -1)?;
    expect_content(instance, "undo Record", &unrecorded_state)?;
    step_history(instance, 1)?;
    expect_content(instance, "redo Record", &pass_state)?;
    transport(instance, "loop off", TransportAction::ToggleLoop)?;
    for track in &pair {
        arm_audio(instance, *track, false)?;
    }
    transport(instance, "disarm Keys", TransportAction::Arm(keys))?;
    for track in [pair[0], pair[1], keys] {
        set_mute(instance, track, false)?;
    }
    transport(instance, "click off", TransportAction::ToggleClick)?;
    report.insert(
        "recording".into(),
        serde_json::json!({
            "run": run,
            "history": instance.session.view.edit_history.labels,
        }),
    );
    let recorded_state = content(&instance.session.view.project);
    report.insert("recorded".into(), recorded_state.clone());
    let recorded = render(instance, variant, "recorded")?;

    // Comp edits, one undo step each.
    let history_before = instance.session.view.edit_history.cursor;
    let part = only_part(instance, pair[0])?;
    part_edit(
        instance,
        PartEdit::Comp {
            track: pair[0],
            range: [left + BEAT_FRAMES / 2, left + 3 * BEAT_FRAMES / 2],
            take: 0,
        },
    )?;
    part_edit(
        instance,
        PartEdit::Comp {
            track: pair[0],
            range: [left + 2 * BEAT_FRAMES, left + 3 * BEAT_FRAMES],
            take: 1,
        },
    )?;
    part_edit(
        instance,
        PartEdit::MoveCut {
            part,
            cut: 1,
            frame: left + BEAT_FRAMES / 2 + 600,
        },
    )?;
    part_edit(
        instance,
        PartEdit::CutLength {
            part,
            cut: 1,
            frames: Some(RATE as u64 / 100),
        },
    )?;
    part_edit(
        instance,
        PartEdit::CutLength {
            part,
            cut: 2,
            frames: Some(0),
        },
    )?;
    part_edit(
        instance,
        PartEdit::CutShape {
            part,
            cut: 3,
            shape: XShape::EqualGain,
        },
    )?;
    part_edit(
        instance,
        PartEdit::Fade {
            part,
            out: false,
            frames: 2_400,
        },
    )?;
    part_edit(
        instance,
        PartEdit::Fade {
            part,
            out: true,
            frames: 4_800,
        },
    )?;
    part_edit(
        instance,
        PartEdit::TakeGain {
            track: pair[0],
            take: 2,
            gain: -60,
        },
    )?;
    part_edit(
        instance,
        PartEdit::Slip {
            part,
            take: 1,
            frames: 120,
        },
    )?;
    comp_edit(
        instance,
        keys,
        0,
        CompEdit::SelectRange {
            start: bar(2) + QUARTER,
            end: bar(2) + 2 * QUARTER,
        },
    )?;
    let clip = instance
        .session
        .view
        .project
        .midi
        .clips(keys)
        .first()
        .ok_or("Keys has no clip")?
        .id();
    comp_edit(
        instance,
        keys,
        0,
        CompEdit::MoveCut {
            clip,
            from: bar(2) + QUARTER,
            to: bar(2) + QUARTER + QUARTER / 2,
        },
    )?;
    let comp_steps = instance.session.view.edit_history.cursor - history_before;

    // Solo Take is view state: no history step and no content change.
    let comped_state = content(&instance.session.view.project);
    let labels = instance.session.view.edit_history.labels.clone();
    for take in [Some(1), None] {
        instance.apply(
            &format!("solo take {take:?}"),
            Action::SoloTake {
                track: pair[0],
                take,
            },
        )?;
        let solo = instance.session.view.solo_takes.get(&pair[0]).copied();
        if solo != take || instance.session.view.edit_history.labels != labels {
            return Err(format!(
                "Solo Take {take:?}: solo {solo:?}, history {:?}",
                instance.session.view.edit_history.labels
            )
            .into());
        }
        expect_content(instance, "Solo Take", &comped_state)?;
    }
    report.insert("comped".into(), comped_state.clone());
    let comped = render(instance, variant, "comped")?;
    if super::difference(&recorded, &comped).is_none() {
        return Err("the comp edits did not change the audio".into());
    }

    // Undo every comp edit, then redo them.
    for _ in 0..comp_steps {
        step_history(instance, -1)?;
    }
    expect_content(instance, "undo", &recorded_state)?;
    let undone = render(instance, variant, "undo")?;
    expect_same(context, SCENARIO.name, variant, "undo", &recorded, &undone)?;
    for _ in 0..comp_steps {
        step_history(instance, 1)?;
    }
    expect_content(instance, "redo", &comped_state)?;
    let redone = render(instance, variant, "redo")?;
    expect_same(context, SCENARIO.name, variant, "redo", &comped, &redone)?;

    // Unlink Takes, Take to New Track and Delete Take.
    let other = only_part(instance, pair[1])?;
    part_edit(
        instance,
        PartEdit::Unlink {
            parts: vec![part, other],
        },
    )?;
    let unlinked = render(instance, variant, "unlinked")?;
    expect_same(
        context,
        SCENARIO.name,
        variant,
        "unlink",
        &comped,
        &unlinked,
    )?;
    let steps = instance.session.view.edit_history.labels.len();
    instance.apply(
        "audio take 0 to new track",
        Action::AudioTakeToNewTrack {
            track: pair[1],
            take: 0,
        },
    )?;
    let after = &instance.session.view.edit_history.labels;
    if after.len() != steps + 1 {
        return Err(format!("Take to New Track: history {after:?}").into());
    }
    part_edit(
        instance,
        PartEdit::DeleteTake {
            track: pair[1],
            take: 1,
        },
    )?;
    let expected = instance.session.view.project.midi.clone();
    let steps = instance.session.view.edit_history.labels.len();
    instance.apply(
        "MIDI take lane 1 to new track",
        Action::TakeToNewTrack {
            expected,
            track: keys,
            lane: 1,
        },
    )?;
    let after = &instance.session.view.edit_history.labels;
    if after.len() != steps + 1 {
        return Err(format!("MIDI Take to New Track: history {after:?}").into());
    }
    comp_edit(instance, keys, 2, CompEdit::DeleteTake)?;
    report.insert(
        "before_flatten".into(),
        content(&instance.session.view.project),
    );
    let before_flatten = render(instance, variant, "before Flatten")?;

    // Flatten renders exactly as the comp did.
    for track in &pair {
        part_edit(instance, PartEdit::Flatten { track: *track })?;
    }
    comp_edit(instance, keys, 0, CompEdit::Flatten)?;
    let flattened = render(instance, variant, "flattened")?;
    expect_same(
        context,
        SCENARIO.name,
        variant,
        "flatten",
        &before_flatten,
        &flattened,
    )?;

    // Crossfade the two flattened parts that touch at the 0 ms cut: the final state.
    report.insert("flattened".into(), content(&instance.session.view.project));
    let grid = PartGrid::new(&instance.session.view.project.timeline, RATE)?;
    let mut flat: Vec<(u64, u64, u64)> = instance.session.view.project.audio_parts.tracks[&pair[0]]
        .iter()
        .filter(|part| !part.muted)
        .map(|part| (part.start_frame(&grid), part.end_frame(&grid), part.id))
        .collect();
    flat.sort_unstable();
    let touching = flat
        .windows(2)
        .find(|pair| pair[0].1 == pair[1].0)
        .map(|pair| vec![pair[0].2, pair[1].2])
        .ok_or_else(|| format!("no flattened parts touch: {flat:?}"))?;
    part_edit(instance, PartEdit::Crossfade { parts: touching })?;
    let final_state = content(&instance.session.view.project);
    report.insert("final".into(), final_state.clone());
    let result = render(instance, variant, "final")?;

    // Save and reopen in a fresh instance.
    let path = save(instance, "Comping Final.clef")?;
    let saved = render(instance, variant, "after save")?;
    expect_same(
        context,
        SCENARIO.name,
        variant,
        "after-save",
        &result,
        &saved,
    )?;
    let mut reopened = Instance::launch(
        &context.scratch,
        context.executable.clone(),
        variant.rate,
        variant.buffer,
    )?;
    reopened.apply("open the saved package", Action::Open(path))?;
    expect_content(&reopened, "reopen", &final_state)?;
    let again = render(&mut reopened, variant, "reopened")?;
    expect_same(context, SCENARIO.name, variant, "reopen", &result, &again)?;
    Ok(Rendered {
        audio: Some(result),
        state: serde_json::Value::Object(report),
    })
}
