//! T14 phase 4: audio import and waveform peaks, run on background threads only.
//!
//! Import decodes WAV, AIFF, FLAC and MP3 with symphonia, converts the rate with rubato when it
//! differs from the device rate, and writes a WAV at the project's bit depth (R27, R28). The
//! file appears under its final name only once it is complete. Peaks are per-channel minimum
//! and maximum values at a few block sizes, rebuildable from the media (R29).

use clef_model::project::BitDepth;
use std::{
    fs::File,
    io::{BufReader, BufWriter, Read, Write},
    path::{Path, PathBuf},
    sync::atomic::{AtomicBool, AtomicU64, Ordering},
};

/// Why a file was not imported (U8); `reason` is the text the refused-files call-out shows.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Refusal {
    TooManyChannels,
    Unsupported,
    Unreadable,
    DiskFull,
    Cancelled,
}

impl Refusal {
    pub fn reason(&self) -> &'static str {
        match self {
            Self::TooManyChannels => "More than two channels",
            Self::Unsupported => "Unsupported format",
            Self::Unreadable => "Could not read the file",
            Self::DiskFull => "Not enough disk space",
            Self::Cancelled => "Import cancelled",
        }
    }

    fn write(error: std::io::Error) -> Self {
        if error.raw_os_error() == Some(28) || error.kind() == std::io::ErrorKind::StorageFull {
            Self::DiskFull
        } else {
            Self::Unreadable
        }
    }
}

/// A finished import: the media's shape and its peaks.
#[derive(Debug)]
pub struct Imported {
    pub channels: u8,
    pub frames: u64,
    pub peaks: Peaks,
}

/// Decode `source` and write it to `destination` as a WAV at `rate` and `bits`. `progress`
/// receives per-mille steps; `cancel` stops the import between steps.
pub fn import(
    source: &Path,
    destination: &Path,
    rate: u32,
    bits: BitDepth,
    progress: &AtomicU64,
    cancel: &AtomicBool,
) -> Result<Imported, Refusal> {
    let (channels, source_rate, mut samples) = decode(source, cancel)?;
    progress.store(400, Ordering::Relaxed);
    if source_rate != rate {
        samples = convert(&samples, channels, source_rate, rate)?;
    }
    if cancel.load(Ordering::Acquire) {
        return Err(Refusal::Cancelled);
    }
    progress.store(700, Ordering::Relaxed);
    let frames = (samples.len() / channels) as u64;
    if frames == 0 {
        return Err(Refusal::Unreadable);
    }
    write_wav(destination, &samples, channels as u16, rate, bits)?;
    progress.store(900, Ordering::Relaxed);
    let peaks = Peaks::from_interleaved(&samples, channels);
    progress.store(1000, Ordering::Relaxed);
    Ok(Imported {
        channels: channels as u8,
        frames,
        peaks,
    })
}

