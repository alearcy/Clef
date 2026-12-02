//! M3: versioned legacy project fixtures (`fixtures/t20/legacy/`).
//!
//! The fixtures were written once by the historical project writers (see
//! `scripts/t20_legacy_fixtures.py`) and are checked in with a manifest of their SHA-256
//! hashes and expected identities. Their plugin paths are a fixed placeholder: the harness
//! stages a copy in the instance's private root and rewrites the placeholder to the current
//! fixture bundles, adjusting only the container's metadata length. The checked-in files are
//! never written.
use crate::{fixtures::Fixtures, instance::Instance, report, scenarios::steps, synth, wav};
use clef_model::project::Project;
use serde::{Deserialize, Serialize};
use std::{
    collections::BTreeMap,
    io::Write,
    path::{Path, PathBuf},
    process::{Command, Stdio},
};
use wav::Result;

/// The fixture directory, relative to the repository root.
pub const DIRECTORY: &str = "fixtures/t20/legacy";
/// Rate of the synthetic media in the version 9 package and of the migration renders.
pub const MEDIA_RATE: u32 = 44_100;
/// Seed of the synthetic media in the version 9 package.
pub const MEDIA_SEED: u64 = 0x7420_0003;
/// Frames of the synthetic media in the version 9 package (a quarter second).
pub const MEDIA_FRAMES: usize = MEDIA_RATE as usize / 4;
const HEADER: usize = 16;

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Manifest {
    /// The absolute path prefix every plugin reference in a fixture starts with.
    pub placeholder: String,
    pub fixtures: Vec<Entry>,
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Entry {
    pub name: String,
    /// The project inside the fixture directory: a single file, or a package folder.
    pub path: String,
    /// The format version the file declares.
    pub version: u32,
    /// The revision whose writer produced it, or how it was built by hand.
    pub source: String,
    /// Whether the current decoder must accept it.
    pub accepted: bool,
    /// SHA-256 of every file of the fixture, by path relative to the fixture directory.
    pub files: BTreeMap<String, String>,
    /// Expected identity after opening (empty for a rejected fixture).
    pub tracks: Vec<TrackIdentity>,
    pub master_inserts: Vec<InsertIdentity>,
    pub next_id: u64,
}

#[derive(Clone, Debug, PartialEq, Eq, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct TrackIdentity {
    pub id: u64,
    pub name: String,
    /// The plugin ID, when the track has a plugin.
    pub plugin: Option<String>,
    /// Length and SHA-256 of the opaque plugin state.
    pub state: StateIdentity,
    pub inserts: Vec<InsertIdentity>,
}

#[derive(Clone, Debug, PartialEq, Eq, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct InsertIdentity {
    pub id: u64,
    pub plugin: String,
    pub state: StateIdentity,
}

#[derive(Clone, Debug, PartialEq, Eq, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct StateIdentity {
    pub length: usize,
    pub sha256: String,
}

impl StateIdentity {
    fn of(bytes: &[u8]) -> Result<Self> {
        Ok(Self {
            length: bytes.len(),
            sha256: sha256_bytes(bytes)?,
        })
    }
}

/// Track order, identities, plugin IDs and opaque state of `project`.
pub fn identity(project: &Project) -> Result<(Vec<TrackIdentity>, Vec<InsertIdentity>)> {
    let insert = |insert: &clef_model::project::Insert| -> Result<InsertIdentity> {
        Ok(InsertIdentity {
            id: insert.id,
            plugin: insert.plugin.id.clone(),
            state: StateIdentity::of(&insert.state)?,
        })
    };
    let tracks = project
        .tracks
        .iter()
        .map(|track| {
            Ok(TrackIdentity {
                id: track.id,
                name: track.name.clone(),
                plugin: track.plugin.as_ref().map(|plugin| plugin.id.clone()),
                state: StateIdentity::of(&track.state)?,
                inserts: track.inserts.iter().map(insert).collect::<Result<_>>()?,
            })
        })
        .collect::<Result<_>>()?;
    let master = project
        .master_inserts
        .iter()
        .map(insert)
        .collect::<Result<_>>()?;
    Ok((tracks, master))
}

