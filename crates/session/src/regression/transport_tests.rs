//! T20 regression scenarios (transport): loop playback (M13), tempo-map playback (M14), a
//! fader gesture across Play (M33) and a long synthetic take (M56).
//!
//! Every scenario drives real session actions and the device-free manual engine with audio
//! tracks over synthetic media, so no plugin worker or native bridge is involved. Media and
//! input carry a per-frame code, so each output or take frame names exactly which source frame
//! it plays; expected PCM is built analytically from the tempo map and the engine's published
//! playback contract.
use super::*;
use clef_engine::transport::SampleMap;
use clef_model::{
    mixer::{Control, Target},
    project::{AudioTrack, ChannelFormat, Monitor, Track},
    timeline::{Tempo, Timeline},
};
use clef_plugin_host::protocol::BLOCK;

/// 24-bit integer stored at media frame `frame` (left; the right channel is its negation).
/// Below 2^22 so a 24-bit write and an `i32 / 2^23` read both round-trip exactly.
fn media_code(frame: u64) -> i32 {
    ((frame + 1) << 4) as i32
}

fn media_frame(frame: u64) -> Frame {
    let value = media_code(frame) as f32 / 8_388_608.0;
    [value, -value]
}

const AUDIO_TRACK: u64 = 1;

/// A saved package with one stereo audio track playing `frames` of coded media at `start`.
fn audio_fixture(
    harness: &mut Harness,
    rate: u32,
    timeline: Timeline,
    frames: u64,
    start: u64,
) -> PathBuf {
    let mut project = Project {
        timeline,
        ..Project::default()
    };
    project.tracks.push(Track {
        id: AUDIO_TRACK,
        name: "Audio".into(),
        plugin: None,
        colour: None,
        instrument_bypassed: false,
        instrument_offline: false,
        midi_input: Default::default(),
        record_mode: Default::default(),
        kind: TrackKind::Audio(AudioTrack {
            format: ChannelFormat::Stereo,
            ..Default::default()
        }),
        output: None,
        sends: vec![],
        mix: Default::default(),
        automation: Default::default(),
        inserts: vec![],
        take_lanes: Default::default(),
        state: Default::default(),
    });
    let parts = Arc::make_mut(&mut project.audio_parts);
    parts.media.push(clef_model::audio::Media {
        id: 2,
        file: "Coded.wav".into(),
        channels: 2,
        rate,
        frames,
    });
    parts.tracks.insert(
        AUDIO_TRACK,
        vec![clef_model::audio::AudioPart {
            id: 3,
            media: 2,
            start,
            offset: 0,
            frames,
            ..Default::default()
        }],
    );
    project.next_id = 4;
    let path = harness.root().join(format!("Transport-{rate}.clef"));
    project.save_package(&path, false, None).unwrap();
    let mut wav = hound::WavWriter::create(
        path.join(project::PACKAGE_AUDIO).join("Coded.wav"),
        hound::WavSpec {
            channels: 2,
            sample_rate: rate,
            bits_per_sample: 24,
            sample_format: hound::SampleFormat::Int,
        },
    )
    .unwrap();
    for frame in 0..frames {
        wav.write_sample(media_code(frame)).unwrap();
        wav.write_sample(-media_code(frame)).unwrap();
    }
    wav.finalize().unwrap();
    harness.apply(Action::Open(path.clone())).unwrap();
    path
}

fn played(harness: &Harness) -> u64 {
    harness
        .session
        .engine
        .as_ref()
        .unwrap()
        .clock
        .played
        .load(Ordering::Acquire)
}

/// Frames between the callback that receives Play and the first transport frame while audio
/// is scheduled: the render-ahead lead (four blocks for the harness's 128-frame buffer), the
/// graph latency and two blocks of margin, as `Mix::fill` passes it to the transport's
/// `begin_device_callback`.
fn play_hold(harness: &Harness) -> u64 {
    let latency = harness
        .session
        .engine
        .as_ref()
        .unwrap()
        .clock
        .latency
        .load(Ordering::Acquire);
    4 * BLOCK as u64 + u64::from(latency) + 2 * BLOCK as u64
}

/// Advance `total` frames with a repeating partition pattern.
fn advance_by(harness: &mut Harness, partitions: &[usize], total: usize) -> Vec<Frame> {
    let mut audio = Vec::with_capacity(total);
    for &count in partitions.iter().cycle() {
        if audio.len() == total {
            break;
        }
        audio.extend(harness.advance(count.min(total - audio.len())).unwrap());
    }
    audio
}