/// Decode a whole file to interleaved samples: (channels, rate, samples).
fn decode(source: &Path, cancel: &AtomicBool) -> Result<(usize, u32, Vec<f32>), Refusal> {
    use symphonia::core::{
        codecs::audio::AudioDecoderOptions,
        errors::Error,
        formats::{FormatOptions, TrackType, probe::Hint},
        io::{MediaSourceStream, MediaSourceStreamOptions},
        meta::MetadataOptions,
    };
    let file = File::open(source).map_err(|_| Refusal::Unreadable)?;
    let stream = MediaSourceStream::new(Box::new(file), MediaSourceStreamOptions::default());
    let mut hint = Hint::new();
    if let Some(extension) = source.extension().and_then(|e| e.to_str()) {
        hint.with_extension(extension);
    }
    let mut format = symphonia::default::get_probe()
        .probe(
            &hint,
            stream,
            FormatOptions::default(),
            MetadataOptions::default(),
        )
        .map_err(|error| match error {
            Error::IoError(_) => Refusal::Unreadable,
            _ => Refusal::Unsupported,
        })?;
    let track = format
        .default_track(TrackType::Audio)
        .ok_or(Refusal::Unsupported)?;
    let id = track.id;
    let params = track
        .codec_params
        .as_ref()
        .and_then(|params| params.audio())
        .ok_or(Refusal::Unsupported)?
        .clone();
    let channels = params
        .channels
        .as_ref()
        .map_or(0, |channels| channels.count());
    if channels > 2 {
        return Err(Refusal::TooManyChannels);
    }
    let rate = params.sample_rate.ok_or(Refusal::Unsupported)?;
    let mut decoder = symphonia::default::get_codecs()
        .make_audio_decoder(&params, &AudioDecoderOptions::default())
        .map_err(|_| Refusal::Unsupported)?;
    let mut samples = Vec::new();
    let mut decoded_channels = channels;
    let mut buffer = Vec::new();
    loop {
        if cancel.load(Ordering::Acquire) {
            return Err(Refusal::Cancelled);
        }
        let packet = match format.next_packet() {
            Ok(Some(packet)) => packet,
            Ok(None) => break,
            Err(Error::ResetRequired) => break,
            Err(Error::IoError(error)) if error.kind() == std::io::ErrorKind::UnexpectedEof => {
                break;
            }
            Err(_) => return Err(Refusal::Unreadable),
        };
        if packet.track_id != id {
            continue;
        }
        let decoded = match decoder.decode(&packet) {
            Ok(decoded) => decoded,
            // A damaged packet is skipped, as players do.
            Err(Error::DecodeError(_)) => continue,
            Err(_) => return Err(Refusal::Unreadable),
        };
        decoded_channels = decoded.spec().channels().count();
        if decoded_channels > 2 {
            return Err(Refusal::TooManyChannels);
        }
        decoded.copy_to_vec_interleaved(&mut buffer);
        samples.extend_from_slice(&buffer);
    }
    if !(1..=2).contains(&decoded_channels) {
        return Err(Refusal::Unsupported);
    }
    Ok((decoded_channels, rate, samples))
}

/// Offline rate conversion of interleaved samples (rubato's synchronous FFT resampler).
fn convert(samples: &[f32], channels: usize, from: u32, to: u32) -> Result<Vec<f32>, Refusal> {
    use rubato::{Fft, FixedSync, Resampler, audioadapter_buffers::owned::InterleavedOwned};
    let frames = samples.len() / channels;
    let input = InterleavedOwned::new_from(samples.to_vec(), channels, frames)
        .map_err(|_| Refusal::Unreadable)?;
    let mut resampler =
        Fft::<f32>::new(from as usize, to as usize, 1024, channels, FixedSync::Both)
            .map_err(|_| Refusal::Unsupported)?;
    let output = resampler
        .process_all(&input, frames, None)
        .map_err(|_| Refusal::Unreadable)?;
    Ok(output.take_data())
}

/// Write a WAV through a hidden temporary sibling, renamed into place once complete.
pub fn write_wav(
    destination: &Path,
    samples: &[f32],
    channels: u16,
    rate: u32,
    bits: BitDepth,
) -> Result<(), Refusal> {
    write_wav_stream(
        destination,
        samples.iter().copied().map(Ok),
        channels,
        rate,
        bits,
    )
}

pub(crate) fn write_wav_stream(
    destination: &Path,
    samples: impl Iterator<Item = Result<f32, Refusal>>,
    channels: u16,
    rate: u32,
    bits: BitDepth,
) -> Result<(), Refusal> {
    let temporary = hidden_sibling(destination, "import");
    let result = (|| {
        let (bits_per_sample, sample_format) = match bits {
            BitDepth::Int16 => (16, hound::SampleFormat::Int),
            BitDepth::Int24 => (24, hound::SampleFormat::Int),
            BitDepth::Float32 => (32, hound::SampleFormat::Float),
        };
        let spec = hound::WavSpec {
            channels,
            sample_rate: rate,
            bits_per_sample,
            sample_format,
        };
        let mut writer = hound::WavWriter::create(&temporary, spec).map_err(hound_refusal)?;
        let scale = ((1_i64 << (bits_per_sample - 1)) - 1) as f32;
        for sample in samples {
            let sample = sample?;
            let sample = if sample.is_finite() { sample } else { 0.0 };
            if sample_format == hound::SampleFormat::Float {
                writer.write_sample(sample).map_err(hound_refusal)?;
            } else {
                writer
                    .write_sample((sample.clamp(-1.0, 1.0) * scale).round() as i32)
                    .map_err(hound_refusal)?;
            }
        }
        writer.finalize().map_err(hound_refusal)?;
        File::open(&temporary)
            .and_then(|file| file.sync_all())
            .map_err(Refusal::write)?;
        if destination.exists() {
            return Err(Refusal::Unreadable);
        }
        std::fs::rename(&temporary, destination).map_err(Refusal::write)
    })();
    if result.is_err() {
        let _ = std::fs::remove_file(&temporary);
    }
    result
}

