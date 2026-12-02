//! T20 M3: legacy fixture writer.
//!
//! `scripts/t20_legacy_fixtures.py` copies this file into a historical revision's model crate
//! as `crates/model/examples/t20_legacy.rs` and runs it there, so the project is validated
//! and written by that revision's own code. The script replaces the `@INSERTS` and `@SAVE`
//! lines to match the revision's API.
//!
//! Arguments: SPEC OUTPUT. SPEC is JSON: `project` is that revision's in-memory `Project`,
//! and `track_states` and `insert_states` map an ID to a file holding its opaque state.
use clef_model::project::Project;
use std::{collections::BTreeMap, path::Path};

type Result<T> = std::result::Result<T, Box<dyn std::error::Error + Send + Sync>>;

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let [spec, output] = args.as_slice() else {
        return Err("usage: t20_legacy SPEC OUTPUT".into());
    };
    let spec: serde_json::Value = serde_json::from_slice(&std::fs::read(spec)?)?;
    let mut project: Project = serde_json::from_value(spec["project"].clone())?;
    let states = |key: &str| -> Result<BTreeMap<u64, Vec<u8>>> {
        let mut map = BTreeMap::new();
        if let Some(object) = spec[key].as_object() {
            for (id, file) in object {
                let file = file.as_str().ok_or("a state path must be a string")?;
                map.insert(id.parse()?, std::fs::read(file)?);
            }
        }
        Ok(map)
    };
    let track_states = states("track_states")?;
    for track in &mut project.tracks {
        if let Some(state) = track_states.get(&track.id) {
            track.state = state.clone().into();
        }
    }
    // @INSERTS
    // @SAVE
    let _ = Path::new(output);
    Ok(())
}
