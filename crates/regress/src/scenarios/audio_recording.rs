//! M4: audio recording from the synthetic input.
//!
//! A mono track (with a steady effect insert) and a pair of mono tracks record from distinct
//! synthetic input channels: a plain take, a two-bar count-in, a punch range, Replace over an
//! existing part, a New take over the pair's parts (grouped takes) and three loop passes in
//! New take mode. Every recorded file must hold the synthetic input bit for bit, placed at the
//! song position heard when it was captured (the click marks it), within the take's record
//! boundaries; every take is one undo step. The result renders against its reference.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_silent_tail,
    recording::{
        self, BAR_FRAMES, BEAT_FRAMES, BUFFER, Placement, Plan, RATE, Recorded, Run,
        add_mono_tracks, arm_audio, bar, expect_one_step, frame_of, set_input, set_mute, transport,
    },
    steps::{add_insert, new_project, play_from_start, save, stop, summary},
};
use crate::{fixtures::Fixture, instance::Instance, wav::Result};
use clef_model::{midi::Mode, mixer::Target};
use clef_session::{PartGrid, TransportAction};

pub const SCENARIO: Scenario = Scenario {
    name: "audio-recording",
    summary: "Synthetic-input audio takes (plain, count-in, punch, Replace, grouped New take, \
              loop passes) checked bit for bit at the heard position, then rendered",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const SEED: u64 = 0x7420_0004;
/// The final render: bars 1–13 (the content ends at bar 12) and a silent tail.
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

/// One take: record, check its files against the input and the heard positions, and check
/// it is one undo step. Returns the run and the new files.
fn take(
    instance: &mut Instance,
    variant: &Variant,
    tick: u64,
    count_in: usize,
    looped: Option<[u64; 2]>,
    stop: impl FnOnce(&recording::Heard) -> u64,
) -> Result<(Run, Vec<Recorded>)> {
    let before = instance.session.view.project.audio_parts.clone();
    let steps = instance.session.view.edit_history.labels.len();
    let run = recording::record(
        instance,
        &variant.partition.sizes(variant.buffer),
        recording::Start {
            tick,
            count_in,
            looped,
            pre: &[],
        },
        |heard| Plan {
            midi: Vec::new(),
            stop: stop(heard),
        },
    )?;
    expect_one_step(instance, steps, "Record Audio")?;
    let files = recording::recorded(instance, variant.seed, &before, &run.heard)?;
    Ok((run, files))
}

/// The placements of `files` on `track`.
fn on(files: &[Recorded], track: u64) -> Vec<&Placement> {
    files
        .iter()
        .filter(|file| file.track == track)
        .flat_map(|file| &file.placements)
        .collect()
}

fn expect(stage: &str, condition: bool, detail: impl FnOnce() -> String) -> Result<()> {
    if condition {
        Ok(())
    } else {
        Err(format!("{stage}: {}", detail()).into())
    }
}

/// The song range a placement covers.
fn range(placement: &Placement) -> [u64; 2] {
    [placement.song, placement.song + placement.frames]
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    instance.use_synthetic_input(variant.seed)?;
    new_project(instance)?;
    recording::timeline(instance)?;
    let mono = add_mono_tracks(instance, "Mono", 1)?[0];
    let pair = add_mono_tracks(instance, "Pair", 2)?;
    for (track, channel) in [(mono, 0), (pair[0], 1), (pair[1], 2)] {
        set_input(instance, track, channel)?;
        // Muted while recording, so the output holds only the click.
        set_mute(instance, track, true)?;
    }
    add_insert(
        instance,
        context,
        Target::Track(mono),
        Fixture::SteadyInsertClap,
    )?;
    save(instance, "Audio Recording.clef")?;
    let mut report = serde_json::Map::new();

    // A: a plain take on the mono track, bar 2 to bar 3.5.
    arm_audio(instance, mono, true)?;
    let (run, files) = take(instance, variant, bar(2), 0, None, |heard| {
        heard.q0 + BAR_FRAMES + 2 * BEAT_FRAMES
    })?;
    recording::expect_bar_clicks(&run, &[(0, frame_of(bar(2))), (0, frame_of(bar(3)))])?;
    let placed = on(&files, mono);
    expect("plain take", files.len() == 1 && placed.len() == 1, || {
        format!("expected one file on one part, found {files:?}")
    })?;
    expect(
        "plain take",
        range(placed[0]) == [frame_of(bar(2)), frame_of(bar(2)) + 6 * BEAT_FRAMES],
        || format!("part covers {:?}", range(placed[0])),
    )?;
    let plain_media = files[0].media;
    report.insert(
        "plain".into(),
        serde_json::json!({ "run": run, "files": files }),
    );

    // B: the pair with a two-bar count-in, bar 5 to bar 6 and a beat.
    arm_audio(instance, mono, false)?;
    for track in &pair {
        arm_audio(instance, *track, true)?;
    }
    transport(instance, "count-in 2 bars", TransportAction::SetCountIn(2))?;
    let (run, files) = take(instance, variant, bar(5), 8, None, |heard| {
        heard.q0 + BAR_FRAMES + BEAT_FRAMES
    })?;
    // The eight count-in clicks precede the downbeat by one beat each.
    let count_in: Vec<u64> = (1..=8)
        .rev()
        .map(|beat| run.heard.q0 - beat * BEAT_FRAMES)
        .collect();
    expect("count-in", run.clicks.starts_with(&count_in), || {
        format!("count-in clicks at {:?}, expected {count_in:?}", run.clicks)
    })?;
    for track in &pair {
        let placed = on(&files, *track);
        expect("count-in take", placed.len() == 1, || {
            format!("track {track}: {placed:?}")
        })?;
        expect(
            "count-in take",
            range(placed[0]) == [frame_of(bar(5)), frame_of(bar(5)) + 5 * BEAT_FRAMES],
            || format!("track {track}: part covers {:?}", range(placed[0])),
        )?;
    }
    report.insert(
        "count_in".into(),
        serde_json::json!({ "run": run, "files": files }),
    );

    // C: the pair with a punch range from bar 8 beat 2 to bar 9 beat 2, played from bar 8.
    transport(instance, "count-in off", TransportAction::SetCountIn(0))?;
    transport(instance, "punch on", TransportAction::TogglePunch)?;
    let punch = [bar(8) + 960, bar(9) + 960];
    transport(
        instance,
        "punch range",
        TransportAction::SetPunchRange(punch),
    )?;
    let (run, files) = take(instance, variant, bar(8), 0, None, |heard| {
        heard.q0 + 2 * BAR_FRAMES
    })?;
    for track in &pair {
        let placed = on(&files, *track);
        expect(
            "punch take",
            placed.len() == 1 && range(placed[0]) == [frame_of(punch[0]), frame_of(punch[1])],
            || format!("track {track}: {placed:?}, punch {punch:?}"),
        )?;
    }
    transport(instance, "punch off", TransportAction::TogglePunch)?;
    report.insert(
        "punch".into(),
        serde_json::json!({ "run": run, "files": files }),
    );

    // D: Replace over the middle of the plain take, bar 2 beat 3 to bar 3.
    for track in &pair {
        arm_audio(instance, *track, false)?;
    }
    arm_audio(instance, mono, true)?;
    transport(
        instance,
        "audio record mode Replace",
        TransportAction::SetAudioRecordMode(Mode::Replace),
    )?;
    let (run, files) = take(instance, variant, bar(2) + 2 * 960, 0, None, |heard| {
        heard.q0 + 2 * BEAT_FRAMES
    })?;
    let replaced = on(&files, mono);
    expect(
        "Replace take",
        files.len() == 1
            && replaced.len() == 1
            && range(replaced[0]) == [frame_of(bar(2)) + 2 * BEAT_FRAMES, frame_of(bar(3))],
        || format!("{files:?}"),
    )?;
    // The covered middle of the plain take is removed; its two ends stay in place.
    let grid = PartGrid::new(&instance.session.view.project.timeline, RATE)?;
    let rest: Vec<_> = recording::placements(
        &instance.session.view.project.audio_parts,
        plain_media,
        &grid,
    )
    .into_iter()
    .map(|(_, placement)| {
        (
            placement.song,
            placement.offset,
            placement.frames,
            placement.muted,
        )
    })
    .collect();
    let half = 2 * BEAT_FRAMES;
    expect(
        "Replace take",
        rest == [
            (frame_of(bar(2)), 0, half, false),
            (frame_of(bar(3)), BAR_FRAMES, half, false),
        ],
        || format!("the plain take now plays {rest:?}"),
    )?;
    report.insert(
        "replace".into(),
        serde_json::json!({ "run": run, "files": files, "state": summary(instance) }),
    );

    // E: a New take over the pair's count-in parts, bar 5 to bar 6 and a beat: grouped takes.
    arm_audio(instance, mono, false)?;
    for track in &pair {
        arm_audio(instance, *track, true)?;
    }
    transport(
        instance,
        "audio record mode New take",
        TransportAction::SetAudioRecordMode(Mode::NewTake),
    )?;
    let (run, files) = take(instance, variant, bar(5), 0, None, |heard| {
        heard.q0 + BAR_FRAMES + BEAT_FRAMES
    })?;
    let mut groups = Vec::new();
    for track in &pair {
        let placed = on(&files, *track);
        expect(
            "New take",
            placed.len() == 1
                && placed[0].take == Some(1)
                && range(placed[0]) == [frame_of(bar(5)), frame_of(bar(5)) + 5 * BEAT_FRAMES],
            || format!("track {track}: {placed:?}"),
        )?;
        let part = instance.session.view.project.audio_parts.tracks[track]
            .iter()
            .find(|part| part.id == placed[0].part)
            .ok_or("the New take part is missing")?;
        groups.push((part.take_count(), part.group()));
    }
    expect(
        "New take",
        groups[0] == groups[1] && groups[0].0 == 2 && groups[0].1.is_some(),
        || format!("the pair's (takes, group) are {groups:?}"),
    )?;
    report.insert(
        "new_take".into(),
        serde_json::json!({ "run": run, "files": files, "state": summary(instance) }),
    );

    // F: three loop passes over bar 11 on the mono track in New take mode, stopped in the
    // fourth pass.
    for track in &pair {
        arm_audio(instance, *track, false)?;
    }
    arm_audio(instance, mono, true)?;
    let looped = [bar(11), bar(12)];
    transport(
        instance,
        "loop range",
        TransportAction::SetLoopRange(looped),
    )?;
    transport(instance, "loop on", TransportAction::ToggleLoop)?;
    let (run, files) = take(instance, variant, bar(11), 0, Some(looped), |heard| {
        heard.output(3, frame_of(bar(11)) + BEAT_FRAMES)
    })?;
    recording::expect_bar_clicks(
        &run,
        &(0..4)
            .map(|pass| (pass, frame_of(bar(11))))
            .collect::<Vec<_>>(),
    )?;
    let passes: Vec<_> = on(&files, mono)
        .into_iter()
        .map(|placement| {
            (
                placement.take,
                placement.song,
                placement.offset,
                placement.frames,
            )
        })
        .collect();
    let left = frame_of(bar(11));
    expect(
        "loop take",
        files.len() == 1
            && files[0].frames == 3 * BAR_FRAMES + BEAT_FRAMES
            && passes
                == (0..3)
                    .map(|pass| (Some(pass as usize), left, pass * BAR_FRAMES, BAR_FRAMES))
                    .collect::<Vec<_>>(),
        || format!("{files:?}"),
    )?;
    transport(instance, "loop off", TransportAction::ToggleLoop)?;
    report.insert(
        "loop".into(),
        serde_json::json!({ "run": run, "files": files, "state": summary(instance) }),
    );

    // The result, unmuted and without the click.
    arm_audio(instance, mono, false)?;
    for track in [mono, pair[0], pair[1]] {
        set_mute(instance, track, false)?;
    }
    transport(instance, "click off", TransportAction::ToggleClick)?;
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, "result")?;
    report.insert("result".into(), summary(instance));
    Ok(Rendered {
        audio: Some(audio),
        state: serde_json::Value::Object(report),
    })
}