impl Manifest {
    pub fn load(directory: &Path) -> Result<Self> {
        let path = directory.join("manifest.json");
        let bytes = std::fs::read(&path)
            .map_err(|error| format!("cannot read {}: {error}", path.display()))?;
        Ok(serde_json::from_slice(&bytes)?)
    }

    pub fn entry(&self, name: &str) -> Result<&Entry> {
        self.fixtures
            .iter()
            .find(|entry| entry.name == name)
            .ok_or_else(|| format!("no legacy fixture {name} in the manifest").into())
    }
}

impl Entry {
    /// Fail unless every file of the fixture has its manifest hash and the fixture holds no
    /// other file.
    pub fn verify(&self, directory: &Path) -> Result<()> {
        let mut found = BTreeMap::new();
        for file in files(&directory.join(&self.path))? {
            let relative = file
                .strip_prefix(directory)?
                .to_str()
                .ok_or("non-UTF-8 fixture path")?
                .to_owned();
            found.insert(relative, report::sha256(&file)?);
        }
        if found != self.files {
            return Err(format!(
                "legacy fixture {} does not match its manifest\nexpected {:?}\nfound    {found:?}",
                self.name, self.files
            )
            .into());
        }
        Ok(())
    }

    /// Copy the fixture byte for byte into `into`, returning the copy's project path.
    pub fn copy(&self, directory: &Path, into: &Path) -> Result<PathBuf> {
        std::fs::create_dir_all(into)?;
        let target = into.join(&self.path);
        copy_tree(&directory.join(&self.path), &target)?;
        Ok(target)
    }

    /// Copy the fixture into `into` and point its plugin references at the current fixture
    /// bundles. Returns the staged project path and the rewritten references.
    pub fn stage(
        &self,
        directory: &Path,
        into: &Path,
        placeholder: &str,
        fixtures: &Fixtures,
    ) -> Result<(PathBuf, BTreeMap<String, String>)> {
        let target = self.copy(directory, into)?;
        let state = clef_model::project::state_path(&target);
        let mut mapping = BTreeMap::new();
        let staged = rewrite_paths(&std::fs::read(&state)?, placeholder, |bundle| {
            let path = fixtures
                .path_of_bundle(bundle)
                .ok_or_else(|| format!("no fixture bundle named {bundle}"))?;
            let path = path.to_str().ok_or("non-UTF-8 fixture path")?.to_owned();
            mapping.insert(format!("{placeholder}{bundle}"), path.clone());
            Ok(path)
        })?;
        std::fs::write(&state, staged)?;
        Ok((target, mapping))
    }
}

/// Every regular file under `path` (or `path` itself), sorted.
pub fn files(path: &Path) -> Result<Vec<PathBuf>> {
    let metadata = std::fs::symlink_metadata(path)?;
    if metadata.is_file() {
        return Ok(vec![path.to_owned()]);
    }
    if !metadata.is_dir() {
        return Err(format!("{} is neither a file nor a folder", path.display()).into());
    }
    let mut entries: Vec<_> = std::fs::read_dir(path)?
        .map(|entry| entry.map(|entry| entry.path()))
        .collect::<std::io::Result<_>>()?;
    entries.sort();
    let mut found = Vec::new();
    for entry in entries {
        found.extend(files(&entry)?);
    }
    Ok(found)
}

/// The bytes of every file under `path`, so a later snapshot proves nothing was written,
/// added or removed. A missing path snapshots as empty.
pub fn snapshot(path: &Path) -> Result<BTreeMap<PathBuf, Vec<u8>>> {
    if !path.exists() {
        return Ok(BTreeMap::new());
    }
    let mut entries = BTreeMap::new();
    for file in files(path)? {
        entries.insert(file.clone(), std::fs::read(&file)?);
    }
    // Empty folders count too: a failed save must not leave one behind.
    if path.is_dir() {
        for folder in folders(path)? {
            entries.entry(folder).or_default();
        }
    }
    Ok(entries)
}

