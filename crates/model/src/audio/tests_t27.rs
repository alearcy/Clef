//! T27 model checks: crossfades, fades, comp, flatten, groups, take gain, slip and solo.

use super::{
    play::{Paint, Piece},
    takes::{Region, Take},
    *,
};

/// 120 BPM at 48 kHz: one tick is 25 frames.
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

const TRACK: u64 = 2;
const OTHER: u64 = 4;

fn media(id: u64) -> Media {
    Media {
        id,
        file: format!("{id}.wav"),
        channels: 1,
        rate: 48_000,
        frames: 1_000_000,
    }
}

fn part(id: u64, media: u64, start_frame: u64, offset: u64, frames: u64) -> AudioPart {
    AudioPart {
        id,
        media,
        start: start_frame / 25,
        offset,
        frames,
        ..AudioPart::default()
    }
}

fn project(parts: Vec<(u64, Vec<AudioPart>)>) -> AudioParts {
    AudioParts {
        media: (1..=3).map(media).collect(),
        tracks: parts.into_iter().collect(),
        ..AudioParts::default()
    }
}

fn edit(parts: &mut AudioParts, edit: PartEdit) -> Result<()> {
    let mut next = 1000;
    parts.apply(&edit, &Ticks, &HashSet::from([TRACK, OTHER]), &mut next)
}

fn valid(parts: &AudioParts) {
    parts
        .validate(&HashSet::from([TRACK, OTHER]), &mut HashSet::new(), 10_000)
        .unwrap();
}

/// A deterministic stand-in for each file's audio.
fn sample(media: u64, frame: u64) -> f64 {
    (frame as f64 * 0.013 + media as f64 * 1.7).sin()
}

/// The track's output at `frame`, from its painted pieces.
fn render(pieces: &[Piece], frame: u64) -> f64 {
    pieces
        .iter()
        .filter(|p| p.start <= frame && frame < p.end)
        .map(|p| p.level(frame) * sample(p.media, p.offset + (frame - p.start)))
        .sum()
}

fn paint(parts: &AudioParts, track: u64) -> Vec<Piece> {
    parts.paint(track, &Ticks, Paint::plain(48_000))
}

fn level_of(pieces: &[Piece], media: u64, frame: u64) -> f64 {
    pieces
        .iter()
        .filter(|p| p.media == media && p.start <= frame && frame < p.end)
        .map(|p| p.level(frame))
        .sum()
}

#[test]
fn an_edit_that_makes_an_overlap_crossfades_it_and_remove_fades_returns_to_covering() {
    let mut parts = project(vec![(
        TRACK,
        vec![part(10, 1, 0, 0, 10_000), part(11, 2, 20_000, 0, 10_000)],
    )]);
    // Move the later part 480 ticks (12 000 frames) earlier: it overlaps 2 000 frames.
    edit(
        &mut parts,
        PartEdit::Move {
            parts: vec![11],
            ticks: -480,
            track: None,
        },
    )
    .unwrap();
    let upper = &parts.tracks[&TRACK][1];
    assert_eq!(upper.joint_in, Some(Joint::new(2_000)));
    let pieces = paint(&parts, TRACK);
    for frame in [8_100, 9_000, 9_900] {
        let (a, b) = (level_of(&pieces, 1, frame), level_of(&pieces, 2, frame));
        assert!((a * a + b * b - 1.0).abs() < 1e-9, "equal power at {frame}");
    }
    edit(&mut parts, PartEdit::RemoveFades { parts: vec![10] }).unwrap();
    assert!(!parts.tracks[&TRACK][1].joint_in.unwrap().on);
    let pieces = paint(&parts, TRACK);
    assert_eq!(level_of(&pieces, 1, 9_000), 0.0, "the upper part covers");
    assert_eq!(level_of(&pieces, 2, 9_000), 1.0);
    edit(
        &mut parts,
        PartEdit::Crossfade {
            parts: vec![10, 11],
        },
    )
    .unwrap();
    assert!(
        parts.tracks[&TRACK][1].joint_in.unwrap().on,
        "turned back on"
    );
    edit(
        &mut parts,
        PartEdit::Move {
            parts: vec![11],
            ticks: 400,
            track: None,
        },
    )
    .unwrap();
    assert_eq!(
        parts.tracks[&TRACK][1].joint_in, None,
        "parted, no crossfade"
    );
    valid(&parts);
}

