//! T14 phase 5a: audio input capture for monitoring (and, in phase 6, recording).
//!
//! The input device's callback pushes interleaved samples into a bounded ring. When the input
//! and output are the same device that ring feeds the output callback directly. When they are
//! different devices their clocks drift apart, so a worker thread resamples the input with a
//! rubato asynchronous sinc resampler whose ratio follows the fill level of the ring the output
//! callback reads (decision 2026-11-22). Neither device callback allocates, locks or waits.

use crate::protocol::Result;
use clef_audio_io::{self as audio_io, Stream, StreamTrait};
use rtrb::{Consumer, Producer, RingBuffer};
use std::sync::{
    Arc,
    atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering},
};

/// The most frames one output callback reads from the input.
pub const MAX_CALLBACK: usize = 8192;

/// Counters the session reads for diagnostics.
#[derive(Default)]
pub struct InputStats {
    /// Input samples dropped because the ring was full.
    pub overruns: AtomicU64,
    /// Output callbacks that found too few input frames.
    pub underruns: AtomicU64,
    /// The drift corrector's current ratio, as `f32` bits (1.0 for the same device).
    pub ratio: AtomicU32,
    /// How many frames old the newest captured input was when its callback ran (R17).
    pub age: AtomicU64,
}

/// Seconds of input the history keeps, for monitoring through inserts and for recording.
const HISTORY_SECONDS: usize = 4;

/// T14 phase 5b: the recent input on the output clock, written by one thread and read by any
/// number without locks. Frame `n` is the `n`-th frame written since the input started.
pub struct History {
    samples: Box<[AtomicU32]>,
    channels: usize,
    frames: usize,
    written: AtomicU64,
}

impl History {
    fn new(channels: usize, rate: u32) -> Self {
        let frames = rate as usize * HISTORY_SECONDS;
        Self {
            samples: (0..frames * channels).map(|_| AtomicU32::new(0)).collect(),
            channels,
            frames,
            written: AtomicU64::new(0),
        }
    }

    pub fn channels(&self) -> usize {
        self.channels
    }

    /// Frames written so far.
    pub fn written(&self) -> u64 {
        self.written.load(Ordering::Acquire)
    }

    #[cfg(test)]
    pub(crate) fn for_test(channels: usize, rate: u32) -> Self {
        Self::new(channels, rate)
    }

    #[cfg(test)]
    pub(crate) fn write_for_test(&self, data: &[f32]) {
        self.write(data);
    }

    /// Append interleaved frames (one writer only; no allocation).
    fn write(&self, data: &[f32]) {
        let start = self.written.load(Ordering::Relaxed);
        for (offset, sample) in data.iter().enumerate() {
            let frame = (start + (offset / self.channels) as u64) as usize % self.frames;
            self.samples[frame * self.channels + offset % self.channels]
                .store(sample.to_bits(), Ordering::Relaxed);
        }
        self.written.store(
            start + (data.len() / self.channels) as u64,
            Ordering::Release,
        );
    }

    /// Copy `out.len()` frames of `channel` (and `channel + 1` when `stereo`, else the same
    /// channel on both sides) starting at frame `from`. False, with `out` untouched, when those
    /// frames are not written yet or were already overwritten.
    pub fn read(&self, from: u64, channel: usize, stereo: bool, out: &mut [[f32; 2]]) -> bool {
        let end = from + out.len() as u64;
        let written = self.written.load(Ordering::Acquire);
        let oldest = written.saturating_sub(self.frames as u64 / 2);
        if end > written || from < oldest || channel + usize::from(stereo) >= self.channels {
            return false;
        }
        for (index, frame) in out.iter_mut().enumerate() {
            let base = ((from + index as u64) as usize % self.frames) * self.channels;
            let left = f32::from_bits(self.samples[base + channel].load(Ordering::Relaxed));
            let right = if stereo {
                f32::from_bits(self.samples[base + channel + 1].load(Ordering::Relaxed))
            } else {
                left
            };
            *frame = [left, right];
        }
        // The writer never laps half the history while a block is read.
        self.written.load(Ordering::Acquire) <= from + self.frames as u64 / 2
    }
}

/// The running input: its stream and, for a separate device, the drift corrector.
pub struct Capture {
    _stream: Option<Stream>,
    /// The recent input, for brokers and (phase 6) the recording writer.
    pub history: Arc<History>,
    drift: Option<(Arc<AtomicBool>, std::thread::JoinHandle<()>)>,
    pub channels: usize,
    pub separate: bool,
    pub stats: Arc<InputStats>,
}

impl Drop for Capture {
    fn drop(&mut self) {
        if let Some((stop, thread)) = self.drift.take() {
            stop.store(true, Ordering::Release);
            let _ = thread.join();
        }
    }
}