/// The engine's playback contract for one pass: device frame `start` plays transport frame
/// `origin`; a loop range wraps the transport from `right` back to `left` (sample frames).
struct Pass {
    start: u64,
    origin: u64,
    range: Option<[u64; 2]>,
}

impl Pass {
    fn begin(harness: &Harness, map: &SampleMap, tick: u64) -> Self {
        let timeline = &harness.snapshot().project.timeline;
        let range = timeline
            .looping
            .then(|| timeline.loop_range.map(|t| map.sample_at(t)));
        let mut origin = map.sample_at(tick);
        if let Some([left, right]) = range
            && !(left..right).contains(&origin)
        {
            origin = left;
        }
        Self {
            start: played(harness) + play_hold(harness),
            origin,
            range,
        }
    }

    /// Transport frame heard at `device`, `None` before playback starts.
    fn transport_frame(&self, device: u64) -> Option<u64> {
        let frame = self.origin + device.checked_sub(self.start)?;
        Some(match self.range {
            Some([left, right]) if self.origin < right && frame >= right => {
                left + (frame - right) % (right - left)
            }
            _ => frame,
        })
    }

    /// Transport frame the transport stands at after device frame `device` has played.
    fn position(&self, device: u64) -> u64 {
        if device <= self.start {
            self.origin
        } else {
            self.transport_frame(device).unwrap()
        }
    }

    /// Expected output for device frames `from..from + count`, given the part's first song
    /// frame and length.
    fn expected(&self, from: u64, count: usize, part: [u64; 2], gain: f32) -> Vec<Frame> {
        (from..from + count as u64)
            .map(|device| match self.transport_frame(device) {
                Some(song) if (part[0]..part[0] + part[1]).contains(&song) => {
                    media_frame(song - part[0]).map(|s| s * gain)
                }
                _ => [0.0; 2],
            })
            .collect()
    }
}

fn decode(frame: Frame) -> Option<u64> {
    let code = (frame[0] * 8_388_608.0) as i64;
    (code > 0).then(|| (code >> 4) as u64 - 1)
}

fn transport(harness: &mut Harness, action: TransportAction) {
    harness.apply(Action::Transport(action)).unwrap();
}

/// A transport edit followed by one callback, so the transport acknowledges it before the
/// next command (the session refuses commands while the transport is pending).
fn transport_edit(harness: &mut Harness, action: TransportAction) {
    transport(harness, action);
    harness.advance(BLOCK).unwrap();
    assert!(!harness.snapshot().transport.pending);
}

fn seek(harness: &mut Harness, target: usize) {
    let version = harness.snapshot().edit_history.version;
    harness
        .apply(Action::SeekHistory { version, target })
        .unwrap();
    // A seek that restores the tempo map republishes the transport settings.
    harness.advance(BLOCK).unwrap();
    assert!(!harness.snapshot().transport.pending);
}

const PARTITIONS: [&[usize]; 3] = [&[128], &[73], &[1, 127, 300, 61, 997, 5, 256]];

