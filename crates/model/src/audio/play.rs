//! T27: what an audio track plays, as pieces of files with gain ramps.
//!
//! [`paint`] lays the unmuted parts of one track onto the song's sample timeline in list order,
//! a later part covering what it overlaps (T14). Crossfades, fades, comp cuts, take gains and
//! anti-click edges become [`Ramp`]s on the pieces; pieces may overlap and are summed. The engine
//! renders this list off the audio threads; the flatten edit and the tests read the same list,
//! so the comp, its flattened parts and playback cannot disagree.

use super::{
    AudioPart, Grid,
    fade::{ANTI_CLICK_MS, Curve, Ramp, db_gain, ms_frames},
    takes::{Cut, Section, Takes},
};

/// A stretch of one file on the song timeline: song frames `[start, end)` play the file from
/// frame `offset`, scaled by `gain` and every ramp.
#[derive(Clone, Debug, PartialEq)]
pub struct Piece {
    pub start: u64,
    pub end: u64,
    pub media: u64,
    pub offset: u64,
    pub gain: f64,
    pub ramps: Vec<Ramp>,
}

impl Piece {
    /// The linear gain at song frame `frame`.
    pub fn level(&self, frame: u64) -> f64 {
        self.ramps
            .iter()
            .fold(self.gain, |gain, ramp| gain * ramp.gain(frame))
    }
}

/// How the track is played.
#[derive(Clone, Copy, Debug)]
pub struct Paint<'a> {
    pub rate: u32,
    /// D70 anti-click fades (an application preference).
    pub anti_click: bool,
    /// Solo take: the take index the track's parts play instead of their comp.
    pub solo: Option<usize>,
    /// The track's take gains by index, in tenths of a dB.
    pub take_gains: &'a [i16],
    /// The project's Comp crossfade, in milliseconds.
    pub comp_default: u16,
}

impl Paint<'_> {
    pub fn plain(rate: u32) -> Self {
        Paint {
            rate,
            anti_click: false,
            solo: None,
            take_gains: &[],
            comp_default: super::fade::COMP_CROSSFADE_DEFAULT_MS,
        }
    }
}

/// The song frames each part covers; muted parts cover nothing.
pub(super) fn spans(parts: &[AudioPart], grid: &impl Grid) -> Vec<Option<[u64; 2]>> {
    parts
        .iter()
        .map(|part| {
            (!part.muted).then(|| {
                let start = part.start_frame(grid);
                [start, start + part.frames]
            })
        })
        .collect()
}

/// The lower part an upper part's start edge crossfades into: the topmost earlier part that
/// holds the start strictly inside and ends before the upper part does. Returns its index and
/// the overlap.
pub(super) fn lower_at_start(spans: &[Option<[u64; 2]>], upper: usize) -> Option<(usize, u64)> {
    let [start, end] = spans[upper]?;
    let (index, [_, lower_end]) = (0..upper).rev().find_map(|j| {
        spans[j]
            .filter(|[s, e]| *s < start && start < *e)
            .map(|s| (j, s))
    })?;
    (lower_end < end).then_some((index, lower_end - start))
}

/// The lower part an upper part's end edge crossfades into (the mirror of [`lower_at_start`]).
pub(super) fn lower_at_end(spans: &[Option<[u64; 2]>], upper: usize) -> Option<(usize, u64)> {
    let [start, end] = spans[upper]?;
    let (index, [lower_start, _]) = (0..upper).rev().find_map(|j| {
        spans[j]
            .filter(|[s, e]| *s < end && end < *e)
            .map(|s| (j, s))
    })?;
    (lower_start > start).then_some((index, end - lower_start))
}

/// The fades each part plays at its edges, with crossfades in force, and the windows at its
/// edges where it does not cover what is under it.
pub(super) struct Effective {
    pub fade_in: Vec<(u64, Curve)>,
    pub fade_out: Vec<(u64, Curve)>,
    pub open_in: Vec<u64>,
    pub open_out: Vec<u64>,
    /// Edges that are the lower side of an upper part's crossfade.
    pub under: Vec<[bool; 2]>,
}

