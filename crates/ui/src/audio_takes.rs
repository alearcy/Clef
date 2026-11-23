//! T27: the audio take, comp and fade commands, and what the arrangement draws for them.
//!
//! Commands act on the selected audio parts, the focused take lane, or the comp cut pressed or
//! pointed at last. Every change is one session action; drawing reads the session's snapshot.

use crate::commands::Command;
use clef_model::{
    audio::{AudioPart, AudioParts, Curve, Grid, PartEdit, XShape},
    midi::Mode,
};
use clef_session::{Action, PartGrid, TransportAction};

/// A stretch of a media file drawn on a lane: song ticks `[start, end)` showing the file from
/// `offset`; `active` is false where the comp does not play it.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Strip {
    pub start: u64,
    pub end: u64,
    pub media: u64,
    pub offset: u64,
    pub active: bool,
}

/// The tick at or before song frame `frame`.
pub fn tick_of(grid: &PartGrid, frame: u64) -> u64 {
    clef_model::audio::exact(grid, frame).0
}

/// What the track row draws for one part: its comp as played (a part without takes is one
/// strip).
pub fn row_strips(parts: &AudioParts, track: u64, part: &AudioPart, grid: &PartGrid) -> Vec<Strip> {
    if part.takes.is_none() {
        return Vec::new();
    }
    let mut alone = AudioParts {
        tracks: [(
            track,
            vec![AudioPart {
                muted: false,
                ..part.clone()
            }],
        )]
        .into(),
        comp_crossfade: parts.comp_crossfade,
        ..AudioParts::default()
    };
    if let Some(gains) = parts.take_gains.get(&track) {
        alone.take_gains.insert(track, gains.clone());
    }
    alone
        .paint(
            track,
            grid,
            clef_model::audio::play::Paint::plain(grid.rate()),
        )
        .into_iter()
        .map(|piece| Strip {
            start: tick_of(grid, piece.start),
            end: tick_of(grid, piece.end),
            media: piece.media,
            offset: piece.offset,
            active: true,
        })
        .collect()
}

/// What take lane `take` draws for a part: the take's regions inside the part, split where the
/// comp plays them.
pub fn lane_strips(part: &AudioPart, take: usize, grid: &PartGrid, solo: bool) -> Vec<Strip> {
    let Some(takes) = &part.takes else {
        return Vec::new();
    };
    let Some(chosen) = takes.takes.get(take) else {
        return Vec::new();
    };
    let base = part.content_base(grid);
    let window = [
        i128::from(part.offset),
        i128::from(part.offset + part.frames),
    ];
    let mut strips = Vec::new();
    for region in &chosen.regions {
        let at = i128::from(region.at) + i128::from(chosen.slip);
        let from = at.max(window[0]).max(-base);
        let to = (at + i128::from(region.frames)).min(window[1]);
        let mut cursor = from;
        while cursor < to {
            let index = takes.section_at(cursor.max(0) as u64);
            let section = takes.sections[index];
            let end = to.min(i128::from(section.end));
            let song = |content: i128| (base + content).max(0) as u64;
            strips.push(Strip {
                start: tick_of(grid, song(cursor)),
                end: tick_of(grid, song(end)),
                media: region.media,
                offset: region.offset + (cursor - at) as u64,
                active: if solo { true } else { section.take == take },
            });
            cursor = end;
        }
    }
    strips
}

/// The song frames and section indices of a part's visible comp cuts.
pub fn cuts(part: &AudioPart, grid: &PartGrid) -> Vec<(usize, u64)> {
    let Some(takes) = &part.takes else {
        return Vec::new();
    };
    let base = part.content_base(grid);
    takes
        .sections
        .iter()
        .enumerate()
        .skip(1)
        .filter(|(_, section)| {
            section.start > part.offset && section.start < part.offset + part.frames
        })
        .map(|(index, section)| (index, (base + i128::from(section.start)).max(0) as u64))
        .collect()
}