/// M13 (T05): loop locators set through session actions wrap playback at exactly the loop
/// end sample, pass after pass, for fixed and uneven partitions at both rates.
#[test]
fn loop_playback_wraps_at_the_exact_loop_end_sample_across_passes() {
    // Odd ticks so neither locator falls on a whole sample at either rate.
    let loop_ticks = [101, 389];
    for rate in [44100, 48000] {
        for partitions in PARTITIONS {
            for start_tick in [0, 250] {
                let label = format!("{rate} Hz, partitions {partitions:?}, start {start_tick}");
                let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
                let media = u64::from(rate);
                audio_fixture(&mut harness, rate, Timeline::default(), media, 0);
                harness.start(rate).unwrap();
                let cursor = harness.snapshot().edit_history.cursor;
                transport_edit(&mut harness, TransportAction::SetLoopRange(loop_ticks));
                transport_edit(&mut harness, TransportAction::ToggleLoop);
                assert_eq!(harness.snapshot().project.timeline.loop_range, loop_ticks);
                assert!(harness.snapshot().project.timeline.looping);
                assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
                transport_edit(&mut harness, TransportAction::Locate(start_tick));

                let map = SampleMap::new(&harness.snapshot().project.timeline, rate).unwrap();
                let [left, right] = loop_ticks.map(|t| map.sample_at(t));
                let pass = Pass::begin(&harness, &map, start_tick);
                let from = played(&harness);
                transport(&mut harness, TransportAction::Play);
                // Four complete passes after the first (possibly partial) one: five wraps.
                let total =
                    (pass.start - from + (right - pass.origin) + 4 * (right - left)) as usize + 37;
                let mut audio = Vec::with_capacity(total);
                for &count in partitions.iter().cycle() {
                    if audio.len() == total {
                        break;
                    }
                    audio.extend(harness.advance(count.min(total - audio.len())).unwrap());
                    let now = played(&harness);
                    let view = harness.snapshot().transport;
                    assert_eq!(view.phase, TransportPhase::Playing, "{label}");
                    assert_eq!(
                        view.tick,
                        map.tick_at(pass.position(now)),
                        "{label}: transport tick after device frame {now}"
                    );
                }
                compare_pcm(&pass.expected(from, total, [0, media], 1.0), &audio)
                    .unwrap_or_else(|e| panic!("{label}: {e}"));

                // Restate the oracle as wrap points: the source jumps from the last frame
                // before the loop end straight to the loop start, with no other jump.
                let decoded: Vec<_> = audio.iter().map(|f| decode(*f)).collect();
                let mut wraps = Vec::new();
                for (index, pair) in decoded.windows(2).enumerate() {
                    if let [Some(a), Some(b)] = *pair
                        && b != a + 1
                    {
                        assert_eq!((a, b), (right - 1, left), "{label}: jump at {index}");
                        wraps.push(from + index as u64 + 1);
                    }
                }
                let first_wrap = pass.start + (right - pass.origin);
                let expected: Vec<_> = (0..5).map(|n| first_wrap + n * (right - left)).collect();
                assert_eq!(wraps, expected, "{label}: device frames of the loop wraps");
                assert_eq!(decoded[(pass.start - from) as usize], Some(pass.origin));
                harness.stop().unwrap();
            }
        }
    }
}

/// M14 (T05): a tempo change edited through the session moves later content to the sample
/// implied by the edited map, live on a running engine; undo and redo move it back and forth.
#[test]
fn content_after_an_edited_tempo_change_lands_on_the_tempo_map_sample() {
    // 300 BPM 2/4: one bar is 1920 ticks (0.4 s).
    let base = Timeline {
        changes: vec![Tempo {
            bar: 1,
            bpm: 300,
            beats: 2,
            unit: 4,
        }],
        ..Timeline::default()
    };
    let change = Tempo {
        bar: 2,
        bpm: 400,
        beats: 3,
        unit: 8,
    };
    let media = 3000;
    for rate in [44100, 48000] {
        for partitions in PARTITIONS {
            let label = format!("{rate} Hz, partitions {partitions:?}");
            let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
            // Bar 3 plus 37 ticks of the edited map (bar 2 is 3/8: 1440 ticks).
            let onset = 1920 + 1440 + 37;
            audio_fixture(&mut harness, rate, base.clone(), media, onset);
            harness.start(rate).unwrap();
            let render = |harness: &mut Harness, stage: &str| {
                let timeline = harness.snapshot().project.timeline.clone();
                let map = SampleMap::new(&timeline, rate).unwrap();
                transport_edit(harness, TransportAction::Locate(0));
                let pass = Pass::begin(harness, &map, 0);
                let from = played(harness);
                transport(harness, TransportAction::Play);
                let song = map.sample_at(onset);
                let total = (pass.start - from + song + 500) as usize;
                let audio = advance_by(harness, partitions, total);
                transport_edit(harness, TransportAction::Stop);
                // Let the rendered-ahead lead play out before the next pass.
                advance_by(harness, &[128], 2048);
                compare_pcm(&pass.expected(from, total, [song, media], 1.0), &audio)
                    .unwrap_or_else(|e| panic!("{label}, {stage}: {e}"));
                let onset_at = audio.iter().position(|f| *f != [0.0; 2]).unwrap() as u64;
                assert_eq!(
                    from + onset_at,
                    pass.start + song,
                    "{label}, {stage}: onset device frame"
                );
                song
            };

            let before = render(&mut harness, "baseline");
            let cursor = harness.snapshot().edit_history.cursor;
            transport_edit(&mut harness, TransportAction::SetTempo(change));
            assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
            assert_eq!(
                harness.snapshot().project.timeline.changes,
                vec![base.changes[0], change]
            );
            let edited = render(&mut harness, "edited tempo");
            // Analytic onsets: 3397 ticks at 300 BPM; or 1920 at 300, then 1440 + 37 at 400.
            let seconds = |ticks: u64, bpm: u64| (ticks * 60, bpm * 960);
            let at = |parts: &[(u64, u64)]| {
                let exact: f64 = parts.iter().map(|&(n, d)| n as f64 / d as f64).sum();
                (exact * f64::from(rate)).round() as u64
            };
            assert_eq!(before, at(&[seconds(onset, 300)]), "{label}: baseline");
            assert_eq!(
                edited,
                at(&[seconds(1920, 300), seconds(1477, 400)]),
                "{label}: edited"
            );
            assert_ne!(before, edited);

            seek(&mut harness, cursor);
            assert_eq!(harness.snapshot().project.timeline.changes, base.changes);
            assert_eq!(render(&mut harness, "undo"), before);
            seek(&mut harness, cursor + 1);
            assert_eq!(render(&mut harness, "redo"), edited);
            harness.stop().unwrap();
        }
    }
}

