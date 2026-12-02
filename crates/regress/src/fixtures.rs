//! Pinned fixture plugins, scanned through Clef's own scanner.
//!
//! Bundles are built from this repository by `scripts/t20_regress.sh` (TestSynth and the
//! T02/T12 latency and insert fixture variants). A missing bundle is an error, never a skip.
use crate::wav::Result;
use clef_model::Plugin;
use clef_plugin_host::catalog::Catalog;
use serde::Serialize;
use std::{
    collections::BTreeMap,
    path::{Path, PathBuf},
    process::Command,
};

/// A fixture the scenarios may load.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Serialize)]
pub enum Fixture {
    /// The vendored VST3 TestSynth (supersaw instrument with a fixed phase scramble).
    TestSynth,
    /// T02 CLAP impulse instrument: a 0.25 × CC11/127 impulse per note-on.
    ImpulseClap,
    /// T12 CLAP stereo effect that halves its input.
    InsertClap,
    /// T12 VST3 stereo effect.
    InsertVst3,
}

impl Fixture {
    pub const ALL: [Self; 4] = [
        Self::TestSynth,
        Self::ImpulseClap,
        Self::InsertClap,
        Self::InsertVst3,
    ];

    fn bundle(self) -> &'static str {
        match self {
            Self::TestSynth => "vendor/rust-vst3-host/test_plugins/TestSynth.vst3",
            Self::ImpulseClap => "validation-output/fixtures/ClefLatencyCLAP.clap",
            Self::InsertClap => "validation-output/fixtures/ClefInsertCLAP.clap",
            Self::InsertVst3 => "validation-output/fixtures/ClefInsertVST3.vst3",
        }
    }

    /// The plugin ID the scanner must report for this fixture.
    fn id(self) -> &'static str {
        match self {
            Self::TestSynth => "5445535453594E5450524F4300000001",
            Self::ImpulseClap => "dev.clef.latency-fixture",
            Self::InsertClap => "dev.clef.insert-fixture",
            Self::InsertVst3 => "434C4546494E53455254465800000001",
        }
    }

    fn effect(self) -> bool {
        matches!(self, Self::InsertClap | Self::InsertVst3)
    }
}

/// The identity of a scanned fixture, recorded in every report.
#[derive(Clone, Debug, Serialize)]
pub struct Identity {
    pub bundle: PathBuf,
    pub id: String,
    pub name: String,
    pub format: String,
    /// SHA-256 of the bundle's executable, so a stale or unrelated build is visible.
    pub sha256: String,
}

pub struct Fixtures {
    plugins: BTreeMap<Fixture, Plugin>,
    pub identities: BTreeMap<Fixture, Identity>,
}

impl Fixtures {
    /// Scan every fixture bundle under `root` with `executable`, writing scanner reports to
    /// `scratch`.
    pub fn scan(root: &Path, executable: &Path, scratch: &Path) -> Result<Self> {
        let mut plugins = BTreeMap::new();
        let mut identities = BTreeMap::new();
        for fixture in Fixture::ALL {
            let bundle = root.join(fixture.bundle());
            if !bundle.is_dir() {
                return Err(format!(
                    "fixture {fixture:?} is missing at {}; run scripts/t20_regress.sh",
                    bundle.display()
                )
                .into());
            }
            let report = scratch.join(format!("{fixture:?}.catalog.json"));
            let status = Command::new(executable)
                .arg("scan-bundle-categorized")
                .arg(&bundle)
                .arg(&report)
                .status()?;
            if !status.success() {
                return Err(format!("scanning {} failed: {status}", bundle.display()).into());
            }
            let catalog: Catalog = serde_json::from_slice(&std::fs::read(&report)?)?;
            let list = if fixture.effect() {
                &catalog.effects
            } else {
                &catalog.plugins
            };
            let plugin = list
                .iter()
                .find(|plugin| plugin.id == fixture.id())
                .cloned()
                .ok_or_else(|| {
                    format!(
                        "{} does not offer {} (found {:?}; failures {:?})",
                        bundle.display(),
                        fixture.id(),
                        list.iter().map(|p| &p.id).collect::<Vec<_>>(),
                        catalog.failures
                    )
                })?;
            identities.insert(
                fixture,
                Identity {
                    bundle: bundle.clone(),
                    id: plugin.id.clone(),
                    name: plugin.name.clone(),
                    format: plugin.format.clone(),
                    sha256: executable_hash(&bundle)?,
                },
            );
            plugins.insert(fixture, plugin);
        }
        Ok(Self {
            plugins,
            identities,
        })
    }

    pub fn plugin(&self, fixture: Fixture) -> Plugin {
        self.plugins[&fixture].clone()
    }
}

/// SHA-256 of the single file in a bundle's `Contents/MacOS`.
fn executable_hash(bundle: &Path) -> Result<String> {
    let folder = bundle.join("Contents/MacOS");
    let mut files: Vec<_> = std::fs::read_dir(&folder)?
        .map(|entry| entry.map(|entry| entry.path()))
        .collect::<std::io::Result<_>>()?;
    files.sort();
    let [file] = files.as_slice() else {
        return Err(format!("{} must hold one executable", folder.display()).into());
    };
    crate::report::sha256(file)
}
