//! The routing worker: bus and master insert chains summed off the device callback, and the
//! callback side that feeds it. Moved from `multitrack.rs` by T53 without behavior changes.
use super::*;

#[derive(Clone, Copy, Default)]
pub(super) struct DrySample {
    pub(super) frame: Frame,
    pub(super) position: u64,
    pub(super) epoch: u64,
    pub(super) transport: u64,
}

pub(super) const MAX_ROUTING_LATENCY: u32 = MAX_CHAIN_LATENCY.saturating_mul(2);

pub(super) type BusFrames = Vec<[Frame; BLOCK]>;

pub(super) struct RoutingPacket {
    pub(super) at: u64,
    pub(super) epoch: u64,
    pub(super) transport: u64,
    pub(super) direct: [Frame; BLOCK],
    pub(super) buses: BusFrames,
}

pub(super) struct RoutingInput {
    pub(super) lead: u64,
    pub(super) bound: usize,
    pub(super) input: Producer<RoutingPacket>,
    pub(super) output: Consumer<Packet>,
    pub(super) free: Consumer<BusFrames>,
    pub(super) next: Option<Packet>,
    pub(super) pending: RoutingPacket,
    pub(super) spare: Option<BusFrames>,
    pub(super) dry: Vec<DrySample>,
    /// False when the last `process` call substituted the delayed dry signal.
    pub(super) hit: bool,
}

impl RoutingInput {
    pub(super) fn begin(&mut self, position: u64, epoch: u64, transport: u64, bus_len: usize) {
        if !(position as usize).is_multiple_of(BLOCK) {
            return;
        }
        self.pending.at = position;
        self.pending.epoch = epoch;
        self.pending.transport = transport;
        self.pending.direct = [[0.0; 2]; BLOCK];
        self.pending.buses[..bus_len.min(MAX_TRACKS)].fill([[0.0; 2]; BLOCK]);
    }

    pub(super) fn finish(&mut self, position: u64) {
        if position as usize % BLOCK != BLOCK - 1 {
            return;
        }
        // Move the bus buffers into the packet instead of copying them through
        // the audio thread's small stack. The broker returns each buffer to the
        // free ring after use.
        let Some(spare) = self.spare.take().or_else(|| self.free.pop().ok()) else {
            return;
        };
        let buses = std::mem::replace(&mut self.pending.buses, spare);
        let packet = RoutingPacket {
            at: self.pending.at,
            epoch: self.pending.epoch,
            transport: self.pending.transport,
            direct: self.pending.direct,
            buses,
        };
        match self.input.push(packet) {
            Ok(()) => self.spare = self.free.pop().ok(),
            Err(rtrb::PushError::Full(packet)) => self.spare = Some(packet.buses),
        }
    }

    /// Drop stale routing packets and fetch the next one at a block boundary.
    pub(super) fn prepare(&mut self, position: u64, epoch: u64, transport: u64) {
        let offset = position as usize % BLOCK;
        if offset == 0 {
            for _ in 0..=self.bound {
                if self.next.is_none() {
                    self.next = self.output.pop().ok();
                }
                match &self.next {
                    Some(packet)
                        if packet.epoch != epoch
                            || packet.transport != transport
                            || packet.at < position =>
                    {
                        self.next = None
                    }
                    _ => break,
                }
            }
        }
    }

    pub(super) fn process(
        &mut self,
        source: Frame,
        position: u64,
        epoch: u64,
        transport: u64,
        clock: &Clock,
    ) -> Frame {
        let delay = u64::from(clock.master_delay.load(Ordering::Acquire));
        self.hit = true;
        if delay == 0 {
            return source;
        }
        let capacity = self.dry.len() as u64;
        self.dry[(position % capacity) as usize] = DrySample {
            frame: source,
            position,
            epoch,
            transport,
        };
        let offset = position as usize % BLOCK;
        self.prepare(position, epoch, transport);
        if let Some(packet) = &self.next
            && packet.epoch == epoch
            && packet.transport == transport
            && packet.at == position - offset as u64
        {
            return packet.frames[offset];
        }
        self.hit = false;

        if position >= self.lead && offset == 0 {
            clock.transitions.fetch_add(BLOCK as u64, Ordering::Relaxed);
        }
        position.checked_sub(delay).map_or([0.0; 2], |at| {
            let dry = self.dry[(at % capacity) as usize];
            if dry.position == at && dry.epoch == epoch && dry.transport == transport {
                dry.frame
            } else {
                [0.0; 2]
            }
        })
    }
}