/// M33 (T37): a fader gesture that starts before Play keeps previewing through Play and its
/// updates, commits its final value as exactly one undo step, and the audio follows each stage.
#[test]
fn fader_gesture_survives_play_and_commits_one_undo_step() {
    for rate in [44100, 48000] {
        for partitions in PARTITIONS {
            let label = format!("{rate} Hz, partitions {partitions:?}");
            let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
            let media = 4 * u64::from(rate);
            audio_fixture(&mut harness, rate, Timeline::default(), media, 0);
            harness.start(rate).unwrap();
            let epoch = harness.snapshot().project_epoch;
            let fader = |value| MixChange {
                epoch,
                target: Target::Track(AUDIO_TRACK),
                control: Control::Fader,
                value,
            };
            let level = |harness: &Harness| {
                harness
                    .snapshot()
                    .project
                    .tracks
                    .iter()
                    .find(|track| track.id == AUDIO_TRACK)
                    .unwrap()
                    .mix
                    .level
                    .fader
            };
            let original = level(&harness);
            assert_eq!(original, 0);
            let cursor = harness.snapshot().edit_history.cursor;
            let map = SampleMap::new(&harness.snapshot().project.timeline, rate).unwrap();
            let ramp = u64::from(rate / 200);
            let from = played(&harness);
            // (device frame of the change, fader value) in the order they reach the engine.
            let mut stages = vec![(from, original)];
            let mut audio = Vec::new();

            // The gesture begins while stopped: silence (the fader's lowest value).
            harness
                .apply(Action::PreviewMix(Some(fader(-601))))
                .unwrap();
            stages.push((played(&harness), -601));
            audio.extend(advance_by(&mut harness, partitions, 300));
            let pass = Pass::begin(&harness, &map, 0);
            transport(&mut harness, TransportAction::Play);
            audio.extend(advance_by(&mut harness, partitions, 3000));
            assert_eq!(harness.snapshot().transport.phase, TransportPhase::Playing);
            // A preview reaches the engine only; the project keeps its value until commit.
            assert_eq!(level(&harness), original, "{label}: preview is transient");
            assert_eq!(harness.snapshot().edit_history.cursor, cursor);
            assert!(!harness.snapshot().dirty, "{label}: preview is not an edit");
            for (value, frames) in [(60, 2500), (-123, 1700)] {
                harness
                    .apply(Action::PreviewMix(Some(fader(value))))
                    .unwrap();
                stages.push((played(&harness), value));
                audio.extend(advance_by(&mut harness, partitions, frames));
                assert_eq!(harness.snapshot().edit_history.cursor, cursor);
            }
            harness.apply(Action::CommitMix(fader(-123))).unwrap();
            assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
            assert_eq!(level(&harness), -123);
            audio.extend(advance_by(&mut harness, partitions, 1500));

            // Oracle: the unity pass scaled by the stage gain; inside a gain ramp only bounds.
            let unity = pass.expected(from, audio.len(), [0, media], 1.0);
            let gain = |value: i16| {
                if value == -601 {
                    0.0
                } else {
                    10.0_f32.powf(f32::from(value) / 200.0)
                }
            };
            for (index, (actual, source)) in audio.iter().zip(&unity).enumerate() {
                let device = from + index as u64;
                let stage = stages.iter().rposition(|(at, _)| *at <= device).unwrap();
                let now = source.map(|s| s * gain(stages[stage].1));
                let (at, _) = stages[stage];
                if stage > 0 && device < at + ramp - 1 {
                    let old = source.map(|s| s * gain(stages[stage - 1].1));
                    for channel in 0..2 {
                        let (low, high) = if old[channel] < now[channel] {
                            (old[channel], now[channel])
                        } else {
                            (now[channel], old[channel])
                        };
                        assert!(
                            (low..=high).contains(&actual[channel]),
                            "{label}: ramp frame {device} channel {channel}: {} outside {low}..={high}",
                            actual[channel]
                        );
                    }
                } else {
                    assert_eq!(
                        *actual, now,
                        "{label}: device frame {device}, stage {stage} (fader {}), source {source:?}",
                        stages[stage].1
                    );
                }
            }
            assert!(
                audio[(pass.start - from) as usize..]
                    .iter()
                    .take(1000)
                    .all(|f| *f == [0.0; 2]),
                "{label}: silent preview survives Play"
            );

            // History is available once stopped. Undo restores the value before the gesture,
            // not an intermediate preview; redo restores the committed value.
            transport_edit(&mut harness, TransportAction::Stop);
            advance_by(&mut harness, &[128], 2048);
            for (target, value, stage) in [(cursor, original, "undo"), (cursor + 1, -123, "redo")] {
                seek(&mut harness, target);
                assert_eq!(level(&harness), value, "{label}: {stage}");
                transport_edit(&mut harness, TransportAction::Locate(0));
                let pass = Pass::begin(&harness, &map, 0);
                let from = played(&harness);
                transport(&mut harness, TransportAction::Play);
                let total = (pass.start - from) as usize + 2000;
                let audio = advance_by(&mut harness, partitions, total);
                transport_edit(&mut harness, TransportAction::Stop);
                advance_by(&mut harness, &[128], 2048);
                compare_pcm(&pass.expected(from, total, [0, media], gain(value)), &audio)
                    .unwrap_or_else(|e| panic!("{label}, {stage}: {e}"));
            }
            harness.stop().unwrap();
        }
    }
}

