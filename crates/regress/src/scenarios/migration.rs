//! M3: legacy projects opened, edited, saved and reopened through the session.
//!
//! Every accepted fixture in `fixtures/t20/legacy/` was written by a historical project writer
//! (or built by hand from a historical schema; see its manifest). Each case opens a byte-for-byte
//! copy and, when the fixture has plugins, a staged copy pointing at the current fixture
//! bundles. It checks the migrated identity (track order and IDs, plugin IDs, opaque state)
//! and the defaults introduced after the fixture's version, makes one content edit, saves to a
//! new package, and reopens that package in a fresh instance. The source bytes must never
//! change. `v2`, `v4` and `v9` render after the edit against a reference, and the reopened
//! package must render identically. `in-place` saves a staged single-file fixture onto its own
//! path, which converts it to a package.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant, expect_same,
    expect_silent_tail,
    steps::{commit_mix, content, play_from_start, save, stop},
};
use crate::{
    instance::Instance,
    legacy::{self, Entry, Manifest},
    wav::{Audio, Result},
};
use clef_model::{
    midi::{Mode, Snap},
    mixer::{Control, Target},
    project::{
        ArrangementView, AudioSettings, BitDepth, ChannelFormat, Monitor, PROJECT_VERSION,
        PianoRollView, Project, ProjectFormat, SecondCounter, TrackKind, TrackMode, is_package,
        next_track_colour,
    },
};
use clef_session::Action;
use std::{collections::BTreeMap, fmt::Debug, path::Path};

