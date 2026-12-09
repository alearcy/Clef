//! T14 phase 6: the audio take writer (R18–R24, R20a, R8).
//!
//! One background thread per take reads the input history and writes one WAV per armed
//! audio track. Each input frame is placed at the song position that was being heard when it
//! was captured (`h + offset`, R21). Frames before the record window (the count-in), outside
//! the punch range (R20), or after the stop are not written. Loop recording keeps one
//! continuous file and reports each pass as its own segment (R20a). A write error, a full disk
//! or an overrun ends the take with what was written (R23, R24). Files are written under a
//! hidden temporary name beside a sidecar that names the track and start, so a crash leaves
//! something to recover (R8); finishing renames the file into place and removes the sidecar.

use crate::{input::History, recording::Projection};
use clef_model::project::{BitDepth, ChannelFormat};
use serde::{Deserialize, Serialize};
use std::{
    io::BufWriter,
    path::{Path, PathBuf},
    sync::{
        Arc, Mutex,
        atomic::{AtomicBool, AtomicU64, Ordering},
    },
};

const CHUNK: usize = 1024;
/// Frames per live peak of the recording region (D106).
pub const LIVE_BLOCK: u64 = 256;

/// D106: the incoming waveform of each recording track's current pass: its first song frame and
/// one (min, max) per `LIVE_BLOCK` frames. Shared with the UI; the writer holds the lock only
/// to append a block.
#[derive(Clone, Default)]
pub struct LivePeaks(pub Arc<Mutex<LiveTracks>>);

/// Per track: the first song frame of the current pass and its (min, max) blocks.
pub type LiveTracks = std::collections::HashMap<u64, (u64, Vec<[f32; 2]>)>;

impl PartialEq for LivePeaks {
    fn eq(&self, other: &Self) -> bool {
        Arc::ptr_eq(&self.0, &other.0)
    }
}
impl Eq for LivePeaks {}
impl std::fmt::Debug for LivePeaks {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("LivePeaks")
    }
}

/// One armed track of a take.
#[derive(Clone, Debug)]
pub struct TakeTrack {
    pub id: u64,
    pub channel: usize,
    pub format: ChannelFormat,
    /// Final file name in `Audio/` (R7: "<track name> NN.wav").
    pub file: String,
}

/// What the sidecar of an unfinished recording records (R8).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Sidecar {
    pub track: u64,
    pub file: String,
    pub channels: u8,
    pub rate: u32,
    /// Song frame of the first recorded frame.
    pub start: u64,
}

/// A stretch of the file that plays from `song` onwards (one per loop pass).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Segment {
    pub pass: u64,
    pub song: u64,
    pub offset: u64,
    pub frames: u64,
}

/// A finished track of a take.
#[derive(Clone, Debug)]
pub struct Recorded {
    pub track: u64,
    pub file: String,
    pub channels: u8,
    pub frames: u64,
    pub segments: Vec<Segment>,
}

/// Why a take ended early; the parts written so far are kept (R23).
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Stopped {
    DiskFull,
    WriteFailed(String),
    /// The writer fell behind the input history (R24).
    Overrun,
}

impl Stopped {
    pub fn reason(&self) -> String {
        match self {
            Self::DiskFull => "The disk is full.".into(),
            Self::WriteFailed(error) => format!("The recording could not be written: {error}"),
            Self::Overrun => "The disk could not keep up with the recording.".into(),
        }
    }
}

pub struct Outcome {
    pub tracks: Vec<Recorded>,
    pub stopped: Option<Stopped>,
}

/// Inputs the writer polls: the record window, the stop position and the punch range.
pub trait Clock: Send + 'static {
    fn window(&self) -> Option<Projection>;
    /// The rendered position where the take stopped, `u64::MAX` while it runs.
    fn end(&self) -> u64;
    /// Heard render position committed by completed output callbacks. The writer must
    /// not consume newer input before Stop has had a chance to establish its boundary.
    fn position(&self) -> u64;
}

pub struct Take {
    thread: Option<std::thread::JoinHandle<Outcome>>,
    /// Set by the writer when the take must stop early.
    pub failed: Arc<AtomicBool>,
    pub cancel: Arc<AtomicBool>,
    pub written: Arc<AtomicU64>,
    /// The first song frame written, once known (for the live recording region).
    pub first: Arc<Mutex<Option<u64>>>,
    pub live: LivePeaks,
}