/// Synthetic input frame `n`: left counts within a 2^20-frame period, right counts periods,
/// so every frame of a long take is unique and both values round-trip a 24-bit write.
const PERIOD: u64 = 1 << 20;

fn input_frame(n: u64) -> [f32; 2] {
    [
        ((n % PERIOD + 1) << 1) as f32 / 8_388_608.0,
        -(((n / PERIOD + 1) << 4) as f32) / 8_388_608.0,
    ]
}

fn input_index(left: i32, right: i32) -> Option<u64> {
    if left <= 0 || right >= 0 || left % 2 != 0 || right % 16 != 0 {
        return None;
    }
    Some(((-right >> 4) as u64 - 1) * PERIOD + (left >> 1) as u64 - 1)
}

/// Publishes synthetic input with its own cadence: chunk sizes and output partitions share no
/// period, so the input's lead over the output callbacks wanders instead of staying fixed.
struct Feeder {
    source: clef_engine::input::Synthetic,
    written: u64,
    step: usize,
}

impl Feeder {
    const CHUNKS: [u64; 5] = [3997, 4801, 811, 6553, 401];
    const OUTPUTS: [usize; 7] = [8192, 73, 6000, 333, 7500, 128, 4700];
    /// Above the largest output partition, so the live input path never underruns.
    const MIN_LEAD: u64 = 8192;

    fn run(&mut self, harness: &mut Harness, frames: u64, mut after: impl FnMut(&Harness, u64)) {
        let end = played(harness) + frames;
        while played(harness) < end {
            while self.written < played(harness) + Self::MIN_LEAD {
                let count = Self::CHUNKS[self.step % Self::CHUNKS.len()];
                let data: Vec<f32> = (self.written..self.written + count)
                    .flat_map(input_frame)
                    .collect();
                self.source.write(&data).unwrap();
                self.written += count;
                self.step += 1;
            }
            let count = Self::OUTPUTS[self.step % Self::OUTPUTS.len()];
            harness
                .advance(count.min((end - played(harness)) as usize))
                .unwrap();
            self.step += 1;
            after(harness, self.written);
        }
    }
}

