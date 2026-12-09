//! Shared selected-track MIDI delivery and capture, with caller-owned timestamping.
use super::*;

pub(super) struct MidiSink {
    clock: Arc<Clock>,
    senders: Vec<Producer<Input>>,
    capture: Producer<Captured>,
    owners: [u64; 16 * 128],
}
impl MidiSink {
    pub(super) fn new(
        clock: Arc<Clock>,
        senders: Vec<Producer<Input>>,
        capture: Producer<Captured>,
    ) -> Self {
        Self {
            clock,
            senders,
            capture,
            owners: [u64::MAX; 16 * 128],
        }
    }
    pub(super) fn receive(
        &mut self,
        bytes: &[u8],
        stamp: impl FnOnce(&Clock) -> Option<(u64, u64)>,
    ) -> bool {
        if self.clock.silence.load(Ordering::Acquire) {
            return false;
        }
        let Some(bytes) = channel_message(bytes) else {
            return false;
        };
        let revision = self.clock.revision.load(Ordering::Acquire);
        let selected = self.clock.selected.load(Ordering::Acquire);
        if let Some(index) = control_index(bytes) {
            self.clock.controls[index].store(
                u32::from_le_bytes([bytes[0], bytes[1], bytes[2], 0]),
                Ordering::Release,
            );
        }
        if !belongs_to_selection(&mut self.owners, bytes, revision) {
            return false;
        }
        if selected == 0 {
            return false;
        }
        if let Some((slot, stats)) = self.clock.tracks.iter().enumerate().find(|(_, s)| {
            s.id.load(Ordering::Acquire) == selected && s.active.load(Ordering::Acquire)
        }) {
            let token = stats.token.load(Ordering::Acquire);
            if revision != self.clock.revision.load(Ordering::Acquire) {
                return false;
            }
            let Some((at, output_latency)) = stamp(&self.clock) else {
                return false;
            };
            let capture_epoch = self.clock.capture_epoch.load(Ordering::SeqCst);
            if capture_epoch % 2 == 1
                && self.clock.capture_target.load(Ordering::Acquire) == selected
                && capture_message(bytes)
            {
                self.clock.capture_writing.store(true, Ordering::SeqCst);
                if self.clock.capture_epoch.load(Ordering::SeqCst) == capture_epoch
                    && !self.clock.capture_overflow.load(Ordering::Acquire)
                {
                    let heard = at.saturating_sub(output_latency);
                    if self.capture.push(Captured { at: heard, bytes }).is_err() {
                        self.clock.capture_overflow.store(true, Ordering::Release);
                    }
                }
                self.clock.capture_writing.store(false, Ordering::SeqCst);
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
                return true;
            }
        }
        false
    }
}
