//! T20: a manual driver that fills the engine mix without a device.
//!
//! A test instance advances the same `Mix::fill` path a device callback runs, at an explicit
//! sample position, on the caller's thread. Before each fill the driver waits, with a bounded
//! timeout and outside any realtime callback, until every active track has rendered as far
//! ahead as its queue allows and the routing worker has finished every packet it was sent.
//! That is the state a device callback finds when every worker keeps up, so the rendered audio
//! does not depend on thread scheduling. Worker deadlines use [`MANUAL_BUDGET`] unless the
//! instance sets another budget, so only injected lateness can make a block late.
//!
//! M4: after the graph has settled and before each fill, the driver delivers its synthetic
//! input: the audio heard up to the callback's first frame, and the scheduled MIDI messages
//! whose output frame falls inside the callback, through the router CoreMIDI uses.
use super::{Mix, midi_input::MidiRouter};
use crate::{
    input::SyntheticWriter,
    protocol::{Frame, Result},
};
use std::{
    collections::VecDeque,
    sync::atomic::{AtomicU64, Ordering},
    time::{Duration, Instant},
};

/// The time a worker may spend on one block under a manual driver.
pub const MANUAL_BUDGET: Duration = Duration::from_secs(2);
/// How long the driver waits for the graph before it reports what is not ready.
const SETTLE_TIMEOUT: Duration = Duration::from_secs(30);
const POLL: Duration = Duration::from_micros(100);

/// Counts one routing packet as finished when the routing worker's iteration ends, whether it
/// processed the packet or discarded it.
pub(super) struct Done<'a>(pub(super) &'a AtomicU64);

impl Drop for Done<'_> {
    fn drop(&mut self) {
        self.0.fetch_add(1, Ordering::Release);
    }
}

/// Fills the mix of an engine started with `Engine::start_manual`.
pub struct ManualDriver {
    mix: Mix,
    max_frames: usize,
    output: Vec<f32>,
    timeout: Duration,
    router: MidiRouter,
    /// Scheduled MIDI messages by output frame, in delivery order, with their input (T53).
    midi: VecDeque<(u64, [u8; 3], u8)>,
    input: Option<SyntheticWriter>,
}

impl ManualDriver {
    pub(super) fn new(
        mix: Mix,
        max_frames: usize,
        router: MidiRouter,
        input: Option<SyntheticWriter>,
    ) -> Self {
        Self {
            output: vec![0.0; max_frames * mix.channels],
            mix,
            max_frames,
            timeout: SETTLE_TIMEOUT,
            router,
            midi: VecDeque::new(),
            input,
        }
    }

    /// Schedule a live MIDI message at output frame `frame`, as if it arrived while that frame
    /// was heard. It is delivered through the live router before the callback that fills
    /// `frame`; messages at one frame keep their scheduling order. Fails for a past frame.
    pub fn schedule_midi(&mut self, frame: u64, bytes: [u8; 3]) -> Result<()> {
        self.schedule_midi_from(0, frame, bytes)
    }

    /// T53: schedule a live MIDI message from synthetic input `input` (an index in the enabled
    /// MIDI input list), as [`schedule_midi`](Self::schedule_midi) does for input 0.
    pub fn schedule_midi_from(&mut self, input: u8, frame: u64, bytes: [u8; 3]) -> Result<()> {
        if usize::from(input) >= clef_model::project::MAX_MIDI_INPUTS {
            return Err(format!("MIDI input {input} is out of range").into());
        }
        if frame < self.mix.position {
            return Err(format!(
                "MIDI at frame {frame} is before the driver's position {}",
                self.mix.position
            )
            .into());
        }
        let index = self.midi.partition_point(|(at, ..)| *at <= frame);
        self.midi.insert(index, (frame, bytes, input));
        Ok(())
    }

    /// Scheduled MIDI messages not delivered yet.
    pub fn pending_midi(&self) -> usize {
        self.midi.len()
    }

    /// Whether the engine has a synthetic audio input.
    pub fn has_input(&self) -> bool {
        self.input.is_some()
    }

    /// The next frame the driver fills, on the engine's output clock.
    pub fn position(&self) -> u64 {
        self.mix.position
    }

    /// The largest callback the driver fills: the engine's buffer size.
    pub fn max_frames(&self) -> usize {
        self.max_frames
    }

