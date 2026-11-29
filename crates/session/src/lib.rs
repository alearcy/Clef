pub use coordinator::Session;
use coordinator::cache::{Paths, Volatile};
#[cfg(test)]
use coordinator::*;
mod backend;
mod coordinator;
pub use backend::Backend;
mod snapshot;
#[cfg(test)]
use clef_model::project::ArrangementView;
pub use snapshot::{LoadFailure, Snapshot, TrackView};
mod actions;
pub use actions::{Action, SendEdit, TransportAction};
pub use clef_audio_io::Devices;
pub use clef_engine::recording::{NoteMark, NotePreview};
pub use clef_engine::transport::{Phase as TransportPhase, View as TransportView};
use clef_engine::{
    live::Configuration,
    multitrack::{Broker, Engine},
    recording::{self, Captured, ControllerBaseline, Projection},
    transport::{Command as TransportCommand, Prepared, SampleMap},
};
use clef_model::{
    Plugin, Result,
    midi::{Arrangement, ClipEdit, ClipEditResult, CompEdit, Mode},
    project::{
        self, AudioSettings, Project, Send as TrackSend, TakeLanes, Track, TrackKind, TrackMode,
    },
    timeline::MAX_TICK,
};
#[cfg(test)]
use clef_plugin_host::{files, protocol};
use clef_plugin_host::{
    quarantine::{self, Entry},
    rpc::Instrument,
};
use std::{
    collections::HashMap,
    path::{Path, PathBuf},
    sync::mpsc,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
    },
    time::{Duration, Instant},
};
mod audio;
mod edit_history;
mod editing;
mod inserts;
mod instruments;
pub use inserts::{InsertAction, InsertView};
mod mixer;
pub use mixer::{Meter, MixChange};
mod recovery;
mod shortcuts;
pub use edit_history::HistoryView;
use edit_history::{
    ClipChange, Edit, History, InstrumentState, SourceRoute, SourceSend, TrackSlot,
};
use recovery::{Journal, RecentChange, Store};
mod audio_take;
pub use audio_take::MapGrid as PartGrid;
mod import;
pub use audio_take::{InterruptedView, TakeStopped};
pub use clef_engine::media::{PEAK_BLOCKS, Peaks};
pub use clef_engine::take::{LIVE_BLOCK, LivePeaks};
pub use import::{ImportProgress, ImportReport, load_peaks};
pub use recovery::{RecentProject, RecentStatus, RecoveryEntry};

#[cfg(test)]
mod tests {
    mod recording;

    mod plugins;

    mod audio;

    #[path = "project.rs"]
    mod projects;

    mod history;

    /// The output device saved by the T03 GUI fixture (a version 4 project, whose audio block
    /// Clef no longer reads since T39).
    fn saved_output(root: &std::path::Path) -> AudioSettings {
        let bytes = std::fs::read(root.join("validation-output/T03-GUI-Pianoverse.clef")).unwrap();
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let metadata: serde_json::Value = serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        serde_json::from_value(metadata["audio"].clone()).unwrap()
    }
    use super::*;

    fn seek(session: &mut Session, target: usize) -> Result<()> {
        session.apply(Action::SeekHistory {
            version: session.view.edit_history.version,
            target,
        })
    }

    use clef_audio_io::{AudioDevice, AudioRange, SupportedBufferSize};

