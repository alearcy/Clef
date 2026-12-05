//! Scenario registry and the variant runner.
use crate::{
    fixtures::Fixtures,
    instance::{Instance, Step},
    report,
    wav::{self, Audio, Comparison, Result},
};
use serde::Serialize;
use std::path::{Path, PathBuf};

mod audio_recording;
mod comping;
mod faults;
mod history;
mod midi_recording;
mod migration;
mod migration_failures;
mod multi_midi;
mod multitrack;
pub mod recording;
pub mod recovery;
mod routing;
pub mod steps;

/// How a scenario's evidence is classified (T20 specification, Fixtures, Reports and CI).
#[derive(Clone, Copy, Debug, Serialize)]
pub enum Classification {
    /// Loads fixture plugins into isolated workers (needs local Unix sockets and, on macOS,
    /// a WindowServer session for the worker processes).
    NativeFixture,
    /// Loads no plugin and renders no audio: only session actions and files in the
    /// instance's private root. The session still starts no device.
    Deterministic,
}

pub struct Scenario {
    pub name: &'static str,
    pub summary: &'static str,
    pub classification: Classification,
    pub variants: fn() -> Vec<Variant>,
    /// Build the session state, render, and return the audio and a state summary.
    pub run: fn(&mut Instance, &Context, &Variant) -> Result<Rendered>,
}

pub const SCENARIOS: &[Scenario] = &[
    multitrack::SCENARIO,
    history::SCENARIO,
    routing::SCENARIO,
    faults::SCENARIO,
    migration::SCENARIO,
    migration_failures::SCENARIO,
    audio_recording::SCENARIO,
    midi_recording::SCENARIO,
    multi_midi::SCENARIO,
    comping::SCENARIO,
    recovery::SCENARIO,
];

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
    /// A scenario-defined case, empty when the scenario has one; it prefixes the variant
    /// and reference names.
    pub case: &'static str,
    pub seed: u64,
    pub frames: usize,
}

impl Variant {
    pub fn name(&self) -> String {
        format!(
            "{}{}hz-{}-{:?}",
            self.prefix(),
            self.rate,
            self.buffer,
            self.partition
        )
        .to_lowercase()
    }

    fn prefix(&self) -> String {
        if self.case.is_empty() {
            String::new()
        } else {
            format!("{}-", self.case)
        }
    }

    /// Variants differing only in partition share one reference: the rendered audio must
    /// not depend on how the device splits its callbacks.
    fn reference_name(&self) -> String {
        format!("{}{}hz-{}.wav", self.prefix(), self.rate, self.buffer)
    }
}

pub struct Rendered {
    /// The audio compared with the variant's reference; `None` when the variant checks
    /// state only and has no reference.
    pub audio: Option<Audio>,
    pub state: serde_json::Value,
}

/// What every scenario receives from the run.
pub struct Context {
    pub fixtures: Fixtures,
    pub executable: PathBuf,
    /// Private scratch space for instances and synthetic media.
    pub scratch: PathBuf,
    pub references: PathBuf,
    /// M3: the versioned legacy project fixtures and their manifest.
    pub legacy: PathBuf,
    pub run_directory: PathBuf,
}

/// Relational oracle: `actual` must equal `expected` bit for bit. On a mismatch both are
/// written next to the scenario report and the error names the first differing sample.
pub fn expect_same(
    context: &Context,
    scenario: &str,
    variant: &Variant,
    stage: &str,
    expected: &Audio,
    actual: &Audio,
) -> Result<()> {
    let comparison = wav::compare(expected, actual);
    if comparison.exact() {
        return Ok(());
    }
    let directory = context.run_directory.join(scenario);
    for (suffix, audio) in [("expected", expected), ("actual", actual)] {
        wav::write(
            &directory.join(format!("{}-{stage}.{suffix}.wav", variant.name())),
            audio,
        )?;
    }
    Err(format!("{stage}: {}", comparison.describe()).into())
}

/// The frames where two renders of the same length differ, as an inclusive range.
pub fn difference(a: &Audio, b: &Audio) -> Option<(usize, usize)> {
    let differs = |index: &usize| a.frames[*index] != b.frames[*index];
    let length = a.frames.len().min(b.frames.len());
    let first = (0..length).find(differs)?;
    let last = (0..length).rev().find(differs)?;
    Some((first, last))
}

/// Fail unless the last `frames` frames are silent, so a later render in the same instance
/// starts from a quiet graph.
pub fn expect_silent_tail(audio: &Audio, frames: usize, stage: &str) -> Result<()> {
    let start = audio.frames.len().saturating_sub(frames);
    match audio.frames[start..]
        .iter()
        .position(|frame| *frame != [0.0; 2])
    {
        None => Ok(()),
        Some(offset) => Err(format!(
            "{stage}: the render is not silent at frame {} of its last {frames} frames",
            start + offset
        )
        .into()),
    }
}

#[derive(Debug, Serialize)]
pub struct VariantReport {
    pub variant: Variant,
    pub passed: bool,
    pub reference: Option<PathBuf>,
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
        reference: None,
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
    let Some(audio) = rendered.audio else {
        report.passed = true;
        return report;
    };
    report.reference = Some(reference.clone());
    let save_actual = |report: &mut VariantReport| {
        let path = directory.join(format!("{}.actual.wav", variant.name()));
        match wav::write(&path, &audio) {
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
        Ok(expected) => wav::compare(&expected, &audio),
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

#[cfg(test)]
mod tests {
    use super::*;

    fn audio(frames: &[wav::Frame]) -> Audio {
        Audio {
            rate: 48_000,
            frames: frames.to_vec(),
        }
    }

    #[test]
    fn variant_and_reference_names_carry_the_case() {
        let mut variant = Variant {
            rate: 48_000,
            buffer: 512,
            partition: Partition::Uneven,
            case: "",
            seed: 1,
            frames: 10,
        };
        assert_eq!(variant.name(), "48000hz-512-uneven");
        assert_eq!(variant.reference_name(), "48000hz-512.wav");
        variant.case = "lateness";
        assert_eq!(variant.name(), "lateness-48000hz-512-uneven");
        assert_eq!(variant.reference_name(), "lateness-48000hz-512.wav");
    }

    #[test]
    fn difference_spans_the_first_and_last_differing_frames() {
        let a = audio(&[[0.0; 2], [1.0; 2], [0.0; 2], [0.5; 2], [0.0; 2]]);
        let mut b = a.clone();
        assert_eq!(difference(&a, &b), None);
        b.frames[1] = [1.0, 0.0];
        b.frames[3] = [0.0; 2];
        assert_eq!(difference(&a, &b), Some((1, 3)));
    }

    #[test]
    fn a_silent_tail_is_required_exactly() {
        let quiet = audio(&[[1.0; 2], [0.0; 2], [0.0; 2]]);
        assert!(expect_silent_tail(&quiet, 2, "stage").is_ok());
        let error = expect_silent_tail(&quiet, 3, "stage")
            .unwrap_err()
            .to_string();
        assert!(error.contains("frame 0"), "{error}");
    }
}
