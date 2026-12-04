//! M4: forced termination during recording, then T07 and R8 recovery.
//!
//! The scenario saves a package with a mono audio track (a steady effect insert gives it a
//! plugin worker), then starts a child `clef-regress recovery-child` on the same support root.
//! The child opens the package, records take 1 to completion, forces a T07 checkpoint, starts
//! take 2, and reports once at least [`ON_DISK`] frames of take 2 are on disk. The scenario
//! then kills the child with `SIGKILL`, checks that it exited by the signal and left no plugin
//! worker running, and opens a fresh instance on the same support root: the T07 recovery entry
//! must restore the checkpointed project with take 1 bit for bit, the interrupted take 2 must
//! be listed with its track, and R8 Recover must add it as one undo step at its sidecar
//! position, as a bit-exact prefix of the synthetic input of at least [`ON_DISK`] frames, with
//! matching waveform peaks. The files the package held before the child started stay
//! unchanged until the next Save.
use super::{
    Classification, Context, Partition, Rendered, Scenario, Variant,
    recording::{
        self, BAR_FRAMES, BEAT_FRAMES, BUFFER, Heard, Plan, RATE, Start, add_mono_tracks,
        arm_audio, bar, expect_one_step, frame_of, set_input, set_mute,
    },
    steps::{add_insert, content, new_project, save},
};
use crate::{fixtures::Fixture, instance::Instance, report, wav::Result};
use clef_model::{audio::AudioParts, mixer::Target};
use clef_session::Action;
use std::{
    collections::BTreeMap,
    io::{BufRead, Read, Write},
    os::unix::process::ExitStatusExt,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{atomic::AtomicBool, mpsc},
    time::{Duration, Instant},
};

pub const SCENARIO: Scenario = Scenario {
    name: "recovery",
    summary: "A child records take 1, checkpoints, is killed during take 2; T07 restores take 1 \
              and R8 recovers take 2 bit for bit",
    classification: Classification::NativeFixture,
    variants,
    run,
};

const SEED: u64 = 0x7420_0007;
const PACKAGE: &str = "Recovery.clef";
const TRACK: &str = "Voice";
/// Take 2 frames the child must see on disk before it is killed: one second.
const ON_DISK: u64 = RATE as u64;
/// The most take 2 the child renders while it waits for [`ON_DISK`] frames on disk.
const MAX_TAKE: usize = 20 * RATE as usize;
/// The longest the parent waits for each report of the child.
const CHILD_TIMEOUT: Duration = Duration::from_secs(120);
/// The longest the parent waits for the child's plugin workers to exit after the kill.
const ORPHAN_TIMEOUT: Duration = Duration::from_secs(10);
/// Prefix of the child's report lines on stdout.
const REPORT: &str = "T20-RECOVERY ";

fn variants() -> Vec<Variant> {
    [Partition::Fixed, Partition::Uneven]
        .map(|partition| Variant {
            rate: RATE,
            buffer: BUFFER,
            partition,
            case: "",
            seed: SEED,
            frames: 0,
        })
        .into()
}

fn expect(stage: &str, condition: bool, detail: impl FnOnce() -> String) -> Result<()> {
    if condition {
        Ok(())
    } else {
        Err(format!("{stage}: {}", detail()).into())
    }
}

/// The project state the T07 recovery must restore: content and every audio part and media.
fn project_state(instance: &Instance) -> serde_json::Value {
    let project = &instance.session.view.project;
    serde_json::json!({
        "content": content(project),
        "audio_parts": format!("{:?}", project.audio_parts),
    })
}

/// SHA-256 of every file under `directory`, by relative path.
fn hashes(directory: &Path) -> Result<BTreeMap<String, String>> {
    let mut found = BTreeMap::new();
    let mut pending = vec![directory.to_path_buf()];
    while let Some(folder) = pending.pop() {
        for entry in std::fs::read_dir(&folder)? {
            let path = entry?.path();
            if path.is_dir() {
                pending.push(path);
            } else {
                let relative = path.strip_prefix(directory)?.to_string_lossy().into_owned();
                found.insert(relative, report::sha256(&path)?);
            }
        }
    }
    Ok(found)
}

/// The files of `before` must still exist with the same bytes.
fn expect_unchanged(
    stage: &str,
    before: &BTreeMap<String, String>,
    package: &Path,
) -> Result<BTreeMap<String, String>> {
    let now = hashes(package)?;
    for (file, hash) in before {
        expect(stage, now.get(file) == Some(hash), || {
            format!("{file} of the saved package changed or disappeared before the next Save")
        })?;
    }
    Ok(now)
}

