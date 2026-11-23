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
use std::{collections::HashSet, path::Path, sync::Arc};

pub(super) struct AudioRecording {
    take: take::Take,
    map: SampleMap,
    rate: u32,
    /// The recorded tracks and the ticks the take writes on them, start and optional end: the
    /// parts there stay silent while it runs (user decision 2026-11-23).
    pub(super) tracks: Vec<u64>,
    pub(super) silence: (u64, Option<u64>),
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
/// muted parts; the rest of each part stays as it was.
fn cover(
    parts: &mut AudioParts,
    track: u64,
    [from, to]: [u64; 2],
    map: &SampleMap,
    next_id: &mut u64,
) {
    let Some(list) = parts.tracks.get_mut(&track) else {
        return;
    };
    let mut result = Vec::with_capacity(list.len() + 2);
    for part in list.drain(..) {
        let start = map.sample_at(part.start);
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
            result.push(AudioPart {
                frames: from - start,
                ..part.clone()
            });
        }
        let (a, b) = (start.max(from), end.min(to));
        if let Some((tick, offset, frames)) = place(map, a, part.offset + (a - start), b - a) {
            result.push(AudioPart {
                id: if start < from { id() } else { part.id },
                start: tick,
                offset,
                frames,
                muted: true,
                ..part.clone()
            });
        }
        if end > to
            && let Some((tick, offset, frames)) =
                place(map, to, part.offset + (to - start), end - to)
        {
            result.push(AudioPart {
                id: id(),
                start: tick,
                offset,
                frames,
                ..part.clone()
            });
        }
    }
    // Muted pieces paint first; the order among playing parts is kept.
    result.sort_by_key(|part| !part.muted);
    *list = result;
}

/// T14 R26a: the tempo map at the device rate as the parts' grid.
pub(super) struct MapGrid(pub SampleMap);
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
        let ids = tracks.iter().map(|track| track.id).collect();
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
        if self.recording.is_none() {
            self.view.recording = false;
        }
        let committed = self.commit_take(outcome, &recording.map, recording.rate);
        // The recorded range plays again (the new parts, or what was there).
        let synced = self.sync_audio_tracks();
        committed.and(synced)
    }

    fn commit_take(&mut self, outcome: Outcome, map: &SampleMap, rate: u32) -> Result<()> {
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
        for recorded in &outcome.tracks {
            self.add_recorded(&mut project, recorded, map, rate)?;
        }
        project.validate()?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.record_edit(Edit::Audio {
            label: "Record Audio",
            before,
            after,
            added: Vec::new(),
        });
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    /// One recorded file: its media, one part per pass (earlier passes muted, R20a), and the
    /// covered pieces of older parts muted (R22).
    fn add_recorded(
        &self,
        project: &mut clef_model::project::Project,
        recorded: &Recorded,
        map: &SampleMap,
        rate: u32,
    ) -> Result<()> {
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
        for segment in &recorded.segments {
            cover(parts, recorded.track, span(segment), map, &mut next);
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
        // Earlier passes are muted and paint under everything; the last pass goes on top.
        let (muted, playing): (Vec<_>, Vec<_>) = new_parts.drain(..).partition(|p| p.muted);
        list.extend(muted);
        list.sort_by_key(|part| !part.muted);
        list.extend(playing);
        if list.is_empty() {
            parts.tracks.remove(&recorded.track);
        }
        project.next_id = next;
        Ok(())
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
            self.add_recorded(&mut project, &recorded, &map, found.info.rate)?;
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
        cover(&mut parts, 5, [2_000, 4_000], &map, &mut next);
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
}
