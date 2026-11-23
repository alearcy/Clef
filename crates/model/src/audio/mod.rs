//! T14: audio media and audio parts; T27: fades, crossfades, takes and comp.
//!
//! A project references each media file by a stable ID and its file name inside the package's
//! `Audio/` folder (R7). Files are immutable once committed; parts are windows into them, placed
//! on the musical timeline by their start tick and sized in sample frames, so trimming or
//! splitting never touches the media (R26a).

use crate::{Result, timeline::MAX_TICK};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::path::Path;

mod edits;
pub mod fade;
pub mod play;
pub mod takes;
#[cfg(test)]
mod tests_t27;

pub use fade::{Curve, Fade, Joint, XShape};
pub use takes::{Region, Takes};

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
///
/// A part with `takes` plays its comp instead; its `offset` is then the content frame its window
/// starts at, and `media` names the first take's first file.
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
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
    /// T27: frames after the start tick where the part really starts (below one tick), so a
    /// flattened comp keeps its sample positions.
    #[serde(default, skip_serializing_if = "is_zero32")]
    pub nudge: u32,
    /// T27: gain in tenths of a dB (a flattened take's gain); no control edits it yet.
    #[serde(default, skip_serializing_if = "is_zero16")]
    pub gain: i16,
    #[serde(default, skip_serializing_if = "Fade::is_none")]
    pub fade_in: Fade,
    #[serde(default, skip_serializing_if = "Fade::is_none")]
    pub fade_out: Fade,
    /// T27 (D70): the crossfade at this part's start, over the part below it.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub joint_in: Option<Joint>,
    /// T27 (D70): the crossfade at this part's end, over the part below it.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub joint_out: Option<Joint>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub takes: Option<Box<Takes>>,
}

fn is_zero32(value: &u32) -> bool {
    *value == 0
}

fn is_zero16(value: &i16) -> bool {
    *value == 0
}

fn is_comp_default(value: &u16) -> bool {
    *value == fade::COMP_CROSSFADE_DEFAULT_MS
}

fn comp_default() -> u16 {
    fade::COMP_CROSSFADE_DEFAULT_MS
}

impl AudioPart {
    /// The song frame the part starts at.
    pub fn start_frame(&self, grid: &impl Grid) -> u64 {
        grid.frame(self.start) + u64::from(self.nudge)
    }

    pub fn end_frame(&self, grid: &impl Grid) -> u64 {
        self.start_frame(grid) + self.frames
    }

    /// The song frame of content frame 0 (a part with takes); may lie before the song.
    pub fn content_base(&self, grid: &impl Grid) -> i128 {
        i128::from(self.start_frame(grid)) - i128::from(self.offset)
    }

    pub fn take_count(&self) -> usize {
        self.takes.as_ref().map_or(0, |takes| takes.takes.len())
    }

    pub fn group(&self) -> Option<u64> {
        self.takes.as_ref().and_then(|takes| takes.group)
    }

    /// Shorten the fades that no longer fit the part.
    fn fit_fades(&mut self) {
        self.fade_in.frames = self.fade_in.frames.min(self.frames);
        self.fade_out.frames = self.fade_out.frames.min(self.frames - self.fade_in.frames);
    }

    /// Every media file the part plays from.
    pub fn media_ids(&self) -> Vec<u64> {
        match &self.takes {
            None => vec![self.media],
            Some(takes) => {
                let mut ids: Vec<u64> = takes
                    .takes
                    .iter()
                    .flat_map(|take| take.regions.iter().map(|region| region.media))
                    .collect();
                ids.push(self.media);
                ids.sort_unstable();
                ids.dedup();
                ids
            }
        }
    }
}

/// The tick and sub-tick nudge that start a part exactly at song frame `frame`.
pub fn exact(grid: &impl Grid, frame: u64) -> (u64, u32) {
    let mut tick = grid.tick(frame);
    while tick > 0 && grid.frame(tick) > frame {
        tick -= 1;
    }
    let nudge = frame.saturating_sub(grid.frame(tick));
    (tick, u32::try_from(nudge).unwrap_or(u32::MAX))
}

