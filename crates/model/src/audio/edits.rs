//! T27: crossfade reconciliation and the fade, comp and take edits of [`PartEdit`].

use super::{
    AudioPart, AudioParts, Grid, PartEdit, exact,
    fade::{self, Curve, Fade, Joint, ms_frames},
    play::{self, halves, lower_at_end, lower_at_start, visible},
    takes::{self, Section, Takes},
};
use crate::Result;
use std::collections::{BTreeSet, HashMap, HashSet};

/// Every crossfade-shaped overlap: (upper part, end edge) → (lower part, overlap).
fn overlaps(parts: &AudioParts, grid: &impl Grid) -> HashMap<(u64, bool), (u64, u64)> {
    let mut found = HashMap::new();
    for list in parts.tracks.values() {
        let spans = play::spans(list, grid);
        for (upper, part) in list.iter().enumerate() {
            if let Some((lower, overlap)) = lower_at_start(&spans, upper) {
                found.insert((part.id, false), (list[lower].id, overlap));
            }
            if let Some((lower, overlap)) = lower_at_end(&spans, upper) {
                found.insert((part.id, true), (list[lower].id, overlap));
            }
        }
    }
    found
}

impl AudioParts {
    /// D70: after an edit, a new or changed overlap becomes a crossfade (its own fades on both
    /// edges replaced), an unchanged one keeps its state, and an ended one goes. An overlap that
    /// was already there without a crossfade (a project from before T27) keeps covering.
    pub(super) fn reconcile(&mut self, before: &AudioParts, grid: &impl Grid) {
        let old = overlaps(before, grid);
        for list in self.tracks.values_mut() {
            let spans = play::spans(list, grid);
            let mut cleared: Vec<(usize, bool)> = Vec::new();
            for upper in 0..list.len() {
                for end in [false, true] {
                    let geometry = if end {
                        lower_at_end(&spans, upper)
                    } else {
                        lower_at_start(&spans, upper)
                    };
                    let id = list[upper].id;
                    let lower_id = geometry.map(|(lower, _)| list[lower].id);
                    let joint = if end {
                        &mut list[upper].joint_out
                    } else {
                        &mut list[upper].joint_in
                    };
                    let Some((lower, overlap)) = geometry else {
                        *joint = None;
                        continue;
                    };
                    let formed = match joint {
                        Some(joint) if joint.overlap == overlap => false,
                        Some(joint) => {
                            joint.overlap = overlap;
                            joint.on = true;
                            true
                        }
                        None if old.get(&(id, end)) == lower_id.map(|l| (l, overlap)).as_ref() => {
                            false
                        }
                        None => {
                            *joint = Some(Joint::new(overlap));
                            true
                        }
                    };
                    if formed {
                        cleared.push((upper, !end));
                        cleared.push((lower, end));
                    }
                }
            }
            // `(index, start edge)`: the own fade a new crossfade replaces.
            for (index, start) in cleared {
                if start {
                    list[index].fade_in = Fade::NONE;
                } else {
                    list[index].fade_out = Fade::NONE;
                }
            }
        }
    }

    fn part_mut(&mut self, id: u64) -> Option<&mut AudioPart> {
        self.tracks
            .values_mut()
            .flatten()
            .find(|part| part.id == id)
    }

    fn part(&self, id: u64) -> Option<&AudioPart> {
        self.tracks.values().flatten().find(|part| part.id == id)
    }

    /// The listed parts plus every member of their take groups.
    fn with_groups(&self, seeds: &[u64]) -> Vec<u64> {
        let groups: HashSet<u64> = seeds
            .iter()
            .filter_map(|id| self.part(*id)?.group())
            .collect();
        let mut ids: Vec<u64> = seeds.to_vec();
        ids.extend(
            self.tracks
                .values()
                .flatten()
                .filter(|part| part.group().is_some_and(|g| groups.contains(&g)))
                .map(|part| part.id),
        );
        let mut seen = HashSet::new();
        ids.retain(|id| seen.insert(*id));
        ids
    }

    /// Parts of `track` with takes (and their group members) for which `keep` holds.
    fn track_takes(&self, track: u64, keep: impl Fn(&AudioPart) -> bool) -> Vec<u64> {
        let seeds: Vec<u64> = self
            .parts(track)
            .iter()
            .filter(|part| part.takes.is_some() && keep(part))
            .map(|part| part.id)
            .collect();
        self.with_groups(&seeds)
            .into_iter()
            .filter(|id| {
                self.part(*id)
                    .is_some_and(|part| part.takes.is_some() && keep(part))
            })
            .collect()
    }