impl Take {
    #[allow(clippy::too_many_arguments)]
    pub fn start(
        folder: &Path,
        tracks: Vec<TakeTrack>,
        history: Arc<History>,
        offset: i64,
        rate: u32,
        bits: BitDepth,
        punch: Option<[u64; 2]>,
        clock: impl Clock,
    ) -> crate::protocol::Result<Self> {
        let failed = Arc::new(AtomicBool::new(false));
        let cancel = Arc::new(AtomicBool::new(false));
        let written = Arc::new(AtomicU64::new(0));
        let first = Arc::new(Mutex::new(None));
        let live = LivePeaks::default();
        let writer = Writer {
            live: live.clone(),
            folder: folder.to_owned(),
            tracks,
            history,
            offset,
            rate,
            bits,
            punch,
            failed: failed.clone(),
            cancel: cancel.clone(),
            written: written.clone(),
            first: first.clone(),
        };
        let thread = std::thread::Builder::new()
            .name("clef-take".into())
            .spawn(move || writer.run(clock))?;
        Ok(Self {
            thread: Some(thread),
            failed,
            cancel,
            written,
            first,
            live,
        })
    }

    pub fn is_finished(&self) -> bool {
        self.thread
            .as_ref()
            .is_none_or(|thread| thread.is_finished())
    }

    /// Wait for the writer; it finishes once the stop position is written.
    pub fn finish(mut self) -> Outcome {
        self.thread
            .take()
            .and_then(|thread| thread.join().ok())
            .unwrap_or(Outcome {
                tracks: Vec::new(),
                stopped: Some(Stopped::WriteFailed("the recording thread failed".into())),
            })
    }
}

