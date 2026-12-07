//! Live MIDI routing to the listening tracks (T53).
//!
//! Every CoreMIDI input callback, and the manual driver, routes each message through the one
//! [`MidiRouter`], tagged with the index of its input. The router keeps the controller state
//! of every input, delivers the message to each listening track whose route accepts its input
//! and channel, writes the capture ring for each of those tracks while a MIDI take records,
//! and remembers which tracks received each Note On so the matching Note Off reaches them even
//! when routes or arm states change in between. The caller supplies the message's output
//! position and output latency; CoreMIDI derives them from the wall clock and the last device
//! callback. No allocation, I/O or formatting: at most one queue push per listening track and
//! one capture push per capturing track.
use super::{Clock, Input};
use crate::{
    live::channel_message,
    recording::{CONTROLS, Captured, capture_message, control_index},
};
use clef_model::project::{MAX_MIDI_INPUTS, MAX_TRACKS};
use rtrb::Producer;
use std::sync::{
    Arc,
    atomic::{AtomicU32, AtomicU64, Ordering},
};

const KEYS: usize = 16 * 128;
const ALL: u8 = 0xff;
const UNAVAILABLE: u8 = 0xfe;

/// Which input a track listens to.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum InputFilter {
    /// Every open input.
    All,
    /// One input, by its index in the enabled list.
    Input(u8),
    /// The track's device is not open: it receives nothing.
    Unavailable,
}

/// Where a listening track takes its MIDI from.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct LiveRoute {
    pub input: InputFilter,
    /// A zero-based MIDI channel; `None` is all channels.
    pub channel: Option<u8>,
}

impl LiveRoute {
    pub const ALL: Self = Self {
        input: InputFilter::All,
        channel: None,
    };

    fn encode(self) -> u32 {
        let input = match self.input {
            InputFilter::All => ALL,
            InputFilter::Input(index) => index.min(UNAVAILABLE - 1),
            InputFilter::Unavailable => UNAVAILABLE,
        };
        u32::from(input) << 8 | u32::from(self.channel.map_or(ALL, |channel| channel & 15))
    }

    pub(crate) fn accepts(self, input: u8, channel: u8) -> bool {
        let input_ok = match self.input {
            InputFilter::All => true,
            InputFilter::Input(index) => index == input,
            InputFilter::Unavailable => false,
        };
        input_ok && self.channel.is_none_or(|wanted| wanted == channel)
    }

    fn decode(word: u32) -> Self {
        let [channel, input, ..] = word.to_le_bytes();
        Self {
            input: match input {
                ALL => InputFilter::All,
                UNAVAILABLE => InputFilter::Unavailable,
                index => InputFilter::Input(index),
            },
            channel: (channel != ALL).then_some(channel),
        }
    }
}

/// One listening track: its ID and route.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Listener {
    pub id: u64,
    pub route: LiveRoute,
}

/// The tracks live MIDI reaches, published by the session and read by the router. A sequence
/// counter (odd while the session writes) lets the router read a consistent table.
pub(super) struct Listeners {
    sequence: AtomicU64,
    count: AtomicU64,
    ids: [AtomicU64; MAX_TRACKS],
    routes: [AtomicU32; MAX_TRACKS],
}

impl Default for Listeners {
    fn default() -> Self {
        Self {
            sequence: AtomicU64::new(0),
            count: AtomicU64::new(0),
            ids: std::array::from_fn(|_| AtomicU64::new(0)),
            routes: std::array::from_fn(|_| AtomicU32::new(0)),
        }
    }
}

impl Listeners {
    /// Publish a new table. Only the session writes it.
    pub(super) fn set(&self, listeners: &[Listener]) {
        let count = listeners.len().min(MAX_TRACKS);
        self.sequence.fetch_add(1, Ordering::AcqRel);
        for (index, listener) in listeners[..count].iter().enumerate() {
            self.ids[index].store(listener.id, Ordering::Relaxed);
            self.routes[index].store(listener.route.encode(), Ordering::Relaxed);
        }
        self.count.store(count as u64, Ordering::Relaxed);
        self.sequence.fetch_add(1, Ordering::AcqRel);
    }