#[test]
fn an_overlap_saved_before_t27_keeps_covering_until_an_edit_changes_it() {
    let mut parts = project(vec![(
        TRACK,
        vec![part(10, 1, 0, 0, 10_000), part(11, 2, 8_000, 0, 10_000)],
    )]);
    edit(
        &mut parts,
        PartEdit::Rename {
            part: 10,
            name: "Old".into(),
        },
    )
    .unwrap();
    assert_eq!(parts.tracks[&TRACK][1].joint_in, None);
    edit(
        &mut parts,
        PartEdit::Trim {
            part: 10,
            left: false,
            tick: 410,
        },
    )
    .unwrap();
    assert_eq!(parts.tracks[&TRACK][1].joint_in, Some(Joint::new(2_250)));
}

#[test]
fn fades_take_their_shape_fit_the_part_and_split_between_the_pieces() {
    let mut parts = project(vec![(TRACK, vec![part(10, 1, 0, 0, 10_000)])]);
    edit(
        &mut parts,
        PartEdit::Fade {
            part: 10,
            out: false,
            frames: 4_000,
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::Fade {
            part: 10,
            out: true,
            frames: 9_000,
        },
    )
    .unwrap();
    let p = &parts.tracks[&TRACK][0];
    assert_eq!((p.fade_in.frames, p.fade_out.frames), (4_000, 6_000));
    assert_eq!(p.fade_in.curve, Curve::Convex, "a new fade is Convex");
    edit(
        &mut parts,
        PartEdit::FadeCurve {
            parts: vec![10],
            out: false,
            curve: Curve::Linear,
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    assert!((level_of(&pieces, 1, 1_000) - 1_000.5 / 4_000.0).abs() < 1e-12);
    edit(
        &mut parts,
        PartEdit::Split {
            parts: vec![10],
            tick: 200,
        },
    )
    .unwrap();
    let list = &parts.tracks[&TRACK];
    assert_eq!(
        (list[0].fade_in.frames, list[0].fade_out.frames),
        (4_000, 0)
    );
    assert_eq!(
        (list[1].fade_in.frames, list[1].fade_out.frames),
        (0, 5_000)
    );
    let right = list[1].id;
    edit(
        &mut parts,
        PartEdit::FadeToPlayhead {
            parts: vec![right],
            out: false,
            frame: 6_000,
        },
    )
    .unwrap();
    assert_eq!(parts.tracks[&TRACK][1].fade_in.frames, 1_000);
    assert_eq!(parts.tracks[&TRACK][1].fade_out.frames, 4_000);
    valid(&parts);
}

#[test]
fn crossfade_selected_parts_extends_touching_parts_and_refuses_gaps() {
    let mut parts = project(vec![(
        TRACK,
        vec![
            part(10, 1, 0, 0, 10_000),
            part(11, 2, 10_000, 5_000, 10_000),
        ],
    )]);
    edit(
        &mut parts,
        PartEdit::Crossfade {
            parts: vec![10, 11],
        },
    )
    .unwrap();
    let list = &parts.tracks[&TRACK];
    assert_eq!(
        list[0].frames, 10_480,
        "10 ms into the file after the left part"
    );
    assert_eq!(
        list[1].start_frame(&Ticks),
        9_520,
        "10 ms before the right part"
    );
    assert_eq!(list[1].offset, 4_520);
    assert_eq!(list[1].joint_in, Some(Joint::new(960)), "a 20 ms crossfade");
    let mut gap = project(vec![(
        TRACK,
        vec![part(10, 1, 0, 0, 10_000), part(11, 2, 20_000, 0, 10_000)],
    )]);
    let error = edit(
        &mut gap,
        PartEdit::Crossfade {
            parts: vec![10, 11],
        },
    )
    .unwrap_err();
    assert_eq!(error.to_string(), "The parts do not touch");
    let mut edge = project(vec![(
        TRACK,
        vec![
            part(10, 1, 0, 1_000_000 - 10_000, 10_000),
            part(11, 2, 10_000, 0, 10_000),
        ],
    )]);
    let error = edit(
        &mut edge,
        PartEdit::Crossfade {
            parts: vec![10, 11],
        },
    )
    .unwrap_err();
    assert_eq!(error.to_string(), "No audio beyond the edge to crossfade");
}

/// A part at frame 0 with three takes, each one region of its own file.
fn takes_part(id: u64, group: Option<u64>) -> AudioPart {
    let take = |media| Take {
        regions: vec![Region {
            media,
            offset: 0,
            at: 0,
            frames: 48_000,
            gain: 0,
            fade_in: Fade::NONE,
            fade_out: Fade::NONE,
        }],
        slip: 0,
    };
    AudioPart {
        id,
        media: 1,
        frames: 48_000,
        takes: Some(Box::new(Takes {
            group,
            ..Takes::new(vec![take(1), take(2), take(3)], 0)
        })),
        ..AudioPart::default()
    }
}

#[test]
fn a_comp_cut_crossfades_with_equal_power_at_the_default_length_and_its_own() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, None)])]);
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [24_000, 48_000],
            take: 1,
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    // 10 ms (480 frames) centred on the cut at 24 000.
    assert_eq!(level_of(&pieces, 2, 23_759), 0.0);
    assert_eq!(level_of(&pieces, 1, 24_240), 0.0);
    for frame in [23_760, 23_900, 24_000, 24_239] {
        let (a, b) = (level_of(&pieces, 1, frame), level_of(&pieces, 2, frame));
        assert!((a * a + b * b - 1.0).abs() < 1e-9, "equal power at {frame}");
    }
    edit(
        &mut parts,
        PartEdit::CutLength {
            part: 10,
            cut: 1,
            frames: Some(0),
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    assert_eq!(
        (level_of(&pieces, 1, 23_999), level_of(&pieces, 2, 23_999)),
        (1.0, 0.0)
    );
    assert_eq!(
        (level_of(&pieces, 1, 24_000), level_of(&pieces, 2, 24_000)),
        (0.0, 1.0),
        "0 ms is a hard cut"
    );
    edit(
        &mut parts,
        PartEdit::CutLength {
            part: 10,
            cut: 1,
            frames: Some(96_000),
        },
    )
    .unwrap_err();
    edit(
        &mut parts,
        PartEdit::CutLength {
            part: 10,
            cut: 1,
            frames: Some(9_600),
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::CutShape {
            part: 10,
            cut: 1,
            shape: XShape::EqualGain,
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    let (a, b) = (level_of(&pieces, 1, 22_000), level_of(&pieces, 2, 22_000));
    assert!((a + b - 1.0).abs() < 1e-9, "equal gain sums to one");
    assert!(
        b > 0.0,
        "a 200 ms cut crossfade reaches 100 ms before the cut"
    );
    valid(&parts);
}

#[test]
fn crossfades_shorten_to_fit_neighbouring_cuts_and_the_part_edges() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, None)])]);
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [100, 300],
            take: 2,
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    // Cuts 200 frames apart; each half shortens to 50 frames (a quarter of the section)
    // and to the 100 frames before the part's start.
    assert_eq!(level_of(&pieces, 3, 49), 0.0);
    assert!(level_of(&pieces, 3, 51) > 0.0);
    assert_eq!(level_of(&pieces, 3, 160), 1.0);
}

