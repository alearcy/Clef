//! M1: the first whole-session multitrack reference render.
//!
//! Two distinct instrument tracks and an audio track play through a track insert, a bus with
//! an insert reached by an output assignment and a post-fader send, and a Master insert.
//! Every step is a session action; the audio comes from the engine's mix through the manual
//! driver.
use super::{Classification, Context, Partition, Rendered, Scenario, Variant};
use crate::{fixtures::Fixture, instance::Instance, synth, wav::Result};
use clef_model::{
    midi::ClipEdit,
    mixer::{Control, Target},
    project::{ChannelFormat, TrackKind},
    timeline::QUARTER,
};
use clef_session::{Action, InsertAction, MixChange, SendEdit, TransportAction};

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
                seed: SEED,
                frames: FRAMES,
            })
        })
        .collect()
}

fn last_track(instance: &Instance) -> Result<u64> {
    Ok(instance
        .session
        .view
        .project
        .tracks
        .last()
        .ok_or("no track was added")?
        .id)
}

fn epoch(instance: &Instance) -> u64 {
    instance.session.view.project_epoch
}

fn add_instrument(instance: &mut Instance, context: &Context, fixture: Fixture) -> Result<u64> {
    instance.apply(
        &format!("add instrument track ({fixture:?})"),
        Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 1,
            name: format!("{fixture:?}"),
            plugin: Some(context.fixtures.plugin(fixture)),
        },
    )?;
    last_track(instance)
}

fn add_insert(
    instance: &mut Instance,
    context: &Context,
    target: Target,
    fixture: Fixture,
) -> Result<()> {
    let epoch = epoch(instance);
    instance.apply(
        &format!("add insert {fixture:?} on {target:?}"),
        Action::Insert(
            epoch,
            target,
            InsertAction::Add {
                before: None,
                plugin: context.fixtures.plugin(fixture),
            },
        ),
    )
}

fn commit_mix(instance: &mut Instance, target: Target, control: Control, value: i16) -> Result<()> {
    let epoch = epoch(instance);
    instance.apply(
        &format!("commit {control:?} {value} on {target:?}"),
        Action::CommitMix(MixChange {
            epoch,
            target,
            control,
            value,
        }),
    )
}

fn notes(
    instance: &mut Instance,
    track: u64,
    label: &'static str,
    changes: Vec<clef_model::midi::EventChange>,
) -> Result<()> {
    let expected = instance.session.view.project.midi.clone();
    instance.apply(
        "create clip",
        Action::EditClips {
            expected,
            edit: ClipEdit::Create {
                track,
                start: 0,
                end: 4 * QUARTER,
            },
        },
    )?;
    let expected = instance.session.view.project.midi.clone();
    let clip = expected.clips(track).first().ok_or("no clip")?.id();
    instance.apply(
        label,
        Action::EditClips {
            expected,
            edit: ClipEdit::EditEvents {
                clip,
                label,
                take: None,
                changes,
            },
        },
    )
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    instance.apply("new project", Action::New)?;
    let impulse = add_instrument(instance, context, Fixture::ImpulseClap)?;
    let synth_track = add_instrument(instance, context, Fixture::TestSynth)?;
    instance.apply(
        "add stereo audio track",
        Action::AddAudioTracks {
            count: 1,
            name: "Media".into(),
            format: ChannelFormat::Stereo,
            next_free: false,
        },
    )?;
    let media = last_track(instance)?;
    instance.apply(
        "add bus assigned from the synth",
        Action::AddBus {
            assign: Some(synth_track),
        },
    )?;
    let bus = last_track(instance)?;
    let epoch_now = epoch(instance);
    instance.apply(
        "send impulse to bus",
        Action::Send {
            epoch: epoch_now,
            track: impulse,
            edit: SendEdit::Add { target: bus },
        },
    )?;
    let send = instance
        .session
        .view
        .project
        .tracks
        .iter()
        .find(|track| track.id == impulse)
        .and_then(|track| track.sends.last())
        .ok_or("the send was not added")?
        .id;
    let epoch_now = epoch(instance);
    instance.apply(
        "commit send level -6 dB",
        Action::Send {
            epoch: epoch_now,
            track: impulse,
            edit: SendEdit::CommitLevel {
                id: send,
                level: -60,
            },
        },
    )?;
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
    let source = instance.path("Synthetic Media.wav");
    let frames = synth::media(
        variant.seed,
        variant.rate as usize / 4,
        variant.rate as usize / 50,
    );
    crate::wav::write_pcm24(&source, variant.rate, &frames)?;
    instance.apply(
        "import synthetic media at beat 2",
        Action::ImportAudio {
            files: vec![source],
            track: Some(media),
            at: QUARTER,
        },
    )?;

    notes(
        instance,
        impulse,
        "draw impulse notes",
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
        vec![
            synth::note(120, 900, 0, 57, 90),
            synth::note(120, 900, 0, 64, 70),
            synth::note(480, 1_300, 0, 69, 100),
        ],
    )?;

    instance.apply(
        "locate to start",
        Action::Transport(TransportAction::Locate(0)),
    )?;
    instance.idle_until_ready()?;
    // Play is consumed by the first rendered callback; a deferred Play would start at a
    // later, load-dependent callback, so it is a failure here.
    instance.apply("play", Action::Transport(TransportAction::Play))?;
    if instance.session.engine_waiting() == Some("deferred Play") {
        return Err("Play was deferred although every load had finished".into());
    }
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    instance.apply("stop", Action::Transport(TransportAction::Stop))?;

    let project = &instance.session.view.project;
    let state = serde_json::json!({
        "tracks": project.tracks.iter().map(|track| serde_json::json!({
            "name": track.name,
            "kind": format!("{:?}", track.kind),
            "plugin": track.plugin.as_ref().map(|plugin| &plugin.name),
            "output": track.output,
            "sends": track.sends.iter().map(|send| (send.target, send.level, send.pre, send.enabled)).collect::<Vec<_>>(),
            "inserts": track.inserts.iter().map(|insert| &insert.plugin.name).collect::<Vec<_>>(),
            "mix": format!("{:?}", track.mix),
        })).collect::<Vec<_>>(),
        "master_inserts": project.master_inserts.iter().map(|insert| &insert.plugin.name).collect::<Vec<_>>(),
        "audio_parts": format!("{:?}", project.audio_parts.tracks),
        "history": instance.session.view.edit_history.labels,
        "dirty": instance.session.view.dirty,
        "message": instance.session.view.message,
    });
    Ok(Rendered { audio, state })
}
