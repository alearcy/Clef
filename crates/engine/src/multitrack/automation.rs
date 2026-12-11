use crate::transport::SampleMap;
use clef_model::{
    mixer::{
        Control, Level,
        automation::{Envelope, Parameter, TrackAutomation},
    },
    project::Project,
    timeline::Tempo,
};
use rtrb::{Consumer, Producer, PushError, RingBuffer};
use std::sync::Arc;

const MIN_FADER: i16 = Control::Fader.bounds().0;
const FADER_VALUES: usize = (Control::Fader.bounds().1 - MIN_FADER + 1) as usize;

#[derive(Default, PartialEq)]
struct Plan {
    tracks: Vec<(u64, [Curve; 2])>,
    gains: Vec<f32>,
}

type Curve = Vec<Vec<(u64, f32)>>;

fn prepare(envelope: &Envelope, map: &SampleMap, tempo_ticks: &[u64]) -> Curve {
    envelope
        .strokes()
        .iter()
        .map(|stroke| {
            let mut points = Vec::<(u64, f32)>::with_capacity(stroke.len());
            let mut push = |tick, value| {
                let frame = map.sample_at(tick);
                // Tempo conversion can place adjacent ticks on one sample.
                if let Some(last) = points.last_mut().filter(|last| last.0 == frame) {
                    last.1 = value;
                } else {
                    points.push((frame, value));
                }
            };
            for pair in stroke.windows(2) {
                let [from, to] = [pair[0], pair[1]];
                push(from.tick, f32::from(from.value));
                let index = tempo_ticks.partition_point(|tick| *tick <= from.tick);
                for &tick in tempo_ticks[index..]
                    .iter()
                    .take_while(|tick| **tick < to.tick)
                {
                    let part = (tick - from.tick) as f32 / (to.tick - from.tick) as f32;
                    push(
                        tick,
                        f32::from(from.value) + part * f32::from(to.value - from.value),
                    );
                }
            }
            let end = stroke.last().unwrap();
            push(end.tick, f32::from(end.value));
            points
        })
        .collect()
}

fn value(curve: &Curve, frame: u64) -> Option<f32> {
    let stroke = curve.get(
        curve
            .partition_point(|stroke| stroke[0].0 <= frame)
            .checked_sub(1)?,
    )?;
    let index = stroke.partition_point(|point| point.0 <= frame) - 1;
    let (at, start) = stroke[index];
    Some(stroke.get(index + 1).map_or(start, |&(end, target)| {
        start + (target - start) * ((frame - at) as f32 / (end - at) as f32)
    }))
}

impl Plan {
    fn new(project: &Project, rate: u32) -> Self {
        let mut tracks: Vec<_> = project
            .tracks
            .iter()
            .filter(|track| track.is_source() && !track.automation.is_empty())
            .collect();
        if tracks.is_empty() {
            return Self::default();
        }
        let Ok(map) = SampleMap::new(&project.timeline, rate) else {
            return Self::default();
        };
        tracks.sort_unstable_by_key(|track| track.id);
        let tempo_ticks: Vec<_> = project.timeline.sections().map(|(tick, _)| tick).collect();
        Self {
            tracks: tracks
                .into_iter()
                .map(|track| {
                    (
                        track.id,
                        Parameter::ALL.map(|parameter| {
                            prepare(track.automation.lane(parameter), &map, &tempo_ticks)
                        }),
                    )
                })
                .collect(),
            gains: (0..FADER_VALUES)
                .map(|index| {
                    if index == 0 {
                        0.0
                    } else {
                        10.0_f32.powf(f32::from(MIN_FADER + index as i16) / 200.0)
                    }
                })
                .collect(),
        }
    }

    fn level(&self, id: u64, frame: u64, manual: Level) -> Option<(f32, f32)> {
        let index = self.tracks.binary_search_by_key(&id, |(id, _)| *id).ok()?;
        let [volume, pan] = &self.tracks[index].1;
        let fader = value(volume, frame);
        let balance = value(pan, frame);
        if fader.is_none() && balance.is_none() {
            return None;
        }
        let gain_index = (fader.unwrap_or(f32::from(manual.fader)) - f32::from(MIN_FADER))
            .clamp(0.0, (FADER_VALUES - 1) as f32);
        let low = gain_index as usize;
        let a = self.gains[low];
        let b = self.gains.get(low + 1).copied().unwrap_or(a);
        let gain = a + (b - a) * gain_index.fract();
        Some((gain, balance.unwrap_or(f32::from(manual.pan)) / 100.0))
    }
}

pub(super) struct Publisher {
    outgoing: Producer<Arc<Plan>>,
    retired: Consumer<Arc<Plan>>,
    desired: Arc<Plan>,
    pending: bool,
    sources: Vec<(u64, TrackAutomation)>,
    tempos: Vec<Tempo>,
}

pub(super) struct Receiver {
    incoming: Consumer<Arc<Plan>>,
    recycle: Producer<Arc<Plan>>,
    current: Arc<Plan>,
    /// Retained if the return ring is full. Ownership stays here until the publisher drains it.
    retiring: Option<Arc<Plan>>,
}

pub(super) fn channel() -> (Publisher, Receiver) {
    let (outgoing, incoming) = RingBuffer::new(2);
    let (recycle, retired) = RingBuffer::new(2);
    let plan = Arc::new(Plan::default());
    (
        Publisher {
            outgoing,
            retired,
            desired: plan.clone(),
            pending: false,
            sources: Vec::new(),
            tempos: Vec::new(),
        },
        Receiver {
            incoming,
            recycle,
            current: plan,
            retiring: None,
        },
    )
}

impl Publisher {
    pub(super) fn update(&mut self, project: &Project, rate: u32) {
        let sources = || {
            project
                .tracks
                .iter()
                .filter(|track| track.is_source() && !track.automation.is_empty())
        };
        if sources().map(|track| (track.id, &track.automation)).eq(self
            .sources
            .iter()
            .map(|(id, automation)| (*id, automation)))
            && (self.sources.is_empty() || self.tempos == project.timeline.changes)
        {
            return;
        }
        self.sources = sources()
            .map(|track| (track.id, track.automation.clone()))
            .collect();
        self.tempos.clone_from(&project.timeline.changes);
        let plan = Plan::new(project, rate);
        if *self.desired != plan {
            self.desired = Arc::new(plan);
            self.pending = true;
        }
    }

    pub(super) fn flush(&mut self) {
        while let Ok(plan) = self.retired.pop() {
            drop(plan);
        }
        if self.pending && self.outgoing.push(self.desired.clone()).is_ok() {
            self.pending = false;
        }
    }
}

impl Receiver {
    pub(super) fn receive(&mut self) {
        if let Some(plan) = self.retiring.take()
            && let Err(PushError::Full(plan)) = self.recycle.push(plan)
        {
            self.retiring = Some(plan);
            return;
        }
        if let Ok(plan) = self.incoming.pop() {
            let previous = std::mem::replace(&mut self.current, plan);
            if let Err(PushError::Full(previous)) = self.recycle.push(previous) {
                self.retiring = Some(previous);
            }
        }
    }

    pub(super) fn level(&self, id: u64, frame: u64, manual: Level) -> Option<(f32, f32)> {
        self.current.level(id, frame, manual)
    }
}