    /// The current table, read without allocation into `into`; `None` when the session kept
    /// writing through every bounded retry.
    fn read(&self, into: &mut [(u64, LiveRoute); MAX_TRACKS]) -> Option<usize> {
        for _ in 0..3 {
            let sequence = self.sequence.load(Ordering::Acquire);
            if !sequence.is_multiple_of(2) {
                std::hint::spin_loop();
                continue;
            }
            let count = (self.count.load(Ordering::Relaxed) as usize).min(MAX_TRACKS);
            for (index, slot) in into[..count].iter_mut().enumerate() {
                *slot = (
                    self.ids[index].load(Ordering::Relaxed),
                    LiveRoute::decode(self.routes[index].load(Ordering::Relaxed)),
                );
            }
            std::sync::atomic::fence(Ordering::Acquire);
            if self.sequence.load(Ordering::Acquire) == sequence {
                return Some(count);
            }
        }
        None
    }

    /// The published listeners (session side).
    pub(super) fn current(&self) -> Vec<Listener> {
        let mut table = [(0, LiveRoute::ALL); MAX_TRACKS];
        let count = loop {
            if let Some(count) = self.read(&mut table) {
                break count;
            }
        };
        table[..count]
            .iter()
            .map(|&(id, route)| Listener { id, route })
            .collect()
    }
}

/// The tracks a capture records, with the epoch protocol of T06: the epoch is odd while a
/// capture runs, and `writing` covers one ring push.
pub(super) struct Capturing {
    count: AtomicU64,
    ids: [AtomicU64; MAX_TRACKS],
}

impl Default for Capturing {
    fn default() -> Self {
        Self {
            count: AtomicU64::new(0),
            ids: std::array::from_fn(|_| AtomicU64::new(0)),
        }
    }
}

impl Capturing {
    /// Set the captured tracks while no capture runs (the epoch is even).
    pub(super) fn set(&self, targets: &[u64]) {
        let count = targets.len().min(MAX_TRACKS);
        for (slot, id) in self.ids.iter().zip(&targets[..count]) {
            slot.store(*id, Ordering::Relaxed);
        }
        self.count.store(count as u64, Ordering::Release);
    }

    pub(super) fn clear(&self) {
        self.count.store(0, Ordering::Release);
    }

    pub(super) fn any(&self) -> bool {
        self.count.load(Ordering::Acquire) != 0
    }

    fn contains(&self, id: u64) -> bool {
        let count = (self.count.load(Ordering::Acquire) as usize).min(MAX_TRACKS);
        self.ids[..count]
            .iter()
            .any(|slot| slot.load(Ordering::Relaxed) == id)
    }
}

/// The controller state of every input, and of all inputs together (the latest value from
/// any input), for capture baselines.
pub(super) struct Controls {
    pub(super) any: [AtomicU32; CONTROLS],
    pub(super) inputs: Vec<[AtomicU32; CONTROLS]>,
}

impl Default for Controls {
    fn default() -> Self {
        Self {
            any: std::array::from_fn(|_| AtomicU32::new(0)),
            inputs: (0..MAX_MIDI_INPUTS)
                .map(|_| std::array::from_fn(|_| AtomicU32::new(0)))
                .collect(),
        }
    }
}

impl Controls {
    /// The baseline of a capture on `route`: the state of its input, or of all inputs, on
    /// its channels; other channels are unset.
    pub(super) fn baseline(&self, route: LiveRoute) -> crate::recording::ControllerBaseline {
        let source = match route.input {
            InputFilter::All => Some(&self.any),
            InputFilter::Input(index) => self.inputs.get(usize::from(index)),
            InputFilter::Unavailable => None,
        };
        std::array::from_fn(|index| {
            let Some(source) = source else {
                return [0; 3];
            };
            let [status, key, data, _] = source[index].load(Ordering::Acquire).to_le_bytes();
            if status != 0 && route.channel.is_some_and(|channel| channel != status & 15) {
                return [0; 3];
            }
            [status, key, data]
        })
    }

    fn store(&self, input: u8, bytes: [u8; 3]) {
        if let Some(index) = control_index(bytes) {
            let value = u32::from_le_bytes([bytes[0], bytes[1], bytes[2], 0]);
            self.any[index].store(value, Ordering::Release);
            if let Some(controls) = self.inputs.get(usize::from(input)) {
                controls[index].store(value, Ordering::Release);
            }
        }
    }
}

