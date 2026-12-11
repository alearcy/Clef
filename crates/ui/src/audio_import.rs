//! T14 phase 4b: Import Audio…, file drops, the save question, and the import call-outs.

use crate::{
    App, FileMode, FilePicker, Transition,
    primitives::{
        notice_box::{NoticeBox, Outcome},
        text,
        text_button::TextButton,
        window_frame::ToolWindow,
    },
};
use clef_session::Action;
use eframe::egui;
use std::path::{Path, PathBuf};

/// The audio files Import Audio… lists and a drop accepts (R27).
pub const AUDIO_EXTENSIONS: [&str; 6] = ["wav", "wave", "aif", "aiff", "flac", "mp3"];

pub fn is_audio_file(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| AUDIO_EXTENSIONS.contains(&e.to_ascii_lowercase().as_str()))
}

/// T14: the import call-out shows after half a second, so short imports never flash it.
const PROGRESS_DELAY: std::time::Duration = std::time::Duration::from_millis(500);

#[derive(Default)]
pub struct ImportUi {
    /// The import waiting for the user to save the project first (decision 2026-11-22).
    question: Option<Transition>,
    started: Option<std::time::Instant>,
    /// The report last turned into a refused-files notice, so it shows once.
    reported: Option<clef_session::ImportReport>,
    refused: Vec<[String; 3]>,
    imported: usize,
    /// The interrupted-recording notice was closed with Escape for this opening.
    interrupted_dismissed: bool,
    /// The missing-audio and rate notices were answered for this project (its epoch).
    missing_answered: Option<u64>,
    rate_answered: Option<u64>,
    /// Missing media still to locate after the current Relink picker (D05 walks them).
    relink_queue: Vec<u64>,
    /// Where the import call-out shows: over the timeline (D05).
    anchor: Option<egui::Pos2>,
}

impl ImportUi {
    pub fn set_anchor(&mut self, anchor: egui::Pos2) {
        self.anchor = Some(anchor);
    }

    /// Gallery: mark the missing-audio and rate notices answered for project `epoch`.
    pub(crate) fn answer(&mut self, epoch: u64, missing: bool, rate: bool) {
        if missing {
            self.missing_answered = Some(epoch);
        }
        if rate {
            self.rate_answered = Some(epoch);
        }
    }
}

impl App {
    /// Import `files` onto audio track `track` at `at` ticks (or new tracks). A project that
    /// is not a package yet asks to be saved first; the import continues after the save.
    pub(crate) fn import_audio(&mut self, files: Vec<PathBuf>, track: Option<u64>, at: u64) {
        let files: Vec<_> = files.into_iter().filter(|f| is_audio_file(f)).collect();
        if files.is_empty() {
            self.status = "Clef imports WAV, AIFF, FLAC and MP3 files.".into();
            return;
        }
        let next = Transition::Import(files, track, at);
        if self
            .view
            .path
            .as_deref()
            .is_some_and(clef_model::project::is_package)
        {
            self.perform_import(next);
        } else {
            self.ask_to_save(next);
        }
    }

    /// Ask to save the project first (it is not a package yet); `next` runs after the save.
    pub(crate) fn ask_to_save(&mut self, next: Transition) {
        self.import_ui.question = Some(next);
    }

    /// T14 R4a: Record with armed audio tracks into a project that is not a package. An
    /// untitled, read-only or recovered project asks once, so the user picks where it goes
    /// (Save As); a saved single-file project is converted in place without asking. Recording
    /// starts once the save succeeds.
    pub(crate) fn save_before_recording(&mut self) {
        if self.view.read_only || self.view.path.is_none() {
            self.ask_to_save(Transition::Record);
            return;
        }
        self.pending_after_save = Some(Transition::Record);
        self.save(false);
    }

    #[cfg(test)]
    pub(crate) fn import_ui_question(&self) -> Option<&Transition> {
        self.import_ui.question.as_ref()
    }

    pub(crate) fn perform_import(&mut self, next: Transition) {
        if let Transition::Import(files, track, at) = next {
            self.import_ui.started = Some(std::time::Instant::now());
            self.send(Action::ImportAudio { files, track, at });
        }
    }

