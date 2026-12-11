//! Opt-in application regression driver with disposable support and project storage.
use crate::*;
use clef_plugin_host::protocol::Frame;

/// Session precedes the directory so workers and journals stop before storage is removed.
pub struct Harness {
    session: Session,
    root: project::TemporaryDirectory,
}

impl Harness {
    pub fn new(executable: PathBuf) -> Result<Self> {
        let root = project::TemporaryDirectory::new("t20-regression")?;
        let mut session =
            Session::with_registry(root.0.join("support/quarantine.json"), executable);
        session.load_history();
        Ok(Self { session, root })
    }

    pub fn root(&self) -> &Path {
        &self.root.0
    }

    /// Session access for in-crate tests that assert internal hand-offs (T52 record pass).
    #[cfg(test)]
    pub(crate) fn session_mut(&mut self) -> &mut Session {
        &mut self.session
    }

    pub fn snapshot(&self) -> &Snapshot {
        &self.session.view
    }

    pub fn apply(&mut self, action: Action) -> Result<()> {
        self.session.apply(action)
    }

    /// Start fresh workers through session preparation without hardware discovery.
    pub fn start(&mut self, rate: u32) -> Result<()> {
        self.session.regression_start(rate)
    }

    pub fn stop(&mut self) -> Result<()> {
        self.session.stop()
    }

    pub fn advance(&mut self, frames: usize) -> Result<Vec<Frame>> {
        self.session.regression_advance(frames)
    }

    /// Attach a synthetic source through the engine's actual input publication path.
    pub fn synthetic_input(&mut self, channels: usize) -> Result<clef_engine::input::Synthetic> {
        let source = self
            .session
            .engine
            .as_mut()
            .ok_or("regression engine is stopped")?
            .synthetic_input(channels)?;
        self.session.sync_audio_tracks()?;
        self.session.refresh();
        Ok(source)
    }

    pub fn midi(&mut self, bytes: [u8; 3]) -> Result<bool> {
        let engine = self
            .session
            .engine
            .as_mut()
            .ok_or("regression engine is stopped")?;
        let at = engine.clock.played.load(Ordering::Acquire);
        engine.inject_midi_manual(at, bytes)
    }

    pub fn wait(&mut self, timeout: Duration, predicate: impl Fn(&Snapshot) -> bool) -> Result<()> {
        self.session.regression_wait(timeout, predicate)
    }
}

impl Session {
    /// Start fresh workers using the real session preparation paths. No hardware discovery.
    pub(crate) fn regression_start(&mut self, rate: u32) -> Result<()> {
        if self.engine.is_some() {
            return Err("stop the regression engine before restarting it".into());
        }
        let expected_instruments: Vec<_> = self
            .view
            .project
            .tracks
            .iter()
            .filter(|track| {
                track.is_instrument() && track.plugin.is_some() && !track.instrument_offline
            })
            .map(|track| track.id)
            .collect();
        self.regression_rate = Some(rate);
        self.worker_rate = rate;
        let timing = Prepared::new(&self.view.project.timeline, rate)?;
        self.silence.store(false, Ordering::Release);
        self.engine = Some(Engine::manual(rate, 128, timing, 0, self.silence.clone())?);
        self.reconcile_inserts(&self.view.project.clone(), true)?;
        self.publish_mix();
        self.update_arrangement()?;
        self.sync_audio_tracks()?;
        self.view.active = true;
        let ids: Vec<_> = self.runtimes.keys().copied().collect();
        for id in ids {
            self.attach(id)?;
        }
        let failures = self.preload_instruments();
        if !failures.is_empty() {
            return Err(failures.join("; ").into());
        }
        self.regression_wait(Duration::from_secs(20), |view| {
            view.tracks.iter().all(|t| !t.loading)
        })?;
        for id in expected_instruments {
            if !self.ready(id) {
                return Err(format!(
                    "instrument {id} unavailable after loading: {:?}; message {}",
                    self.runtimes.get(&id).map(|r| (&r.error, &r.failed)),
                    self.view.message
                )
                .into());
            }
        }
        for (id, insert) in &self.view.inserts {
            if !insert.error.is_empty() || insert.missing || insert.loss_version.is_some() {
                return Err(format!("insert {id} unavailable: {}", insert.error).into());
            }
        }
        // Readiness is established by the same callbacks as the running application.
        let deadline = Instant::now() + Duration::from_secs(5);
        while !self.engine.as_ref().unwrap().aligned() {
            self.regression_advance(128)?;
            if Instant::now() >= deadline {
                return Err("graph alignment timeout".into());
            }
        }
        Ok(())
    }