fn folders(path: &Path) -> Result<Vec<PathBuf>> {
    let mut found = Vec::new();
    for entry in std::fs::read_dir(path)? {
        let entry = entry?.path();
        if entry.is_dir() && !entry.is_symlink() {
            found.push(entry.join(""));
            found.extend(folders(&entry)?);
        }
    }
    found.sort();
    Ok(found)
}

fn copy_tree(from: &Path, to: &Path) -> Result<()> {
    if from.is_dir() {
        std::fs::create_dir(to)?;
        for entry in std::fs::read_dir(from)? {
            let entry = entry?;
            copy_tree(&entry.path(), &to.join(entry.file_name()))?;
        }
    } else {
        std::fs::copy(from, to)?;
    }
    Ok(())
}

/// A project container: magic, metadata length, state length, metadata, state.
pub struct Container<'a> {
    pub magic: [u8; 8],
    pub metadata: &'a [u8],
    pub state: &'a [u8],
}

impl<'a> Container<'a> {
    pub fn parse(bytes: &'a [u8]) -> Result<Self> {
        let header = bytes
            .get(..HEADER)
            .ok_or("project shorter than its header")?;
        let length = u32::from_le_bytes(header[8..12].try_into()?) as usize;
        let metadata = bytes
            .get(HEADER..HEADER + length)
            .ok_or("project shorter than its metadata")?;
        Ok(Self {
            magic: header[..8].try_into()?,
            metadata,
            state: &bytes[HEADER + length..],
        })
    }

    /// Encode with `metadata`, recomputing both lengths.
    pub fn encode(&self, metadata: &[u8]) -> Vec<u8> {
        let mut bytes = Vec::with_capacity(HEADER + metadata.len() + self.state.len());
        bytes.extend_from_slice(&self.magic);
        bytes.extend_from_slice(&(metadata.len() as u32).to_le_bytes());
        bytes.extend_from_slice(&(self.state.len() as u32).to_le_bytes());
        bytes.extend_from_slice(metadata);
        bytes.extend_from_slice(self.state);
        bytes
    }
}

/// Replace every JSON string `"<placeholder><bundle>"` in the metadata with `"<map(bundle)>"`
/// and fix the metadata length. Nothing else in the file changes.
pub fn rewrite_paths(
    bytes: &[u8],
    placeholder: &str,
    mut map: impl FnMut(&str) -> Result<String>,
) -> Result<Vec<u8>> {
    let container = Container::parse(bytes)?;
    let text = std::str::from_utf8(container.metadata)?;
    let needle = format!("\"{placeholder}");
    let mut output = String::with_capacity(text.len());
    let mut rest = text;
    while let Some(start) = rest.find(&needle) {
        output.push_str(&rest[..start]);
        let after = &rest[start + needle.len()..];
        let end = after.find('"').ok_or("unterminated plugin path")?;
        output.push_str(&serde_json::to_string(&map(&after[..end])?)?);
        rest = &after[end + 1..];
    }
    output.push_str(rest);
    Ok(container.encode(output.as_bytes()))
}