pub const SCENARIO: Scenario = Scenario {
    name: "migration",
    summary: "Versioned legacy projects (v1-v9) opened through the session: identity, \
              defaults, edit, save to a new package or in place, reopen and render",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const NAME: &str = "migration";
const RATE: u32 = legacy::MEDIA_RATE;
const BUFFER: u32 = 512;
/// The content ends within the first two quarter notes (44 100 frames) plus the engine and
/// latency lead; the rest is the silent tail. A multiple of the buffer.
const FRAMES: usize = 61_440;
const SILENT_TAIL: usize = 4_096;
const SEED: u64 = 0x7420_0003;
/// The content edit every case makes: a committed Master fader change.
const EDIT: &str = "Fader";
const MASTER_FADER: i16 = -30;
/// Accepted fixtures and whether they render against a reference.
const CASES: [(&str, bool); 12] = [
    ("v1", false),
    ("v1-empty", false),
    ("v2", true),
    ("v2-bus-shaped", false),
    ("v3", false),
    ("v4", true),
    ("v5", false),
    ("v6", false),
    ("v7", false),
    ("v8", false),
    ("v9", true),
    ("in-place", true),
];
/// The single-file fixture the `in-place` case converts.
const IN_PLACE: &str = "v4";

fn variants() -> Vec<Variant> {
    CASES
        .iter()
        .flat_map(|&(case, renders)| {
            let partitions: &[Partition] = if renders {
                &[Partition::Fixed, Partition::Uneven]
            } else {
                &[Partition::Fixed]
            };
            partitions.iter().map(move |&partition| Variant {
                rate: RATE,
                buffer: BUFFER,
                partition,
                case,
                seed: SEED,
                frames: FRAMES,
            })
        })
        .collect()
}

fn renders(case: &str) -> bool {
    CASES.iter().any(|&(name, renders)| name == case && renders)
}

/// Locate, play, render and stop; the render must end silent.
fn render(instance: &mut Instance, variant: &Variant, stage: &str) -> Result<Audio> {
    play_from_start(instance)?;
    let audio = instance.render(&variant.partition.sizes(variant.buffer), variant.frames)?;
    stop(instance)?;
    expect_silent_tail(&audio, SILENT_TAIL, stage)?;
    Ok(audio)
}

/// Collects every mismatch of a stage, so one run reports all of them.
struct Checks {
    stage: String,
    failures: Vec<String>,
}

impl Checks {
    fn new(stage: &str) -> Self {
        Self {
            stage: stage.into(),
            failures: Vec::new(),
        }
    }

    fn eq<T: Debug + PartialEq>(&mut self, what: &str, actual: T, expected: T) {
        if actual != expected {
            self.failures
                .push(format!("{what}: expected {expected:?}, found {actual:?}"));
        }
    }

    fn finish(self) -> Result<()> {
        if self.failures.is_empty() {
            return Ok(());
        }
        Err(format!("{}:\n  {}", self.stage, self.failures.join("\n  ")).into())
    }
}

/// The opened project must carry the manifest identity, the current version and the defaults
/// introduced after the fixture's version, with nothing in its history.
fn expect_opened(instance: &Instance, entry: &Entry, stage: &str) -> Result<()> {
    let view = &instance.session.view;
    let project = &view.project;
    let mut checks = Checks::new(&format!("{} {stage}", entry.name));
    let (tracks, master) = legacy::identity(project)?;
    checks.eq("version", project.version, PROJECT_VERSION);
    checks.eq("tracks", &tracks, &entry.tracks);
    checks.eq("master inserts", &master, &entry.master_inserts);
    checks.eq("next identity", project.next_id, entry.next_id);
    checks.eq("history", view.edit_history.labels.len(), 0);
    expect_defaults(&mut checks, entry, project);
    checks.finish()
}

/// Defaults and migrated values per fixture. The values come from the generator's inputs
/// (`scripts/t20_legacy_fixtures.py`).
fn expect_defaults(checks: &mut Checks, entry: &Entry, project: &Project) {
    let colours: Vec<_> = project.tracks.iter().map(|track| track.colour).collect();
    let in_order: Vec<_> = (0..project.tracks.len())
        .map(|index| Some(next_track_colour(index)))
        .collect();
    let kinds: Vec<_> = project.tracks.iter().map(|track| track.kind).collect();
    let track = |index: usize| &project.tracks[index];
    let older_than = |version: u32| entry.version < version;
    if older_than(5) {
        // Versions 2-4 stored device settings that T39 no longer treats as an override.
        checks.eq("audio override", &project.audio, &None);
    }
    if older_than(6) {
        checks.eq("colours in track order", &colours, &in_order);
        checks.eq(
            "piano-roll view",
            project.piano_roll_view,
            PianoRollView::default(),
        );
    }
    if older_than(7) {
        checks.eq("project format", project.format, ProjectFormat::default());
    }
    if older_than(9) {
        checks.eq(
            "audio parts",
            (
                project.audio_parts.media.len(),
                project.audio_parts.tracks.len(),
            ),
            (0, 0),
        );
    }
    for (index, track) in project.tracks.iter().enumerate() {
        if older_than(3) {
            checks.eq(
                &format!("track {index} record mode"),
                track.record_mode,
                TrackMode::Global,
            );
            checks.eq(
                &format!("track {index} take lanes shown"),
                track.take_lanes.visible,
                false,
            );
            checks.eq(&format!("track {index} inserts"), track.inserts.len(), 0);
        }
        if older_than(4) && entry.name != "v2-bus-shaped" {
            checks.eq(
                &format!("track {index} kind"),
                track.kind,
                TrackKind::Instrument,
            );
            checks.eq(&format!("track {index} output"), track.output, None);
            checks.eq(&format!("track {index} sends"), track.sends.len(), 0);
        }
    }
    match entry.name.as_str() {
        "v1" => {
            checks.eq("global record mode", project.record_mode, Mode::Merge);
            checks.eq("MIDI clips", project.midi.tracks.len(), 0);
            checks.eq("master inserts", project.master_inserts.len(), 0);
        }
        "v1-empty" => checks.eq("tracks", project.tracks.len(), 0),
        "v2" | "v2-bus-shaped" => {
            // Version 2 kept the record mode in the arrangement.
            checks.eq("global record mode", project.record_mode, Mode::Replace);
            checks.eq("arrangement mode", project.midi.mode, Mode::Merge);
            checks.eq("Keys fader", track(0).mix.level.fader, -60);
            checks.eq("Keys pan", track(0).mix.level.pan, 20);
            checks.eq("Master fader", project.master.fader, -20);
            checks.eq("MIDI clips", project.midi.tracks.len(), 2);
            if entry.name == "v2-bus-shaped" {
                // The decoder reads versions 2-8 with the current schema: a later field is
                // accepted when the project validates (T20 M3 schema contract).
                checks.eq(
                    "kinds",
                    &kinds,
                    &vec![TrackKind::Instrument, TrackKind::Instrument, TrackKind::Bus],
                );
                let sends: Vec<_> = track(0)
                    .sends
                    .iter()
                    .map(|send| (send.id, send.target, send.level, send.pre, send.enabled))
                    .collect();
                checks.eq("Keys sends", sends, vec![(4, 3, -60, false, true)]);
            }
        }
        "v3" => {
            checks.eq("global record mode", project.record_mode, Mode::Replace);
            checks.eq("Keys record mode", track(0).record_mode, TrackMode::NewTake);
            checks.eq("Keys take lanes shown", track(0).take_lanes.visible, true);
            checks.eq(
                "Keys lane name",
                track(0).take_lanes.name(0),
                "Lead take".into(),
            );
            checks.eq("Keys insert bypassed", track(0).inserts[0].bypassed, true);
            checks.eq(
                "master insert bypassed",
                project.master_inserts[0].bypassed,
                false,
            );
        }
        "v4" => {
            checks.eq(
                "kinds",
                &kinds,
                &vec![
                    TrackKind::Instrument,
                    TrackKind::Instrument,
                    TrackKind::Bus,
                    TrackKind::Bus,
                ],
            );
            checks.eq("Keys output", track(0).output, Some(3));
            let sends = |index: usize| -> Vec<_> {
                track(index)
                    .sends
                    .iter()
                    .map(|send| (send.id, send.target, send.level, send.pre, send.enabled))
                    .collect()
            };
            checks.eq("Keys sends", sends(0), vec![(8, 4, -120, false, true)]);
            checks.eq("Synth sends", sends(1), vec![(5, 4, -60, true, true)]);
        }
        "v5" | "v6" | "v7" | "v8" => {
            checks.eq(
                "kinds",
                &kinds,
                &vec![TrackKind::Instrument, TrackKind::Bus],
            );
            checks.eq("Group muted", track(1).mix.mute, true);
            if entry.name == "v5" {
                checks.eq(
                    "audio override",
                    &project.audio,
                    &Some(AudioSettings {
                        device: "Studio Interface".into(),
                        pair: [2, 3],
                        midi: vec!["Legacy MIDI".into()],
                        rate: 48_000,
                        buffer: 256,
                        input: String::new(),
                    }),
                );
                checks.eq(
                    "arrangement view",
                    project.arrangement_view,
                    ArrangementView::default(),
                );
            } else {
                // A custom colour stays; a default hue retired by T18 loads as its
                // replacement.
                checks.eq(
                    "colours",
                    &colours,
                    &vec![Some([200, 40, 40]), Some(next_track_colour(0))],
                );
                let view = project.arrangement_view;
                checks.eq(
                    "arrangement view",
                    (view.snap, view.offset, view.zoom_milli, view.track_height),
                    (Snap::Bar, 960, 96_000, 96),
                );
                checks.eq(
                    "piano-roll view",
                    project.piano_roll_view,
                    PianoRollView {
                        zoom_milli: 120_000,
                        row_height: 16,
                    },
                );
            }
            let format = project.format;
            match entry.name.as_str() {
                "v7" | "v8" => {
                    checks.eq(
                        "format",
                        (format.bits, format.counter, format.smpte_fps),
                        (BitDepth::Int16, SecondCounter::Smpte, 24),
                    );
                    let ruler = (entry.name == "v8").then_some(SecondCounter::Samples);
                    checks.eq("second ruler", format.second_ruler, ruler);
                }
                _ => checks.eq("format", format, ProjectFormat::default()),
            }
        }
        "v9" => {
            checks.eq(
                "Media kind",
                track(1)
                    .kind
                    .audio()
                    .map(|audio| (audio.format, audio.monitor)),
                Some((ChannelFormat::Stereo, Monitor::Off)),
            );
            checks.eq("format bits", project.format.bits, BitDepth::Float32);
            let media: Vec<_> = project
                .audio_parts
                .media
                .iter()
                .map(|media| (media.id, media.file.clone(), media.frames))
                .collect();
            checks.eq(
                "media",
                media,
                vec![(4, "Synthetic.wav".into(), legacy::MEDIA_FRAMES as u64)],
            );
            checks.eq("audio parts on Media", project.audio_parts.tracks.len(), 1);
        }
        name => checks.failures.push(format!("no expectations for {name}")),
    }
}

/// Whether any track or insert of the fixture refers to a plugin.
fn has_plugins(entry: &Entry) -> bool {
    !entry.master_inserts.is_empty()
        || entry
            .tracks
            .iter()
            .any(|track| track.plugin.is_some() || !track.inserts.is_empty())
}

fn expect_unchanged(
    what: &str,
    path: &Path,
    before: &BTreeMap<std::path::PathBuf, Vec<u8>>,
) -> Result<()> {
    if &legacy::snapshot(path)? != before {
        return Err(format!("{what} {} changed on disk", path.display()).into());
    }
    Ok(())
}

/// Commit the case's content edit and check it is the single history entry.
fn edit(instance: &mut Instance) -> Result<()> {
    commit_mix(instance, Target::Master, Control::Fader, MASTER_FADER)?;
    let view = &instance.session.view;
    let mut checks = Checks::new("edit");
    checks.eq("history", view.edit_history.labels.clone(), vec![EDIT]);
    checks.eq("cursor", view.edit_history.cursor, 1);
    checks.eq("Master fader", view.project.master.fader, MASTER_FADER);
    checks.eq("dirty", view.dirty, true);
    checks.finish()
}

/// Open `package` in a fresh instance, compare its project with `saved`, and render it when
/// asked. Its trace joins `instance`'s.
fn reopen(
    instance: &mut Instance,
    context: &Context,
    variant: &Variant,
    package: &Path,
    saved: &Project,
    render_it: bool,
) -> Result<Option<Audio>> {
    let mut fresh = Instance::launch(
        &context.scratch,
        context.executable.clone(),
        variant.rate,
        variant.buffer,
    )?;
    let result = (|| {
        fresh.apply("open the saved package", Action::Open(package.to_owned()))?;
        let project = &fresh.session.view.project;
        if project != saved {
            return Err(format!(
                "reopen: the project differs from the saved one\nsaved    {}\nreopened {}\n\
                 identity saved {:?}\nidentity reopened {:?}",
                content(saved),
                content(project),
                legacy::identity(saved)?,
                legacy::identity(project)?
            )
            .into());
        }
        render_it
            .then(|| render(&mut fresh, variant, "reopen"))
            .transpose()
    })();
    instance.trace.extend(fresh.trace.drain(..).map(|mut step| {
        step.label = format!("fresh instance: {}", step.label);
        step
    }));
    result
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    let manifest = Manifest::load(&context.legacy)?;
    if variant.case == "in-place" {
        return in_place(instance, context, variant, &manifest);
    }
    let entry = manifest.entry(variant.case)?;
    entry.verify(&context.legacy)?;
    if !entry.accepted {
        return Err(format!(
            "{} is a rejected fixture (see migration-failures)",
            entry.name
        )
        .into());
    }

    // The checked-in bytes, opened as they are: plugin paths stay placeholders.
    let verbatim = entry.copy(&context.legacy, &instance.path("verbatim"))?;
    let verbatim_bytes = legacy::snapshot(&verbatim)?;
    instance.apply("open the fixture verbatim", Action::Open(verbatim.clone()))?;
    expect_opened(instance, entry, "verbatim open")?;

    let plugins = has_plugins(entry);
    let (source, mapping) = if plugins {
        let (staged, mapping) = entry.stage(
            &context.legacy,
            &instance.path("staged"),
            &manifest.placeholder,
            &context.fixtures,
        )?;
        instance.apply("open the staged copy", Action::Open(staged.clone()))?;
        expect_opened(instance, entry, "staged open")?;
        (staged, mapping)
    } else {
        (verbatim.clone(), BTreeMap::new())
    };
    let source_bytes = legacy::snapshot(&source)?;
    let opened_dirty = instance.session.view.dirty;

    edit(instance)?;
    let renders = renders(variant.case);
    let edited = renders
        .then(|| render(instance, variant, "edited"))
        .transpose()?;

    let package = save(instance, &format!("{} Migrated.clef", entry.name))?;
    if !is_package(&package) {
        return Err("save: the result is not a package".into());
    }
    expect_unchanged("the opened source", &source, &source_bytes)?;
    expect_unchanged("the verbatim copy", &verbatim, &verbatim_bytes)?;
    let saved = instance.session.view.project.clone();
    let reopened = reopen(instance, context, variant, &package, &saved, renders)?;
    if let (Some(edited), Some(reopened)) = (&edited, &reopened) {
        expect_same(context, NAME, variant, "reopen", edited, reopened)?;
    }
    expect_unchanged("the opened source", &source, &source_bytes)?;

    Ok(Rendered {
        audio: edited,
        state: serde_json::json!({
            "fixture": entry.name,
            "version": entry.version,
            "source": entry.source,
            "staged_paths": mapping,
            "dirty_after_open": opened_dirty,
            "identity": legacy::identity(&saved)?,
            "saved": content(&saved),
            "relational": if renders { vec!["reopen == edited"] } else { Vec::new() },
            "unchanged": ["verbatim copy", "opened source"],
        }),
    })
}

/// Save a staged single-file fixture onto its own path: it becomes a package, and reopening
/// it renders as the original did.
fn in_place(
    instance: &mut Instance,
    context: &Context,
    variant: &Variant,
    manifest: &Manifest,
) -> Result<Rendered> {
    let entry = manifest.entry(IN_PLACE)?;
    entry.verify(&context.legacy)?;
    let (staged, mapping) = entry.stage(
        &context.legacy,
        &instance.path("staged"),
        &manifest.placeholder,
        &context.fixtures,
    )?;
    if is_package(&staged) {
        return Err(format!("{IN_PLACE} must be a single-file fixture").into());
    }
    instance.apply("open the staged copy", Action::Open(staged.clone()))?;
    expect_opened(instance, entry, "staged open")?;
    let before = render(instance, variant, "before")?;
    instance.apply(
        "save onto its own path",
        Action::Save {
            path: staged.clone(),
            replace: true,
            track_name: None,
            use_retained: Vec::new(),
        },
    )?;
    if !is_package(&staged) {
        return Err("in-place save: the project is not a package".into());
    }
    let leftovers: Vec<_> = std::fs::read_dir(instance.path("staged"))?
        .map(|entry| entry.map(|entry| entry.file_name()))
        .collect::<std::io::Result<_>>()?;
    if leftovers.len() != 1 {
        return Err(format!("in-place save left {leftovers:?} beside the package").into());
    }
    let saved = instance.session.view.project.clone();
    let reopened = reopen(instance, context, variant, &staged, &saved, true)?
        .ok_or("the reopened package did not render")?;
    expect_same(context, NAME, variant, "reopen", &before, &reopened)?;
    Ok(Rendered {
        // Relational only: the conversion must not change the audio.
        audio: None,
        state: serde_json::json!({
            "fixture": entry.name,
            "staged_paths": mapping,
            "identity": legacy::identity(&saved)?,
            "relational": ["reopen == before the in-place save"],
        }),
    })
}