    fn track_of(&self, id: u64) -> Option<u64> {
        self.tracks
            .iter()
            .find(|(_, parts)| parts.iter().any(|part| part.id == id))
            .map(|(track, _)| *track)
    }

    /// Replace part `id` by `parts` at its place in its track's list.
    fn replace(&mut self, id: u64, parts: Vec<AudioPart>) {
        for list in self.tracks.values_mut() {
            if let Some(index) = list.iter().position(|part| part.id == id) {
                list.splice(index..=index, parts);
                return;
            }
        }
    }

    /// The ordinary parts that play what part `id`'s comp plays (T27 R15): one per section and
    /// region, cut crossfades as crossfades of the same length and shape.
    pub(super) fn flattened(
        &self,
        id: u64,
        grid: &impl Grid,
        next_id: &mut u64,
    ) -> Option<Vec<AudioPart>> {
        let part = self.part(id)?;
        let takes = part.takes.as_ref()?;
        let track = self.track_of(id)?;
        let start = part.start_frame(grid);
        let base = part.content_base(grid);
        let sections = visible(&takes.sections, part.offset, part.offset + part.frames);
        let default = ms_frames(u64::from(self.comp_crossfade), grid.rate());
        let halves = halves(&sections, default);
        let end = start + part.frames;
        let mut result: Vec<AudioPart> = Vec::new();
        for (k, section) in sections.iter().enumerate() {
            let (h_in, h_out) = (halves[k], halves[k + 1]);
            let span = [
                i128::from(section.start - h_in),
                i128::from(section.end + h_out),
            ];
            let take = &takes.takes[section.take];
            let gain = self.take_gain(track, section.take);
            for region in &take.regions {
                let at = i128::from(region.at) + i128::from(take.slip);
                let region_end = at + i128::from(region.frames);
                let from = at.max(span[0]).max(-base);
                let to = region_end.min(span[1]);
                if from >= to {
                    continue;
                }
                let song = (base + from) as u64;
                let (tick, nudge) = exact(grid, song);
                let mut piece = AudioPart {
                    id: {
                        let id = *next_id;
                        *next_id += 1;
                        id
                    },
                    media: region.media,
                    start: tick,
                    nudge,
                    offset: region.offset + (from - at) as u64,
                    frames: (to - from) as u64,
                    name: part.name.clone(),
                    gain: (i32::from(part.gain) + i32::from(gain) + i32::from(region.gain)).clamp(
                        i32::from(*fade::TAKE_GAIN.start()),
                        i32::from(*fade::TAKE_GAIN.end()),
                    ) as i16,
                    ..AudioPart::default()
                };
                if from == at {
                    piece.fade_in = region.fade_in;
                }
                if to == region_end {
                    piece.fade_out = region.fade_out;
                }
                if from == span[0] && h_in > 0 {
                    let shape = section.cut.shape;
                    piece.fade_in = Fade::new(2 * h_in, shape.curve());
                    piece.joint_in = Some(Joint {
                        shape,
                        ..Joint::new(2 * h_in)
                    });
                }
                if to == span[1] && h_out > 0 {
                    piece.fade_out = Fade::new(2 * h_out, sections[k + 1].cut.shape.curve());
                }
                // The part's own outer fades and crossfades win over a region's.
                if song == start && (part.fade_in.frames > 0 || part.joint_in.is_some()) {
                    piece.fade_in = part.fade_in;
                    piece.joint_in = part.joint_in;
                }
                if song + piece.frames == end
                    && (part.fade_out.frames > 0 || part.joint_out.is_some())
                {
                    piece.fade_out = part.fade_out;
                    piece.joint_out = part.joint_out;
                }
                piece.muted = part.muted;
                piece.fit_fades();
                result.push(piece);
            }
        }
        Some(result)
    }

