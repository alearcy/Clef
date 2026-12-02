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
            root: Root(root),
            rate,
            buffer,
            trace: Vec::new(),
            started: Instant::now(),
        })
    }

    /// A path inside the instance's private root.
    pub fn path(&self, name: &str) -> PathBuf {
        self.root.0.join(name)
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
        if partition.is_empty() || partition.contains(&0) {
            return Err("a block partition needs nonzero callback sizes".into());
        }
        let driver = self
            .session
            .manual_driver()
            .ok_or("the instance's engine is not running")?;
        let mut output: Vec<Frame> = vec![[0.0; 2]; frames];
        let mut at = 0;
        for &size in partition.iter().cycle() {
            if at == frames {
                break;
            }
            self.session.service();
            let end = (at + size).min(frames);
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

/// The instance's private directory, removed on drop unless `CLEF_T20_KEEP` is set.
struct Root(PathBuf);

impl Drop for Root {
    fn drop(&mut self) {
        if std::env::var_os("CLEF_T20_KEEP").is_none() {
            let _ = std::fs::remove_dir_all(&self.0);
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
