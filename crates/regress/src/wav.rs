//! Reference WAV files and their comparison.
//!
//! Rendered audio is stored as 32-bit float stereo so a reference holds the engine's samples
//! bit for bit. A comparison reports the format, frame count, onset and tail of both sides
//! and, on a mismatch, the first differing sample with its neighbouring frames.
use serde::Serialize;
use std::path::Path;

pub type Frame = [f32; 2];
pub type Result<T> = clef_model::Result<T>;

/// Frames printed on each side of the first mismatch.
const CONTEXT: usize = 4;

#[derive(Clone, Debug, PartialEq)]
pub struct Audio {
    pub rate: u32,
    pub frames: Vec<Frame>,
}

pub fn write(path: &Path, audio: &Audio) -> Result<()> {
    let spec = hound::WavSpec {
        channels: 2,
        sample_rate: audio.rate,
        bits_per_sample: 32,
        sample_format: hound::SampleFormat::Float,
    };
    let mut writer = hound::WavWriter::create(path, spec)?;
    for frame in &audio.frames {
        writer.write_sample(frame[0])?;
        writer.write_sample(frame[1])?;
    }
    writer.finalize()?;
    Ok(())
}

/// Read a stereo 32-bit float WAV written by [`write`]. Any other format is an error, so a
/// reference cannot silently change resolution.
pub fn read(path: &Path) -> Result<Audio> {
    let mut reader = hound::WavReader::open(path)?;
    let spec = reader.spec();
    if spec.channels != 2
        || spec.bits_per_sample != 32
        || spec.sample_format != hound::SampleFormat::Float
    {
        return Err(format!(
            "{}: expected stereo 32-bit float, found {} channels, {} bits, {:?}",
            path.display(),
            spec.channels,
            spec.bits_per_sample,
            spec.sample_format
        )
        .into());
    }
    let samples = reader
        .samples::<f32>()
        .collect::<std::result::Result<Vec<_>, _>>()?;
    Ok(Audio {
        rate: spec.sample_rate,
        frames: samples.chunks_exact(2).map(|s| [s[0], s[1]]).collect(),
    })
}

/// Write a stereo 24-bit integer WAV, the format synthetic media is imported from.
pub fn write_pcm24(path: &Path, rate: u32, frames: &[[i32; 2]]) -> Result<()> {
    let spec = hound::WavSpec {
        channels: 2,
        sample_rate: rate,
        bits_per_sample: 24,
        sample_format: hound::SampleFormat::Int,
    };
    let mut writer = hound::WavWriter::create(path, spec)?;
    for frame in frames {
        writer.write_sample(frame[0])?;
        writer.write_sample(frame[1])?;
    }
    writer.finalize()?;
    Ok(())
}

/// The first and last frame holding a nonzero sample.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
pub struct Extent {
    pub onset: Option<usize>,
    pub tail: Option<usize>,
}

