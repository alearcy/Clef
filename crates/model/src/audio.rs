//! T14: audio media and audio parts.
//!
//! A project references each media file by a stable ID and its file name inside the package's
//! `Audio/` folder (R7). Files are immutable once committed; parts are windows into them, placed
//! on the musical timeline by their start tick and sized in sample frames, so trimming or
//! splitting never touches the media (R26a).

use crate::{Result, timeline::MAX_TICK};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::path::Path;

pub const MAX_MEDIA: usize = 4096;
pub const MAX_AUDIO_PARTS: usize = 16_384;
const MAX_FILE_NAME: usize = 255;

/// One media file of the package (R7).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Media {
    pub id: u64,
    /// File name inside the package's `Audio/` folder.
    pub file: String,
    pub channels: u8,
    pub rate: u32,
    pub frames: u64,
}

/// A window into a media file on an audio track. Later parts in a track's list sit on top.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AudioPart {
    pub id: u64,
    pub media: u64,
    /// Musical position of the first frame, in ticks.
    pub start: u64,
    /// First frame of the media the part plays.
    #[serde(default)]
    pub offset: u64,
    /// Number of frames the part plays.
    pub frames: u64,
    /// Muted parts (D106) play nothing and sit under the parts that cover them.
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub muted: bool,
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub name: String,
}

/// The project's media table and the audio parts of each audio track.
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AudioParts {
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub media: Vec<Media>,
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub tracks: BTreeMap<u64, Vec<AudioPart>>,
}

impl AudioParts {
    pub(crate) fn is_default(&self) -> bool {
        self.media.is_empty() && self.tracks.is_empty()
    }

    pub fn media(&self, id: u64) -> Option<&Media> {
        self.media.iter().find(|media| media.id == id)
    }

    pub fn parts(&self, track: u64) -> &[AudioPart] {
        self.tracks.get(&track).map_or(&[], Vec::as_slice)
    }

    /// Media whose file is not in the package's `Audio/` folder (R31).
    pub fn missing(&self, package: &Path) -> BTreeSet<u64> {
        let folder = package.join(crate::project::PACKAGE_AUDIO);
        self.media
            .iter()
            .filter(|media| !folder.join(&media.file).is_file())
            .map(|media| media.id)
            .collect()
    }

    /// Check identities and bounds. `audio_tracks` are the audio track IDs; `ids` collects the
    /// project identities already used, and every media and part ID must be new and below
    /// `next_id`.
    pub(crate) fn validate(
        &self,
        audio_tracks: &HashSet<u64>,
        ids: &mut HashSet<u64>,
        next_id: u64,
    ) -> Result<()> {
        if self.media.len() > MAX_MEDIA {
            return Err("project media limit exceeded".into());
        }
        let mut files = HashSet::new();
        for media in &self.media {
            if media.id == 0 || media.id >= next_id || !ids.insert(media.id) {
                return Err("invalid media identity".into());
            }
            if !valid_file_name(&media.file) || !files.insert(media.file.to_lowercase()) {
                return Err("invalid or duplicate media file name".into());
            }
            if !(1..=2).contains(&media.channels)
                || !(8_000..=384_000).contains(&media.rate)
                || media.frames == 0
            {
                return Err("invalid media format".into());
            }
        }
        let mut count = 0usize;
        for (track, parts) in &self.tracks {
            if !audio_tracks.contains(track) || parts.is_empty() {
                return Err("invalid audio track identity".into());
            }
            count += parts.len();
            if count > MAX_AUDIO_PARTS {
                return Err("project audio part limit exceeded".into());
            }
            for part in parts {
                if part.id == 0 || part.id >= next_id || !ids.insert(part.id) {
                    return Err("invalid audio part identity".into());
                }
                let media = self.media(part.media).ok_or("audio part has no media")?;
                if part.frames == 0
                    || part.start > MAX_TICK
                    || part
                        .offset
                        .checked_add(part.frames)
                        .is_none_or(|end| end > media.frames)
                    || part.name.len() > 4096
                    || part.name.contains('\0')
                {
                    return Err("invalid audio part".into());
                }
            }
        }
        Ok(())
    }
}

/// A plain file name inside `Audio/`: no folders, no hidden or temporary names.
fn valid_file_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= MAX_FILE_NAME
        && !name.starts_with('.')
        && !name.contains(['/', '\\', '\0', ':'])
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parts() -> AudioParts {
        AudioParts {
            media: vec![Media {
                id: 5,
                file: "Vocal 01.wav".into(),
                channels: 1,
                rate: 48_000,
                frames: 96_000,
            }],
            tracks: BTreeMap::from([(
                2,
                vec![AudioPart {
                    id: 6,
                    media: 5,
                    start: 960,
                    offset: 48_000,
                    frames: 48_000,
                    muted: false,
                    name: String::new(),
                }],
            )]),
        }
    }

    fn check(parts: &AudioParts) -> Result<()> {
        parts.validate(&HashSet::from([2]), &mut HashSet::from([1, 2]), 7)
    }

    #[test]
    fn valid_parts_pass_and_identities_are_claimed() {
        let mut ids = HashSet::from([1, 2]);
        parts().validate(&HashSet::from([2]), &mut ids, 7).unwrap();
        assert!(ids.contains(&5) && ids.contains(&6));
    }

    #[test]
    fn invalid_media_and_parts_are_refused() {
        let mut bad = parts();
        bad.media[0].file = "../escape.wav".into();
        assert!(check(&bad).is_err());
        let mut bad = parts();
        bad.media[0].file = ".recording.wav".into();
        assert!(check(&bad).is_err());
        let mut bad = parts();
        bad.media[0].channels = 3;
        assert!(check(&bad).is_err());
        let mut bad = parts();
        bad.tracks.get_mut(&2).unwrap()[0].frames = 48_001;
        assert!(check(&bad).is_err(), "a part cannot run past its file");
        let mut bad = parts();
        bad.tracks.get_mut(&2).unwrap()[0].media = 9;
        assert!(check(&bad).is_err());
        let mut bad = parts();
        let part = bad.tracks.remove(&2).unwrap();
        bad.tracks.insert(1, part);
        assert!(check(&bad).is_err(), "parts live on audio tracks only");
        let mut bad = parts();
        bad.tracks.get_mut(&2).unwrap()[0].id = 5;
        assert!(check(&bad).is_err(), "identities are unique project-wide");
    }

    #[test]
    fn missing_lists_media_absent_from_the_package() {
        let directory = crate::project::TemporaryDirectory::new("t14-missing").unwrap();
        let mut parts = parts();
        parts.media.push(Media {
            id: 7,
            file: "Guitar 01.wav".into(),
            ..parts.media[0].clone()
        });
        let audio = directory.0.join(crate::project::PACKAGE_AUDIO);
        std::fs::create_dir(&audio).unwrap();
        std::fs::write(audio.join("Vocal 01.wav"), b"RIFF").unwrap();
        assert_eq!(parts.missing(&directory.0), BTreeSet::from([7]));
    }
}
