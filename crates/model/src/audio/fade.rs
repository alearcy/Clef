//! T27 (D70): fades and crossfades of audio parts.
//!
//! A fade is a length in sample frames and a curve. A crossfade is remembered on the edge of the
//! upper part that lies inside a lower part (a [`Joint`]); while it is on, the two parts play
//! summed across the overlap, the lower fading out and the upper fading in. Its length is always
//! the overlap. Drawing and playback both use [`Curve::rise`], so the curve drawn is what plays.

use serde::{Deserialize, Serialize};
use std::f64::consts::{FRAC_PI_2, PI};

/// The four fade shapes (D70). A new fade is Convex.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum Curve {
    Linear,
    #[default]
    Convex,
    Concave,
    SCurve,
}

impl Curve {
    pub const ALL: [Self; 4] = [Self::Linear, Self::Convex, Self::Concave, Self::SCurve];

    pub fn label(self) -> &'static str {
        match self {
            Self::Linear => "Linear",
            Self::Convex => "Convex",
            Self::Concave => "Concave",
            Self::SCurve => "S-curve",
        }
    }

    /// The gain of a fade in at `x` (0 at the fade's start, 1 at its end). A fade out at `x`
    /// plays `rise(1 - x)`.
    pub fn rise(self, x: f64) -> f64 {
        let x = x.clamp(0.0, 1.0);
        match self {
            Self::Linear => x,
            Self::Convex => (x * FRAC_PI_2).sin(),
            Self::Concave => 1.0 - (x * FRAC_PI_2).cos(),
            Self::SCurve => (1.0 - (x * PI).cos()) * 0.5,
        }
    }
}

/// Crossfade shapes: Equal power keeps uncorrelated material steady, Equal gain correlated.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum XShape {
    #[default]
    EqualPower,
    EqualGain,
}

impl XShape {
    pub fn label(self) -> &'static str {
        match self {
            Self::EqualPower => "Equal power",
            Self::EqualGain => "Equal gain",
        }
    }

    /// Both sides of the crossfade use this curve, mirrored: sin/cos for Equal power.
    pub fn curve(self) -> Curve {
        match self {
            Self::EqualPower => Curve::Convex,
            Self::EqualGain => Curve::Linear,
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Fade {
    pub frames: u64,
    #[serde(default)]
    pub curve: Curve,
}

impl Fade {
    pub const NONE: Self = Self {
        frames: 0,
        curve: Curve::Convex,
    };

    pub fn new(frames: u64, curve: Curve) -> Self {
        Self { frames, curve }
    }

    pub fn is_none(&self) -> bool {
        self.frames == 0
    }
}

/// A crossfade remembered at an upper part's edge: the overlap it was made for, whether it is
/// on (off = the upper part covers the overlap), and its shape.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Joint {
    pub overlap: u64,
    #[serde(default = "yes", skip_serializing_if = "is_true")]
    pub on: bool,
    #[serde(default)]
    pub shape: XShape,
}

fn yes() -> bool {
    true
}

fn is_true(value: &bool) -> bool {
    *value
}

impl Joint {
    pub fn new(overlap: u64) -> Self {
        Self {
            overlap,
            on: true,
            shape: XShape::EqualPower,
        }
    }
}

/// A gain ramp on the song's sample timeline: rising from 0 to 1 or falling from 1 to 0 over
/// `[start, start + len)`; before and after it the gain holds its end value.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Ramp {
    pub start: u64,
    pub len: u64,
    pub rising: bool,
    pub curve: Curve,
}

impl Ramp {
    pub fn rising(start: u64, len: u64, curve: Curve) -> Self {
        Self {
            start,
            len,
            rising: true,
            curve,
        }
    }

    pub fn falling(end: u64, len: u64, curve: Curve) -> Self {
        Self {
            start: end.saturating_sub(len),
            len,
            rising: false,
            curve,
        }
    }

    pub fn gain(&self, frame: u64) -> f64 {
        if self.len == 0 {
            return if (frame >= self.start) == self.rising {
                1.0
            } else {
                0.0
            };
        }
        let x = (frame as f64 - self.start as f64 + 0.5) / self.len as f64;
        if self.rising {
            self.curve.rise(x)
        } else {
            self.curve.rise(1.0 - x)
        }
    }
}

/// Tenths of a decibel to a linear gain.
pub fn db_gain(tenths: i16) -> f64 {
    10f64.powf(f64::from(tenths) / 200.0)
}

/// D70's fixed lengths: the anti-click edge and the Crossfade Selected Parts extension.
pub const ANTI_CLICK_MS: u64 = 5;
pub const CROSSFADE_EXTEND_MS: u64 = 10;
/// T27: the Comp crossfade default and range.
pub const COMP_CROSSFADE_DEFAULT_MS: u16 = 10;
pub const COMP_CROSSFADE_MAX_MS: u16 = 200;
/// Audio clip and region gain range in tenths of a dB.
pub const CLIP_GAIN: std::ops::RangeInclusive<i16> = -300..=120;

pub fn ms_frames(ms: u64, rate: u32) -> u64 {
    ms * u64::from(rate) / 1000
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn curves_start_at_zero_end_at_one_and_crossfades_keep_their_sum() {
        for curve in Curve::ALL {
            assert_eq!(curve.rise(0.0), 0.0);
            assert!((curve.rise(1.0) - 1.0).abs() < 1e-12);
        }
        for x in [0.1, 0.33, 0.5, 0.9] {
            let power = XShape::EqualPower.curve();
            let sum = power.rise(x).powi(2) + power.rise(1.0 - x).powi(2);
            assert!((sum - 1.0).abs() < 1e-12, "equal power at {x}");
            let gain = XShape::EqualGain.curve();
            assert!((gain.rise(x) + gain.rise(1.0 - x) - 1.0).abs() < 1e-12);
        }
    }

    #[test]
    fn ramps_hold_their_end_values_outside_and_zero_is_a_step() {
        let up = Ramp::rising(100, 10, Curve::Linear);
        assert_eq!(up.gain(50), 0.0);
        assert_eq!(up.gain(200), 1.0);
        assert!((up.gain(104) - 0.45).abs() < 1e-12);
        let down = Ramp::falling(110, 10, Curve::Linear);
        assert_eq!(down.gain(50), 1.0);
        assert_eq!(down.gain(110), 0.0);
        assert!(
            (up.gain(105) + down.gain(105) - 1.0).abs() < 1e-12,
            "sample centres mirror"
        );
        let step = Ramp::rising(100, 0, Curve::Linear);
        assert_eq!((step.gain(99), step.gain(100)), (0.0, 1.0));
        assert!((db_gain(-60) - 0.501_187).abs() < 1e-5);
    }
}
