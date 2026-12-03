//! Live MIDI routing to the selected track.
//!
//! The CoreMIDI input callback routes every message through [`MidiRouter`]: it keeps the
//! controller state, applies the selected-track and note-ownership rules, writes the capture
//! ring while a MIDI take records and queues the message for the selected track's broker.
//! The caller supplies the message's output position and output latency; CoreMIDI derives
//! them from the wall clock and the last device callback. No allocation, lock or I/O.
use super::{Clock, Input};
use crate::{
    live::channel_message,
    recording::{Captured, capture_message, control_index},
};
use rtrb::Producer;
use std::sync::{Arc, atomic::Ordering};

/// Routes live MIDI messages to the selected track's broker and the capture ring.
pub(super) struct MidiRouter {
    state: Arc<Clock>,
    owners: [u64; 16 * 128],
    senders: Vec<Producer<Input>>,
    capture_tx: Producer<Captured>,
}

impl MidiRouter {
    pub(super) fn new(
        state: Arc<Clock>,
        senders: Vec<Producer<Input>>,
        capture_tx: Producer<Captured>,
    ) -> Self {
        Self {
            state,
            owners: [u64::MAX; 16 * 128],
            senders,
            capture_tx,
        }
    }

    /// Route one message. `position` returns the output frame and the output latency of the
    /// message; it is called only once the message is accepted for the selected track.
    pub(super) fn route(
        &mut self,
        bytes: &[u8],
        position: impl FnOnce(&Clock) -> Option<(u64, u64)>,
    ) {
        let state = &*self.state;
        if state.silence.load(Ordering::Acquire) {
            return;
        }
        let Some(bytes) = channel_message(bytes) else {
            return;
        };
        let revision = state.revision.load(Ordering::Acquire);
        let selected = state.selected.load(Ordering::Acquire);
        if let Some(index) = control_index(bytes) {
            state.controls[index].store(
                u32::from_le_bytes([bytes[0], bytes[1], bytes[2], 0]),
                Ordering::Release,
            );
        }
        if !belongs_to_selection(&mut self.owners, bytes, revision) {
            return;
        }
        if selected == 0 {
            return;
        }
        if let Some((slot, stats)) = state.tracks.iter().enumerate().find(|(_, s)| {
            s.id.load(Ordering::Acquire) == selected && s.active.load(Ordering::Acquire)
        }) {
            let token = stats.token.load(Ordering::Acquire);
            if revision != state.revision.load(Ordering::Acquire) {
                return;
            }
            let Some((at, output_latency)) = position(state) else {
                return;
            };
            let capture_epoch = state.capture_epoch.load(Ordering::SeqCst);
            if capture_epoch % 2 == 1
                && state.capture_target.load(Ordering::Acquire) == selected
                && capture_message(bytes)
            {
                state.capture_writing.store(true, Ordering::SeqCst);
                if state.capture_epoch.load(Ordering::SeqCst) == capture_epoch
                    && !state.capture_overflow.load(Ordering::Acquire)
                {
                    let heard = at.saturating_sub(output_latency);
                    if self.capture_tx.push(Captured { at: heard, bytes }).is_err() {
                        state.capture_overflow.store(true, Ordering::Release);
                    }
                }
                state.capture_writing.store(false, Ordering::SeqCst);
            }
            if self.senders[slot]
                .push(Input {
                    at,
                    revision,
                    token,
                    bytes,
                })
                .is_err()
            {
                stats.midi_dropped.fetch_add(1, Ordering::Relaxed);
                stats.release.store(true, Ordering::Release);
            } else {
                stats.midi_received.fetch_add(1, Ordering::Relaxed);
            }
        }
    }
}

pub(super) fn belongs_to_selection(
    owners: &mut [u64; 16 * 128],
    bytes: [u8; 3],
    revision: u64,
) -> bool {
    let kind = bytes[0] & 0xf0;
    let key = usize::from(bytes[0] & 15) * 128 + usize::from(bytes[1]);
    if kind == 0x80 || kind == 0x90 && bytes[2] == 0 {
        if owners[key] != revision {
            return false;
        }
        owners[key] = u64::MAX;
    } else if kind == 0x90 {
        owners[key] = revision;
    }
    true
}