#[test]
fn flatten_plays_exactly_what_the_comp_played_and_deletes_no_file() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, None)])]);
    {
        let takes = parts.tracks.get_mut(&TRACK).unwrap()[0]
            .takes
            .as_mut()
            .unwrap();
        takes.takes[1].slip = 333;
        takes.takes[2].regions[0].fade_out = Fade::new(2_000, Curve::SCurve);
    }
    parts.tracks.get_mut(&TRACK).unwrap()[0].fade_in = Fade::new(700, Curve::Concave);
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [10_007, 20_000],
            take: 1,
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [30_000, 60_000],
            take: 2,
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::TakeGain {
            track: TRACK,
            take: 1,
            gain: -60,
        },
    )
    .unwrap();
    let comp = paint(&parts, TRACK);
    let media = parts.media.len();
    edit(&mut parts, PartEdit::Flatten { track: TRACK }).unwrap();
    let flat = paint(&parts, TRACK);
    assert!(parts.tracks[&TRACK].iter().all(|p| p.takes.is_none()));
    assert!(parts.tracks[&TRACK].len() >= 3);
    for frame in (0..48_000).step_by(7) {
        let (a, b) = (render(&comp, frame), render(&flat, frame));
        assert!((a - b).abs() < 1e-9, "frame {frame}: comp {a}, flat {b}");
    }
    assert_eq!(parts.media.len(), media);
    valid(&parts);
}

