//! M4: steps and oracles shared by the recording, comping and recovery scenarios.
//!
//! The driver's synthetic input captures, for every output frame `q`, a seeded 22-bit value
//! that names `q` and the input channel (`synth::input_value`). The click marks what was heard:
//! a click starts on the output frame where its beat plays. A take is started with Record,
//! rendered until the first click of the recorded downbeat (after the count-in) is heard at
//! frame `q0`, and the input heard at `q` belongs at the song position heard at `q`
//! (T14 R21 with no device latency). The oracle derives that position from `q0` and the
//! timeline, independently of the engine's record window.
use super::steps::{epoch, track};
use crate::{
    instance::Instance,
    synth,
    wav::{Frame, Result},
};
use clef_model::{
    audio::AudioParts,
    mixer::{Control, Target},
    project::{AudioTrack, ChannelFormat, Monitor, PACKAGE_AUDIO},
    timeline::{QUARTER, Tempo},
};
use clef_session::{Action, MixChange, PartGrid, TransportAction};
use serde::{Deserialize, Serialize};
use std::path::PathBuf;

pub const RATE: u32 = 48_000;
pub const BUFFER: u32 = 512;
/// The recording scenarios run at 240 BPM in 4/4, so a bar is one second at 48 kHz.
pub const BPM: u16 = 240;
pub const BEAT_FRAMES: u64 = 12_000;
pub const BAR_FRAMES: u64 = 4 * BEAT_FRAMES;
pub const BAR_TICKS: u64 = 4 * QUARTER;
/// Frames rendered after a Stop, so the transport acknowledges it and the take ends.
const STOP_TAIL: usize = 4_096;
/// Rendering chunk while waiting for the recorded downbeat's click.
const SEARCH_CHUNK: usize = BUFFER as usize;
/// The longest a take may take to reach its downbeat (count-in and the engine's hold).
const MAX_SEARCH: usize = 6 * RATE as usize;

/// The tick where (one-based) bar `bar` starts.
pub fn bar(bar: u64) -> u64 {
    (bar - 1) * BAR_TICKS
}

/// The song frame of `tick` at 240 BPM and 48 kHz (12.5 frames per tick).
pub fn frame_of(tick: u64) -> u64 {
    tick * BEAT_FRAMES / QUARTER
}

/// The tick of song frame `frame`, when it falls on a tick exactly.
pub fn tick_of(frame: u64) -> Option<u64> {
    (frame * QUARTER)
        .is_multiple_of(BEAT_FRAMES)
        .then(|| frame * QUARTER / BEAT_FRAMES)
}

/// Apply a transport action and let the engine acknowledge it, as the device's next
/// callbacks would.
pub fn transport(instance: &mut Instance, label: &str, action: TransportAction) -> Result<()> {
    instance.apply(label, Action::Transport(action))?;
    if instance.session.engine_waiting().is_some() && !instance.session.view.recording {
        instance.idle_until_ready()?;
    }
    Ok(())
}

/// 240 BPM 4/4 and the click on.
pub fn timeline(instance: &mut Instance) -> Result<()> {
    transport(
        instance,
        "tempo 240 BPM",
        TransportAction::SetTempo(Tempo {
            bar: 1,
            bpm: BPM,
            beats: 4,
            unit: 4,
        }),
    )?;
    if !instance.session.view.project.timeline.click {
        transport(instance, "click on", TransportAction::ToggleClick)?;
    }
    Ok(())
}

/// Add `count` mono audio tracks named `name`; returns their IDs.
pub fn add_mono_tracks(instance: &mut Instance, name: &str, count: usize) -> Result<Vec<u64>> {
    instance.apply(
        &format!("add {count} mono audio tracks {name}"),
        Action::AddAudioTracks {
            count,
            name: name.into(),
            format: ChannelFormat::Mono,
            next_free: false,
        },
    )?;
    let tracks = &instance.session.view.project.tracks;
    Ok(tracks[tracks.len() - count..]
        .iter()
        .map(|track| track.id)
        .collect())
}

