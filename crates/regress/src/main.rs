//! T20 deterministic application regression harness.
//!
//! `clef-regress list` lists the scenarios. `clef-regress run [--scenario NAME]...
//! [--report-dir DIR]` runs the selected (or all) scenarios in fresh private temporary roots
//! and writes a new report directory. Build the fixtures and run through
//! `scripts/t20_regress.sh`; see `crates/regress/README.md`.
mod fixtures;
mod instance;
mod legacy;
mod report;
mod scenarios;
mod synth;
mod wav;

use scenarios::{Context, SCENARIOS};
use serde::Serialize;
use std::{
    os::unix::fs::PermissionsExt,
    path::{Path, PathBuf},
    process::ExitCode,
    time::Instant,
};
use wav::Result;

const USAGE: &str = "usage: clef-regress list\n       clef-regress run [--scenario NAME]... \
                     [--report-dir DIR]\n       clef-regress legacy-inputs DIR";

#[derive(Serialize)]
struct RunReport<'a> {
    environment: &'a report::Environment,
    executable: &'a Path,
    fixtures: &'a std::collections::BTreeMap<fixtures::Fixture, fixtures::Identity>,
    selected: Vec<&'static str>,
    scenarios: Vec<ScenarioSummary>,
    /// Wall-clock time of the scenarios, excluding compilation.
    seconds: f64,
    passed: bool,
}

#[derive(Serialize)]
struct ScenarioSummary {
    name: &'static str,
    passed: bool,
    variants: usize,
    failed_variants: Vec<String>,
    error: Option<String>,
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
        Some("list") if args.len() == 1 => {
            for scenario in SCENARIOS {
                println!(
                    "{}\t{:?}\t{}",
                    scenario.name, scenario.classification, scenario.summary
                );
            }
            ExitCode::SUCCESS
        }
        Some("run") => match parse_run(&args[1..]).and_then(|(names, reports)| run(names, reports))
        {
            Ok(true) => ExitCode::SUCCESS,
            Ok(false) => ExitCode::from(1),
            Err(error) => {
                eprintln!("clef-regress: {error}");
                ExitCode::from(2)
            }
        },
        // M4: the child half of the `recovery` scenario; the scenario starts and kills it.
        Some("recovery-child") if args.len() == 4 => {
            match scenarios::recovery::child(Path::new(&args[1]), Path::new(&args[2]), &args[3]) {
                Ok(()) => ExitCode::SUCCESS,
                Err(error) => {
                    eprintln!("clef-regress recovery-child: {error}");
                    ExitCode::from(2)
                }
            }
        }
        Some("legacy-inputs") if args.len() == 2 => match legacy_inputs(Path::new(&args[1])) {
            Ok(()) => ExitCode::SUCCESS,
            Err(error) => {
                eprintln!("clef-regress: {error}");
                ExitCode::from(2)
            }
        },
        _ => {
            eprintln!("{USAGE}");
            ExitCode::from(2)
        }
    }
}

fn parse_run(args: &[String]) -> Result<(Vec<String>, Option<PathBuf>)> {
    let mut names = Vec::new();
    let mut reports = None;
    let mut args = args.iter();
    while let Some(arg) = args.next() {
        let value = args
            .next()
            .ok_or_else(|| format!("{arg} needs a value\n{USAGE}"))?;
        match arg.as_str() {
            "--scenario" => names.push(value.clone()),
            "--report-dir" => reports = Some(PathBuf::from(value)),
            _ => return Err(format!("unknown option {arg}\n{USAGE}").into()),
        }
    }
    Ok((names, reports))
}

/// The repository root: `CLEF_ROOT`, else the workspace this binary was built from.
fn repository_root() -> PathBuf {
    std::env::var_os("CLEF_ROOT").map_or_else(
        || Path::new(env!("CARGO_MANIFEST_DIR")).join("../.."),
        PathBuf::from,
    )
}

/// The `clef` executable built next to this binary.
fn clef_executable() -> Result<PathBuf> {
    let executable = std::env::current_exe()?
        .parent()
        .ok_or("no executable directory")?
        .join("clef");
    if !executable.is_file() {
        return Err(format!(
            "{} is missing; build it with `cargo build --locked -p clef`",
            executable.display()
        )
        .into());
    }
    Ok(executable)
}

