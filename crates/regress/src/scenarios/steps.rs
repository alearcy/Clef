//! Session-action steps shared by the scenarios. Every step applies a real session action
//! through `Instance::apply`; nothing here edits the project directly.
use super::Context;
use crate::{fixtures::Fixture, instance::Instance, synth, wav::Result};
use clef_model::{
    midi::{ClipEdit, EventChange},
    mixer::{Control, Target},
    project::{ChannelFormat, Project, TrackKind},
    timeline::QUARTER,
};
use clef_session::{Action, InsertAction, MixChange, SendEdit, TransportAction};
use std::path::PathBuf;

/// The model's current edit epoch, which mixer, send and insert actions must name.
pub fn epoch(instance: &Instance) -> u64 {
    instance.session.view.project_epoch
}

pub fn last_track(instance: &Instance) -> Result<u64> {
    Ok(instance
        .session
        .view
        .project
        .tracks
        .last()
        .ok_or("no track was added")?
        .id)
}

pub fn track(project: &Project, id: u64) -> Result<&clef_model::project::Track> {
    project
        .tracks
        .iter()
        .find(|track| track.id == id)
        .ok_or_else(|| format!("track {id} is missing").into())
}

pub fn new_project(instance: &mut Instance) -> Result<()> {
    instance.apply("new project", Action::New)
}

pub fn add_instrument(
    instance: &mut Instance,
    context: &Context,
    fixture: Fixture,
    name: &str,
) -> Result<u64> {
    instance.apply(
        &format!("add instrument track {name} ({fixture:?})"),
        Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 1,
            name: name.into(),
            plugin: Some(context.fixtures.plugin(fixture)),
        },
    )?;
    last_track(instance)
}

pub fn add_audio_track(instance: &mut Instance, name: &str) -> Result<u64> {
    instance.apply(
        &format!("add stereo audio track {name}"),
        Action::AddAudioTracks {
            count: 1,
            name: name.into(),
            format: ChannelFormat::Stereo,
            next_free: false,
        },
    )?;
    last_track(instance)
}

/// Add a bus, optionally assigning `assign`'s output to it.
pub fn add_bus(instance: &mut Instance, assign: Option<u64>) -> Result<u64> {
    instance.apply(
        &format!("add bus (assign {assign:?})"),
        Action::AddBus { assign },
    )?;
    last_track(instance)
}