    /// Import Audio…: pick one file; it goes onto the selected audio track at the playhead, or
    /// onto a new audio track.
    pub(crate) fn open_import_picker(&mut self) {
        self.file = Some(FilePicker::new(FileMode::Import, self.view.path.as_ref()));
    }

    pub(crate) fn import_target(&self) -> (Option<u64>, u64) {
        let track = self.view.selected.filter(|id| {
            self.view
                .project
                .tracks
                .iter()
                .any(|t| t.id == *id && t.is_audio())
        });
        (track, self.view.transport.tick)
    }

    /// The save question, the progress call-out and the refused-files notice.
    pub(crate) fn import_dialogs(&mut self, ctx: &egui::Context) {
        if let Some(next) = self.import_ui.question.take() {
            let single_file = self.view.path.is_some();
            let (heading, body) = if matches!(next, Transition::Record) {
                (
                    "Save the project to record audio?",
                    "Audio files live inside the project. Save it first; recording starts once \
                     it is saved.",
                )
            } else {
                (
                    "Save the project to import audio?",
                    "Audio files live inside the project. Save it first; the import continues \
                     once it is saved.",
                )
            };
            let outcome = NoticeBox::new(
                "import-save-question",
                heading,
                body,
                if single_file {
                    "Save ↩"
                } else {
                    "Save As… ↩"
                },
            )
            .question()
            .secondary("Cancel")
            .show(ctx);
            match outcome {
                Some(Outcome::Primary) => {
                    self.pending_after_save = Some(next);
                    self.save(false);
                }
                Some(_) => {}
                None => self.import_ui.question = Some(next),
            }
        }
        if let Some(progress) = self.view.import.clone() {
            let started = *self
                .import_ui
                .started
                .get_or_insert_with(std::time::Instant::now);
            if started.elapsed() >= PROGRESS_DELAY {
                let mut open = true;
                let mut cancel = ctx.input(|i| i.key_pressed(egui::Key::Escape));
                let mut window = ToolWindow::new(if progress.bouncing {
                    "Bouncing Audio in Place"
                } else if progress.converting {
                    "Converting Audio"
                } else {
                    "Importing Audio"
                })
                .width(380.0);
                if let Some(anchor) = self.import_ui.anchor {
                    window = window.position(anchor);
                }
                window.show(ctx, &mut open, |ui| {
                    for (index, file) in progress.files.iter().enumerate() {
                        let state = match index.cmp(&progress.done) {
                            std::cmp::Ordering::Less => "Done".to_string(),
                            std::cmp::Ordering::Equal => {
                                format!("{} %", progress.permille / 10)
                            }
                            std::cmp::Ordering::Greater => "Waiting".to_string(),
                        };
                        text::caption(ui, &format!("{file} · {state}"));
                    }
                    let cancel_label = if progress.bouncing {
                        "Cancel Bounce"
                    } else if progress.converting {
                        "Cancel Conversion"
                    } else {
                        "Cancel Import"
                    };
                    if TextButton::new(cancel_label).show(ui).clicked() {
                        cancel = true;
                    }
                });
                if cancel || !open {
                    self.send(Action::CancelImport);
                }
            } else {
                ctx.request_repaint_after(PROGRESS_DELAY);
            }
        } else {
            self.import_ui.started = None;
        }
        if self.view.import_report != self.import_ui.reported {
            self.import_ui.reported = self.view.import_report.clone();
            if let Some(report) = &self.view.import_report {
                self.import_ui.imported = report.imported;
                self.import_ui.refused = report
                    .refused
                    .iter()
                    .map(|(file, reason)| [file.clone(), reason.clone(), String::new()])
                    .collect();
            }
        }
        let epoch = self.view.project_epoch;
        // T14 R31 (D05): missing audio on open; Relink… walks the files one at a time.
        if !self.view.missing_media.is_empty()
            && self.import_ui.missing_answered != Some(epoch)
            && self.file.is_none()
        {
            let parts = &self.view.project.audio_parts;
            let rows: Vec<[String; 3]> = self
                .view
                .missing_media
                .iter()
                .filter_map(|id| parts.media(*id))
                .map(|media| {
                    let count = parts
                        .tracks
                        .values()
                        .flatten()
                        .filter(|part| part.media == media.id)
                        .count();
                    [media.file.clone(), count.to_string(), "Audio/".into()]
                })
                .collect();
            let heading = if rows.len() == 1 {
                "An audio file is missing".to_string()
            } else {
                format!("{} audio files are missing", rows.len())
            };
            match NoticeBox::new(
                "missing-audio",
                &heading,
                "Their parts play silence. Relink finds each file and copies it into the project.",
                "Relink… ↩",
            )
            .rows(&["File", "Parts", "Last location"], &rows)
            .secondary("Later")
            .show(ctx)
            {
                Some(Outcome::Primary) => {
                    self.import_ui.missing_answered = Some(epoch);
                    self.import_ui.relink_queue = self.view.missing_media.iter().copied().collect();
                    self.next_relink();
                }
                Some(_) => self.import_ui.missing_answered = Some(epoch),
                None => {}
            }
        }
        // T14 R26 (U7): media at another rate than the device.
        if !self.view.unavailable_media.is_empty()
            && self.import_ui.rate_answered != Some(epoch)
            && self.view.import.is_none()
            && self.file.is_none()
        {
            let parts = &self.view.project.audio_parts;
            let khz = |rate: u32| {
                let value = f64::from(rate) / 1000.0;
                if value.fract() == 0.0 {
                    format!("{value:.0} kHz")
                } else {
                    format!("{value:.1} kHz")
                }
            };
            let rows: Vec<[String; 3]> = self
                .view
                .unavailable_media
                .iter()
                .filter_map(|id| parts.media(*id))
                .map(|media| {
                    let count = parts
                        .tracks
                        .values()
                        .flatten()
                        .filter(|part| part.media == media.id)
                        .count();
                    [media.file.clone(), khz(media.rate), count.to_string()]
                })
                .collect();
            let rate = khz(self.view.rate);
            let heading = if rows.len() == 1 {
                format!("1 audio file does not match {rate}")
            } else {
                format!("{} audio files do not match {rate}", rows.len())
            };
            let body = format!(
                "These parts play silence at the device rate. Convert copies them at {rate}; the \
                 originals stay in the project."
            );
            match NoticeBox::new("rate-mismatch", &heading, &body, "Convert ↩")
                .rows(&["File", "Rate", "Parts"], &rows)
                .secondary("Later")
                .show(ctx)
            {
                Some(Outcome::Primary) => {
                    self.import_ui.rate_answered = Some(epoch);
                    self.import_ui.started = Some(std::time::Instant::now());
                    self.send(Action::ConvertMedia);
                }
                Some(_) => self.import_ui.rate_answered = Some(epoch),
                None => {}
            }
        }
        // T14 R23 (D106 stopped form): the take the disk stopped is already in the project.
        if let Some(stopped) = &self.view.take_stopped
            && NoticeBox::new("take-stopped", &stopped.heading, &stopped.reason, "OK ↩")
                .rows(&["Track", "File", "Kept"], &stopped.rows)
                .show(ctx)
                .is_some()
        {
            self.send(Action::DismissTakeStopped);
        }
        // T14 U6: interrupted recordings found when the project opened.
        if !self.view.interrupted.is_empty() && !self.import_ui.interrupted_dismissed {
            let rows: Vec<[String; 3]> = self
                .view
                .interrupted
                .iter()
                .map(|found| {
                    [
                        found.track.clone(),
                        found.file.clone(),
                        found.length.clone(),
                    ]
                })
                .collect();
            match NoticeBox::new(
                "interrupted-recording",
                "A recording was interrupted",
                "Clef found audio from a recording that did not finish. Recover adds it as a \
                 part where it was recorded; Discard deletes it.",
                "Recover ↩",
            )
            .rows(&["Track", "File", "Length"], &rows)
            .secondary("Discard")
            .show(ctx)
            {
                Some(Outcome::Primary) => self.send(Action::RecoverInterrupted),
                Some(Outcome::Secondary) => self.send(Action::DiscardInterrupted),
                // Escape keeps the files; the notice returns when the project opens again.
                Some(Outcome::Dismissed) => self.import_ui.interrupted_dismissed = true,
                None => {}
            }
        } else if self.view.interrupted.is_empty() {
            self.import_ui.interrupted_dismissed = false;
        }
        if !self.import_ui.refused.is_empty() {
            let count = self.import_ui.refused.len();
            let heading = if count == 1 {
                "1 file was not imported".to_string()
            } else {
                format!("{count} files were not imported")
            };
            let body = match self.import_ui.imported {
                0 => "No file was imported.".to_string(),
                1 => "1 file was imported.".to_string(),
                n => format!("{n} files were imported."),
            };
            if NoticeBox::new("import-refused", &heading, &body, "OK ↩")
                .rows(&["File", "Reason", ""], &self.import_ui.refused)
                .show(ctx)
                .is_some()
            {
                self.import_ui.refused.clear();
            }
        }
    }

