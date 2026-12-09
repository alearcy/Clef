//! T20 regression scenarios (media): M57 (T14.6) import of every supported format with part
//! edits and undo, and M58 (T14.7) missing media, relink inside `Audio/` and rate conversion.
//!
//! Everything runs through `Session::apply` and the manual engine; no device is opened.
use super::*;
use clef_model::audio::PartEdit;
use std::{
    collections::{BTreeMap, BTreeSet},
    fs,
};

/// The 120 BPM default grid at 960 ticks per quarter: 25 frames per tick at 48 kHz.
const TICKS_PER_SECOND: u64 = 1920;
/// Transport preparation before song frame 0 in the dry graph (512 lead + two 128 packets).
const LEAD: usize = 768;
/// Frames of every synthetic source at 48 kHz.
const SOURCE_FRAMES: usize = 9600;

fn fixtures() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../../fixtures/t20/media")
}

/// The lossless pattern of `fixtures/t20/media/make_sources.py`: nonzero only inside
/// [480, 4000) and [5600, 9120), so part edges at frames 0, 4800 and 9600 sit in silence
/// wider than the 5 ms anti-click ramp.
fn pattern(frame: usize, seed: usize) -> [i16; 2] {
    if (480..4000).contains(&frame) || (5600..9120).contains(&frame) {
        let left = ((frame * 37 + seed * 101) % 2001) as i16 - 1000;
        let right = -(((frame * 53 + seed * 211) % 1601) as i16 - 800);
        [left, right]
    } else {
        [0, 0]
    }
}

/// A 1 kHz tone at 8192/32768 over [start, end) with opposite channel polarity.
fn tone(frame: usize, rate: u32, start: usize, end: usize) -> [f64; 2] {
    if (start..end).contains(&frame) {
        let value = 0.25 * (std::f64::consts::TAU * 1000.0 * frame as f64 / f64::from(rate)).sin();
        [value, -value]
    } else {
        [0.0; 2]
    }
}

fn write_wav16(path: &Path, rate: u32, frames: usize, sample: impl Fn(usize) -> [i16; 2]) {
    let mut wav = hound::WavWriter::create(
        path,
        hound::WavSpec {
            channels: 2,
            sample_rate: rate,
            bits_per_sample: 16,
            sample_format: hound::SampleFormat::Int,
        },
    )
    .unwrap();
    for frame in 0..frames {
        for value in sample(frame) {
            wav.write_sample(value).unwrap();
        }
    }
    wav.finalize().unwrap();
}

/// A package media file as integer PCM24 frames, with its rate.
fn read_pcm24(path: &Path) -> (u32, Vec<[i32; 2]>) {
    let mut reader =
        hound::WavReader::open(path).unwrap_or_else(|error| panic!("{}: {error}", path.display()));
    let spec = reader.spec();
    assert_eq!(
        (spec.channels, spec.bits_per_sample, spec.sample_format),
        (2, 24, hound::SampleFormat::Int),
        "{} is the project's stereo PCM24",
        path.display()
    );
    let samples: Vec<i32> = reader.samples::<i32>().map(|s| s.unwrap()).collect();
    (spec.sample_rate, samples.as_chunks::<2>().0.to_vec())
}

fn as_frames(pcm: &[[i32; 2]]) -> Vec<Frame> {
    pcm.iter()
        .map(|[l, r]| [*l as f32 / 8_388_608.0, *r as f32 / 8_388_608.0])
        .collect()
}

/// The first frame where `actual` differs from `expected`, with its neighbors.
fn compare_ints(label: &str, expected: &[[i32; 2]], actual: &[[i32; 2]]) {
    assert_eq!(expected.len(), actual.len(), "{label}: frame count");
    if let Some(index) = expected.iter().zip(actual).position(|(a, b)| a != b) {
        let range = index.saturating_sub(2)..(index + 3).min(expected.len());
        panic!(
            "{label}: sample mismatch at frame {index}; frames {range:?}: expected {:?}, actual {:?}",
            &expected[range.clone()],
            &actual[range.clone()]
        );
    }
}

/// Add `media[range]` to `pcm` from song frame `at` (after the transport lead).
fn place(pcm: &mut [Frame], media: &[Frame], range: std::ops::Range<usize>, at: usize) {
    for (index, frame) in media[range].iter().enumerate() {
        let out = &mut pcm[LEAD + at + index];
        out[0] += frame[0];
        out[1] += frame[1];
    }
}

