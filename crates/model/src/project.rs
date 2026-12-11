use crate::{DEFAULT_BLOCK_SIZE as BLOCK, DEFAULT_SAMPLE_RATE as RATE, MAX_STATE, Plugin, Result};
use crate::{
    midi::{Arrangement, Mode, Snap},
    timeline::{MAX_TICK, Timeline},
};
use serde::{Deserialize, Serialize};
use std::{
    fs::{File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
    sync::Arc,
    time::{SystemTime, UNIX_EPOCH},
};

const MAGIC: &[u8; 8] = b"CLEFPRJ2";
const MAX_METADATA: usize = 16 * 1024 * 1024;
pub const MAX_TRACKS: usize = 128;
pub const MAX_SEND_EDGES: usize = 512;
const MAX_TOTAL_STATE: usize = 512 * 1024 * 1024;

pub struct TemporaryDirectory(pub PathBuf);
impl TemporaryDirectory {
    pub fn new(label: &str) -> Result<Self> {
        Self::in_folder(&std::env::temp_dir(), label)
    }

    pub fn in_folder(folder: &Path, label: &str) -> Result<Self> {
        use std::os::unix::fs::DirBuilderExt;
        let nonce = SystemTime::now().duration_since(UNIX_EPOCH)?.as_nanos();
        static SERIAL: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
        let serial = SERIAL.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        let path = folder.join(format!(
            ".clef-{label}-{}-{nonce}-{serial}",
            std::process::id()
        ));
        std::fs::DirBuilder::new().mode(0o700).create(&path)?;
        Ok(Self(path))
    }
}
impl Drop for TemporaryDirectory {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AudioSettings {
    pub device: String,
    pub pair: [usize; 2],
    /// T53: the enabled MIDI input devices, at most [`MAX_MIDI_INPUTS`]. Older files store one
    /// device as a string (empty for none); it reads as a list of that device.
    #[serde(deserialize_with = "midi_inputs")]
    pub midi: Vec<String>,
    pub rate: u32,
    pub buffer: u32,
    /// T14: the audio input device; empty records from the output device ("Same as output").
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub input: String,
}
/// T53: the most MIDI input devices Clef opens at once.
pub const MAX_MIDI_INPUTS: usize = 8;

/// T53: reads the enabled MIDI inputs from a list, or from the single device string that
/// audio settings stored before T53 (empty for none).
fn midi_inputs<'de, D: serde::Deserializer<'de>>(
    deserializer: D,
) -> std::result::Result<Vec<String>, D::Error> {
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum Inputs {
        One(String),
        List(Vec<String>),
    }
    Ok(match Inputs::deserialize(deserializer)? {
        Inputs::One(id) if id.is_empty() => Vec::new(),
        Inputs::One(id) => vec![id],
        Inputs::List(ids) => ids,
    })
}

/// T53: where an instrument track takes its live and recorded MIDI from.
#[derive(Clone, Debug, Default, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct MidiRoute {
    /// An enabled MIDI input device; `None` is All inputs.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub device: Option<String>,
    /// A MIDI channel, 1–16; `None` is All channels.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub channel: Option<u8>,
}

impl MidiRoute {
    /// All inputs and all channels, the default of every track.
    pub fn is_all(&self) -> bool {
        self.device.is_none() && self.channel.is_none()
    }

    pub fn validate(&self) -> Result<()> {
        if self
            .device
            .as_ref()
            .is_some_and(|id| id.is_empty() || id.len() > 4096 || id.contains('\0'))
            || self
                .channel
                .is_some_and(|channel| !(1..=16).contains(&channel))
        {
            return Err("invalid MIDI input route".into());
        }
        Ok(())
    }
}

/// The current project format. Version 5 (T39) stores audio settings only as an explicit
/// project override; version 6 (T40) adds track colours, the arrangement track height and the
/// piano-roll view; version 7 (T41) adds the project format (recording bit depth and the
/// transport's second counter); version 8 (T41 round 3) adds the arrangement's second ruler;
/// version 9 (T14) adds audio tracks, the media table and audio parts; version 10 (T53) adds
/// each instrument track's MIDI input route and a list of enabled MIDI inputs.
pub const PROJECT_VERSION: u32 = 10;

/// T41: bit depth of the audio files the project records (used once T14 records audio).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum BitDepth {
    Int16,
    #[default]
    Int24,
    Float32,
}

impl BitDepth {
    pub const ALL: [Self; 3] = [Self::Int16, Self::Int24, Self::Float32];

    pub fn label(self) -> &'static str {
        match self {
            Self::Int16 => "16-bit",
            Self::Int24 => "24-bit",
            Self::Float32 => "32-bit float",
        }
    }
}

/// T41: what the transport's second counter reads.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum SecondCounter {
    /// `h:mm:ss.mmm` from the project start.
    #[default]
    Time,
    /// Samples at the running sample rate.
    Samples,
    /// SMPTE `hh:mm:ss:ff` at `ProjectFormat::smpte_fps`.
    Smpte,
}

/// SMPTE frame rates the counter offers.
pub const SMPTE_FPS: [u8; 3] = [24, 25, 30];

/// T41: the project's recording format and counter choice.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ProjectFormat {
    #[serde(default)]
    pub bits: BitDepth,
    #[serde(default)]
    pub counter: SecondCounter,
    #[serde(default = "default_smpte_fps")]
    pub smpte_fps: u8,
    /// T41 round 3: the unit of the arrangement's second ruler, `None` when it is hidden.
    #[serde(default)]
    pub second_ruler: Option<SecondCounter>,
}

fn default_smpte_fps() -> u8 {
    25
}

impl Default for ProjectFormat {
    fn default() -> Self {
        Self {
            bits: BitDepth::default(),
            counter: SecondCounter::default(),
            smpte_fps: default_smpte_fps(),
            second_ruler: None,
        }
    }
}

impl ProjectFormat {
    pub fn validate(self) -> Result<()> {
        if !SMPTE_FPS.contains(&self.smpte_fps) {
            return Err("SMPTE frame rate must be 24, 25 or 30.".into());
        }
        Ok(())
    }
}

fn default_format(format: &ProjectFormat) -> bool {
    *format == ProjectFormat::default()
}

/// The nine track hues of the foundations, assigned to new tracks in turn (T40). T18 moved five
/// of them in CIELAB lightness so their label reaches 4.5:1.
pub const TRACK_COLOURS: [[u8; 3]; 9] = [
    [0x21, 0x72, 0x64],
    [0xAE, 0x76, 0x3F],
    [0x44, 0x66, 0xA3],
    [0x93, 0x77, 0xB0],
    [0x5E, 0x8F, 0x62],
    [0xA8, 0x3C, 0x2C],
    [0x6E, 0x9A, 0xB8],
    [0x8F, 0x8A, 0x34],
    [0xB4, 0x6E, 0x80],
];

/// The T40 default hues that T18 replaced, with their replacement. Loading maps a track that
/// still carries one of them exactly; any other colour is the user's and is kept.
const RETIRED_TRACK_COLOURS: [([u8; 3], [u8; 3]); 5] = [
    ([0x2E, 0x7D, 0x6E], TRACK_COLOURS[0]),
    ([0xA8, 0x70, 0x3A], TRACK_COLOURS[1]),
    ([0x4A, 0x6B, 0xA8], TRACK_COLOURS[2]),
    ([0x8B, 0x6F, 0xA8], TRACK_COLOURS[3]),
    ([0xB0, 0x6A, 0x7C], TRACK_COLOURS[8]),
];

fn current_track_colour(colour: [u8; 3]) -> [u8; 3] {
    RETIRED_TRACK_COLOURS
        .iter()
        .find_map(|(old, new)| (*old == colour).then_some(*new))
        .unwrap_or(colour)
}

/// The colour a new track receives when `existing` tracks already exist.
pub fn next_track_colour(existing: usize) -> [u8; 3] {
    TRACK_COLOURS[existing % TRACK_COLOURS.len()]
}

impl AudioSettings {
    pub fn validate(&self) -> Result<()> {
        let valid_text = |text: &str| text.len() <= 4096 && !text.contains('\0');
        if !(8000..=384000).contains(&self.rate)
            || !(1..=65536).contains(&self.buffer)
            || self.pair[0] == self.pair[1]
            || self.pair.iter().any(|n| *n >= 4096)
            || !valid_text(&self.device)
            || self.midi.len() > MAX_MIDI_INPUTS
            || self.midi.iter().any(|id| id.is_empty() || !valid_text(id))
            || (1..self.midi.len()).any(|index| self.midi[..index].contains(&self.midi[index]))
            || !valid_text(&self.input)
        {
            return Err("invalid audio configuration".into());
        }
        Ok(())
    }
}
impl Default for AudioSettings {
    fn default() -> Self {
        Self {
            device: String::new(),
            pair: [0, 1],
            midi: Vec::new(),
            rate: RATE,
            buffer: BLOCK as u32,
            input: String::new(),
        }
    }
}
pub const TAKE_LANE_DEFAULT_HEIGHT: u16 = 40;
pub const TAKE_LANE_MIN_HEIGHT: u16 = 24;
pub const TAKE_LANE_MAX_HEIGHT: u16 = 320;
/// T27: an audio take lane's header holds its name and, below it, the S lamp and the take gain
/// slider; shorter stored heights (a MIDI lane's minimum, the default) show at this height.
pub const AUDIO_TAKE_LANE_MIN_HEIGHT: u16 = 48;
const TAKE_LANE_HEIGHT_STEP: u16 = 4;
const MAX_TAKE_LANES: usize = 4096;
const MAX_TAKE_NAME: usize = 256;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum TrackMode {
    #[default]
    Global,
    Merge,
    Replace,
    NewTake,
}

impl TrackMode {
    pub const ALL: [Self; 4] = [Self::Global, Self::Merge, Self::Replace, Self::NewTake];