/// The child process, killed and reaped on drop if the scenario fails first.
struct ChildGuard(Child);

impl Drop for ChildGuard {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}

/// The child's report lines, read on a thread so the parent waits with a timeout.
struct Reports {
    lines: mpsc::Receiver<String>,
}

impl Reports {
    fn next(&self, tag: &str, stderr: &Path) -> Result<serde_json::Value> {
        let deadline = Instant::now() + CHILD_TIMEOUT;
        loop {
            let left = deadline.saturating_duration_since(Instant::now());
            let line = self.lines.recv_timeout(left).map_err(|_| {
                let log = std::fs::read_to_string(stderr).unwrap_or_default();
                let tail: Vec<_> = log.lines().rev().take(20).collect();
                format!(
                    "the child sent no {tag} report within {} s; its stderr ends with:\n{}",
                    CHILD_TIMEOUT.as_secs(),
                    tail.into_iter().rev().collect::<Vec<_>>().join("\n")
                )
            })?;
            if let Some(rest) = line.strip_prefix(REPORT)
                && let Some(json) = rest
                    .strip_prefix(tag)
                    .and_then(|rest| rest.strip_prefix(' '))
            {
                return Ok(serde_json::from_str(json)?);
            }
        }
    }
}

/// The processes descending from `pid`.
fn descendants(pid: u32) -> Result<Vec<u32>> {
    let mut found = Vec::new();
    let mut pending = vec![pid];
    while let Some(parent) = pending.pop() {
        let output = Command::new("pgrep")
            .args(["-P", &parent.to_string()])
            .output()?;
        for child in String::from_utf8_lossy(&output.stdout)
            .split_whitespace()
            .filter_map(|pid| pid.parse::<u32>().ok())
        {
            found.push(child);
            pending.push(child);
        }
    }
    Ok(found)
}

fn alive(pid: u32) -> Result<bool> {
    Ok(Command::new("kill")
        .args(["-0", &pid.to_string()])
        .stderr(Stdio::null())
        .status()?
        .success())
}

