//! M3: invalid project input and failed saves preserve the open session and the disk.
//!
//! A plugin-free legacy fixture is opened and edited, so the session holds an unsaved change.
//! Opening each invalid input must fail and leave the session exactly as it was (project,
//! history, dirty flag, path) and the input's bytes unchanged. The invalid inputs are the
//! rejected fixture `v1-bus-shaped` and deterministic corruptions of the checked-in fixtures,
//! built in the instance's private root. Each failed save must also keep the session and
//! leave its destination as it was, with no staging or package leftovers.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant,
    steps::{commit_mix, content},
};
use crate::{
    instance::Instance,
    legacy::{self, Container, Manifest},
    wav::Result,
};
use clef_model::mixer::{Control, Target};
use clef_session::Action;
use std::{
    os::unix::fs::PermissionsExt,
    path::{Path, PathBuf},
};

pub const SCENARIO: Scenario = Scenario {
    name: "migration-failures",
    summary: "Invalid, future and bus-shaped v1 input and failed saves leave the open \
              session and the disk unchanged",
    classification: Classification::Deterministic,
    variants,
    run,
};

/// The plugin-free fixture the session holds while the failures are tried.
const BASE: &str = "v6";

fn variants() -> Vec<Variant> {
    vec![Variant {
        rate: legacy::MEDIA_RATE,
        buffer: 512,
        partition: Partition::Fixed,
        case: "",
        seed: 0,
        frames: 0,
    }]
}

/// Everything a failed open or save must leave as it was.
#[derive(Debug, PartialEq)]
struct SessionState {
    project: clef_model::project::Project,
    history: Vec<&'static str>,
    cursor: usize,
    dirty: bool,
    path: Option<PathBuf>,
}

impl SessionState {
    fn of(instance: &Instance) -> Self {
        let view = &instance.session.view;
        Self {
            project: view.project.clone(),
            history: view.edit_history.labels.clone(),
            cursor: view.edit_history.cursor,
            dirty: view.dirty,
            path: view.path.clone(),
        }
    }
}

fn expect_session(instance: &Instance, before: &SessionState, stage: &str) -> Result<()> {
    let after = SessionState::of(instance);
    if &after != before {
        return Err(format!(
            "{stage}: the session changed\nbefore history {:?} cursor {} dirty {} path {:?}\n\
             after  history {:?} cursor {} dirty {} path {:?}\nbefore {}\nafter  {}",
            before.history,
            before.cursor,
            before.dirty,
            before.path,
            after.history,
            after.cursor,
            after.dirty,
            after.path,
            content(&before.project),
            content(&after.project)
        )
        .into());
    }
    Ok(())
}

/// Replace the metadata of `bytes` with `edit(metadata)`, keeping magic and state.
fn with_metadata(bytes: &[u8], edit: impl FnOnce(&mut serde_json::Value)) -> Result<Vec<u8>> {
    let container = Container::parse(bytes)?;
    let mut metadata: serde_json::Value = serde_json::from_slice(container.metadata)?;
    edit(&mut metadata);
    Ok(container.encode(&serde_json::to_vec(&metadata)?))
}

/// The invalid inputs, by name. Every one must be refused by Open.
fn invalid_inputs(context: &Context, manifest: &Manifest) -> Result<Vec<(String, Vec<u8>)>> {
    let read = |name: &str| -> Result<Vec<u8>> {
        let entry = manifest.entry(name)?;
        entry.verify(&context.legacy)?;
        Ok(std::fs::read(clef_model::project::state_path(
            &context.legacy.join(&entry.path),
        ))?)
    };
    let (v1, v2, v8) = (read("v1")?, read("v2")?, read("v8")?);
    let mut inputs = vec![("v1-bus-shaped".to_owned(), read("v1-bus-shaped")?)];
    let mut wrong_magic = v8.clone();
    wrong_magic[..8].copy_from_slice(b"CLEFPRJ9");
    inputs.push(("wrong-magic".into(), wrong_magic));
    inputs.push((
        "future-version".into(),
        // One past the current format (T53 made version 10 current).
        with_metadata(&v8, |metadata| {
            metadata["version"] = (clef_model::project::PROJECT_VERSION + 1).into()
        })?,
    ));
    inputs.push((
        "v1-other-version".into(),
        with_metadata(&v1, |metadata| metadata["version"] = 2.into())?,
    ));
    // The metadata's closing brace becomes a comma.
    let mut malformed = v8.clone();
    let last = 16 + Container::parse(&v8)?.metadata.len() - 1;
    malformed[last] = b',';
    inputs.push(("malformed-metadata".into(), malformed));
    let mut truncated = v2.clone();
    truncated.pop();
    inputs.push(("truncated-state".into(), truncated));
    let mut trailing = v8.clone();
    trailing.push(0);
    inputs.push(("trailing-data".into(), trailing));
    inputs.push((
        "orphan-plugin-state".into(),
        with_metadata(&v2, |metadata| {
            metadata["tracks"][1]["plugin"] = serde_json::Value::Null;
        })?,
    ));
    let mut oversized = v8;
    oversized[8..12].copy_from_slice(&u32::MAX.to_le_bytes());
    inputs.push(("oversized-header".into(), oversized));
    Ok(inputs)
}