/// The output callback's end of the input.
pub struct LiveInput {
    ring: Consumer<f32>,
    channels: usize,
    scratch: Box<[f32]>,
    /// Frames the ring should hold after a callback; more is trimmed to keep latency bounded.
    target: usize,
    stats: Arc<InputStats>,
}

impl LiveInput {
    /// Read the next `frames` input frames for this output callback (zeros when the input is
    /// late). Bounded work, no allocation.
    pub fn take(&mut self, frames: usize) {
        let frames = frames.min(MAX_CALLBACK);
        let wanted = frames * self.channels;
        let available = self.ring.slots();
        // A ring that grew far past its target (a stall upstream) drops the oldest audio.
        let excess = available.saturating_sub(wanted + 2 * self.target * self.channels);
        let excess = excess - excess % self.channels;
        if excess > 0
            && let Ok(chunk) = self.ring.read_chunk(excess)
        {
            chunk.commit_all();
        }
        let readable = self.ring.slots().min(wanted);
        let readable = readable - readable % self.channels;
        if readable < wanted {
            self.stats.underruns.fetch_add(1, Ordering::Relaxed);
        }
        let mut written = 0;
        if let Ok(chunk) = self.ring.read_chunk(readable) {
            let (first, second) = chunk.as_slices();
            self.scratch[..first.len()].copy_from_slice(first);
            self.scratch[first.len()..first.len() + second.len()].copy_from_slice(second);
            written = first.len() + second.len();
            chunk.commit_all();
        }
        self.scratch[written..wanted].fill(0.0);
    }

    /// Input channel `channel` of frame `index` of the last `take` (silence when absent).
    pub fn sample(&self, index: usize, channel: usize) -> f32 {
        if channel >= self.channels {
            return 0.0;
        }
        self.scratch
            .get(index * self.channels + channel)
            .copied()
            .unwrap_or(0.0)
    }

    pub fn channels(&self) -> usize {
        self.channels
    }
}

/// Start capturing from `device` at `rate`. `separate` is true when it is not the output
/// device; `output_buffer` sets how much input the output callback keeps queued.
pub fn start(
    device: &clef_audio_io::Device,
    rate: u32,
    output_buffer: u32,
    separate: bool,
) -> Result<(Capture, LiveInput)> {
    let channels = usize::from(
        audio_io::input_channels(device, rate)?
            .ok_or("the audio input does not run at the project's sample rate")?,
    );
    let PreparedInput {
        stats,
        producer: live_producer,
        history,
        live,
    } = prepare(channels, rate, output_buffer);
    let capacity = live_producer.buffer().capacity();
    let target = live.target;
    let (stream, drift) = if separate {
        let (raw_producer, raw_consumer) = RingBuffer::new(capacity);
        let stream = open(device, channels, rate, raw_producer, None, stats.clone())?;
        let stop = Arc::new(AtomicBool::new(false));
        let corrector = Drift {
            raw: raw_consumer,
            live: live_producer,
            channels,
            target,
            history: history.clone(),
            stats: stats.clone(),
            stop: stop.clone(),
        };
        let thread = std::thread::Builder::new()
            .name("clef-input-drift".into())
            .spawn(move || corrector.run())?;
        (stream, Some((stop, thread)))
    } else {
        (
            open(
                device,
                channels,
                rate,
                live_producer,
                Some(history.clone()),
                stats.clone(),
            )?,
            None,
        )
    };
    stream.play()?;
    Ok((
        Capture {
            _stream: Some(stream),
            history,
            drift,
            channels,
            separate,
            stats: stats.clone(),
        },
        live,
    ))
}

struct PreparedInput {
    stats: Arc<InputStats>,
    producer: Producer<f32>,
    history: Arc<History>,
    live: LiveInput,
}

fn prepare(channels: usize, rate: u32, output_buffer: u32) -> PreparedInput {
    let stats = Arc::new(InputStats::default());
    stats.ratio.store(1.0_f32.to_bits(), Ordering::Relaxed);
    let capacity = (rate as usize / 2).max(4 * MAX_CALLBACK) * channels;
    let target = (output_buffer as usize).max(64) * 2;
    let (producer, ring) = RingBuffer::new(capacity);
    let history = Arc::new(History::new(channels, rate));
    let live = LiveInput {
        ring,
        channels,
        scratch: vec![0.0; MAX_CALLBACK * channels].into_boxed_slice(),
        target,
        stats: stats.clone(),
    };
    PreparedInput {
        stats,
        producer,
        history,
        live,
    }
}

struct InputWriter {
    channels: usize,
    ring: Producer<f32>,
    history: Option<Arc<History>>,
    stats: Arc<InputStats>,
}