    pub fn label(self) -> &'static str {
        match self {
            Self::Global => "Global",
            Self::Merge => "Merge",
            Self::Replace => "Replace",
            Self::NewTake => "New take",
        }
    }

    pub fn effective(self, global: Mode) -> Mode {
        match self {
            Self::Global => global,
            Self::Merge => Mode::Merge,
            Self::Replace => Mode::Replace,
            Self::NewTake => Mode::NewTake,
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct TakeLane {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub name: Option<String>,
    #[serde(
        default = "default_take_lane_height",
        skip_serializing_if = "is_default_take_lane_height"
    )]
    pub height: u16,
}

impl Default for TakeLane {
    fn default() -> Self {
        Self {
            name: None,
            height: TAKE_LANE_DEFAULT_HEIGHT,
        }
    }
}

fn default_take_lane_height() -> u16 {
    TAKE_LANE_DEFAULT_HEIGHT
}

fn is_default_take_lane_height(height: &u16) -> bool {
    *height == TAKE_LANE_DEFAULT_HEIGHT
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct TakeLanes {
    #[serde(default)]
    pub visible: bool,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub lanes: Vec<TakeLane>,
}

impl TakeLanes {
    pub fn lane(&self, index: usize) -> Option<&TakeLane> {
        self.lanes.get(index)
    }

    pub fn name(&self, index: usize) -> String {
        self.lanes
            .get(index)
            .and_then(|lane| lane.name.clone())
            .unwrap_or_else(|| format!("Take {}", index + 1))
    }

    pub fn height(&self, index: usize) -> u16 {
        self.lanes
            .get(index)
            .map_or(TAKE_LANE_DEFAULT_HEIGHT, |lane| lane.height)
    }

    pub fn set_name(&mut self, index: usize, name: Option<String>) {
        let lane = self.lane_mut(index);
        lane.name = name;
    }

    pub fn set_height(&mut self, index: usize, height: u16) {
        self.lane_mut(index).height = height;
    }

    pub fn remove(&mut self, index: usize) {
        if index < self.lanes.len() {
            self.lanes.remove(index);
        }
    }

    fn lane_mut(&mut self, index: usize) -> &mut TakeLane {
        while self.lanes.len() <= index {
            self.lanes.push(TakeLane::default());
        }
        &mut self.lanes[index]
    }

    pub fn validate(&self) -> Result<()> {
        if self.lanes.len() > MAX_TAKE_LANES {
            return Err("invalid take lane count".into());
        }
        for lane in &self.lanes {
            let height = lane.height;
            if !(TAKE_LANE_MIN_HEIGHT..=TAKE_LANE_MAX_HEIGHT).contains(&height)
                || !(height - TAKE_LANE_MIN_HEIGHT).is_multiple_of(TAKE_LANE_HEIGHT_STEP)
            {
                return Err("invalid take lane height".into());
            }
            if let Some(name) = &lane.name
                && (name.trim().is_empty()
                    || name.chars().count() > MAX_TAKE_NAME
                    || name.contains('\0'))
            {
                return Err("invalid take lane name".into());
            }
        }
        Ok(())
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum TrackKind {
    #[default]
    Instrument,
    Bus,
    /// T14: an audio track with its channel format, input and monitoring.
    Audio(AudioTrack),
}

impl TrackKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::Instrument => "Instrument",
            Self::Bus => "Bus",
            Self::Audio(_) => "Audio",
        }
    }

    pub fn is_bus(self) -> bool {
        self == Self::Bus
    }

    /// Instrument and audio tracks: channels that feed buses and Master.
    pub fn is_source(self) -> bool {
        !self.is_bus()
    }

    pub fn audio(self) -> Option<AudioTrack> {
        match self {
            Self::Audio(audio) => Some(audio),
            _ => None,
        }
    }
}

/// T14: an audio track's channel format (R10, R14).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum ChannelFormat {
    #[default]
    Mono,
    Stereo,
}

impl ChannelFormat {
    pub fn channels(self) -> u8 {
        match self {
            Self::Mono => 1,
            Self::Stereo => 2,
        }
    }
}

/// T14: input monitoring of an audio track (R15).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum Monitor {
    Off,
    /// Monitor while armed and stopped, and while recording.
    #[default]
    Auto,
    On,
}

/// T14: the settings that only audio tracks have (R10).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AudioTrack {
    #[serde(default)]
    pub format: ChannelFormat,
    /// First device input channel (zero-based); a stereo track also takes the next one.
    /// `None` is No input.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub input: Option<u16>,
    #[serde(default)]
    pub monitor: Monitor,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Send {
    pub id: u64,
    pub target: u64,
    #[serde(default = "default_send_level")]
    pub level: i16,
    #[serde(default)]
    pub pre: bool,
    #[serde(default = "default_true")]
    pub enabled: bool,
}

fn default_send_level() -> i16 {
    crate::mixer::Control::Fader.bounds().0
}

fn default_true() -> bool {
    true
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Insert {
    pub id: u64,
    pub plugin: Plugin,
    #[serde(default)]
    pub bypassed: bool,
    #[serde(skip)]
    pub state: Arc<[u8]>,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Track {
    pub id: u64,
    pub name: String,
    pub plugin: Option<Plugin>,
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub instrument_bypassed: bool,
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub instrument_offline: bool,
    #[serde(default)]
    pub record_mode: TrackMode,
    /// T53: the MIDI input an instrument track plays and records.
    #[serde(default, skip_serializing_if = "MidiRoute::is_all")]
    pub midi_input: MidiRoute,
    #[serde(default)]
    pub take_lanes: TakeLanes,
    #[serde(default)]
    pub kind: TrackKind,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub output: Option<u64>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub sends: Vec<Send>,
    #[serde(default, skip_serializing_if = "crate::mixer::Channel::is_default")]
    pub mix: crate::mixer::Channel,
    #[serde(
        default,
        skip_serializing_if = "crate::mixer::automation::TrackAutomation::is_empty"
    )]
    pub automation: crate::mixer::automation::TrackAutomation,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub inserts: Vec<Insert>,
    /// Track colour (T40). Assigned at creation and when loading a project that predates it.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub colour: Option<[u8; 3]>,
    /// Opaque instrument state, shared between the session, history and autosave snapshots.
    #[serde(skip)]
    pub state: Arc<[u8]>,
}

impl Track {
    /// The track colour; a track that has none yet shows the first hue.
    pub fn colour(&self) -> [u8; 3] {
        self.colour.unwrap_or(TRACK_COLOURS[0])
    }

    pub fn is_bus(&self) -> bool {
        self.kind.is_bus()
    }

    pub fn is_instrument(&self) -> bool {
        self.kind == TrackKind::Instrument
    }

    /// T14: whether this is an audio track.
    /// The height take lane `lane` shows at: its stored height, at least
    /// [`AUDIO_TAKE_LANE_MIN_HEIGHT`] on an audio track.
    pub fn take_lane_height(&self, lane: usize) -> u16 {
        let height = self.take_lanes.height(lane);
        if self.is_audio() {
            height.max(AUDIO_TAKE_LANE_MIN_HEIGHT)
        } else {
            height
        }
    }

    pub fn is_audio(&self) -> bool {
        self.kind.audio().is_some()
    }

    /// Instrument and audio tracks: the arrangement's rows and the mixer's source strips.
    pub fn is_source(&self) -> bool {
        self.kind.is_source()
    }

    pub fn output_bus(&self) -> Option<u64> {
        self.output
    }
}
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Project {
    pub version: u32,
    pub tracks: Vec<Track>,
    pub next_id: u64,
    /// T39: audio settings that override Clef's global audio preferences for this project.
    /// `None` uses the global preferences.
    #[serde(default)]
    pub audio: Option<AudioSettings>,
    #[serde(default)]
    pub timeline: Timeline,
    #[serde(default)]
    pub record_mode: Mode,
    /// T27: the audio global record mode, separate from the MIDI one.
    #[serde(default)]
    pub audio_record_mode: Mode,
    #[serde(default)]
    pub midi: Arc<Arrangement>,
    #[serde(default)]
    pub arrangement_view: ArrangementView,
    #[serde(default)]
    pub piano_roll_view: PianoRollView,
    #[serde(default)]
    pub master: crate::mixer::Level,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub master_inserts: Vec<Insert>,
    /// T41: recording bit depth and the second counter.
    #[serde(default)]
    pub format: ProjectFormat,
    /// T14: the media table and the audio parts of the audio tracks.
    #[serde(default)]
    pub audio_parts: Arc<crate::audio::AudioParts>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ArrangementView {
    pub snap: Snap,
    pub offset: u64,
    pub zoom_milli: u32,
    /// Uniform track-row height in points (T40).
    #[serde(default = "default_track_height")]
    pub track_height: u16,
}

/// Time zoom range shared by the editing surfaces, in thousandths of a point per quarter.
pub const ZOOM_MILLI: std::ops::RangeInclusive<u32> = 1_000..=240_000;
/// Arrangement track height range and default, in points (T40, the D18 Micro…Jumbo range).
pub const TRACK_HEIGHT: std::ops::RangeInclusive<u16> = 24..=320;
pub const DEFAULT_TRACK_HEIGHT: u16 = 44;
/// Piano-roll pitch row height range and default, in points.
pub const ROW_HEIGHT: std::ops::RangeInclusive<u8> = 6..=24;
pub const DEFAULT_ROW_HEIGHT: u8 = 12;

fn default_track_height() -> u16 {
    DEFAULT_TRACK_HEIGHT
}

impl Default for ArrangementView {
    fn default() -> Self {
        Self {
            snap: Snap::Beat,
            offset: 0,
            zoom_milli: 48_000,
            track_height: DEFAULT_TRACK_HEIGHT,
        }
    }
}

impl ArrangementView {
    pub fn validate(self) -> Result<()> {
        if self.offset > MAX_TICK
            || !ZOOM_MILLI.contains(&self.zoom_milli)
            || !TRACK_HEIGHT.contains(&self.track_height)
        {
            return Err("Arrangement viewport is outside its supported range.".into());
        }
        Ok(())
    }
}

/// The piano roll's saved zoom (T40). Scroll follows the opened clip and is not stored.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PianoRollView {
    pub zoom_milli: u32,
    pub row_height: u8,
}