/// Route input `channel` to the mono audio track `id`, with monitoring off.
pub fn set_input(instance: &mut Instance, id: u64, channel: u16) -> Result<()> {
    instance.apply(
        &format!("track {id}: input {channel}, monitor off"),
        Action::SetAudioTrack(
            id,
            AudioTrack {
                format: ChannelFormat::Mono,
                input: Some(channel),
                monitor: Monitor::Off,
            },
        ),
    )
}

pub fn set_mute(instance: &mut Instance, id: u64, mute: bool) -> Result<()> {
    let change = MixChange {
        epoch: epoch(instance),
        target: Target::Track(id),
        control: Control::Mute,
        value: i16::from(mute),
    };
    instance.apply(
        &format!("{} track {id}", if mute { "mute" } else { "unmute" }),
        Action::CommitMix(change),
    )
}

pub fn arm_audio(instance: &mut Instance, id: u64, armed: bool) -> Result<()> {
    instance.apply(
        &format!("{} audio track {id}", if armed { "arm" } else { "disarm" }),
        Action::ArmAudio(id, armed),
    )
}

/// Silent frames that must precede a click start. A click's waveform can cross zero on a
/// single sample; clicks are a beat (12 000 frames) apart and 480 frames long.
const CLICK_GAP: usize = 1_000;

/// Frames where a click starts: nonzero output (left channel) after at least `CLICK_GAP`
/// silent frames, or after silence since the first frame.
pub fn onsets(frames: &[Frame]) -> Vec<usize> {
    let mut found = Vec::new();
    let mut silent = usize::MAX / 2;
    for (index, frame) in frames.iter().enumerate() {
        if frame[0] == 0.0 {
            silent += 1;
        } else {
            if silent >= CLICK_GAP.min(index) {
                found.push(index);
            }
            silent = 0;
        }
    }
    found
}

/// What was heard during a take: song frame `s0` (the record start) at output frame `q0`,
/// then linearly, wrapping over the loop range when the take loops.
#[derive(Clone, Copy, Debug, Serialize, Deserialize)]
pub struct Heard {
    pub q0: u64,
    pub s0: u64,
    pub looped: Option<[u64; 2]>,
}

impl Heard {
    /// The pass and song frame heard at output frame `q`.
    pub fn song(&self, q: u64) -> Option<(u64, u64)> {
        let frame = self.s0 + q.checked_sub(self.q0)?;
        match self.looped {
            Some([left, right]) if self.s0 < right && frame >= right => {
                let length = right - left;
                Some((
                    1 + (frame - right) / length,
                    left + (frame - right) % length,
                ))
            }
            _ => Some((0, frame)),
        }
    }

    /// The output frame where song frame `song` of pass `pass` is heard.
    pub fn output(&self, pass: u64, song: u64) -> u64 {
        match self.looped {
            Some([left, right]) if pass > 0 => {
                self.q0 + (right - self.s0) + (pass - 1) * (right - left) + (song - left)
            }
            _ => self.q0 + song - self.s0,
        }
    }
}

/// What a take schedules once its downbeat is known: MIDI at absolute output frames and the
/// output frame where Stop is applied.
pub struct Plan {
    pub midi: Vec<(u64, [u8; 3])>,
    pub stop: u64,
}

#[derive(Debug, Serialize)]
pub struct Run {
    pub heard: Heard,
    /// The driver position of the first rendered frame after Record.
    pub start: u64,
    pub stop: u64,
    /// Output frames (absolute) where clicks started.
    pub clicks: Vec<u64>,
}

/// How a take starts: from `tick`, after `count_in` clicks, over the loop range if any.
/// `pre` schedules MIDI at frames after Record (relative to its first rendered frame), before
/// the downbeat is known: during the engine's hold or the count-in.
pub struct Start<'a> {
    pub tick: u64,
    pub count_in: usize,
    pub looped: Option<[u64; 2]>,
    pub pre: &'a [(u64, [u8; 3])],
}

/// Record: locate, Record, render until the click of the recorded downbeat (the first click
/// after the count-in clicks), schedule `plan`, render to its Stop and wait until the take is
/// committed. Render lengths do not depend on the partition, so the take's input is the same
/// for every partition.
pub fn record(
    instance: &mut Instance,
    partition: &[usize],
    take: Start<'_>,
    plan: impl FnOnce(&Heard) -> Plan,
) -> Result<Run> {
    record_inputs(instance, partition, take, |heard| {
        let plan = plan(heard);
        InputPlan {
            midi: plan
                .midi
                .into_iter()
                .map(|(frame, bytes)| (0, frame, bytes))
                .collect(),
            stop: plan.stop,
        }
    })
}