    /// The ordinary parts take `take` of `track`'s parts would be on their own (Take to New
    /// Track): its regions inside each part's window.
    pub fn take_parts(
        &self,
        track: u64,
        take: usize,
        grid: &impl Grid,
        next_id: &mut u64,
    ) -> Vec<AudioPart> {
        let mut result = Vec::new();
        for part in self.parts(track) {
            let Some(takes) = &part.takes else { continue };
            let Some(chosen) = takes.takes.get(take) else {
                continue;
            };
            let base = part.content_base(grid);
            let window = [
                i128::from(part.offset),
                i128::from(part.offset + part.frames),
            ];
            for region in &chosen.regions {
                let at = i128::from(region.at) + i128::from(chosen.slip);
                let end = at + i128::from(region.frames);
                let from = at.max(window[0]).max(-base);
                let to = end.min(window[1]);
                if from >= to {
                    continue;
                }
                let (start, nudge) = exact(grid, (base + from) as u64);
                let id = *next_id;
                *next_id += 1;
                let mut piece = AudioPart {
                    id,
                    media: region.media,
                    start,
                    nudge,
                    offset: region.offset + (from - at) as u64,
                    frames: (to - from) as u64,
                    gain: region.gain,
                    fade_in: if from == at {
                        region.fade_in
                    } else {
                        Fade::NONE
                    },
                    fade_out: if to == end {
                        region.fade_out
                    } else {
                        Fade::NONE
                    },
                    ..AudioPart::default()
                };
                piece.fit_fades();
                result.push(piece);
            }
        }
        result
    }

    /// T27 R4: what parts `ids` of `track` play, as one take of a part whose content starts at
    /// song frame `base` (the take 1 of a New take recording that joins them).
    pub fn join_take(&self, track: u64, ids: &[u64], base: u64, grid: &impl Grid) -> takes::Take {
        let list: Vec<AudioPart> = self
            .parts(track)
            .iter()
            .filter(|part| ids.contains(&part.id))
            .cloned()
            .collect();
        let gains = self.take_gains.get(&track).map_or(&[][..], Vec::as_slice);
        let pieces = play::paint(
            &list,
            grid,
            &play::Paint {
                take_gains: gains,
                comp_default: self.comp_crossfade,
                ..play::Paint::plain(grid.rate())
            },
        );
        let regions = pieces
            .into_iter()
            .filter(|piece| piece.start >= base && piece.end > piece.start)
            .map(|piece| {
                let fade_in = piece
                    .ramps
                    .iter()
                    .find(|r| r.rising && r.start == piece.start && r.len > 0)
                    .map_or(Fade::NONE, |r| {
                        Fade::new(r.len.min(piece.end - piece.start), r.curve)
                    });
                let fade_out = piece
                    .ramps
                    .iter()
                    .find(|r| !r.rising && r.start + r.len == piece.end && r.len > 0)
                    .map_or(Fade::NONE, |r| Fade::new(r.len, r.curve));
                let frames = piece.end - piece.start;
                takes::Region {
                    media: piece.media,
                    offset: piece.offset,
                    at: piece.start - base,
                    frames,
                    gain: (200.0 * piece.gain.log10()).round().clamp(-300.0, 120.0) as i16,
                    fade_in,
                    fade_out: Fade::new(
                        fade_out.frames.min(frames - fade_in.frames),
                        fade_out.curve,
                    ),
                }
            })
            .collect();
        takes::Take { regions, slip: 0 }
    }

