//! Device-free sample-clock driver. Waiting and allocation remain outside `Mix::fill`.
use super::*;

type PreparedEngine = (Engine, Vec<Producer<Input>>, Producer<Captured>);

impl Engine {
    pub(super) fn prepare(
        rate: u32,
        buffer: u32,
        timing: Prepared,
        tick: u64,
        silence: Arc<AtomicBool>,
        manual: bool,
    ) -> Result<PreparedEngine> {
        let bound = (buffer as usize).div_ceil(BLOCK).max(1) * 4;
        let lead = (bound * BLOCK) as u64;
        let mut state = Clock::new();
        state.silence = silence;
        state.manual = manual;
        let clock = Arc::new(state);
        let mut readers = Vec::new();
        let mut outputs = Vec::new();
        let mut senders = Vec::new();
        let mut inputs = Vec::new();
        for stats in &clock.tracks {
            let (tx, rx) = RingBuffer::new(bound);
            outputs.push(Some(tx));
            readers.push(Reader {
                mix: ChannelMix::default(),
                used: false,
                epoch: 0,
                token: 0,
                transitioning: true,
                queue: rx,
                next: None,
                stats: stats.clone(),
            });
            let (tx, rx) = RingBuffer::new(MAX_EVENTS);
            senders.push(tx);
            inputs.push(Some(rx));
        }
        let (capture_tx, capture) = RingBuffer::new(MAX_CAPTURE_MESSAGES);
        let (transport, renderer) = Renderer::new(timing, tick);
        let (mixer, incoming) = RingBuffer::new(2);
        let (automation, automation_input) = automation::channel();
        let (routing, routing_input) = RoutingBroker::start(clock.clone(), bound, lead, rate)?;
        let mix = Mix {
            mixer: DeviceMix {
                incoming: Some(incoming),
                automation: Some(automation_input),
                ramp_samples: rate / 200,
                ..Default::default()
            },
            readers,
            clock: clock.clone(),
            position: 0,
            channels: 2,
            pair: [0, 1],
            bound,
            lead,
            transport: Some(renderer),
            routing: Some(routing_input),
            live: None,
            bus_frame: [[0.0; 2]; MAX_TRACKS],
            bus_ramps: std::array::from_fn(|_| (0, Ramp::default())),
            bus_peaks: [[0.0; 2]; MAX_TRACKS],
        };
        Ok((
            Self {
                mixer,
                automation,
                desired_mix: PreparedMix::default(),
                mix_pending: false,
                stream: None,
                manual: Some(Box::new(mix)),
                manual_midi: None,
                midi: Vec::new(),
                midi_inputs: None,
                outputs,
                inputs,
                clock,
                rate,
                buffer,
                lead,
                transport,
                capture,
                routing,
                published: Mutex::default(),
                input: None,
                input_error: None,
            },
            senders,
            capture_tx,
        ))
    }
    /// Explicit test driver: opens no device or MIDI port. Uses the production mixer,
    /// transport, track brokers, disk readers and routing broker.
    pub fn manual(
        rate: u32,
        buffer: u32,
        timing: Prepared,
        tick: u64,
        silence: Arc<AtomicBool>,
    ) -> Result<Self> {
        if !matches!(rate, 44100 | 48000) || buffer == 0 || buffer > 8192 {
            return Err("manual engine requires 44100/48000 Hz and 1..=8192 buffer frames".into());
        }
        let (mut engine, senders, capture) =
            Self::prepare(rate, buffer, timing, tick, silence, true)?;
        engine.manual_midi = Some(super::midi_input::MidiRouter::new(
            engine.clock.clone(),
            senders,
            capture,
        ));
        let deadline = Instant::now() + Duration::from_secs(2);
        while !engine.routing.initialized.load(Ordering::Acquire) {
            if Instant::now() >= deadline {
                return Err("routing initialization timeout".into());
            }
            std::thread::sleep(Duration::from_micros(100));
        }
        Ok(engine)
    }

    /// Attach an explicit synthetic input to a device-free engine, before recording starts.
    pub fn synthetic_input(&mut self, channels: usize) -> Result<crate::input::Synthetic> {
        let mix = self
            .manual
            .as_mut()
            .ok_or("synthetic input requires a manual engine")?;
        if self.input.is_some() {
            return Err("input is already attached".into());
        }
        let (capture, live, source) = crate::input::synthetic(channels, self.rate, self.buffer)?;
        self.clock
            .input_history
            .set(capture.history.clone())
            .map_err(|_| "input history is already attached")?;
        self.input = Some(capture);
        mix.live = Some(live);
        Ok(source)
    }

    /// Publish live MIDI on the explicit sample clock through the physical input's
    /// shared selection, ownership, controller-baseline and recording handoff.
    pub fn inject_midi_manual(&mut self, at: u64, bytes: [u8; 3]) -> Result<bool> {
        let played = self.clock.played.load(Ordering::Acquire);
        if at < played || at > played.saturating_add(self.lead) {
            return Err("synthetic MIDI timestamp is outside the current lead window".into());
        }
        let sink = self
            .manual_midi
            .as_mut()
            .ok_or("synthetic MIDI requires a manual engine")?;
        sink.route(0, &bytes, |_| Some((at, 0)));
        Ok(true)
    }

    pub fn is_manual(&self) -> bool {
        self.manual.is_some()
    }