/// The number of tracks linked with `part` in its take group (0 without a group).
pub fn linked(parts: &AudioParts, part: &AudioPart) -> usize {
    let Some(group) = part.group() else {
        return 0;
    };
    parts
        .tracks
        .values()
        .filter(|list| list.iter().any(|p| p.group() == Some(group)))
        .count()
}

impl crate::App {
    pub(crate) fn part_grid(&self) -> Option<PartGrid> {
        PartGrid::new(&self.view.project.timeline, self.view.rate).ok()
    }

    fn selected_audio_parts(&self) -> Vec<&AudioPart> {
        self.view
            .project
            .audio_parts
            .tracks
            .values()
            .flatten()
            .filter(|part| self.audio_parts_ui.selected.contains(&part.id))
            .collect()
    }

    /// The focused take lane when it belongs to an audio track that has that take.
    pub(crate) fn audio_lane(&self) -> Option<(u64, usize)> {
        let (track, lane) = self.arrangement_ui.focused_take_lane()?;
        let parts = &self.view.project.audio_parts;
        (self
            .view
            .project
            .tracks
            .iter()
            .any(|t| t.id == track && t.is_audio())
            && parts.take_count(track) > lane)
            .then_some((track, lane))
    }

    pub(crate) fn is_audio_command(command: Command) -> bool {
        use Command::*;
        matches!(
            command,
            AudioRecordMerge
                | AudioRecordReplace
                | AudioRecordNewTake
                | SoloTake
                | ResetTakeGain
                | UnlinkTakes
                | CompCrossfadeEqualPower
                | CompCrossfadeEqualGain
                | FadeInToPlayhead
                | FadeOutFromPlayhead
                | CrossfadeSelectedParts
                | RemoveFades
                | FadeInLinear
                | FadeInConvex
                | FadeInConcave
                | FadeInSCurve
                | FadeOutLinear
                | FadeOutConvex
                | FadeOutConcave
                | FadeOutSCurve
                | CrossfadeEqualPower
                | CrossfadeEqualGain
                | AntiClickFades
                | EditingSettings
        )
    }

    fn fade_shape(command: Command) -> Option<(bool, Curve)> {
        use Command::*;
        Some(match command {
            FadeInLinear => (false, Curve::Linear),
            FadeInConvex => (false, Curve::Convex),
            FadeInConcave => (false, Curve::Concave),
            FadeInSCurve => (false, Curve::SCurve),
            FadeOutLinear => (true, Curve::Linear),
            FadeOutConvex => (true, Curve::Convex),
            FadeOutConcave => (true, Curve::Concave),
            FadeOutSCurve => (true, Curve::SCurve),
            _ => return None,
        })
    }

    fn last_cut_section(&self) -> Option<clef_model::audio::takes::Section> {
        let (part, cut) = self.audio_parts_ui.last_cut?;
        let part = self
            .view
            .project
            .audio_parts
            .tracks
            .values()
            .flatten()
            .find(|p| p.id == part)?;
        part.takes.as_ref()?.sections.get(cut).copied()
    }

    pub(crate) fn audio_command_enabled(&self, command: Command) -> bool {
        use Command::*;
        let idle = !self.view.recording && !self.view.transport.pending;
        let editable = idle && self.view.edit_history.available;
        let parts = self.selected_audio_parts();
        let playhead = self
            .part_grid()
            .map_or(0, |grid| grid.frame(self.view.transport.audible_tick));
        let inside = |part: &&AudioPart| {
            self.part_grid().is_some_and(|grid| {
                part.start_frame(&grid) < playhead && playhead < part.end_frame(&grid)
            })
        };
        if let Some((out, _)) = Self::fade_shape(command) {
            return editable
                && parts
                    .iter()
                    .any(|p| if out { p.fade_out.frames } else { p.fade_in.frames } > 0);
        }
        match command {
            AudioRecordMerge | AudioRecordReplace | AudioRecordNewTake => idle,
            SoloTake => self.audio_lane().is_some() && !self.view.recording,
            ResetTakeGain => {
                editable
                    && self.audio_lane().is_some_and(|(track, lane)| {
                        self.view.project.audio_parts.take_gain(track, lane) != 0
                    })
            }
            UnlinkTakes => {
                editable
                    && (parts.iter().any(|p| p.group().is_some())
                        || self.audio_lane().is_some_and(|(track, _)| {
                            self.view
                                .project
                                .audio_parts
                                .parts(track)
                                .iter()
                                .any(|p| p.group().is_some())
                        }))
            }
            CompCrossfadeEqualPower | CompCrossfadeEqualGain => {
                editable && self.last_cut_section().is_some()
            }
            FadeInToPlayhead | FadeOutFromPlayhead => editable && parts.iter().any(inside),
            CrossfadeSelectedParts => editable && parts.len() >= 2,
            RemoveFades => editable && !parts.is_empty(),
            CrossfadeEqualPower | CrossfadeEqualGain => {
                editable
                    && parts
                        .iter()
                        .any(|p| p.joint_in.is_some() || p.joint_out.is_some())
            }
            AntiClickFades | EditingSettings => true,
            _ => false,
        }
    }

