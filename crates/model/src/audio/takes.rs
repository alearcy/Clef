//! T27: audio takes and their comp.
//!
//! A part with takes keeps every pass as a take of audio regions and plays a virtual comp: half-
//! open sections, each assigned to one take index. Positions are sample frames of the part's
//! *content*: frame 0 is the part's start frame minus its offset, so move, trim and split keep
//! takes, sections and cuts in place against the audio. Nothing here touches a media file.

use super::fade::{Fade, XShape};
use serde::{Deserialize, Serialize};

/// The content frame where the last section ends: sections always reach it, so trims and
/// resizes never need to edit them.
pub const END: u64 = u64::MAX;
pub const MAX_TAKES: usize = 4096;
pub const MAX_SECTIONS: usize = 16_384;

/// One audio region of a take: `frames` of `media` from `offset`, at content frame `at`.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Region {
    pub media: u64,
    #[serde(default)]
    pub offset: u64,
    pub at: u64,
    pub frames: u64,
    /// Tenths of a dB (a former part's gain).
    #[serde(default, skip_serializing_if = "is_zero")]
    pub gain: i16,
    #[serde(default, skip_serializing_if = "Fade::is_none")]
    pub fade_in: Fade,
    #[serde(default, skip_serializing_if = "Fade::is_none")]
    pub fade_out: Fade,
}

fn is_zero(value: &i16) -> bool {
    *value == 0
}

fn is_zero64(value: &i64) -> bool {
    *value == 0
}

/// What one pass recorded on a part. An empty take is silent (a take group member that did
/// not record in that pass).
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Take {
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub regions: Vec<Region>,
    /// Slip: frames the take's audio is moved inside the part (later is positive).
    #[serde(default, skip_serializing_if = "is_zero64")]
    pub slip: i64,
}

impl Take {
    /// The take's audio as content-frame ranges, after slip.
    pub fn extent(&self) -> Option<[i128; 2]> {
        let start = self
            .regions
            .iter()
            .map(|r| i128::from(r.at) + i128::from(self.slip))
            .min()?;
        let end = self
            .regions
            .iter()
            .map(|r| i128::from(r.at) + i128::from(r.frames) + i128::from(self.slip))
            .max()?;
        Some([start, end])
    }
}

/// The comp cut at a section's start: its own crossfade length (`None` = the project's Comp
/// crossfade) and shape.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Cut {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub frames: Option<u64>,
    #[serde(default)]
    pub shape: XShape,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Section {
    pub start: u64,
    pub end: u64,
    pub take: usize,
    /// The cut at `start`; ignored on the first section.
    #[serde(default, skip_serializing_if = "is_default_cut")]
    pub cut: Cut,
}

