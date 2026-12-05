//! T14 phase 6: audio recording in the session (R8, R18–R24, R20a, R22).

use super::{Edit, Result, Session, TrackSlot, TransportPhase};
use clef_engine::{
    take::{self, Outcome, Recorded, TakeTrack},
    transport::SampleMap,
};
use clef_model::{
    audio::{AudioPart, AudioParts, Media},
    project::{AudioTrack, ChannelFormat, PACKAGE_AUDIO, TrackKind},
};
use clef_model::{
    audio::{Region, Takes, exact, takes::Take},
    midi::Mode,
};
use std::{
    collections::{HashMap, HashSet},
    path::Path,
    sync::Arc,
};

pub(super) struct AudioRecording {
    take: take::Take,
    map: SampleMap,
    rate: u32,
    /// The recorded tracks and the ticks the take writes on them, start and optional end: the
    /// parts there stay silent while it runs (user decision 2026-11-23).
    pub(super) tracks: Vec<u64>,
    pub(super) silence: (u64, Option<u64>),
    /// T27 R1: each recorded track's effective record mode, frozen at Record.
    modes: HashMap<u64, Mode>,
}

/// A take the disk stopped (D106 stopped form): the reason and Track · File · Kept rows.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct TakeStopped {
    pub heading: String,
    pub reason: String,
    pub rows: Vec<[String; 3]>,
}

/// An interrupted recording found when the project opened (U6).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct InterruptedView {
    pub track: String,
    pub file: String,
    pub length: String,
}

/// R7: "<track name> NN.wav", the lowest number neither the project nor the folder uses.
pub(super) fn take_file(folder: &Path, track: &str, taken: &HashSet<String>) -> String {
    let stem: String = track
        .chars()
        .map(|c| {
            if matches!(c, '/' | '\\' | ':' | '\0') {
                '_'
            } else {
                c
            }
        })
        .collect();
    let stem = stem.trim_start_matches('.').trim();
    let stem = if stem.is_empty() { "Audio" } else { stem };
    (1..)
        .map(|n| format!("{stem} {n:02}.wav"))
        .find(|name| !taken.contains(&name.to_lowercase()) && !folder.join(name).exists())
        .expect("an unused name exists")
}

/// Place `frames` of a file that start at song frame `song` and file frame `offset` on the
/// tick grid: the part starts at the first tick at or after `song` and skips the frames before
/// it, so its first frame plays exactly where it was recorded (R21).
fn place(map: &SampleMap, song: u64, offset: u64, frames: u64) -> Option<(u64, u64, u64)> {
    let mut tick = map.tick_at(song);
    while map.sample_at(tick) < song {
        tick += 1;
    }
    let skip = map.sample_at(tick) - song;
    (skip < frames).then(|| (tick, offset + skip, frames - skip))
}

/// R22: the pieces of `track`'s unmuted parts that `[from, to)` (song frames) covers become
/// muted parts (or, with `remove`, go: T27 Replace); the rest of each part stays as it was.
fn cover(
    parts: &mut AudioParts,
    track: u64,
    [from, to]: [u64; 2],
    map: &SampleMap,
    next_id: &mut u64,
    remove: bool,
) {
    let Some(list) = parts.tracks.get_mut(&track) else {
        return;
    };
    let mut result = Vec::with_capacity(list.len() + 2);
    for part in list.drain(..) {
        let start = clef_model::audio::AudioPart::start_frame(&part, map);
        let end = start + part.frames;
        if part.muted || end <= from || start >= to {
            result.push(part);
            continue;
        }
        let mut id = || {
            let id = *next_id;
            *next_id += 1;
            id
        };
        if start < from {
            let mut head = AudioPart {
                frames: from - start,
                fade_out: Default::default(),
                joint_out: None,
                ..part.clone()
            };
            head.fade_in.frames = head.fade_in.frames.min(head.frames);
            result.push(head);
        }
        let (a, b) = (start.max(from), end.min(to));
        if !remove
            && let Some((tick, offset, frames)) = place(map, a, part.offset + (a - start), b - a)
        {
            result.push(AudioPart {
                id: if start < from { id() } else { part.id },
                start: tick,
                nudge: 0,
                offset,
                frames,
                muted: true,
                fade_in: Default::default(),
                fade_out: Default::default(),
                joint_in: None,
                joint_out: None,
                ..part.clone()
            });
        }
        if end > to
            && let Some((tick, offset, frames)) =
                place(map, to, part.offset + (to - start), end - to)
        {
            let mut tail = AudioPart {
                id: id(),
                start: tick,
                nudge: 0,
                offset,
                frames,
                fade_in: Default::default(),
                joint_in: None,
                ..part.clone()
            };
            tail.fade_out.frames = tail.fade_out.frames.min(tail.frames);
            result.push(tail);
        }
    }
    // Muted pieces paint first; the order among playing parts is kept.
    result.sort_by_key(|part| !part.muted);
    *list = result;
}

