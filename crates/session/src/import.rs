//! T14 phase 4: audio import (R27, R28) as a background job, committed as one undo step.

use super::{Edit, Result, Session, TrackSlot};
use clef_engine::media::{self, Imported, Refusal};
use clef_model::{
    audio::{AudioPart, AudioParts, Media},
    project::{
        AudioTrack, ChannelFormat, PACKAGE_AUDIO, PACKAGE_PEAKS, TemporaryDirectory, TrackKind,
    },
};
use std::{
    collections::HashSet,
    path::{Path, PathBuf},
    sync::{
        Arc,
        atomic::{AtomicBool, AtomicU64, Ordering},
    },
};

/// The import in progress, as the UI shows it.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ImportProgress {
    pub bouncing: bool,
    /// True while converting the project's media to the device rate (U7).
    pub converting: bool,
    /// Source file names, in import order.
    pub files: Vec<String>,
    /// Files finished so far (imported or refused).
    pub done: usize,
    /// Progress of the running file, in per mille.
    pub permille: u64,
}

/// The outcome of the last import, for the refused-files call-out (U8).
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ImportReport {
    pub imported: usize,
    /// (file name, reason) for every file that was not imported.
    pub refused: Vec<(String, String)>,
}

pub(super) struct ImportJob {
    bounce: Option<AudioGlue>,
    /// T14 U7: the media this job converts to the device rate (empty for an import).
    convert: Vec<u64>,
    sources: Vec<PathBuf>,
    /// Final file names in `Audio/`, chosen when the job started.
    names: Vec<String>,
    track: Option<u64>,
    at: u64,
    rate: u32,
    done: Arc<AtomicU64>,
    progress: Arc<AtomicU64>,
    cancel: Arc<AtomicBool>,
    thread: Option<std::thread::JoinHandle<Vec<std::result::Result<Imported, Refusal>>>>,
}

struct AudioGlue {
    expected: Arc<AudioParts>,
    timeline: clef_model::timeline::Timeline,
    epoch: u64,
    staging: TemporaryDirectory,
    destination: PathBuf,
    track: u64,
    parts: HashSet<u64>,
    start: (u64, u32),
}

