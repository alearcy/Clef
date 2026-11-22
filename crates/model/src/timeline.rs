use crate::Result;
use serde::{Deserialize, Serialize};

pub const QUARTER: u64 = 960;
pub const MAX_CHANGES: usize = 64;
pub const MAX_BAR: u32 = 16_384;
pub const MAX_TICK: u64 = MAX_BAR as u64 * 16 * 4 * QUARTER;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Tempo {
    pub bar: u32,
    pub bpm: u16,
    pub beats: u8,
    pub unit: u8,
}

impl Tempo {
    pub fn beat_ticks(self) -> u64 {
        4 * QUARTER / u64::from(self.unit)
    }

    pub fn bar_ticks(self) -> u64 {
        self.beat_ticks() * u64::from(self.beats)
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum StopMode {
    #[default]
    KeepPosition,
    ReturnToPlayStart,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct Timeline {
    pub changes: Vec<Tempo>,
    pub loop_range: [u64; 2],
    pub looping: bool,
    pub click: bool,
    /// T14 R19: count-in bars before playback starts, 0 to 2 (a legacy `true` reads as 1).
    #[serde(deserialize_with = "count_in_bars")]
    pub count_in: u8,
    pub stop_mode: StopMode,
    /// T14 R20: the punch range, recorded only while `punch` is on.
    pub punch_range: [u64; 2],
    pub punch: bool,
}

/// The count-in as bars; projects before T14 stored it as on/off.
fn count_in_bars<'de, D: serde::Deserializer<'de>>(
    deserializer: D,
) -> std::result::Result<u8, D::Error> {
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum Stored {
        Legacy(bool),
        Bars(u8),
    }
    Ok(match Stored::deserialize(deserializer)? {
        Stored::Legacy(on) => u8::from(on),
        Stored::Bars(bars) => bars,
    })
}

/// T14: the count-in lengths the transport offers.
pub const COUNT_IN_BARS: [u8; 3] = [0, 1, 2];

impl Default for Timeline {
    fn default() -> Self {
        Self {
            changes: vec![Tempo {
                bar: 1,
                bpm: 120,
                beats: 4,
                unit: 4,
            }],
            loop_range: [0, 16 * QUARTER],
            looping: false,
            click: false,
            count_in: 0,
            stop_mode: StopMode::KeepPosition,
            punch_range: [0, 16 * QUARTER],
            punch: false,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Position {
    pub bar: u32,
    pub beat: u8,
    pub tick: u64,
}

impl Timeline {
    pub fn validate(&self) -> Result<()> {
        if self.changes.first().is_none_or(|change| change.bar != 1)
            || self.changes.len() > MAX_CHANGES
            || self.changes.windows(2).any(|w| w[0].bar >= w[1].bar)
            || self.changes.iter().any(|change| {
                change.bar > MAX_BAR
                    || !(20..=400).contains(&change.bpm)
                    || !(1..=16).contains(&change.beats)
                    || !matches!(change.unit, 1 | 2 | 4 | 8 | 16 | 32)
            })
            || self.loop_range[0] >= self.loop_range[1]
            || self.loop_range[1] > MAX_TICK
        {
            return Err("invalid tempo map or loop range".into());
        }
        if !COUNT_IN_BARS.contains(&self.count_in)
            || self.punch_range[0] >= self.punch_range[1]
            || self.punch_range[1] > MAX_TICK
        {
            return Err("invalid count-in or punch range".into());
        }
        Ok(())
    }

    pub fn sections(&self) -> impl Iterator<Item = (u64, Tempo)> + '_ {
        self.changes.iter().copied().scan(None, |previous, tempo| {
            let tick = previous.map_or(0, |(tick, last): (u64, Tempo)| {
                tick + u64::from(tempo.bar - last.bar) * last.bar_ticks()
            });
            *previous = Some((tick, tempo));
            Some((tick, tempo))
        })
    }

    pub fn section_at(&self, tick: u64) -> (u64, Tempo) {
        self.sections()
            .take_while(|(start, _)| *start <= tick)
            .last()
            .expect("validated timeline starts at tick zero")
    }

    pub fn position(&self, tick: u64) -> Position {
        let (start, tempo) = self.section_at(tick);
        let relative = tick - start;
        Position {
            bar: tempo.bar + (relative / tempo.bar_ticks()) as u32,
            beat: (relative % tempo.bar_ticks() / tempo.beat_ticks()) as u8 + 1,
            tick: relative % tempo.beat_ticks(),
        }
    }

    /// T41: the time from the project start to `tick` in nanoseconds, through the tempo map
    /// (`bpm` counts quarter notes, as in the engine's sample map).
    pub fn nanos(&self, tick: u64) -> u128 {
        let tick = tick.min(MAX_TICK);
        let sections: Vec<_> = self.sections().collect();
        let mut total = 0u128;
        for (index, &(start, tempo)) in sections.iter().enumerate() {
            if start >= tick {
                break;
            }
            let end = sections
                .get(index + 1)
                .map_or(tick, |&(next, _)| next.min(tick));
            total += u128::from(end - start) * 60 * 1_000_000_000
                / (u128::from(tempo.bpm) * u128::from(QUARTER));
        }
        total
    }

    /// T14: the tick reached `nanos` after the project start, the inverse of `nanos` (rounded
    /// down), clamped to the end of the timeline.
    pub fn tick_at_nanos(&self, nanos: u128) -> u64 {
        let sections: Vec<_> = self.sections().collect();
        let mut elapsed = 0u128;
        for (index, &(start, tempo)) in sections.iter().enumerate() {
            let per_tick_den = u128::from(tempo.bpm) * u128::from(QUARTER);
            let length = sections
                .get(index + 1)
                .map(|&(next, _)| u128::from(next - start) * 60 * 1_000_000_000 / per_tick_den);
            if length.is_none_or(|length| nanos < elapsed + length) {
                let ticks = (nanos - elapsed) * per_tick_den / (60 * 1_000_000_000);
                return start
                    .saturating_add(ticks.min(u128::from(MAX_TICK)) as u64)
                    .min(MAX_TICK);
            }
            elapsed += length.unwrap_or(0);
        }
        MAX_TICK
    }

    /// T14: the tick where `frames` samples at `rate` that start at `tick` end.
    pub fn tick_after_frames(&self, tick: u64, frames: u64, rate: u32) -> u64 {
        let nanos = self.nanos(tick) + u128::from(frames) * 1_000_000_000 / u128::from(rate.max(1));
        self.tick_at_nanos(nanos).max(tick)
    }

    pub fn bar_start(&self, bar: u32) -> u64 {
        let bar = bar.max(1);
        let (start, tempo) = self
            .sections()
            .take_while(|(_, tempo)| tempo.bar <= bar)
            .last()
            .expect("validated timeline starts at bar one");
        (start + u64::from(bar - tempo.bar) * tempo.bar_ticks()).min(MAX_TICK)
    }

    pub fn nearest_beat(&self, tick: u64) -> u64 {
        let (start, tempo) = self.section_at(tick);
        let beat = tempo.beat_ticks();
        (start + ((tick - start + beat / 2) / beat) * beat).min(MAX_TICK)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn count_in_reads_legacy_on_off_and_bars() {
        let legacy: Timeline = serde_json::from_str(r#"{"count_in": true}"#).unwrap();
        assert_eq!(legacy.count_in, 1);
        let off: Timeline = serde_json::from_str(r#"{"count_in": false}"#).unwrap();
        assert_eq!(off.count_in, 0);
        let two: Timeline = serde_json::from_str(r#"{"count_in": 2}"#).unwrap();
        assert_eq!(two.count_in, 2);
        let mut invalid = two.clone();
        invalid.count_in = 3;
        assert!(invalid.validate().is_err());
        let punch = Timeline {
            punch_range: [960, 960],
            ..Default::default()
        };
        assert!(punch.validate().is_err());
    }

    #[test]
    fn nanos_follow_the_tempo_map() {
        let mut timeline = Timeline::default();
        // 120 quarters per minute: one quarter is half a second.
        assert_eq!(timeline.nanos(0), 0);
        assert_eq!(timeline.nanos(QUARTER), 500_000_000);
        timeline.changes.push(Tempo {
            bar: 2,
            bpm: 60,
            beats: 4,
            unit: 4,
        });
        // Bar 1 (4 quarters at 120) is 2 s; one quarter at 60 adds 1 s.
        assert_eq!(timeline.nanos(5 * QUARTER), 3_000_000_000);
    }
}