pub(super) fn effective(parts: &[AudioPart], spans: &[Option<[u64; 2]>]) -> Effective {
    let mut fades = Effective {
        fade_in: parts
            .iter()
            .map(|p| (p.fade_in.frames, p.fade_in.curve))
            .collect(),
        fade_out: parts
            .iter()
            .map(|p| (p.fade_out.frames, p.fade_out.curve))
            .collect(),
        open_in: vec![0; parts.len()],
        open_out: vec![0; parts.len()],
        under: vec![[false; 2]; parts.len()],
    };
    for (upper, part) in parts.iter().enumerate() {
        if let Some(joint) = part.joint_in.filter(|joint| joint.on)
            && let Some((lower, overlap)) = lower_at_start(spans, upper)
        {
            let curve = joint.shape.curve();
            fades.fade_in[upper] = (overlap, curve);
            fades.open_in[upper] = overlap;
            fades.fade_out[lower] = (overlap, curve);
            fades.under[lower][1] = true;
        }
        if let Some(joint) = part.joint_out.filter(|joint| joint.on)
            && let Some((lower, overlap)) = lower_at_end(spans, upper)
        {
            let curve = joint.shape.curve();
            fades.fade_out[upper] = (overlap, curve);
            fades.open_out[upper] = overlap;
            fades.fade_in[lower] = (overlap, curve);
            fades.under[lower][0] = true;
        }
    }
    for (index, part) in parts.iter().enumerate() {
        let fade_in = fades.fade_in[index].0.min(part.frames);
        fades.fade_in[index].0 = fade_in;
        fades.fade_out[index].0 = fades.fade_out[index].0.min(part.frames - fade_in);
    }
    fades
}

/// Cut `[start, end)` out of every piece.
fn cut(pieces: &mut Vec<Piece>, start: u64, end: u64) {
    if start >= end {
        return;
    }
    let mut kept = Vec::with_capacity(pieces.len() + 2);
    for piece in pieces.drain(..) {
        if piece.end <= start || piece.start >= end {
            kept.push(piece);
            continue;
        }
        if piece.start < start {
            kept.push(Piece {
                end: start,
                ..piece.clone()
            });
        }
        if piece.end > end {
            kept.push(Piece {
                offset: piece.offset + (end - piece.start),
                start: end,
                ..piece
            });
        }
    }
    *pieces = kept;
}

/// Paint one track's parts in list order.
pub fn paint(parts: &[AudioPart], grid: &impl Grid, paint: &Paint<'_>) -> Vec<Piece> {
    let spans = spans(parts, grid);
    let fades = effective(parts, &spans);
    let click = if paint.anti_click {
        ms_frames(ANTI_CLICK_MS, paint.rate)
    } else {
        0
    };
    let mut pieces = Vec::new();
    for (index, part) in parts.iter().enumerate() {
        let Some([start, end]) = spans[index] else {
            continue;
        };
        cut(
            &mut pieces,
            start + fades.open_in[index],
            end - fades.open_out[index],
        );
        let mut ramps = Vec::with_capacity(2);
        let (fade_in, fade_out) = (fades.fade_in[index], fades.fade_out[index]);
        if fade_in.0 > 0 {
            ramps.push(Ramp::rising(start, fade_in.0, fade_in.1));
        } else if click > 0 {
            ramps.push(Ramp::rising(start, click.min(part.frames), Curve::Linear));
        }
        if fade_out.0 > 0 {
            ramps.push(Ramp::falling(end, fade_out.0, fade_out.1));
        } else if click > 0 {
            ramps.push(Ramp::falling(end, click.min(part.frames), Curve::Linear));
        }
        let gain = db_gain(part.gain);
        match &part.takes {
            None => pieces.push(Piece {
                start,
                end,
                media: part.media,
                offset: part.offset,
                gain,
                ramps,
            }),
            Some(takes) => {
                for mut piece in comp(part, takes, start, paint, click) {
                    piece.gain *= gain;
                    piece.ramps.extend_from_slice(&ramps);
                    pieces.push(piece);
                }
            }
        }
    }
    pieces
}

/// The visible sections of a comp, clipped to `[from, to)` content frames.
pub fn visible(sections: &[Section], from: u64, to: u64) -> Vec<Section> {
    sections
        .iter()
        .filter(|s| s.end > from && s.start < to)
        .map(|s| Section {
            start: s.start.max(from),
            end: s.end.min(to),
            ..*s
        })
        .collect()
}

/// The half-width each visible cut's crossfade plays at: its own length or the default,
/// shortened so it reaches neither the neighbouring cut's crossfade nor the part's edges.
/// Index 0 and `visible.len()` are the part's edges and are 0.
pub(super) fn halves(visible: &[Section], default: u64) -> Vec<u64> {
    let mut halves = vec![0; visible.len() + 1];
    for k in 1..visible.len() {
        let c = visible[k].start;
        let length = visible[k].cut.frames.unwrap_or(default);
        halves[k] = (length / 2)
            .min((c - visible[k - 1].start) / 2)
            .min((visible[k].end - c) / 2);
    }
    halves
}