impl Drop for ImportJob {
    fn drop(&mut self) {
        self.cancel.store(true, Ordering::Release);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

/// A file name in `folder` that neither the project nor the folder uses yet (R7: the base
/// name, then a numeric suffix).
pub(super) fn unique_file(folder: &Path, stem: &str, taken: &HashSet<String>) -> String {
    let stem: String = stem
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
        .map(|n| {
            if n == 1 {
                format!("{stem}.wav")
            } else {
                format!("{stem} {n}.wav")
            }
        })
        .find(|name| !taken.contains(&name.to_lowercase()) && !folder.join(name).exists())
        .expect("an unused name exists")
}

impl Session {
    pub(super) fn start_audio_glue(&mut self, track: u64, parts: Vec<u64>) -> Result<()> {
        use clef_engine::disk::{Source, TrackAudio, TrackParts};
        if self.import.is_some() || !self.history_available() {
            return Err("Stop transport and wait for media operations before gluing.".into());
        }
        let parts: HashSet<_> = parts.into_iter().collect();
        if parts.len() < 2 {
            return Ok(());
        }
        let format = self
            .track(track)?
            .kind
            .audio()
            .ok_or("Glue needs an audio track.")?
            .format;
        let rate = self.device_rate()?;
        let timeline = self.view.project.timeline.clone();
        let map = clef_engine::transport::SampleMap::new(&timeline, rate)?;
        let grid = crate::audio_take::MapGrid::new(&timeline, rate)?;
        let expected = self.view.project.audio_parts.clone();
        let picked: Vec<_> = expected
            .parts(track)
            .iter()
            .filter(|part| parts.contains(&part.id))
            .cloned()
            .collect();
        if picked.len() != parts.len() {
            return Err("All glued regions must exist on the same track.".into());
        }
        let start = picked
            .iter()
            .map(|part| part.start_frame(&grid))
            .min()
            .unwrap();
        let end = picked
            .iter()
            .map(|part| part.end_frame(&grid))
            .max()
            .unwrap();
        if expected.parts(track).iter().any(|part| {
            !parts.contains(&part.id)
                && part.start_frame(&grid) < end
                && start < part.end_frame(&grid)
        }) {
            return Err("Glue would change an untouched overlapping audio region.".into());
        }
        let package = self
            .media_package()
            .ok_or("Save the project before gluing audio.")?;
        let folder = package.join(PACKAGE_AUDIO);
        let name = unique_file(
            &folder,
            "Glued Audio",
            &expected
                .media
                .iter()
                .map(|media| media.file.to_lowercase())
                .collect(),
        );
        let staging = TemporaryDirectory::in_folder(&folder, "bounce")?;
        let output = staging.0.join("bounce.wav");
        let mut pieces = (*expected).clone();
        pieces.tracks.clear();
        pieces.tracks.insert(track, picked);
        let resolve = |id| {
            let media = expected.media(id)?;
            (media.rate == rate).then(|| Source {
                path: folder.join(&media.file),
                channels: media.channels,
                frames: media.frames,
            })
        };
        for id in pieces.parts(track).iter().flat_map(AudioPart::media_ids) {
            if resolve(id).is_none_or(|source| !source.path.is_file()) {
                return Err(
                    "Restoring missing media or converting its rate is required before glue."
                        .into(),
                );
            }
        }
        let cancelled = Arc::new(AtomicBool::new(false));
        let progress = Arc::new(AtomicU64::new(0));
        let thread = {
            let (cancelled, progress) = (cancelled.clone(), progress.clone());
            let anti_click = self.view.anti_click;
            std::thread::Builder::new()
                .name("clef-bounce".into())
                .spawn(move || {
                    let media = |id| {
                        let media = pieces.media(id)?;
                        Some(Source {
                            path: folder.join(&media.file),
                            channels: media.channels,
                            frames: media.frames,
                        })
                    };
                    let plan = TrackAudio::new(
                        &TrackParts {
                            format,
                            parts: &pieces,
                            track,
                            anti_click,
                            solo: None,
                            media: &media,
                            silence: None,
                        },
                        &map,
                    );
                    vec![
                        plan.bounce(&output, [start, end], rate, &cancelled, &progress)
                            .map(|channels| Imported {
                                channels,
                                frames: end - start,
                                peaks: media::Peaks::from_interleaved(&[], usize::from(channels)),
                            }),
                    ]
                })?
        };
        self.view.import = Some(ImportProgress {
            bouncing: true,
            files: vec![name.clone()],
            ..Default::default()
        });
        self.import = Some(ImportJob {
            bounce: Some(AudioGlue {
                expected,
                timeline,
                epoch: self.view.project_epoch,
                destination: package.join(PACKAGE_AUDIO).join(name),
                staging,
                track,
                parts,
                start: clef_model::audio::exact(&grid, start),
            }),
            convert: Vec::new(),
            sources: Vec::new(),
            names: Vec::new(),
            track: None,
            at: 0,
            rate,
            done: Arc::new(AtomicU64::new(0)),
            progress,
            cancel: cancelled,
            thread: Some(thread),
        });
        Ok(())
    }

    /// Start importing `files` (R27): onto audio track `track` at `at` ticks, further files on
    /// new audio tracks below it, or every file on a new track when `track` is `None`.
    pub(super) fn start_import(
        &mut self,
        files: Vec<PathBuf>,
        track: Option<u64>,
        at: u64,
    ) -> Result<()> {
        if self.import.is_some() {
            return Err("Wait for the running import to finish.".into());
        }
        if files.is_empty() {
            return Err("Choose at least one file to import.".into());
        }
        let package = self
            .media_package()
            .ok_or("Save the project before importing audio.")?;
        if let Some(id) = track
            && !self.track(id)?.is_audio()
        {
            return Err("Audio imports onto an audio track.".into());
        }
        let rate = self.device_rate()?;
        let folder = package.join(PACKAGE_AUDIO);
        let mut taken: HashSet<String> = self
            .view
            .project
            .audio_parts
            .media
            .iter()
            .map(|media| media.file.to_lowercase())
            .collect();
        let names: Vec<String> = files
            .iter()
            .map(|file| {
                let stem = file
                    .file_stem()
                    .map_or("Audio".into(), |stem| stem.to_string_lossy());
                let name = unique_file(&folder, &stem, &taken);
                taken.insert(name.to_lowercase());
                name
            })
            .collect();
        let mut job = self.spawn_job(&package, files, names, rate, false)?;
        job.track = track;
        job.at = at;
        self.import = Some(job);
        Ok(())
    }

    /// Decode `sources` into `names` in the package's `Audio/` at `rate` on a background thread.
    fn spawn_job(
        &mut self,
        package: &Path,
        sources: Vec<PathBuf>,
        names: Vec<String>,
        rate: u32,
        converting: bool,
    ) -> Result<ImportJob> {
        let folder = package.join(PACKAGE_AUDIO);
        let (done, progress, cancel) = (
            Arc::new(AtomicU64::new(0)),
            Arc::new(AtomicU64::new(0)),
            Arc::new(AtomicBool::new(false)),
        );
        let bits = self.view.project.format.bits;
        let thread = {
            let (sources, names) = (sources.clone(), names.clone());
            let (done, progress, cancel) = (done.clone(), progress.clone(), cancel.clone());
            let peaks = package.join(PACKAGE_PEAKS);
            std::thread::Builder::new()
                .name("clef-import".into())
                .spawn(move || {
                    let mut results = Vec::with_capacity(sources.len());
                    for (source, name) in sources.iter().zip(&names) {
                        progress.store(0, Ordering::Relaxed);
                        let destination = folder.join(name);
                        let result =
                            media::import(source, &destination, rate, bits, &progress, &cancel);
                        if let Ok(imported) = &result
                            && let Some(signature) = media::signature(&destination)
                        {
                            // The cache is rebuildable: failing to store it costs nothing.
                            let _ = imported
                                .peaks
                                .write(&peaks.join(format!("{name}.peaks")), signature);
                        }
                        results.push(result);
                        done.fetch_add(1, Ordering::Release);
                    }
                    results
                })?
        };
        self.view.import = Some(ImportProgress {
            bouncing: false,
            converting,
            files: sources
                .iter()
                .map(|file| {
                    file.file_name()
                        .map_or_else(String::new, |n| n.to_string_lossy().into())
                })
                .collect(),
            done: 0,
            permille: 0,
        });
        Ok(ImportJob {
            bounce: None,
            convert: Vec::new(),
            sources,
            names,
            track: None,
            at: 0,
            rate,
            done,
            progress,
            cancel,
            thread: Some(thread),
        })
    }

    /// T14 U7: convert every media at another rate than the device into new files at the
    /// device rate (originals kept); committed as one undo step when the job finishes.
    pub(super) fn start_convert(&mut self) -> Result<()> {
        if self.import.is_some() {
            return Err("Wait for the running import to finish.".into());
        }
        let package = self
            .media_package()
            .ok_or("Save the project before converting audio.")?;
        let rate = self.device_rate()?;
        let folder = package.join(PACKAGE_AUDIO);
        let mut taken: HashSet<String> = self
            .view
            .project
            .audio_parts
            .media
            .iter()
            .map(|media| media.file.to_lowercase())
            .collect();
        let targets: Vec<_> = self
            .view
            .project
            .audio_parts
            .media
            .iter()
            .filter(|media| media.rate != rate && !self.view.missing_media.contains(&media.id))
            .cloned()
            .collect();
        if targets.is_empty() {
            return Err("Every audio file already matches the device rate.".into());
        }
        let khz = if rate % 1000 == 0 {
            format!("{}k", rate / 1000)
        } else {
            format!("{:.1}k", f64::from(rate) / 1000.0)
        };
        let names: Vec<String> = targets
            .iter()
            .map(|media| {
                let stem = media.file.strip_suffix(".wav").unwrap_or(&media.file);
                let name = unique_file(&folder, &format!("{stem} {khz}"), &taken);
                taken.insert(name.to_lowercase());
                name
            })
            .collect();
        let sources = targets
            .iter()
            .map(|media| folder.join(&media.file))
            .collect();
        let mut job = self.spawn_job(&package, sources, names, rate, true)?;
        job.convert = targets.iter().map(|media| media.id).collect();
        self.import = Some(job);
        Ok(())
    }

    fn commit_convert(
        &mut self,
        job: &ImportJob,
        results: Vec<std::result::Result<Imported, Refusal>>,
    ) -> Result<()> {
        let mut report = ImportReport::default();
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let parts = Arc::make_mut(&mut project.audio_parts);
        for ((id, name), result) in job.convert.iter().zip(&job.names).zip(results) {
            let Some(old) = parts.media(*id).cloned() else {
                continue;
            };
            let imported = match result {
                Ok(imported) => imported,
                Err(refusal) => {
                    report
                        .refused
                        .push((old.file.clone(), refusal.reason().into()));
                    continue;
                }
            };
            report.imported += 1;
            let scale = |frames: u64| {
                (u128::from(frames) * u128::from(job.rate) / u128::from(old.rate.max(1))) as u64
            };
            for part in parts.tracks.values_mut().flatten() {
                if part.media == *id {
                    part.offset = scale(part.offset).min(imported.frames.saturating_sub(1));
                    part.frames = scale(part.frames).clamp(1, imported.frames - part.offset);
                }
            }
            let media = parts
                .media
                .iter_mut()
                .find(|media| media.id == *id)
                .expect("found above");
            media.file = name.clone();
            media.rate = job.rate;
            media.frames = imported.frames;
            media.channels = imported.channels;
        }
        self.view.import_report = Some(report);
        self.view.notice += 1;
        project.validate()?;
        let after = project.audio_parts.clone();
        if after == before {
            return Ok(());
        }
        self.view.project = project;
        self.record_edit(Edit::Audio {
            label: "Convert Audio",
            before,
            after,
            added: Vec::new(),
        });
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    /// T14 R32: copy `path` into the package as the missing file of media `id` (converted to
    /// its rate when needed). A file with another channel count or length is refused.
    pub(super) fn relink_media(&mut self, id: u64, path: &Path) -> Result<()> {
        let package = self
            .media_package()
            .ok_or("Save the project before relinking audio.")?;
        let media = self
            .view
            .project
            .audio_parts
            .media(id)
            .cloned()
            .ok_or("The audio file is no longer in the project.")?;
        let destination = package.join(PACKAGE_AUDIO).join(&media.file);
        if destination.exists() {
            return Err(format!("{} is not missing.", media.file).into());
        }
        let (progress, cancel) = (AtomicU64::new(0), AtomicBool::new(false));
        let imported = media::import(
            path,
            &destination,
            media.rate,
            self.view.project.format.bits,
            &progress,
            &cancel,
        )
        .map_err(|refusal| refusal.reason().to_string())?;
        if imported.channels != media.channels || imported.frames.abs_diff(media.frames) > 1 {
            let _ = std::fs::remove_file(&destination);
            return Err(format!(
                "{} has {} channels and {} frames; the missing file had {} and {}.",
                path.file_name()
                    .map_or_else(String::new, |n| n.to_string_lossy().into()),
                imported.channels,
                imported.frames,
                media.channels,
                media.frames
            )
            .into());
        }
        if let Some(signature) = media::signature(&destination) {
            let _ = imported.peaks.write(
                &package
                    .join(PACKAGE_PEAKS)
                    .join(format!("{}.peaks", media.file)),
                signature,
            );
        }
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    pub(super) fn cancel_import(&mut self) {
        if let Some(job) = &self.import {
            job.cancel.store(true, Ordering::Release);
        }
    }

    /// The device rate imports convert to: the running engine's, else the configured one.
    fn device_rate(&self) -> Result<u32> {
        if let Some(engine) = &self.engine {
            return Ok(engine.rate());
        }
        // The rate audio last ran at, which the device keeps unless the settings change.
        if self.worker_rate != 0 {
            return Ok(self.worker_rate);
        }
        let devices = super::Devices::enumerate()?;
        Ok(super::audio::resolve(
            &devices,
            self.view.project.audio.as_ref(),
            self.preferences.audio.as_ref(),
            &self.preferences.device_name,
        )?
        .settings
        .rate)
    }

    /// Publish the running import's progress and commit it once it has finished.
    pub(super) fn poll_import(&mut self) {
        let Some(job) = &self.import else {
            return;
        };
        let finished = job
            .thread
            .as_ref()
            .is_none_or(|thread| thread.is_finished());
        if let Some(view) = &mut self.view.import {
            view.done = job.done.load(Ordering::Acquire) as usize;
            view.permille = job.progress.load(Ordering::Relaxed);
        }
        if !finished {
            return;
        }
        let mut job = self.import.take().expect("checked above");
        self.view.import = None;
        let results = job
            .thread
            .take()
            .and_then(|thread| thread.join().ok())
            .unwrap_or_default();
        let committed = if let Some(bounce) = &job.bounce {
            self.commit_audio_glue(&job, bounce, results)
        } else if job.convert.is_empty() {
            self.commit_import(&job, results)
        } else {
            self.commit_convert(&job, results)
        };
        if let Err(error) = committed {
            self.view.message = error.to_string();
        }
    }

    fn commit_audio_glue(
        &mut self,
        job: &ImportJob,
        bounce: &AudioGlue,
        results: Vec<std::result::Result<Imported, Refusal>>,
    ) -> Result<()> {
        if job.cancel.load(Ordering::Acquire) {
            return Err("Audio glue cancelled.".into());
        }
        let result = results.into_iter().next().ok_or("Audio glue failed.")?;
        let rendered = result.map_err(|error| error.reason())?;
        if self.view.project_epoch != bounce.epoch
            || !Arc::ptr_eq(&self.view.project.audio_parts, &bounce.expected)
            || self.view.project.timeline != bounce.timeline
            || self.device_rate()? != job.rate
            || !self.history_available()
        {
            return Err("The project changed during audio glue.".into());
        }
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let (media, id) = (project.next_id, project.next_id + 1);
        project.next_id += 2;
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(Media {
            id: media,
            file: bounce
                .destination
                .file_name()
                .unwrap()
                .to_string_lossy()
                .into(),
            channels: rendered.channels,
            rate: job.rate,
            frames: rendered.frames,
        });
        let row = parts
            .tracks
            .get_mut(&bounce.track)
            .ok_or("The audio track was removed.")?;
        row.retain(|part| !bounce.parts.contains(&part.id));
        row.push(AudioPart {
            id,
            media,
            start: bounce.start.0,
            nudge: bounce.start.1,
            frames: rendered.frames,
            ..Default::default()
        });
        row.sort_by_key(|part| (part.start, part.nudge));
        project.validate()?;
        std::fs::hard_link(bounce.staging.0.join("bounce.wav"), &bounce.destination)?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.view.solo_takes.remove(&bounce.track);
        self.record_edit(Edit::Audio {
            label: "Glue Audio Regions",
            before,
            after,
            added: Vec::new(),
        });
        self.view.message = "Glued audio regions.".into();
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }

    fn commit_import(
        &mut self,
        job: &ImportJob,
        results: Vec<std::result::Result<Imported, Refusal>>,
    ) -> Result<()> {
        let mut report = ImportReport::default();
        let mut imported = Vec::new();
        for ((source, name), result) in job.sources.iter().zip(&job.names).zip(results) {
            match result {
                Ok(file) => imported.push((name.clone(), file)),
                Err(refusal) => report.refused.push((
                    source
                        .file_name()
                        .map_or_else(String::new, |n| n.to_string_lossy().into()),
                    refusal.reason().into(),
                )),
            }
        }
        report.imported = imported.len();
        self.view.import_report = Some(report);
        self.view.notice += 1;
        if imported.is_empty() {
            return Ok(());
        }
        let target = job.track.filter(|id| {
            self.view
                .project
                .tracks
                .iter()
                .any(|t| t.id == *id && t.is_audio())
        });
        let before = self.view.project.audio_parts.clone();
        let mut project = self.view.project.clone();
        let mut added = Vec::new();
        let mut insert_at = target
            .and_then(|id| project.tracks.iter().position(|t| t.id == id))
            .map_or(project.tracks.len(), |index| index + 1);
        let parts = Arc::make_mut(&mut project.audio_parts);
        for (index, (file, imported)) in imported.into_iter().enumerate() {
            let track = match (index, target) {
                (0, Some(id)) => id,
                _ => {
                    if project.tracks.len() >= clef_model::project::MAX_TRACKS {
                        return Err("project track safety limit reached".into());
                    }
                    let id = project.next_id;
                    project.next_id += 1;
                    let format = if imported.channels == 2 {
                        ChannelFormat::Stereo
                    } else {
                        ChannelFormat::Mono
                    };
                    let name = Path::new(&file)
                        .file_stem()
                        .map_or("Audio".into(), |stem| stem.to_string_lossy().into_owned());
                    let track = clef_model::project::Track {
                        midi_input: Default::default(),
                        id,
                        name,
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
                        automation: Default::default(),
                        inserts: Vec::new(),
                        colour: Some(clef_model::project::next_track_colour(project.tracks.len())),
                        state: Default::default(),
                    };
                    project.tracks.insert(insert_at, track.clone());
                    added.push(TrackSlot {
                        track,
                        index: insert_at,
                        clips: Vec::new(),
                        audio: Vec::new(),
                    });
                    insert_at += 1;
                    id
                }
            };
            let (media, part) = (project.next_id, project.next_id + 1);
            project.next_id += 2;
            parts.media.push(Media {
                id: media,
                file,
                channels: imported.channels,
                rate: job.rate,
                frames: imported.frames,
            });
            parts.tracks.entry(track).or_default().push(AudioPart {
                id: part,
                media,
                start: job.at,
                offset: 0,
                frames: imported.frames,
                ..AudioPart::default()
            });
        }
        project.validate()?;
        let after = project.audio_parts.clone();
        self.view.project = project;
        self.record_edit(Edit::Audio {
            label: "Import Audio",
            before,
            after,
            added,
        });
        self.refresh_missing_media();
        self.sync_audio_tracks()
    }
}

/// T14 R29: the peaks of `file` in `package`: the stored cache when it matches the media,
/// else rebuilt from the media and stored again. Runs on a background thread.
pub fn load_peaks(package: &Path, file: &str, cancel: &AtomicBool) -> Option<media::Peaks> {
    let source = package.join(PACKAGE_AUDIO).join(file);
    let signature = media::signature(&source)?;
    let cache = package.join(PACKAGE_PEAKS).join(format!("{file}.peaks"));
    if let Some(peaks) = media::Peaks::read(&cache, signature) {
        return Some(peaks);
    }
    let peaks = media::Peaks::build(&source, cancel)?;
    let _ = std::fs::create_dir_all(package.join(PACKAGE_PEAKS));
    let _ = peaks.write(&cache, signature);
    Some(peaks)
}