impl Default for PianoRollView {
    fn default() -> Self {
        Self {
            zoom_milli: 96_000,
            row_height: DEFAULT_ROW_HEIGHT,
        }
    }
}

impl PianoRollView {
    pub fn validate(self) -> Result<()> {
        if !ZOOM_MILLI.contains(&self.zoom_milli) || !ROW_HEIGHT.contains(&self.row_height) {
            return Err("Piano-roll view is outside its supported range.".into());
        }
        Ok(())
    }
}
#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct Metadata {
    version: u32,
    tracks: Vec<Track>,
    next_id: u64,
    /// Version 2–4 audio settings; read and discarded since T39 (global preferences).
    #[allow(dead_code)]
    #[serde(default, skip_serializing)]
    audio: Option<AudioSettings>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    audio_override: Option<AudioSettings>,
    #[serde(default)]
    timeline: Timeline,
    #[serde(default, skip_serializing_if = "is_merge")]
    record_mode: Mode,
    #[serde(default, skip_serializing_if = "is_merge")]
    audio_record_mode: Mode,
    #[serde(default, skip_serializing_if = "Arrangement::is_default")]
    midi: Arc<Arrangement>,
    #[serde(default, skip_serializing_if = "default_arrangement_view")]
    arrangement_view: ArrangementView,
    #[serde(default, skip_serializing_if = "default_piano_roll_view")]
    piano_roll_view: PianoRollView,
    #[serde(default, skip_serializing_if = "crate::mixer::Level::is_default")]
    master: crate::mixer::Level,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    master_inserts: Vec<Insert>,
    #[serde(default, skip_serializing_if = "default_format")]
    format: ProjectFormat,
    #[serde(default, skip_serializing_if = "default_audio_parts")]
    audio_parts: Arc<crate::audio::AudioParts>,
    state_lengths: Vec<usize>,
}

fn default_audio_parts(parts: &Arc<crate::audio::AudioParts>) -> bool {
    parts.is_default()
}

fn default_arrangement_view(view: &ArrangementView) -> bool {
    *view == ArrangementView::default()
}

fn default_piano_roll_view(view: &PianoRollView) -> bool {
    *view == PianoRollView::default()
}