    pub(crate) fn regression_advance(&mut self, frames: usize) -> Result<Vec<Frame>> {
        let output = self
            .engine
            .as_mut()
            .ok_or("regression engine is stopped")?
            .advance_manual(frames, Duration::from_secs(2))?;
        self.poll();
        self.refresh();
        Ok(output)
    }

    pub(crate) fn regression_wait(
        &mut self,
        timeout: Duration,
        predicate: impl Fn(&Snapshot) -> bool,
    ) -> Result<()> {
        let deadline = Instant::now()
            .checked_add(timeout)
            .ok_or("timeout overflow")?;
        loop {
            self.poll();
            self.refresh();
            if predicate(&self.view) {
                return Ok(());
            }
            if Instant::now() >= deadline {
                return Err(format!("session predicate timeout: {}", self.view.message).into());
            }
            std::thread::sleep(Duration::from_millis(1));
        }
    }
}

/// Exact decoded PCM oracle with a first mismatch and neighboring frames.
pub fn compare_pcm(expected: &[Frame], actual: &[Frame]) -> Result<()> {
    if expected.len() != actual.len() {
        return Err(format!(
            "PCM frame count: expected {}, actual {}",
            expected.len(),
            actual.len()
        )
        .into());
    }
    if let Some(index) = expected.iter().zip(actual).position(|(a, b)| a != b) {
        let range = index.saturating_sub(2)..(index + 3).min(expected.len());
        return Err(format!("PCM mismatch at frame {index}: expected {:?}, actual {:?}; neighboring frames {:?}: expected {:?}, actual {:?}", expected[index], actual[index], range, &expected[range.clone()], &actual[range.clone()]).into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn timeline_settings_survive_save_and_reopen() {
        use clef_model::timeline::{QUARTER, StopMode, Tempo, Timeline};

        let mut harness = Harness::new(PathBuf::from("unused")).unwrap();
        let expected = Timeline {
            changes: vec![
                Tempo {
                    bar: 1,
                    bpm: 100,
                    beats: 3,
                    unit: 4,
                },
                Tempo {
                    bar: 2,
                    bpm: 144,
                    beats: 7,
                    unit: 8,
                },
            ],
            loop_range: [QUARTER, 5 * QUARTER],
            looping: true,
            click: true,
            count_in: 1,
            stop_mode: StopMode::ReturnToPlayStart,
            ..Timeline::default()
        };
        for action in [
            TransportAction::SetTempo(expected.changes[0]),
            TransportAction::SetTempo(expected.changes[1]),
            TransportAction::SetLoopRange(expected.loop_range),
            TransportAction::ToggleLoop,
            TransportAction::ToggleClick,
            TransportAction::ToggleCountIn,
            TransportAction::SetStopMode(expected.stop_mode),
            TransportAction::Locate(2 * QUARTER),
        ] {
            harness.apply(Action::Transport(action)).unwrap();
        }
        assert_eq!(harness.snapshot().project.timeline, expected);
        assert_eq!(harness.snapshot().transport.tick, 2 * QUARTER);

        let path = harness.root().join("Timeline.clef");
        harness
            .apply(Action::Save {
                path: path.clone(),
                replace: false,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        assert_eq!(Project::read(&path).unwrap().timeline, expected);
        harness.apply(Action::Open(path)).unwrap();
        let reopened = harness.snapshot();
        assert_eq!(reopened.project.timeline, expected);
        assert_eq!(reopened.transport.tick, 0);
        assert!(!reopened.dirty);
    }

    #[test]
    #[ignore = "requires built Clef, bundled latency fixtures, macOS WindowServer and Unix sockets"]
    fn native_session_audio_matches_reference_across_rates_and_partitions() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let executable = root.join("target/debug/clef");
        let plugin = Plugin {
            path: root
                .join("validation-output/fixtures/ClefLatencyVST3.vst3")
                .canonicalize()
                .unwrap(),
            id: "5445535453594E5453494E4700000001".into(),
            name: "Clef Latency".into(),
            format: "VST3".into(),
        };
        for rate in [44100, 48000] {
            let mut expected: Option<Vec<Frame>> = None;
            for partition in [128, 73] {
                let mut harness = Harness::new(executable.clone()).unwrap();
                let mut project = Project::default();
                for (id, tick) in [(1, 192), (2, 384)] {
                    let mut track = clef_model::project::Track {
                        id,
                        name: format!("Instrument {id}"),
                        plugin: Some(plugin.clone()),
                        colour: None,
                        instrument_bypassed: false,
                        instrument_offline: false,
                        midi_input: Default::default(),
                        record_mode: Default::default(),
                        kind: TrackKind::Instrument,
                        output: None,
                        sends: vec![],
                        mix: Default::default(),
                        automation: Default::default(),
                        inserts: vec![],
                        take_lanes: Default::default(),
                        state: Default::default(),
                    };
                    track.mix.level.pan = if id == 1 { -100 } else { 100 };
                    project.tracks.push(track);
                    Arc::make_mut(&mut project.midi)
                        .record(
                            id,
                            Mode::Merge,
                            [0, 960],
                            vec![vec![clef_model::midi::Event {
                                tick,
                                order: 0,
                                message: clef_model::midi::Message::Note {
                                    channel: 0,
                                    key: 60,
                                    velocity: 100,
                                    end: tick + 48,
                                    release: 0,
                                    release_order: 1,
                                },
                            }]],
                            false,
                        )
                        .unwrap();
                }
                let mut audio_track = project.tracks[0].clone();
                audio_track.id = 3;
                audio_track.name = "Audio".into();
                audio_track.plugin = None;
                audio_track.kind = TrackKind::Audio(clef_model::project::AudioTrack {
                    format: clef_model::project::ChannelFormat::Stereo,
                    ..Default::default()
                });
                audio_track.mix = Default::default();
                project.tracks.push(audio_track);
                let mut bus = project.tracks[2].clone();
                bus.id = 4;
                bus.name = "Bus".into();
                bus.kind = TrackKind::Bus;
                project.tracks.push(bus);
                project.tracks[1].output = Some(4);
                project.tracks[0].sends.push(clef_model::project::Send {
                    id: 5,
                    target: 4,
                    level: 0,
                    pre: false,
                    enabled: true,
                });
                let effect = Plugin {
                    path: root
                        .join("validation-output/fixtures/ClefInsertVST3.vst3")
                        .canonicalize()
                        .unwrap(),
                    id: "434C4546494E53455254465800000001".into(),
                    name: "Half gain".into(),
                    format: "VST3".into(),
                };
                let insert = |id| clef_model::project::Insert {
                    id,
                    plugin: effect.clone(),
                    state: Default::default(),
                    bypassed: false,
                };
                project.tracks[0].inserts.push(insert(10));
                project.tracks[3].inserts.push(insert(11));
                project.master_inserts.push(insert(12));
                let parts = Arc::make_mut(&mut project.audio_parts);
                parts.media.push(clef_model::audio::Media {
                    id: 6,
                    file: "Impulse.wav".into(),
                    channels: 2,
                    rate,
                    frames: 16000,
                });
                parts.tracks.insert(
                    3,
                    vec![clef_model::audio::AudioPart {
                        id: 7,
                        media: 6,
                        start: 0,
                        offset: 0,
                        frames: 16000,
                        ..Default::default()
                    }],
                );
                project.next_id = 13;
                let path = harness.root().join("Fixture.clef");
                project.save_package(&path, false, None).unwrap();
                let mut wav = hound::WavWriter::create(
                    path.join(project::PACKAGE_AUDIO).join("Impulse.wav"),
                    hound::WavSpec {
                        channels: 2,
                        sample_rate: rate,
                        bits_per_sample: 24,
                        sample_format: hound::SampleFormat::Int,
                    },
                )
                .unwrap();
                for frame in 0..16000 {
                    let value: i32 = if frame == rate as usize / 8 {
                        1 << 20
                    } else {
                        0
                    };
                    wav.write_sample(value).unwrap();
                    wav.write_sample(-value).unwrap();
                }
                wav.finalize().unwrap();
                harness.apply(Action::Open(path)).unwrap();
                let audio = render_session(&mut harness, rate, partition);
                let mut reference =
                    hound::WavReader::open(root.join(format!("fixtures/t20/session-{rate}.wav")))
                        .unwrap();
                assert_eq!(reference.spec().sample_rate, rate);
                assert_eq!(reference.spec().channels, 2);
                assert_eq!(reference.duration(), 16000);
                let pcm: Vec<f32> = reference
                    .samples::<i32>()
                    .map(|s| s.unwrap() as f32 / 8388608.0)
                    .collect();
                let reference: Vec<Frame> = pcm.as_chunks::<2>().0.to_vec();
                if let Ok(folder) = std::env::var("T20_REPORT_DIR") {
                    let path = Path::new(&folder).join(format!("actual-{rate}-{partition}.wav"));
                    let mut wav = hound::WavWriter::create(
                        path,
                        hound::WavSpec {
                            channels: 2,
                            sample_rate: rate,
                            bits_per_sample: 24,
                            sample_format: hound::SampleFormat::Int,
                        },
                    )
                    .unwrap();
                    for frame in &audio {
                        for sample in frame {
                            wav.write_sample((sample * 8388608.0) as i32).unwrap();
                        }
                    }
                    wav.finalize().unwrap();
                }
                compare_pcm(&reference, &audio).unwrap();
                if (rate, partition) == (48000, 73) {
                    verify_history_audio(&mut harness, &reference);
                    let fixture = harness.root().join("Fixture.clef");
                    harness.apply(Action::Open(fixture.clone())).unwrap();
                    verify_send_audio(&mut harness, &reference);
                    verify_bus_gain_without_inserts(&mut harness, &fixture, &reference);
                    verify_bus_chain_alignment(&mut harness, &fixture);
                    verify_send_bypass_tail(&mut harness, &fixture, &root, &reference);
                    verify_worker_failure_isolation(&mut harness, &fixture, &reference);
                }
                if let Some(expected) = &expected {
                    compare_pcm(expected, &audio).unwrap();
                } else {
                    expected = Some(audio);
                }
            }
        }
    }

    fn render_session(harness: &mut Harness, rate: u32, partition: usize) -> Vec<Frame> {
        harness.start(rate).unwrap();
        let audio = play_session(harness, partition);
        harness.stop().unwrap();
        audio
    }

    fn play_session(harness: &mut Harness, partition: usize) -> Vec<Frame> {
        harness
            .apply(Action::Transport(TransportAction::Play))
            .unwrap();
        let mut audio = Vec::new();
        while audio.len() < 16000 {
            audio.extend(harness.advance(partition.min(16000 - audio.len())).unwrap());
        }
        audio
    }

    fn verify_send_audio(harness: &mut Harness, baseline: &[Frame]) {
        use clef_model::mixer::{Control, Target};

        let epoch = harness.snapshot().project_epoch;
        let mix = |target, control, value| {
            Action::CommitMix(MixChange {
                epoch,
                target,
                control,
                value,
            })
        };
        let send = |pre| Action::Send {
            epoch,
            track: 1,
            edit: SendEdit::SetPre { id: 5, pre },
        };
        let first = 1280 + 4800;
        let second = 1280 + 9600;
        let media = 1280 + 6000;

        harness
            .apply(mix(Target::Track(1), Control::Fader, -601))
            .unwrap();
        let mut expected = baseline.to_vec();
        expected[first] = [0.0; 2];
        compare_pcm(&expected, &render_session(harness, 48000, 73)).expect("post-fader send");

        harness.apply(send(true)).unwrap();
        expected[first] = [0.03125; 2];
        compare_pcm(&expected, &render_session(harness, 48000, 73)).expect("pre-fader send");

        harness
            .apply(mix(Target::Bus(4), Control::Mute, 1))
            .unwrap();
        expected[first] = [0.0; 2];
        expected[second] = [0.0; 2];
        compare_pcm(&expected, &render_session(harness, 48000, 73)).expect("muted bus return");

        harness
            .apply(mix(Target::Bus(4), Control::Mute, 0))
            .unwrap();
        harness
            .apply(mix(Target::Track(1), Control::Solo, 1))
            .unwrap();
        expected[first] = [0.03125; 2];
        expected[media] = [0.0; 2];
        compare_pcm(&expected, &render_session(harness, 48000, 73))
            .expect("soloed source keeps send return");
    }

    fn verify_bus_chain_alignment(harness: &mut Harness, source: &Path) {
        let mut fixture = Project::read(source).unwrap();
        let mut latency_insert = fixture.tracks[3].inserts[0].clone();
        latency_insert.id = fixture.next_id;
        // The latency fixture accepts the legacy raw VST3 component state: a u32
        // in little endian. Selecting 257 delays samples and advertises 257 to the host.
        latency_insert.state = Arc::from(257_u32.to_le_bytes());
        fixture.next_id += 1;
        fixture.tracks[3].inserts.push(latency_insert);
        let package = harness.root().join("Delayed bus.clef");
        fixture.save_package(&package, false, Some(source)).unwrap();
        harness.apply(Action::Open(package)).unwrap();

        let mut expected = vec![[0.0; 2]; 16000];
        let lead = 1280 + 257;
        expected[lead + 4800] = [0.0625 + 0.015625, 0.0];
        expected[lead + 9600] = [0.0, 0.03125];
        expected[lead + 6000] = [0.0625, -0.0625];
        compare_pcm(&expected, &render_session(harness, 48000, 73))
            .expect("two real bus inserts align with the direct paths");
    }

    fn verify_bus_gain_without_inserts(harness: &mut Harness, source: &Path, baseline: &[Frame]) {
        use clef_model::mixer::{Control, Target};

        harness.apply(Action::Open(source.to_owned())).unwrap();
        let epoch = harness.snapshot().project_epoch;
        harness
            .apply(Action::Insert(
                epoch,
                Target::Bus(4),
                InsertAction::Remove(11),
            ))
            .unwrap();
        assert!(harness.snapshot().project.tracks[3].inserts.is_empty());
        let mut expected = baseline.to_vec();
        expected[1280 + 4800] = [0.125, 0.0];
        expected[1280 + 9600] = [0.0, 0.125];
        compare_pcm(&expected, &render_session(harness, 48000, 73)).expect("empty bus unity");

        harness
            .apply(Action::CommitMix(MixChange {
                epoch,
                target: Target::Bus(4),
                control: Control::Gain,
                value: -200,
            }))
            .unwrap();
        // -20 dB multiplies only the bus contribution by one tenth.
        expected[1280 + 4800] = [0.0625 + 0.00625, 0.0];
        expected[1280 + 9600] = [0.0, 0.0125];
        compare_pcm(&expected, &render_session(harness, 48000, 73)).expect("empty bus gain -20 dB");
    }

    fn verify_worker_failure_isolation(harness: &mut Harness, source: &Path, baseline: &[Frame]) {
        let mut fixture = Project::read(source).unwrap();
        let bundle = harness.root().join("FaultFixture.vst3");
        std::fs::create_dir(&bundle).unwrap();
        fixture.tracks[1].plugin = Some(Plugin {
            path: bundle,
            id: "fixture-fault".into(),
            name: "Fault fixture".into(),
            format: "VST3".into(),
        });
        let package = harness.root().join("Worker fault.clef");
        fixture.save_package(&package, false, Some(source)).unwrap();
        harness.apply(Action::Open(package)).unwrap();
        let executable = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../target/debug/clef");
        let instrument = Instrument::load(&executable, Path::new("@fixture"), None).unwrap();
        harness.session.runtimes.insert(
            2,
            Runtime {
                instrument: Some(instrument),
                ..Default::default()
            },
        );
        harness.start(48000).unwrap();
        verify_injected_worker_lateness(harness);
        let runtime = harness.session.runtimes.get_mut(&2).unwrap();
        runtime
            .instrument
            .as_mut()
            .unwrap()
            .call(crate::protocol::Request::FixtureFault { hang: false })
            .unwrap();
        let deadline = Instant::now() + Duration::from_secs(5);
        while !harness.snapshot().state(2).is_some_and(|track| track.lost) {
            if let Err(error) = harness.advance(128) {
                assert!(error.to_string().contains("worker 2 failed"), "{error}");
                harness
                    .wait(Duration::from_secs(2), |snapshot| {
                        snapshot.state(2).is_some_and(|track| track.lost)
                    })
                    .unwrap();
            }
            assert!(
                Instant::now() < deadline,
                "fixture worker did not report its failure"
            );
        }
        assert_eq!(harness.snapshot().state(2).unwrap().status, "Quarantined");
        assert_eq!(harness.snapshot().state(1).unwrap().status, "Ready");
        assert!(harness.snapshot().active);
        let mut expected = baseline.to_vec();
        expected[1280 + 9600] = [0.0; 2];
        // Check the remaining routes on the same live engine that saw the worker exit.
        compare_pcm(&expected, &play_session(harness, 73))
            .expect("healthy routes after worker exit");
        harness.stop().unwrap();
    }

    fn verify_injected_worker_lateness(harness: &mut Harness) {
        let session = &mut harness.session;
        let worker = session
            .runtimes
            .get_mut(&2)
            .unwrap()
            .instrument
            .as_mut()
            .unwrap();
        worker
            .call(crate::protocol::Request::FixtureDelay { micros: 500_000 })
            .unwrap();
        let engine = session.engine.as_mut().unwrap();
        // More than the broker can pre-render, with a deadline below the injected
        // processing time of a single block. This is a deadline oracle, not a benchmark.
        let error = engine
            .advance_manual(8192, Duration::from_millis(100))
            .unwrap_err();
        assert!(
            error
                .to_string()
                .contains("manual engine readiness timeout at frame"),
            "{error}"
        );
        worker
            .call(crate::protocol::Request::FixtureDelay { micros: 0 })
            .unwrap();
        harness
            .advance(1024)
            .expect("engine advances after a late fixture becomes ready");
        assert_eq!(harness.snapshot().state(2).unwrap().status, "Ready");
    }

    fn verify_send_bypass_tail(
        harness: &mut Harness,
        source: &Path,
        root: &Path,
        baseline: &[Frame],
    ) {
        use clef_model::midi::{Event, Message};

        let mut fixture = Project::read(source).unwrap();
        let bus_effect = &mut fixture.tracks[3].inserts[0];
        bus_effect.plugin = Plugin {
            path: root
                .join("validation-output/fixtures/ClefInsertCLAP.clap")
                .canonicalize()
                .unwrap(),
            id: "dev.clef.insert-fixture".into(),
            name: "Echo fixture".into(),
            format: "CLAP".into(),
        };
        bus_effect.state = Arc::from(4096_u32.to_le_bytes());
        Arc::make_mut(&mut fixture.midi)
            .record(
                1,
                Mode::Merge,
                [0, 960],
                vec![vec![Event {
                    tick: 384,
                    order: 0,
                    message: Message::Note {
                        channel: 0,
                        key: 60,
                        velocity: 100,
                        end: 432,
                        release: 0,
                        release_order: 1,
                    },
                }]],
                false,
            )
            .unwrap();
        let package = harness.root().join("Bus tail.clef");
        fixture.save_package(&package, false, Some(source)).unwrap();
        harness.apply(Action::Open(package)).unwrap();
        harness.start(48000).unwrap();
        harness
            .apply(Action::Transport(TransportAction::Play))
            .unwrap();
        let mut audio = harness.advance(7500).unwrap();
        harness
            .apply(Action::Send {
                epoch: harness.snapshot().project_epoch,
                track: 1,
                edit: SendEdit::SetEnabled {
                    id: 5,
                    enabled: false,
                },
            })
            .unwrap();
        while audio.len() < baseline.len() {
            audio.extend(
                harness
                    .advance(73.min(baseline.len() - audio.len()))
                    .unwrap(),
            );
        }
        harness.stop().unwrap();

        let mut expected = baseline.to_vec();
        let first = 1280 + 4800;
        let second = 1280 + 9600;
        expected[first + 4096] = [0.015625, 0.0]; // Tail of the first send survives.
        expected[second][0] = 0.0625; // Second note reaches only the direct path.
        expected[second + 4096] = [0.0, 0.03125]; // The other track's bus route keeps ringing.
        compare_pcm(&expected, &audio).expect("bypassed send stops feeding the running bus effect");
    }

    fn verify_history_audio(harness: &mut Harness, baseline_pcm: &[Frame]) {
        use clef_model::{
            midi::ClipEdit,
            mixer::{Control, Target},
        };

        let initialized = harness.root().join("Initialized.clef");
        harness
            .apply(Action::Save {
                path: initialized,
                replace: false,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        let baseline = harness.snapshot().project.clone();
        let cursor = harness.snapshot().edit_history.cursor;
        let epoch = harness.snapshot().project_epoch;
        let pan = MixChange {
            epoch,
            target: Target::Track(2),
            control: Control::Pan,
            value: -100,
        };
        for value in [25, 0, -50] {
            harness
                .apply(Action::PreviewMix(Some(MixChange { value, ..pan })))
                .unwrap();
        }
        let mut view = baseline.arrangement_view;
        view.zoom_milli += 1000;
        harness.apply(Action::ArrangementView(view)).unwrap();
        assert_eq!(
            harness.snapshot().edit_history.cursor,
            cursor,
            "transient changes"
        );
        assert!(!harness.snapshot().dirty);
        assert_eq!(harness.snapshot().project.tracks, baseline.tracks);

        for (index, action) in [
            Action::EditClips {
                expected: baseline.midi.clone(),
                edit: ClipEdit::Move {
                    destinations: vec![(baseline.midi.clips(1)[0].id(), 1)],
                    delta: 96,
                },
            },
            Action::CommitMix(pan),
            Action::Send {
                epoch,
                track: 1,
                edit: SendEdit::SetEnabled {
                    id: 5,
                    enabled: false,
                },
            },
            Action::RemoveTracks(vec![3]),
        ]
        .into_iter()
        .enumerate()
        {
            harness.apply(action).unwrap();
            assert_eq!(harness.snapshot().edit_history.cursor, cursor + index + 1);
        }
        let edited = harness.snapshot().project.clone();
        assert_eq!(edited.midi.clips(1)[0].start, 96);
        assert_eq!(
            edited
                .tracks
                .iter()
                .map(|track| track.id)
                .collect::<Vec<_>>(),
            [1, 2, 4]
        );
        assert_eq!(edited.tracks[1].mix.level.pan, -100);
        assert!(!edited.tracks[0].sends[0].enabled);
        // Move the first impulse by 96 ticks (2400 frames), leave it on the direct
        // path, pan the second impulse left, and remove the media impulse.
        let mut edited_pcm = vec![[0.0; 2]; baseline_pcm.len()];
        edited_pcm[1280 + 7200] = [0.0625, 0.0];
        edited_pcm[1280 + 9600] = [0.0625, 0.0];
        compare_pcm(&edited_pcm, &render_session(harness, 48000, 73)).unwrap();

        for (target, state, pcm) in [
            (cursor, &baseline, baseline_pcm),
            (cursor + 4, &edited, edited_pcm.as_slice()),
        ] {
            let version = harness.snapshot().edit_history.version;
            harness
                .apply(Action::SeekHistory { version, target })
                .unwrap();
            let mut expected = state.clone();
            expected.arrangement_view = view;
            assert_eq!(
                harness.snapshot().project,
                expected,
                "history cursor {target} project"
            );
            compare_pcm(pcm, &render_session(harness, 48000, 73)).unwrap();
        }

        let saved = harness.root().join("Edited.clef");
        harness
            .apply(Action::Save {
                path: saved.clone(),
                replace: false,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        let persisted = Project::read(&saved).unwrap();
        assert_eq!(
            persisted
                .tracks
                .iter()
                .map(|track| track.id)
                .collect::<Vec<_>>(),
            [1, 2, 4]
        );
        assert_eq!(persisted.midi, edited.midi);
        assert_eq!(persisted.audio_parts, edited.audio_parts);
        harness.apply(Action::Open(saved)).unwrap();
        assert_eq!(harness.snapshot().project, persisted);
        compare_pcm(&edited_pcm, &render_session(harness, 48000, 73)).unwrap();
    }

    #[test]
    fn pcm_oracle_rejects_alignment_gain_polarity_and_length_errors() {
        let expected = [[0.0; 2], [0.25, -0.25], [0.0; 2]];
        for actual in [
            [[0.25, -0.25], [0.0; 2], [0.0; 2]],
            [[0.0; 2], [0.5, -0.5], [0.0; 2]],
            [[0.0; 2], [-0.25, 0.25], [0.0; 2]],
        ] {
            let error = compare_pcm(&expected, &actual).unwrap_err().to_string();
            assert!(error.contains("PCM mismatch at frame"));
            assert!(error.contains("neighboring frames"));
        }
        assert!(compare_pcm(&expected, &expected[..2]).is_err());
        compare_pcm(&expected, &expected).unwrap();
    }

    #[test]
    fn isolated_session_history_save_and_reopen_use_the_manual_engine() {
        let mut harness = Harness::new(PathBuf::from("unused-without-plugins")).unwrap();
        harness.apply(Action::New).unwrap();
        harness.apply(Action::AddTrack(None)).unwrap();
        let id = harness.snapshot().project.tracks[0].id;
        let original_name = harness.snapshot().project.tracks[0].name.clone();
        let cursor = harness.snapshot().edit_history.cursor;
        harness.apply(Action::Rename(id, "Edited".into())).unwrap();
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor,
            })
            .unwrap();
        assert_eq!(harness.snapshot().project.tracks[0].name, original_name);
        let version = harness.snapshot().edit_history.version;
        harness
            .apply(Action::SeekHistory {
                version,
                target: cursor + 1,
            })
            .unwrap();
        assert_eq!(harness.snapshot().project.tracks[0].name, "Edited");
        let path = harness.root().join("Roundtrip.clef");
        harness
            .apply(Action::Save {
                path: path.clone(),
                replace: false,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        let expected = harness.snapshot().project.clone();
        harness.apply(Action::Open(path)).unwrap();
        assert_eq!(harness.snapshot().project, expected);
        harness.start(44100).unwrap();
        assert_eq!(harness.advance(511).unwrap(), vec![[0.0; 2]; 511]);
        let path = harness.snapshot().path.clone().unwrap();
        harness
            .apply(Action::Save {
                path,
                replace: true,
                track_name: None,
                use_retained: vec![],
            })
            .unwrap();
        assert!(harness.session.engine.as_ref().unwrap().is_manual());
        assert_eq!(harness.session.engine.as_ref().unwrap().rate(), 44100);
        harness.stop().unwrap();
    }
}

#[cfg(test)]
#[path = "regression/recording_tests.rs"]
mod recording_tests;

#[cfg(test)]
#[path = "regression/migration_tests.rs"]
mod migration_tests;

#[cfg(test)]
#[path = "regression/save_tests.rs"]
mod save_tests;

#[cfg(test)]
#[path = "regression/media_tests.rs"]
mod media_tests;

#[cfg(test)]
#[path = "regression/take_tests.rs"]
mod take_tests;

#[cfg(test)]
#[path = "regression/transport_tests.rs"]
mod transport_tests;

#[cfg(test)]
#[path = "regression/instrument_tests.rs"]
mod instrument_tests;
