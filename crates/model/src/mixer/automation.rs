use super::Control;
use crate::{Result, timeline::MAX_TICK};
use serde::{Deserialize, Serialize};
use std::sync::Arc;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub enum Parameter {
    Volume,
    Pan,
}

impl Parameter {
    pub const ALL: [Self; 2] = [Self::Volume, Self::Pan];

    pub const fn control(self) -> Control {
        match self {
            Self::Volume => Control::Fader,
            Self::Pan => Control::Pan,
        }
    }

    pub const fn name(self) -> &'static str {
        match self {
            Self::Volume => "Volume",
            Self::Pan => "Pan",
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Point {
    pub tick: u64,
    pub value: i16,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(transparent)]
pub struct Envelope(Arc<[Vec<Point>]>);

impl Envelope {
    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }

    pub fn strokes(&self) -> &[Vec<Point>] {
        &self.0
    }

    pub fn value_at(&self, tick: u64) -> Option<f64> {
        let index = self.0.partition_point(|stroke| stroke[0].tick <= tick);
        index
            .checked_sub(1)
            .map(|index| value_at(&self.0[index], tick))
    }

    pub fn validate(&self, parameter: Parameter) -> Result<()> {
        let mut previous = None;
        for stroke in self.0.iter() {
            validate_points(parameter, stroke)?;
            if previous.is_some_and(|end| end >= stroke[0].tick) {
                return Err("Track automation strokes overlap or are out of order.".into());
            }
            previous = stroke.last().map(|point| point.tick);
        }
        Ok(())
    }

    pub fn replace(&mut self, parameter: Parameter, points: Vec<Point>) -> Result<()> {
        validate_points(parameter, &points)?;
        let start = points[0].tick;
        let end = points.last().unwrap().tick;
        let mut next = Vec::new();
        for stroke in self.0.iter() {
            if stroke[0].tick < start {
                next.push(slice(stroke, 0, start - 1));
            }
            if stroke.last().unwrap().tick > end {
                next.push(slice(stroke, end + 1, MAX_TICK));
            }
        }
        next.push(points);
        next.sort_by_key(|stroke| stroke[0].tick);
        self.0 = next.into();
        Ok(())
    }
}

fn validate_points(parameter: Parameter, points: &[Point]) -> Result<()> {
    if points.is_empty()
        || points
            .iter()
            .any(|point| point.tick > MAX_TICK || !parameter.control().accepts(point.value))
        || points.windows(2).any(|pair| pair[0].tick >= pair[1].tick)
    {
        return Err("Invalid track automation points.".into());
    }
    Ok(())
}

fn value_at(points: &[Point], tick: u64) -> f64 {
    let index = points
        .partition_point(|point| point.tick <= tick)
        .saturating_sub(1);
    let start = points[index];
    points.get(index + 1).map_or(f64::from(start.value), |end| {
        let position = tick.saturating_sub(start.tick) as f64 / (end.tick - start.tick) as f64;
        f64::from(start.value) + position * f64::from(end.value - start.value)
    })
}

fn slice(points: &[Point], start: u64, end: u64) -> Vec<Point> {
    let start = start.max(points[0].tick);
    let end = end.min(points.last().unwrap().tick);
    let mut slice = vec![Point {
        tick: start,
        value: value_at(points, start).round() as i16,
    }];
    slice.extend(
        points
            .iter()
            .copied()
            .filter(|point| start < point.tick && point.tick < end),
    );
    if start < end {
        slice.push(Point {
            tick: end,
            value: value_at(points, end).round() as i16,
        });
    }
    slice
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct TrackAutomation {
    #[serde(skip_serializing_if = "Envelope::is_empty")]
    volume: Envelope,
    #[serde(skip_serializing_if = "Envelope::is_empty")]
    pan: Envelope,
}

impl TrackAutomation {
    pub fn is_empty(&self) -> bool {
        self.volume.is_empty() && self.pan.is_empty()
    }

    pub fn lane(&self, parameter: Parameter) -> &Envelope {
        match parameter {
            Parameter::Volume => &self.volume,
            Parameter::Pan => &self.pan,
        }
    }

    pub fn lane_mut(&mut self, parameter: Parameter) -> &mut Envelope {
        match parameter {
            Parameter::Volume => &mut self.volume,
            Parameter::Pan => &mut self.pan,
        }
    }

    pub(crate) fn validate(&self) -> Result<()> {
        for parameter in Parameter::ALL {
            self.lane(parameter).validate(parameter)?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn write(lane: &mut Envelope, points: &[(u64, i16)]) {
        lane.replace(
            Parameter::Pan,
            points
                .iter()
                .map(|&(tick, value)| Point { tick, value })
                .collect(),
        )
        .unwrap();
    }

    #[test]
    fn gaps_hold_and_an_overwrite_keeps_the_curve_on_either_side() {
        let mut lane = Envelope::default();
        write(&mut lane, &[(10, -60), (30, 60)]);
        write(&mut lane, &[(50, 20), (60, 30)]);
        assert_eq!(lane.value_at(9), None);
        assert_eq!(lane.value_at(20), Some(0.0));
        assert_eq!(lane.value_at(49), Some(60.0));
        assert_eq!(lane.value_at(50), Some(20.0));
        assert_eq!(lane.value_at(90), Some(30.0));

        write(&mut lane, &[(17, -100), (25, 100)]);
        assert_eq!(lane.value_at(16), Some(-24.0));
        assert_eq!(lane.value_at(17), Some(-100.0));
        assert_eq!(lane.value_at(25), Some(100.0));
        assert_eq!(lane.value_at(26), Some(36.0));
        assert_eq!(lane.value_at(40), Some(60.0));
        assert_eq!(lane.value_at(60), Some(30.0));
    }
}