/// T53: what a take schedules from several synthetic MIDI inputs: `(input, frame, bytes)`
/// at absolute output frames, and the output frame where Stop is applied.
pub struct InputPlan {
    pub midi: Vec<(u8, u64, [u8; 3])>,
    pub stop: u64,
}

/// T53: [`record`] with MIDI from several synthetic inputs.
pub fn record_inputs(
    instance: &mut Instance,
    partition: &[usize],
    take: Start<'_>,
    plan: impl FnOnce(&Heard) -> InputPlan,
) -> Result<Run> {
    let Begun {
        start,
        heard,
        mut output,
    } = begin(instance, partition, take)?;
    let plan = plan(&heard);
    instance.schedule_midi_from(&plan.midi)?;
    let position = instance.position()?;
    let stop_at = plan
        .stop
        .checked_sub(position)
        .ok_or("the Stop is before the rendered position")? as usize;
    let cue = crate::instance::Cue::new(stop_at, "stop", |_| {
        Action::Transport(TransportAction::Stop)
    });
    output.extend(
        instance
            .render_with(
                partition,
                (stop_at + STOP_TAIL).next_multiple_of(BUFFER as usize),
                vec![cue],
            )?
            .frames,
    );
    instance.idle_until_ready()?;
    instance.wait_recording_done()?;
    Ok(Run {
        heard,
        start,
        stop: plan.stop,
        clicks: onsets(&output)
            .into_iter()
            .map(|index| start + index as u64)
            .collect(),
    })
}

/// A take that is recording: its first rendered frame, what is heard, and the output so far.
pub struct Begun {
    pub start: u64,
    pub heard: Heard,
    pub output: Vec<Frame>,
}

/// Locate, Record, and render until the click of the recorded downbeat (the first click after
/// the count-in clicks) is heard. Render lengths do not depend on the partition.
pub fn begin(instance: &mut Instance, partition: &[usize], take: Start<'_>) -> Result<Begun> {
    let Start {
        tick,
        count_in,
        looped,
        pre,
    } = take;
    transport(instance, "locate", TransportAction::Locate(tick))?;
    instance.idle_until_ready()?;
    transport(instance, "record", TransportAction::Record)?;
    if instance.session.engine_waiting() == Some("deferred Play") {
        return Err("Record was deferred although every load had finished".into());
    }
    if !instance.session.view.recording {
        return Err(format!("Record did not start: {}", instance.session.view.message).into());
    }
    let start = instance.position()?;
    let pre: Vec<_> = pre
        .iter()
        .map(|&(offset, bytes)| (start + offset, bytes))
        .collect();
    instance.schedule_midi(&pre)?;
    let mut output = Vec::new();
    let q0 = loop {
        if let Some(&onset) = onsets(&output).get(count_in) {
            break start + onset as u64;
        }
        if output.len() >= MAX_SEARCH {
            return Err(format!(
                "no click of the recorded downbeat within {MAX_SEARCH} frames (found {} clicks)",
                onsets(&output).len()
            )
            .into());
        }
        output.extend(instance.render(partition, SEARCH_CHUNK)?.frames);
    };
    let heard = Heard {
        q0,
        s0: frame_of(tick),
        looped: looped.map(|[left, right]| [frame_of(left), frame_of(right)]),
    };
    Ok(Begun {
        start,
        heard,
        output,
    })
}

/// The history must have grown by exactly one entry labelled `label`.
pub fn expect_one_step(instance: &Instance, before: usize, label: &str) -> Result<()> {
    let history = &instance.session.view.edit_history;
    if history.labels.len() != before + 1
        || history.cursor != before + 1
        || history.labels.last().copied() != Some(label)
    {
        return Err(format!(
            "expected one history step {label:?} after {before} entries, found cursor {} of {:?}",
            history.cursor, history.labels
        )
        .into());
    }
    Ok(())
}