    /// The time a worker may spend on one block from now on ([`MANUAL_BUDGET`] by default).
    /// A test instance shortens it to make injected lateness observable.
    pub fn set_worker_budget(&self, budget: Duration) {
        let nanos = u64::try_from(budget.as_nanos()).unwrap_or(u64::MAX);
        self.mix.clock.manual_budget.store(nanos, Ordering::Relaxed);
    }

    /// How long `settle` waits before it fails.
    pub fn set_timeout(&mut self, timeout: Duration) {
        self.timeout = timeout;
    }

    /// Wait until every active track has filled its queue and the routing worker has caught
    /// up, or fail with what is still pending once the timeout has passed.
    pub fn settle(&self) -> Result<()> {
        let deadline = Instant::now() + self.timeout;
        loop {
            let Some(pending) = self.pending() else {
                return Ok(());
            };
            if Instant::now() >= deadline {
                return Err(format!(
                    "manual driver at frame {}: {pending} not ready after {} ms",
                    self.mix.position,
                    self.timeout.as_millis()
                )
                .into());
            }
            std::thread::sleep(POLL);
        }
    }

    /// Fill `frames` as one device callback of `frames.len()` frames, once the graph has
    /// settled. Fails without filling when the callback exceeds the buffer size.
    pub fn render(&mut self, frames: &mut [Frame]) -> Result<()> {
        if frames.len() > self.max_frames {
            return Err(format!(
                "manual callback of {} frames exceeds the {}-frame buffer",
                frames.len(),
                self.max_frames
            )
            .into());
        }
        self.settle()?;
        let position = self.mix.position;
        if let Some(input) = &mut self.input {
            input.capture(position);
        }
        let end = position + frames.len() as u64;
        while let Some(&(frame, bytes, input)) = self.midi.front()
            && frame < end
        {
            self.midi.pop_front();
            self.router.route(input, &bytes, |_| Some((frame, 0)));
        }
        let channels = self.mix.channels;
        let output = &mut self.output[..frames.len() * channels];
        self.mix.fill(output, 0);
        for (frame, samples) in frames.iter_mut().zip(output.chunks_exact(channels)) {
            *frame = [samples[self.mix.pair[0]], samples[self.mix.pair[1]]];
        }
        Ok(())
    }

    /// Advance `frames` frames in callbacks of the full buffer size, discarding the output.
    pub fn advance(&mut self, frames: u64) -> Result<()> {
        let mut scratch = vec![[0.0; 2]; self.max_frames];
        let mut remaining = frames;
        while remaining > 0 {
            let count = remaining.min(self.max_frames as u64) as usize;
            self.render(&mut scratch[..count])?;
            remaining -= count as u64;
        }
        Ok(())
    }

    /// What the next fill would find unready, if anything.
    fn pending(&self) -> Option<String> {
        let clock = &self.mix.clock;
        if !clock.epoch.load(Ordering::Acquire).is_multiple_of(2) {
            return Some("a latency change".into());
        }
        for reader in &self.mix.readers {
            let stats = &reader.stats;
            if !stats.active.load(Ordering::Acquire) || stats.failed.load(Ordering::Acquire) {
                continue;
            }
            if reader.queue.slots() < reader.queue.buffer().capacity() {
                return Some(format!("track {}", stats.id.load(Ordering::Acquire)));
            }
        }
        if let Some(routing) = &self.mix.routing
            && routing.sent != clock.routing_done.load(Ordering::Acquire)
        {
            return Some("routing".into());
        }
        None
    }
}

#[cfg(test)]
mod tests {
    use super::super::Engine;
    use crate::transport::{Command, Phase, Prepared};
    use std::sync::{Arc, atomic::AtomicBool};

    fn manual(rate: u32, buffer: u32) -> Engine {
        let timing = Prepared::new(&Default::default(), rate).unwrap();
        Engine::start_manual(
            rate,
            buffer,
            Arc::new(AtomicBool::new(false)),
            timing,
            0,
            None,
        )
        .unwrap()
    }

    #[test]
    fn a_manual_engine_fills_at_its_own_position_without_a_device() {
        let engine = manual(44_100, 256);
        assert_eq!(engine.rate(), 44_100);
        let driver = engine
            .manual_driver()
            .expect("a manual engine has a driver");
        let mut driver = driver.lock().unwrap();
        assert_eq!(driver.max_frames(), 256);
        let mut frames = [[1.0; 2]; 100];
        driver.render(&mut frames).unwrap();
        assert!(frames.iter().all(|frame| *frame == [0.0; 2]));
        assert_eq!(driver.position(), 100);
        driver.advance(1_000).unwrap();
        assert_eq!(driver.position(), 1_100);
        let mut oversized = vec![[0.0; 2]; 257];
        assert!(driver.render(&mut oversized).is_err());
        assert_eq!(driver.position(), 1_100, "a refused callback fills nothing");
    }