fn is_default_cut(cut: &Cut) -> bool {
    *cut == Cut::default()
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Takes {
    pub takes: Vec<Take>,
    pub sections: Vec<Section>,
    /// The take group of tracks recorded together (shared indices and comp).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub group: Option<u64>,
}

impl Takes {
    /// Takes with `take` active everywhere.
    pub fn new(takes: Vec<Take>, active: usize) -> Self {
        Self {
            takes,
            sections: vec![Section {
                start: 0,
                end: END,
                take: active,
                cut: Cut::default(),
            }],
            group: None,
        }
    }

    pub fn validate(&self) -> std::result::Result<(), &'static str> {
        if self.takes.len() < 2 || self.takes.len() > MAX_TAKES {
            return Err("a part with takes needs between 2 and 4096 takes");
        }
        if self.sections.is_empty() || self.sections.len() > MAX_SECTIONS {
            return Err("invalid comp section count");
        }
        let mut at = 0;
        for section in &self.sections {
            if section.start != at || section.end <= section.start {
                return Err("comp sections must be contiguous");
            }
            if section.take >= self.takes.len() {
                return Err("comp section names a missing take");
            }
            if section.cut.frames.is_some_and(|f| f > 384_000) {
                return Err("invalid comp crossfade length");
            }
            at = section.end;
        }
        if at != END {
            return Err("comp sections must reach the end");
        }
        Ok(())
    }

    /// The content frames every take's audio spans.
    pub fn extent(&self) -> Option<[i128; 2]> {
        let extents: Vec<_> = self.takes.iter().filter_map(Take::extent).collect();
        Some([
            extents.iter().map(|e| e[0]).min()?,
            extents.iter().map(|e| e[1]).max()?,
        ])
    }

    /// The index of the section that holds content frame `frame`.
    pub fn section_at(&self, frame: u64) -> usize {
        self.sections
            .partition_point(|section| section.end <= frame)
            .min(self.sections.len() - 1)
    }

    /// The take active at content frame `frame`.
    pub fn take_at(&self, frame: u64) -> usize {
        self.sections[self.section_at(frame)].take
    }

    /// Split the section holding `frame` at it (no-op on an existing boundary or at 0).
    fn split_at(&mut self, frame: u64) {
        if frame == 0 || frame == END {
            return;
        }
        let index = self.section_at(frame);
        let section = self.sections[index];
        if section.start == frame {
            return;
        }
        self.sections[index].end = frame;
        self.sections.insert(
            index + 1,
            Section {
                start: frame,
                cut: Cut::default(),
                ..section
            },
        );
    }

    /// Join neighbouring sections of the same take; the cut between them goes.
    fn merge(&mut self) {
        let mut merged: Vec<Section> = Vec::with_capacity(self.sections.len());
        for section in self.sections.drain(..) {
            match merged.last_mut() {
                Some(last) if last.take == section.take => last.end = section.end,
                _ => merged.push(section),
            }
        }
        self.sections = merged;
    }

    /// Make `take` active over content frames `[start, end)`. Returns whether the comp changed.
    pub fn comp(&mut self, start: u64, end: u64, take: usize) -> bool {
        if start >= end || take >= self.takes.len() {
            return false;
        }
        let before = self.sections.clone();
        self.split_at(start);
        self.split_at(end);
        for section in &mut self.sections {
            if section.start >= start && section.end <= end {
                section.take = take;
            }
        }
        self.merge();
        self.sections != before
    }

    /// Move the cut at the start of section `index` to `frame`, which must stay strictly
    /// inside its two neighbouring sections.
    pub fn move_cut(&mut self, index: usize, frame: u64) -> bool {
        if index == 0 || index >= self.sections.len() {
            return false;
        }
        let (before, after) = (self.sections[index - 1], self.sections[index]);
        if frame <= before.start || frame >= after.end || frame == after.start {
            return false;
        }
        self.sections[index - 1].end = frame;
        self.sections[index].start = frame;
        true
    }

    /// The index of the section whose cut is at content frame `frame`, if one is.
    pub fn cut_at(&self, frame: u64) -> Option<usize> {
        self.sections
            .iter()
            .position(|section| section.start == frame)
            .filter(|index| *index > 0)
    }

    /// Remove take `take`: its sections pass to the previous index (the next one for the
    /// first). Callers turn a part left with one take into ordinary parts.
    pub fn delete(&mut self, take: usize) -> bool {
        if take >= self.takes.len() || self.takes.len() < 2 {
            return false;
        }
        self.takes.remove(take);
        let heir = take.saturating_sub(1);
        for section in &mut self.sections {
            if section.take == take {
                section.take = heir;
            } else if section.take > take {
                section.take -= 1;
            }
        }
        self.merge();
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn takes(count: usize) -> Takes {
        Takes::new(vec![Take::default(); count], 0)
    }

    fn shape(takes: &Takes) -> Vec<(u64, u64, usize)> {
        takes
            .sections
            .iter()
            .map(|s| (s.start, s.end, s.take))
            .collect()
    }

    #[test]
    fn comp_splits_assigns_and_merges() {
        let mut t = takes(3);
        assert!(t.comp(100, 200, 1));
        assert_eq!(shape(&t), [(0, 100, 0), (100, 200, 1), (200, END, 0)]);
        assert!(t.comp(150, 300, 2));
        assert_eq!(
            shape(&t),
            [(0, 100, 0), (100, 150, 1), (150, 300, 2), (300, END, 0)]
        );
        assert!(!t.comp(150, 300, 2), "an unchanged comp reports no change");
        assert!(t.comp(0, 400, 0));
        assert_eq!(shape(&t), [(0, END, 0)]);
        t.validate().unwrap();
    }

    #[test]
    fn cuts_move_inside_their_neighbours_and_delete_hands_sections_down() {
        let mut t = takes(3);
        t.comp(100, 200, 2);
        t.sections[1].cut.frames = Some(480);
        assert!(t.move_cut(1, 120));
        assert_eq!(
            t.sections[1].cut.frames,
            Some(480),
            "the cut keeps its length"
        );
        assert!(!t.move_cut(1, 200), "a cut stops before its neighbour");
        assert!(!t.move_cut(0, 10));
        assert_eq!(t.cut_at(120), Some(1));
        assert!(t.delete(2));
        assert_eq!(shape(&t), [(0, 120, 0), (120, 200, 1), (200, END, 0)]);
        assert!(t.delete(0));
        assert_eq!(
            shape(&t),
            [(0, END, 0)],
            "the first take's sections pass on"
        );
        assert_eq!(t.takes.len(), 1);
    }
}