/// SHA-256 of `bytes`, through the system `shasum`.
pub fn sha256_bytes(bytes: &[u8]) -> Result<String> {
    let mut child = Command::new("shasum")
        .args(["-a", "256"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()?;
    child
        .stdin
        .take()
        .ok_or("shasum has no input")?
        .write_all(bytes)?;
    let output = child.wait_with_output()?;
    if !output.status.success() {
        return Err("shasum failed".into());
    }
    String::from_utf8(output.stdout)?
        .split_whitespace()
        .next()
        .map(str::to_owned)
        .ok_or_else(|| "shasum printed nothing".into())
}

/// `clef-regress legacy-inputs DIR`: write the inputs the fixture generator embeds in the
/// historical projects. The opaque plugin states come from the pinned fixture builds, saved
/// through the session (`states/<Fixture>.state`), and the version 9 package's media is the
/// seeded synthetic noise (`Synthetic.wav`). `plugins.json` holds the scanned plugin records
/// by fixture name, with the bundle's file name.
pub fn write_inputs(
    fixtures: Fixtures,
    executable: PathBuf,
    scratch: &Path,
    output: &Path,
) -> Result<()> {
    use crate::fixtures::Fixture;
    use clef_model::mixer::Target;
    let states = output.join("states");
    std::fs::create_dir_all(&states)?;
    let mut instance = Instance::launch(scratch, executable.clone(), MEDIA_RATE, 512)?;
    let context = crate::scenarios::Context {
        fixtures,
        executable,
        scratch: scratch.to_owned(),
        references: PathBuf::new(),
        legacy: PathBuf::new(),
        run_directory: PathBuf::new(),
    };
    steps::new_project(&mut instance)?;
    let used = [
        Fixture::SteadyClap,
        Fixture::TestSynth,
        Fixture::SteadyInsertClap,
        Fixture::FixedLatencyInsertClap,
    ];
    let records: BTreeMap<String, serde_json::Value> = used
        .into_iter()
        .map(|fixture| {
            let plugin = context.fixtures.plugin(fixture);
            let bundle = plugin
                .path
                .file_name()
                .and_then(|name| name.to_str())
                .unwrap_or_default()
                .to_owned();
            (
                format!("{fixture:?}"),
                serde_json::json!({
                    "bundle": bundle,
                    "id": plugin.id,
                    "name": plugin.name,
                    "format": plugin.format,
                }),
            )
        })
        .collect();
    report::write_json(&output.join("plugins.json"), &records)?;
    let mut tracks = Vec::new();
    for fixture in [Fixture::SteadyClap, Fixture::TestSynth] {
        tracks.push((
            fixture,
            steps::add_instrument(&mut instance, &context, fixture, &format!("{fixture:?}"))?,
        ));
    }
    let host = tracks[0].1;
    let inserts = [Fixture::SteadyInsertClap, Fixture::FixedLatencyInsertClap];
    for fixture in inserts {
        steps::add_insert(&mut instance, &context, Target::Track(host), fixture)?;
    }
    let package = steps::save(&mut instance, "States.clef")?;
    let project = Project::read(&package)?;
    for (fixture, id) in tracks {
        let track = steps::track(&project, id)?;
        std::fs::write(states.join(format!("{fixture:?}.state")), &*track.state)?;
    }
    let host = steps::track(&project, host)?;
    for (fixture, insert) in inserts.into_iter().zip(&host.inserts) {
        std::fs::write(states.join(format!("{fixture:?}.state")), &*insert.state)?;
    }
    let media = synth::media(MEDIA_SEED, MEDIA_FRAMES, MEDIA_RATE as usize / 50);
    wav::write_pcm24(&output.join("Synthetic.wav"), MEDIA_RATE, &media)?;
    println!("legacy inputs written to {}", output.display());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn container(metadata: &str, state: &[u8]) -> Vec<u8> {
        Container {
            magic: *b"CLEFPRJ2",
            metadata: &[],
            state,
        }
        .encode(metadata.as_bytes())
    }

    #[test]
    fn rewriting_changes_only_the_placeholder_paths_and_the_length() {
        let original = container(
            r#"{"plugin":{"path":"/clef-t20-fixture/A.clap"},"other":"/clef-t20-fixture"}"#,
            &[1, 2, 3],
        );
        let rewritten = rewrite_paths(&original, "/clef-t20-fixture/", |bundle| {
            Ok(format!("/tmp/x \"{bundle}\""))
        })
        .unwrap();
        let parsed = Container::parse(&rewritten).unwrap();
        assert_eq!(parsed.magic, *b"CLEFPRJ2");
        assert_eq!(
            std::str::from_utf8(parsed.metadata).unwrap(),
            r#"{"plugin":{"path":"/tmp/x \"A.clap\""},"other":"/clef-t20-fixture"}"#
        );
        assert_eq!(parsed.state, [1, 2, 3]);
        assert_eq!(
            u32::from_le_bytes(rewritten[12..16].try_into().unwrap()),
            3,
            "the state length is kept"
        );
    }

    #[test]
    fn a_container_shorter_than_its_header_is_an_error() {
        assert!(Container::parse(b"CLEFPRJ2").is_err());
        let mut short = container("{}", &[]);
        short.truncate(17);
        assert!(Container::parse(&short).is_err());
    }
}
