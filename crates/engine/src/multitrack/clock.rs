//! The shared clock of the multitrack engine and the per-track statistics it publishes.
//! Moved from `multitrack.rs` by T53 without behavior changes.
use super::*;

#[derive(Default)]
pub struct TrackStats {
    pub id: AtomicU64,
    pub(super) active: AtomicBool,
    pub(super) ready_at: AtomicU64,
    pub(super) token: AtomicU64,
    pub latency: AtomicU32,
    pub misses: AtomicU64,
    pub transition_frames: AtomicU64,
    pub stale: AtomicU64,
    pub failed: AtomicBool,
    pub max_rpc_us: AtomicU64,
    pub max_worker_us: AtomicU64,
    pub processed: AtomicU64,
    pub peak: AtomicU32,
    pub(super) meter: MeterPeak,
    pub midi_delivered: AtomicU64,
    pub midi_received: AtomicU64,
    pub midi_dropped: AtomicU64,
    pub playback_dropped: AtomicU64,
    pub playback_blocks: AtomicU64,
    /// T14: audio-track blocks the disk reader had not prepared in time (played as silence).
    pub disk_late: AtomicU64,
    pub error: std::sync::Mutex<Option<String>>,
    pub(super) release: AtomicBool,
    pub(super) audition: AtomicU32,
    pub(super) mute_recording: AtomicBool,
    pub(super) trim: AtomicU32,
    pub(super) bypass: AtomicBool,
    /// T14: low-latency input monitoring of an audio track: 0 is off, else bit 31 set, bit 30
    /// for a stereo pair, and the first input channel in the low 16 bits.
    pub(super) monitor: AtomicU32,
    /// T14: input monitoring through the track's inserts on the render-ahead path, same
    /// encoding as `monitor`.
    pub(super) monitor_inserts: AtomicU32,
}
impl TrackStats {
    pub fn take_meter(&self) -> Frame {
        self.meter.take(self.token.load(Ordering::Acquire))
    }
}
pub struct Clock {
    pub(super) origin: Instant,
    pub(super) anchor_sequence: AtomicU64,
    pub(super) anchor_frame: AtomicU64,
    pub(super) anchor_ns: AtomicU64,
    pub silence: Arc<AtomicBool>,
    pub tracks: Vec<Arc<TrackStats>>,
    pub played: AtomicU64,
    /// T53: the tracks live MIDI reaches, with their routes.
    pub(super) listeners: midi_input::Listeners,
    pub(super) epoch: AtomicU64,
    /// T38: bumped when a track joins the graph; the callback echoes the value it saw at the
    /// start of a callback in which every active track and the routing delivered packets of
    /// the current epoch, and stores that epoch in `aligned_epoch`.
    pub(super) alignment_change: AtomicU64,
    pub(super) aligned_change: AtomicU64,
    pub(super) aligned_epoch: AtomicU64,
    pub latency: AtomicU32,
    pub clipped: AtomicU64,
    pub(super) master_meter: MeterPeak,
    pub errors: AtomicU64,
    pub transitions: AtomicU64,
    pub(super) latency_update: std::sync::Mutex<()>,
    pub callbacks: AtomicU64,
    pub min_callback: AtomicU64,
    pub max_callback: AtomicU64,
    pub(super) timeline: Published,
    pub(super) record_window: Published,
    pub(super) record_end: AtomicU64,
    /// T53: the tracks a MIDI capture records.
    pub(super) capturing: midi_input::Capturing,
    pub(super) capture_epoch: AtomicU64,
    pub(super) capture_overflow: AtomicBool,
    pub(super) capture_writing: AtomicBool,
    pub(super) output_latency: AtomicU64,
    pub(super) playback_generation: AtomicU64,
    pub(super) plan_revision: AtomicU64,
    pub(super) has_plans: AtomicBool,
    pub(super) plans: Mutex<HashMap<u64, Arc<Plan>>>,
    /// T14: what each audio track plays, and whether any of them plays anything.
    pub(super) audio: Arc<crate::disk::Plans>,
    /// T14: the recent input on the output clock, once an input runs.
    pub(super) input_history: std::sync::OnceLock<Arc<crate::input::History>>,
    /// T14 R21: per callback, the rendered position, the input frames written by then and the
    /// device's output latency (a sequence lock: odd while the callback writes).
    pub(super) input_anchor: [AtomicU64; 4],
    pub(super) has_audio: AtomicBool,
    pub(super) controls: midi_input::Controls,
    pub(super) insert_chains: Mutex<HashMap<Target, Arc<Chain>>>,
    pub(super) routing_mix: Mutex<Arc<PreparedMix>>,
    pub(super) bus_ids: [AtomicU64; MAX_TRACKS],
    pub(super) bus_meters: [MeterPeak; MAX_TRACKS],
    pub(super) bus_count: AtomicU64,
    pub(super) master_delay: AtomicU32,
    pub(super) audition_activity: AtomicBool,
    /// Transport panic count; track workers release every voice when it changes.
    pub(super) panics: AtomicU64,
    /// T20: driven by a manual driver instead of a device; worker deadlines use
    /// `manual_budget` (by default `driver::MANUAL_BUDGET`, in nanoseconds) so only injected
    /// lateness can make a block late.
    pub(super) manual: bool,
    pub(super) manual_budget: AtomicU64,
    /// T20: routing packets the routing worker has finished with (processed or discarded).
    pub(super) routing_done: AtomicU64,
}
impl Clock {
    /// The time a worker may spend on one block: `normal` on a device, the bounded manual
    /// budget under a manual driver.
    pub(super) fn budget(&self, normal: Duration) -> Duration {
        if self.manual {
            Duration::from_nanos(self.manual_budget.load(Ordering::Relaxed))
        } else {
            normal
        }
    }

