//! Run reports: one new directory per run, never overwritten.
use crate::wav::Result;
use serde::Serialize;
use std::{
    path::{Path, PathBuf},
    process::Command,
};

/// What a run records about where and with what it ran.
#[derive(Clone, Debug, Serialize)]
pub struct Environment {
    pub revision: String,
    /// Whether the working tree differed from `revision`.
    pub modified: bool,
    pub platform: String,
    pub toolchain: String,
    pub started_utc: String,
}

impl Environment {
    pub fn capture(root: &Path) -> Self {
        let git = |args: &[&str]| run(Command::new("git").arg("-C").arg(root).args(args));
        Self {
            revision: git(&["rev-parse", "HEAD"]).unwrap_or_else(|| "unknown".into()),
            modified: git(&["status", "--porcelain", "--untracked-files=no"])
                .is_some_and(|status| !status.is_empty()),
            platform: format!(
                "{} {} ({})",
                std::env::consts::OS,
                std::env::consts::ARCH,
                run(Command::new("sw_vers").arg("-productVersion"))
                    .unwrap_or_else(|| "unknown version".into())
            ),
            toolchain: run(Command::new("rustc").arg("-V")).unwrap_or_else(|| "unknown".into()),
            started_utc: utc_now(),
        }
    }
}

/// Create a new run directory under `parent`, named by time, revision and process. Fails
/// rather than reuse an existing directory.
pub fn create_run_directory(parent: &Path, environment: &Environment) -> Result<PathBuf> {
    std::fs::create_dir_all(parent)?;
    let short = environment
        .revision
        .get(..10)
        .unwrap_or(&environment.revision);
    let directory = parent.join(format!(
        "{}-{short}-{}",
        environment.started_utc.replace([':', '-'], ""),
        std::process::id()
    ));
    std::fs::create_dir(&directory)
        .map_err(|error| format!("cannot create {}: {error}", directory.display()))?;
    Ok(directory)
}

pub fn write_json(path: &Path, value: &impl Serialize) -> Result<()> {
    let mut bytes = serde_json::to_vec_pretty(value)?;
    bytes.push(b'\n');
    std::fs::write(path, bytes)?;
    Ok(())
}

/// SHA-256 of a file, through the system `shasum`.
pub fn sha256(path: &Path) -> Result<String> {
    run(Command::new("shasum").arg("-a").arg("256").arg(path))
        .and_then(|line| line.split_whitespace().next().map(str::to_owned))
        .ok_or_else(|| format!("cannot hash {}", path.display()).into())
}

fn run(command: &mut Command) -> Option<String> {
    let output = command.output().ok()?;
    output
        .status
        .success()
        .then(|| String::from_utf8_lossy(&output.stdout).trim().to_owned())
}

/// The current UTC time as `YYYY-MM-DDTHH:MM:SSZ`.
fn utc_now() -> String {
    let seconds = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_secs());
    let (days, rest) = (seconds / 86_400, seconds % 86_400);
    let (year, month, day) = civil(days as i64);
    format!(
        "{year:04}-{month:02}-{day:02}T{:02}:{:02}:{:02}Z",
        rest / 3600,
        rest / 60 % 60,
        rest % 60
    )
}

/// Days since 1970-01-01 to a proleptic Gregorian date (Howard Hinnant's algorithm).
fn civil(days: i64) -> (i64, u32, u32) {
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097);
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = (doy - (153 * mp + 2) / 5 + 1) as u32;
    let month = if mp < 10 { mp + 3 } else { mp - 9 } as u32;
    let year = yoe + era * 400 + i64::from(month <= 2);
    (year, month, day)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn civil_dates_match_known_days() {
        assert_eq!(civil(0), (1970, 1, 1));
        assert_eq!(civil(11_016), (2000, 2, 29));
        assert_eq!(civil(20_789), (2026, 12, 2));
    }

    #[test]
    fn a_run_directory_is_never_reused() {
        let parent = std::env::temp_dir().join(format!("clef-t20-report-{}", std::process::id()));
        let environment = Environment {
            revision: "0123456789abcdef".into(),
            modified: false,
            platform: String::new(),
            toolchain: String::new(),
            started_utc: "2026-12-02T10:00:00Z".into(),
        };
        let first = create_run_directory(&parent, &environment).unwrap();
        assert!(first.ends_with(format!(
            "20261202T100000Z-0123456789-{}",
            std::process::id()
        )));
        assert!(create_run_directory(&parent, &environment).is_err());
        std::fs::remove_dir_all(parent).unwrap();
    }
}