    /// Apply a T27 edit (the T14 edits are handled by the caller).
    pub(super) fn apply_t27(
        &mut self,
        edit: &PartEdit,
        grid: &impl Grid,
        next_id: &mut u64,
    ) -> Result<()> {
        match edit {
            PartEdit::Fade { part, out, frames } => {
                let part = self.part_mut(*part).ok_or("Audio part is unavailable.")?;
                let joint = if *out { part.joint_out } else { part.joint_in };
                if joint.is_some_and(|joint| joint.on) {
                    return Err("This edge has a crossfade.".into());
                }
                let other = if *out {
                    part.fade_in.frames
                } else {
                    part.fade_out.frames
                };
                let frames = (*frames).min(part.frames - other);
                let fade = if *out {
                    &mut part.fade_out
                } else {
                    &mut part.fade_in
                };
                if fade.frames == 0 {
                    fade.curve = Curve::Convex;
                }
                fade.frames = frames;
            }
            PartEdit::FadeCurve { parts, out, curve } => {
                let mut any = false;
                for id in parts {
                    let Some(part) = self.part_mut(*id) else {
                        continue;
                    };
                    let fade = if *out {
                        &mut part.fade_out
                    } else {
                        &mut part.fade_in
                    };
                    if fade.frames > 0 {
                        fade.curve = *curve;
                        any = true;
                    }
                }
                if !any {
                    return Err("No selected audio part has that fade.".into());
                }
            }
            PartEdit::FadeToPlayhead { parts, out, frame } => {
                let mut any = false;
                for id in parts {
                    let Some(part) = self.part(*id).cloned() else {
                        continue;
                    };
                    let start = part.start_frame(grid);
                    let end = start + part.frames;
                    let joint = if *out { part.joint_out } else { part.joint_in };
                    if *frame <= start || *frame >= end || joint.is_some_and(|j| j.on) {
                        continue;
                    }
                    let part = self.part_mut(*id).expect("found above");
                    if *out {
                        part.fade_out.frames = end - frame;
                        part.fade_in.frames = part.fade_in.frames.min(frame - start);
                    } else {
                        part.fade_in.frames = frame - start;
                        part.fade_out.frames = part.fade_out.frames.min(end - frame);
                    }
                    any = true;
                }
                if !any {
                    return Err("The playhead is not inside a selected audio part.".into());
                }
            }
            PartEdit::CrossfadeShape { parts, shape } => {
                let wanted: HashSet<u64> = parts.iter().copied().collect();
                let mut any = false;
                self.each_joint(grid, |upper, lower, joint| {
                    if wanted.contains(&upper) || wanted.contains(&lower) {
                        joint.shape = *shape;
                        any = true;
                    }
                });
                if !any {
                    return Err("No selected audio part has a crossfade.".into());
                }
            }
            PartEdit::RemoveFades { parts } => {
                let wanted: HashSet<u64> = parts.iter().copied().collect();
                for id in parts {
                    if let Some(part) = self.part_mut(*id) {
                        part.fade_in = Fade::NONE;
                        part.fade_out = Fade::NONE;
                    }
                }
                self.each_joint(grid, |upper, lower, joint| {
                    if wanted.contains(&upper) || wanted.contains(&lower) {
                        joint.on = false;
                    }
                });
            }
            PartEdit::Crossfade { parts } => self.crossfade_selected(parts, grid)?,
            PartEdit::Comp { track, range, take } => {
                let mut any = false;
                for id in self.track_takes(*track, |part| part.take_count() > *take) {
                    let part = self.part(id).expect("listed above");
                    let base = part.content_base(grid);
                    let window = [part.offset, part.offset + part.frames];
                    let clip = |frame: u64| {
                        (i128::from(frame) - base)
                            .clamp(i128::from(window[0]), i128::from(window[1]))
                            as u64
                    };
                    let (from, to) = (clip(range[0]), clip(range[1]));
                    let part = self.part_mut(id).expect("listed above");
                    let takes = part.takes.as_mut().expect("listed above");
                    any |= takes.comp(from, to, *take);
                }
                if !any {
                    return Err("The range changes no comp.".into());
                }
            }
            PartEdit::MoveCut { part, cut, frame } => {
                self.each_cut(*part, *cut, grid, |takes, index, base| {
                    takes.move_cut(index, (i128::from(*frame) - base).max(0) as u64)
                })?;
            }
            PartEdit::CutLength { part, cut, frames } => {
                if frames.is_some_and(|f| f > ms_frames(200, grid.rate())) {
                    return Err("A comp crossfade is at most 200 ms.".into());
                }
                self.each_cut(*part, *cut, grid, |takes, index, _| {
                    let changed = takes.sections[index].cut.frames != *frames;
                    takes.sections[index].cut.frames = *frames;
                    changed
                })?;
            }
            PartEdit::CutShape { part, cut, shape } => {
                self.each_cut(*part, *cut, grid, |takes, index, _| {
                    let changed = takes.sections[index].cut.shape != *shape;
                    takes.sections[index].cut.shape = *shape;
                    changed
                })?;
            }
            PartEdit::UseWholeTake { track, take } => {
                let mut any = false;
                for id in self.track_takes(*track, |part| part.take_count() > *take) {
                    let takes = self
                        .part_mut(id)
                        .and_then(|p| p.takes.as_mut())
                        .expect("listed");
                    let whole = vec![Section {
                        take: *take,
                        ..Takes::new(Vec::new(), 0).sections[0]
                    }];
                    any |= takes.sections != whole;
                    takes.sections = whole;
                }
                if !any {
                    return Err("The take already plays everywhere.".into());
                }
            }
            PartEdit::DeleteTake { track, take } => {
                let ids = self.track_takes(*track, |part| part.take_count() > *take);
                if ids.is_empty() {
                    return Err("No part has that take.".into());
                }
                let tracks: BTreeSet<u64> =
                    ids.iter().filter_map(|id| self.track_of(*id)).collect();
                // Later gains shift down with their indices before a last take is flattened.
                for track in &tracks {
                    if let Some(gains) = self.take_gains.get_mut(track)
                        && *take < gains.len()
                    {
                        gains.remove(*take);
                    }
                }
                for id in ids {
                    let part = self.part_mut(id).expect("listed above");
                    let takes = part.takes.as_mut().expect("listed above");
                    takes.delete(*take);
                    if takes.takes.len() < 2 {
                        // One take left: the part becomes ordinary parts (T26).
                        let flat = self.flattened(id, grid, next_id).expect("listed above");
                        self.replace(id, flat);
                    }
                }
                for track in tracks {
                    if self.take_count(track) == 0 {
                        self.take_gains.remove(&track);
                    }
                }
                self.tidy_gains();
            }
            PartEdit::Flatten { track } => {
                let ids = self.track_takes(*track, |_| true);
                if ids.is_empty() {
                    return Err("The track has no takes to flatten.".into());
                }
                for id in ids {
                    let flat = self.flattened(id, grid, next_id).expect("listed above");
                    self.replace(id, flat);
                }
            }
            PartEdit::Slip { part, take, frames } => {
                let takes = self
                    .part_mut(*part)
                    .and_then(|part| part.takes.as_mut())
                    .ok_or("The part has no takes.")?;
                let chosen = takes
                    .takes
                    .get_mut(*take)
                    .ok_or("The part has no such take.")?;
                chosen.slip = chosen
                    .slip
                    .checked_add(*frames)
                    .filter(|slip| slip.unsigned_abs() < 1 << 40)
                    .ok_or("The slip is too far.")?;
            }
            PartEdit::TakeGain { track, take, gain } => {
                if !fade::TAKE_GAIN.contains(gain) || *take >= super::takes::MAX_TAKES {
                    return Err("Take gain is outside −30 to +12 dB.".into());
                }
                let gains = self.take_gains.entry(*track).or_default();
                if gains.len() <= *take {
                    gains.resize(*take + 1, 0);
                }
                gains[*take] = *gain;
                self.tidy_gains();
            }
            PartEdit::Unlink { parts } => {
                let groups: HashSet<u64> = parts
                    .iter()
                    .filter_map(|id| self.part(*id)?.group())
                    .collect();
                if groups.is_empty() {
                    return Err("No selected part is linked.".into());
                }
                for part in self.tracks.values_mut().flatten() {
                    if let Some(takes) = &mut part.takes
                        && takes.group.is_some_and(|g| groups.contains(&g))
                    {
                        takes.group = None;
                    }
                }
            }
            PartEdit::CompCrossfade { ms } => {
                if *ms > fade::COMP_CROSSFADE_MAX_MS {
                    return Err("The Comp crossfade is at most 200 ms.".into());
                }
                self.comp_crossfade = *ms;
            }
            _ => unreachable!("T14 edits are applied by the caller"),
        }
        Ok(())
    }