/// Write `bytes` to `destination` through a hidden temporary sibling renamed into place.
pub fn write_bytes(destination: &Path, bytes: &[u8]) -> std::io::Result<()> {
    let temporary = hidden_sibling(destination, "write");
    let result = (|| {
        let mut file = File::create(&temporary)?;
        file.write_all(bytes)?;
        file.sync_all()?;
        std::fs::rename(&temporary, destination)
    })();
    if result.is_err() {
        let _ = std::fs::remove_file(&temporary);
    }
    result
}

fn hound_refusal(error: hound::Error) -> Refusal {
    match error {
        hound::Error::IoError(error) => Refusal::write(error),
        _ => Refusal::Unreadable,
    }
}

fn hidden_sibling(path: &Path, label: &str) -> PathBuf {
    let nonce = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |time| time.as_nanos());
    path.with_file_name(format!(".clef-{label}-{}-{nonce}.tmp", std::process::id()))
}

/// Block sizes of the peak levels, finest first.
pub const PEAK_BLOCKS: [u32; 3] = [256, 4096, 65_536];
const PEAKS_MAGIC: &[u8; 8] = b"CLEFPK01";

/// Per-channel (min, max) of every block at each level (R29).
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Peaks {
    pub channels: u8,
    pub frames: u64,
    /// `levels[l][block * channels + channel]` for block size `PEAK_BLOCKS[l]`.
    pub levels: Vec<Vec<[f32; 2]>>,
}

impl Peaks {
    pub fn from_interleaved(samples: &[f32], channels: usize) -> Self {
        let frames = samples.len() / channels.max(1);
        let levels = PEAK_BLOCKS
            .iter()
            .map(|&block| {
                let block = block as usize;
                let mut level = Vec::with_capacity(frames.div_ceil(block) * channels);
                for chunk in samples.chunks(block * channels) {
                    for channel in 0..channels {
                        let (mut low, mut high) = (0.0_f32, 0.0_f32);
                        for sample in chunk.iter().skip(channel).step_by(channels) {
                            low = low.min(*sample);
                            high = high.max(*sample);
                        }
                        level.push([low, high]);
                    }
                }
                level
            })
            .collect();
        Self {
            channels: channels as u8,
            frames: frames as u64,
            levels,
        }
    }

    /// Build the peaks of a WAV in the package (a missing or stale cache, R29).
    pub fn build(media: &Path, cancel: &AtomicBool) -> Option<Self> {
        let mut reader = hound::WavReader::open(media).ok()?;
        let spec = reader.spec();
        let channels = usize::from(spec.channels);
        let samples: Vec<f32> = if spec.sample_format == hound::SampleFormat::Float {
            reader.samples::<f32>().map_while(|s| s.ok()).collect()
        } else {
            let scale = 1.0 / (1_i64 << (spec.bits_per_sample - 1)) as f32;
            reader
                .samples::<i32>()
                .map_while(|s| s.ok())
                .map(|s| s as f32 * scale)
                .collect()
        };
        (!cancel.load(Ordering::Acquire)).then(|| Self::from_interleaved(&samples, channels))
    }

    /// Store the peaks with the signature of the media they were built from.
    pub fn write(&self, path: &Path, signature: u64) -> std::io::Result<()> {
        let temporary = hidden_sibling(path, "peaks");
        let result = (|| {
            let mut out = BufWriter::new(File::create(&temporary)?);
            out.write_all(PEAKS_MAGIC)?;
            out.write_all(&signature.to_le_bytes())?;
            out.write_all(&[self.channels])?;
            out.write_all(&self.frames.to_le_bytes())?;
            for level in &self.levels {
                out.write_all(&(level.len() as u64).to_le_bytes())?;
                for [low, high] in level {
                    out.write_all(&low.to_le_bytes())?;
                    out.write_all(&high.to_le_bytes())?;
                }
            }
            out.into_inner()?.sync_all()?;
            std::fs::rename(&temporary, path)
        })();
        if result.is_err() {
            let _ = std::fs::remove_file(&temporary);
        }
        result
    }