/// M56 (T14.5): a long take recorded while the synthetic input is published with its own
/// uneven cadence and a wandering lead over the output callbacks keeps every input frame
/// exactly once, in order, at the alignment the engine's input offset defines (R21).
///
/// The synthetic source runs on the output clock. The separate-device drift corrector
/// (`clef_engine::input::Drift`, a rubato resampler behind a physical input stream) has no
/// device-free entry point, so true clock drift is not modeled here.
#[test]
fn long_take_with_uneven_input_cadence_keeps_every_frame_once_and_aligned() {
    let rate = 48000;
    // 1.92 M frames: crosses the 2^20-frame code period and laps the 4 s input history
    // about ten times, while staying near five seconds in a debug build.
    let seconds = 40;
    let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
    harness.apply(Action::New).unwrap();
    harness
        .apply(Action::AddAudioTracks {
            count: 1,
            name: "Long".into(),
            format: ChannelFormat::Stereo,
            next_free: false,
        })
        .unwrap();
    let track = harness.snapshot().project.tracks[0].id;
    harness
        .apply(Action::SetAudioTrack(
            track,
            AudioTrack {
                format: ChannelFormat::Stereo,
                input: Some(0),
                monitor: Monitor::Off,
            },
        ))
        .unwrap();
    let path = harness.root().join("Long take.clef");
    harness
        .apply(Action::Save {
            path: path.clone(),
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    harness.start(rate).unwrap();
    let mut feeder = Feeder {
        source: harness.synthetic_input(2).unwrap(),
        written: 0,
        step: 0,
    };
    feeder.run(&mut harness, 4096, |_, _| {});
    harness.apply(Action::ArmAudio(track, true)).unwrap();
    feeder.run(&mut harness, 1000, |_, _| {});
    let cursor = harness.snapshot().edit_history.cursor;
    transport(&mut harness, TransportAction::Record);
    // The take captured this offset inside Record; no callback has run since.
    let offset = harness
        .session
        .engine
        .as_ref()
        .unwrap()
        .input_offset()
        .unwrap();
    let mut window = None;
    // Pace the device-free clock to the writer like a device would: never let the take lag
    // more than one second behind the published input (the history keeps two readable).
    feeder.run(
        &mut harness,
        seconds * u64::from(rate),
        |harness, written| {
            let engine = harness.session.engine.as_ref().unwrap();
            let Some(record) = engine.record_window_and_end().0 else {
                return;
            };
            window.get_or_insert(record);
            let start = (record.start as i64 - offset) as u64;
            let deadline = Instant::now() + Duration::from_secs(10);
            loop {
                let consumed = start
                    + harness
                        .session
                        .audio_recording
                        .as_ref()
                        .unwrap()
                        .written_for_regression();
                if written.saturating_sub(consumed) <= u64::from(rate) {
                    break;
                }
                assert!(
                    Instant::now() < deadline,
                    "take writer stalled at input frame {consumed}"
                );
                std::thread::sleep(Duration::from_millis(1));
            }
        },
    );
    transport(&mut harness, TransportAction::Stop);
    feeder.run(&mut harness, 4096, |_, _| {});
    let (_, end) = harness
        .session
        .engine
        .as_ref()
        .unwrap()
        .record_window_and_end();
    harness
        .wait(Duration::from_secs(20), |s| !s.recording)
        .unwrap();
    let window = window.expect("record window published");
    assert_eq!(window.origin, 0, "recording starts at the song start");
    let expected_frames = end - window.start;
    let first_input = (window.start as i64 - offset) as u64;
    assert!(
        expected_frames > (seconds - 1) * u64::from(rate),
        "take spans the long run: {expected_frames}"
    );

    assert_eq!(harness.snapshot().edit_history.cursor, cursor + 1);
    let parts = harness.snapshot().project.audio_parts.clone();
    assert_eq!(parts.media.len(), 1);
    let media = &parts.media[0];
    assert_eq!(media.frames, expected_frames, "take length");
    assert_eq!(media.rate, rate);
    let part = &parts.tracks[&track][0];
    let map = SampleMap::new(&harness.snapshot().project.timeline, rate).unwrap();
    assert_eq!(part.start_frame(&map), 0, "take placed at the record start");
    assert_eq!(part.frames, expected_frames);
    let mut wav =
        hound::WavReader::open(path.join(project::PACKAGE_AUDIO).join(&media.file)).unwrap();
    assert_eq!(u64::from(wav.duration()), expected_frames);
    let samples: Vec<i32> = wav.samples::<i32>().map(|s| s.unwrap()).collect();
    for (k, frame) in samples.as_chunks::<2>().0.iter().enumerate() {
        let expected = first_input + k as u64;
        assert_eq!(
            input_index(frame[0], frame[1]),
            Some(expected),
            "take frame {k} (song frame {k}): raw {frame:?}, expected input frame {expected}"
        );
    }
    harness.stop().unwrap();
}