impl InputWriter {
    // Shared with the physical input callback: bounded copies and atomic publication only.
    fn push(&mut self, data: &[f32], age: u64) {
        self.stats.age.store(age, Ordering::Relaxed);
        if let Some(history) = &self.history {
            history.write(&data[..data.len() - data.len() % self.channels]);
        }
        let room = self.ring.slots().min(data.len());
        let room = room - room % self.channels;
        if room < data.len() {
            self.stats.overruns.fetch_add(1, Ordering::Relaxed);
        }
        if let Ok(chunk) = self.ring.write_chunk_uninit(room) {
            chunk.fill_from_iter(data[..room].iter().copied());
        }
    }
}

/// An explicit synthetic source using the same input publication path as a device.
pub struct Synthetic(InputWriter);
impl Synthetic {
    pub fn write(&mut self, data: &[f32]) -> Result<()> {
        if data.is_empty()
            || !data.len().is_multiple_of(self.0.channels)
            || data.len() > MAX_CALLBACK * self.0.channels
            || data.iter().any(|v| !v.is_finite())
        {
            return Err(
                "synthetic input requires complete finite frames within MAX_CALLBACK".into(),
            );
        }
        if self.0.ring.slots() < data.len() {
            return Err("synthetic input queue full".into());
        }
        self.0.push(data, 0);
        Ok(())
    }
}

pub(crate) fn synthetic(
    channels: usize,
    rate: u32,
    buffer: u32,
) -> Result<(Capture, LiveInput, Synthetic)> {
    if !(1..=64).contains(&channels) || !matches!(rate, 44100 | 48000) {
        return Err("invalid synthetic input configuration".into());
    }
    let PreparedInput {
        stats,
        producer,
        history,
        live,
    } = prepare(channels, rate, buffer);
    let source = Synthetic(InputWriter {
        channels,
        ring: producer,
        history: Some(history.clone()),
        stats: stats.clone(),
    });
    let capture = Capture {
        _stream: None,
        history,
        drift: None,
        channels,
        separate: false,
        stats,
    };
    Ok((capture, live, source))
}

fn open(
    device: &clef_audio_io::Device,
    channels: usize,
    rate: u32,
    ring: Producer<f32>,
    history: Option<Arc<History>>,
    stats: Arc<InputStats>,
) -> Result<Stream> {
    let mut writer = InputWriter {
        channels,
        ring,
        history,
        stats,
    };
    audio_io::input_stream(
        device,
        channels as u16,
        rate,
        move |data, age| writer.push(data, age),
        || {},
    )
}

/// Resamples a separate input device onto the output clock.
struct Drift {
    raw: Consumer<f32>,
    live: Producer<f32>,
    channels: usize,
    target: usize,
    history: Arc<History>,
    stats: Arc<InputStats>,
    stop: Arc<AtomicBool>,
}

impl Drift {
    const CHUNK: usize = 128;

