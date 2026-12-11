//! T14 phase 3: audio-track playback from disk (R25, R26); T27: fades, crossfades and comps.
//!
//! An audio track plays the pieces the model paints (`clef_model::audio::play`): stretches of
//! files with gain ramps, later parts covering earlier ones except across crossfades. The plan
//! splits the song timeline into spans, each with the few pieces that sound there, so a reader
//! thread per track renders and sums them into blocks ahead of the track's broker and hands
//! them over through a bounded ring. The broker never waits: a block that is not ready plays
//! silence and is counted.

use crate::{
    protocol::{BLOCK, Frame, Result},
    recording::Projection,
    transport::SampleMap,
};
use clef_model::{
    audio::{
        AudioParts,
        fade::Ramp,
        play::{Paint, Piece},
    },
    project::ChannelFormat,
};
use rtrb::{Consumer, Producer, RingBuffer};
use std::{
    collections::HashMap,
    path::PathBuf,
    sync::{
        Arc, Mutex,
        atomic::{AtomicBool, AtomicU64, Ordering},
    },
    time::Duration,
};

/// Blocks a reader may render ahead of its broker (about 0.7 s at 48 kHz).
const AHEAD: usize = 256;
/// Frames a reader keeps decoded per open file.
const CACHE: usize = 16_384;

/// A media file an audio track can play.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Source {
    pub path: PathBuf,
    pub channels: u8,
    pub frames: u64,
}

/// One piece of a file on the song's sample timeline, with its gain ramps.
#[derive(Clone, Debug, PartialEq)]
struct Voice {
    start: u64,
    end: u64,
    source: usize,
    offset: u64,
    gain: f64,
    ramps: Vec<Ramp>,
}

impl Voice {
    fn level(&self, frame: u64) -> f32 {
        self.ramps
            .iter()
            .fold(self.gain, |gain, ramp| gain * ramp.gain(frame)) as f32
    }
}

/// Song frames `[start, end)` where the same voices sound: `voices[first..first + count]` of
/// the plan's member list.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Span {
    start: u64,
    end: u64,
    first: usize,
    count: usize,
}

/// What an audio track plays, prepared off the audio threads.
#[derive(Debug, Default, PartialEq)]
pub struct TrackAudio {
    format: ChannelFormat,
    sources: Vec<Source>,
    voices: Vec<Voice>,
    spans: Vec<Span>,
    members: Vec<usize>,
}

/// The audio parts of one audio track, as the session hands them to the engine.
pub struct TrackParts<'a> {
    pub format: ChannelFormat,
    pub parts: &'a AudioParts,
    pub track: u64,
    /// D70 anti-click fades (an application preference).
    pub anti_click: bool,
    /// T27 solo take: the take index the track plays instead of its comp.
    pub solo: Option<usize>,
    /// Resolves a part's media to its file; `None` when it is missing or unavailable (R26,
    /// R31), so its parts play silence.
    pub media: &'a dyn Fn(u64) -> Option<Source>,
    /// T14: the ticks a running recording writes on this track, start and optional end; the
    /// parts under them play nothing until the take is committed.
    pub silence: Option<(u64, Option<u64>)>,
}

/// Cut `[start, end)` out of every voice.
fn cut(voices: &mut Vec<Voice>, start: u64, end: u64) {
    let mut kept = Vec::with_capacity(voices.len() + 2);
    for voice in voices.drain(..) {
        if voice.end <= start || voice.start >= end {
            kept.push(voice);
            continue;
        }
        if voice.start < start {
            kept.push(Voice {
                end: start,
                ..voice.clone()
            });
        }
        if voice.end > end {
            kept.push(Voice {
                offset: voice.offset + (end - voice.start),
                start: end,
                ..voice
            });
        }
    }
    *voices = kept;
}

