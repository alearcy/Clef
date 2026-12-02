//! Deterministic synthetic sources: seeded audio media and MIDI note patterns.
//!
//! Every value derives from an explicit seed and integer arithmetic, so the same scenario
//! produces the same media and events on every run and machine.
use clef_model::midi::{Event, EventChange, Message};

/// A 64-bit linear congruential generator (Knuth MMIX constants). Not for cryptography.
#[derive(Clone, Debug)]
pub struct Lcg(u64);

impl Lcg {
    pub fn new(seed: u64) -> Self {
        Self(seed)
    }

    pub fn next_u32(&mut self) -> u32 {
        self.0 = self
            .0
            .wrapping_mul(6_364_136_223_846_793_005)
            .wrapping_add(1_442_695_040_888_963_407);
        (self.0 >> 32) as u32
    }
}

/// Largest 24-bit sample magnitude used, a quarter of full scale.
const LEVEL: i32 = 1 << 21;

/// Stereo 24-bit media: `frames` frames of seeded noise, shaped by a linear fade in and out
/// over `fade` frames and with the right channel at half the left's amplitude and inverted
/// polarity, so channel swaps and polarity errors change the rendered audio. Integer samples
/// decode to exactly representable `f32` values.
pub fn media(seed: u64, frames: usize, fade: usize) -> Vec<[i32; 2]> {
    let mut random = Lcg::new(seed);
    (0..frames)
        .map(|index| {
            let noise = (random.next_u32() >> 8) as i32 - (1 << 23);
            let edge = index.min(frames - 1 - index).min(fade) as i64;
            let shaped = i64::from(noise) * i64::from(LEVEL) / (1 << 23);
            let left = if fade == 0 {
                shaped
            } else {
                shaped * edge / fade as i64
            } as i32;
            [left, -(left / 2)]
        })
        .collect()
}

/// One note on zero-based MIDI `channel` (0-15) of `key` and `velocity` from `tick` to `end`.
pub fn note(tick: u64, end: u64, channel: u8, key: u8, velocity: u8) -> EventChange {
    EventChange::Insert(Event {
        tick,
        order: 0,
        message: Message::Note {
            channel,
            key,
            velocity,
            end,
            release: 0,
            release_order: 0,
        },
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn media_is_reproducible_bounded_and_seed_dependent() {
        let a = media(7, 4_000, 400);
        assert_eq!(a, media(7, 4_000, 400));
        assert_ne!(a, media(8, 4_000, 400));
        assert_eq!(a[0], [0, 0]);
        assert!(a.iter().all(|f| f[0].abs() <= LEVEL && f[1] == -(f[0] / 2)));
        assert!(a.iter().any(|f| f[0].abs() > LEVEL / 2));
    }
}