fn run(instance: &mut Instance, context: &Context, variant: &Variant) -> Result<Rendered> {
    // The saved package the child opens.
    new_project(instance)?;
    recording::timeline(instance)?;
    let track = add_mono_tracks(instance, TRACK, 1)?[0];
    set_input(instance, track, 0)?;
    // Muted, so the output holds only the click that marks what was heard.
    set_mute(instance, track, true)?;
    add_insert(
        instance,
        context,
        Target::Track(track),
        Fixture::SteadyInsertClap,
    )?;
    let package = save(instance, PACKAGE)?;
    // This instance leaves the project cleanly; it shares the support root from now on.
    instance.apply("close the project cleanly", Action::DiscardBeforeClose)?;
    let saved = hashes(&package)?;
    let root = instance
        .path("")
        .canonicalize()?
        .to_string_lossy()
        .into_owned();

    // The child: take 1, a checkpoint, then take 2 until it is killed.
    let stderr_path = context
        .run_directory
        .join(SCENARIO.name)
        .join(format!("{}-child.stderr.log", variant.name()));
    let mut child = ChildGuard(
        Command::new(std::env::current_exe()?)
            .args([
                "recovery-child",
                &root,
                &package.to_string_lossy(),
                &format!("{:?}", variant.partition).to_lowercase(),
            ])
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(std::fs::File::create(&stderr_path)?)
            .spawn()?,
    );
    let pid = child.0.id();
    let stdout = child.0.stdout.take().ok_or("the child has no stdout")?;
    let (sender, lines) = mpsc::channel();
    std::thread::spawn(move || {
        for line in std::io::BufReader::new(stdout).lines() {
            let Ok(line) = line else { break };
            if sender.send(line).is_err() {
                break;
            }
        }
    });
    let reports = Reports { lines };
    let take1 = reports.next("take1", &stderr_path)?;
    let checkpoint = reports.next("checkpoint", &stderr_path)?;
    let take2 = reports.next("take2", &stderr_path)?;
    let workers = descendants(pid)?;
    expect("child", !workers.is_empty(), || {
        "the child runs no plugin worker".into()
    })?;
    child.0.kill()?;
    let status = child.0.wait()?;
    expect("kill", status.signal() == Some(9), || {
        format!("the child exited with {status:?}, not by SIGKILL")
    })?;
    let deadline = Instant::now() + ORPHAN_TIMEOUT;
    let mut orphans = workers.clone();
    while !orphans.is_empty() {
        orphans.retain(|&pid| alive(pid).unwrap_or(true));
        if orphans.is_empty() {
            break;
        }
        expect("orphans", Instant::now() < deadline, || {
            format!(
                "worker processes {orphans:?} still run {} s after the kill",
                ORPHAN_TIMEOUT.as_secs()
            )
        })?;
        std::thread::sleep(Duration::from_millis(20));
    }
    let after_kill = expect_unchanged("after the kill", &saved, &package)?;

    // A fresh instance on the same support root.
    let mut fresh = Instance::attach(
        PathBuf::from(&root),
        context.executable.clone(),
        RATE,
        BUFFER,
    )?;
    let package_path = package.canonicalize()?;
    let entries: Vec<_> = fresh
        .session
        .view
        .recoveries
        .iter()
        .map(|entry| {
            (
                entry.id.clone(),
                entry.original.clone(),
                entry.error.clone(),
            )
        })
        .collect();
    let id = match entries.as_slice() {
        [(id, Some(original), None)]
            if original.canonicalize().ok().as_ref() == Some(&package_path) =>
        {
            id.clone()
        }
        _ => {
            return Err(format!(
                "expected one recovery entry for {}, found {entries:?}",
                package_path.display()
            )
            .into());
        }
    };
    fresh.apply("recover the checkpoint", Action::Recover(id))?;
    expect("T07 recovery", project_state(&fresh) == checkpoint, || {
        format!(
            "the recovered project differs from the checkpoint:\n{}\n{checkpoint}",
            project_state(&fresh)
        )
    })?;
    let heard1: Heard = serde_json::from_value(take1["heard"].clone())?;
    let files1 = recording::recorded(&fresh, variant.seed, &AudioParts::default(), &heard1)?;
    expect(
        "T07 recovery",
        serde_json::to_value(&files1)? == take1["files"],
        || {
            format!(
                "take 1 is {files1:?}; the child recorded {}",
                take1["files"]
            )
        },
    )?;

    // R8: the interrupted take 2.
    let interrupted: Vec<_> = fresh
        .session
        .view
        .interrupted
        .iter()
        .map(|found| (found.track.clone(), found.file.clone()))
        .collect();
    expect(
        "interrupted",
        interrupted.len() == 1 && interrupted[0].0 == TRACK,
        || format!("expected one interrupted take on {TRACK}, found {interrupted:?}"),
    )?;
    expect_unchanged("after the T07 recovery", &saved, &package)?;
    let before = fresh.session.view.project.audio_parts.clone();
    let steps = fresh.session.view.edit_history.labels.len();
    fresh.apply("recover the interrupted take", Action::RecoverInterrupted)?;
    expect_one_step(&fresh, steps, "Recover Recording")?;
    let heard2: Heard = serde_json::from_value(take2["heard"].clone())?;
    let files2 = recording::recorded(&fresh, variant.seed, &before, &heard2)?;
    let sidecar_start = take2["start"].as_u64().ok_or("take 2 has no start")?;
    let reported = take2["frames"].as_u64().ok_or("take 2 has no frames")?;
    let recovered = match files2.as_slice() {
        [file] => file,
        _ => return Err(format!("expected one recovered file, found {files2:?}").into()),
    };
    expect(
        "R8 recovery",
        recovered.track == track
            && recovered.frames >= reported
            && reported >= ON_DISK
            && recovered.placements.len() == 1
            && recovered.placements[0].song == sidecar_start
            && recovered.placements[0].song == frame_of(bar(5))
            && recovered.placements[0].offset == 0
            && recovered.placements[0].frames == recovered.frames,
        || {
            format!(
                "recovered {recovered:?}; the child saw {reported} frames on disk from song \
                 frame {sidecar_start}"
            )
        },
    )?;
    let audio = recording::package_audio(&fresh)?;
    let (_, _, samples) = recording::read_pcm24(&audio.join(&recovered.file))?;
    let scale = 1.0 / 8_388_608.0_f32;
    let expected = clef_engine::media::Peaks::from_interleaved(
        &samples
            .iter()
            .map(|&s| s as f32 * scale)
            .collect::<Vec<_>>(),
        1,
    );
    let peaks = clef_session::load_peaks(&package_path, &recovered.file, &AtomicBool::new(false))
        .ok_or("no peaks for the recovered take")?;
    expect("R8 peaks", peaks == expected, || {
        format!(
            "the recovered take's peaks ({} frames) differ from its audio ({} frames)",
            peaks.frames, expected.frames
        )
    })?;
    let after_recover = expect_unchanged("after R8 Recover", &saved, &package)?;
    let state = serde_json::json!({
        "take1": take1,
        "take2": take2,
        "workers": workers,
        "files": { "saved": saved, "after_kill": after_kill, "after_recover": after_recover },
        "recovered": recovered,
        "trace": fresh.trace,
    });
    drop(fresh);
    Ok(Rendered { audio: None, state })
}