impl TrackAudio {
    /// Paint the track's parts and index the result by span.
    pub fn new(track: &TrackParts<'_>, map: &SampleMap) -> Self {
        let pieces: Vec<Piece> = track.parts.paint(
            track.track,
            map,
            Paint {
                anti_click: track.anti_click,
                solo: track.solo,
                ..Paint::plain(map.rate())
            },
        );
        let mut sources: Vec<Source> = Vec::new();
        let mut voices: Vec<Voice> = Vec::with_capacity(pieces.len());
        for piece in pieces {
            let Some(media) = track.parts.media(piece.media) else {
                continue;
            };
            let Some(source) = (track.media)(media.id) else {
                continue;
            };
            let index = match sources.iter().position(|known| *known == source) {
                Some(index) => index,
                None => {
                    sources.push(source);
                    sources.len() - 1
                }
            };
            voices.push(Voice {
                start: piece.start,
                end: piece.end,
                source: index,
                offset: piece.offset,
                gain: piece.gain,
                ramps: piece.ramps,
            });
        }
        if let Some((start, end)) = track.silence {
            let end = end.map_or(u64::MAX, |end| map.sample_at(end));
            cut(&mut voices, map.sample_at(start), end);
        }
        voices.retain(|voice| voice.start < voice.end);
        voices.sort_by_key(|voice| (voice.start, voice.end));
        let mut edges: Vec<u64> = voices.iter().flat_map(|v| [v.start, v.end]).collect();
        edges.sort_unstable();
        edges.dedup();
        let mut spans = Vec::new();
        let mut members = Vec::new();
        for edge in edges.windows(2) {
            let first = members.len();
            members.extend(
                voices
                    .iter()
                    .enumerate()
                    .take_while(|(_, v)| v.start <= edge[0])
                    .filter(|(_, v)| v.end > edge[0])
                    .map(|(index, _)| index),
            );
            let count = members.len() - first;
            if count > 0 {
                spans.push(Span {
                    start: edge[0],
                    end: edge[1],
                    first,
                    count,
                });
            }
        }
        Self {
            format: track.format,
            sources,
            voices,
            spans,
            members,
        }
    }

    pub fn is_empty(&self) -> bool {
        self.voices.is_empty()
    }

    /// Render prepared regions into one project-media file without running track processing.
    pub fn bounce(
        &self,
        path: &std::path::Path,
        range: [u64; 2],
        rate: u32,
        cancel: &std::sync::atomic::AtomicBool,
        progress: &std::sync::atomic::AtomicU64,
    ) -> std::result::Result<u8, crate::media::Refusal> {
        use crate::media::{Refusal, write_wav_stream};
        let mut files: Vec<_> = self
            .sources
            .iter()
            .map(|source| File::open(source).ok_or(Refusal::Unreadable))
            .collect::<std::result::Result<_, _>>()?;
        let [start, end] = range;
        if end <= start {
            return Err(Refusal::Unreadable);
        }
        let channels = if self.format == ChannelFormat::Mono {
            1
        } else {
            2
        };
        let frames = (start..end).map(|song| {
            if cancel.load(std::sync::atomic::Ordering::Relaxed) {
                return Err(Refusal::Cancelled);
            }
            if (song - start) % 4096 == 0 {
                progress.store(
                    (song - start) * 1000 / (end - start),
                    std::sync::atomic::Ordering::Relaxed,
                );
            }
            let mut sum = [0.0; 2];
            for &index in self.voices_at(song) {
                let voice = &self.voices[index];
                let offset = voice.offset + song - voice.start;
                let frame = files[voice.source]
                    .checked_frame(offset)
                    .ok_or(Refusal::Unreadable)?;
                let level = voice.level(song);
                sum[0] += frame[0] * level;
                sum[1] += frame[1] * level;
            }
            Ok(if channels == 1 {
                [(sum[0] + sum[1]) * 0.5; 2]
            } else {
                sum
            })
        });
        let samples = frames
            .flat_map(|frame| match frame {
                Ok(frame) => [Some(Ok(frame[0])), (channels == 2).then_some(Ok(frame[1]))],
                Err(error) => [Some(Err(error)), None],
            })
            .flatten();
        write_wav_stream(
            path,
            samples,
            channels,
            rate,
            clef_model::project::BitDepth::Float32,
        )?;
        Ok(channels as u8)
    }

    /// The indices of the voices that sound at song frame `frame`.
    fn voices_at(&self, frame: u64) -> &[usize] {
        let index = self.spans.partition_point(|span| span.end <= frame);
        match self.spans.get(index).filter(|span| span.start <= frame) {
            Some(span) => &self.members[span.first..span.first + span.count],
            None => &[],
        }
    }
}

/// The plans of every audio track, swapped in whole by the session's thread.
#[derive(Default)]
pub struct Plans {
    revision: AtomicU64,
    plans: Mutex<HashMap<u64, Arc<TrackAudio>>>,
}