    fn test_executable() -> PathBuf {
        PathBuf::from(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../target/debug/clef"
        ))
    }

    fn scan_test_synth(directory: &std::path::Path) -> Vec<Plugin> {
        let bundle = std::path::Path::new(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../vendor/rust-vst3-host/test_plugins/TestSynth.vst3"
        ))
        .canonicalize()
        .unwrap();
        let catalog = directory.join("catalog.json");
        let scan = std::process::Command::new(test_executable())
            .arg("scan-bundle")
            .arg(bundle)
            .arg(&catalog)
            .status()
            .unwrap();
        assert!(scan.success());
        serde_json::from_slice(&std::fs::read(catalog).unwrap()).unwrap()
    }

    fn isolated() -> (crate::project::TemporaryDirectory, Session) {
        let directory = crate::project::TemporaryDirectory::new("t04-session").unwrap();
        let session =
            Session::with_registry(directory.0.join("quarantine.json"), test_executable());
        (directory, session)
    }
    fn plugin(path: PathBuf, id: &str) -> Plugin {
        Plugin {
            path,
            id: id.into(),
            name: id.into(),
            format: "VST3".into(),
        }
    }
    fn save(session: &mut Session, path: PathBuf, replace: bool, use_retained: bool) -> Result<()> {
        let consent = if use_retained {
            session
                .runtimes
                .iter()
                .filter(|(_, r)| r.lost)
                .map(|(id, r)| (*id, r.request))
                .collect()
        } else {
            Vec::new()
        };
        session.apply(Action::Save {
            path,
            replace,
            track_name: None,
            use_retained: consent,
        })
    }
    /// T14: one mono audio part on `track`, referencing `Take.wav`.
    fn add_audio_part(session: &mut Session, track: u64) {
        let project = &mut session.view.project;
        let (media, part) = (project.next_id, project.next_id + 1);
        project.next_id += 2;
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(clef_model::audio::Media {
            id: media,
            file: "Take.wav".into(),
            channels: 1,
            rate: 48_000,
            frames: 48_000,
        });
        parts.tracks.insert(
            track,
            vec![clef_model::audio::AudioPart {
                id: part,
                media,
                start: 0,
                offset: 0,
                frames: 48_000,
                ..Default::default()
            }],
        );
    }

    /// T27: an audio track whose one part has two takes of `Take.wav` (the second slipped).
    fn audio_takes_track(session: &mut Session) -> (u64, u64) {
        use clef_model::audio::{Fade, Region, Takes, takes::Take};
        session.apply(Action::New).unwrap();
        session
            .apply(Action::AddTracks {
                kind: TrackKind::Audio(Default::default()),
                count: 1,
                name: String::new(),
                plugin: None,
            })
            .unwrap();
        let track = session.view.project.tracks[0].id;
        add_audio_part(session, track);
        let parts = Arc::make_mut(&mut session.view.project.audio_parts);
        let part = &mut parts.tracks.get_mut(&track).unwrap()[0];
        let region = Region {
            media: part.media,
            offset: 0,
            at: 0,
            frames: 48_000,
            gain: 0,
            fade_in: Fade::NONE,
            fade_out: Fade::NONE,
        };
        part.takes = Some(Box::new(Takes::new(
            vec![
                Take {
                    regions: vec![region.clone()],
                    slip: 0,
                },
                Take {
                    regions: vec![region],
                    slip: 100,
                },
            ],
            0,
        )));
        (track, part.id)
    }

    fn wav(path: &std::path::Path, rate: u32, channels: u16, frames: u64) {
        let spec = hound::WavSpec {
            channels,
            sample_rate: rate,
            bits_per_sample: 16,
            sample_format: hound::SampleFormat::Int,
        };
        let mut writer = hound::WavWriter::create(path, spec).unwrap();
        for index in 0..frames * u64::from(channels) {
            writer.write_sample(((index % 200) as i16) * 50).unwrap();
        }
        writer.finalize().unwrap();
    }

    fn note(tick: u64, end: u64, key: u8) -> clef_model::midi::Event {
        clef_model::midi::Event {
            tick,
            order: 0,
            message: clef_model::midi::Message::Note {
                channel: 0,
                key,
                velocity: 90,
                end,
                release: 12,
                release_order: 1,
            },
        }
    }

    fn take_fixture(session: &mut Session) {
        session.apply(Action::New).unwrap();
        session.apply(Action::AddTrack(None)).unwrap();
        let midi = std::sync::Arc::make_mut(&mut session.view.project.midi);
        midi.record(
            1,
            Mode::NewTake,
            [0, 960],
            vec![vec![note(100, 200, 60)], vec![note(500, 700, 62)]],
            false,
        )
        .unwrap();
    }
}