fn is_merge(mode: &Mode) -> bool {
    *mode == Mode::Merge
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LegacyTrack {
    name: String,
    plugin: Option<Plugin>,
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LegacyProject {
    version: u32,
    track: Option<LegacyTrack>,
    /// Read for format validation and discarded since T39.
    #[allow(dead_code)]
    audio: AudioSettings,
}
impl Default for Project {
    fn default() -> Self {
        Self {
            version: PROJECT_VERSION,
            tracks: Vec::new(),
            next_id: 1,
            audio: None,
            timeline: Timeline::default(),
            record_mode: Mode::Merge,
            audio_record_mode: Mode::Merge,
            midi: Arc::default(),
            arrangement_view: ArrangementView::default(),
            piano_roll_view: PianoRollView::default(),
            master: Default::default(),
            master_inserts: Vec::new(),
            format: ProjectFormat::default(),
            audio_parts: Arc::default(),
        }
    }
}

impl Project {
    /// The tick where the last MIDI clip or audio part ends (0 for an empty arrangement).
    pub fn content_end(&self) -> u64 {
        let clips = self.midi.tracks.values().flatten().map(|clip| clip.end);
        let parts = self
            .audio_parts
            .tracks
            .values()
            .flatten()
            .filter_map(|part| {
                let media = self.audio_parts.media(part.media)?;
                Some(
                    self.timeline
                        .tick_after_frames(part.start, part.frames, media.rate),
                )
            });
        let automation = self.tracks.iter().flat_map(|track| {
            crate::mixer::automation::Parameter::ALL
                .into_iter()
                .filter_map(|parameter| {
                    let stroke = track.automation.lane(parameter).strokes().last()?;
                    stroke.last().map(|point| point.tick)
                })
        });
        clips.chain(parts).chain(automation).max().unwrap_or(0)
    }

    pub fn inserts(&self, target: crate::mixer::Target) -> Option<&[Insert]> {
        match target {
            crate::mixer::Target::Master => Some(&self.master_inserts),
            crate::mixer::Target::Track(id) | crate::mixer::Target::Bus(id) => self
                .tracks
                .iter()
                .find(|t| t.id == id)
                .map(|track| track.inserts.as_slice()),
        }
    }

    pub fn inserts_mut(&mut self, target: crate::mixer::Target) -> Option<&mut Vec<Insert>> {
        match target {
            crate::mixer::Target::Master => Some(&mut self.master_inserts),
            crate::mixer::Target::Track(id) | crate::mixer::Target::Bus(id) => self
                .tracks
                .iter_mut()
                .find(|t| t.id == id)
                .map(|track| &mut track.inserts),
        }
    }

    pub fn bus_ids(&self) -> impl Iterator<Item = u64> + '_ {
        self.tracks.iter().filter(|t| t.is_bus()).map(|t| t.id)
    }

    pub fn instrument_ids(&self) -> impl Iterator<Item = u64> + '_ {
        self.tracks
            .iter()
            .filter(|t| t.is_instrument())
            .map(|t| t.id)
    }

    pub fn bus(&self, id: u64) -> Option<&Track> {
        self.tracks.iter().find(|t| t.id == id && t.is_bus())
    }

    pub fn has_sources(&self, bus: u64) -> usize {
        self.tracks
            .iter()
            .filter(|t| t.is_source())
            .filter(|t| t.output == Some(bus) || t.sends.iter().any(|send| send.target == bus))
            .count()
    }

    fn all_inserts(&self) -> impl Iterator<Item = &Insert> {
        self.tracks
            .iter()
            .flat_map(|track| &track.inserts)
            .chain(&self.master_inserts)
    }

    pub fn mix(&self, target: crate::mixer::Target) -> Result<crate::mixer::Channel> {
        match target {
            crate::mixer::Target::Master => Ok(crate::mixer::Channel {
                level: self.master,
                ..Default::default()
            }),
            crate::mixer::Target::Track(id) | crate::mixer::Target::Bus(id) => self
                .tracks
                .iter()
                .find(|track| track.id == id)
                .map(|track| track.mix)
                .ok_or_else(|| "Mixer channel is unavailable.".into()),
        }
    }

    pub fn set_mix(
        &mut self,
        target: crate::mixer::Target,
        control: crate::mixer::Control,
        value: i16,
    ) -> Result<()> {
        if !target.accepts(control) {
            return Err("Mixer control is unavailable for this channel.".into());
        }
        match target {
            crate::mixer::Target::Master => {
                let mut channel = self.mix(target)?;
                channel.set(control, value)?;
                self.master = channel.level;
                Ok(())
            }
            crate::mixer::Target::Track(id) | crate::mixer::Target::Bus(id) => self
                .tracks
                .iter_mut()
                .find(|track| track.id == id)
                .ok_or("Mixer channel is unavailable.")?
                .mix
                .set(control, value),
        }
    }

    pub fn validate(&self) -> Result<()> {
        self.timeline.validate()?;
        if !self.mix(crate::mixer::Target::Master)?.valid() {
            return Err("Invalid master mixer settings.".into());
        }
        self.arrangement_view.validate()?;
        self.piano_roll_view.validate()?;
        self.format.validate()?;
        let valid_text = |text: &str| text.len() <= 4096 && !text.contains('\0');
        if self.version != PROJECT_VERSION {
            return Err("unsupported Clef project version".into());
        }
        if let Some(audio) = &self.audio {
            audio.validate()?;
        }
        if self.tracks.len() > MAX_TRACKS || self.next_id == 0 {
            return Err("invalid track count or next identity".into());
        }
        let buses: std::collections::HashSet<u64> = self.bus_ids().collect();
        self.midi.validate(self.instrument_ids())?;
        let mut ids = std::collections::HashSet::new();
        let mut total = 0usize;
        let mut send_edges = 0usize;
        let valid_plugin = |plugin: &Plugin| {
            valid_text(&plugin.name)
                && valid_text(&plugin.id)
                && !plugin.id.is_empty()
                && plugin.path.is_absolute()
                && plugin.path.as_os_str().len() <= 16384
                && matches!(
                    (
                        plugin.format.as_str(),
                        plugin.path.extension().and_then(|s| s.to_str())
                    ),
                    ("VST3", Some("vst3")) | ("CLAP", Some("clap"))
                )
        };
        for track in &self.tracks {
            if track.id == 0 || track.id >= self.next_id || !ids.insert(track.id) {
                return Err("invalid or duplicate track identity".into());
            }
            total = total
                .checked_add(track.state.len())
                .ok_or("state size overflow")?;
            if total > MAX_TOTAL_STATE {
                return Err("combined state exceeds limit".into());
            }
            if !valid_text(&track.name)
                || track.name.trim().is_empty()
                || track.state.len() > MAX_STATE
            {
                return Err("invalid track name or state size".into());
            }
            if !track.mix.valid() {
                return Err("Invalid track mixer settings.".into());
            }
            track.automation.validate()?;
            track.midi_input.validate()?;
            if !track.is_instrument() && !track.midi_input.is_all() {
                return Err("only instrument tracks have a MIDI input".into());
            }
            if track.is_bus() {
                if track.plugin.is_some()
                    || !track.state.is_empty()
                    || track.take_lanes != TakeLanes::default()
                    || track.instrument_bypassed
                    || track.instrument_offline
                    || track.output.is_some()
                    || !track.sends.is_empty()
                    || !track.automation.is_empty()
                {
                    return Err("invalid bus track state".into());
                }
            } else {
                if track.is_audio()
                    && (track.plugin.is_some()
                        || !track.state.is_empty()
                        || track.instrument_bypassed
                        || track.instrument_offline)
                {
                    return Err("invalid audio track state".into());
                }
                if let Some(output) = track.output
                    && !buses.contains(&output)
                {
                    return Err("invalid track output destination".into());
                }
                track.take_lanes.validate()?;
                if let Some(plugin) = &track.plugin {
                    if !valid_plugin(plugin) {
                        return Err("invalid plugin identity".into());
                    }
                } else if !track.state.is_empty() {
                    return Err("state has no associated plugin".into());
                }
                let mut targets = std::collections::HashSet::new();
                for send in &track.sends {
                    send_edges = send_edges.checked_add(1).ok_or("send edge overflow")?;
                    if send_edges > MAX_SEND_EDGES {
                        return Err("project send budget exceeded".into());
                    }
                    if send.id == 0 || send.id >= self.next_id || !ids.insert(send.id) {
                        return Err("invalid send identity".into());
                    }
                    if !buses.contains(&send.target) || send.target == track.id {
                        return Err("invalid send destination".into());
                    }
                    if !targets.insert(send.target) {
                        return Err("duplicate send destination".into());
                    }
                    if !crate::mixer::Control::Fader.accepts(send.level) {
                        return Err("invalid send level".into());
                    }
                }
            }
        }
        for insert in self.all_inserts() {
            if insert.id == 0
                || insert.id >= self.next_id
                || !ids.insert(insert.id)
                || !valid_plugin(&insert.plugin)
                || insert.state.len() > MAX_STATE
            {
                return Err("invalid insert identity or state size".into());
            }
            total = total
                .checked_add(insert.state.len())
                .ok_or("state size overflow")?;
            if total > MAX_TOTAL_STATE {
                return Err("combined state exceeds limit".into());
            }
        }
        let audio_tracks = self
            .tracks
            .iter()
            .filter(|t| t.is_audio())
            .map(|t| t.id)
            .collect();
        self.audio_parts
            .validate(&audio_tracks, &mut ids, self.next_id)?;
        Ok(())
    }
    fn state_lengths(&self) -> Vec<usize> {
        self.tracks
            .iter()
            .map(|t| t.state.len())
            .chain(self.all_inserts().map(|insert| insert.state.len()))
            .collect()
    }

    fn encode_metadata(&self, state_lengths: Vec<usize>) -> Result<Vec<u8>> {
        let metadata = serde_json::to_vec(&Metadata {
            version: self.version,
            tracks: self
                .tracks
                .iter()
                .map(|t| Track {
                    id: t.id,
                    name: t.name.clone(),
                    plugin: t.plugin.clone(),
                    instrument_bypassed: t.instrument_bypassed,
                    instrument_offline: t.instrument_offline,
                    record_mode: t.record_mode,
                    midi_input: t.midi_input.clone(),
                    mix: t.mix,
                    automation: t.automation.clone(),
                    take_lanes: t.take_lanes.clone(),
                    kind: t.kind,
                    output: t.output,
                    sends: t.sends.clone(),
                    inserts: t.inserts.clone(),
                    colour: t.colour,
                    state: Arc::default(),
                })
                .collect(),
            next_id: self.next_id,
            audio: None,
            audio_override: self.audio.clone(),
            timeline: self.timeline.clone(),
            record_mode: self.record_mode,
            audio_record_mode: self.audio_record_mode,
            midi: self.midi.clone(),
            arrangement_view: self.arrangement_view,
            piano_roll_view: self.piano_roll_view,
            master: self.master,
            master_inserts: self.master_inserts.clone(),
            format: self.format,
            audio_parts: self.audio_parts.clone(),
            state_lengths,
        })?;
        if metadata.len() > MAX_METADATA {
            return Err("project metadata exceeds limit".into());
        }
        Ok(metadata)
    }

    pub fn validate_storage(&self) -> Result<()> {
        self.validate()?;
        self.encode_metadata(self.state_lengths())?;
        Ok(())
    }

    fn write(&self, writer: &mut impl Write) -> Result<()> {
        self.validate()?;
        let lengths = self.state_lengths();
        let total: usize = lengths.iter().sum();
        let metadata = self.encode_metadata(lengths)?;
        writer.write_all(MAGIC)?;
        writer.write_all(&(metadata.len() as u32).to_le_bytes())?;
        writer.write_all(&(total as u32).to_le_bytes())?;
        writer.write_all(&metadata)?;
        for track in &self.tracks {
            writer.write_all(&track.state)?;
        }
        for insert in self.all_inserts() {
            writer.write_all(&insert.state)?;
        }
        Ok(())
    }
    /// Read a project from a package (`path/Project`) or a legacy single file.
    pub fn read(path: &Path) -> Result<Self> {
        Self::decode(&mut File::open(state_path(path))?)
    }
    fn decode(reader: &mut impl Read) -> Result<Self> {
        let mut header = [0; 16];
        reader.read_exact(&mut header)?;
        let v1 = &header[..8] == b"CLEFPRJ1";
        if !v1 && &header[..8] != MAGIC {
            return Err("not a supported Clef project".into());
        }
        let metadata_size = u32::from_le_bytes(header[8..12].try_into()?) as usize;
        let total = u32::from_le_bytes(header[12..16].try_into()?) as usize;
        if metadata_size == 0
            || metadata_size > if v1 { 65536 } else { MAX_METADATA }
            || total > if v1 { MAX_STATE } else { MAX_TOTAL_STATE }
        {
            return Err("project exceeds size limits".into());
        }
        let mut metadata = vec![0; metadata_size];
        reader.read_exact(&mut metadata)?;
        let (mut project, lengths) = if v1 {
            let legacy: LegacyProject = serde_json::from_slice(&metadata)?;
            if legacy.version != 1 {
                return Err("invalid v1 project version".into());
            }
            let tracks: Vec<_> = legacy
                .track
                .into_iter()
                .map(|t| Track {
                    id: 1,
                    name: t.name,
                    plugin: t.plugin,
                    instrument_bypassed: false,
                    instrument_offline: false,
                    record_mode: TrackMode::Global,
                    midi_input: MidiRoute::default(),
                    mix: Default::default(),
                    automation: Default::default(),
                    take_lanes: TakeLanes::default(),
                    kind: TrackKind::Instrument,
                    output: None,
                    sends: Vec::new(),
                    inserts: Vec::new(),
                    colour: None,
                    state: Arc::default(),
                })
                .collect();
            if tracks.is_empty() && total != 0 {
                return Err("orphan v1 plugin state".into());
            }
            let lengths = if tracks.is_empty() {
                vec![]
            } else {
                vec![total]
            };
            (
                Self {
                    version: PROJECT_VERSION,
                    next_id: tracks.len() as u64 + 1,
                    tracks,
                    audio: None,
                    timeline: Timeline::default(),
                    record_mode: Mode::Merge,
                    audio_record_mode: Mode::Merge,
                    midi: Arc::default(),
                    arrangement_view: ArrangementView::default(),
                    piano_roll_view: PianoRollView::default(),
                    master: Default::default(),
                    master_inserts: Vec::new(),
                    format: ProjectFormat::default(),
                    audio_parts: Arc::default(),
                },
                lengths,
            )
        } else {
            let metadata: Metadata = serde_json::from_slice(&metadata)?;
            if !(2..=PROJECT_VERSION).contains(&metadata.version) {
                return Err("unsupported Clef project version".into());
            }
            let mut midi = metadata.midi;
            let record_mode = if metadata.version == 2 {
                let mode = midi.mode;
                Arc::make_mut(&mut midi).mode = Mode::Merge;
                mode
            } else {
                metadata.record_mode
            };
            (
                Self {
                    version: PROJECT_VERSION,
                    tracks: metadata.tracks,
                    next_id: metadata.next_id,
                    // Audio blocks from versions 2–4 are ignored (T39); only an explicit
                    // version 5 override is kept.
                    audio: if metadata.version >= 5 {
                        metadata.audio_override
                    } else {
                        None
                    },
                    timeline: metadata.timeline,
                    record_mode,
                    audio_record_mode: metadata.audio_record_mode,
                    midi,
                    arrangement_view: metadata.arrangement_view,
                    piano_roll_view: metadata.piano_roll_view,
                    master: metadata.master,
                    master_inserts: metadata.master_inserts,
                    format: metadata.format,
                    audio_parts: metadata.audio_parts,
                },
                metadata.state_lengths,
            )
        };
        // Projects that predate track colours (T40) get the hues in track order; retired default
        // hues (T18) become their replacement.
        for (index, track) in project.tracks.iter_mut().enumerate() {
            let colour = track.colour.get_or_insert(next_track_colour(index));
            *colour = current_track_colour(*colour);
        }
        project.validate()?;
        if lengths.len() != project.tracks.len() + project.all_inserts().count()
            || lengths.iter().any(|n| *n > MAX_STATE)
            || lengths
                .iter()
                .try_fold(0usize, |sum, n| sum.checked_add(*n))
                != Some(total)
        {
            return Err("invalid project state lengths".into());
        }
        let mut lengths = lengths.into_iter();
        for (track, length) in project.tracks.iter_mut().zip(&mut lengths) {
            if length != 0 && track.plugin.is_none() {
                return Err("orphan plugin state".into());
            }
            let mut state = vec![0; length];
            reader.read_exact(&mut state)?;
            track.state = state.into();
        }
        for (insert, length) in project
            .tracks
            .iter_mut()
            .flat_map(|track| &mut track.inserts)
            .chain(&mut project.master_inserts)
            .zip(lengths)
        {
            let mut state = vec![0; length];
            reader.read_exact(&mut state)?;
            insert.state = state.into();
        }
        let mut extra = [0];
        if reader.read(&mut extra)? != 0 {
            return Err("unexpected trailing project data".into());
        }
        project.validate()?;
        Ok(project)
    }
    /// Write the state as a single file (recovery checkpoints and in-place state rewrites).
    pub fn save(&self, path: &Path, replace: bool) -> Result<()> {
        self.validate()?;
        atomic_write(path, replace, |file| self.write(file))
    }

    /// T14: save as a project package at `path` (R1–R4). A new path gets a new package; an
    /// existing package has its state replaced atomically; an existing single file is converted
    /// to a package and replaced only once the package is complete (R2). Without `replace`, an
    /// existing path is refused. `media_from` is the package the project's media live in now:
    /// saving elsewhere copies the referenced files that are present there (R4); missing ones
    /// stay missing.
    pub fn save_package(
        &self,
        path: &Path,
        replace: bool,
        media_from: Option<&Path>,
    ) -> Result<()> {
        self.validate()?;
        let existing = match std::fs::metadata(path) {
            Ok(metadata) => Some(metadata),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => None,
            Err(e) => return Err(e.into()),
        };
        let Some(existing) = existing else {
            std::fs::create_dir(path)?;
            return self
                .fill_package(path, false, media_from)
                .inspect_err(|_| drop(std::fs::remove_dir_all(path)));
        };
        if !replace {
            return Err(std::io::Error::from(std::io::ErrorKind::AlreadyExists).into());
        }
        if existing.is_dir() {
            return self.fill_package(path, true, media_from);
        }
        // Legacy single file: build the package beside it, then swap it in.
        let parent = path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or(Path::new("."));
        let nonce = SystemTime::now().duration_since(UNIX_EPOCH)?.as_nanos();
        let pid = std::process::id();
        let staging = parent.join(format!(".clef-package-{pid}-{nonce}"));
        let legacy = parent.join(format!(".clef-legacy-{pid}-{nonce}"));
        std::fs::create_dir(&staging)?;
        let result = (|| -> Result<()> {
            self.fill_package(&staging, false, media_from)?;
            std::fs::rename(path, &legacy)?;
            let swapped = if fail_package_swap() {
                Err(std::io::Error::other("injected package swap failure"))
            } else {
                std::fs::rename(&staging, path)
            };
            if let Err(error) = swapped {
                std::fs::rename(&legacy, path)?;
                return Err(error.into());
            }
            Ok(())
        })();
        if result.is_err() {
            let _ = std::fs::remove_dir_all(&staging);
        }
        let _ = std::fs::remove_file(&legacy);
        result
    }

    fn fill_package(&self, package: &Path, replace: bool, media_from: Option<&Path>) -> Result<()> {
        for folder in [PACKAGE_AUDIO, PACKAGE_PEAKS] {
            std::fs::create_dir_all(package.join(folder))?;
        }
        let source = media_from
            .filter(|source| is_package(source))
            .and_then(|source| source.canonicalize().ok())
            .filter(|source| package.canonicalize().ok().as_ref() != Some(source));
        if let Some(source) = source {
            let (from, to) = (source.join(PACKAGE_AUDIO), package.join(PACKAGE_AUDIO));
            for media in &self.audio_parts.media {
                let (from, to) = (from.join(&media.file), to.join(&media.file));
                if from.is_file() && !to.exists() {
                    std::fs::copy(&from, &to)?;
                }
            }
        }
        atomic_write(&package.join(PACKAGE_STATE), replace, |file| {
            self.write(file)
        })
    }
}