impl Extent {
    pub fn of(frames: &[Frame]) -> Self {
        let audible = |frame: &Frame| frame.iter().any(|&sample| sample != 0.0);
        Self {
            onset: frames.iter().position(audible),
            tail: frames.iter().rposition(audible),
        }
    }
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct Neighbour {
    pub frame: usize,
    pub expected: Option<Frame>,
    pub actual: Option<Frame>,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct Mismatch {
    pub frame: usize,
    pub channel: usize,
    pub expected: f32,
    pub actual: f32,
    pub neighbours: Vec<Neighbour>,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct Comparison {
    pub expected_rate: u32,
    pub actual_rate: u32,
    pub expected_frames: usize,
    pub actual_frames: usize,
    pub expected_extent: Extent,
    pub actual_extent: Extent,
    /// Samples that differ, over the frames both sides have.
    pub differing_samples: usize,
    pub peak_difference: f32,
    pub first_mismatch: Option<Mismatch>,
}

impl Comparison {
    /// Exact equality: same rate, same length and every sample bit-identical. A floating-point
    /// tolerance would need a justified numeric bound recorded before a reference is accepted;
    /// the deterministic fixtures need none.
    pub fn exact(&self) -> bool {
        self.expected_rate == self.actual_rate
            && self.expected_frames == self.actual_frames
            && self.differing_samples == 0
    }

    /// A one-paragraph explanation of a failed comparison.
    pub fn describe(&self) -> String {
        let mut lines = Vec::new();
        if self.expected_rate != self.actual_rate {
            lines.push(format!(
                "rate {} Hz, expected {} Hz",
                self.actual_rate, self.expected_rate
            ));
        }
        if self.expected_frames != self.actual_frames {
            lines.push(format!(
                "{} frames, expected {}",
                self.actual_frames, self.expected_frames
            ));
        }
        if self.expected_extent != self.actual_extent {
            lines.push(format!(
                "onset/tail {:?}/{:?}, expected {:?}/{:?}",
                self.actual_extent.onset,
                self.actual_extent.tail,
                self.expected_extent.onset,
                self.expected_extent.tail
            ));
        }
        if let Some(mismatch) = &self.first_mismatch {
            lines.push(format!(
                "{} samples differ (peak {:e}); first at frame {} channel {}: {:e}, expected {:e}",
                self.differing_samples,
                self.peak_difference,
                mismatch.frame,
                mismatch.channel,
                mismatch.actual,
                mismatch.expected
            ));
            for neighbour in &mismatch.neighbours {
                lines.push(format!(
                    "  frame {}: actual {:?}, expected {:?}",
                    neighbour.frame, neighbour.actual, neighbour.expected
                ));
            }
        }
        lines.join("\n")
    }
}

pub fn compare(expected: &Audio, actual: &Audio) -> Comparison {
    let common = expected.frames.len().min(actual.frames.len());
    let mut differing_samples = 0;
    let mut peak_difference = 0.0f32;
    let mut first = None;
    for frame in 0..common {
        for channel in 0..2 {
            let (e, a) = (
                expected.frames[frame][channel],
                actual.frames[frame][channel],
            );
            if e.to_bits() != a.to_bits() {
                differing_samples += 1;
                peak_difference = peak_difference.max((e - a).abs());
                first.get_or_insert((frame, channel, e, a));
            }
        }
    }
    // A length difference is a mismatch at the first frame one side lacks.
    if first.is_none() && expected.frames.len() != actual.frames.len() {
        let at = |frames: &[Frame]| frames.get(common).map_or(f32::NAN, |f| f[0]);
        first = Some((common, 0, at(&expected.frames), at(&actual.frames)));
    }
    let first_mismatch = first.map(|(frame, channel, expected_sample, actual_sample)| {
        let from = frame.saturating_sub(CONTEXT);
        Mismatch {
            frame,
            channel,
            expected: expected_sample,
            actual: actual_sample,
            neighbours: (from..=frame + CONTEXT)
                .filter(|&index| {
                    index < expected.frames.len().max(actual.frames.len()) && index != frame
                })
                .map(|index| Neighbour {
                    frame: index,
                    expected: expected.frames.get(index).copied(),
                    actual: actual.frames.get(index).copied(),
                })
                .collect(),
        }
    });
    Comparison {
        expected_rate: expected.rate,
        actual_rate: actual.rate,
        expected_frames: expected.frames.len(),
        actual_frames: actual.frames.len(),
        expected_extent: Extent::of(&expected.frames),
        actual_extent: Extent::of(&actual.frames),
        differing_samples,
        peak_difference,
        first_mismatch,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn audio(frames: Vec<Frame>) -> Audio {
        Audio {
            rate: 48_000,
            frames,
        }
    }

    #[test]
    fn identical_audio_is_exact_and_reports_its_extent() {
        let a = audio(vec![
            [0.0; 2],
            [0.25, -0.25],
            [0.0; 2],
            [0.0, 1e-9],
            [0.0; 2],
        ]);
        let comparison = compare(&a, &a.clone());
        assert!(comparison.exact());
        assert_eq!(
            comparison.actual_extent,
            Extent {
                onset: Some(1),
                tail: Some(3)
            }
        );
        assert_eq!(comparison.first_mismatch, None);
    }

    #[test]
    fn a_one_frame_shift_reports_the_first_mismatch_with_neighbours() {
        let mut frames = vec![[0.0; 2]; 16];
        frames[8] = [0.5, 0.5];
        let expected = audio(frames.clone());
        frames.rotate_right(1);
        let comparison = compare(&expected, &audio(frames));
        assert!(!comparison.exact());
        let mismatch = comparison.first_mismatch.as_ref().unwrap();
        assert_eq!((mismatch.frame, mismatch.channel), (8, 0));
        assert_eq!((mismatch.expected, mismatch.actual), (0.5, 0.0));
        assert_eq!(mismatch.neighbours.len(), 8);
        assert_eq!(comparison.differing_samples, 4);
        assert!(comparison.describe().contains("onset/tail Some(9)/Some(9)"));
    }

    #[test]
    fn polarity_gain_length_and_rate_differences_all_fail() {
        let expected = audio(vec![[0.5, -0.5]; 4]);
        let inverted = audio(vec![[-0.5, 0.5]; 4]);
        assert_eq!(compare(&expected, &inverted).differing_samples, 8);
        let quieter = audio(vec![[0.5, -0.499_999_97]; 4]);
        assert!(!compare(&expected, &quieter).exact());
        let shorter = audio(vec![[0.5, -0.5]; 3]);
        let comparison = compare(&expected, &shorter);
        assert!(!comparison.exact());
        assert_eq!(comparison.first_mismatch.unwrap().frame, 3);
        let resampled = Audio {
            rate: 44_100,
            ..expected.clone()
        };
        assert!(!compare(&expected, &resampled).exact());
    }

    #[test]
    fn float_wav_round_trips_bit_for_bit() {
        let directory = std::env::temp_dir().join(format!("clef-t20-wav-{}", std::process::id()));
        std::fs::create_dir_all(&directory).unwrap();
        let path = directory.join("round-trip.wav");
        let original = audio(vec![[f32::MIN_POSITIVE, -0.0], [0.1, -1.5], [1e-30, 0.333]]);
        write(&path, &original).unwrap();
        let read_back = read(&path).unwrap();
        std::fs::remove_dir_all(&directory).unwrap();
        assert!(compare(&original, &read_back).exact());
        assert_eq!(read_back.frames[0][1].to_bits(), (-0.0f32).to_bits());
    }
}