/// T27: the passes a recording keeps, in order: every pass but a last one cut short (a loop
/// stopped mid-pass), unless that is the only one.
fn complete_passes(segments: &[take::Segment]) -> Vec<Vec<take::Segment>> {
    let mut passes: Vec<Vec<take::Segment>> = Vec::new();
    for segment in segments {
        match passes.last_mut() {
            Some(pass) if pass[0].pass == segment.pass => pass.push(*segment),
            _ => passes.push(vec![*segment]),
        }
    }
    let length = |pass: &Vec<take::Segment>| pass.iter().map(|s| s.frames).sum::<u64>();
    if passes.len() > 1
        && let Some(full) = passes[..passes.len() - 1].iter().map(length).max()
        && length(passes.last().expect("several")) < full
    {
        passes.pop();
    }
    passes
}

fn part_of(parts: &AudioParts, id: u64) -> Option<&AudioPart> {
    parts.tracks.values().flatten().find(|part| part.id == id)
}

/// T27 R4: add `passes` of `media` as new takes of the part they record over. Touched parts are
/// joined into one part whose take 1 is what they played; a part that already has takes keeps
/// them. One pass on empty space is an ordinary part. Returns the part holding the takes.
fn new_take(
    parts: &mut AudioParts,
    track: u64,
    media: u64,
    passes: &[Vec<take::Segment>],
    map: &SampleMap,
    next: &mut u64,
) -> Option<u64> {
    let segments = passes.iter().flatten();
    let range = [
        segments.clone().map(|s| s.song).min()?,
        segments.map(|s| s.song + s.frames).max()?,
    ];
    let touched: Vec<AudioPart> = parts
        .parts(track)
        .iter()
        .filter(|part| {
            let start = part.start_frame(map);
            !part.muted && start < range[1] && start + part.frames > range[0]
        })
        .cloned()
        .collect();
    let mut fresh = || {
        *next += 1;
        *next - 1
    };
    if touched.is_empty() && passes.len() == 1 {
        let list = parts.tracks.entry(track).or_default();
        for segment in &passes[0] {
            if let Some((start, offset, frames)) =
                place(map, segment.song, segment.offset, segment.frames)
            {
                list.push(AudioPart {
                    id: fresh(),
                    media,
                    start,
                    offset,
                    frames,
                    ..AudioPart::default()
                });
            }
        }
        return None;
    }
    let start = touched
        .iter()
        .map(|part| part.start_frame(map))
        .chain([range[0]])
        .min()
        .expect("one at least");
    let end = touched
        .iter()
        .map(|part| part.end_frame(map))
        .chain([range[1]])
        .max()
        .expect("one at least");
    let (mut host, base) = match touched.as_slice() {
        [only] if only.takes.is_some() => {
            let mut host = only.clone();
            let old_base = host.content_base(map);
            let base = old_base.min(i128::from(start));
            let shift = (old_base - base) as u64;
            if shift > 0 {
                let takes = host.takes.as_mut().expect("matched");
                for region in takes.takes.iter_mut().flat_map(|t| t.regions.iter_mut()) {
                    region.at += shift;
                }
                for section in &mut takes.sections {
                    if section.start > 0 {
                        section.start += shift;
                    }
                    if section.end != clef_model::audio::takes::END {
                        section.end += shift;
                    }
                }
            }
            (host, base as u64)
        }
        _ => {
            let ids: Vec<u64> = touched.iter().map(|part| part.id).collect();
            let first = (!ids.is_empty()).then(|| parts.join_take(track, &ids, start, map));
            let host = AudioPart {
                id: fresh(),
                media,
                takes: Some(Box::new(Takes::new(first.into_iter().collect(), 0))),
                ..AudioPart::default()
            };
            (host, start)
        }
    };
    let (tick, nudge) = exact(map, start);
    host.start = tick;
    host.nudge = nudge;
    host.offset = start - base;
    host.frames = end - start;
    host.joint_in = None;
    host.joint_out = None;
    let takes = host.takes.as_mut().expect("built above");
    for pass in passes {
        takes.takes.push(Take {
            regions: pass
                .iter()
                .map(|segment| Region {
                    media,
                    offset: segment.offset,
                    at: segment.song - base,
                    frames: segment.frames,
                    gain: 0,
                    fade_in: Default::default(),
                    fade_out: Default::default(),
                })
                .collect(),
            slip: 0,
        });
        let index = takes.takes.len() - 1;
        let from = pass.iter().map(|s| s.song).min().expect("non-empty") - base;
        let to = pass
            .iter()
            .map(|s| s.song + s.frames)
            .max()
            .expect("non-empty")
            - base;
        takes.comp(from, to, index);
    }
    let id = host.id;
    let list = parts.tracks.entry(track).or_default();
    list.retain(|part| !touched.iter().any(|t| t.id == part.id));
    list.push(host);
    Some(id)
}

/// T14 R26a: the tempo map at the device rate as the parts' grid. T27: the UI uses it to
/// place fades, takes and cuts, which are counted in frames.
pub struct MapGrid(pub(super) SampleMap);

