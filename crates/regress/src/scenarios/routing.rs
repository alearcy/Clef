//! M2: routing through real workers, with mixer changes at exact driver frames.
//!
//! One impulse source feeds the Master directly, a bus without inserts through a pre-fader
//! send and a bus with a fixed-latency effect followed by a gain effect through a post-fader
//! send. PDC aligns the unequal-latency paths on the Master sum. A second impulse track
//! plays between the source's impulses. During playback the source fader changes (only
//! the direct and post-fader paths follow), the second track is muted and unmuted, the
//! source is soloed (its buses stay audible) and the post-fader send is disabled while the
//! bus effect still holds the last impulse it received.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant,
    steps::{
        add_bus, add_insert, add_instrument, add_send, commit_mix, epoch, mix_change, new_project,
        notes, play_from_start, stop, summary, ticks_to_frames,
    },
};
use crate::{
    fixtures::Fixture,
    instance::{Cue, Instance},
    synth,
    wav::Result,
};
use clef_model::{
    mixer::{Control, Target},
    timeline::QUARTER,
};
use clef_session::{Action, SendEdit};

pub const SCENARIO: Scenario = Scenario {
    name: "routing",
    summary: "Pre/post sends to two buses, bus gain without inserts, a fixed-latency + gain \
              bus chain aligned by PDC, and fader, mute, solo and send-disable changes at \
              exact frames during playback",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const BUFFER: u32 = 512;
const SEED: u64 = 0x7420_0003;
/// Source impulses every half beat from tick 0; the other track's fall halfway between.
const STEP: u64 = QUARTER / 4;
const NOTES: u64 = 9;
/// The callback frame at which the mix consumes timeline tick 0, about 2 000 frames before
/// the output onset. Measured from a candidate render whose send disable fell before the
/// impulse: the impulse kept 39 % (48 kHz) and 14 % (44.1 kHz) of its post-send level in the
/// send's linear rate/200-frame ramp, which places it 146 and 190 frames after that cue.
const START: usize = 2_632;
/// Frames after the source impulse at `SEND_OFF_NOTE` enters the post bus at which the send
/// is disabled: inside the effect's 257-sample delay, so the impulse is still to come out.
const SEND_OFF_DELAY: usize = 128;
const SEND_OFF_NOTE: u64 = 7;

fn frames(rate: u32) -> usize {
    ticks_to_frames(NOTES * STEP + STEP, rate) + 8_192
}

fn variants() -> Vec<Variant> {
    [44_100, 48_000]
        .into_iter()
        .flat_map(|rate| {
            [Partition::Fixed, Partition::Uneven].map(|partition| Variant {
                rate,
                buffer: BUFFER,
                partition,
                case: "",
                seed: SEED,
                frames: frames(rate),
            })
        })
        .collect()
}

/// The callback frame at which the mix consumes timeline tick `tick`.
fn callback(tick: u64, rate: u32) -> usize {
    START + ticks_to_frames(tick, rate)
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    let rate = variant.rate;
    new_project(instance)?;
    let source = add_instrument(instance, context, Fixture::SteadyClap, "Source")?;
    let other = add_instrument(instance, context, Fixture::SteadyClap, "Other")?;
    let pre_bus = add_bus(instance, None)?;
    let post_bus = add_bus(instance, None)?;
    add_insert(
        instance,
        context,
        Target::Bus(post_bus),
        Fixture::FixedLatencyInsertClap,
    )?;
    add_insert(
        instance,
        context,
        Target::Bus(post_bus),
        Fixture::SteadyInsertClap,
    )?;
    add_send(instance, source, pre_bus, -30, true)?;
    let post_send = add_send(instance, source, post_bus, -60, false)?;
    commit_mix(instance, Target::Bus(pre_bus), Control::Fader, -40)?;
    commit_mix(instance, Target::Track(other), Control::Pan, -100)?;
    let length = (NOTES + 1) * STEP;
    notes(
        instance,
        source,
        "draw source impulses",
        length,
        (0..NOTES)
            .map(|index| synth::note(index * STEP, index * STEP + 60, 0, 60, 100))
            .collect(),
    )?;
    notes(
        instance,
        other,
        "draw other impulses",
        length,
        (0..NOTES)
            .map(|index| {
                let tick = index * STEP + STEP / 2;
                synth::note(tick, tick + 60, 0, 64, 100)
            })
            .collect(),
    )?;

    // Changes fall a quarter step after an event, far from both neighbours, except the send
    // disable, which must land inside the post bus effect's delay.
    let between = |index: u64| callback(index * STEP + STEP / 4, rate);
    let mix = move |target: Target, control: Control, value: i16| {
        move |instance: &Instance| Action::CommitMix(mix_change(instance, target, control, value))
    };
    let cues = vec![
        Cue::new(
            between(2),
            "source fader -6 dB",
            mix(Target::Track(source), Control::Fader, -60),
        ),
        Cue::new(
            between(3),
            "mute other",
            mix(Target::Track(other), Control::Mute, 1),
        ),
        Cue::new(
            between(4),
            "unmute other",
            mix(Target::Track(other), Control::Mute, 0),
        ),
        Cue::new(
            between(5),
            "solo source",
            mix(Target::Track(source), Control::Solo, 1),
        ),
        Cue::new(
            callback(SEND_OFF_NOTE * STEP, rate) + SEND_OFF_DELAY,
            "disable the post-fader send",
            move |instance: &Instance| Action::Send {
                epoch: epoch(instance),
                track: source,
                edit: SendEdit::SetEnabled {
                    id: post_send,
                    enabled: false,
                },
            },
        ),
    ];

    play_from_start(instance)?;
    let audio = instance.render_with(
        &variant.partition.sizes(variant.buffer),
        variant.frames,
        cues,
    )?;
    stop(instance)?;
    Ok(Rendered {
        audio: Some(audio),
        state: summary(instance),
    })
}