/// A new private (0700) scratch directory under the system temporary directory.
fn scratch_directory() -> Result<PathBuf> {
    let scratch = std::env::temp_dir().join(format!("clef-t20-{}", instance::unique()));
    std::fs::create_dir(&scratch)?;
    std::fs::set_permissions(&scratch, std::fs::Permissions::from_mode(0o700))?;
    Ok(scratch)
}

/// M3: write the plugin states and media the legacy fixture generator embeds.
fn legacy_inputs(output: &Path) -> Result<()> {
    let root = repository_root().canonicalize()?;
    let executable = clef_executable()?;
    let scratch = scratch_directory()?;
    let result = fixtures::Fixtures::scan(&root, &executable, &scratch)
        .and_then(|fixtures| legacy::write_inputs(fixtures, executable, &scratch, output));
    if std::env::var_os("CLEF_T20_KEEP").is_none() {
        let _ = std::fs::remove_dir_all(&scratch);
    }
    result
}

fn run(names: Vec<String>, reports: Option<PathBuf>) -> Result<bool> {
    let selected: Vec<_> = if names.is_empty() {
        SCENARIOS.iter().collect()
    } else {
        names
            .iter()
            .map(|name| {
                SCENARIOS
                    .iter()
                    .find(|scenario| scenario.name == name)
                    .ok_or_else(|| format!("unknown scenario {name}; see `clef-regress list`"))
            })
            .collect::<std::result::Result<_, _>>()?
    };
    let root = repository_root().canonicalize()?;
    let executable = clef_executable()?;
    let environment = report::Environment::capture(&root);
    let parent = reports.unwrap_or_else(|| root.join("docs/evidence/reports/T20"));
    let run_directory = report::create_run_directory(&parent, &environment)?;
    let scratch = scratch_directory()?;
    println!("T20 run: {}", run_directory.display());
    let result = (|| -> Result<bool> {
        let fixtures = fixtures::Fixtures::scan(&root, &executable, &scratch)?;
        let context = Context {
            fixtures,
            executable: executable.clone(),
            scratch: scratch.clone(),
            references: root.join("fixtures/t20/references"),
            legacy: root.join(legacy::DIRECTORY),
            run_directory: run_directory.clone(),
        };
        let started = Instant::now();
        let mut summaries = Vec::new();
        for scenario in &selected {
            println!("{} ({:?})", scenario.name, scenario.classification);
            let summary = match scenarios::run(scenario, &context) {
                Ok(report) => ScenarioSummary {
                    name: scenario.name,
                    passed: report.passed,
                    variants: report.variants.len(),
                    failed_variants: report
                        .variants
                        .iter()
                        .filter(|variant| !variant.passed)
                        .map(|variant| variant.variant.name())
                        .collect(),
                    error: None,
                },
                Err(error) => ScenarioSummary {
                    name: scenario.name,
                    passed: false,
                    variants: 0,
                    failed_variants: Vec::new(),
                    error: Some(error.to_string()),
                },
            };
            summaries.push(summary);
        }
        let passed = summaries.iter().all(|summary| summary.passed);
        let seconds = started.elapsed().as_secs_f64();
        report::write_json(
            &run_directory.join("run.json"),
            &RunReport {
                environment: &environment,
                executable: &executable,
                fixtures: &context.fixtures.identities,
                selected: selected.iter().map(|scenario| scenario.name).collect(),
                scenarios: summaries,
                seconds,
                passed,
            },
        )?;
        println!(
            "{} in {seconds:.1} s; report {}",
            if passed { "PASSED" } else { "FAILED" },
            run_directory.display()
        );
        Ok(passed)
    })();
    if std::env::var_os("CLEF_T20_KEEP").is_none() {
        let _ = std::fs::remove_dir_all(&scratch);
    }
    if let Err(error) = &result {
        let _ = std::fs::write(run_directory.join("error.txt"), format!("{error}\n"));
    }
    result
}