    pub(crate) fn dispatch_audio_command(&mut self, command: Command) {
        use Command::*;
        let ids: Vec<u64> = self.audio_parts_ui.selected.iter().copied().collect();
        let edit = |edit: PartEdit| Some(Action::EditAudioParts(edit));
        let lane = self.audio_lane();
        let playhead = self
            .part_grid()
            .map_or(0, |grid| grid.frame(self.view.transport.audible_tick));
        let action = if let Some((out, curve)) = Self::fade_shape(command) {
            edit(PartEdit::FadeCurve {
                parts: ids,
                out,
                curve,
            })
        } else {
            match command {
                AudioRecordMerge => Some(Action::Transport(TransportAction::SetAudioRecordMode(
                    Mode::Merge,
                ))),
                AudioRecordReplace => Some(Action::Transport(TransportAction::SetAudioRecordMode(
                    Mode::Replace,
                ))),
                AudioRecordNewTake => Some(Action::Transport(TransportAction::SetAudioRecordMode(
                    Mode::NewTake,
                ))),
                SoloTake => lane.map(|(track, lane)| Action::SoloTake {
                    track,
                    take: (self.view.solo_takes.get(&track) != Some(&lane)).then_some(lane),
                }),
                ResetTakeGain => lane.and_then(|(track, take)| {
                    edit(PartEdit::TakeGain {
                        track,
                        take,
                        gain: 0,
                    })
                }),
                UnlinkTakes => {
                    let parts = if ids.is_empty() {
                        lane.map_or_else(Vec::new, |(track, _)| {
                            self.view
                                .project
                                .audio_parts
                                .parts(track)
                                .iter()
                                .map(|p| p.id)
                                .collect()
                        })
                    } else {
                        ids
                    };
                    edit(PartEdit::Unlink { parts })
                }
                CompCrossfadeEqualPower | CompCrossfadeEqualGain => {
                    self.audio_parts_ui.last_cut.and_then(|(part, cut)| {
                        edit(PartEdit::CutShape {
                            part,
                            cut,
                            shape: if command == CompCrossfadeEqualPower {
                                XShape::EqualPower
                            } else {
                                XShape::EqualGain
                            },
                        })
                    })
                }
                FadeInToPlayhead | FadeOutFromPlayhead => edit(PartEdit::FadeToPlayhead {
                    parts: ids,
                    out: command == FadeOutFromPlayhead,
                    frame: playhead,
                }),
                CrossfadeSelectedParts => edit(PartEdit::Crossfade { parts: ids }),
                RemoveFades => edit(PartEdit::RemoveFades { parts: ids }),
                CrossfadeEqualPower | CrossfadeEqualGain => edit(PartEdit::CrossfadeShape {
                    parts: ids,
                    shape: if command == CrossfadeEqualPower {
                        XShape::EqualPower
                    } else {
                        XShape::EqualGain
                    },
                }),
                AntiClickFades => Some(Action::SetAntiClick(!self.view.anti_click)),
                EditingSettings => {
                    self.settings_open = true;
                    self.settings_editing = true;
                    None
                }
                _ => None,
            }
        };
        if let Some(action) = action {
            self.send(action);
        }
    }
}