pub(super) struct BusWorker {
    pub(super) processor: Processor,
    pub(super) latency: u32,
    pub(super) delay: crate::graph::Delay,
    pub(super) ramp: Ramp,
}

impl Default for BusWorker {
    fn default() -> Self {
        Self {
            processor: Processor::default(),
            latency: 0,
            delay: crate::graph::Delay::new(0),
            ramp: Ramp::default(),
        }
    }
}

pub(super) struct RoutingBroker {
    pub(super) stop: Arc<AtomicBool>,
    /// T20: set once the worker has applied the first structural plan.
    pub(super) initialized: Arc<AtomicBool>,
    pub(super) worker: Option<std::thread::JoinHandle<()>>,
}

impl RoutingBroker {
    pub(super) fn start(
        clock: Arc<Clock>,
        bound: usize,
        lead: u64,
        rate: u32,
    ) -> Result<(Self, RoutingInput)> {
        let (input, mut receive) = RingBuffer::<RoutingPacket>::new(bound);
        let (mut send, output) = RingBuffer::new(bound);
        let (mut free_send, free_receive) = RingBuffer::<BusFrames>::new(4);
        let bus_buffer = || {
            let mut frames = vec![[[0.0; 2]; BLOCK]; MAX_TRACKS];
            frames.shrink_to_fit();
            frames
        };
        for _ in 0..3 {
            free_send.push(bus_buffer())?;
        }
        let mut dry = Vec::new();
        let capacity = MAX_ROUTING_LATENCY as usize + lead as usize + 1;
        dry.try_reserve_exact(capacity)?;
        dry.resize(capacity, DrySample::default());
        let stop = Arc::new(AtomicBool::new(false));
        let stopping = stop.clone();
        let initialized = Arc::new(AtomicBool::new(false));
        let ready = initialized.clone();
        let worker = std::thread::Builder::new()
            .name("Clef routing".into())
            .spawn(move || {
                let _ = crate::threading::audio_priority(true);
                let idle = idle_wait(rate);
                let mut master = Processor::default();
                let mut direct_delay = crate::graph::Delay::new(0);
                let mut buses: Vec<BusWorker> = Vec::with_capacity(MAX_TRACKS);
                let mut free_send = free_send;
                let budget =
                    Duration::from_secs_f64((lead - BLOCK as u64) as f64 / f64::from(rate));
                let mut structural = true;
                while !stopping.load(Ordering::Acquire) {
                    let mix = clock.routing_mix();
                    let mut changed = false;
                    if buses.len() != mix.bus_len() {
                        buses.resize_with(mix.bus_len(), BusWorker::default);
                        changed = true;
                    }
                    let mut max_bus_latency = 0_u32;
                    let mut any_chain = false;
                    for (index, worker) in buses.iter_mut().enumerate() {
                        let id = mix.bus_id(index).unwrap_or(0);
                        let chain = clock.chain(Target::Bus(id));
                        any_chain |= chain.is_some();
                        if worker.processor.set_chain(chain) {
                            changed = true;
                        }
                        worker.latency = worker.processor.latency();
                        max_bus_latency = max_bus_latency.max(worker.latency);
                    }
                    let master_chain = clock.chain(Target::Master);
                    any_chain |= master_chain.is_some();
                    if master.set_chain(master_chain) {
                        changed = true;
                    }
                    let delay = if any_chain {
                        (lead as u32)
                            .saturating_add(max_bus_latency)
                            .saturating_add(master.latency())
                    } else {
                        0
                    };
                    if changed || structural {
                        for worker in &mut buses {
                            worker.delay = crate::graph::Delay::new(
                                max_bus_latency.saturating_sub(worker.latency),
                            );
                        }
                        direct_delay = crate::graph::Delay::new(max_bus_latency);
                        clock.master_delay.store(delay, Ordering::Release);
                        clock.epoch.fetch_add(2, Ordering::AcqRel);
                        structural = false;
                        ready.store(true, Ordering::Release);
                    }
                    let Ok(packet) = receive.pop() else {
                        // Without chains the callback sends nothing; poll for new chains
                        // slowly. With chains, a packet arrives once per block.
                        std::thread::sleep(if delay == 0 { idle * 8 } else { idle });
                        continue;
                    };
                    let RoutingPacket {
                        at,
                        epoch: packet_epoch,
                        transport,
                        direct,
                        buses: mut bus_frames,
                    } = packet;
                    let epoch = clock.epoch.load(Ordering::Acquire);
                    if packet_epoch != epoch || !epoch.is_multiple_of(2) || delay == 0 {
                        let _ = free_send.push(bus_frames);
                        continue;
                    }
                    let now = clock.played.load(Ordering::Acquire);
                    if at + lead + BLOCK as u64 <= now {
                        let _ = free_send.push(bus_frames);
                        continue;
                    }
                    let position = at;
                    let deadline = Instant::now() + clock.budget(budget);
                    let mut restart = false;
                    let mut sum = direct.map(|frame| direct_delay.apply(frame));
                    for (index, worker) in buses.iter_mut().enumerate() {
                        let trim = Matrix::trim(mix.buses()[index].trim);
                        for frame in &mut bus_frames[index] {
                            *frame = trim.apply(*frame);
                        }
                        if worker
                            .processor
                            .process(position, &mut bus_frames[index], deadline)
                        {
                            worker.latency = worker.processor.latency();
                            restart = true;
                            break;
                        }
                        for frame in &mut bus_frames[index] {
                            *frame = worker.delay.apply(*frame);
                        }
                        worker
                            .ramp
                            .set(mix.buses()[index].matrix, (rate / 200).max(1));
                        let mut peak = [0.0; 2];
                        for (out, frame) in sum.iter_mut().zip(bus_frames[index]) {
                            let wet = worker.ramp.apply(frame);
                            accumulate(&mut peak, wet);
                            out[0] += wet[0];
                            out[1] += wet[1];
                        }
                        clock.bus_meters[index].publish(0, peak);
                    }
                    if restart {
                        let _ = free_send.push(bus_frames);
                        structural = true;
                        continue;
                    }
                    if master.process(position, &mut sum, deadline) {
                        let _ = free_send.push(bus_frames);
                        structural = true;
                        continue;
                    }
                    let _ = send.push(Packet {
                        at: at.saturating_add(lead),
                        epoch,
                        token: 0,
                        transport,
                        frames: sum,
                    });
                    let _ = free_send.push(bus_frames);
                }
            })?;
        Ok((
            Self {
                stop,
                initialized,
                worker: Some(worker),
            },
            RoutingInput {
                lead,
                bound,
                input,
                output,
                free: free_receive,
                next: None,
                pending: RoutingPacket {
                    at: 0,
                    epoch: 0,
                    transport: 0,
                    direct: [[0.0; 2]; BLOCK],
                    buses: bus_buffer(),
                },
                spare: Some(bus_buffer()),
                dry,
                hit: false,
            },
        ))
    }

    pub(super) fn stop(&mut self) {
        self.stop.store(true, Ordering::Release);
        if let Some(worker) = self.worker.take() {
            let _ = worker.join();
        }
    }
}

impl Drop for RoutingBroker {
    fn drop(&mut self) {
        self.stop();
    }
}