    /// Advance a bounded callback partition after its packets become available.
    /// On timeout, earlier completed worker packets have already advanced the clock.
    pub fn advance_manual(&mut self, frames: usize, timeout: Duration) -> Result<Vec<Frame>> {
        if frames == 0 || frames > 8192 {
            return Err("manual partition must contain 1..=8192 frames".into());
        }
        self.flush_mix();
        let mix = self
            .manual
            .as_mut()
            .ok_or("engine uses a physical device")?;
        let deadline = Instant::now()
            .checked_add(timeout)
            .ok_or("timeout overflow")?;
        let mut output = vec![0.0; frames * 2];
        let mut offset = 0;
        while offset < frames {
            let count = (BLOCK - mix.position as usize % BLOCK).min(frames - offset);
            mix.wait_ready(count, deadline)?;
            mix.fill(&mut output[offset * 2..(offset + count) * 2], 0);
            offset += count;
        }
        Ok(output.as_chunks::<2>().0.to_vec())
    }
}

impl Mix {
    fn wait_ready(&mut self, frames: usize, deadline: Instant) -> Result<()> {
        // No callback partition crosses a packet boundary. Caller may choose uneven
        // partitions; splitting at BLOCK also bounds queue inspection.
        let end = self.position + frames as u64;
        if (self.position / BLOCK as u64) != ((end - 1) / BLOCK as u64) {
            return Err("manual partition crosses a worker packet boundary".into());
        }
        loop {
            let epoch = self.clock.epoch.load(Ordering::Acquire);
            let mut ready = epoch.is_multiple_of(2);
            for reader in &mut self.readers {
                if !reader.stats.active.load(Ordering::Acquire) {
                    continue;
                }
                if reader.stats.failed.load(Ordering::Acquire) {
                    return Err(format!(
                        "worker {} failed",
                        reader.stats.id.load(Ordering::Acquire)
                    )
                    .into());
                }
                if self.position < self.lead {
                    continue;
                }
                let token = reader.stats.token.load(Ordering::Acquire);
                reader.prepare(
                    self.position,
                    epoch,
                    token,
                    self.clock.playback_generation.load(Ordering::Acquire),
                    self.bound,
                );
                ready &= reader.next.as_ref().is_some_and(|p| {
                    (p.at <= self.position && p.at + BLOCK as u64 >= end)
                        || (self.clock.timeline.get().is_none_or(|p| p.limit == 0)
                            && self.position < p.at
                            && reader.transitioning)
                });
            }
            let delay = self.clock.master_delay.load(Ordering::Acquire);
            if delay != 0 && self.position >= self.lead {
                let routing = self.routing.as_mut().ok_or("missing routing input")?;
                routing.prepare(
                    self.position,
                    epoch,
                    self.clock.playback_generation.load(Ordering::Acquire),
                );
                ready &= routing.next.as_ref().is_some_and(|p| {
                    (p.at <= self.position && p.at + BLOCK as u64 >= end)
                        || (self.position < p.at
                            && self.clock.timeline.get().is_none_or(|p| p.limit == 0))
                });
            }
            if ready {
                return Ok(());
            }
            if Instant::now() >= deadline {
                return Err(format!(
                    "manual engine readiness timeout at frame {} (epoch {epoch}); tracks {:?}; routing {:?}",
                    self.position,
                    self.readers.iter().filter(|r| r.stats.active.load(Ordering::Acquire)).map(|r| (r.stats.id.load(Ordering::Acquire), r.next.as_ref().map(|p| (p.at, p.epoch, p.transport)), r.stats.processed.load(Ordering::Acquire))).collect::<Vec<_>>(),
                    self.routing.as_ref().and_then(|r| r.next.as_ref().map(|p| (p.at, p.epoch, p.transport)))
                )
                .into());
            }
            std::thread::sleep(Duration::from_micros(100));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn silent_engine_advances_without_devices_at_both_rates() {
        for rate in [44100, 48000] {
            let mut engine = Engine::manual(
                rate,
                128,
                Prepared::new(&Timeline::default(), rate).unwrap(),
                0,
                Arc::new(AtomicBool::new(false)),
            )
            .unwrap();
            let output = engine.advance_manual(511, Duration::from_secs(2)).unwrap();
            assert_eq!(output, vec![[0.0; 2]; 511]);
            assert_eq!(engine.clock.played.load(Ordering::Acquire), 511);
            assert_eq!(engine.rate(), rate);
            assert!(engine.stream.is_none());
            assert!(engine.midi.is_empty());
        }
    }

    #[test]
    fn missing_worker_packet_times_out_without_advancing_the_failed_packet() {
        let rate = 48000;
        let mut engine = Engine::manual(
            rate,
            128,
            Prepared::new(&Timeline::default(), rate).unwrap(),
            0,
            Arc::new(AtomicBool::new(false)),
        )
        .unwrap();
        let claimed = engine.claim(7, 0).unwrap();
        engine
            .advance_manual(engine.lead as usize, Duration::from_secs(1))
            .unwrap();
        let before = engine.clock.played.load(Ordering::Acquire);
        let error = engine
            .advance_manual(1, Duration::ZERO)
            .unwrap_err()
            .to_string();
        assert!(error.contains("readiness timeout"), "{error}");
        assert_eq!(engine.clock.played.load(Ordering::Acquire), before);
        drop(claimed);
    }
}