impl Plans {
    /// Publish new plans; a track whose plan is equal keeps its prepared plan.
    pub fn publish(&self, mut next: HashMap<u64, TrackAudio>) -> bool {
        let mut plans = self.plans.lock().unwrap_or_else(|error| error.into_inner());
        let mut changed = plans.len() != next.len();
        let published = next
            .drain()
            .map(|(id, plan)| match plans.get(&id) {
                Some(current) if **current == plan => (id, current.clone()),
                _ => {
                    changed = true;
                    (id, Arc::new(plan))
                }
            })
            .collect();
        let retired = std::mem::replace(&mut *plans, published);
        drop(plans);
        drop(retired);
        if changed {
            self.revision.fetch_add(1, Ordering::AcqRel);
        }
        changed
    }

    pub fn any(&self) -> bool {
        self.plans
            .lock()
            .unwrap_or_else(|error| error.into_inner())
            .values()
            .any(|plan| !plan.is_empty())
    }

    fn get(&self, id: u64) -> (u64, Option<Arc<TrackAudio>>) {
        let revision = self.revision.load(Ordering::Acquire);
        let plan = self
            .plans
            .lock()
            .unwrap_or_else(|error| error.into_inner())
            .get(&id)
            .cloned();
        (revision, plan)
    }
}

struct Block {
    at: u64,
    generation: u64,
    revision: u64,
    frames: [Frame; BLOCK],
}

/// The broker's end of a track's disk stream.
pub(crate) struct Stream {
    blocks: Consumer<Block>,
    want: Arc<AtomicU64>,
    stop: Arc<AtomicBool>,
    thread: Option<std::thread::JoinHandle<()>>,
    plans: Arc<Plans>,
    /// Whether the track's current plan plays anything; late blocks count only then.
    audible: Arc<AtomicBool>,
    /// Blocks that were not ready when the broker needed them.
    pub late: Arc<AtomicU64>,
    /// The transport generation the broker last got a block for.
    served: Option<u64>,
}

impl Stream {
    /// Start the reader of track `id`.
    pub(crate) fn start(
        id: u64,
        plans: Arc<Plans>,
        timeline: impl Fn() -> Option<Projection> + Send + 'static,
    ) -> Result<Self> {
        let (producer, blocks) = RingBuffer::new(AHEAD);
        let want = Arc::new(AtomicU64::new(u64::MAX));
        let stop = Arc::new(AtomicBool::new(false));
        let audible = Arc::new(AtomicBool::new(false));
        let reader = Reader {
            id,
            plans: plans.clone(),
            timeline: Box::new(timeline),
            want: want.clone(),
            stop: stop.clone(),
            audible: audible.clone(),
            blocks: producer,
            files: HashMap::new(),
        };
        let thread = std::thread::Builder::new()
            .name(format!("clef-disk-{id}"))
            .spawn(move || reader.run())?;
        Ok(Self {
            blocks,
            want,
            stop,
            thread: Some(thread),
            plans,
            audible,
            late: Arc::default(),
            served: None,
        })
    }

    /// Fill `frames` with the track's audio for device position `at` under `projection`.
    /// Never waits: a block that is not ready leaves silence and is counted as late.
    pub(crate) fn take(
        &mut self,
        at: u64,
        projection: Projection,
        frames: &mut [Frame; BLOCK],
    ) -> bool {
        *frames = [[0.0; 2]; BLOCK];
        self.want.store(at, Ordering::Release);
        if projection.limit == 0 {
            // Stopped: nothing plays; drop whatever was rendered ahead.
            while self.blocks.pop().is_ok() {}
            return true;
        }
        let revision = self.plans.revision.load(Ordering::Acquire);
        // The first block after Play or a locate is rendered on demand: the broker (a worker,
        // never the device callback) waits a bounded 3 ms for it instead of playing silence.
        let fresh = self.served != Some(projection.generation);
        let deadline = std::time::Instant::now() + Duration::from_millis(3);
        for _ in 0..AHEAD * 64 {
            let Ok(head) = self.blocks.peek() else {
                if fresh
                    && self.audible.load(Ordering::Acquire)
                    && std::time::Instant::now() < deadline
                {
                    std::thread::yield_now();
                    continue;
                }
                break;
            };
            if head.generation != projection.generation || head.revision != revision || head.at < at
            {
                let _ = self.blocks.pop();
                continue;
            }
            if head.at == at
                && let Ok(block) = self.blocks.pop()
            {
                *frames = block.frames;
                self.want.store(at + BLOCK as u64, Ordering::Release);
                self.served = Some(projection.generation);
                return true;
            }
            break;
        }
        if self.audible.load(Ordering::Acquire) {
            self.late.fetch_add(1, Ordering::Relaxed);
        }
        false
    }

