//! T20 M4: a synthetic audio input for the manual driver of a test instance.
//!
//! The driver writes the signal into the same [`History`] and live ring a device input fills,
//! on its own thread before each fill, as a same-device input (no drift resampler) whose
//! newest frame was captured while the callback's first output frame was heard (input age 0,
//! output latency 0). The take writer and monitoring read it exactly as they read a device.
use super::{Capture, History, InputStats, LiveInput, MAX_CALLBACK};
use rtrb::{Producer, RingBuffer};
use std::sync::{Arc, atomic::Ordering};

/// A deterministic input signal: the sample of `channel` captured while output frame `frame`
/// was heard. It must be a pure function, so a restarted engine replays the same input.
pub type Signal = Arc<dyn Fn(u64, usize) -> f32 + Send + Sync>;

/// The synthetic input a test instance gives its engine: a channel count and its signal.
#[derive(Clone)]
pub struct SyntheticAudio {
    pub channels: usize,
    pub signal: Signal,
}

impl std::fmt::Debug for SyntheticAudio {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("SyntheticAudio")
            .field("channels", &self.channels)
            .finish_non_exhaustive()
    }
}

/// The manual driver's end of a synthetic input: writes the signal before each fill.
pub struct SyntheticWriter {
    signal: Signal,
    channels: usize,
    history: Arc<History>,
    ring: Producer<f32>,
    stats: Arc<InputStats>,
    /// The next output frame whose input is not written yet.
    next: u64,
    scratch: Box<[f32]>,
}

impl SyntheticWriter {
    /// Write the input heard up to and including output frame `position`: the history then
    /// holds one frame per output frame since the input started, its newest one captured at
    /// `position`. No allocation.
    pub fn capture(&mut self, position: u64) {
        while self.next <= position {
            let frames = ((position + 1 - self.next) as usize).min(MAX_CALLBACK);
            let samples = &mut self.scratch[..frames * self.channels];
            for (index, frame) in samples.chunks_exact_mut(self.channels).enumerate() {
                let heard = self.next + index as u64;
                for (channel, sample) in frame.iter_mut().enumerate() {
                    *sample = (self.signal)(heard, channel);
                }
            }
            self.history.write(samples);
            let room = self.ring.slots().min(samples.len());
            let room = room - room % self.channels;
            if room < samples.len() {
                self.stats.overruns.fetch_add(1, Ordering::Relaxed);
            }
            if let Ok(chunk) = self.ring.write_chunk_uninit(room) {
                chunk.fill_from_iter(samples[..room].iter().copied());
            }
            self.next += frames as u64;
        }
    }
}

/// Start a synthetic input at `rate` whose first frame is heard at output frame `position`.
/// Returns the engine's capture, the output callback's live input and the driver's writer.
pub fn start(
    audio: &SyntheticAudio,
    rate: u32,
    output_buffer: u32,
    position: u64,
) -> crate::protocol::Result<(Capture, LiveInput, SyntheticWriter)> {
    let channels = audio.channels;
    if channels == 0 {
        return Err("a synthetic input needs at least one channel".into());
    }
    let stats = Arc::new(InputStats::default());
    stats.ratio.store(1.0_f32.to_bits(), Ordering::Relaxed);
    let capacity = (rate as usize / 2).max(4 * MAX_CALLBACK) * channels;
    let target = (output_buffer as usize).max(64) * 2;
    let (producer, consumer) = RingBuffer::new(capacity);
    let history = Arc::new(History::new(channels, rate));
    Ok((
        Capture {
            _stream: None,
            history: history.clone(),
            drift: None,
            channels,
            separate: false,
            stats: stats.clone(),
        },
        LiveInput {
            ring: consumer,
            channels,
            scratch: vec![0.0; MAX_CALLBACK * channels].into_boxed_slice(),
            target,
            stats: stats.clone(),
        },
        SyntheticWriter {
            signal: audio.signal.clone(),
            channels,
            history,
            ring: producer,
            stats,
            next: position,
            scratch: vec![0.0; MAX_CALLBACK * channels].into_boxed_slice(),
        },
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_history_holds_one_frame_per_heard_output_frame() {
        let audio = SyntheticAudio {
            channels: 2,
            signal: Arc::new(|frame, channel| frame as f32 + channel as f32 / 4.0),
        };
        let (capture, mut live, mut writer) = start(&audio, 1_000, 64, 0).unwrap();
        writer.capture(0);
        assert_eq!(capture.history.written(), 1);
        writer.capture(3);
        live.take(4);
        assert_eq!(
            live.sample(3, 1),
            3.25,
            "the live ring gets the same frames"
        );
        writer.capture(9_000);
        assert_eq!(capture.history.written(), 9_001, "more than one chunk");
        let mut out = [[0.0; 2]; 3];
        assert!(capture.history.read(8_998, 0, true, &mut out));
        assert_eq!(
            out,
            [
                [8_998.0, 8_998.25],
                [8_999.0, 8_999.25],
                [9_000.0, 9_000.25]
            ]
        );
        writer.capture(9_000);
        assert_eq!(capture.history.written(), 9_001, "nothing new is heard");
    }

    #[test]
    fn a_synthetic_input_needs_a_channel() {
        let audio = SyntheticAudio {
            channels: 0,
            signal: Arc::new(|_, _| 0.0),
        };
        assert!(start(&audio, 48_000, 256, 0).is_err());
    }
}