    /// Files dropped on the window: onto the audio lane under the pointer, else new tracks at
    /// the tick under the pointer (`target` comes from the arrangement rows).
    pub(crate) fn take_dropped_files(&mut self, ctx: &egui::Context, target: (Option<u64>, u64)) {
        let files: Vec<PathBuf> = ctx.input(|input| {
            input
                .raw
                .dropped_files
                .iter()
                .filter_map(|file| file.path.clone())
                .collect()
        });
        if !files.is_empty() && self.view.project_open {
            self.import_audio(files, target.0, target.1);
        }
    }
}

/// "In 1 · Mono", "In 1–2 · Stereo" or "No input" (U1, U2).
pub fn input_label(audio: clef_model::project::AudioTrack) -> String {
    use clef_model::project::ChannelFormat;
    match (audio.input, audio.format) {
        (None, _) => "No input".into(),
        (Some(channel), ChannelFormat::Mono) => format!("In {}", channel + 1),
        (Some(channel), ChannelFormat::Stereo) => format!("In {}–{}", channel + 1, channel + 2),
    }
}

/// The header's detail line for an audio track (U1).
pub fn audio_detail(audio: clef_model::project::AudioTrack, unavailable: bool) -> String {
    use clef_model::project::ChannelFormat;
    if audio.input.is_none() {
        return "No input".into();
    }
    let format = match audio.format {
        ChannelFormat::Mono => "Mono",
        ChannelFormat::Stereo => "Stereo",
    };
    let unavailable = if unavailable { " · Unavailable" } else { "" };
    format!("{} · {format}{unavailable}", input_label(audio))
}