    fn run(mut self) {
        use rubato::{
            Adjustable, Async, FixedAsync, Resampler, SincInterpolationParameters, WindowFunction,
            audioadapter_buffers::direct::InterleavedSlice,
        };
        let Ok(mut resampler) = Async::<f32>::new_sinc(
            1.0,
            1.01,
            &SincInterpolationParameters::new(64, WindowFunction::BlackmanHarris2),
            Self::CHUNK,
            self.channels,
            FixedAsync::Input,
        ) else {
            return;
        };
        let mut input = vec![0.0_f32; Self::CHUNK * self.channels];
        let output_frames = resampler.output_frames_max();
        let mut output = vec![0.0_f32; output_frames * self.channels];
        let capacity = self.live.buffer().capacity();
        let mut ratio = 1.0_f64;
        while !self.stop.load(Ordering::Acquire) {
            if self.raw.slots() < input.len() {
                std::thread::sleep(std::time::Duration::from_micros(500));
                continue;
            }
            if let Ok(chunk) = self.raw.read_chunk(input.len()) {
                let (first, second) = chunk.as_slices();
                input[..first.len()].copy_from_slice(first);
                input[first.len()..].copy_from_slice(second);
                chunk.commit_all();
            }
            // The output callback drains `live`; keep it near the target level by nudging
            // the ratio (a slow proportional controller, at most ±0.5 %).
            let level = (capacity - self.live.slots()) / self.channels;
            let error = level as f64 - self.target as f64;
            let wanted = (1.0 - error / (self.target as f64 * 200.0)).clamp(0.995, 1.005);
            ratio += (wanted - ratio) * 0.05;
            let _ = resampler.set_resample_ratio_relative(ratio, true);
            self.stats
                .ratio
                .store((ratio as f32).to_bits(), Ordering::Relaxed);
            let (Ok(source), Ok(mut sink)) = (
                InterleavedSlice::new(&input[..], self.channels, Self::CHUNK),
                InterleavedSlice::new_mut(&mut output[..], self.channels, output_frames),
            ) else {
                return;
            };
            let Ok((_, produced)) = resampler.process_into_buffer(&source, &mut sink, None) else {
                continue;
            };
            let samples = produced * self.channels;
            self.history.write(&output[..samples]);
            let room = self.live.slots().min(samples);
            if room < samples {
                self.stats.overruns.fetch_add(1, Ordering::Relaxed);
            }
            if let Ok(chunk) = self.live.write_chunk_uninit(room) {
                chunk.fill_from_iter(output[..room].iter().copied());
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn live(channels: usize, target: usize) -> (Producer<f32>, LiveInput) {
        let (producer, ring) = RingBuffer::new(4096 * channels);
        (
            producer,
            LiveInput {
                ring,
                channels,
                scratch: vec![0.0; MAX_CALLBACK * channels].into_boxed_slice(),
                target,
                stats: Arc::default(),
            },
        )
    }

    #[test]
    fn a_callback_reads_its_frames_and_zero_fills_a_late_input() {
        let (mut producer, mut live) = live(2, 64);
        for sample in [0.1, 0.2, 0.3, 0.4] {
            producer.push(sample).unwrap();
        }
        live.take(3);
        assert_eq!(live.sample(0, 0), 0.1);
        assert_eq!(live.sample(1, 1), 0.4);
        assert_eq!(live.sample(2, 0), 0.0, "the missing frame is silence");
        assert_eq!(live.sample(0, 5), 0.0, "an absent channel is silence");
        assert_eq!(live.stats.underruns.load(Ordering::Relaxed), 1);
    }

    #[test]
    fn a_ring_far_past_its_target_drops_the_oldest_audio() {
        let (mut producer, mut live) = live(1, 4);
        for index in 0..100 {
            producer.push(index as f32).unwrap();
        }
        // 2 frames wanted + 2 × 4 target frames kept: frames 0..90 are dropped.
        live.take(2);
        assert_eq!(live.sample(0, 0), 90.0);
        assert_eq!(live.ring.slots(), 8);
    }

    #[test]
    fn history_reads_written_frames_and_refuses_unwritten_or_lapped_ones() {
        let history = History::new(2, 100); // 400 frames
        history.write(&[0.1, 0.2, 0.3, 0.4, 0.5, 0.6]);
        let mut out = [[0.0; 2]; 2];
        assert!(history.read(1, 0, true, &mut out));
        assert_eq!(out, [[0.3, 0.4], [0.5, 0.6]]);
        assert!(history.read(0, 1, false, &mut out));
        assert_eq!(out, [[0.2, 0.2], [0.4, 0.4]]);
        assert!(
            !history.read(2, 0, false, &mut out),
            "frame 3 is not written"
        );
        assert!(!history.read(0, 1, true, &mut out), "no third channel");
        history.write(&vec![0.0; 2 * 400]);
        assert!(!history.read(0, 0, false, &mut out), "lapped");
    }

    #[test]
    #[ignore = "requires an audio input device (an interface with inputs)"]
    fn native_t14_captures_from_the_input_device() {
        let devices = clef_audio_io::Devices::enumerate().unwrap();
        let input = devices.inputs.iter().max_by_key(|d| d.channels).unwrap();
        let device = clef_audio_io::input_by_id(&input.id).unwrap();
        let rate = if (input.min_rate..=input.max_rate).contains(&48_000) {
            48_000
        } else {
            input.max_rate
        };
        for separate in [false, true] {
            let (capture, mut live) = start(&device, rate, 256, separate).unwrap();
            std::thread::sleep(std::time::Duration::from_millis(300));
            let before = capture.stats.underruns.load(Ordering::Relaxed);
            // Drain like an output callback: 256 frames every 256 / rate seconds, for 2 s.
            let period = std::time::Duration::from_secs_f64(256.0 / f64::from(rate));
            let start = std::time::Instant::now();
            let mut calls = 0;
            while start.elapsed() < std::time::Duration::from_secs(2) {
                live.take(256);
                calls += 1;
                std::thread::sleep(period.saturating_sub(std::time::Duration::from_micros(50)));
            }
            let underruns = capture.stats.underruns.load(Ordering::Relaxed) - before;
            let ratio = f32::from_bits(capture.stats.ratio.load(Ordering::Relaxed));
            eprintln!(
                "{} · separate {separate}: {calls} callbacks, {underruns} underruns, ratio {ratio}",
                input.name
            );
            assert!((0.995..=1.005).contains(&ratio));
            assert!(underruns * 10 < calls, "input keeps up");
        }
    }
}