impl Drop for Take {
    fn drop(&mut self) {
        self.cancel.store(true, Ordering::Release);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

struct Open {
    track: TakeTrack,
    temporary: PathBuf,
    sidecar: PathBuf,
    writer: Option<hound::WavWriter<BufWriter<std::fs::File>>>,
    frames: u64,
    segments: Vec<Segment>,
    /// The live peak being accumulated, and frames in it.
    peak: [f32; 2],
    peak_frames: u64,
}

struct Writer {
    live: LivePeaks,
    folder: PathBuf,
    tracks: Vec<TakeTrack>,
    history: Arc<History>,
    offset: i64,
    rate: u32,
    bits: BitDepth,
    punch: Option<[u64; 2]>,
    failed: Arc<AtomicBool>,
    cancel: Arc<AtomicBool>,
    written: Arc<AtomicU64>,
    first: Arc<Mutex<Option<u64>>>,
}

pub fn spec(channels: u16, rate: u32, bits: BitDepth) -> hound::WavSpec {
    let (bits_per_sample, sample_format) = match bits {
        BitDepth::Int16 => (16, hound::SampleFormat::Int),
        BitDepth::Int24 => (24, hound::SampleFormat::Int),
        BitDepth::Float32 => (32, hound::SampleFormat::Float),
    };
    hound::WavSpec {
        channels,
        sample_rate: rate,
        bits_per_sample,
        sample_format,
    }
}

fn write_sample(
    writer: &mut hound::WavWriter<BufWriter<std::fs::File>>,
    sample: f32,
    bits: BitDepth,
) -> hound::Result<()> {
    let sample = if sample.is_finite() { sample } else { 0.0 };
    match bits {
        BitDepth::Float32 => writer.write_sample(sample),
        BitDepth::Int16 => writer.write_sample((sample.clamp(-1.0, 1.0) * 32_767.0).round() as i16),
        BitDepth::Int24 => {
            writer.write_sample((sample.clamp(-1.0, 1.0) * 8_388_607.0).round() as i32)
        }
    }
}

fn stopped(error: hound::Error) -> Stopped {
    match error {
        hound::Error::IoError(error)
            if error.raw_os_error() == Some(28)
                || error.kind() == std::io::ErrorKind::StorageFull =>
        {
            Stopped::DiskFull
        }
        error => Stopped::WriteFailed(error.to_string()),
    }
}

impl Writer {
    fn run(self, clock: impl Clock) -> Outcome {
        let mut open: Vec<Open> = Vec::new();
        let nonce = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map_or(0, |time| time.as_nanos());
        for track in &self.tracks {
            let stem = format!(".recording-{}-{nonce}", track.id);
            open.push(Open {
                track: track.clone(),
                temporary: self.folder.join(format!("{stem}.wav")),
                sidecar: self.folder.join(format!("{stem}.json")),
                writer: None,
                frames: 0,
                segments: Vec::new(),
                peak: [0.0; 2],
                peak_frames: 0,
            });
        }
        let mut cursor: Option<u64> = None;
        let mut stopped_early = None;
        let mut buffers: Vec<Vec<[f32; 2]>> = vec![vec![[0.0; 2]; CHUNK]; open.len()];
        'take: loop {
            if self.cancel.load(Ordering::Acquire) {
                break;
            }
            let Some(window) = clock.window() else {
                // Still counting in, or the transport has not started yet.
                if clock.end() != u64::MAX {
                    break;
                }
                std::thread::sleep(std::time::Duration::from_millis(2));
                continue;
            };
            // Read the committed position before Stop: a callback publishes its Stop
            // boundary before publishing a later completed position.
            let committed = clock.position();
            let end = clock.end();
            // The input frame heard at the record start.
            let start = (window.start as i64 - self.offset).max(0) as u64;
            let from = *cursor.get_or_insert(start);
            let written = self.history.written();
            let stop = if end == u64::MAX {
                u64::MAX
            } else {
                (end as i64 - self.offset).max(0) as u64
            };
            let committed = if committed == u64::MAX {
                u64::MAX
            } else {
                (committed as i128 - i128::from(self.offset)).clamp(0, i128::from(u64::MAX)) as u64
            };
            let available = written.min(stop).min(committed);
            if from >= stop {
                break;
            }
            if available <= from {
                std::thread::sleep(std::time::Duration::from_millis(2));
                continue;
            }
            let frames = ((available - from) as usize).min(CHUNK);
            for (file, buffer) in open.iter().zip(&mut buffers) {
                let stereo = file.track.format == ChannelFormat::Stereo;
                if !self
                    .history
                    .read(from, file.track.channel, stereo, &mut buffer[..frames])
                {
                    stopped_early = Some(Stopped::Overrun);
                    break 'take;
                }
            }
            for index in 0..frames {
                let rendered = (from + index as u64) as i64 + self.offset;
                let Some((pass, song)) = u64::try_from(rendered)
                    .ok()
                    .and_then(|at| window.position(at))
                else {
                    continue;
                };
                if self
                    .punch
                    .is_some_and(|[from, to]| song < from || song >= to)
                {
                    continue;
                }
                for (file, buffer) in open.iter_mut().zip(&buffers) {
                    if let Err(error) = self.write(file, pass, song, buffer[index]) {
                        stopped_early = Some(error);
                        break 'take;
                    }
                }
            }
            cursor = Some(from + frames as u64);
            self.written.fetch_add(frames as u64, Ordering::Relaxed);
        }
        if stopped_early.is_some() {
            self.failed.store(true, Ordering::Release);
        }
        let mut tracks = Vec::new();
        for file in open {
            match self.close(file) {
                Ok(Some(recorded)) => tracks.push(recorded),
                Ok(None) => {}
                Err(error) => {
                    stopped_early.get_or_insert(error);
                }
            }
        }
        Outcome {
            tracks,
            stopped: stopped_early,
        }
    }

    fn write(&self, file: &mut Open, pass: u64, song: u64, frame: [f32; 2]) -> Result<(), Stopped> {
        let channels = file.track.format.channels();
        if file.writer.is_none() {
            let sidecar = Sidecar {
                track: file.track.id,
                file: file.track.file.clone(),
                channels,
                rate: self.rate,
                start: song,
            };
            let json =
                serde_json::to_vec(&sidecar).map_err(|e| Stopped::WriteFailed(e.to_string()))?;
            std::fs::write(&file.sidecar, json).map_err(|error| stopped(error.into()))?;
            file.writer = Some(
                hound::WavWriter::create(
                    &file.temporary,
                    spec(u16::from(channels), self.rate, self.bits),
                )
                .map_err(stopped)?,
            );
            let mut first = self.first.lock().unwrap_or_else(|e| e.into_inner());
            first.get_or_insert(song);
        }
        let writer = file.writer.as_mut().expect("opened above");
        let samples = if channels == 2 {
            &frame[..]
        } else {
            &frame[..1]
        };
        for &sample in samples {
            write_sample(writer, sample, self.bits).map_err(stopped)?;
        }
        let new_pass = !matches!(file.segments.last(), Some(last) if last.pass == pass);
        match file.segments.last_mut() {
            Some(last) if last.pass == pass && last.song + last.frames == song => last.frames += 1,
            _ => file.segments.push(Segment {
                pass,
                song,
                offset: file.frames,
                frames: 1,
            }),
        }
        file.frames += 1;
        // D106: the live peaks follow the current pass.
        let mono = if channels == 2 {
            (frame[0] + frame[1]) * 0.5
        } else {
            frame[0]
        };
        if new_pass {
            file.peak = [0.0; 2];
            file.peak_frames = 0;
            self.live
                .0
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .insert(file.track.id, (song, Vec::new()));
        }
        file.peak = [file.peak[0].min(mono), file.peak[1].max(mono)];
        file.peak_frames += 1;
        if file.peak_frames == LIVE_BLOCK {
            if let Some((_, peaks)) = self
                .live
                .0
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .get_mut(&file.track.id)
            {
                peaks.push(file.peak);
            }
            file.peak = [0.0; 2];
            file.peak_frames = 0;
        }
        Ok(())
    }

    /// Finalize a track's file and move it into place; `None` when nothing was recorded.
    fn close(&self, mut file: Open) -> Result<Option<Recorded>, Stopped> {
        let Some(writer) = file.writer.take() else {
            return Ok(None);
        };
        writer.finalize().map_err(stopped)?;
        let destination = self.folder.join(&file.track.file);
        if destination.exists() {
            return Err(Stopped::WriteFailed(format!(
                "{} already exists",
                file.track.file
            )));
        }
        std::fs::rename(&file.temporary, &destination).map_err(|error| stopped(error.into()))?;
        let _ = std::fs::remove_file(&file.sidecar);
        Ok(Some(Recorded {
            track: file.track.id,
            file: file.track.file,
            channels: file.track.format.channels(),
            frames: file.frames,
            segments: file.segments,
        }))
    }
}

/// T14 R8: an interrupted recording found in `Audio/`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Interrupted {
    pub sidecar: PathBuf,
    pub temporary: PathBuf,
    pub info: Sidecar,
    /// Readable frames in the unfinished file.
    pub frames: u64,
}

