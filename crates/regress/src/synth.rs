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

/// M4: channels of the synthetic audio input.
pub const INPUT_CHANNELS: usize = 4;
/// Input samples are 22-bit values in [-2^21, 2^21), a quarter of 24-bit full scale, so the
/// recorder's 24-bit integer conversion keeps them exact.
const INPUT_BITS: u32 = 22;
const INPUT_MASK: u64 = (1 << INPUT_BITS) - 1;
/// An odd multiplier: frame → value is a bijection for the first 2^22 frames of a channel
/// (87 s at 48 kHz), so neighbouring frames always differ and a value names its frame.
const INPUT_STEP: u64 = 0x0029_A3C5;

fn input_offset(seed: u64, channel: usize) -> u64 {
    let mut random = Lcg::new(seed ^ (channel as u64).wrapping_mul(0x9E37_79B9_7F4A_7C15));
    u64::from(random.next_u32()) & INPUT_MASK
}

fn input_inverse() -> u64 {
    // Newton's iteration for the inverse of an odd number modulo 2^64.
    let mut inverse = INPUT_STEP;
    for _ in 0..6 {
        inverse = inverse.wrapping_mul(2u64.wrapping_sub(INPUT_STEP.wrapping_mul(inverse)));
    }
    inverse & INPUT_MASK
}

/// M4: the 24-bit integer sample of input `channel` captured while output frame `frame` was
/// heard. Seeded per channel, so a channel swap or a misplaced frame changes the value.
pub fn input_value(seed: u64, channel: usize, frame: u64) -> i32 {
    let value = frame
        .wrapping_mul(INPUT_STEP)
        .wrapping_add(input_offset(seed, channel))
        & INPUT_MASK;
    value as i32 - (1 << (INPUT_BITS - 1))
}

/// M4: the output frame (modulo 2^22) whose input sample of `channel` is `value`.
pub fn input_frame(seed: u64, channel: usize, value: i32) -> u64 {
    let raw = (i64::from(value) + (1 << (INPUT_BITS - 1))) as u64 & INPUT_MASK;
    raw.wrapping_sub(input_offset(seed, channel))
        .wrapping_mul(input_inverse())
        & INPUT_MASK
}

/// M4: the synthetic input a test instance's driver writes, as `f32` samples.
pub fn input(seed: u64) -> clef_engine::input::SyntheticAudio {
    clef_engine::input::SyntheticAudio {
        channels: INPUT_CHANNELS,
        signal: std::sync::Arc::new(move |frame, channel| {
            input_value(seed, channel, frame) as f32 / 8_388_608.0
        }),
    }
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
    fn input_values_name_their_frame_and_channel() {
        for channel in 0..INPUT_CHANNELS {
            for frame in [0, 1, 2, 47_999, 1 << 21, INPUT_MASK] {
                let value = input_value(9, channel, frame);
                assert!((-(1 << 21)..(1 << 21)).contains(&value));
                assert_eq!(input_frame(9, channel, value), frame);
                // The recorder's 24-bit conversion keeps the value.
                let float = value as f32 / 8_388_608.0;
                assert_eq!((float * 8_388_607.0).round() as i32, value);
            }
            assert_ne!(input_value(9, channel, 5), input_value(9, channel, 6));
        }
        assert_ne!(input_value(9, 0, 5), input_value(9, 1, 5));
        assert_ne!(input_value(9, 0, 5), input_value(10, 0, 5));
    }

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