impl MapGrid {
    /// The grid of `timeline` at `rate` (the default rate while audio is off).
    pub fn new(timeline: &clef_model::timeline::Timeline, rate: u32) -> Result<Self> {
        let rate = if rate > 0 {
            rate
        } else {
            clef_model::DEFAULT_SAMPLE_RATE
        };
        Ok(Self(SampleMap::new(timeline, rate)?))
    }
}
impl clef_model::audio::Grid for MapGrid {
    fn rate(&self) -> u32 {
        self.0.rate()
    }
    fn frame(&self, tick: u64) -> u64 {
        self.0.sample_at(tick)
    }
    fn tick(&self, frame: u64) -> u64 {
        let mut tick = self.0.tick_at(frame);
        while self.0.sample_at(tick) < frame {
            tick += 1;
        }
        tick
    }
}

impl Session {
    /// The tempo map at the rate the audio parts play at.
    pub(super) fn audio_grid(&self) -> Result<MapGrid> {
        let rate = self
            .engine
            .as_ref()
            .map(|engine| engine.rate())
            .filter(|rate| *rate > 0)
            .unwrap_or(if self.worker_rate > 0 {
                self.worker_rate
            } else {
                clef_model::DEFAULT_SAMPLE_RATE
            });
        Ok(MapGrid(SampleMap::new(&self.view.project.timeline, rate)?))
    }

    fn audio_track_ids(&self) -> HashSet<u64> {
        self.view
            .project
            .tracks
            .iter()
            .filter(|track| track.is_audio())
            .map(|track| track.id)
            .collect()
    }

    /// T14 R26a: edit audio parts as one undo step; the media files never change. T27: an
    /// edit that changes nothing records no step; Delete Take shifts the lane view state of the
    /// tracks it touched, and any change to a track's takes ends its solo.
    pub(super) fn edit_audio_parts(&mut self, edit: clef_model::audio::PartEdit) -> Result<()> {
        let grid = self.audio_grid()?;
        let audio = self.audio_track_ids();
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let mut next = project.next_id;
        Arc::make_mut(&mut project.audio_parts).apply(&edit, &grid, &audio, &mut next)?;
        if project.audio_parts == before {
            return Ok(());
        }
        project.next_id = next;
        if let clef_model::audio::PartEdit::DeleteTake { track, take } = &edit {
            for id in before.group_tracks(*track) {
                if let Some(track) = project.tracks.iter_mut().find(|t| t.id == id) {
                    track.take_lanes.remove(*take);
                }
            }
        }
        project.validate()?;
        let after = project.audio_parts.clone();
        let takes = |parts: &clef_model::audio::AudioParts, track: u64| {
            parts
                .parts(track)
                .iter()
                .map(|part| part.takes.clone())
                .collect::<Vec<_>>()
        };
        self.view
            .solo_takes
            .retain(|track, _| takes(&before, *track) == takes(&after, *track));
        self.view.project = project;
        self.record_edit(Edit::Audio {
            label: edit.label(),
            before,
            after,
            added: Vec::new(),
        });
        self.sync_audio_tracks()
    }

    /// T27 R21: solo a take of an audio track, or end its solo.
    pub(super) fn solo_take(&mut self, track: u64, take: Option<usize>) -> Result<()> {
        match take {
            Some(take) => {
                if take >= self.view.project.audio_parts.take_count(track) {
                    return Err("The track has no such take.".into());
                }
                self.view.solo_takes.insert(track, take);
            }
            None => {
                self.view.solo_takes.remove(&track);
            }
        }
        Ok(())
    }

    /// T27 R16: a new audio track below `track` holding take `take` of its parts.
    pub(super) fn audio_take_to_new_track(&mut self, track: u64, take: usize) -> Result<()> {
        let grid = self.audio_grid()?;
        let owner = self
            .view
            .project
            .tracks
            .iter()
            .position(|item| item.id == track)
            .ok_or("track no longer exists")?;
        let source = &self.view.project.tracks[owner];
        let format = source
            .kind
            .audio()
            .ok_or("Take to New Track needs an audio track.")?
            .format;
        if self.view.project.tracks.len() >= crate::project::MAX_TRACKS {
            return Err("project track safety limit reached".into());
        }
        let name = source.take_lanes.name(take);
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let id = project.next_id;
        let mut next = id.checked_add(1).ok_or("track ID exhausted")?;
        let parts = before.take_parts(track, take, &grid, &mut next);
        if parts.is_empty() {
            return Err("The take has no audio.".into());
        }
        let new_track = clef_model::project::Track {
            midi_input: Default::default(),
            id,
            name,
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: clef_model::project::TrackMode::Global,
            take_lanes: Default::default(),
            kind: TrackKind::Audio(AudioTrack {
                format,
                ..Default::default()
            }),
            output: None,
            sends: Vec::new(),
            mix: Default::default(),
            inserts: Vec::new(),
            colour: Some(clef_model::project::next_track_colour(project.tracks.len())),
            state: Arc::default(),
        };
        project.tracks.insert(owner + 1, new_track.clone());
        Arc::make_mut(&mut project.audio_parts)
            .tracks
            .insert(id, parts);
        project.next_id = next;
        project.validate()?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.view.selected = Some(id);
        self.record_edit(Edit::Audio {
            label: "Take to New Track",
            before,
            after,
            added: vec![TrackSlot {
                track: new_track,
                index: owner + 1,
                clips: Vec::new(),
                audio: Vec::new(),
            }],
        });
        self.view.message = "Take copied to a new track.".into();
        self.sync_audio_tracks()
    }
}