impl App {
    /// T14 U2: the audio track's Audio Input block in the inspector.
    pub(crate) fn audio_inspector(
        &mut self,
        ui: &mut egui::Ui,
        track: &clef_model::project::Track,
        audio: clef_model::project::AudioTrack,
    ) {
        use crate::primitives::{
            menu_button::{choice, menu_button},
            segmented::Segmented,
        };
        use clef_model::project::{ChannelFormat, Monitor};
        let enabled = !self.view.recording && self.busy_since.is_none();
        text::section(ui, "Audio Input");
        let mut next = audio;
        let width = usize::from(audio.format.channels());
        let channels = self.view.input_channels;
        let label = if self.view.unavailable_inputs.contains(&track.id) {
            format!("{} · Unavailable", input_label(audio))
        } else {
            input_label(audio)
        };
        let (_, chosen) = menu_button(
            ui,
            ("audio-input-channel", track.id),
            "Input",
            Some("Input"),
            &label,
            enabled,
            |ui| {
                if choice(ui, "No input", audio.input.is_none()) {
                    return Some(None);
                }
                (0..channels.saturating_sub(width - 1))
                    .step_by(width)
                    .find(|&channel| {
                        let candidate = clef_model::project::AudioTrack {
                            input: Some(channel as u16),
                            ..audio
                        };
                        choice(ui, &input_label(candidate), audio.input == candidate.input)
                    })
                    .map(|channel| Some(channel as u16))
            },
        );
        if let Some(Some(input)) = chosen {
            next.input = input;
        }
        let mut format = audio.format;
        ui.horizontal(|ui| {
            text::caption(ui, "Format");
            Segmented::new(
                "Format",
                &mut format,
                &[
                    (ChannelFormat::Mono, "Mono"),
                    (ChannelFormat::Stereo, "Stereo"),
                ],
            )
            .show(ui);
        });
        if format != audio.format {
            next.format = format;
            // Keep the input when the new width still fits, else take the first.
            let fits = audio.input.is_some_and(|channel| {
                usize::from(channel) + usize::from(format.channels()) <= channels.max(1)
            });
            if !fits && audio.input.is_some() {
                next.input = Some(0);
            }
        }
        let mut monitor = audio.monitor;
        ui.horizontal(|ui| {
            text::caption(ui, "Monitor");
            Segmented::new(
                "Monitor",
                &mut monitor,
                &[
                    (Monitor::Off, "Off"),
                    (Monitor::Auto, "Auto"),
                    (Monitor::On, "On"),
                ],
            )
            .show(ui);
        });
        next.monitor = monitor;
        if let Some(tenths) = self.view.monitoring.get(&track.id) {
            text::caption(
                ui,
                &format!("Monitor latency {}.{} ms", tenths / 10, tenths % 10),
            );
        }
        if next != audio && enabled {
            self.send(Action::SetAudioTrack(track.id, next));
        }
        // T27 U2: the audio track's record mode; on Global it names the AUDIO REC mode.
        let global = self.view.project.audio_record_mode;
        let value = match track.record_mode {
            clef_model::project::TrackMode::Global => format!("Global · {}", global.label()),
            mode => mode.label().to_owned(),
        };
        let (_, chosen) = menu_button(
            ui,
            ("track-record-mode", track.id),
            "Record",
            Some("Record mode"),
            &value,
            enabled && !self.view.transport.pending,
            |ui| {
                clef_model::project::TrackMode::ALL
                    .into_iter()
                    .find(|&mode| {
                        let label = match mode {
                            clef_model::project::TrackMode::Global => {
                                format!("Global (AUDIO REC: {})", global.label())
                            }
                            mode => mode.label().to_owned(),
                        };
                        choice(ui, &label, mode == track.record_mode)
                    })
            },
        );
        if let Some(Some(mode)) = chosen
            && mode != track.record_mode
        {
            self.send(Action::Transport(
                clef_session::TransportAction::SetTrackRecordMode(track.id, mode),
            ));
        }
        text::caption(ui, "Global follows AUDIO REC.");
    }
}

