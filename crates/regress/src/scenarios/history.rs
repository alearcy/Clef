//! M2: history, save and reopen with audio oracles.
//!
//! A project built through actions is rendered (baseline), changed by four content edits
//! that are separate undo steps (a MIDI clip edit, a committed mixer gesture, a routing edit
//! and a track removal) and rendered again (edited, the only stage with a reference on disk).
//! Undo must reproduce the baseline state and audio bit for bit, redo and a reopen of the
//! saved package in a fresh instance must reproduce the edited state and audio. A cancelled
//! mixer preview and a view-only change must leave history and content untouched.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_same,
    expect_silent_tail,
    steps::{
        add_audio_track, add_bus, add_insert, add_instrument, add_send, content, edit_notes, epoch,
        import_media, mix_change, new_project, notes, play_from_start, save, stop, track,
    },
};
use crate::{
    fixtures::Fixture,
    instance::Instance,
    synth,
    wav::{Audio, Result},
};
use clef_model::{
    mixer::{Control, Target},
    timeline::QUARTER,
};
use clef_session::Action;

pub const SCENARIO: Scenario = Scenario {
    name: "history-reopen",
    summary: "Four undoable content edits (MIDI clip, committed fader gesture, output \
              assignment, track removal) with undo, redo, save and reopen compared by audio",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const NAME: &str = "history-reopen";
/// The content ends within the first quarter note (24 000 frames at 48 kHz) plus the
/// engine and latency lead; the rest of the render is the silent tail every stage needs.
const FRAMES: usize = 40_960;
const BUFFER: u32 = 512;
const SEED: u64 = 0x7420_0002;
/// Every render must end with this many silent frames: more than the engine lead plus the
/// bus effect's 257-sample delay, so the next render starts from a quiet graph.
const SILENT_TAIL: usize = 4_096;
/// The four content edits, in order, as they must appear in the history.
const EDITS: [&str; 4] = ["add keys note", "Fader", "Change Output", "Remove Track"];

fn variants() -> Vec<Variant> {
    // M1 already covers 44.1 kHz; the history stages run at 48 kHz.
    [Partition::Fixed, Partition::Uneven]
        .map(|partition| Variant {
            rate: 48_000,
            buffer: BUFFER,
            partition,
            case: "",
            seed: SEED,
            frames: FRAMES,
        })
        .into()
}

/// Locate, play, render and stop; the render must end silent.
fn render(instance: &mut Instance, variant: &Variant, stage: &str) -> Result<Audio> {
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, stage)?;
    Ok(audio)
}