    #[test]
    fn only_the_manual_driver_acknowledges_transport_commands() {
        let mut engine = manual(48_000, 128);
        engine.transport.send(Command::Play).unwrap();
        std::thread::sleep(std::time::Duration::from_millis(20));
        assert!(
            engine.transport.view().pending,
            "no device consumes the command"
        );
        let driver = engine.manual_driver().unwrap();
        driver.lock().unwrap().advance(1).unwrap();
        let view = engine.transport.view();
        assert!(!view.pending);
        assert_eq!(view.phase, Phase::Playing);
    }

    #[test]
    fn the_worker_budget_is_configurable_per_manual_engine() {
        let engine = manual(48_000, 512);
        let driver = engine.manual_driver().unwrap();
        let driver = driver.lock().unwrap();
        let clock = &driver.mix.clock;
        let device = std::time::Duration::from_millis(3);
        assert_eq!(clock.budget(device), super::MANUAL_BUDGET);
        driver.set_worker_budget(std::time::Duration::from_millis(400));
        assert_eq!(clock.budget(device), std::time::Duration::from_millis(400));
    }

    #[test]
    fn scheduled_midi_is_delivered_before_the_callback_that_fills_its_frame() {
        let engine = manual(48_000, 256);
        let driver = engine.manual_driver().unwrap();
        let mut driver = driver.lock().unwrap();
        driver.schedule_midi(300, [0x90, 60, 100]).unwrap();
        driver.schedule_midi(100, [0x90, 62, 100]).unwrap();
        driver.schedule_midi(300, [0x80, 60, 0]).unwrap();
        assert_eq!(
            driver.midi.iter().map(|(at, ..)| *at).collect::<Vec<_>>(),
            [100, 300, 300]
        );
        assert_eq!(driver.midi[2].1, [0x80, 60, 0], "same-frame order is kept");
        driver.advance(100).unwrap();
        assert_eq!(driver.pending_midi(), 3, "frame 100 is not in [0, 100)");
        driver.advance(1).unwrap();
        assert_eq!(driver.pending_midi(), 2);
        driver.advance(256).unwrap();
        assert_eq!(driver.pending_midi(), 0);
        assert!(
            driver.schedule_midi(300, [0x90, 60, 1]).is_err(),
            "a past frame"
        );
    }

    #[test]
    fn a_synthetic_input_places_each_frame_where_it_was_heard() {
        let timing = Prepared::new(&Default::default(), 48_000).unwrap();
        let audio = crate::input::SyntheticAudio {
            channels: 3,
            signal: Arc::new(|frame, channel| (frame * 4 + channel as u64) as f32),
        };
        let engine = Engine::start_manual(
            48_000,
            256,
            Arc::new(AtomicBool::new(false)),
            timing,
            0,
            Some(&audio),
        )
        .unwrap();
        assert_eq!(engine.input_channels(), Some(3));
        assert_eq!(engine.input_offset(), None, "no callback has run");
        let driver = engine.manual_driver().unwrap();
        for size in [1, 37, 256, 100] {
            driver.lock().unwrap().advance(size).unwrap();
            // The history frame `h` was heard at output frame `h + offset`.
            assert_eq!(engine.input_offset(), Some(0));
        }
        let history = engine.input_history().unwrap();
        // Before the last callback (at 294) the input heard up to frame 294 was written.
        assert_eq!(history.written(), 295);
        let mut out = [[0.0; 2]; 1];
        assert!(history.read(294, 2, false, &mut out));
        assert_eq!(out[0][0], (294 * 4 + 2) as f32);
    }

    #[test]
    fn a_manual_engine_needs_a_rate_and_a_buffer() {
        for (rate, buffer) in [(0, 256), (48_000, 0)] {
            let timing = Prepared::new(&Default::default(), 48_000).unwrap();
            assert!(
                Engine::start_manual(
                    rate,
                    buffer,
                    Arc::new(AtomicBool::new(false)),
                    timing,
                    0,
                    None
                )
                .is_err()
            );
        }
    }
}
