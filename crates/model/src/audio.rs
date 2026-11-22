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

/// T14 R26a: converts between ticks and the frames of the device rate the parts play at.
pub trait Grid {
    /// The song frame where `tick` starts.
    fn frame(&self, tick: u64) -> u64;
    /// The first tick that starts at or after song frame `frame`.
    fn tick(&self, frame: u64) -> u64;
}

/// T14 R26a: an edit of audio parts. None of them touches a media file.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum PartEdit {
    /// Move parts by `ticks` (later is positive), onto `track` when given.
    Move {
        parts: Vec<u64>,
        ticks: i64,
        track: Option<u64>,
    },
    /// Move one edge of a part to `tick`; the file under it does not move.
    Trim {
        part: u64,
        left: bool,
        tick: u64,
    },
    /// Split every listed part that spans `tick` into two.
    Split {
        parts: Vec<u64>,
        tick: u64,
    },
    /// Copy parts to right after their own end.
    Duplicate {
        parts: Vec<u64>,
    },
    /// Add copies of `parts` (positions relative to the first) on `track` from `tick`.
    Paste {
        parts: Vec<AudioPart>,
        track: u64,
        tick: u64,
    },
    Delete {
        parts: Vec<u64>,
    },
    /// Mute the parts, or unmute them when all are muted (Mute Part, D106).
    Mute {
        parts: Vec<u64>,
    },
    Rename {
        part: u64,
        name: String,
    },
}

impl PartEdit {
    pub fn label(&self) -> &'static str {
        match self {
            Self::Move { .. } => "Move Audio Parts",
            Self::Trim { .. } => "Trim Audio Part",
            Self::Split { .. } => "Split Audio Parts",
            Self::Duplicate { .. } => "Duplicate Audio Parts",
            Self::Paste { .. } => "Paste Audio Parts",
            Self::Delete { .. } => "Delete Audio Parts",
            Self::Mute { .. } => "Mute Part",
            Self::Rename { .. } => "Rename Audio Part",
        }
    }
}

impl AudioParts {
    fn find(&self, id: u64) -> Option<(u64, usize)> {
        self.tracks.iter().find_map(|(track, parts)| {
            parts
                .iter()
                .position(|part| part.id == id)
                .map(|index| (*track, index))
        })
    }

    /// Apply `edit`; new parts take identities from `next_id`. Parts that move or appear go on
    /// top of their track. Returns an error, leaving `self` unchanged, when nothing applies.
    pub fn apply(
        &mut self,
        edit: &PartEdit,
        grid: &impl Grid,
        audio_tracks: &HashSet<u64>,
        next_id: &mut u64,
    ) -> Result<()> {
        let before = self.clone();
        let result = self.apply_inner(edit, grid, audio_tracks, next_id);
        if result.is_err() {
            *self = before;
        }
        self.tracks.retain(|_, parts| !parts.is_empty());
        result
    }

    fn take(&mut self, id: u64) -> Option<(u64, AudioPart)> {
        let (track, index) = self.find(id)?;
        let part = self.tracks.get_mut(&track)?.remove(index);
        Some((track, part))
    }

    fn end_frame(&self, part: &AudioPart, grid: &impl Grid) -> u64 {
        grid.frame(part.start) + part.frames
    }