/// The pieces a part with takes plays (song frames), before the part's own ramps and gain.
fn comp(part: &AudioPart, takes: &Takes, start: u64, paint: &Paint<'_>, click: u64) -> Vec<Piece> {
    let window = [part.offset, part.offset + part.frames];
    let base = i128::from(start) - i128::from(part.offset);
    let sections = match paint.solo {
        Some(take) if take < takes.takes.len() => vec![Section {
            start: window[0],
            end: window[1],
            take,
            cut: Cut::default(),
        }],
        Some(_) => Vec::new(),
        None => visible(&takes.sections, window[0], window[1]),
    };
    let default = ms_frames(u64::from(paint.comp_default), paint.rate);
    let halves = halves(&sections, default);
    let song = |content: i128| (base + content).max(0) as u64;
    let mut pieces = Vec::new();
    for (k, section) in sections.iter().enumerate() {
        let (h_in, h_out) = (halves[k], halves[k + 1]);
        let span = [
            i128::from(section.start - h_in),
            i128::from(section.end + h_out),
        ];
        let mut ramps = Vec::with_capacity(2);
        if h_in > 0 {
            ramps.push(Ramp::rising(
                song(span[0]),
                2 * h_in,
                section.cut.shape.curve(),
            ));
        }
        if h_out > 0 {
            ramps.push(Ramp::falling(
                song(span[1]),
                2 * h_out,
                sections[k + 1].cut.shape.curve(),
            ));
        }
        let take = &takes.takes[section.take];
        let gain = db_gain(paint.take_gains.get(section.take).copied().unwrap_or(0));
        for region in &take.regions {
            let at = i128::from(region.at) + i128::from(take.slip);
            let end = at + i128::from(region.frames);
            let from = at.max(span[0]).max(-base);
            let to = end.min(span[1]);
            if from >= to {
                continue;
            }
            let mut piece_ramps = ramps.clone();
            if region.fade_in.frames > 0 {
                piece_ramps.push(Ramp::rising(
                    song(at),
                    region.fade_in.frames,
                    region.fade_in.curve,
                ));
            } else if click > 0 && at > span[0] {
                piece_ramps.push(Ramp::rising(song(at), click, Curve::Linear));
            }
            if region.fade_out.frames > 0 {
                piece_ramps.push(Ramp::falling(
                    song(end),
                    region.fade_out.frames,
                    region.fade_out.curve,
                ));
            } else if click > 0 && end < span[1] {
                piece_ramps.push(Ramp::falling(song(end), click, Curve::Linear));
            }
            pieces.push(Piece {
                start: song(from),
                end: song(to),
                media: region.media,
                offset: region.offset + (from - at) as u64,
                gain: gain * db_gain(region.gain),
                ramps: piece_ramps,
            });
        }
    }
    pieces
}

/// What one part's edges play, for drawing: its own fades and, where a crossfade is on, the
/// crossfade's length and curve instead.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Edges {
    pub fade_in: (u64, Curve),
    pub fade_out: (u64, Curve),
    pub cross_in: Option<(u64, Curve)>,
    pub cross_out: Option<(u64, Curve)>,
    /// Whether each edge (in, out) takes part in a crossfade, as the upper or the lower part.
    pub crossed: [bool; 2],
}

/// The edges of every part of one track's list, in list order.
pub fn edges(parts: &[AudioPart], grid: &impl Grid) -> Vec<Edges> {
    let spans = spans(parts, grid);
    let fades = effective(parts, &spans);
    (0..parts.len())
        .map(|index| {
            let cross_in = (fades.open_in[index] > 0).then_some(fades.fade_in[index]);
            let cross_out = (fades.open_out[index] > 0).then_some(fades.fade_out[index]);
            Edges {
                fade_in: fades.fade_in[index],
                fade_out: fades.fade_out[index],
                cross_in,
                cross_out,
                crossed: [
                    cross_in.is_some() || fades.under[index][0],
                    cross_out.is_some() || fades.under[index][1],
                ],
            }
        })
        .collect()
}

/// A visible comp cut of a part with takes: its section index, the song frames where its
/// crossfade starts, the cut itself and where the crossfade ends, and its shape.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct CutSpan {
    pub section: usize,
    pub start: u64,
    pub at: u64,
    pub end: u64,
    pub shape: super::XShape,
    /// Whether the cut keeps the project's Comp crossfade.
    pub default: bool,
}

/// The cuts a part with takes plays, with their fitted crossfades (`comp_default` in ms).
pub fn cut_spans(part: &AudioPart, grid: &impl Grid, comp_default: u16) -> Vec<CutSpan> {
    let Some(takes) = &part.takes else {
        return Vec::new();
    };
    let window = [part.offset, part.offset + part.frames];
    let visible = visible(&takes.sections, window[0], window[1]);
    let halves = halves(&visible, ms_frames(u64::from(comp_default), grid.rate()));
    let base = part.content_base(grid);
    let song = |content: u64| (base + i128::from(content)).max(0) as u64;
    visible
        .iter()
        .enumerate()
        .skip(1)
        .filter_map(|(k, section)| {
            let index = takes.cut_at(section.start)?;
            Some(CutSpan {
                section: index,
                start: song(section.start - halves[k]),
                at: song(section.start),
                end: song(section.start + halves[k]),
                shape: section.cut.shape,
                default: section.cut.frames.is_none(),
            })
        })
        .collect()
}
