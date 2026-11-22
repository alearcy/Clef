//! T14 phase 4: audio import (R27, R28) as a background job, committed as one undo step.

use super::{Edit, Result, Session, TrackSlot};
use clef_engine::media::{self, Imported, Refusal};
use clef_model::{
    audio::{AudioPart, Media},
    project::{AudioTrack, ChannelFormat, PACKAGE_AUDIO, PACKAGE_PEAKS, TrackKind},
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
        let (done, progress, cancel) = (
            Arc::new(AtomicU64::new(0)),
            Arc::new(AtomicU64::new(0)),
            Arc::new(AtomicBool::new(false)),
        );
        let bits = self.view.project.format.bits;
        let thread = {
            let (sources, names) = (files.clone(), names.clone());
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
            files: files
                .iter()
                .map(|file| {
                    file.file_name()
                        .map_or_else(String::new, |n| n.to_string_lossy().into())
                })
                .collect(),
            done: 0,
            permille: 0,
        });
        self.import = Some(ImportJob {
            sources: files,
            names,
            track,
            at,
            rate,
            done,
            progress,
            cancel,
            thread: Some(thread),
        });
        Ok(())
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
        if let Err(error) = self.commit_import(&job, results) {
            self.view.message = error.to_string();
        }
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
                muted: false,
                name: String::new(),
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