/// Where a recorded media file plays: a part or a take region of a part.
#[derive(Clone, Debug, PartialEq, Eq, Serialize)]
pub struct Placement {
    pub part: u64,
    /// The take index, for a region of a part with takes.
    pub take: Option<usize>,
    pub song: u64,
    pub offset: u64,
    pub frames: u64,
    pub muted: bool,
}

/// One media file a take wrote, checked against the synthetic input.
#[derive(Debug, Serialize)]
pub struct Recorded {
    pub media: u64,
    pub file: String,
    pub track: u64,
    pub channel: usize,
    pub frames: u64,
    /// The output frame whose input is the file's first frame.
    pub first_heard: u64,
    pub placements: Vec<Placement>,
}

pub fn package_audio(instance: &Instance) -> Result<PathBuf> {
    Ok(instance
        .session
        .view
        .media_package()
        .ok_or("the project has no package")?
        .join(PACKAGE_AUDIO))
}

/// Read a 24-bit integer WAV: channels, rate and samples.
pub fn read_pcm24(path: &std::path::Path) -> Result<(u16, u32, Vec<i32>)> {
    let mut reader = hound::WavReader::open(path)?;
    let spec = reader.spec();
    if spec.bits_per_sample != 24 || spec.sample_format != hound::SampleFormat::Int {
        return Err(format!("{} is not 24-bit integer PCM: {spec:?}", path.display()).into());
    }
    let samples = reader
        .samples::<i32>()
        .collect::<std::result::Result<_, _>>()?;
    Ok((spec.channels, spec.sample_rate, samples))
}

/// Every place `media` plays in `parts`, as song frames on the grid.
pub fn placements(parts: &AudioParts, media: u64, grid: &PartGrid) -> Vec<(u64, Placement)> {
    let mut found = Vec::new();
    for (track, list) in &parts.tracks {
        for part in list {
            match &part.takes {
                None if part.media == media => found.push((
                    *track,
                    Placement {
                        part: part.id,
                        take: None,
                        song: part.start_frame(grid),
                        offset: part.offset,
                        frames: part.frames,
                        muted: part.muted,
                    },
                )),
                None => {}
                Some(takes) => {
                    let base = part.content_base(grid);
                    for (index, take) in takes.takes.iter().enumerate() {
                        for region in take.regions.iter().filter(|r| r.media == media) {
                            let song = base + i128::from(region.at) + i128::from(take.slip);
                            found.push((
                                *track,
                                Placement {
                                    part: part.id,
                                    take: Some(index),
                                    song: u64::try_from(song).unwrap_or(u64::MAX),
                                    offset: region.offset,
                                    frames: region.frames,
                                    muted: part.muted,
                                },
                            ));
                        }
                    }
                }
            }
        }
    }
    found
}

