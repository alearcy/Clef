//! M1: the first whole-session multitrack reference render.
//!
//! Two distinct instrument tracks and an audio track play through a track insert, a bus with
//! an insert reached by an output assignment and a post-fader send, and a Master insert.
//! Every step is a session action; the audio comes from the engine's mix through the manual
//! driver.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant,
    steps::{
        add_audio_track, add_bus, add_insert, add_instrument, add_send, commit_mix, import_media,
        new_project, notes, play_from_start, stop, summary,
    },
};
use crate::{fixtures::Fixture, instance::Instance, synth, wav::Result};
use clef_model::{
    mixer::{Control, Target},
    timeline::QUARTER,
};
use clef_session::Action;

pub const SCENARIO: Scenario = Scenario {
    name: "multitrack-render",
    summary: "Impulse CLAP + TestSynth VST3 + imported stereo media through track/bus/Master \
              inserts, an output assignment and a post-fader send",
    classification: Classification::NativeFixture,
    variants,
    run,
};

/// Rendered frames. The fixture plugins switch to 257 samples of latency once they have
/// processed 48 000 frames; the render, plus the engine's lead, stays below that (PDC
/// changes are an M2 scenario).
const FRAMES: usize = 36_000;
const BUFFER: u32 = 512;
const SEED: u64 = 0x7420_0001;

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
                frames: FRAMES,
            })
        })
        .collect()
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    new_project(instance)?;
    let impulse = add_instrument(instance, context, Fixture::ImpulseClap, "ImpulseClap")?;
    let synth_track = add_instrument(instance, context, Fixture::TestSynth, "TestSynth")?;
    let media = add_audio_track(instance, "Media")?;
    let bus = add_bus(instance, Some(synth_track))?;
    add_send(instance, impulse, bus, -60, false)?;
    add_insert(
        instance,
        context,
        Target::Track(impulse),
        Fixture::InsertClap,
    )?;
    add_insert(instance, context, Target::Bus(bus), Fixture::InsertVst3)?;
    add_insert(instance, context, Target::Master, Fixture::InsertClap)?;
    commit_mix(instance, Target::Track(media), Control::Fader, -35)?;
    commit_mix(instance, Target::Track(synth_track), Control::Pan, -40)?;
    commit_mix(instance, Target::Bus(bus), Control::Fader, -20)?;

    let package = instance.path("Multitrack.clef");
    instance.apply(
        "save package",
        Action::Save {
            path: package,
            replace: false,
            track_name: None,
            use_retained: Vec::new(),
        },
    )?;
    import_media(
        instance,
        media,
        variant.seed,
        variant.rate as usize / 4,
        QUARTER,
    )?;
    notes(
        instance,
        impulse,
        "draw impulse notes",
        4 * QUARTER,
        vec![
            synth::note(0, 120, 0, 60, 100),
            synth::note(240, 360, 0, 62, 80),
            synth::note(600, 700, 0, 64, 127),
            synth::note(1_000, 1_100, 0, 65, 64),
        ],
    )?;
    notes(
        instance,
        synth_track,
        "draw synth chord",
        4 * QUARTER,
        vec![
            synth::note(120, 900, 0, 57, 90),
            synth::note(120, 900, 0, 64, 70),
            synth::note(480, 1_300, 0, 69, 100),
        ],
    )?;

    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    Ok(Rendered {
        audio: Some(audio),
        state: summary(instance),
    })
}