    pub fn take_master_meter(&self) -> Frame {
        self.master_meter.take(0)
    }

    pub(super) fn routing_mix(&self) -> Arc<PreparedMix> {
        self.routing_mix
            .lock()
            .unwrap_or_else(|error| error.into_inner())
            .clone()
    }

    pub(super) fn set_routing_mix(&self, mix: PreparedMix) {
        let bus_count = mix.bus_len();
        for (index, slot) in self.bus_ids.iter().enumerate() {
            let id = mix.bus_id(index).unwrap_or(0);
            slot.store(id, Ordering::Release);
            if index < bus_count {
                let _ = self.bus_meters[index].take(0);
            }
        }
        self.bus_count.store(bus_count as u64, Ordering::Release);
        *self
            .routing_mix
            .lock()
            .unwrap_or_else(|error| error.into_inner()) = Arc::new(mix);
    }

    pub fn bus_meters(&self) -> Vec<(u64, Frame)> {
        let count = self.bus_count.load(Ordering::Acquire) as usize;
        self.bus_ids
            .iter()
            .take(count.min(MAX_TRACKS))
            .enumerate()
            .filter_map(|(index, id)| {
                let id = id.load(Ordering::Acquire);
                (id != 0).then(|| (id, self.bus_meters[index].take(0)))
            })
            .collect()
    }