    /// Device-free regression drivers wait on this worker thread, never in the callback.
    pub(crate) fn take_wait(
        &mut self,
        at: u64,
        projection: Projection,
        frames: &mut [Frame; BLOCK],
        timeout: Duration,
    ) -> Result<()> {
        let deadline = std::time::Instant::now() + timeout;
        let late = self.late.load(Ordering::Relaxed);
        loop {
            if self.take(at, projection, frames) {
                self.late.store(late, Ordering::Relaxed);
                return Ok(());
            }
            if std::time::Instant::now() >= deadline {
                return Err(format!("disk readiness timeout at frame {at}").into());
            }
            std::thread::sleep(Duration::from_micros(100));
        }
    }
}

impl Drop for Stream {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Release);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

struct File {
    reader: hound::WavReader<std::io::BufReader<std::fs::File>>,
    channels: usize,
    float: bool,
    scale: f32,
    /// Decoded frames `[start, start + cache.len())` of the file.
    start: u64,
    cache: Vec<Frame>,
}

impl File {
    fn open(source: &Source) -> Option<Self> {
        let reader = hound::WavReader::open(&source.path).ok()?;
        let spec = reader.spec();
        let channels = usize::from(spec.channels);
        if channels != usize::from(source.channels) || !(1..=2).contains(&channels) {
            return None;
        }
        Some(Self {
            reader,
            channels,
            float: spec.sample_format == hound::SampleFormat::Float,
            scale: 1.0 / (1_i64 << (spec.bits_per_sample.clamp(1, 32) - 1)) as f32,
            start: 0,
            cache: Vec::new(),
        })
    }

    /// The frame at `index`, mono files on both sides; silence past the end or on errors.
    fn frame(&mut self, index: u64) -> Frame {
        self.checked_frame(index).unwrap_or([0.0; 2])
    }

    fn checked_frame(&mut self, index: u64) -> Option<Frame> {
        if index < self.start || index >= self.start + self.cache.len() as u64 {
            self.fill(index);
        }
        self.cache
            .get(index.wrapping_sub(self.start) as usize)
            .copied()
    }

    fn fill(&mut self, index: u64) {
        self.cache.clear();
        self.start = index;
        let Ok(position) = u32::try_from(index) else {
            return;
        };
        if self.reader.seek(position).is_err() {
            return;
        }
        let mut frame = [0.0_f32; 2];
        let mut channel = 0;
        let samples = self.channels * CACHE;
        let mut push = |sample: f32, cache: &mut Vec<Frame>| {
            frame[channel] = sample;
            channel += 1;
            if channel == self.channels {
                cache.push(if self.channels == 1 {
                    [frame[0]; 2]
                } else {
                    frame
                });
                channel = 0;
            }
        };
        if self.float {
            for sample in self.reader.samples::<f32>().take(samples) {
                let Ok(sample) = sample else { break };
                push(sample, &mut self.cache);
            }
        } else {
            for sample in self.reader.samples::<i32>().take(samples) {
                let Ok(sample) = sample else { break };
                push(sample as f32 * self.scale, &mut self.cache);
            }
        }
    }
}

struct Reader {
    id: u64,
    plans: Arc<Plans>,
    timeline: Box<dyn Fn() -> Option<Projection> + Send>,
    want: Arc<AtomicU64>,
    stop: Arc<AtomicBool>,
    audible: Arc<AtomicBool>,
    blocks: Producer<Block>,
    files: HashMap<usize, Option<File>>,
}

impl Reader {
    fn run(mut self) {
        let mut revision = u64::MAX;
        let mut plan: Option<Arc<TrackAudio>> = None;
        let mut generation = u64::MAX;
        let mut next: Option<u64> = None;
        while !self.stop.load(Ordering::Acquire) {
            if self.plans.revision.load(Ordering::Acquire) != revision {
                (revision, plan) = self.plans.get(self.id);
                self.audible.store(
                    plan.as_ref().is_some_and(|plan| !plan.is_empty()),
                    Ordering::Release,
                );
                self.files.clear();
                next = None;
            }
            let Some(projection) = (self.timeline)() else {
                std::thread::yield_now();
                continue;
            };
            if projection.generation != generation {
                generation = projection.generation;
                next = None;
            }
            let want = self.want.load(Ordering::Acquire);
            let playing = projection.limit != 0;
            if want == u64::MAX || !playing || plan.is_none() || self.blocks.slots() == 0 {
                std::thread::sleep(Duration::from_millis(1));
                continue;
            }
            let at = match next {
                Some(at) if at >= want => at,
                _ => want,
            };
            if at >= want + (AHEAD * BLOCK) as u64 {
                std::thread::sleep(Duration::from_millis(1));
                continue;
            }
            let mut block = Block {
                at,
                generation,
                revision,
                frames: [[0.0; 2]; BLOCK],
            };
            if let Some(plan) = &plan {
                self.render(plan, projection, &mut block);
            }
            if self.blocks.push(block).is_ok() {
                next = Some(at + BLOCK as u64);
            }
        }
    }