    /// Read stored peaks; `None` when absent, damaged or built from other media (stale).
    pub fn read(path: &Path, signature: u64) -> Option<Self> {
        let mut input = BufReader::new(File::open(path).ok()?);
        let mut magic = [0; 8];
        input.read_exact(&mut magic).ok()?;
        if &magic != PEAKS_MAGIC {
            return None;
        }
        let mut word = [0; 8];
        input.read_exact(&mut word).ok()?;
        if u64::from_le_bytes(word) != signature {
            return None;
        }
        let mut channels = [0];
        input.read_exact(&mut channels).ok()?;
        input.read_exact(&mut word).ok()?;
        let frames = u64::from_le_bytes(word);
        let mut levels = Vec::with_capacity(PEAK_BLOCKS.len());
        for block in PEAK_BLOCKS {
            input.read_exact(&mut word).ok()?;
            let len = u64::from_le_bytes(word) as usize;
            if len != frames.div_ceil(u64::from(block)) as usize * usize::from(channels[0]) {
                return None;
            }
            let mut level = Vec::with_capacity(len);
            let mut pair = [0; 8];
            for _ in 0..len {
                input.read_exact(&mut pair).ok()?;
                level.push([
                    f32::from_le_bytes(pair[..4].try_into().ok()?),
                    f32::from_le_bytes(pair[4..].try_into().ok()?),
                ]);
            }
            levels.push(level);
        }
        Some(Self {
            channels: channels[0],
            frames,
            levels,
        })
    }
}