    /// Drop trailing 0 dB gains and empty lists.
    fn tidy_gains(&mut self) {
        for gains in self.take_gains.values_mut() {
            while gains.last() == Some(&0) {
                gains.pop();
            }
        }
        self.take_gains.retain(|_, gains| !gains.is_empty());
    }

    /// Visit every remembered crossfade: (upper id, lower id, joint).
    fn each_joint(&mut self, grid: &impl Grid, mut visit: impl FnMut(u64, u64, &mut Joint)) {
        for list in self.tracks.values_mut() {
            let spans = play::spans(list, grid);
            for upper in 0..list.len() {
                let starts = lower_at_start(&spans, upper).map(|(l, _)| list[l].id);
                let ends = lower_at_end(&spans, upper).map(|(l, _)| list[l].id);
                let id = list[upper].id;
                if let (Some(lower), Some(joint)) = (starts, list[upper].joint_in.as_mut()) {
                    visit(id, lower, joint);
                }
                if let (Some(lower), Some(joint)) = (ends, list[upper].joint_out.as_mut()) {
                    visit(id, lower, joint);
                }
            }
        }
    }

    /// Apply `change` to the cut at the start of section `cut` of `part` and to the cut at the
    /// same song frame in every member of its group. `change` gets the takes, the section index
    /// and the content base, and reports whether it changed anything.
    fn each_cut(
        &mut self,
        part: u64,
        cut: usize,
        grid: &impl Grid,
        mut change: impl FnMut(&mut Takes, usize, i128) -> bool,
    ) -> Result<()> {
        let first = self.part(part).ok_or("Audio part is unavailable.")?;
        let takes = first.takes.as_ref().ok_or("The part has no takes.")?;
        if cut == 0 || cut >= takes.sections.len() {
            return Err("The part has no such cut.".into());
        }
        let at = first.content_base(grid) + i128::from(takes.sections[cut].start);
        let mut changed = false;
        for id in self.with_groups(&[part]) {
            let member = self.part(id).expect("listed above");
            let base = member.content_base(grid);
            let index = if id == part {
                Some(cut)
            } else {
                member
                    .takes
                    .as_ref()
                    .and_then(|takes| takes.cut_at((at - base).max(0) as u64))
            };
            let Some(index) = index else { continue };
            let takes = self
                .part_mut(id)
                .and_then(|part| part.takes.as_mut())
                .expect("listed above");
            let applied = change(takes, index, base);
            if id == part && !applied {
                return Err("A cut stays between its neighbouring cuts.".into());
            }
            changed |= applied;
        }
        if !changed {
            return Err("Nothing changed.".into());
        }
        Ok(())
    }