#[cfg(test)]
static FAIL_PACKAGE_SWAP: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
/// Tests make the final swap of a single-file conversion fail, to prove the rollback.
#[cfg(test)]
fn fail_package_swap() -> bool {
    FAIL_PACKAGE_SWAP.swap(false, std::sync::atomic::Ordering::AcqRel)
}
#[cfg(not(test))]
fn fail_package_swap() -> bool {
    false
}

/// T14: the state file inside a project package.
pub const PACKAGE_STATE: &str = "Project";
/// T14: the package folder holding the media the project references.
pub const PACKAGE_AUDIO: &str = "Audio";
/// T14: the package folder holding the rebuildable waveform cache.
pub const PACKAGE_PEAKS: &str = "Peaks";

/// T14: the file holding a project's state, `path/Project` for a package and `path` itself for
/// a legacy single-file project.
pub fn state_path(path: &Path) -> PathBuf {
    if path.is_dir() {
        path.join(PACKAGE_STATE)
    } else {
        path.to_owned()
    }
}

/// T14: whether `path` is a project package (a folder named `*.clef`).
pub fn is_package(path: &Path) -> bool {
    path.extension().is_some_and(|e| e == "clef") && path.is_dir()
}

/// Publish a synced file from a temporary sibling, optionally replacing the destination.
pub fn atomic_write(
    path: &Path,
    replace: bool,
    write: impl FnOnce(&mut File) -> Result<()>,
) -> Result<()> {
    use std::os::unix::fs::OpenOptionsExt;
    let parent = path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let nonce = SystemTime::now().duration_since(UNIX_EPOCH)?.as_nanos();
    let temporary = parent.join(format!(".clef-save-{}-{nonce}", std::process::id()));
    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(&temporary)?;
    let result = (|| {
        write(&mut file)?;
        file.sync_all()?;
        if replace {
            std::fs::rename(&temporary, path)?;
        } else {
            std::fs::hard_link(&temporary, path)?;
        }
        Ok(())
    })();
    let _ = std::fs::remove_file(temporary);
    result
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn instrument_flags_round_trip_and_older_projects_default_online() {
        let mut project = sample();
        project.tracks[0].instrument_bypassed = true;
        project.tracks[0].instrument_offline = true;
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let decoded = Project::decode(&mut bytes.as_slice()).unwrap();
        assert!(decoded.tracks[0].instrument_bypassed);
        assert!(decoded.tracks[0].instrument_offline);

        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        for track in metadata["tracks"].as_array_mut().unwrap() {
            let track = track.as_object_mut().unwrap();
            track.remove("instrument_bypassed");
            track.remove("instrument_offline");
        }
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let online = Project::decode(&mut old.as_slice()).unwrap();
        assert!(!online.tracks[0].instrument_bypassed);
        assert!(!online.tracks[0].instrument_offline);
    }

    #[test]
    fn insert_order_and_opaque_states_round_trip_after_track_states() {
        let mut project = sample();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let older = Project::decode(&mut bytes.as_slice()).unwrap();
        assert!(older.tracks[0].inserts.is_empty() && older.master_inserts.is_empty());

        let plugin = project.tracks[0].plugin.clone().unwrap();
        let insert = |id: u64| Insert {
            id,
            plugin: plugin.clone(),
            bypassed: id.is_multiple_of(2),
            state: Arc::from(id.to_le_bytes()),
        };
        project.tracks[0].inserts = (2..11).rev().map(insert).collect();
        project.master_inserts = vec![insert(11), insert(12)];
        project.next_id = 13;
        bytes.clear();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        project.master_inserts[0].id = 2;
        assert!(project.validate().is_err());
    }
    #[test]
    fn package_saves_new_replaces_state_and_converts_a_single_file() {
        let directory = TemporaryDirectory::new("t14-package").unwrap();
        let project = sample();

        // R1: a new path becomes a package with its state and media folders.
        let package = directory.0.join("Song.clef");
        project.save_package(&package, false, None).unwrap();
        assert!(is_package(&package));
        assert!(package.join(PACKAGE_STATE).is_file());
        assert!(package.join(PACKAGE_AUDIO).is_dir());
        assert!(package.join(PACKAGE_PEAKS).is_dir());
        assert_eq!(Project::read(&package).unwrap(), project);

        // Without replace an existing package is refused and left as it was.
        let mut changed = project.clone();
        changed.tracks[0].name = "Organ".into();
        assert!(changed.save_package(&package, false, None).is_err());
        assert_eq!(Project::read(&package).unwrap(), project);

        // R3: replace rewrites the state in place and keeps the media.
        std::fs::write(package.join(PACKAGE_AUDIO).join("Take.wav"), b"media").unwrap();
        changed.save_package(&package, true, None).unwrap();
        assert_eq!(Project::read(&package).unwrap(), changed);
        assert!(package.join(PACKAGE_AUDIO).join("Take.wav").is_file());

        // R2: a legacy single file opens as before and becomes a package on save.
        let legacy = directory.0.join("Old.clef");
        project.save(&legacy, false).unwrap();
        assert!(!is_package(&legacy));
        assert_eq!(Project::read(&legacy).unwrap(), project);
        changed.save_package(&legacy, true, None).unwrap();
        assert!(is_package(&legacy));
        assert_eq!(Project::read(&legacy).unwrap(), changed);

        // No staging or legacy leftovers remain beside the packages.
        let names: Vec<_> = std::fs::read_dir(&directory.0)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().into_string().unwrap())
            .collect();
        assert!(names.iter().all(|name| !name.starts_with('.')), "{names:?}");
    }

    fn with_audio_track(mut project: Project) -> Project {
        let (track, media, part) = (project.next_id, project.next_id + 1, project.next_id + 2);
        project.next_id += 3;
        project.tracks.push(Track {
            id: track,
            name: "Vocal".into(),
            plugin: None,
            kind: TrackKind::Audio(AudioTrack {
                format: ChannelFormat::Stereo,
                input: Some(2),
                monitor: Monitor::On,
            }),
            state: Arc::default(),
            ..project.tracks[0].clone()
        });
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(crate::audio::Media {
            id: media,
            file: "Vocal 01.wav".into(),
            channels: 2,
            rate: 48_000,
            frames: 96_000,
        });
        parts.tracks.insert(
            track,
            vec![crate::audio::AudioPart {
                id: part,
                media,
                start: 1920,
                offset: 100,
                frames: 9_000,
                muted: true,
                name: "Verse".into(),
                ..Default::default()
            }],
        );
        project
    }

    #[test]
    fn audio_tracks_and_parts_round_trip_and_audio_tracks_hold_no_instrument() {
        let project = with_audio_track(sample());
        project.validate().unwrap();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let decoded = Project::decode(&mut bytes.as_slice()).unwrap();
        assert_eq!(decoded, project);
        let audio = decoded.tracks.last().unwrap();
        assert!(audio.is_audio() && audio.is_source() && !audio.is_instrument());
        let mut lanes = project.clone();
        lanes.tracks.last_mut().unwrap().take_lanes = TakeLanes {
            visible: true,
            lanes: vec![TakeLane::default(); 2],
        };
        lanes
            .validate()
            .expect("T27: audio tracks keep take lanes (autosave)");
        let audio = lanes.tracks.last().unwrap();
        assert_eq!(audio.take_lane_height(0), AUDIO_TAKE_LANE_MIN_HEIGHT);
        assert_eq!(
            lanes.tracks[0].take_lane_height(0),
            TAKE_LANE_DEFAULT_HEIGHT
        );
        assert_eq!(audio.kind.audio().unwrap().format.channels(), 2);

        let mut invalid = project.clone();
        invalid.tracks.last_mut().unwrap().plugin = project.tracks[0].plugin.clone();
        assert!(
            invalid.validate().is_err(),
            "an audio track hosts no instrument"
        );
        let mut invalid = project.clone();
        let track = invalid.tracks.last().unwrap().id;
        let part = Arc::make_mut(&mut invalid.audio_parts)
            .tracks
            .remove(&track)
            .unwrap();
        Arc::make_mut(&mut invalid.audio_parts)
            .tracks
            .insert(project.tracks[0].id, part);
        assert!(
            invalid.validate().is_err(),
            "audio parts live on audio tracks"
        );
    }

    #[test]
    fn content_end_covers_audio_parts_past_the_last_clip() {
        let mut project = Project::default();
        assert_eq!(project.content_end(), 0);
        let parts = Arc::make_mut(&mut project.audio_parts);
        parts.media.push(crate::audio::Media {
            id: 1,
            file: "Long.wav".into(),
            channels: 2,
            rate: 48_000,
            frames: 48_000 * 240,
        });
        parts.tracks.insert(
            2,
            vec![crate::audio::AudioPart {
                id: 3,
                media: 1,
                start: 960,
                offset: 0,
                frames: 48_000 * 240,
                ..Default::default()
            }],
        );
        // Four minutes at the default 120 BPM are 480 quarters after the part's start.
        assert_eq!(project.content_end(), 960 + 480 * crate::timeline::QUARTER);
    }

    #[test]
    fn save_as_copies_the_referenced_media_from_the_open_package() {
        let directory = TemporaryDirectory::new("t14-media-copy").unwrap();
        let project = with_audio_track(sample());
        let first = directory.0.join("First.clef");
        project.save_package(&first, false, None).unwrap();
        let audio = first.join(PACKAGE_AUDIO);
        std::fs::write(audio.join("Vocal 01.wav"), b"take").unwrap();
        std::fs::write(audio.join("Unused.wav"), b"old").unwrap();
        let copy = directory.0.join("Copy.clef");
        project.save_package(&copy, false, Some(&first)).unwrap();
        assert_eq!(
            std::fs::read(copy.join(PACKAGE_AUDIO).join("Vocal 01.wav")).unwrap(),
            b"take"
        );
        assert!(
            !copy.join(PACKAGE_AUDIO).join("Unused.wav").exists(),
            "only referenced media"
        );
        assert!(project.audio_parts.missing(&copy).is_empty());
        // Saving the package onto itself copies nothing and keeps the media.
        project.save_package(&first, true, Some(&first)).unwrap();
        assert!(audio.join("Vocal 01.wav").is_file());
    }

    #[test]
    fn a_failed_swap_restores_the_single_file_and_leaves_no_leftovers() {
        let directory = TemporaryDirectory::new("t14-swap-fail").unwrap();
        let project = sample();
        let legacy = directory.0.join("Old.clef");
        project.save(&legacy, false).unwrap();
        let mut changed = project.clone();
        changed.tracks[0].name = "Organ".into();
        FAIL_PACKAGE_SWAP.store(true, std::sync::atomic::Ordering::Release);
        assert!(changed.save_package(&legacy, true, None).is_err());
        assert!(legacy.is_file(), "the single file is back in place");
        assert_eq!(Project::read(&legacy).unwrap(), project);
        let names: Vec<_> = std::fs::read_dir(&directory.0)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().into_string().unwrap())
            .collect();
        assert_eq!(
            names,
            ["Old.clef"],
            "no staging package or legacy copy is left"
        );
    }

    #[test]
    fn refused_save_keeps_the_single_file() {
        let directory = TemporaryDirectory::new("t14-convert-fail").unwrap();
        let project = sample();
        let legacy = directory.0.join("Old.clef");
        project.save(&legacy, false).unwrap();
        let mut invalid = project.clone();
        invalid.tracks[0].id = 0;
        invalid.tracks.push(invalid.tracks[0].clone());
        assert!(invalid.save_package(&legacy, true, None).is_err());
        assert!(legacy.is_file());
        assert_eq!(Project::read(&legacy).unwrap(), project);
    }

    fn sample() -> Project {
        Project {
            tracks: vec![Track {
                colour: Some(TRACK_COLOURS[0]),
                id: 1,
                name: "Piano".into(),
                plugin: Some(Plugin {
                    path: "/Library/Audio/Plug-Ins/VST3/Piano.vst3".into(),
                    id: "piano".into(),
                    name: "Piano".into(),
                    format: "VST3".into(),
                }),
                instrument_bypassed: false,
                instrument_offline: false,
                record_mode: TrackMode::Global,
                midi_input: MidiRoute::default(),
                mix: Default::default(),
                automation: Default::default(),
                inserts: Vec::new(),
                take_lanes: TakeLanes::default(),
                kind: TrackKind::Instrument,
                output: None,
                sends: Vec::new(),
                state: Arc::from([0, 255, 1, 2]),
            }],
            next_id: 2,
            ..Default::default()
        }
    }

    #[test]
    fn mixer_round_trips_and_older_metadata_opens_at_unity() {
        use crate::mixer::{Channel, Control, Level, Target};
        let mut project = sample();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let header = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let metadata: serde_json::Value = serde_json::from_slice(&bytes[16..16 + header]).unwrap();
        assert!(metadata.get("master").is_none());
        assert!(metadata["tracks"][0].get("mix").is_none());
        let old = Project::decode(&mut bytes.as_slice()).unwrap();
        assert_eq!(old.master, Level::default());
        assert_eq!(old.tracks[0].mix, Channel::default());

        for (control, value) in [
            (Control::Gain, 91),
            (Control::Pan, -52),
            (Control::Width, 178),
            (Control::Fader, -107),
            (Control::Mute, 1),
            (Control::Solo, 1),
        ] {
            project.set_mix(Target::Track(1), control, value).unwrap();
        }
        project.set_mix(Target::Master, Control::Pan, 20).unwrap();
        project
            .set_mix(Target::Master, Control::Fader, -45)
            .unwrap();
        bytes.clear();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        assert!(project.set_mix(Target::Master, Control::Width, 42).is_err());
        project.tracks[0].mix.width = 201;
        assert!(project.write(&mut bytes).is_err());
    }
    #[test]
    fn project_round_trip_keeps_binary_state_and_routing() {
        let mut bytes = Vec::new();
        let project = sample();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        bytes.push(1);
        assert!(Project::decode(&mut bytes.as_slice()).is_err());
    }
    #[test]
    fn retired_default_hues_load_as_their_replacement_and_custom_colours_stay() {
        let mut project = sample();
        project.tracks[0].colour = Some([0x2E, 0x7D, 0x6E]);
        project.tracks.push(Track {
            id: 2,
            colour: Some([0x12, 0x34, 0x56]),
            ..project.tracks[0].clone()
        });
        project.next_id = 3;
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let loaded = Project::decode(&mut bytes.as_slice()).unwrap();
        assert_eq!(
            loaded.tracks.iter().map(|t| t.colour).collect::<Vec<_>>(),
            vec![Some(TRACK_COLOURS[0]), Some([0x12, 0x34, 0x56])]
        );
    }

    #[test]
    fn t53_midi_routes_round_trip_and_version_9_projects_open_on_all_inputs() {
        let mut project = sample();
        project.tracks[0].midi_input = MidiRoute {
            device: Some("drums".into()),
            channel: Some(10),
        };
        project.audio = Some(AudioSettings {
            device: "device".into(),
            midi: vec!["keys".into(), "drums".into()],
            ..AudioSettings::default()
        });
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);

        // A version 9 project has no route and stores its one MIDI input as a string.
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), 9.into());
        object["tracks"][0]
            .as_object_mut()
            .unwrap()
            .remove("midi_input");
        object["audio_override"]["midi"] = "keys".into();
        let v9 = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let v9 = Project::decode(&mut v9.as_slice()).unwrap();
        assert_eq!(v9.version, PROJECT_VERSION);
        assert!(v9.tracks[0].midi_input.is_all());
        assert_eq!(v9.audio.unwrap().midi, vec!["keys".to_owned()]);
        let none: AudioSettings = serde_json::from_value(serde_json::json!({
            "device": "", "pair": [0, 1], "midi": "", "rate": 48000, "buffer": 256
        }))
        .unwrap();
        assert!(none.midi.is_empty());
    }

    #[test]
    fn t53_invalid_midi_routes_and_input_lists_are_rejected() {
        let mut project = sample();
        project.tracks[0].midi_input.channel = Some(17);
        assert!(project.validate().is_err());
        project.tracks[0].midi_input.channel = Some(0);
        assert!(project.validate().is_err());
        project.tracks[0].midi_input = MidiRoute {
            device: Some(String::new()),
            channel: None,
        };
        assert!(project.validate().is_err());
        project.tracks[0].midi_input = MidiRoute::default();
        project.validate().unwrap();
        let mut settings = AudioSettings {
            midi: vec!["a".into(), "a".into()],
            ..AudioSettings::default()
        };
        assert!(settings.validate().is_err());
        settings.midi = (0..=MAX_MIDI_INPUTS).map(|n| n.to_string()).collect();
        assert!(settings.validate().is_err());
        settings.midi.pop();
        settings.validate().unwrap();
    }

    #[test]
    fn the_project_format_round_trips_and_version_6_projects_get_the_default() {
        let mut project = sample();
        project.format = ProjectFormat {
            bits: BitDepth::Float32,
            counter: SecondCounter::Smpte,
            smpte_fps: 30,
            second_ruler: Some(SecondCounter::Samples),
        };
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), 6.into());
        object.remove("format");
        let original = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let legacy = Project::decode(&mut original.as_slice()).unwrap();
        assert_eq!(legacy.version, PROJECT_VERSION);
        assert_eq!(legacy.format, ProjectFormat::default());
        assert_eq!(legacy.format.bits, BitDepth::Int24);
        // A version 7 project (T41 round 2) has no second ruler: it loads hidden.
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), 7.into());
        object.insert(
            "format".into(),
            serde_json::json!({"bits": "Float32", "counter": "Smpte", "smpte_fps": 30}),
        );
        let v7 = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let v7 = Project::decode(&mut v7.as_slice()).unwrap();
        assert_eq!(v7.format.second_ruler, None);
        assert_eq!(v7.format.smpte_fps, 30);
        project.format.smpte_fps = 29;
        assert!(project.validate().is_err());
    }

    #[test]
    fn version_5_projects_get_colours_in_order_and_default_views() {
        let mut project = sample();
        project.tracks.push(Track {
            id: 2,
            name: "Bass".into(),
            plugin: None,
            state: Arc::default(),
            colour: Some(TRACK_COLOURS[4]),
            ..project.tracks[0].clone()
        });
        project.next_id = 3;
        project.arrangement_view.track_height = 96;
        project.piano_roll_view = PianoRollView {
            zoom_milli: 120_000,
            row_height: 18,
        };
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), 5.into());
        object.remove("piano_roll_view");
        object["arrangement_view"]
            .as_object_mut()
            .unwrap()
            .remove("track_height");
        for track in object["tracks"].as_array_mut().unwrap() {
            track.as_object_mut().unwrap().remove("colour");
        }
        let original = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let legacy = Project::decode(&mut original.as_slice()).unwrap();
        assert_eq!(legacy.version, PROJECT_VERSION);
        assert_eq!(
            legacy.tracks.iter().map(|t| t.colour).collect::<Vec<_>>(),
            vec![Some(TRACK_COLOURS[0]), Some(TRACK_COLOURS[1])]
        );
        assert_eq!(legacy.arrangement_view.track_height, DEFAULT_TRACK_HEIGHT);
        assert_eq!(legacy.piano_roll_view, PianoRollView::default());
        project.arrangement_view.track_height = 400;
        assert!(project.validate().is_err());
        project.arrangement_view.track_height = 24;
        project.piano_roll_view.row_height = 5;
        assert!(project.validate().is_err());
    }
    #[test]
    fn new_tracks_cycle_the_nine_hues() {
        assert_eq!(next_track_colour(0), TRACK_COLOURS[0]);
        assert_eq!(current_track_colour([0x2E, 0x7D, 0x6E]), TRACK_COLOURS[0]);
        assert_eq!(current_track_colour([0xB0, 0x6A, 0x7C]), TRACK_COLOURS[8]);
        assert_eq!(current_track_colour([0x5E, 0x8F, 0x62]), [0x5E, 0x8F, 0x62]);
        assert_eq!(current_track_colour([1, 2, 3]), [1, 2, 3]);
        assert_eq!(next_track_colour(8), TRACK_COLOURS[8]);
        assert_eq!(next_track_colour(9), TRACK_COLOURS[0]);
    }
    #[test]
    fn timeline_options_round_trip_and_older_v2_projects_get_defaults() {
        use crate::timeline::{StopMode, Tempo};
        let mut project = sample();
        project.timeline.changes.push(Tempo {
            bar: 9,
            bpm: 107,
            beats: 7,
            unit: 8,
        });
        project.timeline.loop_range = [1200, 10_500];
        project.timeline.looping = true;
        project.timeline.click = true;
        project.timeline.count_in = 1;
        project.timeline.stop_mode = StopMode::ReturnToPlayStart;
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        metadata.as_object_mut().unwrap().remove("timeline");
        let original = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let legacy = Project::decode(&mut original.as_slice()).unwrap();
        assert_eq!(legacy.timeline, Timeline::default());
        assert_eq!(legacy.tracks, project.tracks);
        project.timeline.changes[1].bar = 1;
        assert!(project.validate().is_err());
        project.timeline.changes.pop();
        project.timeline.loop_range = [15, 14];
        assert!(project.validate().is_err());
    }
    #[test]
    fn midi_modes_takes_and_sections_round_trip_and_migrate_v2() {
        use crate::midi::{Event, Message, Mode};
        let mut project = sample();
        project.record_mode = Mode::NewTake;
        let track = project.tracks[0].id;
        let midi = Arc::make_mut(&mut project.midi);
        midi.record(
            track,
            Mode::NewTake,
            [0, 240],
            (0..2)
                .map(|value| {
                    vec![Event {
                        tick: 100,
                        order: 0,
                        message: Message::Control([0xb1, 1, value]),
                    }]
                })
                .collect(),
            false,
        )
        .unwrap();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let decoded = Project::decode(&mut bytes.as_slice()).unwrap();
        assert_eq!(decoded, project);
        assert_eq!(decoded.record_mode, Mode::NewTake);
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), serde_json::json!(2));
        object.remove("record_mode");
        object["midi"]
            .as_object_mut()
            .unwrap()
            .insert("mode".into(), serde_json::json!("NewTake"));
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let migrated = Project::decode(&mut old.as_slice()).unwrap();
        assert_eq!(migrated.version, PROJECT_VERSION);
        assert_eq!(migrated.record_mode, Mode::NewTake);
        assert_eq!(migrated.midi.mode, Mode::Merge);
        assert_eq!(migrated.midi.clips(track), project.midi.clips(track));
        metadata.as_object_mut().unwrap().remove("midi").unwrap();
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        assert!(
            Project::decode(&mut old.as_slice())
                .unwrap()
                .midi
                .is_default()
        );
    }

    #[test]
    fn oversized_truncated_and_future_projects_are_rejected() {
        let mut bytes = Vec::new();
        sample().write(&mut bytes).unwrap();
        assert!(Project::decode(&mut &bytes[..bytes.len() - 1]).is_err());
        bytes[12..16].copy_from_slice(&u32::MAX.to_le_bytes());
        assert!(Project::decode(&mut bytes.as_slice()).is_err());
        let mut project = sample();
        project.version = PROJECT_VERSION + 1;
        assert!(project.write(&mut Vec::new()).is_err());
    }
    #[test]
    fn failed_save_preserves_the_previous_project_and_cleans_temporary_file() {
        let directory = TemporaryDirectory::new("save-test").unwrap();
        let path = directory.0.join("Music.clef");
        let project = sample();
        project.save(&path, false).unwrap();
        let mut changed = project.clone();
        changed.tracks.first_mut().unwrap().name = "Changed".into();
        assert!(changed.save(&path, false).is_err());
        assert_eq!(Project::read(&path).unwrap(), project);
        changed.version = PROJECT_VERSION + 1;
        assert!(changed.save(&path, true).is_err());
        assert_eq!(Project::read(&path).unwrap(), project);
        changed.version = PROJECT_VERSION;
        changed.save(&path, true).unwrap();
        assert_eq!(Project::read(&path).unwrap(), changed);
        assert_eq!(std::fs::read_dir(&directory.0).unwrap().count(), 1);
    }
    #[test]
    fn partial_writer_failure_does_not_succeed() {
        struct FailingWriter;
        impl Write for FailingWriter {
            fn write(&mut self, _: &[u8]) -> std::io::Result<usize> {
                Err(std::io::Error::other("disk full"))
            }
            fn flush(&mut self) -> std::io::Result<()> {
                Ok(())
            }
        }
        assert!(sample().write(&mut FailingWriter).is_err());
    }
    fn container(magic: &[u8; 8], metadata: &[u8], payload: &[u8]) -> Vec<u8> {
        let mut bytes = magic.to_vec();
        bytes.extend_from_slice(&(metadata.len() as u32).to_le_bytes());
        bytes.extend_from_slice(&(payload.len() as u32).to_le_bytes());
        bytes.extend_from_slice(metadata);
        bytes.extend_from_slice(payload);
        bytes
    }
    #[test]
    fn legacy_migration_preserves_all_state_and_never_modifies_the_source() {
        let directory = TemporaryDirectory::new("v1-migration").unwrap();
        let metadata = serde_json::json!({"version":1,"audio":AudioSettings::default(),"track":{
            "name":"Legacy piano","plugin":sample().tracks[0].plugin}});
        let original = container(
            b"CLEFPRJ1",
            &serde_json::to_vec(&metadata).unwrap(),
            &[0, 255, 42],
        );
        let path = directory.0.join("Legacy.clef");
        std::fs::write(&path, &original).unwrap();
        let project = Project::read(&path).unwrap();
        assert_eq!(project.version, PROJECT_VERSION);
        assert_eq!(project.tracks[0].id, 1);
        assert_eq!(*project.tracks[0].state, [0, 255, 42]);
        assert_eq!(std::fs::read(&path).unwrap(), original);
        let copy = directory.0.join("Migrated.clef");
        project.save(&copy, false).unwrap();
        assert_eq!(Project::read(&copy).unwrap(), project);
        assert_eq!(std::fs::read(&path).unwrap(), original);
        let empty = serde_json::json!({"version":1,"audio":AudioSettings::default(),"track":null});
        assert!(
            Project::decode(
                &mut container(b"CLEFPRJ1", &serde_json::to_vec(&empty).unwrap(), &[]).as_slice()
            )
            .unwrap()
            .tracks
            .is_empty()
        );
    }
    #[test]
    fn distinct_states_order_and_identity_survive_multitrack_roundtrip() {
        let mut project = sample();
        for id in 2..=8 {
            let mut track = project.tracks[0].clone();
            track.id = id;
            track.name = format!("Track {id}");
            track.state = vec![id as u8; id as usize].into();
            project.tracks.push(track);
        }
        project.next_id = 9;
        project.tracks.reverse();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        project.tracks[1].id = project.tracks[0].id;
        assert!(project.validate().is_err());
    }
    #[test]
    fn state_table_and_duplicate_json_fields_are_rejected() {
        let project = sample();
        let mut value = serde_json::to_value(&project).unwrap();
        value["state_lengths"] = serde_json::json!([1]);
        let bad = container(b"CLEFPRJ2", &serde_json::to_vec(&value).unwrap(), &[1, 2]);
        assert!(Project::decode(&mut bad.as_slice()).is_err());
        let mut raw = serde_json::to_string(&value).unwrap();
        raw.insert_str(1, "\"version\":2,");
        assert!(
            Project::decode(&mut container(b"CLEFPRJ2", raw.as_bytes(), &[1]).as_slice()).is_err()
        );
        value["tracks"][0]["plugin"] = serde_json::Value::Null;
        assert!(
            Project::decode(
                &mut container(b"CLEFPRJ2", &serde_json::to_vec(&value).unwrap(), &[1]).as_slice()
            )
            .is_err()
        );
    }
    #[test]
    fn empty_and_maximum_track_sessions_round_trip_and_invalid_tables_are_rejected() {
        for count in [0, 8, MAX_TRACKS] {
            let project = Project {
                tracks: (1..=count as u64)
                    .map(|id| Track {
                        colour: Some(TRACK_COLOURS[0]),
                        id,
                        name: format!("Track {id}"),
                        plugin: None,
                        instrument_bypassed: false,
                        instrument_offline: false,
                        record_mode: TrackMode::Global,
                        midi_input: MidiRoute::default(),
                        mix: Default::default(),
                        automation: Default::default(),
                        inserts: Vec::new(),
                        take_lanes: TakeLanes::default(),
                        kind: TrackKind::Instrument,
                        output: None,
                        sends: Vec::new(),
                        state: Default::default(),
                    })
                    .collect(),
                next_id: count as u64 + 1,
                ..Default::default()
            };
            let mut bytes = Vec::new();
            project.write(&mut bytes).unwrap();
            assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        }
        let mut project = sample();
        project.tracks.push(project.tracks[0].clone());
        assert!(project.validate().is_err());
        let mut value = serde_json::to_value(sample()).unwrap();
        value
            .as_object_mut()
            .unwrap()
            .insert("state_lengths".into(), serde_json::json!([3]));
        let bytes = container(MAGIC, &serde_json::to_vec(&value).unwrap(), &[1, 2, 3, 4]);
        assert!(Project::decode(&mut bytes.as_slice()).is_err());
        value["state_lengths"] = serde_json::json!([4]);
        value["unknown"] = true.into();
        let bytes = container(MAGIC, &serde_json::to_vec(&value).unwrap(), &[1, 2, 3, 4]);
        assert!(Project::decode(&mut bytes.as_slice()).is_err());
    }
    #[test]
    fn record_modes_and_take_lanes_round_trip_and_validate() {
        let mut project = sample();
        project.record_mode = Mode::Replace;
        project.tracks[0].record_mode = TrackMode::NewTake;
        project.tracks[0].take_lanes = TakeLanes {
            visible: true,
            lanes: vec![
                TakeLane {
                    name: Some("Close".into()),
                    height: 64,
                },
                TakeLane::default(),
            ],
        };
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);
        project.tracks[0].take_lanes.lanes[0].height = 23;
        assert!(project.validate().is_err());
        project.tracks[0].take_lanes.lanes[0].height = 26;
        assert!(project.validate().is_err());
        project.tracks[0].take_lanes.lanes[0].height = 48;
        assert!(project.validate().is_ok());
        project.tracks[0].take_lanes.lanes[0].name = Some("   ".into());
        assert!(project.validate().is_err());
    }

    #[test]
    fn v2_without_take_fields_migrates_to_global_and_hidden_lanes() {
        let project = sample();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), serde_json::json!(2));
        object.remove("record_mode");
        for track in object["tracks"].as_array_mut().unwrap() {
            let track = track.as_object_mut().unwrap();
            track.remove("record_mode");
            track.remove("take_lanes");
        }
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let migrated = Project::decode(&mut old.as_slice()).unwrap();
        assert_eq!(migrated.version, PROJECT_VERSION);
        assert_eq!(migrated.record_mode, Mode::Merge);
        assert_eq!(migrated.tracks[0].record_mode, TrackMode::Global);
        assert!(!migrated.tracks[0].take_lanes.visible);
        assert!(migrated.tracks[0].take_lanes.lanes.is_empty());
        assert!(migrated.tracks[0].inserts.is_empty());
        assert!(migrated.master_inserts.is_empty());
    }
    #[test]
    fn bus_output_and_sends_round_trip_and_reject_invalid_routing() {
        let mut project = sample();
        project.tracks.push(Track {
            colour: Some(TRACK_COLOURS[0]),
            id: 2,
            name: "Reverb".into(),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: TrackMode::Global,
            midi_input: MidiRoute::default(),
            mix: Default::default(),
            automation: Default::default(),
            inserts: Vec::new(),
            take_lanes: TakeLanes::default(),
            kind: TrackKind::Bus,
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        });
        project.tracks[0].output = Some(2);
        project.tracks[0].sends.push(Send {
            id: 3,
            target: 2,
            level: -60,
            pre: false,
            enabled: true,
        });
        project.next_id = 4;
        project.validate().unwrap();
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap(), project);

        let mut duplicate = project.clone();
        duplicate.tracks[0].sends.push(Send {
            id: 4,
            target: 2,
            level: 0,
            pre: true,
            enabled: true,
        });
        duplicate.next_id = 5;
        assert!(duplicate.validate().is_err());

        let mut wrong_output = project.clone();
        wrong_output.tracks[0].output = Some(1);
        assert!(wrong_output.validate().is_err());

        let mut bus_plugin = project.clone();
        bus_plugin.tracks[1].plugin = sample().tracks[0].plugin.clone();
        assert!(bus_plugin.validate().is_err());

        let mut bus_send = project.clone();
        bus_send.tracks[1].sends.push(Send {
            id: 4,
            target: 2,
            level: 0,
            pre: false,
            enabled: true,
        });
        bus_send.next_id = 5;
        assert!(bus_send.validate().is_err());
    }

    #[test]
    fn v3_metadata_migrates_to_v4_defaults() {
        let mut bytes = Vec::new();
        sample().write(&mut bytes).unwrap();
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        metadata["version"] = serde_json::json!(3);
        for track in metadata["tracks"].as_array_mut().unwrap() {
            let track = track.as_object_mut().unwrap();
            track.remove("kind");
            track.remove("output");
            track.remove("sends");
        }
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let migrated = Project::decode(&mut old.as_slice()).unwrap();
        assert_eq!(migrated.version, PROJECT_VERSION);
        assert_eq!(migrated.tracks[0].kind, TrackKind::Instrument);
        assert_eq!(migrated.tracks[0].output, None);
        assert!(migrated.tracks[0].sends.is_empty());
    }

    #[test]
    fn shared_instrument_state_keeps_the_container_byte_identical() {
        let mut project = sample();
        let plugin = project.tracks[0].plugin.clone().unwrap();
        project.tracks[0].inserts = vec![Insert {
            id: 2,
            plugin,
            bypassed: false,
            state: Arc::from([7, 8, 9]),
        }];
        project.next_id = 3;
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        // The pre-Arc container: header, metadata, then raw track states and insert states.
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let expected = container(MAGIC, &bytes[16..16 + length], &[0, 255, 1, 2, 7, 8, 9]);
        assert_eq!(bytes, expected);
        let decoded = Project::decode(&mut bytes.as_slice()).unwrap();
        assert_eq!(*decoded.tracks[0].state, [0, 255, 1, 2]);
        let snapshot = decoded.clone();
        assert!(Arc::ptr_eq(
            &snapshot.tracks[0].state,
            &decoded.tracks[0].state
        ));
        let mut again = Vec::new();
        decoded.write(&mut again).unwrap();
        assert_eq!(again, bytes);

        // Projects written by earlier builds re-encode to the same bytes when present locally.
        let fixtures = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../validation-output");
        for entry in std::fs::read_dir(fixtures).into_iter().flatten().flatten() {
            let path = entry.path();
            if path.extension().is_none_or(|extension| extension != "clef") {
                continue;
            }
            // T14: a fixture saved since then is a package; compare its state file.
            let original = std::fs::read(state_path(&path)).unwrap();
            let Ok(project) = Project::decode(&mut original.as_slice()) else {
                continue;
            };
            let metadata = &original
                [16..16 + u32::from_le_bytes(original[8..12].try_into().unwrap()) as usize];
            let state = &original[16 + metadata.len()..];
            let mut written = Vec::new();
            project.write(&mut written).unwrap();
            let length = u32::from_le_bytes(written[8..12].try_into().unwrap()) as usize;
            assert_eq!(&written[16 + length..], state, "{}", path.display());
        }
    }

    #[test]
    fn audio_is_an_explicit_override_and_legacy_audio_blocks_are_ignored() {
        let mut project = sample();
        project.audio = None;
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let metadata: serde_json::Value = serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        assert!(metadata.get("audio").is_none() && metadata.get("audio_override").is_none());
        assert_eq!(Project::decode(&mut bytes.as_slice()).unwrap().audio, None);

        let override_settings = AudioSettings {
            device: "device".into(),
            midi: vec!["midi".into()],
            ..AudioSettings::default()
        };
        project.audio = Some(override_settings.clone());
        let mut bytes = Vec::new();
        project.write(&mut bytes).unwrap();
        assert_eq!(
            Project::decode(&mut bytes.as_slice()).unwrap().audio,
            Some(override_settings.clone())
        );

        let length = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
        let mut metadata: serde_json::Value =
            serde_json::from_slice(&bytes[16..16 + length]).unwrap();
        let object = metadata.as_object_mut().unwrap();
        object.insert("version".into(), serde_json::json!(4));
        let saved = object.remove("audio_override").unwrap();
        object.insert("audio".into(), saved);
        let old = container(
            MAGIC,
            &serde_json::to_vec(&metadata).unwrap(),
            &bytes[16 + length..],
        );
        let migrated = Project::decode(&mut old.as_slice()).unwrap();
        assert_eq!(migrated.version, PROJECT_VERSION);
        assert_eq!(
            migrated.audio, None,
            "a version 4 audio block is not an override"
        );
    }
}