/// Write one report line for the parent.
fn tell(tag: &str, value: serde_json::Value) -> Result<()> {
    let mut stdout = std::io::stdout().lock();
    writeln!(stdout, "{REPORT}{tag} {value}")?;
    stdout.flush()?;
    Ok(())
}

/// `clef-regress recovery-child ROOT PACKAGE PARTITION`: the child half of the scenario. It
/// never returns after its last report: it waits for the parent's `SIGKILL`, and exits when
/// its stdin closes (the parent went away).
pub fn child(root: &Path, package: &Path, partition: &str) -> Result<()> {
    let partition = match partition {
        "fixed" => Partition::Fixed,
        "uneven" => Partition::Uneven,
        other => return Err(format!("unknown partition {other}").into()),
    }
    .sizes(BUFFER);
    let executable = std::env::current_exe()?
        .parent()
        .ok_or("no executable directory")?
        .join("clef");
    let mut instance = Instance::attach(root.to_path_buf(), executable, RATE, BUFFER)?;
    instance.use_synthetic_input(SEED)?;
    instance.apply("open the package", Action::Open(package.to_path_buf()))?;
    let track = instance
        .session
        .view
        .project
        .tracks
        .iter()
        .find(|track| track.name == TRACK)
        .map(|track| track.id)
        .ok_or("the package has no recording track")?;
    arm_audio(&mut instance, track, true)?;
    let start = |tick| Start {
        tick,
        count_in: 0,
        looped: None,
        pre: &[],
    };

    // Take 1: bar 2 to bar 3.5, committed.
    let steps = instance.session.view.edit_history.labels.len();
    let run = recording::record(&mut instance, &partition, start(bar(2)), |heard| Plan {
        midi: Vec::new(),
        stop: heard.q0 + BAR_FRAMES + 2 * BEAT_FRAMES,
    })?;
    expect_one_step(&instance, steps, "Record Audio")?;
    let files = recording::recorded(&instance, SEED, &AudioParts::default(), &run.heard)?;
    expect(
        "take 1",
        files.len() == 1 && files[0].track == track,
        || format!("expected one file on track {track}, found {files:?}"),
    )?;
    tell(
        "take1",
        serde_json::json!({ "heard": run.heard, "files": files }),
    )?;

    // The T07 checkpoint with take 1.
    instance.session.checkpoint_now()?;
    tell("checkpoint", project_state(&instance))?;

    // Take 2 from bar 5, until enough of it is on disk.
    let begun = recording::begin(&mut instance, &partition, start(bar(5)))?;
    let audio = recording::package_audio(&instance)?;
    let mut rendered = 0;
    let found = loop {
        let found = clef_engine::take::interrupted(&audio);
        if let [found] = found.as_slice()
            && found.frames >= ON_DISK
        {
            break found.clone();
        }
        if found.len() > 1 || rendered >= MAX_TAKE {
            return Err(format!(
                "take 2 did not reach {ON_DISK} frames on disk after {rendered} frames: \
                 {found:?}"
            )
            .into());
        }
        instance.render(&partition, BUFFER as usize)?;
        rendered += BUFFER as usize;
    };
    tell(
        "take2",
        serde_json::json!({
            "heard": begun.heard,
            "start": found.info.start,
            "frames": found.frames,
            "file": found.info.file,
        }),
    )?;
    // Wait for the kill; a closed stdin means the parent is gone.
    let _ = std::io::stdin().read_to_end(&mut Vec::new());
    Err("the parent closed the child's stdin before killing it".into())
}