/// What an audio take lane shows for take `lane` of `track` (see `arrangement::AudioLane`).
pub struct LaneContent {
    pub strips: Vec<Strip>,
    pub parts: Vec<(u64, u64, u64)>,
    pub active: Vec<[u64; 2]>,
    pub cuts: Vec<(u64, usize, u64, u64, u64)>,
    pub linked: usize,
}

pub fn lane_content(
    parts: &AudioParts,
    track: u64,
    lane: usize,
    grid: &PartGrid,
    solo: bool,
) -> LaneContent {
    let mut content = LaneContent {
        strips: Vec::new(),
        parts: Vec::new(),
        active: Vec::new(),
        cuts: Vec::new(),
        linked: 0,
    };
    for part in parts.parts(track) {
        let Some(takes) = &part.takes else { continue };
        if takes.takes.len() <= lane {
            continue;
        }
        let start = part.start_frame(grid);
        let end = start + part.frames;
        content.strips.extend(lane_strips(part, lane, grid, solo));
        content
            .parts
            .push((part.id, part.start, tick_of(grid, end).max(part.start + 1)));
        let base = part.content_base(grid);
        let song = |content: u64| (base + i128::from(content)).max(0) as u64;
        for section in clef_model::audio::play::visible(
            &takes.sections,
            part.offset,
            part.offset + part.frames,
        ) {
            if section.take == lane {
                content.active.push([
                    tick_of(grid, song(section.start)),
                    tick_of(grid, song(section.end)),
                ]);
            }
        }
        let cuts = cuts(part, grid);
        for (k, (index, at)) in cuts.iter().enumerate() {
            let previous = takes.sections[index - 1].take;
            if takes.sections[*index].take != lane && previous != lane {
                continue;
            }
            let lower = if k == 0 { start } else { cuts[k - 1].1 };
            let upper = cuts.get(k + 1).map_or(end, |(_, at)| *at);
            content.cuts.push((
                part.id,
                *index,
                tick_of(grid, *at),
                tick_of(grid, lower),
                tick_of(grid, upper),
            ));
        }
        content.linked = content.linked.max(linked(parts, part));
    }
    content
}

#[cfg(test)]
mod tests {
    use super::*;
    use clef_model::audio::{Fade, Region, Takes, takes::Take};

    fn grid() -> PartGrid {
        PartGrid::new(&clef_model::timeline::Timeline::default(), 48_000).unwrap()
    }

    #[test]
    fn lane_strips_split_where_the_comp_plays_the_take() {
        let region = Region {
            media: 1,
            offset: 0,
            at: 0,
            frames: 48_000,
            gain: 0,
            fade_in: Fade::NONE,
            fade_out: Fade::NONE,
        };
        let mut takes = Takes::new(
            vec![
                Take {
                    regions: vec![region.clone()],
                    slip: 0,
                },
                Take {
                    regions: vec![region],
                    slip: 0,
                },
            ],
            0,
        );
        takes.comp(24_000, 36_000, 1);
        let part = AudioPart {
            id: 3,
            media: 1,
            frames: 48_000,
            takes: Some(Box::new(takes)),
            ..AudioPart::default()
        };
        let grid = grid();
        let strips = lane_strips(&part, 1, &grid, false);
        let shape: Vec<_> = strips.iter().map(|s| (s.start, s.end, s.active)).collect();
        // 25 frames a tick at 120 BPM and 48 kHz.
        assert_eq!(
            shape,
            [(0, 960, false), (960, 1440, true), (1440, 1920, false)]
        );
        assert_eq!(cuts(&part, &grid), [(1, 24_000), (2, 36_000)]);
        let row = row_strips(&AudioParts::default(), 9, &part, &grid);
        assert_eq!(row.len(), 3, "take 1, take 2, take 1 across two cuts");
    }
}