/// The project's media table and the audio parts of each audio track.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AudioParts {
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub media: Vec<Media>,
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub tracks: BTreeMap<u64, Vec<AudioPart>>,
    /// T27: each audio track's take gains by take index, in tenths of a dB.
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub take_gains: BTreeMap<u64, Vec<i16>>,
    /// T27: the project's Comp crossfade, in milliseconds.
    #[serde(default = "comp_default", skip_serializing_if = "is_comp_default")]
    pub comp_crossfade: u16,
}

impl Default for AudioParts {
    fn default() -> Self {
        Self {
            media: Vec::new(),
            tracks: BTreeMap::new(),
            take_gains: BTreeMap::new(),
            comp_crossfade: fade::COMP_CROSSFADE_DEFAULT_MS,
        }
    }
}

impl AudioParts {
    pub(crate) fn is_default(&self) -> bool {
        *self == Self::default()
    }

    /// The track's take gain at `take`, in tenths of a dB.
    pub fn take_gain(&self, track: u64, take: usize) -> i16 {
        self.take_gains
            .get(&track)
            .and_then(|gains| gains.get(take))
            .copied()
            .unwrap_or(0)
    }

    /// The most takes any part of the track has.
    pub fn take_count(&self, track: u64) -> usize {
        self.parts(track)
            .iter()
            .map(AudioPart::take_count)
            .max()
            .unwrap_or(0)
    }

    /// The audio tracks whose parts share a take group with `track`'s parts, `track` included.
    pub fn group_tracks(&self, track: u64) -> BTreeSet<u64> {
        let groups: HashSet<u64> = self
            .parts(track)
            .iter()
            .filter_map(AudioPart::group)
            .collect();
        let mut tracks: BTreeSet<u64> = self
            .tracks
            .iter()
            .filter(|(_, parts)| {
                parts
                    .iter()
                    .any(|part| part.group().is_some_and(|g| groups.contains(&g)))
            })
            .map(|(track, _)| *track)
            .collect();
        tracks.insert(track);
        tracks
    }

    /// What `track` plays, as pieces of files with their gains.
    pub fn paint(&self, track: u64, grid: &impl Grid, paint: play::Paint<'_>) -> Vec<play::Piece> {
        let gains = self.take_gains.get(&track).map_or(&[][..], Vec::as_slice);
        play::paint(
            self.parts(track),
            grid,
            &play::Paint {
                take_gains: gains,
                comp_default: self.comp_crossfade,
                ..paint
            },
        )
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
                let window_end = part.offset.checked_add(part.frames);
                if part.frames == 0
                    || part.start > MAX_TICK
                    || window_end.is_none()
                    || (part.takes.is_none() && window_end.is_some_and(|end| end > media.frames))
                    || part.name.len() > 4096
                    || part.name.contains('\0')
                    || part.nudge > 1 << 20
                    || !fade::TAKE_GAIN.contains(&part.gain)
                    || part.fade_in.frames + part.fade_out.frames > part.frames
                    || [part.joint_in, part.joint_out]
                        .iter()
                        .flatten()
                        .any(|joint| joint.overlap == 0)
                {
                    return Err("invalid audio part".into());
                }
                if let Some(takes) = &part.takes {
                    takes.validate()?;
                    if takes
                        .group
                        .is_some_and(|group| group == 0 || group >= next_id)
                    {
                        return Err("invalid take group".into());
                    }
                    for region in takes.takes.iter().flat_map(|take| &take.regions) {
                        count += 1;
                        let media = self.media(region.media).ok_or("take region has no media")?;
                        if region.frames == 0
                            || region
                                .offset
                                .checked_add(region.frames)
                                .is_none_or(|end| end > media.frames)
                            || region.at.checked_add(region.frames).is_none()
                            || region.fade_in.frames + region.fade_out.frames > region.frames
                            || !fade::TAKE_GAIN.contains(&region.gain)
                        {
                            return Err("invalid take region".into());
                        }
                    }
                    if count > MAX_AUDIO_PARTS {
                        return Err("project audio part limit exceeded".into());
                    }
                }
            }
        }
        // Gains of a removed track stay for its undo; they apply to nothing meanwhile.
        for gains in self.take_gains.values() {
            if gains.len() > takes::MAX_TAKES
                || gains.iter().any(|gain| !fade::TAKE_GAIN.contains(gain))
            {
                return Err("invalid take gains".into());
            }
        }
        if self.comp_crossfade > fade::COMP_CROSSFADE_MAX_MS {
            return Err("invalid Comp crossfade".into());
        }
        Ok(())
    }
}