impl App {
    /// T14 R32: Relink Missing Audio… for the file under part `part`.
    pub(crate) fn relink_part(&mut self, part: u64) {
        let media = self
            .view
            .project
            .audio_parts
            .tracks
            .values()
            .flatten()
            .find(|candidate| candidate.id == part)
            .map(|candidate| candidate.media);
        if let Some(media) = media {
            self.import_ui.relink_queue = vec![media];
            self.next_relink();
        }
    }

    /// Open the Relink picker for the next missing file in the queue.
    pub(crate) fn next_relink(&mut self) {
        while let Some(media) = self.import_ui.relink_queue.first().copied() {
            self.import_ui.relink_queue.remove(0);
            if self.view.missing_media.contains(&media) {
                let mut picker = FilePicker::new(FileMode::Relink(media), self.view.path.as_ref());
                if let Some(file) = self.view.project.audio_parts.media(media) {
                    picker.name = file.file.clone();
                }
                // A renamed file usually still sits in the package's `Audio/` folder.
                if let Some(audio) = self
                    .view
                    .media_package()
                    .map(|package| package.join(clef_model::project::PACKAGE_AUDIO))
                    .filter(|audio| audio.is_dir())
                {
                    picker.folder = audio;
                }
                self.file = Some(picker);
                return;
            }
        }
    }
}