    fn apply_inner(
        &mut self,
        edit: &PartEdit,
        grid: &impl Grid,
        audio_tracks: &HashSet<u64>,
        next_id: &mut u64,
    ) -> Result<()> {
        let mut fresh = || {
            let id = *next_id;
            *next_id += 1;
            id
        };
        match edit {
            PartEdit::Move {
                parts,
                ticks,
                track,
            } => {
                if let Some(track) = track
                    && !audio_tracks.contains(track)
                {
                    return Err("Audio parts move onto audio tracks only.".into());
                }
                for id in parts {
                    let (from, mut part) = self.take(*id).ok_or("Audio part is unavailable.")?;
                    part.start = part
                        .start
                        .checked_add_signed(*ticks)
                        .ok_or("Audio parts cannot move before the start.")?;
                    self.tracks
                        .entry(track.unwrap_or(from))
                        .or_default()
                        .push(part);
                }
            }
            PartEdit::Trim { part, left, tick } => {
                let (track, index) = self.find(*part).ok_or("Audio part is unavailable.")?;
                let current = self.tracks[&track][index].clone();
                let media = self.media(current.media).ok_or("audio part has no media")?;
                let start = grid.frame(current.start);
                let end = start + current.frames;
                let frame = grid.frame(*tick);
                let mut next = current.clone();
                if *left {
                    // Neither edge passes the file's start or end (D05).
                    let earliest = start - current.offset.min(start);
                    if frame < earliest || frame >= end {
                        return Err("A trim cannot pass the file's start or the part's end.".into());
                    }
                    next.start = *tick;
                    // `frame >= earliest` keeps `offset + frame >= start`.
                    next.offset = current.offset + frame - start;
                    next.frames = end - frame;
                } else {
                    let latest = start + (media.frames - current.offset);
                    if frame <= start || frame > latest {
                        return Err("A trim cannot pass the file's end or the part's start.".into());
                    }
                    next.frames = frame - start;
                }
                self.tracks.get_mut(&track).expect("found above")[index] = next;
            }
            PartEdit::Split { parts, tick } => {
                let frame = grid.frame(*tick);
                let mut split = false;
                for id in parts {
                    let Some((track, index)) = self.find(*id) else {
                        continue;
                    };
                    let part = self.tracks[&track][index].clone();
                    let start = grid.frame(part.start);
                    if frame <= start || frame >= start + part.frames {
                        continue;
                    }
                    let head = frame - start;
                    let list = self.tracks.get_mut(&track).expect("found above");
                    list[index].frames = head;
                    list.insert(
                        index + 1,
                        AudioPart {
                            id: fresh(),
                            start: *tick,
                            offset: part.offset + head,
                            frames: part.frames - head,
                            ..part
                        },
                    );
                    split = true;
                }
                if !split {
                    return Err("No selected audio part crosses the split point.".into());
                }
            }
            PartEdit::Duplicate { parts } => {
                for id in parts {
                    let (track, index) = self.find(*id).ok_or("Audio part is unavailable.")?;
                    let part = self.tracks[&track][index].clone();
                    let end = self.end_frame(&part, grid);
                    let start = grid.tick(end);
                    let skip = grid.frame(start) - end;
                    if skip >= part.frames {
                        return Err("The duplicate does not fit after the part.".into());
                    }
                    self.tracks
                        .get_mut(&track)
                        .expect("found above")
                        .push(AudioPart {
                            id: fresh(),
                            start,
                            ..part
                        });
                }
            }
            PartEdit::Paste { parts, track, tick } => {
                if !audio_tracks.contains(track) {
                    return Err("Audio parts paste onto audio tracks only.".into());
                }
                let first = parts.iter().map(|part| part.start).min().unwrap_or(0);
                for part in parts {
                    if self.media(part.media).is_none() {
                        return Err("The copied audio's file is no longer in the project.".into());
                    }
                    self.tracks.entry(*track).or_default().push(AudioPart {
                        id: fresh(),
                        start: tick + (part.start - first),
                        ..part.clone()
                    });
                }
            }
            PartEdit::Delete { parts } => {
                for id in parts {
                    self.take(*id).ok_or("Audio part is unavailable.")?;
                }
            }
            PartEdit::Mute { parts } => {
                let all = parts.iter().all(|id| {
                    self.find(*id)
                        .is_some_and(|(track, index)| self.tracks[&track][index].muted)
                });
                for id in parts {
                    let (track, index) = self.find(*id).ok_or("Audio part is unavailable.")?;
                    let list = self.tracks.get_mut(&track).expect("found above");
                    list[index].muted = !all;
                }
                // Muted parts sit under the others (D106).
                for list in self.tracks.values_mut() {
                    list.sort_by_key(|part| !part.muted);
                }
            }
            PartEdit::Rename { part, name } => {
                let (track, index) = self.find(*part).ok_or("Audio part is unavailable.")?;
                if name.len() > 4096 || name.contains('\0') {
                    return Err("Invalid part name.".into());
                }
                self.tracks.get_mut(&track).expect("found above")[index].name = name.trim().into();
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

    /// One tick is 25 frames (120 BPM, 48 kHz).
    struct Ticks;
    impl Grid for Ticks {
        fn frame(&self, tick: u64) -> u64 {
            tick * 25
        }
        fn tick(&self, frame: u64) -> u64 {
            frame.div_ceil(25)
        }
    }

    fn edit(parts: &mut AudioParts, edit: PartEdit) -> Result<()> {
        let mut next = 100;
        parts.apply(&edit, &Ticks, &HashSet::from([2, 4]), &mut next)
    }

    #[test]
    fn trims_keep_the_file_in_place_and_refuse_to_pass_its_ends() {
        let mut parts = parts(); // part 6 at tick 960, offset 48 000, 48 000 frames of 96 000
        edit(
            &mut parts,
            PartEdit::Trim {
                part: 6,
                left: true,
                tick: 1000,
            },
        )
        .unwrap();
        let part = &parts.tracks[&2][0];
        assert_eq!(
            (part.start, part.offset, part.frames),
            (1000, 49_000, 47_000)
        );
        edit(
            &mut parts,
            PartEdit::Trim {
                part: 6,
                left: true,
                tick: 0,
            },
        )
        .unwrap();
        let part = &parts.tracks[&2][0];
        assert_eq!((part.start, part.offset, part.frames), (0, 24_000, 72_000));
        assert!(
            edit(
                &mut parts,
                PartEdit::Trim {
                    part: 6,
                    left: false,
                    tick: 4000
                }
            )
            .is_err()
        );
        edit(
            &mut parts,
            PartEdit::Trim {
                part: 6,
                left: false,
                tick: 2000,
            },
        )
        .unwrap();
        assert_eq!(parts.tracks[&2][0].frames, 50_000);
    }

    #[test]
    fn split_duplicate_move_mute_and_delete() {
        let mut parts = parts();
        edit(
            &mut parts,
            PartEdit::Split {
                parts: vec![6],
                tick: 1440,
            },
        )
        .unwrap();
        let shape: Vec<_> = parts.tracks[&2]
            .iter()
            .map(|p| (p.id, p.start, p.offset, p.frames))
            .collect();
        assert_eq!(
            shape,
            [(6, 960, 48_000, 12_000), (100, 1440, 60_000, 36_000)]
        );
        edit(&mut parts, PartEdit::Duplicate { parts: vec![100] }).unwrap();
        assert_eq!(parts.tracks[&2][2].start, 1440 + 36_000 / 25);
        edit(
            &mut parts,
            PartEdit::Move {
                parts: vec![6],
                ticks: -960,
                track: Some(4),
            },
        )
        .unwrap();
        assert_eq!(parts.tracks[&4][0].start, 0);
        assert!(
            edit(
                &mut parts,
                PartEdit::Move {
                    parts: vec![6],
                    ticks: 0,
                    track: Some(1)
                }
            )
            .is_err()
        );
        edit(&mut parts, PartEdit::Mute { parts: vec![100] }).unwrap();
        assert!(parts.tracks[&2][0].muted, "muted parts sit first");
        edit(&mut parts, PartEdit::Delete { parts: vec![6] }).unwrap();
        assert!(
            !parts.tracks.contains_key(&4),
            "an empty track list is dropped"
        );
        assert!(edit(&mut parts, PartEdit::Delete { parts: vec![6] }).is_err());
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