pub fn add_insert(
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

pub fn mix_change(instance: &Instance, target: Target, control: Control, value: i16) -> MixChange {
    MixChange {
        epoch: epoch(instance),
        target,
        control,
        value,
    }
}

pub fn commit_mix(
    instance: &mut Instance,
    target: Target,
    control: Control,
    value: i16,
) -> Result<()> {
    let change = mix_change(instance, target, control, value);
    instance.apply(
        &format!("commit {control:?} {value} on {target:?}"),
        Action::CommitMix(change),
    )
}

pub fn send_edit(instance: &mut Instance, track: u64, label: &str, edit: SendEdit) -> Result<()> {
    let epoch = epoch(instance);
    instance.apply(label, Action::Send { epoch, track, edit })
}

/// Add a send from `track` to `target` with `level` (tenths of a dB), pre- or post-fader.
/// Returns the send's ID.
pub fn add_send(
    instance: &mut Instance,
    track: u64,
    target: u64,
    level: i16,
    pre: bool,
) -> Result<u64> {
    send_edit(
        instance,
        track,
        &format!("send {track} to {target}"),
        SendEdit::Add { target },
    )?;
    let id = self::track(&instance.session.view.project, track)?
        .sends
        .last()
        .ok_or("the send was not added")?
        .id;
    send_edit(
        instance,
        track,
        &format!("commit send level {level}"),
        SendEdit::CommitLevel { id, level },
    )?;
    if pre {
        send_edit(
            instance,
            track,
            "set send pre-fader",
            SendEdit::SetPre { id, pre: true },
        )?;
    }
    Ok(id)
}

/// Create a clip from tick 0 to `length` on `track` and insert `changes` as one edit.
pub fn notes(
    instance: &mut Instance,
    track: u64,
    label: &'static str,
    length: u64,
    changes: Vec<EventChange>,
) -> Result<()> {
    let expected = instance.session.view.project.midi.clone();
    instance.apply(
        "create clip",
        Action::EditClips {
            expected,
            edit: ClipEdit::Create {
                track,
                start: 0,
                end: length,
            },
        },
    )?;
    edit_notes(instance, track, label, changes)
}

/// Apply `changes` to the first clip of `track` as one edit labelled `label`.
pub fn edit_notes(
    instance: &mut Instance,
    track: u64,
    label: &'static str,
    changes: Vec<EventChange>,
) -> Result<()> {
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

/// Save the project as a new package `name` in the instance's root (importing audio needs a
/// saved project). Saving restarts the instance's engine. The project may be dirty again
/// afterwards: reattaching instrument brokers after the restart marks a change.
pub fn save(instance: &mut Instance, name: &str) -> Result<PathBuf> {
    let path = instance.path(name);
    instance.apply(
        &format!("save package {name}"),
        Action::Save {
            path: path.clone(),
            replace: false,
            track_name: None,
            use_retained: Vec::new(),
        },
    )?;
    Ok(path)
}

/// Write seeded synthetic media of `frames` frames into the instance and import it onto
/// `track` at `at` ticks.
pub fn import_media(
    instance: &mut Instance,
    track: u64,
    seed: u64,
    frames: usize,
    at: u64,
) -> Result<()> {
    let source: PathBuf = instance.path(&format!("Synthetic Media {seed:x}.wav"));
    let media = synth::media(seed, frames, instance.rate as usize / 50);
    crate::wav::write_pcm24(&source, instance.rate, &media)?;
    instance.apply(
        &format!("import synthetic media at tick {at}"),
        Action::ImportAudio {
            files: vec![source],
            track: Some(track),
            at,
        },
    )
}

/// Locate to the start, let the engine acknowledge it, and start playback on the next
/// rendered callback. A deferred Play would start at a load-dependent callback, so it fails.
pub fn play_from_start(instance: &mut Instance) -> Result<()> {
    instance.apply(
        "locate to start",
        Action::Transport(TransportAction::Locate(0)),
    )?;
    instance.idle_until_ready()?;
    instance.apply("play", Action::Transport(TransportAction::Play))?;
    if instance.session.engine_waiting() == Some("deferred Play") {
        return Err("Play was deferred although every load had finished".into());
    }
    Ok(())
}

/// Stop, and let the engine acknowledge it, as the device's next callbacks would.
pub fn stop(instance: &mut Instance) -> Result<()> {
    instance.apply("stop", Action::Transport(TransportAction::Stop))?;
    instance.idle_until_ready()
}

/// Ticks per frame conversions at the default 120 BPM: one quarter is half a second.
pub fn ticks_to_frames(ticks: u64, rate: u32) -> usize {
    (ticks * u64::from(rate) / (2 * QUARTER)) as usize
}

/// A readable summary of the project's content, without opaque plugin state: tracks,
/// routing, mixer, inserts, MIDI and audio parts. View-only state is left out.
pub fn content(project: &Project) -> serde_json::Value {
    serde_json::json!({
        "tracks": project.tracks.iter().map(|track| serde_json::json!({
            "id": track.id,
            "name": track.name,
            "kind": format!("{:?}", track.kind),
            "plugin": track.plugin.as_ref().map(|plugin| &plugin.name),
            "output": track.output,
            "sends": track.sends.iter().map(|send| (send.target, send.level, send.pre, send.enabled)).collect::<Vec<_>>(),
            "inserts": track.inserts.iter().map(|insert| &insert.plugin.name).collect::<Vec<_>>(),
            "mix": format!("{:?}", track.mix),
            "midi": project.midi.clips(track.id).iter().map(|clip| format!("{clip:?}")).collect::<Vec<_>>(),
        })).collect::<Vec<_>>(),
        "master_inserts": project.master_inserts.iter().map(|insert| &insert.plugin.name).collect::<Vec<_>>(),
        "audio_parts": format!("{:?}", project.audio_parts.tracks),
    })
}

/// A summary of the instance's project and session state for the report.
pub fn summary(instance: &Instance) -> serde_json::Value {
    let view = &instance.session.view;
    serde_json::json!({
        "content": content(&view.project),
        "history": view.edit_history.labels,
        "cursor": view.edit_history.cursor,
        "dirty": view.dirty,
        "message": view.message,
    })
}