/// Routes live MIDI messages to the listening tracks' brokers and the capture ring.
pub(super) struct MidiRouter {
    state: Arc<Clock>,
    /// Per input, channel and key: the slots (bit per slot) that received the sounding note.
    owners: Box<[[u128; KEYS]]>,
    senders: Vec<Producer<Input>>,
    capture_tx: Producer<Captured>,
    table: Box<[(u64, LiveRoute); MAX_TRACKS]>,
}

impl MidiRouter {
    pub(super) fn new(
        state: Arc<Clock>,
        senders: Vec<Producer<Input>>,
        capture_tx: Producer<Captured>,
    ) -> Self {
        assert!(state.tracks.len() <= 128, "slot bit sets hold 128 slots");
        Self {
            state,
            owners: vec![[0; KEYS]; MAX_MIDI_INPUTS].into_boxed_slice(),
            senders,
            capture_tx,
            table: Box::new([(0, LiveRoute::ALL); MAX_TRACKS]),
        }
    }

    /// Route one message from `input`. `position` returns the output frame and the output
    /// latency of the message; it is called at most once, when a track accepts the message.
    pub(super) fn route(
        &mut self,
        input: u8,
        bytes: &[u8],
        position: impl FnOnce(&Clock) -> Option<(u64, u64)>,
    ) {
        let Self {
            state,
            owners,
            senders,
            capture_tx,
            table,
        } = self;
        let state = &**state;
        if state.silence.load(Ordering::Acquire) || usize::from(input) >= MAX_MIDI_INPUTS {
            return;
        }
        let Some(bytes) = channel_message(bytes) else {
            return;
        };
        state.controls.store(input, bytes);
        let channel = bytes[0] & 15;
        let key = usize::from(channel) * 128 + usize::from(bytes[1]);
        let kind = bytes[0] & 0xf0;
        let note_off = kind == 0x80 || kind == 0x90 && bytes[2] == 0;
        let mut position = Some(position);
        let mut at = None;
        let mut deliver = |slot: usize| -> bool {
            let stats = &state.tracks[slot];
            if at.is_none() {
                at = position.take().and_then(|position| position(state));
            }
            let Some((at, output_latency)) = at else {
                return false;
            };
            let id = stats.id.load(Ordering::Acquire);
            let capture_epoch = state.capture_epoch.load(Ordering::SeqCst);
            if capture_epoch % 2 == 1 && state.capturing.contains(id) && capture_message(bytes) {
                state.capture_writing.store(true, Ordering::SeqCst);
                if state.capture_epoch.load(Ordering::SeqCst) == capture_epoch
                    && !state.capture_overflow.load(Ordering::Acquire)
                {
                    let heard = at.saturating_sub(output_latency);
                    let captured = Captured {
                        at: heard,
                        bytes,
                        track: id,
                    };
                    if capture_tx.push(captured).is_err() {
                        state.capture_overflow.store(true, Ordering::Release);
                    }
                }
                state.capture_writing.store(false, Ordering::SeqCst);
            }
            let token = stats.token.load(Ordering::Acquire);
            if senders[slot].push(Input { at, token, bytes }).is_err() {
                stats.midi_dropped.fetch_add(1, Ordering::Relaxed);
                stats.release.store(true, Ordering::Release);
            } else {
                stats.midi_received.fetch_add(1, Ordering::Relaxed);
            }
            true
        };
        if note_off {
            let owners = std::mem::take(&mut owners[usize::from(input)][key]);
            for (slot, stats) in state.tracks.iter().enumerate() {
                if owners & 1 << slot != 0 && stats.active.load(Ordering::Acquire) {
                    deliver(slot);
                }
            }
            return;
        }
        let Some(count) = state.listeners.read(table) else {
            return;
        };
        let mut received = 0_u128;
        for index in 0..count {
            let (id, route) = table[index];
            if id == 0 || !route.accepts(input, channel) {
                continue;
            }
            let Some(slot) = state.tracks.iter().position(|stats| {
                stats.id.load(Ordering::Acquire) == id && stats.active.load(Ordering::Acquire)
            }) else {
                continue;
            };
            if received & 1 << slot == 0 && deliver(slot) {
                received |= 1 << slot;
            }
        }
        if kind == 0x90 {
            owners[usize::from(input)][key] |= received;
        }
    }
}
