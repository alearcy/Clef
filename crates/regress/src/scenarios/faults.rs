//! M2: worker failure and injected lateness through real workers.
//!
//! `failure`: an instrument whose worker terminates on its trigger note and a bus effect whose
//! worker terminates at a fixed processed-frame count, beside healthy instrument and audio
//! tracks. `lateness`: an audio track insert with one block that sleeps 600 ms under a
//! 400 ms worker budget. Each fault is compared with a fault-free twin render that swaps
//! only the faulty fixture for its steady counterpart: the renders must be equal before the
//! fault and differ after it, so a scenario cannot pass without injecting anything.
//! Classification: native fixture. The lateness is injected; it is not a performance
//! measurement.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, difference,
    steps::{
        add_audio_track, add_bus, add_insert, add_instrument, add_send, import_media, new_project,
        notes, play_from_start, save, stop, track,
    },
};
use crate::{
    fixtures::Fixture,
    instance::Instance,
    synth,
    wav::{Audio, Result},
};
use clef_model::{mixer::Target, timeline::QUARTER};
use std::time::Duration;

pub const SCENARIO: Scenario = Scenario {
    name: "worker-faults",
    summary: "An instrument worker and a bus effect worker terminate at exact positions while \
              healthy tracks play; one injected late insert block under a 400 ms budget",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const BUFFER: u32 = 512;
const SEED: u64 = 0x7420_0004;
const FAILURE: &str = "failure";
const LATENESS: &str = "lateness";
/// The worker budget of the lateness case; the late fixture block sleeps 600 ms.
const LATE_BUDGET: Duration = Duration::from_millis(400);
/// The fault instrument terminates its worker on this key (`FAULT_KEY` in the fixture).
const FAULT_KEY: u8 = 0;
/// Block size of plugin processing: a late block outputs dry for this many frames.
const BLOCK: usize = 128;
const FRAMES: usize = 40_000;

fn variants() -> Vec<Variant> {
    [FAILURE, LATENESS]
        .into_iter()
        .flat_map(|case| {
            [Partition::Fixed, Partition::Uneven].map(|partition| Variant {
                rate: 48_000,
                buffer: BUFFER,
                partition,
                case,
                seed: SEED,
                frames: FRAMES,
            })
        })
        .collect()
}

/// The fixtures a render uses; twins swap one faulty fixture for its steady counterpart.
#[derive(Clone, Copy, Debug)]
struct Cast {
    instrument: Fixture,
    effect: Fixture,
}

/// The project's track IDs.
struct Tracks {
    faulty: u64,
    effect_owner: u64,
}

/// Build the case's project through actions, render it and stop.
fn render(
    instance: &mut Instance,
    context: &Context,
    variant: &Variant,
    cast: Cast,
) -> Result<(Audio, Tracks)> {
    if variant.case == LATENESS {
        instance.set_worker_budget(LATE_BUDGET);
    }
    new_project(instance)?;
    let healthy = add_instrument(instance, context, Fixture::SteadyClap, "Healthy")?;
    let faulty = if variant.case == FAILURE {
        add_instrument(instance, context, cast.instrument, "Faulty")?
    } else {
        0
    };
    let media = add_audio_track(instance, "Media")?;
    let effect_owner = if variant.case == FAILURE {
        let bus = add_bus(instance, None)?;
        add_insert(instance, context, Target::Bus(bus), cast.effect)?;
        add_send(instance, media, bus, 0, false)?;
        bus
    } else {
        add_insert(instance, context, Target::Track(media), cast.effect)?;
        media
    };
    save(instance, "Faults.clef")?;
    import_media(
        instance,
        media,
        variant.seed,
        variant.rate as usize * 3 / 4,
        0,
    )?;
    notes(
        instance,
        healthy,
        "draw healthy impulses",
        2 * QUARTER,
        (0..10)
            .map(|index| synth::note(index * 120, index * 120 + 60, 0, 60, 100))
            .collect(),
    )?;
    if variant.case == FAILURE {
        notes(
            instance,
            faulty,
            "draw faulty impulses and the trigger note",
            2 * QUARTER,
            [
                (60, 62),
                (180, 62),
                (300, FAULT_KEY),
                (420, 62),
                (540, 62),
                (660, 62),
            ]
            .into_iter()
            .map(|(tick, key)| synth::note(tick, tick + 30, 0, key, 100))
            .collect(),
        )?;
    }
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    instance.session.service();
    Ok((
        audio,
        Tracks {
            faulty,
            effect_owner,
        },
    ))
}

/// Render a fault-free twin in a fresh instance; its trace joins the main one.
fn twin(
    instance: &mut Instance,
    context: &Context,
    variant: &Variant,
    cast: Cast,
) -> Result<Audio> {
    let mut fresh = Instance::launch(
        &context.scratch,
        context.executable.clone(),
        variant.rate,
        variant.buffer,
    )?;
    let result = render(&mut fresh, context, variant, cast).map(|(audio, _)| audio);
    instance.trace.extend(fresh.trace.drain(..).map(|mut step| {
        step.label = format!("twin {cast:?}: {}", step.label);
        step
    }));
    result
}

/// Keep a twin render in the scenario report as `<variant>-twin-<label>.wav` when a check
/// against it fails; the faulty render is kept by the reference comparison.
fn keep_twin(context: &Context, variant: &Variant, label: &str, twin: &Audio) {
    let path = context
        .run_directory
        .join(SCENARIO.name)
        .join(format!("{}-twin-{label}.wav", variant.name()));
    let _ = crate::wav::write(&path, twin);
}

/// The fault must change the audio relative to its twin; returns the differing frames.
fn changed_by(
    context: &Context,
    variant: &Variant,
    label: &str,
    actual: &Audio,
    twin: &Audio,
) -> Result<(usize, usize)> {
    difference(actual, twin).ok_or_else(|| {
        keep_twin(context, variant, label, twin);
        format!("{label}: the render equals its fault-free twin, so nothing was injected").into()
    })
}

/// The status the session reports for the effect slot of `owner`.
fn insert_error(instance: &Instance, owner: u64) -> Result<String> {
    let id = track(&instance.session.view.project, owner)?
        .inserts
        .first()
        .ok_or("the effect slot is missing")?
        .id;
    Ok(instance
        .session
        .view
        .inserts
        .get(&id)
        .ok_or("the session reports no view for the effect")?
        .error
        .clone())
}

fn status(instance: &Instance, id: u64) -> String {
    instance
        .session
        .view
        .state(id)
        .map_or_else(|| "(none)".into(), |state| state.status.clone())
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    if variant.case == FAILURE {
        let cast = Cast {
            instrument: Fixture::FaultClap,
            effect: Fixture::FaultInsertClap,
        };
        let (audio, tracks) = render(instance, context, variant, cast)?;
        let faulty_status = status(instance, tracks.faulty);
        let effect_error = insert_error(instance, tracks.effect_owner)?;
        if faulty_status != "Quarantined" {
            return Err(format!(
                "the failed instrument track reports {faulty_status:?}, expected \"Quarantined\""
            )
            .into());
        }
        if effect_error.is_empty() {
            return Err("the session reports no error for the failed bus effect".into());
        }
        let instrument_twin = twin(
            instance,
            context,
            variant,
            Cast {
                instrument: Fixture::SteadyClap,
                ..cast
            },
        )?;
        let effect_twin = twin(
            instance,
            context,
            variant,
            Cast {
                effect: Fixture::SteadyInsertClap,
                ..cast
            },
        )?;
        let instrument_change = changed_by(
            context,
            variant,
            "instrument-fault",
            &audio,
            &instrument_twin,
        )?;
        let effect_change = changed_by(context, variant, "effect-fault", &audio, &effect_twin)?;
        // Healthy tracks keep playing: after the instrument fault, audible frames still
        // equal the twin's.
        let healthy = (instrument_change.0..audio.frames.len())
            .filter(|&index| {
                audio.frames[index] != [0.0; 2]
                    && audio.frames[index] == instrument_twin.frames[index]
            })
            .count();
        if healthy == 0 {
            keep_twin(context, variant, "instrument-fault", &instrument_twin);
            return Err("nothing healthy plays after the instrument fault".into());
        }
        return Ok(Rendered {
            audio: Some(audio),
            state: serde_json::json!({
                "faulty_track_status": faulty_status,
                "bus_effect_error": effect_error,
                "instrument_fault_changes_frames": instrument_change,
                "effect_fault_changes_frames": effect_change,
                "healthy_frames_after_instrument_fault": healthy,
                "message": instance.session.view.message,
            }),
        });
    }

    let cast = Cast {
        instrument: Fixture::SteadyClap,
        effect: Fixture::LateInsertClap,
    };
    let (audio, tracks) = render(instance, context, variant, cast)?;
    let late_error = insert_error(instance, tracks.effect_owner)?;
    if !late_error.is_empty() {
        return Err(format!("a late block must not fail the effect: {late_error}").into());
    }
    let fault_free = twin(
        instance,
        context,
        variant,
        Cast {
            effect: Fixture::SteadyInsertClap,
            ..cast
        },
    )?;
    let (first, last) = changed_by(context, variant, "late-block", &audio, &fault_free)?;
    if last - first >= BLOCK {
        keep_twin(context, variant, "late-block", &fault_free);
        return Err(format!(
            "the late block changed frames {first}..={last}; later blocks must return to \
             normal within one {BLOCK}-frame block"
        )
        .into());
    }
    Ok(Rendered {
        audio: Some(audio),
        state: serde_json::json!({
            "late_block_frames": (first, last),
            "effect_error": late_error,
            "media_status": status(instance, tracks.effect_owner),
            "message": instance.session.view.message,
        }),
    })
}