/// The media files added since `before`, each checked bit for bit against the synthetic input
/// of its track's input channel and placed where its input was heard (`heard`). Placements
/// are where the take put each file, before any later edit.
pub fn recorded(
    instance: &Instance,
    seed: u64,
    before: &AudioParts,
    heard: &Heard,
) -> Result<Vec<Recorded>> {
    let view = &instance.session.view;
    let project = &view.project;
    let grid = PartGrid::new(&project.timeline, RATE)?;
    let folder = package_audio(instance)?;
    let mut result = Vec::new();
    for media in &project.audio_parts.media {
        if before.media.iter().any(|old| old.id == media.id) {
            continue;
        }
        let placed = placements(&project.audio_parts, media.id, &grid);
        let track = placed
            .first()
            .map(|(track, _)| *track)
            .ok_or_else(|| format!("media {} ({}) plays nowhere", media.id, media.file))?;
        if placed.iter().any(|(other, _)| *other != track) {
            return Err(format!("media {} plays on several tracks", media.id).into());
        }
        let channel = match track_input(project, track)? {
            (ChannelFormat::Mono, channel) => channel,
            (format, _) => return Err(format!("track {track} is {format:?}, not mono").into()),
        };
        let path = folder.join(&media.file);
        let (channels, rate, samples) = read_pcm24(&path)?;
        if channels != 1 || rate != RATE || samples.len() as u64 != media.frames {
            return Err(format!(
                "{}: {channels} channels at {rate} Hz, {} frames; the project says 1 channel at \
                 {RATE} Hz, {} frames",
                media.file,
                samples.len(),
                media.frames
            )
            .into());
        }
        let first = *samples
            .first()
            .ok_or_else(|| format!("{} is empty", media.file))?;
        let first_heard = synth::input_frame(seed, channel, first);
        if let Some(index) = (0..samples.len())
            .find(|&f| samples[f] != synth::input_value(seed, channel, first_heard + f as u64))
        {
            return Err(format!(
                "{}: frame {index} is {} (heard at {}), expected the input heard at {}",
                media.file,
                samples[index],
                synth::input_frame(seed, channel, samples[index]),
                first_heard + index as u64
            )
            .into());
        }
        let mut list = Vec::new();
        for (_, placement) in placed {
            let q = first_heard + placement.offset;
            let expected = heard.song(q);
            let matches = expected.is_some_and(|(_, song)| song == placement.song);
            if !matches {
                return Err(format!(
                    "{}: media frame {} (heard at output frame {q}) plays at song frame {}; it \
                     was heard at {expected:?} (pass, song frame); {heard:?}; {:?}",
                    media.file,
                    placement.offset,
                    placement.song,
                    synth::input_frame(seed, channel, samples[samples.len() - 1])
                )
                .into());
            }
            list.push(placement);
        }
        result.push(Recorded {
            media: media.id,
            file: media.file.clone(),
            track,
            channel,
            frames: media.frames,
            first_heard,
            placements: list,
        });
    }
    result.sort_by_key(|recorded| (recorded.track, recorded.media));
    Ok(result)
}

fn track_input(project: &clef_model::project::Project, id: u64) -> Result<(ChannelFormat, usize)> {
    let audio = track(project, id)?
        .kind
        .audio()
        .ok_or_else(|| format!("track {id} is not an audio track"))?;
    let channel = audio
        .input
        .ok_or_else(|| format!("track {id} has no input"))?;
    Ok((audio.format, usize::from(channel)))
}

/// Clicks must start at the downbeat and at each further bar start heard during the take
/// (before Stop), as the timeline places them.
pub fn expect_bar_clicks(run: &Run, bars: &[(u64, u64)]) -> Result<()> {
    for &(pass, song) in bars {
        let q = run.heard.output(pass, song);
        if q < run.stop && !run.clicks.contains(&q) {
            return Err(format!(
                "no click at output frame {q} (pass {pass}, song frame {song}); clicks at {:?}",
                run.clicks
            )
            .into());
        }
    }
    Ok(())
}

/// The MIDI message at the song tick heard at output frame `q`, when it is exact.
pub fn expected_tick(heard: &Heard, q: u64) -> Result<u64> {
    let (_, song) = heard.song(q).ok_or("before the downbeat")?;
    tick_of(song).ok_or_else(|| format!("song frame {song} is not on a tick").into())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn heard_positions_wrap_over_the_loop() {
        let heard = Heard {
            q0: 1_000,
            s0: 100,
            looped: Some([100, 200]),
        };
        assert_eq!(heard.song(999), None);
        assert_eq!(heard.song(1_000), Some((0, 100)));
        assert_eq!(heard.song(1_099), Some((0, 199)));
        assert_eq!(heard.song(1_100), Some((1, 100)));
        assert_eq!(heard.song(1_250), Some((2, 150)));
        assert_eq!(heard.output(2, 150), 1_250);
        let linear = Heard {
            looped: None,
            ..heard
        };
        assert_eq!(linear.song(1_250), Some((0, 350)));
        assert_eq!(linear.output(0, 350), 1_250);
    }

    #[test]
    fn clicks_start_after_silence() {
        let mut frames = vec![[0.0; 2]; 3_000];
        frames[1] = [0.1; 2];
        frames[2] = [0.2; 2];
        frames[4] = [0.3; 2]; // a zero crossing inside the click
        frames[2_000] = [0.1; 2];
        assert_eq!(onsets(&frames), [1, 2_000]);
        assert_eq!(tick_of(25), Some(2));
        assert_eq!(tick_of(13), None);
        assert_eq!(frame_of(bar(2)), BAR_FRAMES);
    }
}