/// The unfinished recordings in a package's `Audio/` folder.
pub fn interrupted(audio: &Path) -> Vec<Interrupted> {
    let Ok(entries) = std::fs::read_dir(audio) else {
        return Vec::new();
    };
    let mut found: Vec<_> = entries
        .flatten()
        .map(|entry| entry.path())
        .filter(|path| {
            path.extension().is_some_and(|e| e == "json")
                && path
                    .file_name()
                    .is_some_and(|name| name.to_string_lossy().starts_with(".recording-"))
        })
        .filter_map(|sidecar| {
            let info: Sidecar = serde_json::from_slice(&std::fs::read(&sidecar).ok()?).ok()?;
            let temporary = sidecar.with_extension("wav");
            let frames = data_frames(&temporary, info.channels).unwrap_or(0);
            Some(Interrupted {
                sidecar,
                temporary,
                info,
                frames,
            })
        })
        .collect();
    found.sort_by(|a, b| a.sidecar.cmp(&b.sidecar));
    found
}

/// Locate the `data` chunk of a WAV whose header sizes were never written.
fn data_chunk(bytes: &[u8]) -> Option<usize> {
    let mut at = 12;
    while at + 8 <= bytes.len() {
        let size = u32::from_le_bytes(bytes[at + 4..at + 8].try_into().ok()?) as usize;
        if &bytes[at..at + 4] == b"data" {
            return Some(at);
        }
        at = at.checked_add(8 + size + size % 2)?;
    }
    None
}

fn data_frames(path: &Path, channels: u8) -> Option<u64> {
    let bytes = std::fs::read(path).ok()?;
    let reader = hound::WavReader::new(std::io::Cursor::new(&bytes[..data_chunk(&bytes)? + 8]));
    let width = reader
        .map(|reader| u64::from(reader.spec().bits_per_sample / 8))
        .unwrap_or(3);
    let data = data_chunk(&bytes)? + 8;
    Some((bytes.len() - data) as u64 / (width * u64::from(channels.max(1))))
}