fn save_as(harness: &mut Harness, path: &Path) {
    harness
        .apply(Action::Save {
            path: path.to_owned(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
}

/// Save the open package in place, as File > Save does.
fn save(harness: &mut Harness) -> PathBuf {
    let path = harness.snapshot().path.clone().unwrap();
    harness
        .apply(Action::Save {
            path: path.clone(),
            replace: true,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    path
}

fn wait_for_import(harness: &mut Harness) {
    harness
        .wait(Duration::from_secs(30), |view| view.import.is_none())
        .unwrap();
}

fn seek(harness: &mut Harness, target: usize) {
    let version = harness.snapshot().edit_history.version;
    harness
        .apply(Action::SeekHistory { version, target })
        .unwrap();
    assert_eq!(harness.snapshot().edit_history.cursor, target);
}

fn render(harness: &mut Harness, rate: u32, frames: usize) -> Vec<Frame> {
    harness.start(rate).unwrap();
    harness
        .apply(Action::Transport(TransportAction::Play))
        .unwrap();
    let mut pcm = Vec::new();
    while pcm.len() < frames {
        pcm.extend(harness.advance(73.min(frames - pcm.len())).unwrap());
    }
    harness.stop().unwrap();
    pcm
}

/// The media of the open project by file name, with the track and part playing it.
fn media_named(harness: &Harness, file: &str) -> (clef_model::audio::Media, u64, Vec<u64>) {
    let parts = &harness.snapshot().project.audio_parts;
    let media = parts
        .media
        .iter()
        .find(|media| media.file == file)
        .unwrap_or_else(|| panic!("no media {file}: {:?}", parts.media))
        .clone();
    let (track, list) = parts
        .tracks
        .iter()
        .find(|(_, list)| list.iter().any(|part| part.media == media.id))
        .unwrap();
    let ids = list.iter().map(|part| part.id).collect();
    (media, *track, ids)
}

/// Assert that the whole-frame lag in [-4, 4] with the smallest worst-case error over
/// `window` (both channels) is `lag`, and that this error is at most `bound`. A one-frame
/// shift of the 1 kHz, 0.25 tone costs 0.5 * sin(pi * 1000 / rate): 0.0327 at 48 kHz and
/// 0.0356 at 44.1 kHz, so every bound below rejects a gain, polarity or alignment error.
fn assert_tone(
    label: &str,
    source: &[[f64; 2]],
    decoded: &[Frame],
    window: std::ops::Range<usize>,
    lag: isize,
    bound: f64,
) {
    let (best, error) = best_alignment(source, decoded, window, 4);
    assert!(
        best == lag && error <= bound,
        "{label}: best lag {best} (expected {lag}), worst error {error} (bound {bound})"
    );
}

fn best_alignment(
    source: &[[f64; 2]],
    decoded: &[Frame],
    window: std::ops::Range<usize>,
    max: isize,
) -> (isize, f64) {
    let error_at = |lag: isize| {
        window
            .clone()
            .map(|frame| {
                let index = frame as isize + lag;
                let actual = usize::try_from(index)
                    .ok()
                    .and_then(|index| decoded.get(index))
                    .copied()
                    .unwrap_or([0.0; 2]);
                (0..2)
                    .map(|c| (f64::from(actual[c]) - source[frame][c]).abs())
                    .fold(0.0, f64::max)
            })
            .fold(0.0, f64::max)
    };
    (-max..=max)
        .map(|lag| (lag, error_at(lag)))
        .min_by(|a, b| a.1.total_cmp(&b.1))
        .unwrap()
}

fn edited_next_id(states: &[Project]) -> u64 {
    states.last().unwrap().next_id
}

/// M57 (T14.6): WAV, AIFF, FLAC and MP3 imported in one action, edited with move, trim,
/// split, duplicate and mute, each step undone and redone, then saved, reopened and rendered.
#[test]
fn import_of_every_format_edits_parts_with_undo_and_renders_exact_media() {
    let mut harness = Harness::new("unused-without-plugins".into()).unwrap();
    // Establish the 48 kHz device rate through the session's own preparation path.
    harness.start(48_000).unwrap();
    harness.stop().unwrap();
    harness.apply(Action::New).unwrap();
    let package = harness.root().join("Import.clef");
    save_as(&mut harness, &package);

    let sources = harness.root().join("Sources");
    fs::create_dir(&sources).unwrap();
    let wav = sources.join("Wav pattern.wav");
    write_wav16(&wav, 48_000, SOURCE_FRAMES, |frame| pattern(frame, 0));
    let mut files = vec![wav];
    for name in ["Aiff pattern.aif", "Flac pattern.flac", "Mp3 tone.mp3"] {
        fs::copy(fixtures().join(name), sources.join(name)).unwrap();
        files.push(sources.join(name));
    }
    let empty = harness.snapshot().project.clone();
    let cursor = harness.snapshot().edit_history.cursor;
    harness
        .apply(Action::ImportAudio {
            files,
            track: None,
            at: 0,
        })
        .unwrap();
    wait_for_import(&mut harness);
    let report = harness.snapshot().import_report.clone().unwrap();
    assert_eq!(
        (report.imported, report.refused.as_slice()),
        (4, &[][..]),
        "{}",
        harness.snapshot().message
    );
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(
        harness.snapshot().edit_history.labels[cursor],
        "Import Audio"
    );
    let names: Vec<_> = harness
        .snapshot()
        .project
        .tracks
        .iter()
        .map(|track| (track.name.as_str(), track.is_audio()))
        .collect();
    assert_eq!(
        names,
        [
            ("Wav pattern", true),
            ("Aiff pattern", true),
            ("Flac pattern", true),
            ("Mp3 tone", true)
        ]
    );

    // Lossless formats decode to the exact source samples: 16-bit s becomes 256 * s in the
    // project's PCM24 (s / 32768 written at 8388607 rounds to 256 * s for |s| < 16384).
    let audio = package.join(project::PACKAGE_AUDIO);
    let mut decoded = BTreeMap::new();
    for (seed, file) in ["Wav pattern.wav", "Aiff pattern.wav", "Flac pattern.wav"]
        .into_iter()
        .enumerate()
    {
        let (media, _, _) = media_named(&harness, file);
        assert_eq!(
            (media.channels, media.rate, media.frames),
            (2, 48_000, SOURCE_FRAMES as u64),
            "{file}"
        );
        let (rate, pcm) = read_pcm24(&audio.join(file));
        assert_eq!(rate, 48_000, "{file}");
        let expected: Vec<[i32; 2]> = (0..SOURCE_FRAMES)
            .map(|frame| pattern(frame, seed).map(|s| i32::from(s) * 256))
            .collect();
        compare_ints(file, &expected, &pcm);
        decoded.insert(file, as_frames(&pcm));
    }

    // MP3 is lossy: LAME 4.0 at 192 kbit/s (see fixtures/t20/README.md). Gapless decoding
    // keeps the exact source length and alignment. The fixed fixture's measured worst error
    // is 0.0077 (2026-12-09); the 0.01 bound (-40 dBFS, 4% of the tone) stays below the
    // 0.0327 of a one-frame shift.
    let (mp3, _, _) = media_named(&harness, "Mp3 tone.wav");
    let (rate, pcm) = read_pcm24(&audio.join("Mp3 tone.wav"));
    assert_eq!(rate, 48_000);
    assert_eq!(
        (mp3.channels, mp3.rate, mp3.frames),
        (2, 48_000, SOURCE_FRAMES as u64)
    );
    assert_eq!(mp3.frames, pcm.len() as u64);
    let mp3_pcm = as_frames(&pcm);
    let source: Vec<_> = (0..SOURCE_FRAMES)
        .map(|frame| tone(frame, 48_000, 2400, 7200))
        .collect();
    assert_tone("Mp3 tone", &source, &mp3_pcm, 0..SOURCE_FRAMES, 0, 0.01);
    // Silent edges keep the anti-click ramps out of the exact render oracle below.
    assert!(
        mp3_pcm[..240]
            .iter()
            .chain(&mp3_pcm[mp3_pcm.len() - 240..])
            .all(|frame| *frame == [0.0; 2]),
        "decoded MP3 edges are silent"
    );
    decoded.insert("Mp3 tone.wav", mp3_pcm);

    let imported = harness.snapshot().project.clone();
    let render_frames = LEAD + 2400 + SOURCE_FRAMES + 512;
    let mut expected = vec![[0.0; 2]; render_frames];
    for media in decoded.values() {
        place(&mut expected, media, 0..media.len(), 0);
    }
    compare_pcm(&expected, &render(&mut harness, 48_000, render_frames)).expect("imported mix");
    let imported_pcm = expected;

    // Edits as T14 check 6 lists them; every one is one history step.
    let (_, _, wav_parts) = media_named(&harness, "Wav pattern.wav");
    let (_, aiff_track, aiff_parts) = media_named(&harness, "Aiff pattern.wav");
    let (_, flac_track, flac_parts) = media_named(&harness, "Flac pattern.wav");
    let tick = |frames: u64| frames * TICKS_PER_SECOND / 48_000;
    let edits = [
        PartEdit::Move {
            parts: wav_parts.clone(),
            ticks: tick(2400) as i64,
            track: None,
        },
        PartEdit::Trim {
            part: aiff_parts[0],
            left: false,
            tick: tick(4800),
        },
        PartEdit::Duplicate {
            parts: aiff_parts.clone(),
        },
        PartEdit::Split {
            parts: flac_parts.clone(),
            tick: tick(4800),
        },
    ];
    let mut states = vec![imported.clone()];
    for edit in edits {
        harness.apply(Action::EditAudioParts(edit.clone())).unwrap();
        assert_eq!(
            harness.snapshot().edit_history.cursor,
            cursor + 1 + states.len(),
            "{edit:?} is one step"
        );
        states.push(harness.snapshot().project.clone());
    }
    let flac_split = harness
        .snapshot()
        .project
        .audio_parts
        .parts(flac_track)
        .to_vec();
    assert_eq!(
        flac_split
            .iter()
            .map(|part| (part.start, part.offset, part.frames))
            .collect::<Vec<_>>(),
        [(0, 0, 4800), (tick(4800), 4800, 4800)],
        "split FLAC part"
    );
    harness
        .apply(Action::EditAudioParts(PartEdit::Mute {
            parts: vec![flac_split[1].id],
        }))
        .unwrap();
    states.push(harness.snapshot().project.clone());
    let aiff = harness
        .snapshot()
        .project
        .audio_parts
        .parts(aiff_track)
        .to_vec();
    assert_eq!(
        aiff.iter()
            .map(|part| (part.start, part.offset, part.frames))
            .collect::<Vec<_>>(),
        [(0, 0, 4800), (tick(4800), 0, 4800)],
        "trimmed and duplicated AIFF part"
    );

    let mut edited_pcm = vec![[0.0; 2]; render_frames];
    place(
        &mut edited_pcm,
        &decoded["Wav pattern.wav"],
        0..SOURCE_FRAMES,
        2400,
    );
    place(&mut edited_pcm, &decoded["Aiff pattern.wav"], 0..4800, 0);
    place(&mut edited_pcm, &decoded["Aiff pattern.wav"], 0..4800, 4800);
    place(&mut edited_pcm, &decoded["Flac pattern.wav"], 0..4800, 0);
    let mp3_pcm = &decoded["Mp3 tone.wav"];
    place(&mut edited_pcm, mp3_pcm, 0..mp3_pcm.len(), 0);
    compare_pcm(&edited_pcm, &render(&mut harness, 48_000, render_frames)).expect("edited mix");

    // Undo every step back past the import, then redo each one. History restores content
    // but never lowers the ID allocator, so identifiers are not reused after an undo.
    let allocated = edited_next_id(&states);
    let restored = |state: &Project| Project {
        next_id: allocated,
        ..state.clone()
    };
    seek(&mut harness, cursor);
    assert_eq!(
        harness.snapshot().project,
        restored(&empty),
        "undone import"
    );
    compare_pcm(
        &vec![[0.0; 2]; render_frames],
        &render(&mut harness, 48_000, render_frames),
    )
    .expect("undone import is silent");
    for (index, state) in states.iter().enumerate() {
        seek(&mut harness, cursor + 1 + index);
        assert_eq!(
            harness.snapshot().project,
            restored(state),
            "redo to step {index}"
        );
    }
    for (index, state) in states.iter().enumerate().rev() {
        seek(&mut harness, cursor + 1 + index);
        assert_eq!(
            harness.snapshot().project,
            restored(state),
            "undo to step {index}"
        );
    }
    compare_pcm(&imported_pcm, &render(&mut harness, 48_000, render_frames)).expect("undone edits");
    seek(&mut harness, cursor + states.len());
    let edited = harness.snapshot().project.clone();
    assert_eq!(&edited, states.last().unwrap());

    // The edited result survives save and reopen with identical media and audio.
    let path = save(&mut harness);
    harness.apply(Action::Open(path)).unwrap();
    assert_eq!(harness.snapshot().project, edited);
    assert!(harness.snapshot().missing_media.is_empty());
    compare_pcm(&edited_pcm, &render(&mut harness, 48_000, render_frames))
        .expect("reopened edited mix");
}

/// M58 (T14.7): a renamed file inside `Audio/` is missing on reopen, relinks from that
/// folder, and a 44.1 kHz device converts the media (undoable); a 44.1 kHz source is also
/// converted on import into the 48 kHz session.
#[test]
fn missing_media_relinks_inside_audio_folder_and_converts_rate() {
    let mut harness = Harness::new("unused-without-plugins".into()).unwrap();
    harness.start(48_000).unwrap();
    harness.stop().unwrap();
    harness.apply(Action::New).unwrap();
    let package = harness.root().join("Relink.clef");
    save_as(&mut harness, &package);
    let audio = package.join(project::PACKAGE_AUDIO);

    let sources = harness.root().join("Sources");
    fs::create_dir(&sources).unwrap();
    let tone_source = sources.join("Tone.wav");
    write_wav16(&tone_source, 48_000, SOURCE_FRAMES, |frame| {
        tone(frame, 48_000, 2400, 7200).map(|v| (v * 32768.0).round() as i16)
    });
    let slow_source = sources.join("Slow.wav");
    write_wav16(&slow_source, 44_100, 8820, |frame| {
        tone(frame, 44_100, 2205, 6615).map(|v| (v * 32768.0).round() as i16)
    });
    harness
        .apply(Action::ImportAudio {
            files: vec![tone_source, slow_source],
            track: None,
            at: 0,
        })
        .unwrap();
    wait_for_import(&mut harness);
    assert_eq!(
        harness.snapshot().import_report.as_ref().unwrap().imported,
        2
    );
    let (tone_media, tone_track, _) = media_named(&harness, "Tone.wav");
    let (slow_media, _, _) = media_named(&harness, "Slow.wav");
    assert_eq!(
        (tone_media.rate, tone_media.frames),
        (48_000, SOURCE_FRAMES as u64)
    );
    // Import converts the 44.1 kHz source to the 48 kHz device rate.
    let (rate, slow_pcm) = read_pcm24(&audio.join("Slow.wav"));
    assert_eq!((slow_media.rate, rate), (48_000, 48_000));
    assert_eq!(
        slow_media.frames, SOURCE_FRAMES as u64,
        "8820 * 48000 / 44100"
    );
    let slow = as_frames(&slow_pcm);
    let slow_reference: Vec<_> = (0..slow.len())
        .map(|frame| tone(frame, 48_000, 2400, 7200))
        .collect();
    // The FFT converter output trails the ideal 48 kHz tone by a fraction of a frame (best
    // whole-frame lag -1, measured worst error 0.0149 away from the onsets on 2026-12-09).
    // The 44.1 kHz round trip below cancels it to 1.8e-5, so this is a sub-frame phase of
    // the existing converter, not a gain or alignment error.
    assert_tone("Slow import", &slow_reference, &slow, 2600..7000, -1, 0.02);
    let (_, tone_pcm) = read_pcm24(&audio.join("Tone.wav"));
    let tone_frames = as_frames(&tone_pcm);
    save(&mut harness);
    assert!(!harness.snapshot().dirty);
    let saved = harness.snapshot().project.clone();

    let render_frames = LEAD + SOURCE_FRAMES + 512;
    let mut complete = vec![[0.0; 2]; render_frames];
    place(&mut complete, &tone_frames, 0..SOURCE_FRAMES, 0);
    place(&mut complete, &slow, 0..slow.len(), 0);
    compare_pcm(&complete, &render(&mut harness, 48_000, render_frames)).expect("saved mix");

    // T14 check 7: rename the file inside Audio/ behind Clef's back, then reopen.
    let renamed = audio.join("Tone renamed.wav");
    fs::rename(audio.join("Tone.wav"), &renamed).unwrap();
    harness.apply(Action::Open(package.clone())).unwrap();
    assert_eq!(harness.snapshot().project, saved, "the project still opens");
    assert_eq!(
        harness.snapshot().missing_media,
        BTreeSet::from([tone_media.id])
    );
    let mut without_tone = vec![[0.0; 2]; render_frames];
    place(&mut without_tone, &slow, 0..slow.len(), 0);
    compare_pcm(&without_tone, &render(&mut harness, 48_000, render_frames))
        .expect("missing media plays silence");

    // A file of another length is refused and leaves the media missing.
    let short = audio.join("Short.wav");
    write_wav16(&short, 48_000, 4800, |_| [0, 0]);
    let cursor = harness.snapshot().edit_history.cursor;
    assert!(
        harness
            .apply(Action::RelinkMedia(tone_media.id, short))
            .is_err()
    );
    assert!(!audio.join("Tone.wav").exists());
    assert_eq!(
        harness.snapshot().missing_media,
        BTreeSet::from([tone_media.id])
    );

    // Relink from inside the package's Audio/ folder restores the media under its name.
    harness
        .apply(Action::RelinkMedia(tone_media.id, renamed.clone()))
        .unwrap();
    assert!(harness.snapshot().missing_media.is_empty());
    assert_eq!(
        harness.snapshot().project,
        saved,
        "relink is not a model edit"
    );
    assert_eq!(harness.snapshot().edit_history.cursor, cursor);
    let (_, relinked) = read_pcm24(&audio.join("Tone.wav"));
    compare_ints("relinked Tone.wav", &tone_pcm, &relinked);
    assert!(renamed.is_file(), "the relinked source stays");
    assert!(
        harness
            .apply(Action::RelinkMedia(tone_media.id, renamed))
            .unwrap_err()
            .to_string()
            .contains("is not missing")
    );
    compare_pcm(&complete, &render(&mut harness, 48_000, render_frames)).expect("relinked mix");

    // T14 check 7: the device now runs at 44.1 kHz; 48 kHz media play silence there.
    let slow_frames = LEAD + 8820 + 512;
    harness.start(44_100).unwrap();
    assert_eq!(
        harness.snapshot().unavailable_media,
        BTreeSet::from([tone_media.id, slow_media.id])
    );
    harness.stop().unwrap();
    compare_pcm(
        &vec![[0.0; 2]; slow_frames],
        &render(&mut harness, 44_100, slow_frames),
    )
    .expect("media at another rate play silence");

    harness.apply(Action::ConvertMedia).unwrap();
    wait_for_import(&mut harness);
    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    assert_eq!(
        harness.snapshot().edit_history.labels[cursor],
        "Convert Audio"
    );
    let converted = harness.snapshot().project.clone();
    let mut expected = vec![[0.0; 2]; slow_frames];
    // Tone is converted once (48 -> 44.1 kHz: sub-frame phase, measured 0.0178); Slow went
    // 44.1 -> 48 -> 44.1 kHz and returns to its source within 1.8e-5 (16-bit source
    // quantization is 1.5e-5), so its bound is 1e-4.
    for (file, original, bound) in [("Tone", &tone_media, 0.02), ("Slow", &slow_media, 1e-4)] {
        let name = format!("{file} 44.1k.wav");
        let (media, track, _) = media_named(&harness, &name);
        assert_eq!(
            (media.id, media.channels, media.rate, media.frames),
            (original.id, 2, 44_100, 8820),
            "{name}"
        );
        let parts = converted.audio_parts.parts(track);
        assert_eq!(parts.len(), 1);
        assert_eq!(
            (parts[0].start, parts[0].offset, parts[0].frames),
            (0, 0, 8820),
            "{name} part scaled to the new rate"
        );
        assert!(
            audio.join(format!("{file}.wav")).is_file(),
            "the original stays"
        );
        let (rate, pcm) = read_pcm24(&audio.join(&name));
        assert_eq!(rate, 44_100);
        let pcm = as_frames(&pcm);
        let reference: Vec<_> = (0..pcm.len())
            .map(|frame| tone(frame, 44_100, 2205, 6615))
            .collect();
        assert_tone(&name, &reference, &pcm, 2400..6400, 0, bound);
        place(&mut expected, &pcm, 0..parts[0].frames as usize, 0);
    }
    assert_eq!(tone_track, media_named(&harness, "Tone 44.1k.wav").1);
    compare_pcm(&expected, &render(&mut harness, 44_100, slow_frames)).expect("converted mix");

    // Undo restores the 48 kHz media (silent again at 44.1 kHz); redo converts again.
    seek(&mut harness, cursor);
    assert_eq!(harness.snapshot().project, saved, "undone conversion");
    compare_pcm(
        &vec![[0.0; 2]; slow_frames],
        &render(&mut harness, 44_100, slow_frames),
    )
    .expect("undone conversion is silent at 44.1 kHz");
    seek(&mut harness, cursor + 1);
    assert_eq!(harness.snapshot().project, converted, "redone conversion");

    let path = save(&mut harness);
    harness.apply(Action::Open(path)).unwrap();
    assert_eq!(harness.snapshot().project, converted);
    assert!(harness.snapshot().missing_media.is_empty());
    compare_pcm(&expected, &render(&mut harness, 44_100, slow_frames))
        .expect("reopened converted mix");
}
