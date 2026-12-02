//! Scenario registry and the variant runner.
use crate::{
    fixtures::Fixtures,
    instance::{Instance, Step},
    report,
    wav::{self, Audio, Comparison, Result},
};
use serde::Serialize;
use std::path::{Path, PathBuf};

mod multitrack;

/// How a scenario's evidence is classified (T20 specification, Fixtures, Reports and CI).
#[derive(Clone, Copy, Debug, Serialize)]
pub enum Classification {
    /// Loads fixture plugins into isolated workers (needs local Unix sockets and, on macOS,
    /// a WindowServer session for the worker processes).
    NativeFixture,
}

pub struct Scenario {
    pub name: &'static str,
    pub summary: &'static str,
    pub classification: Classification,
    pub variants: fn() -> Vec<Variant>,
    /// Build the session state, render, and return the audio and a state summary.
    pub run: fn(&mut Instance, &Context, &Variant) -> Result<Rendered>,
}

pub const SCENARIOS: &[Scenario] = &[multitrack::SCENARIO];

/// Callback sizes a variant's manual driver cycles through.
#[derive(Clone, Copy, Debug, Serialize)]
pub enum Partition {
    /// Every callback is the full buffer.
    Fixed,
    /// Irregular callbacks, including one-frame and buffer-minus-one callbacks.
    Uneven,
}

impl Partition {
    pub fn sizes(self, buffer: u32) -> Vec<usize> {
        let buffer = buffer as usize;
        match self {
            Self::Fixed => vec![buffer],
            Self::Uneven => vec![37, buffer, 128, 1, 300, 64, buffer - 1, 129, 2],
        }
    }
}

#[derive(Clone, Debug, Serialize)]
pub struct Variant {
    pub rate: u32,
    pub buffer: u32,
    pub partition: Partition,
    pub seed: u64,
    pub frames: usize,
}

impl Variant {
    pub fn name(&self) -> String {
        format!("{}hz-{}-{:?}", self.rate, self.buffer, self.partition).to_lowercase()
    }

    /// Variants differing only in partition share one reference: the rendered audio must
    /// not depend on how the device splits its callbacks.
    fn reference_name(&self) -> String {
        format!("{}hz-{}.wav", self.rate, self.buffer)
    }
}

pub struct Rendered {
    pub audio: Audio,
    pub state: serde_json::Value,
}

/// What every scenario receives from the run.
pub struct Context {
    pub fixtures: Fixtures,
    pub executable: PathBuf,
    /// Private scratch space for instances and synthetic media.
    pub scratch: PathBuf,
    pub references: PathBuf,
    pub run_directory: PathBuf,
}

#[derive(Debug, Serialize)]
pub struct VariantReport {
    pub variant: Variant,
    pub passed: bool,
    pub reference: PathBuf,
    pub comparison: Option<Comparison>,
    pub error: Option<String>,
    pub actual_wav: Option<PathBuf>,
    pub state: Option<serde_json::Value>,
    pub trace: Vec<Step>,
}

#[derive(Debug, Serialize)]
pub struct ScenarioReport {
    pub name: &'static str,
    pub summary: &'static str,
    pub classification: Classification,
    pub passed: bool,
    pub variants: Vec<VariantReport>,
}

pub fn run(scenario: &Scenario, context: &Context) -> Result<ScenarioReport> {
    let directory = context.run_directory.join(scenario.name);
    std::fs::create_dir(&directory)?;
    let mut variants = Vec::new();
    for variant in (scenario.variants)() {
        let report = run_variant(scenario, context, &variant, &directory);
        println!(
            "  {} {}{}",
            if report.passed { "pass" } else { "FAIL" },
            variant.name(),
            report
                .error
                .as_ref()
                .map_or(String::new(), |error| format!("\n{error}"))
        );
        variants.push(report);
    }
    let report = ScenarioReport {
        name: scenario.name,
        summary: scenario.summary,
        classification: scenario.classification,
        passed: variants.iter().all(|variant| variant.passed),
        variants,
    };
    report::write_json(&directory.join("scenario.json"), &report)?;
    Ok(report)
}

fn run_variant(
    scenario: &Scenario,
    context: &Context,
    variant: &Variant,
    directory: &Path,
) -> VariantReport {
    let reference = context
        .references
        .join(scenario.name)
        .join(variant.reference_name());
    let mut report = VariantReport {
        variant: variant.clone(),
        passed: false,
        reference: reference.clone(),
        comparison: None,
        error: None,
        actual_wav: None,
        state: None,
        trace: Vec::new(),
    };
    let rendered = Instance::launch(
        &context.scratch,
        context.executable.clone(),
        variant.rate,
        variant.buffer,
    )
    .and_then(|mut instance| {
        let result = (scenario.run)(&mut instance, context, variant);
        report.trace = std::mem::take(&mut instance.trace);
        result
    });
    let rendered = match rendered {
        Ok(rendered) => rendered,
        Err(error) => {
            report.error = Some(error.to_string());
            return report;
        }
    };
    report.state = Some(rendered.state);
    let save_actual = |report: &mut VariantReport| {
        let path = directory.join(format!("{}.actual.wav", variant.name()));
        match wav::write(&path, &rendered.audio) {
            Ok(()) => report.actual_wav = Some(path),
            Err(error) => report.error = Some(format!("cannot write actual audio: {error}")),
        }
    };
    if !reference.is_file() {
        save_actual(&mut report);
        report.error = Some(format!(
            "no approved reference at {}; review the candidate {} and add it in a reviewed change",
            reference.display(),
            report
                .actual_wav
                .as_ref()
                .map_or("(unwritten)".into(), |path| path.display().to_string())
        ));
        return report;
    }
    let comparison = match wav::read(&reference) {
        Ok(expected) => wav::compare(&expected, &rendered.audio),
        Err(error) => {
            report.error = Some(format!("cannot read the reference: {error}"));
            return report;
        }
    };
    report.passed = comparison.exact();
    if !report.passed {
        save_actual(&mut report);
        report.error = Some(comparison.describe());
    }
    report.comparison = Some(comparison);
    report
}