fn save_action(path: PathBuf, replace: bool) -> Action {
    Action::Save {
        path,
        replace,
        track_name: None,
        use_retained: Vec::new(),
    }
}

/// Try a save that must fail, then check the session and `watched` on disk.
fn expect_failed_save(
    instance: &mut Instance,
    before: &SessionState,
    label: &str,
    path: PathBuf,
    replace: bool,
    watched: &Path,
) -> Result<String> {
    let disk = legacy::snapshot(watched)?;
    let error = match instance.apply(label, save_action(path, replace)) {
        Ok(()) => return Err(format!("{label}: the save succeeded").into()),
        Err(error) => error.to_string(),
    };
    expect_session(instance, before, label)?;
    if legacy::snapshot(watched)? != disk {
        return Err(format!("{label}: {} changed on disk", watched.display()).into());
    }
    Ok(error)
}

fn run(instance: &mut Instance, context: &Context, _variant: &Variant) -> Result<Rendered> {
    let manifest = Manifest::load(&context.legacy)?;
    let entry = manifest.entry(BASE)?;
    entry.verify(&context.legacy)?;
    let base = entry.copy(&context.legacy, &instance.path("base"))?;
    instance.apply("open the base fixture", Action::Open(base.clone()))?;
    commit_mix(instance, Target::Master, Control::Fader, -30)?;
    let before = SessionState::of(instance);
    if !before.dirty || before.history.len() != 1 {
        return Err("the base project must hold one unsaved edit".into());
    }
    let base_bytes = legacy::snapshot(&base)?;

    let invalid = instance.path("invalid");
    std::fs::create_dir(&invalid)?;
    let mut opens = serde_json::Map::new();
    for (name, bytes) in invalid_inputs(context, &manifest)? {
        let path = invalid.join(format!("{name}.clef"));
        std::fs::write(&path, &bytes)?;
        let label = format!("open invalid input {name}");
        let error = match instance.apply(&label, Action::Open(path.clone())) {
            Ok(()) => return Err(format!("{label}: the project opened").into()),
            Err(error) => error.to_string(),
        };
        expect_session(instance, &before, &label)?;
        if std::fs::read(&path)? != bytes {
            return Err(format!("{label}: the input changed on disk").into());
        }
        opens.insert(name, error.into());
    }

    let mut saves = serde_json::Map::new();
    // A read-only destination folder.
    let read_only = instance.path("read-only");
    std::fs::create_dir(&read_only)?;
    std::fs::set_permissions(&read_only, std::fs::Permissions::from_mode(0o500))?;
    let result = expect_failed_save(
        instance,
        &before,
        "save into a read-only folder",
        read_only.join("Saved.clef"),
        false,
        &read_only,
    );
    std::fs::set_permissions(&read_only, std::fs::Permissions::from_mode(0o700))?;
    saves.insert("read-only-folder".into(), result?.into());
    // An existing destination without replace.
    let existing = instance.path("existing");
    std::fs::create_dir(&existing)?;
    let target = manifest.entry("v8")?.copy(&context.legacy, &existing)?;
    saves.insert(
        "existing-without-replace".into(),
        expect_failed_save(
            instance,
            &before,
            "save over an existing project without replace",
            target,
            false,
            &existing,
        )?
        .into(),
    );
    // A missing parent folder.
    let missing = instance.path("missing");
    saves.insert(
        "missing-parent".into(),
        expect_failed_save(
            instance,
            &before,
            "save into a missing folder",
            missing.join("Nested").join("Saved.clef"),
            false,
            &missing,
        )?
        .into(),
    );
    if missing.exists() {
        return Err("save into a missing folder created it".into());
    }
    if legacy::snapshot(&base)? != base_bytes {
        return Err("the open base project changed on disk".into());
    }

    Ok(Rendered {
        audio: None,
        state: serde_json::json!({
            "base": BASE,
            "history": before.history,
            "dirty": before.dirty,
            "refused_opens": opens,
            "failed_saves": saves,
        }),
    })
}