/// A cheap identity of a media file's content: its length and modification time.
pub fn signature(media: &Path) -> Option<u64> {
    let metadata = std::fs::metadata(media).ok()?;
    let modified = metadata
        .modified()
        .ok()?
        .duration_since(std::time::UNIX_EPOCH)
        .ok()?
        .as_nanos() as u64;
    Some(metadata.len().rotate_left(32) ^ modified)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tone(path: &Path, rate: u32, channels: u16, frames: usize, bits: u16) {
        let spec = hound::WavSpec {
            channels,
            sample_rate: rate,
            bits_per_sample: bits,
            sample_format: hound::SampleFormat::Int,
        };
        let mut writer = hound::WavWriter::create(path, spec).unwrap();
        for index in 0..frames {
            let value = (index as f32 * 440.0 * std::f32::consts::TAU / rate as f32).sin() * 0.5;
            for _ in 0..channels {
                writer
                    .write_sample((value * ((1 << (bits - 1)) - 1) as f32) as i32)
                    .unwrap();
            }
        }
        writer.finalize().unwrap();
    }

    #[test]
    fn import_converts_the_rate_and_writes_the_project_bit_depth() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-import").unwrap();
        let source = directory.0.join("Source.wav");
        tone(&source, 44_100, 2, 44_100, 16);
        let destination = directory.0.join("Imported.wav");
        let (progress, cancel) = (AtomicU64::new(0), AtomicBool::new(false));
        let imported = import(
            &source,
            &destination,
            48_000,
            BitDepth::Int24,
            &progress,
            &cancel,
        )
        .unwrap();
        assert_eq!(imported.channels, 2);
        assert!(
            (47_900..=48_100).contains(&imported.frames),
            "{}",
            imported.frames
        );
        assert_eq!(progress.load(Ordering::Relaxed), 1000);
        let reader = hound::WavReader::open(&destination).unwrap();
        assert_eq!(reader.spec().sample_rate, 48_000);
        assert_eq!(reader.spec().bits_per_sample, 24);
        assert_eq!(u64::from(reader.duration()), imported.frames);
        let peak = imported.peaks.levels[2]
            .iter()
            .fold(0.0_f32, |peak, [low, high]| peak.max(-low).max(*high));
        assert!((0.45..=0.55).contains(&peak), "{peak}");
        // No temporary file is left beside the published one.
        assert_eq!(std::fs::read_dir(&directory.0).unwrap().count(), 2);
    }

    #[test]
    fn refusals_name_their_reason_and_publish_nothing() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-refuse").unwrap();
        let (progress, cancel) = (AtomicU64::new(0), AtomicBool::new(false));
        let text = directory.0.join("Notes.wav");
        std::fs::write(&text, b"not audio at all").unwrap();
        let destination = directory.0.join("Out.wav");
        let refusal = import(
            &text,
            &destination,
            48_000,
            BitDepth::Int24,
            &progress,
            &cancel,
        );
        assert_eq!(refusal.unwrap_err(), Refusal::Unsupported);
        let surround = directory.0.join("Surround.wav");
        tone(&surround, 48_000, 6, 480, 16);
        let refusal = import(
            &surround,
            &destination,
            48_000,
            BitDepth::Int24,
            &progress,
            &cancel,
        );
        assert_eq!(refusal.unwrap_err().reason(), "More than two channels");
        let missing = directory.0.join("Missing.flac");
        let refusal = import(
            &missing,
            &destination,
            48_000,
            BitDepth::Int24,
            &progress,
            &cancel,
        );
        assert_eq!(refusal.unwrap_err(), Refusal::Unreadable);
        assert!(!destination.exists());
    }

    #[test]
    fn aiff_flac_and_mp3_fixtures_decode_like_the_wav() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-formats").unwrap();
        let source = directory.0.join("Source.wav");
        tone(&source, 48_000, 1, 48_000, 16);
        let (progress, cancel) = (AtomicU64::new(0), AtomicBool::new(false));
        for (name, args) in [
            ("Source.aif", ["-f", "AIFF", "-d", "BEI16"]),
            ("Source.flac", ["-f", "flac", "-d", "flac"]),
        ] {
            let encoded = directory.0.join(name);
            let made = std::process::Command::new("/usr/bin/afconvert")
                .args(args)
                .arg(&source)
                .arg(&encoded)
                .status()
                .is_ok_and(|status| status.success());
            if !made {
                eprintln!("afconvert unavailable for {name}; skipped");
                continue;
            }
            let destination = directory.0.join(format!("{name}.wav"));
            let imported = import(
                &encoded,
                &destination,
                48_000,
                BitDepth::Float32,
                &progress,
                &cancel,
            )
            .unwrap_or_else(|refusal| panic!("{name}: {refusal:?}"));
            assert_eq!((imported.channels, imported.frames), (1, 48_000), "{name}");
        }
        // MP3 through LAME when it is installed (macOS has no MP3 encoder of its own).
        let lame = ["/opt/homebrew/bin/lame", "/usr/local/bin/lame"]
            .into_iter()
            .find(|path| Path::new(path).exists());
        let Some(lame) = lame else {
            eprintln!("lame unavailable; MP3 skipped");
            return;
        };
        let encoded = directory.0.join("Source.mp3");
        let made = std::process::Command::new(lame)
            .args(["--quiet", "-b", "192"])
            .arg(&source)
            .arg(&encoded)
            .status()
            .is_ok_and(|status| status.success());
        assert!(made, "lame encodes the fixture");
        let destination = directory.0.join("Source.mp3.wav");
        let imported = import(
            &encoded,
            &destination,
            48_000,
            BitDepth::Int24,
            &progress,
            &cancel,
        )
        .unwrap_or_else(|refusal| panic!("mp3: {refusal:?}"));
        assert_eq!(imported.channels, 1);
        // Gapless decoding trims the encoder delay; allow one MP3 frame of padding.
        assert!(
            imported.frames.abs_diff(48_000) <= 1152,
            "mp3 frames {}",
            imported.frames
        );
    }

    #[test]
    fn peaks_round_trip_and_a_stale_signature_is_rejected() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-peaks").unwrap();
        let media = directory.0.join("Take.wav");
        tone(&media, 48_000, 1, 70_000, 24);
        let peaks = Peaks::build(&media, &AtomicBool::new(false)).unwrap();
        assert_eq!(peaks.levels[0].len(), 70_000usize.div_ceil(256));
        let stored = directory.0.join("Take.peaks");
        let signature = signature(&media).unwrap();
        peaks.write(&stored, signature).unwrap();
        assert_eq!(Peaks::read(&stored, signature).unwrap(), peaks);
        assert!(Peaks::read(&stored, signature ^ 1).is_none());
    }
}