/// The history must stand at `cursor`, with nothing to redo past `length` entries, and the
/// entry before the cursor must be `label` when given.
fn expect_history(
    instance: &Instance,
    stage: &str,
    cursor: usize,
    length: usize,
    label: Option<&str>,
) -> Result<()> {
    let history = &instance.session.view.edit_history;
    let before = cursor
        .checked_sub(1)
        .and_then(|index| history.labels.get(index));
    if history.cursor != cursor
        || history.labels.len() != length
        || label.is_some_and(|label| before != Some(&label))
    {
        return Err(format!(
            "{stage}: history cursor {} of {:?}, expected cursor {cursor} of {length} \
             entries ending {label:?}",
            history.cursor, history.labels
        )
        .into());
    }
    Ok(())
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

/// Move one step through the history, as Undo (`-1`) or Redo (`+1`) does.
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
    new_project(instance)?;
    let keys = add_instrument(instance, context, Fixture::SteadyClap, "Keys")?;
    let synth_track = add_instrument(instance, context, Fixture::TestSynth, "Synth")?;
    let media = add_audio_track(instance, "Media")?;
    let bus = add_bus(instance, None)?;
    add_insert(
        instance,
        context,
        Target::Bus(bus),
        Fixture::FixedLatencyInsertClap,
    )?;
    add_send(instance, keys, bus, -60, false)?;
    save(instance, "History.clef")?;
    import_media(
        instance,
        media,
        variant.seed,
        variant.rate as usize / 4,
        QUARTER / 2,
    )?;
    notes(
        instance,
        keys,
        "draw keys notes",
        4 * QUARTER,
        vec![
            synth::note(0, 100, 0, 60, 100),
            synth::note(240, 340, 0, 62, 100),
            synth::note(480, 580, 0, 64, 100),
        ],
    )?;
    notes(
        instance,
        synth_track,
        "draw synth chord",
        4 * QUARTER,
        vec![
            synth::note(120, 600, 0, 57, 90),
            synth::note(120, 600, 0, 64, 70),
        ],
    )?;
    let base = instance.session.view.edit_history.cursor;
    expect_history(instance, "baseline", base, base, None)?;
    let mut contents = vec![content(&instance.session.view.project)];
    let baseline = render(instance, variant, "baseline")?;

    // Edit 1: a MIDI clip edit.
    edit_notes(
        instance,
        keys,
        EDITS[0],
        vec![synth::note(720, 820, 0, 67, 100)],
    )?;
    expect_history(instance, "clip edit", base + 1, base + 1, Some(EDITS[0]))?;
    let notes_now = instance.session.view.project.midi.clips(keys)[0]
        .active_events()
        .count();
    if notes_now != 4 {
        return Err(format!("clip edit: Keys has {notes_now} events, expected 4").into());
    }
    contents.push(content(&instance.session.view.project));

    // A cancelled mixer preview changes neither history nor content.
    let preview = mix_change(instance, Target::Track(synth_track), Control::Fader, -200);
    instance.apply("preview Synth fader", Action::PreviewMix(Some(preview)))?;
    instance.apply("cancel the preview", Action::PreviewMix(None))?;
    expect_history(
        instance,
        "cancelled preview",
        base + 1,
        base + 1,
        Some(EDITS[0]),
    )?;
    expect_content(instance, "cancelled preview", &contents[1])?;

    // Edit 2: a committed fader gesture: previews, then one commit, one undo step.
    for value in [-30, -50] {
        let change = mix_change(instance, Target::Track(keys), Control::Fader, value);
        instance.apply(
            &format!("drag Keys fader to {value}"),
            Action::PreviewMix(Some(change)),
        )?;
    }
    let change = mix_change(instance, Target::Track(keys), Control::Fader, -60);
    instance.apply("commit Keys fader -60", Action::CommitMix(change))?;
    expect_history(
        instance,
        "fader gesture",
        base + 2,
        base + 2,
        Some(EDITS[1]),
    )?;
    if track(&instance.session.view.project, keys)?.mix == clef_model::mixer::Channel::default() {
        return Err("fader gesture: the Keys strip did not change".into());
    }
    contents.push(content(&instance.session.view.project));

    // A view-only change changes neither history nor content.
    let mut view = instance.session.view.project.arrangement_view;
    view.zoom_milli = 96_000;
    view.offset = QUARTER;
    instance.apply(
        "zoom and scroll the arrangement",
        Action::ArrangementView(view),
    )?;
    expect_history(instance, "view change", base + 2, base + 2, Some(EDITS[1]))?;
    expect_content(instance, "view change", &contents[2])?;

    // Edit 3: a routing edit.
    let epoch_now = epoch(instance);
    instance.apply(
        "assign Synth to the bus",
        Action::SetOutput {
            epoch: epoch_now,
            track: synth_track,
            output: Some(bus),
        },
    )?;
    expect_history(instance, "routing edit", base + 3, base + 3, Some(EDITS[2]))?;
    if track(&instance.session.view.project, synth_track)?.output != Some(bus) {
        return Err("routing edit: Synth is not assigned to the bus".into());
    }
    contents.push(content(&instance.session.view.project));

    // Edit 4: a track removal.
    instance.apply("remove Media", Action::RemoveTracks(vec![media]))?;
    expect_history(
        instance,
        "track removal",
        base + 4,
        base + 4,
        Some(EDITS[3]),
    )?;
    if track(&instance.session.view.project, media).is_ok() {
        return Err("track removal: Media is still present".into());
    }
    contents.push(content(&instance.session.view.project));
    let edited = render(instance, variant, "edited")?;

    for step in 1..=4 {
        step_history(instance, -1)?;
        let stage = format!("undo {step}");
        expect_history(instance, &stage, base + 4 - step, base + 4, None)?;
        expect_content(instance, &stage, &contents[4 - step])?;
    }
    let undone = render(instance, variant, "undo")?;
    expect_same(context, NAME, variant, "undo", &baseline, &undone)?;

    for step in 1..=4 {
        step_history(instance, 1)?;
        let stage = format!("redo {step}");
        expect_history(
            instance,
            &stage,
            base + step,
            base + 4,
            Some(EDITS[step - 1]),
        )?;
        expect_content(instance, &stage, &contents[step])?;
    }
    let redone = render(instance, variant, "redo")?;
    expect_same(context, NAME, variant, "redo", &edited, &redone)?;

    let package = save(instance, "History Edited.clef")?;
    let dirty_after_save = instance.session.view.dirty;
    let saved = content(&instance.session.view.project);

    let reopened = (|| -> Result<Audio> {
        let mut fresh = Instance::launch(
            &context.scratch,
            context.executable.clone(),
            variant.rate,
            variant.buffer,
        )?;
        let result = (|| {
            fresh.apply("open the saved package", Action::Open(package))?;
            expect_content(&fresh, "reopen", &saved)?;
            render(&mut fresh, variant, "reopen")
        })();
        instance.trace.extend(fresh.trace.drain(..).map(|mut step| {
            step.label = format!("fresh instance: {}", step.label);
            step
        }));
        result
    })()?;
    expect_same(context, NAME, variant, "reopen", &edited, &reopened)?;

    Ok(Rendered {
        audio: Some(edited),
        state: serde_json::json!({
            "baseline_cursor": base,
            "history": instance.session.view.edit_history.labels,
            "stages": contents,
            "saved": saved,
            "dirty_after_save": dirty_after_save,
            "relational": ["undo == baseline", "redo == edited", "reopen == edited"],
        }),
    })
}