    /// D70 Crossfade Selected Parts: overlapping pairs crossfade again; touching pairs are
    /// extended 10 ms each way into the audio beyond their edges.
    fn crossfade_selected(&mut self, parts: &[u64], grid: &impl Grid) -> Result<()> {
        let extend = ms_frames(fade::CROSSFADE_EXTEND_MS, grid.rate());
        let mut refusal: Option<&'static str> = None;
        let mut any = false;
        let tracks: Vec<u64> = self.tracks.keys().copied().collect();
        for track in tracks {
            let mut chosen: Vec<(u64, u64, u64)> = self
                .parts(track)
                .iter()
                .filter(|p| parts.contains(&p.id) && !p.muted)
                .map(|p| (p.start_frame(grid), p.end_frame(grid), p.id))
                .collect();
            chosen.sort_unstable();
            for pair in chosen.windows(2) {
                let ((_, a_end, a), (b_start, _, b)) = (pair[0], pair[1]);
                if b_start < a_end {
                    // Overlapping: turn the pair's crossfade (back) on.
                    let mut found = false;
                    self.each_joint(grid, |upper, lower, joint| {
                        if (upper, lower) == (a, b) || (upper, lower) == (b, a) {
                            joint.on = true;
                            found = true;
                        }
                    });
                    if found {
                        any = true;
                    } else {
                        refusal.get_or_insert("The parts do not touch");
                    }
                    continue;
                }
                if b_start > a_end {
                    refusal.get_or_insert("The parts do not touch");
                    continue;
                }
                let (left, right) = (self.part(a).cloned(), self.part(b).cloned());
                let (Some(left), Some(right)) = (left, right) else {
                    continue;
                };
                let after = if left.takes.is_none() {
                    self.media(left.media)
                        .map_or(0, |m| m.frames - (left.offset + left.frames))
                        .min(extend)
                } else {
                    0
                };
                let before = if right.takes.is_none() {
                    right.offset.min(extend).min(b_start)
                } else {
                    0
                };
                if after + before == 0 {
                    refusal.get_or_insert("No audio beyond the edge to crossfade");
                    continue;
                }
                let left_part = self.part_mut(a).expect("found above");
                left_part.frames += after;
                let right_part = self.part_mut(b).expect("found above");
                let (start, nudge) = exact(grid, b_start - before);
                right_part.start = start;
                right_part.nudge = nudge;
                right_part.offset -= before;
                right_part.frames += before;
                right_part.joint_in = None;
                // The later part sits on top so its start crossfades into the earlier one.
                let list = self.tracks.get_mut(&track).expect("listed above");
                let (ia, ib) = (
                    list.iter().position(|p| p.id == a).expect("found"),
                    list.iter().position(|p| p.id == b).expect("found"),
                );
                if ib < ia {
                    let moved = list.remove(ib);
                    list.insert(ia, moved);
                }
                any = true;
            }
        }
        if !any {
            return Err(refusal
                .unwrap_or("Select two audio parts that touch.")
                .into());
        }
        Ok(())
    }
}