    fn render(&mut self, plan: &TrackAudio, projection: Projection, block: &mut Block) {
        for (offset, frame) in block.frames.iter_mut().enumerate() {
            let Some((_, song)) = projection.position(block.at + offset as u64) else {
                continue;
            };
            let mut sum = [0.0_f32; 2];
            for &key in plan.voices_at(song) {
                let voice = &plan.voices[key];
                let level = voice.level(song);
                if level == 0.0 {
                    continue;
                }
                // Each voice reads through its own cache: two passes of one loop file may
                // sound at once, far apart in the file.
                if self.files.len() >= 32 && !self.files.contains_key(&key) {
                    self.files.clear();
                }
                let file = self
                    .files
                    .entry(key)
                    .or_insert_with(|| File::open(&plan.sources[voice.source]));
                let Some(file) = file else {
                    continue;
                };
                let sample = file.frame(voice.offset + (song - voice.start));
                sum[0] += sample[0] * level;
                sum[1] += sample[1] * level;
            }
            *frame = match plan.format {
                ChannelFormat::Mono => [(sum[0] + sum[1]) * 0.5; 2],
                ChannelFormat::Stereo => sum,
            };
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use clef_model::{audio::AudioPart, timeline::Timeline};

    fn part(id: u64, media: u64, start_frame: u64, frames: u64, muted: bool) -> AudioPart {
        AudioPart {
            id,
            media,
            // At 120 BPM and 48 kHz one tick (960 per quarter) is 25 frames.
            start: start_frame / 25,
            offset: 0,
            frames,
            muted,
            ..AudioPart::default()
        }
    }

    fn plan(parts: &[AudioPart]) -> TrackAudio {
        plan_silenced(parts, None)
    }

    fn audio_parts(parts: &[AudioPart]) -> AudioParts {
        AudioParts {
            media: [1, 2, 3, 9]
                .map(|id| clef_model::audio::Media {
                    id,
                    file: format!("{id}.wav"),
                    channels: 1,
                    rate: 48_000,
                    frames: 1_000_000,
                })
                .into(),
            tracks: [(1, parts.to_vec())].into(),
            ..AudioParts::default()
        }
    }

    fn plan_silenced(parts: &[AudioPart], silence: Option<(u64, Option<u64>)>) -> TrackAudio {
        let resolve = |id: u64| {
            (id != 9).then(|| Source {
                path: PathBuf::from(format!("/{id}.wav")),
                channels: 1,
                frames: 1_000_000,
            })
        };
        let map = SampleMap::new(&Timeline::default(), 48_000).unwrap();
        let parts = audio_parts(parts);
        TrackAudio::new(
            &TrackParts {
                format: ChannelFormat::Mono,
                parts: &parts,
                track: 1,
                anti_click: false,
                solo: None,
                media: &resolve,
                silence,
            },
            &map,
        )
    }

    fn shape(audio: &TrackAudio) -> Vec<(u64, u64, usize, u64)> {
        audio
            .voices
            .iter()
            .map(|v| (v.start, v.end, v.source, v.offset))
            .collect()
    }

    #[test]
    fn later_parts_cover_earlier_ones_and_muted_parts_play_nothing() {
        let audio = plan(&[
            part(1, 1, 0, 1000, false),
            part(2, 2, 500, 200, false),
            part(3, 3, 0, 5000, true),
        ]);
        assert_eq!(
            shape(&audio),
            [(0, 500, 0, 0), (500, 700, 1, 0), (700, 1000, 0, 700)]
        );
    }

    #[test]
    fn a_running_recording_silences_the_parts_it_writes_over() {
        let parts = [part(1, 1, 0, 1000, false), part(2, 2, 2000, 1000, false)];
        let spans = |audio: TrackAudio| -> Vec<_> {
            audio
                .voices
                .iter()
                .map(|s| (s.start, s.end, s.offset))
                .collect()
        };
        // Ticks are 25 frames: punch from frame 250 to 2500.
        assert_eq!(
            spans(plan_silenced(&parts, Some((10, Some(100))))),
            [(0, 250, 0), (2500, 3000, 500)]
        );
        // No punch: from the record position to the end.
        assert_eq!(
            spans(plan_silenced(&parts, Some((20, None)))),
            [(0, 500, 0)]
        );
    }

    #[test]
    fn an_unavailable_part_still_covers_what_is_under_it() {
        let audio = plan(&[part(1, 1, 0, 1000, false), part(2, 9, 250, 500, false)]);
        let spans: Vec<_> = audio.voices.iter().map(|s| (s.start, s.end)).collect();
        assert_eq!(spans, [(0, 250), (750, 1000)]);
        assert!(audio.voices_at(300).is_empty());
    }

    #[test]
    fn a_crossfade_sums_both_parts_with_their_ramps_in_one_span() {
        let mut lower = part(1, 1, 0, 1000, false);
        lower.fade_out = clef_model::audio::Fade::new(200, clef_model::audio::Curve::Linear);
        let mut upper = part(2, 2, 800, 1000, false);
        upper.fade_in = clef_model::audio::Fade::new(200, clef_model::audio::Curve::Linear);
        upper.joint_in = Some(clef_model::audio::Joint {
            shape: clef_model::audio::XShape::EqualGain,
            ..clef_model::audio::Joint::new(200)
        });
        let audio = plan(&[lower, upper]);
        let voices = audio.voices_at(900);
        assert_eq!(voices.len(), 2);
        let sum: f32 = voices
            .iter()
            .map(|index| audio.voices[*index].level(900))
            .sum();
        assert!((sum - 1.0).abs() < 1e-6, "equal gain sums to one");
        assert_eq!(audio.voices_at(500).len(), 1);
        assert_eq!(audio.voices_at(1500).len(), 1);
    }

    #[test]
    fn the_reader_streams_file_frames_at_the_projected_song_position() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-disk").unwrap();
        let path = directory.0.join("Tone.wav");
        let spec = hound::WavSpec {
            channels: 2,
            sample_rate: 48_000,
            bits_per_sample: 32,
            sample_format: hound::SampleFormat::Float,
        };
        let mut writer = hound::WavWriter::create(&path, spec).unwrap();
        for index in 0..4096 {
            writer.write_sample(index as f32 / 8192.0).unwrap();
            writer.write_sample(-(index as f32) / 8192.0).unwrap();
        }
        writer.finalize().unwrap();
        let source = Source {
            path,
            channels: 2,
            frames: 4096,
        };
        let resolve = |_| Some(source.clone());
        let map = SampleMap::new(&Timeline::default(), 48_000).unwrap();
        let mut part = part(5, 1, 0, 4000, false);
        part.offset = 10;
        let plans = Arc::new(Plans::default());
        let parts = audio_parts(&[part]);
        let audio = TrackAudio::new(
            &TrackParts {
                format: ChannelFormat::Stereo,
                parts: &parts,
                track: 1,
                anti_click: false,
                solo: None,
                media: &resolve,
                silence: None,
            },
            &map,
        );
        plans.publish(HashMap::from([(7, audio)]));
        let timeline = Arc::new(crate::recording::Published::default());
        // Device sample 1000 plays song frame 0.
        let projection = Projection {
            generation: 1,
            start: 1000,
            origin: 0,
            left: 0,
            right: 0,
            limit: u64::MAX,
        };
        timeline.set(projection);
        let mut stream = Stream::start(7, plans, move || timeline.get()).unwrap();
        let mut frames = [[0.0; 2]; BLOCK];
        let at = 1000 + BLOCK as u64;
        let deadline = std::time::Instant::now() + Duration::from_secs(5);
        loop {
            stream.take(at, projection, &mut frames);
            if frames[0] != [0.0; 2] || std::time::Instant::now() > deadline {
                break;
            }
            std::thread::sleep(Duration::from_millis(2));
        }
        // Song frame 128 plays file frame 138.
        let expected = 138.0 / 8192.0;
        assert_eq!(frames[0], [expected, -expected]);
        assert_eq!(frames[BLOCK - 1][0], (138 + BLOCK - 1) as f32 / 8192.0);
    }
}
