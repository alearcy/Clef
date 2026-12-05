//! A disposable test instance of the real session, driven by the engine's manual driver.
//!
//! Each instance owns a private (0700) temporary root holding its support directory
//! (quarantine, preferences, history, recovery) and its projects. No user document, recent
//! list, preference, quarantine entry, recovery store or audio device is touched.
use crate::wav::{Audio, Frame, Result};
use clef_session::{Action, Session};
use serde::Serialize;
use std::{
    os::unix::fs::PermissionsExt,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

/// The longest a scenario waits for loads, imports or a deferred Play.
const SETTLE_TIMEOUT: Duration = Duration::from_secs(60);
const POLL: Duration = Duration::from_millis(2);
/// The most idle callbacks `idle_until_ready` runs before it gives up.
const MAX_IDLE_CALLBACKS: usize = 1_000;

/// A session action applied between two callbacks of a render, at render frame `at`. The
/// action is built when it is applied, so it names the model's epoch at that moment.
pub struct Cue {
    pub at: usize,
    pub label: String,
    action: Box<dyn FnOnce(&Instance) -> Action>,
}

impl Cue {
    pub fn new(
        at: usize,
        label: impl Into<String>,
        action: impl FnOnce(&Instance) -> Action + 'static,
    ) -> Self {
        Self {
            at,
            label: label.into(),
            action: Box::new(action),
        }
    }
}

/// One step of a scenario's action trace.
#[derive(Clone, Debug, Serialize)]
pub struct Step {
    pub label: String,
    pub outcome: String,
    pub millis: u128,
}

pub struct Instance {
    /// Declared before `root`: fields drop in order, so the session releases its engine and
    /// workers before the directory is removed.
    pub session: Session,
    root: Root,
    pub rate: u32,
    pub buffer: u32,
    pub trace: Vec<Step>,
    started: Instant,
}

impl Instance {
    /// Launch an instance in a new private directory under `parent`.
    pub fn launch(parent: &Path, executable: PathBuf, rate: u32, buffer: u32) -> Result<Self> {
        let root = parent.join(format!("instance-{rate}-{buffer}-{}", unique()));
        std::fs::create_dir_all(&root)?;
        std::fs::set_permissions(&root, std::fs::Permissions::from_mode(0o700))?;
        let support = root.join("support");
        std::fs::create_dir(&support)?;
        let session = Session::test_instance(&support, executable, rate, buffer);
        Ok(Self {
            session,
            root: Root {
                path: root,
                owned: true,
            },
            rate,
            buffer,
            trace: Vec::new(),
            started: Instant::now(),
        })
    }

    /// M4: launch an instance on an existing private directory whose `support` folder an
    /// earlier instance or a child process uses too (recovery). The directory belongs to
    /// whoever launched it and is not removed on drop.
    pub fn attach(root: PathBuf, executable: PathBuf, rate: u32, buffer: u32) -> Result<Self> {
        let support = root.join("support");
        if !support.is_dir() {
            return Err(format!("{} has no support folder", root.display()).into());
        }
        let session = Session::test_instance(&support, executable, rate, buffer);
        Ok(Self {
            session,
            root: Root {
                path: root,
                owned: false,
            },
            rate,
            buffer,
            trace: Vec::new(),
            started: Instant::now(),
        })
    }

    /// M4: give the driver the seeded synthetic audio input, from the next audio start on.
    pub fn use_synthetic_input(&mut self, seed: u64) -> Result<()> {
        let result = self.session.set_synthetic_input(crate::synth::input(seed));
        self.trace.push(Step {
            label: format!("synthetic input, seed {seed:#x}"),
            outcome: match &result {
                Ok(()) => "completed".into(),
                Err(error) => format!("failed: {error}"),
            },
            millis: self.started.elapsed().as_millis(),
        });
        result
    }

    /// T53: enable synthetic MIDI inputs by ID, from the next audio start on. Scheduled MIDI
    /// from input `n` arrives on `ids[n]`.
    pub fn use_synthetic_midi_inputs(&mut self, ids: &[&str]) -> Result<()> {
        let result = self
            .session
            .set_synthetic_midi_inputs(ids.iter().map(|id| (*id).to_owned()).collect());
        self.trace.push(Step {
            label: format!("synthetic MIDI inputs {ids:?}"),
            outcome: match &result {
                Ok(()) => "completed".into(),
                Err(error) => format!("failed: {error}"),
            },
            millis: self.started.elapsed().as_millis(),
        });
        result
    }

    /// M4: the manual driver's next output frame.
    pub fn position(&self) -> Result<u64> {
        let driver = self
            .session
            .manual_driver()
            .ok_or("the instance's engine is not running")?;
        let position = driver
            .lock()
            .map_err(|_| "manual driver poisoned")?
            .position();
        Ok(position)
    }

    /// M4: schedule live MIDI messages at absolute output frames of the driver.
    pub fn schedule_midi(&mut self, events: &[(u64, [u8; 3])]) -> Result<()> {
        let events: Vec<_> = events
            .iter()
            .map(|&(frame, bytes)| (0, frame, bytes))
            .collect();
        self.schedule_midi_from(&events)
    }

    /// T53: schedule live MIDI messages from synthetic inputs, `(input, frame, bytes)`; the
    /// input is an index in the instance's synthetic MIDI input list.
    pub fn schedule_midi_from(&mut self, events: &[(u8, u64, [u8; 3])]) -> Result<()> {
        let driver = self
            .session
            .manual_driver()
            .ok_or("the instance's engine is not running")?;
        let mut driver = driver.lock().map_err(|_| "manual driver poisoned")?;
        for &(input, frame, bytes) in events {
            driver.schedule_midi_from(input, frame, bytes)?;
        }
        drop(driver);
        self.trace.push(Step {
            label: format!("schedule {} MIDI messages", events.len()),
            outcome: "completed".into(),
            millis: self.started.elapsed().as_millis(),
        });
        Ok(())
    }

    /// M4: poll the session until no recording runs (the MIDI capture is assembled and the
    /// audio take writer has finished and been committed), with a bounded timeout. The
    /// transport must already have acknowledged the Stop.
    pub fn wait_recording_done(&mut self) -> Result<()> {
        let deadline = Instant::now() + SETTLE_TIMEOUT;
        loop {
            self.session.service();
            if !self.session.view.recording && self.session.audio_take_lag().is_none() {
                break;
            }
            if Instant::now() >= deadline {
                return Err(format!(
                    "the recording did not finish within {} s: {}",
                    SETTLE_TIMEOUT.as_secs(),
                    self.session.view.message
                )
                .into());
            }
            std::thread::sleep(POLL);
        }
        self.trace.push(Step {
            label: "recording finished".into(),
            outcome: "completed".into(),
            millis: self.started.elapsed().as_millis(),
        });
        Ok(())
    }

    /// M4: wait, without advancing the driver, while the audio take writer is more than half a
    /// second of input behind, until it is within an eighth of a second. The driver renders
    /// faster than real time; a device would never get this far ahead of the writer.
    fn wait_for_take_writer(&mut self) -> Result<()> {
        let high = u64::from(self.rate) / 2;
        if self.session.audio_take_lag().is_none_or(|lag| lag <= high) {
            return Ok(());
        }
        let deadline = Instant::now() + SETTLE_TIMEOUT;
        while let Some(lag) = self.session.audio_take_lag() {
            if lag <= u64::from(self.rate) / 8 {
                break;
            }
            if Instant::now() >= deadline {
                return Err(format!("the audio take writer stays {lag} frames behind").into());
            }
            std::thread::sleep(Duration::from_micros(200));
            self.session.service();
        }
        Ok(())
    }

    /// The time a plugin worker may spend on one block under this instance's driver.
    pub fn set_worker_budget(&mut self, budget: Duration) {
        self.session.set_manual_budget(budget);
        self.trace.push(Step {
            label: format!("worker budget {} ms", budget.as_millis()),
            outcome: "completed".into(),
            millis: self.started.elapsed().as_millis(),
        });
    }

    /// A path inside the instance's private root.
    pub fn path(&self, name: &str) -> PathBuf {
        self.root.path.join(name)
    }

    /// Apply `action` through the session, as the app's command dispatch does, then wait for
    /// the work it started. The outcome is recorded in the trace either way.
    pub fn apply(&mut self, label: &str, action: Action) -> Result<()> {
        let result = self.session.apply(action).and_then(|()| self.settle());
        self.trace.push(Step {
            label: label.into(),
            outcome: match &result {
                Ok(()) => "completed".into(),
                Err(error) => format!("failed: {error}"),
            },
            millis: self.started.elapsed().as_millis(),
        });
        result.map_err(|error| format!("{label}: {error}").into())
    }

    /// Poll the session until it has no pending loads, imports or deferred Play, failing
    /// after a bounded timeout with what is still pending.
    pub fn settle(&mut self) -> Result<()> {
        let deadline = Instant::now() + SETTLE_TIMEOUT;
        loop {
            self.session.service();
            let Some(pending) = self.session.pending_work() else {
                return Ok(());
            };
            if Instant::now() >= deadline {
                return Err(format!(
                    "{pending} still pending after {} s: {}",
                    SETTLE_TIMEOUT.as_secs(),
                    self.session.view.message
                )
                .into());
            }
            std::thread::sleep(POLL);
        }
    }

    /// Run idle device callbacks of one full buffer each, discarding their output, until the
    /// session no longer waits on the engine (an unacknowledged transport command, latency
    /// alignment or a deferred Play). A device would run these callbacks by itself; their
    /// number depends only on the engine's state, so the result stays deterministic.
    pub fn idle_until_ready(&mut self) -> Result<()> {
        let driver = self
            .session
            .manual_driver()
            .ok_or("the instance's engine is not running")?;
        let mut callbacks = 0;
        loop {
            self.session.service();
            let Some(waiting) = self.session.engine_waiting() else {
                break;
            };
            if callbacks == MAX_IDLE_CALLBACKS {
                return Err(
                    format!("{waiting} unresolved after {callbacks} idle callbacks").into(),
                );
            }
            driver
                .lock()
                .map_err(|_| "manual driver poisoned")?
                .advance(u64::from(self.buffer))?;
            callbacks += 1;
        }
        self.trace.push(Step {
            label: format!("{callbacks} idle callbacks"),
            outcome: "completed".into(),
            millis: self.started.elapsed().as_millis(),
        });
        Ok(())
    }

    /// Render `frames` frames through the engine's manual driver, in callbacks whose sizes
    /// cycle through `partition`. The session is serviced before every callback, as the
    /// app's background loop would between device callbacks.
    pub fn render(&mut self, partition: &[usize], frames: usize) -> Result<Audio> {
        self.render_with(partition, frames, Vec::new())
    }

    /// `render`, applying each cue's action between two callbacks at the cue's render frame.
    /// A callback that would span a cue is split there; the rest of it is the next callback.
    /// Before each callback the driver settles first, so workers have finished every block
    /// they can render and the session observes their state at a deterministic position.
    pub fn render_with(
        &mut self,
        partition: &[usize],
        frames: usize,
        cues: Vec<Cue>,
    ) -> Result<Audio> {
        if partition.is_empty() || partition.contains(&0) {
            return Err("a block partition needs nonzero callback sizes".into());
        }
        if cues.windows(2).any(|pair| pair[0].at > pair[1].at)
            || cues.last().is_some_and(|cue| cue.at >= frames)
        {
            return Err("cues must be ordered and inside the render".into());
        }
        let driver = self
            .session
            .manual_driver()
            .ok_or("the instance's engine is not running")?;
        let mut cues = cues.into_iter().peekable();
        let mut sizes = partition.iter().copied().cycle();
        let mut remainder = None;
        let mut output: Vec<Frame> = vec![[0.0; 2]; frames];
        let mut at = 0;
        while at < frames {
            driver
                .lock()
                .map_err(|_| "manual driver poisoned")?
                .settle()?;
            self.session.service();
            self.wait_for_take_writer()?;
            while let Some(cue) = cues.next_if(|cue| cue.at == at) {
                let action = (cue.action)(self);
                self.apply(&format!("at frame {at}: {}", cue.label), action)?;
            }
            let size = remainder
                .take()
                .or_else(|| sizes.next())
                .ok_or("empty partition")?;
            let mut end = (at + size).min(frames);
            if let Some(cue) = cues.peek()
                && cue.at < end
            {
                remainder = Some(end - cue.at);
                end = cue.at;
            }
            driver
                .lock()
                .map_err(|_| "manual driver poisoned")?
                .render(&mut output[at..end])?;
            at = end;
        }
        self.trace.push(Step {
            label: format!("render {frames} frames, partition {partition:?}"),
            outcome: "completed".into(),
            millis: self.started.elapsed().as_millis(),
        });
        Ok(Audio {
            rate: self.rate,
            frames: output,
        })
    }
}

/// The instance's private directory, removed on drop when the instance launched it, unless
/// `CLEF_T20_KEEP` is set.
struct Root {
    path: PathBuf,
    owned: bool,
}

impl Drop for Root {
    fn drop(&mut self) {
        if self.owned && std::env::var_os("CLEF_T20_KEEP").is_none() {
            let _ = std::fs::remove_dir_all(&self.path);
        }
    }
}

/// A process-unique suffix for directory names.
pub fn unique() -> String {
    use std::sync::atomic::{AtomicU64, Ordering};
    static NEXT: AtomicU64 = AtomicU64::new(0);
    let nanos = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_nanos());
    format!(
        "{}-{nanos}-{}",
        std::process::id(),
        NEXT.fetch_add(1, Ordering::Relaxed)
    )
}