impl AudioRecording {
    pub(super) fn take_cancel(&self) -> &std::sync::atomic::AtomicBool {
        &self.take.cancel
    }

    /// T20 M4: the next input frame the running writer reads, once its window is known.
    pub(super) fn take_cursor(&self) -> Option<u64> {
        let cursor = self.take.cursor.load(std::sync::atomic::Ordering::Acquire);
        (cursor != u64::MAX && !self.take.is_finished()).then_some(cursor)
    }
}

/// The drawn recording region in ticks: it stops at punch-out, where the take stops writing.
fn recording_region(start: u64, now: u64, punch_out: Option<u64>) -> [u64; 2] {
    let end = punch_out.map_or(now, |out| now.min(out));
    [start, end.max(start)]
}

impl Session {
    /// Why Record cannot start an audio take, when audio tracks are armed.
    pub(super) fn audio_record_unavailable(&self) -> Option<String> {
        if self.view.audio_armed.is_empty() {
            return None;
        }
        if self.media_package().is_none() {
            return Some("Save the project before recording audio.".into());
        }
        if self.view.input_channels == 0 {
            return Some("No audio input is running. Choose one in Audio/MIDI Settings.".into());
        }
        for id in &self.view.audio_armed {
            let track = self.view.project.tracks.iter().find(|t| t.id == *id)?;
            let audio = track.kind.audio()?;
            if audio.input.is_none() || self.view.unavailable_inputs.contains(id) {
                return Some(format!("Choose an available input for {}.", track.name));
            }
        }
        None
    }

    /// R18: start writing the armed audio tracks; Record has started the transport.
    pub(super) fn start_audio_take(&mut self) -> Result<()> {
        if self.view.audio_armed.is_empty() {
            return Ok(());
        }
        if let Some(reason) = self.audio_record_unavailable() {
            return Err(reason.into());
        }
        let package = self
            .media_package()
            .ok_or("Save the project before recording audio.")?;
        let folder = package.join(PACKAGE_AUDIO);
        let mut taken: HashSet<String> = self
            .view
            .project
            .audio_parts
            .media
            .iter()
            .map(|media| media.file.to_lowercase())
            .collect();
        let mut tracks = Vec::new();
        for track in &self.view.project.tracks {
            if !self.view.audio_armed.contains(&track.id) {
                continue;
            }
            let Some(AudioTrack {
                format,
                input: Some(channel),
                ..
            }) = track.kind.audio()
            else {
                continue;
            };
            let file = take_file(&folder, &track.name, &taken);
            taken.insert(file.to_lowercase());
            tracks.push(TakeTrack {
                id: track.id,
                channel: usize::from(channel),
                format,
                file,
            });
        }
        let engine = self.engine.as_ref().ok_or("audio unavailable")?;
        let rate = engine.rate();
        let map = SampleMap::new(&self.view.project.timeline, rate)?;
        let timeline = &self.view.project.timeline;
        let punch = timeline.punch.then(|| {
            [
                map.sample_at(timeline.punch_range[0]),
                map.sample_at(timeline.punch_range[1]),
            ]
        });
        let ids: Vec<u64> = tracks.iter().map(|track| track.id).collect();
        let global = self.view.project.audio_record_mode;
        let modes = self
            .view
            .project
            .tracks
            .iter()
            .filter(|track| ids.contains(&track.id))
            .map(|track| (track.id, track.record_mode.effective(global)))
            .collect();
        let silence = if timeline.punch {
            (timeline.punch_range[0], Some(timeline.punch_range[1]))
        } else if timeline.looping {
            // Later passes write from the loop start.
            (self.view.transport.tick.min(timeline.loop_range[0]), None)
        } else {
            (self.view.transport.tick, None)
        };
        let take =
            engine.begin_audio_take(&folder, tracks, self.view.project.format.bits, punch)?;
        self.audio_recording = Some(AudioRecording {
            take,
            map,
            rate,
            tracks: ids,
            silence,
            modes,
        });
        self.sync_audio_tracks()
    }

