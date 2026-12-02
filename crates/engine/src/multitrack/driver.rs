//! T20: a manual driver that fills the engine mix without a device.
//!
//! A test instance advances the same `Mix::fill` path a device callback runs, at an explicit
//! sample position, on the caller's thread. Before each fill the driver waits, with a bounded
//! timeout and outside any realtime callback, until every active track has rendered as far
//! ahead as its queue allows and the routing worker has finished every packet it was sent.
//! That is the state a device callback finds when every worker keeps up, so the rendered audio
//! does not depend on thread scheduling. Worker deadlines use [`MANUAL_BUDGET`] unless the
//! instance sets another budget, so only injected lateness can make a block late.
use super::Mix;
use crate::protocol::{Frame, Result};
use std::{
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
}

impl ManualDriver {
    pub(super) fn new(mix: Mix, max_frames: usize) -> Self {
        Self {
            output: vec![0.0; max_frames * mix.channels],
            mix,
            max_frames,
            timeout: SETTLE_TIMEOUT,
        }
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
        Engine::start_manual(rate, buffer, Arc::new(AtomicBool::new(false)), timing, 0).unwrap()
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
    fn a_manual_engine_needs_a_rate_and_a_buffer() {
        for (rate, buffer) in [(0, 256), (48_000, 0)] {
            let timing = Prepared::new(&Default::default(), 48_000).unwrap();
            assert!(
                Engine::start_manual(rate, buffer, Arc::new(AtomicBool::new(false)), timing, 0)
                    .is_err()
            );
        }
    }
}