    pub(super) fn new() -> Self {
        Self {
            origin: Instant::now(),
            anchor_sequence: AtomicU64::new(0),
            anchor_frame: AtomicU64::new(0),
            anchor_ns: AtomicU64::new(0),
            silence: Arc::new(AtomicBool::new(false)),
            tracks: (0..MAX_TRACKS)
                .map(|_| Arc::new(TrackStats::default()))
                .collect(),
            played: AtomicU64::new(0),
            listeners: Default::default(),
            epoch: AtomicU64::new(0),
            alignment_change: AtomicU64::new(0),
            aligned_change: AtomicU64::new(u64::MAX),
            aligned_epoch: AtomicU64::new(u64::MAX),
            latency: AtomicU32::new(0),
            clipped: AtomicU64::new(0),
            master_meter: MeterPeak::default(),
            errors: AtomicU64::new(0),
            transitions: AtomicU64::new(0),
            latency_update: std::sync::Mutex::new(()),
            callbacks: AtomicU64::new(0),
            min_callback: AtomicU64::new(u64::MAX),
            max_callback: AtomicU64::new(0),
            timeline: Published::default(),
            record_window: Published::default(),
            record_end: AtomicU64::new(u64::MAX),
            capturing: Default::default(),
            capture_epoch: AtomicU64::new(0),
            capture_overflow: AtomicBool::new(false),
            capture_writing: AtomicBool::new(false),
            output_latency: AtomicU64::new(0),
            playback_generation: AtomicU64::new(0),
            plan_revision: AtomicU64::new(0),
            has_plans: AtomicBool::new(false),
            plans: Mutex::new(HashMap::new()),
            audio: Arc::default(),
            input_history: std::sync::OnceLock::new(),
            input_anchor: std::array::from_fn(|_| AtomicU64::new(0)),
            has_audio: AtomicBool::new(false),
            controls: Default::default(),
            insert_chains: Mutex::default(),
            routing_mix: Mutex::new(Arc::new(PreparedMix::default())),
            panics: AtomicU64::new(0),
            bus_ids: std::array::from_fn(|_| AtomicU64::new(0)),
            bus_meters: std::array::from_fn(|_| MeterPeak::default()),
            bus_count: AtomicU64::new(0),
            master_delay: AtomicU32::new(0),
            audition_activity: AtomicBool::new(false),
            manual: false,
            manual_budget: AtomicU64::new(driver::MANUAL_BUDGET.as_nanos() as u64),
            routing_done: AtomicU64::new(0),
        }
    }
    pub(super) fn event_position(&self, now_ns: u64, rate: u32) -> Option<(u64, u64)> {
        // One writer (the device callback); bounded retry on the MIDI thread.
        for _ in 0..3 {
            let version = self.anchor_sequence.load(Ordering::Acquire);
            if version == 0 {
                return None;
            }
            if !version.is_multiple_of(2) {
                continue;
            }
            let frame = self.anchor_frame.load(Ordering::Relaxed);
            let at = self.anchor_ns.load(Ordering::Relaxed);
            let latency = self.output_latency.load(Ordering::Relaxed);
            std::sync::atomic::fence(Ordering::Acquire);
            if version == self.anchor_sequence.load(Ordering::Acquire) {
                let delta =
                    u128::from(now_ns.saturating_sub(at)) * u128::from(rate) / 1_000_000_000;
                return Some((
                    frame.saturating_add(delta.min(u128::from(u64::MAX)) as u64),
                    latency,
                ));
            }
        }
        Some((
            self.played.load(Ordering::Acquire),
            self.output_latency.load(Ordering::Relaxed),
        ))
    }
    /// Live MIDI reaches track `id` (0 for none) from every input and channel.
    pub fn select(&self, id: u64) {
        let listeners = [midi_input::Listener {
            id,
            route: midi_input::LiveRoute::ALL,
        }];
        self.set_listeners(if id == 0 { &[] } else { &listeners });
    }
    /// T53: publish the tracks live MIDI reaches. A track that stops listening releases its
    /// live notes and controllers; the Note Off of a note it still sounds reaches it anyway.
    pub fn set_listeners(&self, listeners: &[midi_input::Listener]) {
        let previous = self.listeners.current();
        if previous == listeners {
            return;
        }
        self.listeners.set(listeners);
        for left in previous
            .iter()
            .filter(|old| listeners.iter().all(|new| new.id != old.id))
        {
            if let Some(stats) = self
                .tracks
                .iter()
                .find(|stats| stats.id.load(Ordering::Acquire) == left.id)
            {
                stats.release.store(true, Ordering::Release);
            }
        }
    }
    /// T53: the published listeners.
    pub fn listeners(&self) -> Vec<midi_input::Listener> {
        self.listeners.current()
    }
    pub(super) fn aligned(&self) -> bool {
        let epoch = self.epoch.load(Ordering::Acquire);
        epoch.is_multiple_of(2)
            && self.aligned_epoch.load(Ordering::Acquire) == epoch
            && self.aligned_change.load(Ordering::Acquire)
                == self.alignment_change.load(Ordering::Acquire)
    }
    pub(super) fn refresh_latency(&self) {
        let _update = self
            .latency_update
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let max = self
            .tracks
            .iter()
            .filter(|s| s.active.load(Ordering::Acquire))
            .map(|s| s.latency.load(Ordering::Acquire))
            .max()
            .unwrap_or(0);
        if self.latency.load(Ordering::Acquire) != max {
            self.epoch.fetch_add(1, Ordering::AcqRel);
            self.latency.store(max, Ordering::Release);
            self.epoch.fetch_add(1, Ordering::AcqRel);
        }
    }

    pub(super) fn chain(&self, target: Target) -> Option<Arc<Chain>> {
        self.insert_chains
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .get(&target)
            .cloned()
    }

    pub(super) fn total_latency(&self) -> u64 {
        u64::from(self.latency.load(Ordering::Acquire))
            + u64::from(self.master_delay.load(Ordering::Acquire))
    }
}