    /// Stop the transport when the take failed (R23, R24); commit it once it has finished.
    pub(super) fn poll_audio_take(&mut self) -> Result<()> {
        let Some(recording) = &self.audio_recording else {
            return Ok(());
        };
        if recording
            .take
            .failed
            .load(std::sync::atomic::Ordering::Acquire)
            && self.view.transport.phase != TransportPhase::Stopped
            && let Some(engine) = &mut self.engine
        {
            let _ = engine.transport.send(clef_engine::transport::Command::Stop);
        }
        if !recording.take.is_finished() {
            // D106: the region grows from the first recorded frame to the playhead.
            let first = *recording
                .take
                .first
                .lock()
                .unwrap_or_else(|e| e.into_inner());
            self.view.audio_recording_peaks = Some(recording.take.live.clone());
            self.view.audio_recording_region = self.engine.as_ref().and_then(|engine| {
                let window = engine.recording_window()?;
                let (_, now) = window.position(engine.recording_end())?;
                let first = first?;
                let start = if now >= first { first } else { window.left };
                Some(recording_region(
                    recording.map.tick_at(start),
                    recording.map.tick_at(now),
                    recording.silence.1,
                ))
            });
            return Ok(());
        }
        self.view.audio_recording_region = None;
        self.view.audio_recording_peaks = None;
        let recording = self.audio_recording.take().expect("checked above");
        let outcome = recording.take.finish();
        let committed =
            self.finish_audio_take(outcome, &recording.map, recording.rate, &recording.modes);
        // The recorded range plays again (the new parts, or what was there).
        let synced = self.sync_audio_tracks();
        committed.and(synced)
    }

    /// T52: place the finished take and hold its step for the record pass, then commit the
    /// pass if its MIDI capture has finished too. The pass is committed even when placing the
    /// take failed, so a held MIDI step is never left behind.
    pub(super) fn finish_audio_take(
        &mut self,
        outcome: Outcome,
        map: &SampleMap,
        rate: u32,
        modes: &HashMap<u64, Mode>,
    ) -> Result<()> {
        let committed = self.commit_take(outcome, map, rate, modes);
        self.commit_record_pass();
        committed
    }