/// T14 R26a: converts between ticks and the frames of the device rate the parts play at.
pub trait Grid {
    /// The device rate the frames are counted at.
    fn rate(&self) -> u32;
    /// The song frame where `tick` starts.
    fn frame(&self, tick: u64) -> u64;
    /// The first tick that starts at or after song frame `frame`.
    fn tick(&self, frame: u64) -> u64;
}

/// T14 R26a: an edit of audio parts. None of them touches a media file. Song positions of the
/// T27 edits are frames at the grid's rate.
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
    /// T27 (D70): set a part's fade in (or out) to `frames`; 0 removes it.
    Fade {
        part: u64,
        out: bool,
        frames: u64,
    },
    /// T27 (D70): the curve of the selected parts' fades in (or out).
    FadeCurve {
        parts: Vec<u64>,
        out: bool,
        curve: Curve,
    },
    /// T27 (D70): Fade In to Playhead / Fade Out from Playhead at song frame `frame`.
    FadeToPlayhead {
        parts: Vec<u64>,
        out: bool,
        frame: u64,
    },
    /// T27 (D70): the shape of the crossfades the selected parts take part in.
    CrossfadeShape {
        parts: Vec<u64>,
        shape: XShape,
    },
    /// T27 (D70): remove fades and turn the parts' crossfades off.
    RemoveFades {
        parts: Vec<u64>,
    },
    /// T27 (D70): Crossfade Selected Parts.
    Crossfade {
        parts: Vec<u64>,
    },
    /// T27: make take `take` active over song frames `range` on `track` (and its group).
    Comp {
        track: u64,
        range: [u64; 2],
        take: usize,
    },
    /// T27: move the cut at the start of section `cut` of `part` to song frame `frame`.
    MoveCut {
        part: u64,
        cut: usize,
        frame: u64,
    },
    /// T27: a cut's own crossfade length in frames (`None` = the project's Comp crossfade).
    CutLength {
        part: u64,
        cut: usize,
        frames: Option<u64>,
    },
    CutShape {
        part: u64,
        cut: usize,
        shape: XShape,
    },
    UseWholeTake {
        track: u64,
        take: usize,
    },
    DeleteTake {
        track: u64,
        take: usize,
    },
    /// Flatten the comps of the track's parts (and their groups) into ordinary parts.
    Flatten {
        track: u64,
    },
    /// Slip one take of a part by `frames`.
    Slip {
        part: u64,
        take: usize,
        frames: i64,
    },
    TakeGain {
        track: u64,
        take: usize,
        gain: i16,
    },
    /// Dissolve the take groups of the parts.
    Unlink {
        parts: Vec<u64>,
    },
    /// The project's Comp crossfade in milliseconds.
    CompCrossfade {
        ms: u16,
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
            Self::Fade { out: false, .. } => "Fade In",
            Self::Fade { out: true, .. } => "Fade Out",
            Self::FadeCurve { out: false, .. } => "Fade In Shape",
            Self::FadeCurve { out: true, .. } => "Fade Out Shape",
            Self::FadeToPlayhead { out: false, .. } => "Fade In to Playhead",
            Self::FadeToPlayhead { out: true, .. } => "Fade Out from Playhead",
            Self::CrossfadeShape { .. } => "Crossfade Shape",
            Self::RemoveFades { .. } => "Remove Fades",
            Self::Crossfade { .. } => "Crossfade Selected Parts",
            Self::Comp { .. } => "Comp take",
            Self::MoveCut { .. } => "Move comp cut",
            Self::CutLength { .. } | Self::CompCrossfade { .. } => "Comp crossfade",
            Self::CutShape { .. } => "Comp Crossfade Shape",
            Self::UseWholeTake { .. } => "Use Whole Take",
            Self::DeleteTake { .. } => "Delete Take",
            Self::Flatten { .. } => "Flatten Comp",
            Self::Slip { .. } => "Slip take",
            Self::TakeGain { .. } => "Take gain",
            Self::Unlink { .. } => "Unlink Takes",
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
        self.tracks.retain(|_, parts| !parts.is_empty());
        if result.is_ok() {
            self.reconcile(&before, grid);
        }
        if result.is_err() {
            *self = before;
        }
        result
    }

    fn take(&mut self, id: u64) -> Option<(u64, AudioPart)> {
        let (track, index) = self.find(id)?;
        let part = self.tracks.get_mut(&track)?.remove(index);
        Some((track, part))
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
                let moved: HashSet<u64> = parts.iter().copied().collect();
                let split_groups: HashSet<u64> = self
                    .tracks
                    .values()
                    .flatten()
                    .filter(|p| !moved.contains(&p.id))
                    .filter_map(AudioPart::group)
                    .collect();
                for id in parts {
                    let (from, mut part) = self.take(*id).ok_or("Audio part is unavailable.")?;
                    part.start = part
                        .start
                        .checked_add_signed(*ticks)
                        .ok_or("Audio parts cannot move before the start.")?;
                    // T27 R25: a member moved out of time alignment leaves its group.
                    if let Some(takes) = &mut part.takes
                        && (*ticks != 0 || track.is_some())
                        && takes
                            .group
                            .is_some_and(|g| track.is_some() || split_groups.contains(&g))
                    {
                        takes.group = None;
                    }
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
                let start = current.start_frame(grid);
                let end = start + current.frames;
                let frame = grid.frame(*tick);
                let mut next = current.clone();
                // T27 R22: a part with takes resizes within its takes' audio.
                let extent = current.takes.as_ref().and_then(|takes| takes.extent());
                let base = current.content_base(grid);
                if *left {
                    // Neither edge passes the file's start or end (D05).
                    let earliest = match extent {
                        Some([from, _]) => (base + from.max(0)).max(base).max(0) as u64,
                        None => start - current.offset.min(start),
                    };
                    if frame < earliest || frame >= end {
                        return Err("A trim cannot pass the file's start or the part's end.".into());
                    }
                    next.start = *tick;
                    next.nudge = 0;
                    // `frame >= earliest` keeps `offset + frame >= start`.
                    next.offset = current.offset + frame - start;
                    next.frames = end - frame;
                } else {
                    let latest = match extent {
                        Some([_, to]) => (base + to).max(0) as u64,
                        None => start + (media.frames - current.offset),
                    };
                    if frame <= start || frame > latest {
                        return Err("A trim cannot pass the file's end or the part's start.".into());
                    }
                    next.frames = frame - start;
                }
                next.fit_fades();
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
                    let start = part.start_frame(grid);
                    if frame <= start || frame >= start + part.frames {
                        continue;
                    }
                    let head = frame - start;
                    let list = self.tracks.get_mut(&track).expect("found above");
                    // D70: the left piece keeps the fade in, the right the fade out.
                    list[index].frames = head;
                    list[index].fade_out = Fade::NONE;
                    list[index].joint_out = None;
                    list[index].fit_fades();
                    let mut right = AudioPart {
                        id: fresh(),
                        start: *tick,
                        nudge: 0,
                        offset: part.offset + head,
                        frames: part.frames - head,
                        fade_in: Fade::NONE,
                        joint_in: None,
                        ..part
                    };
                    right.fit_fades();
                    list.insert(index + 1, right);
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
                    let end = part.end_frame(grid);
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
                            nudge: 0,
                            joint_in: None,
                            joint_out: None,
                            takes: ungrouped(&part.takes),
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
                        joint_in: None,
                        joint_out: None,
                        takes: ungrouped(&part.takes),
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
            _ => return self.apply_t27(edit, grid, next_id),
        }
        Ok(())
    }
}

/// A copy of takes outside any group (paste, duplicate).
fn ungrouped(takes: &Option<Box<Takes>>) -> Option<Box<Takes>> {
    takes.as_ref().map(|takes| {
        let mut takes = takes.clone();
        takes.group = None;
        takes
    })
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
                    ..AudioPart::default()
                }],
            )]),
            ..AudioParts::default()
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
        fn rate(&self) -> u32 {
            48_000
        }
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