/// T14 R8 Recover: repair the unfinished file's header for its readable frames and move it to
/// its final name; returns the frames recovered.
pub fn recover(found: &Interrupted, folder: &Path) -> crate::protocol::Result<u64> {
    let mut bytes = std::fs::read(&found.temporary)?;
    let data = data_chunk(&bytes).ok_or("the interrupted recording has no audio data")?;
    let reader = hound::WavReader::new(std::io::Cursor::new(&bytes[..data + 8]))?;
    let frame =
        usize::from(reader.spec().bits_per_sample / 8) * usize::from(found.info.channels.max(1));
    let length = (bytes.len() - data - 8) / frame * frame;
    bytes.truncate(data + 8 + length);
    bytes[data + 4..data + 8].copy_from_slice(&(length as u32).to_le_bytes());
    let riff = (bytes.len() - 8) as u32;
    bytes[4..8].copy_from_slice(&riff.to_le_bytes());
    let destination = folder.join(&found.info.file);
    if destination.exists() {
        return Err(format!("{} already exists", found.info.file).into());
    }
    crate::media::write_bytes(&destination, &bytes)?;
    std::fs::remove_file(&found.temporary)?;
    std::fs::remove_file(&found.sidecar)?;
    Ok((length / frame) as u64)
}

/// T14 R8 Discard: delete the unfinished file and its sidecar.
pub fn discard(found: &Interrupted) -> std::io::Result<()> {
    let _ = std::fs::remove_file(&found.temporary);
    std::fs::remove_file(&found.sidecar)
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Fixed(Projection, u64);
    impl Clock for Fixed {
        fn window(&self) -> Option<Projection> {
            Some(self.0)
        }
        fn end(&self) -> u64 {
            self.1
        }
        fn position(&self) -> u64 {
            // Fixed-clock fixtures publish all their prepared history before the take starts.
            u64::MAX
        }
    }

    fn history(frames: usize) -> Arc<History> {
        let history = Arc::new(History::for_test(2, 48_000));
        let samples: Vec<f32> = (0..frames)
            .flat_map(|index| [index as f32 / 100_000.0, -(index as f32) / 100_000.0])
            .collect();
        history.write_for_test(&samples);
        history
    }

    fn read(path: &Path) -> Vec<f32> {
        hound::WavReader::open(path)
            .unwrap()
            .samples::<f32>()
            .map(Result::unwrap)
            .collect()
    }

    #[test]
    fn input_published_ahead_of_the_output_clock_cannot_extend_a_stopped_take() {
        struct Gated {
            position: Arc<AtomicU64>,
            end: Arc<AtomicU64>,
        }
        impl Clock for Gated {
            fn window(&self) -> Option<Projection> {
                Some(Projection {
                    generation: 1,
                    start: 0,
                    origin: 0,
                    left: 0,
                    right: 0,
                    limit: u64::MAX,
                })
            }
            fn position(&self) -> u64 {
                self.position.load(Ordering::Acquire)
            }
            fn end(&self) -> u64 {
                self.end.load(Ordering::Acquire)
            }
        }
        let directory =
            clef_model::project::TemporaryDirectory::new("t20-stop-input-race").unwrap();
        let position = Arc::new(AtomicU64::new(1000));
        let end = Arc::new(AtomicU64::new(u64::MAX));
        let take = Take::start(
            &directory.0,
            vec![TakeTrack {
                id: 1,
                channel: 0,
                format: ChannelFormat::Stereo,
                file: "Exact.wav".into(),
            }],
            history(2000),
            0,
            48000,
            BitDepth::Float32,
            None,
            Gated {
                position: position.clone(),
                end: end.clone(),
            },
        )
        .unwrap();
        let deadline = std::time::Instant::now() + std::time::Duration::from_secs(2);
        while take.written.load(Ordering::Acquire) < 1000 {
            assert!(std::time::Instant::now() < deadline);
            std::thread::sleep(std::time::Duration::from_millis(1));
        }
        // Input already contains another 1000 frames; Stop becomes committed before
        // the output callback publishes its later position, just as in the engine.
        end.store(1000, Ordering::Release);
        position.store(2000, Ordering::Release);
        let outcome = take.finish();
        assert!(outcome.stopped.is_none());
        assert_eq!(outcome.tracks[0].frames, 1000);
        assert_eq!(read(&directory.0.join("Exact.wav")).len(), 2000);
    }

    #[test]
    fn the_take_places_input_at_the_heard_position_and_honours_punch() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-take").unwrap();
        // Input frame h was heard at rendered position h + 500; playback started at rendered
        // 1500 from song frame 0, and stopped at rendered 4500.
        let window = Projection {
            generation: 1,
            start: 1500,
            origin: 0,
            left: 0,
            right: 0,
            limit: u64::MAX,
        };
        let track = TakeTrack {
            id: 7,
            channel: 0,
            format: ChannelFormat::Stereo,
            file: "Vocal 01.wav".into(),
        };
        let take = Take::start(
            &directory.0,
            vec![track],
            history(6000),
            500,
            48_000,
            BitDepth::Float32,
            Some([1000, 2000]),
            Fixed(window, 4500),
        )
        .unwrap();
        let outcome = take.finish();
        assert!(outcome.stopped.is_none());
        let recorded = &outcome.tracks[0];
        assert_eq!(recorded.frames, 1000, "only the punch range is written");
        assert_eq!(
            recorded.segments,
            [Segment {
                pass: 0,
                song: 1000,
                offset: 0,
                frames: 1000
            }]
        );
        // Song frame 1000 is rendered at 2500 and was heard as input frame 2000.
        let samples = read(&directory.0.join("Vocal 01.wav"));
        assert_eq!(&samples[..2], &[0.02, -0.02]);
        let names: Vec<_> = std::fs::read_dir(&directory.0)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().into_string().unwrap())
            .collect();
        assert_eq!(
            names,
            ["Vocal 01.wav"],
            "no sidecar or temporary file is left"
        );
    }

    #[test]
    fn loop_recording_keeps_one_file_with_one_segment_per_pass() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-loop").unwrap();
        // Loop song frames 0..1000; playback started at rendered 0.
        let window = Projection {
            generation: 1,
            start: 0,
            origin: 0,
            left: 0,
            right: 1000,
            limit: u64::MAX,
        };
        let track = TakeTrack {
            id: 3,
            channel: 1,
            format: ChannelFormat::Mono,
            file: "Guitar 01.wav".into(),
        };
        let take = Take::start(
            &directory.0,
            vec![track],
            history(4000),
            0,
            48_000,
            BitDepth::Int24,
            None,
            Fixed(window, 2500),
        )
        .unwrap();
        let outcome = take.finish();
        let recorded = &outcome.tracks[0];
        assert_eq!(recorded.frames, 2500);
        assert_eq!(
            recorded.segments,
            [
                Segment {
                    pass: 0,
                    song: 0,
                    offset: 0,
                    frames: 1000
                },
                Segment {
                    pass: 1,
                    song: 0,
                    offset: 1000,
                    frames: 1000
                },
                Segment {
                    pass: 2,
                    song: 0,
                    offset: 2000,
                    frames: 500
                },
            ]
        );
    }

    #[test]
    fn an_interrupted_recording_is_found_and_recovered_with_a_repaired_header() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-interrupted").unwrap();
        let temporary = directory.0.join(".recording-9-1.wav");
        // A writer that was never finalized: the header sizes are wrong.
        let mut writer =
            hound::WavWriter::create(&temporary, spec(1, 48_000, BitDepth::Int24)).unwrap();
        for index in 0..480 {
            writer.write_sample(index * 100).unwrap();
        }
        writer.flush().unwrap();
        std::mem::forget(writer);
        let sidecar = Sidecar {
            track: 9,
            file: "Bass 01.wav".into(),
            channels: 1,
            rate: 48_000,
            start: 960,
        };
        std::fs::write(
            directory.0.join(".recording-9-1.json"),
            serde_json::to_vec(&sidecar).unwrap(),
        )
        .unwrap();
        let found = interrupted(&directory.0);
        assert_eq!(found.len(), 1);
        assert_eq!((found[0].info.clone(), found[0].frames), (sidecar, 480));
        assert_eq!(recover(&found[0], &directory.0).unwrap(), 480);
        let reader = hound::WavReader::open(directory.0.join("Bass 01.wav")).unwrap();
        assert_eq!(reader.duration(), 480);
        assert!(interrupted(&directory.0).is_empty());
    }
}
