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

    #[test]
    #[ignore = "requires built Clef with the VST3 TestSynth and CLAP MIDI test fixtures"]
    fn native_t10_delivers_mapped_and_raw_cc_to_isolated_instruments() {
        let (directory, _) = isolated();
        let synth = scan_test_synth(&directory.0)
            .into_iter()
            .find(|plugin| plugin.name == "VST3 Host Test Synth")
            .unwrap();
        let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
        let bundle = root.join("validation-output/fixtures/ClefLatencyCLAP.clap");
        let result = directory.0.join("clap-scan.json");
        assert!(
            std::process::Command::new(test_executable())
                .arg("scan-bundle")
                .arg(bundle)
                .arg(&result)
                .status()
                .unwrap()
                .success()
        );
        let clap: Vec<Plugin> = serde_json::from_slice(&std::fs::read(result).unwrap()).unwrap();
        let render = |plugin: &Plugin, cc, value| {
            let mut instrument = Instrument::load_selected(
                &test_executable(),
                &plugin.path,
                &plugin.id,
                48_000,
                None,
            )
            .unwrap();
            instrument.start(true).unwrap();
            let position = clef_engine::sequence::START;
            let control = protocol::Midi {
                offset: 0,
                bytes: [0xb0, cc, value],
            };
            let attack = protocol::Midi {
                offset: 5,
                bytes: [0x90, 60, 100],
            };
            let mut frames = instrument
                .process(position, &[control, attack], 128)
                .unwrap()
                .0;
            for block in 1..64 {
                frames.extend(
                    instrument
                        .process(position + 128 * block, &[], 128)
                        .unwrap()
                        .0,
                );
            }
            frames
        };
        let low = render(&synth, 74, 5);
        let high = render(&synth, 74, 120);
        let difference = low
            .iter()
            .zip(&high)
            .map(|(a, b)| (a[0] - b[0]).abs())
            .fold(0.0_f32, f32::max);
        assert!(difference > 0.001, "VST3 CC74 difference: {difference}");
        assert!((render(&clap[0], 11, 127)[5][0] - 0.25).abs() < 0.0001);
        assert_eq!(render(&clap[0], 11, 0)[5][0], 0.0);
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

    #[test]
    #[ignore = "requires rebuilt Clef and TestSynth, a CoreAudio output and CoreMIDI virtual source"]
    fn native_t06_records_routes_reopens_and_plays_an_instrument_clip() {
        use midir::os::unix::VirtualOutput;
        let root = std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../.."));
        let (directory, mut session) = isolated();
        session.apply(Action::New).unwrap();
        let name = format!("Clef T06 fixture {}", std::process::id());
        let mut source = midir::MidiOutput::new(&name)
            .unwrap()
            .create_virtual(&name)
            .unwrap();
        let devices = Devices::enumerate().unwrap();
        let midi = devices
            .midi
            .iter()
            .find(|(_, label)| label == &name)
            .unwrap()
            .0
            .clone();
        let mut settings = saved_output(root);
        settings.midi = midi;
        devices.validate(&settings).unwrap();
        session.view.project.audio = Some(settings);

        let synth = scan_test_synth(&directory.0)
            .into_iter()
            .find(|plugin| plugin.name == "VST3 Host Test Synth")
            .unwrap();
        for _ in 0..2 {
            session.apply(Action::AddTrack(None)).unwrap();
        }
        for track in &mut session.view.project.tracks {
            track.plugin = Some(synth.clone());
        }
        fn wait(session: &mut Session, condition: impl Fn(&Session) -> bool) {
            let deadline = Instant::now() + Duration::from_secs(8);
            loop {
                session.poll();
                if condition(session) {
                    return;
                }
                assert!(Instant::now() < deadline, "{}", session.view.message);
                std::thread::sleep(Duration::from_millis(5));
            }
        }
        session.apply(Action::SelectTrack(1, None)).unwrap();
        session.start_audio().unwrap();
        wait(&mut session, |s| s.ready(1));
        session.apply(Action::Editor(1, true)).unwrap();
        wait(&mut session, |s| s.view.editor);
        session
            .apply(Action::Transport(TransportAction::Arm(2)))
            .unwrap();
        wait(&mut session, |s| s.ready(2));
        assert_eq!(session.view.selected, Some(1));
        assert_eq!(session.live_target(), Some(2));
        session
            .apply(Action::Transport(TransportAction::ToggleCountIn))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        wait(&mut session, |s| {
            s.view.transport.phase == TransportPhase::CountingIn
        });
        source.send(&[0x90, 55, 64]).unwrap();
        source.send(&[0x80, 55, 0]).unwrap();
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        wait(&mut session, |s| !s.view.recording);
        assert!(session.view.project.midi.clips(2).is_empty());
        session
            .apply(Action::Transport(TransportAction::ToggleCountIn))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::SetRecordMode(
                Mode::NewTake,
            )))
            .unwrap();
        session
            .apply(Action::Transport(TransportAction::SetLoopRange([0, 960])))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::ToggleLoop))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        wait(&mut session, |s| s.view.recording_region.is_some());
        session.last_checkpoint = Instant::now() - AUTOSAVE_INTERVAL;
        session.poll_autosave(Instant::now());
        assert!(session.checkpoint.is_some());
        source.send(&[0xb0, 1, 42]).unwrap();
        source.send(&[0x90, 60, 64]).unwrap();
        wait(&mut session, |s| {
            s.view.recording_notes.as_ref().is_some_and(|notes| {
                notes
                    .current
                    .iter()
                    .any(|note| note.key == 60 && note.end.is_none())
            })
        });
        std::thread::sleep(Duration::from_millis(100));
        source.send(&[0x80, 60, 19]).unwrap();
        wait(&mut session, |s| {
            s.view.recording_notes.as_ref().is_some_and(|notes| {
                notes
                    .current
                    .iter()
                    .any(|note| note.key == 60 && note.end.is_some_and(|end| end > note.start))
            })
        });
        wait(&mut session, |s| {
            s.view.recording_notes.as_ref().is_some_and(|notes| {
                notes.current.is_empty() && notes.previous.iter().any(|note| note.key == 60)
            })
        });
        source.send(&[0x90, 65, 62]).unwrap();
        wait(&mut session, |s| {
            s.view.recording_notes.as_ref().is_some_and(|notes| {
                notes
                    .current
                    .iter()
                    .any(|note| note.key == 65 && note.end.is_none())
                    && notes.previous.iter().any(|note| note.key == 60)
            })
        });
        std::thread::sleep(Duration::from_millis(60));
        source.send(&[0x80, 65, 23]).unwrap();
        wait(&mut session, |s| {
            s.view.recording_notes.as_ref().is_some_and(|notes| {
                notes
                    .current
                    .iter()
                    .any(|note| note.key == 65 && note.end.is_some())
                    && notes.previous.iter().any(|note| note.key == 60)
            })
        });
        std::thread::sleep(Duration::from_millis(50));
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        wait(&mut session, |s| !s.view.recording);
        assert!(session.view.recording_notes.is_none());
        assert!(session.checkpoint_take);
        assert!(session.view.editor && session.view.active);
        session.finish_checkpoint();
        session.poll_autosave(Instant::now());
        session.finish_checkpoint();
        assert_eq!(
            session.journal.as_ref().unwrap().recover().unwrap().midi,
            session.view.project.midi
        );
        let clips = session.view.project.midi.clips(2);
        assert_eq!(clips.len(), 1, "{}", session.view.message);
        assert_eq!(clips[0].takes.len(), 2);
        assert!(clips[0].takes[0].events.iter().any(|event| matches!(
            event.message,
            clef_model::midi::Message::Note {
                key: 60,
                velocity: 64,
                release: 19,
                ..
            }
        )));
        assert!(clips[0].active_events().any(|event| matches!(
            event.message,
            clef_model::midi::Message::Note {
                key: 65,
                release: 23,
                ..
            }
        )));
        assert!(session.view.project.midi.clips(1).is_empty());
        let recorded = session.view.project.midi.clips(2).to_vec();
        let recorded_revision = session.view.edit_history.cursor;
        assert_eq!(
            session.view.edit_history.labels[recorded_revision - 1],
            "Record MIDI"
        );
        seek(&mut session, recorded_revision - 1).unwrap();
        assert!(session.view.project.midi.clips(2).is_empty());
        seek(&mut session, recorded_revision).unwrap();
        assert_eq!(session.view.project.midi.clips(2), recorded);
        let received = |s: &Session, id| {
            s.runtimes[&id]
                .broker
                .as_ref()
                .unwrap()
                .stats
                .midi_received
                .load(Ordering::Relaxed)
        };
        assert_eq!(received(&session, 1), 0);
        assert!(received(&session, 2) >= 3);
        session
            .apply(Action::Transport(TransportAction::Arm(2)))
            .unwrap();
        source.send(&[0x90, 62, 64]).unwrap();
        wait(&mut session, |s| received(s, 1) > 0);
        source.send(&[0x80, 62, 0]).unwrap();

        let path = directory.0.join("Recorded.clef");
        let expected = session.view.project.midi.clone();
        save(&mut session, path.clone(), false, false).unwrap();
        session.apply(Action::Open(path)).unwrap();
        assert_eq!(session.view.project.midi, expected);
        assert!(!session.view.active);
        assert_eq!(session.view.armed, None);
        session.start_audio().unwrap();
        session
            .apply(Action::Transport(TransportAction::Play))
            .unwrap();
        let stats = |s: &Session| {
            s.runtimes
                .get(&2)?
                .broker
                .as_ref()
                .map(|broker| broker.stats.clone())
        };
        wait(&mut session, |s| {
            stats(s).is_some_and(|stats| {
                stats.playback_blocks.load(Ordering::Relaxed) >= 2
                    && f32::from_bits(stats.peak.load(Ordering::Relaxed)) > 0.00001
            })
        });
        let stats = stats(&session).unwrap();
        assert_eq!(stats.midi_received.load(Ordering::Relaxed), 0);
        assert_eq!(stats.playback_dropped.load(Ordering::Relaxed), 0);
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        wait(&mut session, |s| {
            s.view.transport.phase == TransportPhase::Stopped && !s.view.transport.pending
        });

        // T09: publish edited MIDI to the other live worker and play only its repeated segment.
        let clip = session.view.project.midi.clips(2)[0].id();
        let edit = |session: &mut Session, edit| {
            session.apply(Action::EditClips {
                expected: session.view.project.midi.clone(),
                edit,
            })
        };
        edit(
            &mut session,
            ClipEdit::Move {
                destinations: vec![(clip, 1)],
                delta: 0,
            },
        )
        .unwrap();
        edit(
            &mut session,
            ClipEdit::Resize {
                clip,
                end: 1_920,
                repeat: true,
            },
        )
        .unwrap();
        assert!(session.view.project.midi.clips(2).is_empty());
        assert!(
            session.view.project.midi.clips(1)[0]
                .active_events()
                .any(|event| event.tick >= 960)
        );
        assert!(session.view.project.timeline.looping);
        session
            .apply(Action::Transport(TransportAction::ToggleLoop))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::Locate(960)))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::Play))
            .unwrap();
        wait(&mut session, |s| {
            s.runtimes[&1].broker.as_ref().is_some_and(|broker| {
                broker.stats.playback_blocks.load(Ordering::Relaxed) >= 2
                    && f32::from_bits(broker.stats.peak.load(Ordering::Relaxed)) > 0.00001
            })
        });
        session
            .apply(Action::Transport(TransportAction::Stop))
            .unwrap();
        wait(&mut session, |s| {
            s.view.transport.phase == TransportPhase::Stopped && !s.view.transport.pending
        });
        seek(&mut session, 0).unwrap();
        assert_eq!(session.view.project.midi.clips(2), expected.clips(2));
        assert!(session.view.project.midi.clips(1).is_empty());
        session
            .apply(Action::Transport(TransportAction::ToggleLoop))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);

        session
            .apply(Action::Transport(TransportAction::Arm(2)))
            .unwrap();
        for mode in [Mode::Merge, Mode::Replace] {
            session
                .apply(Action::Transport(TransportAction::Locate(0)))
                .unwrap();
            wait(&mut session, |s| !s.view.transport.pending);
            session
                .apply(Action::Transport(TransportAction::SetRecordMode(mode)))
                .unwrap();
            session
                .apply(Action::Transport(TransportAction::Record))
                .unwrap();
            wait(&mut session, |s| s.view.recording_region.is_some());
            source.send(&[0x90, 70, 48]).unwrap();
            std::thread::sleep(Duration::from_millis(30));
            source.send(&[0x80, 70, 0]).unwrap();
            wait(&mut session, |s| {
                s.view
                    .recording_notes
                    .as_ref()
                    .is_some_and(|notes| notes.previous.iter().any(|note| note.key == 70))
            });
            session
                .apply(Action::Transport(TransportAction::Stop))
                .unwrap();
            wait(&mut session, |s| !s.view.recording);
        }
        let before_recovery = session.view.project.midi.clone();
        session
            .apply(Action::Transport(TransportAction::ToggleLoop))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::Locate(0)))
            .unwrap();
        wait(&mut session, |s| !s.view.transport.pending);
        session
            .apply(Action::Transport(TransportAction::SetRecordMode(
                Mode::Replace,
            )))
            .unwrap();
        session
            .apply(Action::Transport(TransportAction::Record))
            .unwrap();
        wait(&mut session, |s| s.view.recording_region.is_some());
        source.send(&[0x90, 67, 62]).unwrap();
        std::thread::sleep(Duration::from_millis(50));
        source.send(&[0x80, 67, 17]).unwrap();
        wait(&mut session, |s| {
            s.recording
                .as_ref()
                .is_some_and(|take| take.input.len() >= 2)
        });
        drop(source);
        session.last_devices = Instant::now() - Duration::from_secs(3);
        wait(&mut session, |s| !s.view.active && !s.view.recording);
        let recovered = &session.view.project.midi.clips(2)[0];
        let original = &before_recovery.clips(2)[0];
        assert_eq!(
            recovered.active_events().collect::<Vec<_>>(),
            original.active_events().collect::<Vec<_>>()
        );
        assert_eq!(
            recovered.takes.len(),
            original.takes.len() + 1,
            "{}",
            session.view.message
        );
        assert!(recovered.takes.last().unwrap().events.iter().any(|event| {
            matches!(
                event.message,
                clef_model::midi::Message::Note { key: 67, .. }
            )
        }));
        assert!(session.view.message.contains("Recording interrupted"));
        session.stop().unwrap();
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