#[test]
fn use_whole_take_slip_take_gain_and_solo_play_as_set() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, None)])]);
    edit(
        &mut parts,
        PartEdit::UseWholeTake {
            track: TRACK,
            take: 2,
        },
    )
    .unwrap();
    assert!(
        edit(
            &mut parts,
            PartEdit::UseWholeTake {
                track: TRACK,
                take: 2
            }
        )
        .is_err()
    );
    edit(
        &mut parts,
        PartEdit::Slip {
            part: 10,
            take: 2,
            frames: 1_000,
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::TakeGain {
            track: TRACK,
            take: 2,
            gain: -60,
        },
    )
    .unwrap();
    let pieces = paint(&parts, TRACK);
    assert_eq!(level_of(&pieces, 3, 500), 0.0, "slid past the file's start");
    let piece = pieces.iter().find(|p| p.media == 3).unwrap();
    assert_eq!((piece.start, piece.offset), (1_000, 0));
    assert!((piece.gain - fade::db_gain(-60)).abs() < 1e-12);
    let solo = parts.paint(
        TRACK,
        &Ticks,
        Paint {
            solo: Some(0),
            ..Paint::plain(48_000)
        },
    );
    assert_eq!(level_of(&solo, 1, 20_000), 1.0);
    assert_eq!(level_of(&solo, 3, 20_000), 0.0);
    edit(
        &mut parts,
        PartEdit::TakeGain {
            track: TRACK,
            take: 2,
            gain: 0,
        },
    )
    .unwrap();
    assert!(parts.take_gains.is_empty(), "0 dB gains are not stored");
}

#[test]
fn take_groups_comp_together_and_unlink() {
    let mut parts = project(vec![
        (TRACK, vec![takes_part(10, Some(500))]),
        (OTHER, vec![takes_part(20, Some(500))]),
    ]);
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [1_000, 2_000],
            take: 1,
        },
    )
    .unwrap();
    let sections = |parts: &AudioParts, track| {
        parts.tracks[&track][0]
            .takes
            .as_ref()
            .unwrap()
            .sections
            .clone()
    };
    assert_eq!(sections(&parts, TRACK), sections(&parts, OTHER));
    edit(
        &mut parts,
        PartEdit::MoveCut {
            part: 20,
            cut: 1,
            frame: 1_500,
        },
    )
    .unwrap();
    assert_eq!(
        sections(&parts, TRACK)[1].start,
        1_500,
        "a cut moves on all members"
    );
    assert_eq!(parts.group_tracks(TRACK), BTreeSet::from([TRACK, OTHER]));
    edit(&mut parts, PartEdit::Unlink { parts: vec![10] }).unwrap();
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [0, 48_000],
            take: 2,
        },
    )
    .unwrap();
    assert_ne!(sections(&parts, TRACK), sections(&parts, OTHER));
    // Moving one member out of alignment unlinks it.
    let mut parts = project(vec![
        (TRACK, vec![takes_part(10, Some(500))]),
        (OTHER, vec![takes_part(20, Some(500))]),
    ]);
    edit(
        &mut parts,
        PartEdit::Move {
            parts: vec![20],
            ticks: 10,
            track: None,
        },
    )
    .unwrap();
    assert_eq!(parts.tracks[&OTHER][0].group(), None);
    assert_eq!(parts.tracks[&TRACK][0].group(), Some(500));
}

#[test]
fn deleting_takes_down_to_one_leaves_an_ordinary_part_and_shifts_gains() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, None)])]);
    edit(
        &mut parts,
        PartEdit::TakeGain {
            track: TRACK,
            take: 2,
            gain: 30,
        },
    )
    .unwrap();
    edit(
        &mut parts,
        PartEdit::DeleteTake {
            track: TRACK,
            take: 0,
        },
    )
    .unwrap();
    assert_eq!(parts.take_gains[&TRACK], vec![0, 30]);
    assert_eq!(parts.tracks[&TRACK][0].take_count(), 2);
    edit(
        &mut parts,
        PartEdit::DeleteTake {
            track: TRACK,
            take: 0,
        },
    )
    .unwrap();
    let list = &parts.tracks[&TRACK];
    assert_eq!(list.len(), 1);
    assert!(list[0].takes.is_none());
    assert_eq!((list[0].media, list[0].frames), (3, 48_000));
    assert_eq!(
        list[0].gain, 30,
        "the last take keeps its gain as the part's"
    );
    assert!(parts.take_gains.is_empty());
    valid(&parts);
}

#[test]
fn takes_round_trip_through_json() {
    let mut parts = project(vec![(TRACK, vec![takes_part(10, Some(500))])]);
    parts.comp_crossfade = 25;
    edit(
        &mut parts,
        PartEdit::Comp {
            track: TRACK,
            range: [1_000, 2_000],
            take: 1,
        },
    )
    .unwrap();
    let json = serde_json::to_string(&parts).unwrap();
    let back: AudioParts = serde_json::from_str(&json).unwrap();
    assert_eq!(back, parts);
    let plain: AudioParts = serde_json::from_str(r#"{"media":[],"tracks":{}}"#).unwrap();
    assert_eq!(plain.comp_crossfade, 10);
}
