//! T27: Clef's editing preferences (all projects): D70 anti-click fades.

use clef_model::Result;
use serde::{Deserialize, Serialize};
use std::{io::Read, path::PathBuf};

const VERSION: u32 = 1;
const MAX_FILE: u64 = 16 * 1024;

#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct File {
    version: u32,
    #[serde(default)]
    anti_click: bool,
}

#[derive(Default)]
pub(crate) struct Editing {
    path: Option<PathBuf>,
    pub(crate) anti_click: bool,
}

impl Editing {
    /// Read the preferences at `path`; an unreadable file is reported and treated as absent.
    pub(crate) fn read(path: PathBuf) -> (Self, Option<String>) {
        let parsed = (|| -> Result<Option<File>> {
            let file = match std::fs::File::open(&path) {
                Ok(file) => file,
                Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
                Err(error) => return Err(error.into()),
            };
            let mut bytes = Vec::new();
            file.take(MAX_FILE + 1).read_to_end(&mut bytes)?;
            if bytes.len() as u64 > MAX_FILE {
                return Err("file too large".into());
            }
            let file: File = serde_json::from_slice(&bytes)?;
            if file.version != VERSION {
                return Err("unsupported version".into());
            }
            Ok(Some(file))
        })();
        match parsed {
            Ok(file) => (
                Self {
                    path: Some(path),
                    anti_click: file.is_some_and(|f| f.anti_click),
                },
                None,
            ),
            Err(error) => (
                Self {
                    path: Some(path),
                    anti_click: false,
                },
                Some(format!(
                    "Editing preferences unreadable ({error}); using defaults."
                )),
            ),
        }
    }

    /// Set anti-click fades and save; without a preferences folder it applies for this run.
    pub(crate) fn set_anti_click(&mut self, on: bool) -> Result<()> {
        if let Some(path) = &self.path {
            let bytes = serde_json::to_vec_pretty(&File {
                version: VERSION,
                anti_click: on,
            })?;
            crate::audio::write_atomic(path, &bytes)?;
        }
        self.anti_click = on;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn anti_click_round_trips_and_a_bad_file_is_reported() {
        let directory = clef_model::project::TemporaryDirectory::new("t27-editing").unwrap();
        let path = directory.0.join("editing.json");
        let (mut editing, error) = Editing::read(path.clone());
        assert!(error.is_none() && !editing.anti_click);
        editing.set_anti_click(true).unwrap();
        assert!(Editing::read(path.clone()).0.anti_click);
        std::fs::write(&path, b"{").unwrap();
        let (editing, error) = Editing::read(path);
        assert!(error.is_some() && !editing.anti_click);
    }
}