    fn commit_take(
        &mut self,
        outcome: Outcome,
        map: &SampleMap,
        rate: u32,
        modes: &HashMap<u64, Mode>,
    ) -> Result<()> {
        if let Some(stopped) = &outcome.stopped {
            let rows = outcome
                .tracks
                .iter()
                .map(|recorded| {
                    let track = self
                        .view
                        .project
                        .tracks
                        .iter()
                        .find(|t| t.id == recorded.track)
                        .map_or_else(String::new, |t| t.name.clone());
                    let seconds = recorded.frames as f64 / f64::from(rate.max(1));
                    [track, recorded.file.clone(), format!("{seconds:.1} s")]
                })
                .collect();
            let bar = outcome
                .tracks
                .iter()
                .filter_map(|recorded| recorded.segments.last())
                .map(|segment| map.tick_at(segment.song + segment.frames))
                .max()
                .map_or(1, |tick| self.view.project.timeline.position(tick).bar);
            self.view.take_stopped = Some(TakeStopped {
                heading: format!("Recording stopped at bar {bar}"),
                reason: format!(
                    "{} The take is in the project, one Undo step as usual.",
                    stopped.reason()
                ),
                rows,
            });
            self.view.notice += 1;
        }
        if outcome.tracks.is_empty() {
            return Ok(());
        }
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let mut hosts = Vec::new();
        let mut range = [u64::MAX, 0];
        for recorded in &outcome.tracks {
            let mode = modes.get(&recorded.track).copied().unwrap_or(Mode::Merge);
            if let Some(host) = self.add_recorded(&mut project, recorded, map, rate, mode)? {
                hosts.push(host);
                for segment in &recorded.segments {
                    range[0] = range[0].min(segment.song);
                    range[1] = range[1].max(segment.song + segment.frames);
                }
            }
        }
        Self::group_takes(&mut project, &hosts, range, map);
        project.validate()?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.record_pass.audio = Some(Edit::Audio {
            label: "Record Audio",
            before,
            after,
            added: Vec::new(),
        });
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    /// One recorded file: its media, then its parts by the track's frozen record mode (T27
    /// R1–R4). Merge: one part per pass (earlier passes muted, R20a) and the covered pieces of
    /// older parts muted (R22); Replace: the last complete pass, the covered pieces removed;
    /// New take: a take per complete pass. Returns the part that holds a new take.
    fn add_recorded(
        &self,
        project: &mut clef_model::project::Project,
        recorded: &Recorded,
        map: &SampleMap,
        rate: u32,
        mode: Mode,
    ) -> Result<Option<u64>> {
        if !project
            .tracks
            .iter()
            .any(|track| track.id == recorded.track && track.is_audio())
        {
            return Err("The recorded track no longer exists.".into());
        }
        let media = project.next_id;
        let mut next = media + 1;
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(Media {
            id: media,
            file: recorded.file.clone(),
            channels: recorded.channels,
            rate,
            frames: recorded.frames,
        });
        let span = |segment: &take::Segment| [segment.song, segment.song + segment.frames];
        let last_pass = recorded.segments.iter().map(|s| s.pass).max().unwrap_or(0);
        let mut host = None;
        match mode {
            Mode::Merge => {
                for segment in &recorded.segments {
                    cover(parts, recorded.track, span(segment), map, &mut next, false);
                }
                let list = parts.tracks.entry(recorded.track).or_default();
                let mut new_parts: Vec<AudioPart> = recorded
                    .segments
                    .iter()
                    .filter_map(|segment| {
                        let (start, offset, frames) =
                            place(map, segment.song, segment.offset, segment.frames)?;
                        let id = next;
                        next += 1;
                        Some(AudioPart {
                            id,
                            media,
                            start,
                            offset,
                            frames,
                            muted: segment.pass != last_pass,
                            ..AudioPart::default()
                        })
                    })
                    .collect();
                // Earlier passes are muted and paint under everything; the last on top.
                let (muted, playing): (Vec<_>, Vec<_>) = new_parts.drain(..).partition(|p| p.muted);
                list.extend(muted);
                list.sort_by_key(|part| !part.muted);
                list.extend(playing);
            }
            Mode::Replace => {
                let passes = complete_passes(&recorded.segments);
                let Some(pass) = passes.last() else {
                    return Ok(None);
                };
                for segment in pass {
                    cover(parts, recorded.track, span(segment), map, &mut next, true);
                }
                let list = parts.tracks.entry(recorded.track).or_default();
                for segment in pass {
                    if let Some((start, offset, frames)) =
                        place(map, segment.song, segment.offset, segment.frames)
                    {
                        list.push(AudioPart {
                            id: next,
                            media,
                            start,
                            offset,
                            frames,
                            ..AudioPart::default()
                        });
                        next += 1;
                    }
                }
            }
            Mode::NewTake => {
                host = new_take(
                    parts,
                    recorded.track,
                    media,
                    &complete_passes(&recorded.segments),
                    map,
                    &mut next,
                );
            }
        }
        if parts.tracks.get(&recorded.track).is_some_and(Vec::is_empty) {
            parts.tracks.remove(&recorded.track);
        }
        project.next_id = next;
        Ok(host)
    }

    /// T27 R24–R25: the parts that took a New take in one pass form a take group; members of
    /// a group that did not record get an empty take at the same index, so the group stays.
    fn group_takes(
        project: &mut clef_model::project::Project,
        hosts: &[u64],
        range: [u64; 2],
        map: &SampleMap,
    ) {
        if hosts.is_empty() {
            return;
        }
        let mut next = project.next_id;
        let parts = Arc::make_mut(&mut project.audio_parts);
        let groups: HashSet<Option<u64>> = hosts
            .iter()
            .map(|id| part_of(parts, *id).and_then(AudioPart::group))
            .collect();
        let group = match groups.iter().next() {
            Some(Some(group)) if groups.len() == 1 => *group,
            _ if hosts.len() < 2 => return,
            _ => {
                next += 1;
                next - 1
            }
        };
        let count = hosts
            .iter()
            .filter_map(|id| part_of(parts, *id))
            .map(AudioPart::take_count)
            .max()
            .unwrap_or(0);
        for part in parts.tracks.values_mut().flatten() {
            let base = part.content_base(map);
            let (id, window) = (part.id, [part.offset, part.offset + part.frames]);
            let Some(takes) = &mut part.takes else {
                continue;
            };
            if hosts.contains(&id) {
                takes.group = Some(group);
            } else if takes.group == Some(group) && takes.takes.len() < count {
                // A member that did not record: an empty take, active where the others' is.
                while takes.takes.len() < count {
                    takes.takes.push(Default::default());
                }
                let clip = |frame: u64| {
                    (i128::from(frame) - base).clamp(i128::from(window[0]), i128::from(window[1]))
                        as u64
                };
                takes.comp(clip(range[0]), clip(range[1]), count - 1);
            }
        }
        project.next_id = next;
    }
    /// R8: list the interrupted recordings of the open package for the U6 notice.
    pub(super) fn refresh_interrupted(&mut self) {
        let Some(package) = self.media_package() else {
            self.interrupted.clear();
            self.view.interrupted.clear();
            return;
        };
        self.interrupted = take::interrupted(&package.join(PACKAGE_AUDIO));
        self.view.interrupted = self
            .interrupted
            .iter()
            .map(|found| {
                let track = self
                    .view
                    .project
                    .tracks
                    .iter()
                    .find(|t| t.id == found.info.track)
                    .map_or_else(|| "(removed track)".into(), |t| t.name.clone());
                let seconds = found.frames as f64 / f64::from(found.info.rate.max(1));
                InterruptedView {
                    track,
                    file: found.info.file.clone(),
                    length: format!("{seconds:.1} s"),
                }
            })
            .collect();
    }

    /// R8 Recover: finish every interrupted recording and add it where it was recorded (its
    /// track, or a new audio track when that track is gone), as one undo step.
    pub(super) fn recover_interrupted(&mut self) -> Result<()> {
        let package = self
            .media_package()
            .ok_or("Open the project's package to recover recordings.")?;
        let folder = package.join(PACKAGE_AUDIO);
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let mut added = Vec::new();
        for found in std::mem::take(&mut self.interrupted) {
            let frames = take::recover(&found, &folder)?;
            if frames == 0 {
                continue;
            }
            let map = SampleMap::new(&project.timeline, found.info.rate)?;
            let track = if project
                .tracks
                .iter()
                .any(|t| t.id == found.info.track && t.is_audio())
            {
                found.info.track
            } else {
                let id = project.next_id;
                project.next_id += 1;
                let format = if found.info.channels == 2 {
                    ChannelFormat::Stereo
                } else {
                    ChannelFormat::Mono
                };
                let track = clef_model::project::Track {
                    midi_input: Default::default(),
                    id,
                    name: found
                        .info
                        .file
                        .strip_suffix(".wav")
                        .unwrap_or(&found.info.file)
                        .to_owned(),
                    plugin: None,
                    instrument_bypassed: false,
                    instrument_offline: false,
                    record_mode: Default::default(),
                    take_lanes: Default::default(),
                    kind: TrackKind::Audio(AudioTrack {
                        format,
                        ..Default::default()
                    }),
                    output: None,
                    sends: Vec::new(),
                    mix: Default::default(),
                    inserts: Vec::new(),
                    colour: Some(clef_model::project::next_track_colour(project.tracks.len())),
                    state: Default::default(),
                };
                added.push(TrackSlot {
                    track: track.clone(),
                    index: project.tracks.len(),
                    clips: Vec::new(),
                    audio: Vec::new(),
                });
                project.tracks.push(track);
                id
            };
            let recorded = Recorded {
                track,
                file: found.info.file.clone(),
                channels: found.info.channels,
                frames,
                segments: vec![take::Segment {
                    pass: 0,
                    song: found.info.start,
                    offset: 0,
                    frames,
                }],
            };
            self.add_recorded(&mut project, &recorded, &map, found.info.rate, Mode::Merge)?;
        }
        project.validate()?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.view.interrupted.clear();
        self.record_edit(Edit::Audio {
            label: "Recover Recording",
            before,
            after,
            added,
        });
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    /// R8 Discard: delete the interrupted recordings.
    pub(super) fn discard_interrupted(&mut self) -> Result<()> {
        for found in std::mem::take(&mut self.interrupted) {
            take::discard(&found)?;
        }
        self.view.interrupted.clear();
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use clef_model::timeline::Timeline;

    #[test]
    fn the_recording_region_stops_at_punch_out() {
        assert_eq!(recording_region(960, 4000, Some(3840)), [960, 3840]);
        assert_eq!(recording_region(960, 2000, Some(3840)), [960, 2000]);
        assert_eq!(recording_region(960, 9000, None), [960, 9000]);
    }

    fn part(id: u64, start_frame: u64, frames: u64) -> AudioPart {
        AudioPart {
            id,
            media: 1,
            // 120 BPM at 48 kHz: 25 frames per tick.
            start: start_frame / 25,
            offset: 0,
            frames,
            ..AudioPart::default()
        }
    }

    #[test]
    fn placing_starts_on_the_next_tick_and_skips_the_frames_before_it() {
        let map = SampleMap::new(&Timeline::default(), 48_000).unwrap();
        assert_eq!(place(&map, 1000, 0, 500), Some((40, 0, 500)));
        assert_eq!(place(&map, 1010, 5, 500), Some((41, 20, 485)));
        assert_eq!(
            place(&map, 1010, 0, 10),
            None,
            "nothing left after the skip"
        );
    }

    #[test]
    fn a_recording_mutes_only_the_covered_piece_of_an_older_part() {
        let map = SampleMap::new(&Timeline::default(), 48_000).unwrap();
        let mut parts = AudioParts {
            tracks: [(5, vec![part(10, 0, 10_000)])].into(),
            ..AudioParts::default()
        };
        let mut next = 100;
        cover(&mut parts, 5, [2_000, 4_000], &map, &mut next, false);
        let list = &parts.tracks[&5];
        let shape: Vec<_> = list
            .iter()
            .map(|p| (p.id, map.sample_at(p.start), p.offset, p.frames, p.muted))
            .collect();
        assert_eq!(
            shape,
            [
                (100, 2_000, 2_000, 2_000, true),
                (10, 0, 0, 2_000, false),
                (101, 4_000, 4_000, 6_000, false),
            ]
        );
        assert_eq!(next, 102);
    }

    /// A session with two audio tracks; the first has one old part over frames 0–48 000.
    fn two_tracks() -> (clef_model::project::TemporaryDirectory, Session, u64, u64) {
        let directory = clef_model::project::TemporaryDirectory::new("t27-record").unwrap();
        let mut session =
            Session::with_registry(directory.0.join("quarantine.json"), Default::default());
        session.apply(crate::Action::New).unwrap();
        session
            .apply(crate::Action::AddTracks {
                kind: TrackKind::Audio(Default::default()),
                count: 2,
                name: String::new(),
                plugin: None,
            })
            .unwrap();
        let (a, b) = (
            session.view.project.tracks[0].id,
            session.view.project.tracks[1].id,
        );
        let project = &mut session.view.project;
        let (media, part_id) = (project.next_id, project.next_id + 1);
        project.next_id += 2;
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(Media {
            id: media,
            file: "Old.wav".into(),
            channels: 1,
            rate: 48_000,
            frames: 480_000,
        });
        parts.tracks.insert(a, vec![part(part_id, 0, 48_000)]);
        parts.tracks.get_mut(&a).unwrap()[0].media = media;
        (directory, session, a, b)
    }

    fn pass(pass: u64, song: u64, offset: u64, frames: u64) -> take::Segment {
        take::Segment {
            pass,
            song,
            offset,
            frames,
        }
    }

    fn record(session: &mut Session, takes: &[(u64, Mode, Vec<take::Segment>)]) {
        let map = SampleMap::new(&Timeline::default(), 48_000).unwrap();
        let outcome = Outcome {
            tracks: takes
                .iter()
                .enumerate()
                .map(|(n, (track, _, segments))| Recorded {
                    track: *track,
                    file: format!("Take {track} {n} {}.wav", session.view.project.next_id),
                    channels: 1,
                    frames: 480_000,
                    segments: segments.clone(),
                })
                .collect(),
            stopped: None,
        };
        let modes = takes
            .iter()
            .map(|(track, mode, _)| (*track, *mode))
            .collect();
        session
            .finish_audio_take(outcome, &map, 48_000, &modes)
            .unwrap();
    }

    fn sections(session: &Session, track: u64) -> Vec<(u64, u64, usize)> {
        let part = &session.view.project.audio_parts.parts(track)[0];
        let base = part.content_base(&SampleMap::new(&Timeline::default(), 48_000).unwrap());
        part.takes
            .as_ref()
            .unwrap()
            .sections
            .iter()
            .map(|s| {
                (
                    (base + i128::from(s.start)) as u64,
                    s.end.min(1 << 40),
                    s.take,
                )
            })
            .collect()
    }

    #[test]
    fn new_take_joins_the_part_under_it_groups_tracks_and_fills_absent_members() {
        let (_directory, mut session, a, b) = two_tracks();
        let cursor = session.edits.cursor();
        record(
            &mut session,
            &[
                (a, Mode::NewTake, vec![pass(0, 12_000, 0, 24_000)]),
                (b, Mode::NewTake, vec![pass(0, 12_000, 0, 24_000)]),
            ],
        );
        assert_eq!(session.edits.cursor(), cursor + 1, "one Record step");
        let host = &session.view.project.audio_parts.parts(a)[0];
        assert_eq!(
            host.take_count(),
            2,
            "the old part is take 1, the pass take 2"
        );
        assert_eq!(host.frames, 48_000);
        assert_eq!(
            sections(&session, a)[1].2,
            1,
            "the new take plays its range"
        );
        let other = &session.view.project.audio_parts.parts(b)[0];
        assert!(
            other.takes.is_none(),
            "one pass on empty space stays ordinary"
        );
        assert_eq!(host.group(), None);

        record(
            &mut session,
            &[
                (a, Mode::NewTake, vec![pass(0, 24_000, 0, 12_000)]),
                (b, Mode::NewTake, vec![pass(0, 24_000, 0, 12_000)]),
            ],
        );
        let parts = &session.view.project.audio_parts;
        let (host, other) = (&parts.parts(a)[0], &parts.parts(b)[0]);
        assert_eq!((host.take_count(), other.take_count()), (3, 2));
        assert!(host.group().is_some() && host.group() == other.group());

        record(
            &mut session,
            &[(a, Mode::NewTake, vec![pass(0, 0, 0, 6_000)])],
        );
        let parts = &session.view.project.audio_parts;
        let (host, other) = (&parts.parts(a)[0], &parts.parts(b)[0]);
        assert_eq!(host.take_count(), 4);
        assert_eq!(
            other.take_count(),
            4,
            "a member that did not record gets an empty take"
        );
        assert!(other.takes.as_ref().unwrap().takes[3].regions.is_empty());
        assert_eq!(host.group(), other.group(), "the group stays linked");
        session.view.project.validate().unwrap();
    }

    #[test]
    fn replace_removes_the_covered_piece_and_loop_new_take_keeps_complete_passes() {
        let (_directory, mut session, a, b) = two_tracks();
        record(
            &mut session,
            &[(a, Mode::Replace, vec![pass(0, 12_000, 0, 12_000)])],
        );
        let shape: Vec<_> = session
            .view
            .project
            .audio_parts
            .parts(a)
            .iter()
            .map(|p| (p.start * 25, p.frames, p.muted))
            .collect();
        assert_eq!(
            shape,
            [
                (0, 12_000, false),
                (24_000, 24_000, false),
                (12_000, 12_000, false)
            ]
        );
        record(
            &mut session,
            &[(
                b,
                Mode::NewTake,
                vec![
                    pass(0, 0, 0, 24_000),
                    pass(1, 0, 24_000, 24_000),
                    pass(2, 0, 48_000, 10_000),
                ],
            )],
        );
        let host = &session.view.project.audio_parts.parts(b)[0];
        assert_eq!(host.take_count(), 2, "the pass cut short is not a take");
        assert_eq!(host.frames, 24_000);
        assert_eq!(
            sections(&session, b)[0].2,
            1,
            "the last complete pass plays"
        );
        session.view.project.validate().unwrap();
    }
}
