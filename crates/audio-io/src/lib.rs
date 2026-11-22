use clef_model::{Result, project::AudioSettings};
pub use cpal::SupportedBufferSize;
use cpal::traits::{DeviceTrait, HostTrait};

pub fn buffer_supported(supported: &cpal::SupportedBufferSize, frames: u32) -> bool {
    frames > 0
        && match supported {
            cpal::SupportedBufferSize::Range { min, max } => (*min..=*max).contains(&frames),
            cpal::SupportedBufferSize::Unknown => true,
        }
}

pub struct Configuration {
    pub device: cpal::Device,
    /// T14: the device to record from, and whether it is a different device than `device`.
    pub input: Option<(cpal::Device, bool)>,
    pub pair: [usize; 2],
    pub midi_index: Option<usize>,
    pub midi_id: Option<String>,
    pub rate: u32,
    pub buffer: u32,
}

#[derive(Clone, Default)]
pub struct Devices {
    pub audio: Vec<AudioDevice>,
    /// T14: devices that can record, with their input channel count.
    pub inputs: Vec<InputDevice>,
    pub midi: Vec<(String, String)>,
    /// The macOS default output device, when there is one.
    pub default_output: Option<String>,
}
#[derive(Clone)]
pub struct AudioDevice {
    pub id: String,
    pub name: String,
    pub configurations: Vec<AudioRange>,
    /// The sample rate the device currently runs at, when the backend reports it.
    pub current_rate: Option<u32>,
}
/// T14: an audio input device.
#[derive(Clone)]
pub struct InputDevice {
    pub id: String,
    pub name: String,
    /// The most input channels a 32-bit float configuration offers.
    pub channels: u16,
    pub min_rate: u32,
    pub max_rate: u32,
}
#[derive(Clone)]
pub struct AudioRange {
    pub channels: u16,
    pub min_rate: u32,
    pub max_rate: u32,
    pub buffer: cpal::SupportedBufferSize,
}
impl AudioRange {
    pub fn supports(&self, settings: &AudioSettings) -> bool {
        (self.min_rate..=self.max_rate).contains(&settings.rate)
            && settings.pair.iter().all(|n| *n < self.channels as usize)
            && buffer_supported(&self.buffer, settings.buffer)
    }
}
impl Devices {
    pub fn enumerate() -> Result<Self> {
        let mut audio = Vec::new();
        for device in cpal::default_host().output_devices()? {
            let configurations = device
                .supported_output_configs()?
                .filter(|c| c.sample_format() == cpal::SampleFormat::F32)
                .map(|c| AudioRange {
                    channels: c.channels(),
                    min_rate: c.min_sample_rate(),
                    max_rate: c.max_sample_rate(),
                    buffer: *c.buffer_size(),
                })
                .collect();
            audio.push(AudioDevice {
                id: device.id()?.to_string(),
                name: device.description()?.name().into(),
                configurations,
                current_rate: device
                    .default_output_config()
                    .ok()
                    .map(|config| config.sample_rate()),
            });
        }
        let mut inputs = Vec::new();
        for device in cpal::default_host().input_devices()? {
            let configurations: Vec<_> = device
                .supported_input_configs()?
                .filter(|c| c.sample_format() == cpal::SampleFormat::F32)
                .collect();
            let Some(channels) = configurations.iter().map(|c| c.channels()).max() else {
                continue;
            };
            inputs.push(InputDevice {
                id: device.id()?.to_string(),
                name: device.description()?.name().into(),
                channels,
                min_rate: configurations
                    .iter()
                    .map(|c| c.min_sample_rate())
                    .min()
                    .unwrap_or(0),
                max_rate: configurations
                    .iter()
                    .map(|c| c.max_sample_rate())
                    .max()
                    .unwrap_or(0),
            });
        }
        let default_output = cpal::default_host()
            .default_output_device()
            .and_then(|device| device.id().ok())
            .map(|id| id.to_string());
        let input = midir::MidiInput::new("Clef device list")?;
        let midi = input
            .ports()
            .iter()
            .map(|p| Ok((p.id(), input.port_name(p)?)))
            .collect::<Result<Vec<_>>>()?;
        Ok(Self {
            audio,
            inputs,
            midi,
            default_output,
        })
    }
    pub fn validate(&self, settings: &AudioSettings) -> Result<()> {
        let device = self
            .audio
            .iter()
            .find(|d| d.id == settings.device)
            .ok_or("audio device unavailable; choose it in Audio/MIDI Settings")?;
        if !device.configurations.iter().any(|c| c.supports(settings)) {
            return Err("unsupported sample rate, stereo pair or buffer; choose supported values in Settings".into());
        }
        // T39: MIDI input is optional; a missing one is reported when audio starts.
        if !settings.midi.is_empty() && !self.midi.iter().any(|(id, _)| id == &settings.midi) {
            return Err("MIDI input unavailable; choose it in Audio/MIDI Settings".into());
        }
        Ok(())
    }
}

pub fn print_devices() -> Result<()> {
    for (index, device) in cpal::default_host().output_devices()?.enumerate() {
        println!("Audio output {index}: {}", device.description()?);
        for config in device.supported_output_configs()? {
            println!("  {config:?}");
        }
    }
    let midi = midir::MidiInput::new("Clef T02 device enumeration")?;
    for (index, port) in midi.ports().iter().enumerate() {
        println!("MIDI input {index}: {}", midi.port_name(port)?);
    }
    Ok(())
}

pub fn output_by_index(index: usize) -> Result<cpal::Device> {
    cpal::default_host()
        .output_devices()?
        .nth(index)
        .ok_or_else(|| "audio output index unavailable; enumerate devices again".into())
}

pub fn output_by_id(id: &str) -> Result<cpal::Device> {
    cpal::default_host()
        .device_by_id(&id.parse()?)
        .ok_or_else(|| "audio device disconnected".into())
}

/// T14: the input device with `id`.
pub fn input_by_id(id: &str) -> Result<cpal::Device> {
    cpal::default_host()
        .device_by_id(&id.parse()?)
        .ok_or_else(|| "audio input device disconnected".into())
}

/// T14: the input channel count of the 32-bit float configuration that runs at `rate`.
pub fn input_channels(device: &cpal::Device, rate: u32) -> Result<Option<u16>> {
    Ok(device
        .supported_input_configs()?
        .filter(|config| {
            config.sample_format() == cpal::SampleFormat::F32
                && config.min_sample_rate() <= rate
                && config.max_sample_rate() >= rate
        })
        .map(|config| config.channels())
        .max())
}

/// T14: capture interleaved input; `receive` gets the samples and how many frames ago (at
/// `rate`) the first one entered the device.
pub fn input_stream(
    device: &cpal::Device,
    channels: u16,
    rate: u32,
    mut receive: impl FnMut(&[f32], u64) + Send + 'static,
    mut error: impl FnMut() + Send + 'static,
) -> Result<Stream> {
    Ok(device.build_input_stream(
        cpal::StreamConfig {
            channels,
            sample_rate: rate,
            buffer_size: cpal::BufferSize::Default,
        },
        move |data: &[f32], info: &cpal::InputCallbackInfo| {
            let time = info.timestamp();
            let age = time.callback.duration_since(time.capture);
            let frames = (age.as_nanos() * u128::from(rate) / 1_000_000_000)
                .min(u128::from(u64::MAX)) as u64;
            receive(data, frames);
        },
        move |_| error(),
        None,
    )?)
}

pub use cpal::traits::StreamTrait;
pub use cpal::{Device, Stream};
pub use midir::MidiInputConnection;

pub fn output_channels(
    device: &cpal::Device,
    pair: [usize; 2],
    rate: u32,
    buffer: u32,
) -> Result<Option<u16>> {
    Ok(device
        .supported_output_configs()?
        .find(|config| {
            config.sample_format() == cpal::SampleFormat::F32
                && config.min_sample_rate() <= rate
                && config.max_sample_rate() >= rate
                && buffer_supported(config.buffer_size(), buffer)
                && pair
                    .iter()
                    .all(|channel| *channel < usize::from(config.channels()))
        })
        .map(|config| config.channels()))
}

pub fn describe_output(device: &cpal::Device) -> Result<cpal::DeviceDescription> {
    Ok(device.description()?)
}

pub fn output_stream(
    device: &cpal::Device,
    channels: u16,
    rate: u32,
    buffer: u32,
    mut fill: impl FnMut(&mut [f32]) + Send + 'static,
    error: impl FnMut() + Send + 'static,
) -> Result<Stream> {
    timed_output_stream(
        device,
        channels,
        rate,
        buffer,
        move |data, _| fill(data),
        error,
    )
}

pub fn timed_output_stream(
    device: &cpal::Device,
    channels: u16,
    rate: u32,
    buffer: u32,
    mut fill: impl FnMut(&mut [f32], u64) + Send + 'static,
    mut error: impl FnMut() + Send + 'static,
) -> Result<Stream> {
    Ok(device.build_output_stream(
        cpal::StreamConfig {
            channels,
            sample_rate: rate,
            buffer_size: cpal::BufferSize::Fixed(buffer),
        },
        move |data, info| {
            let time = info.timestamp();
            let lag = time.playback.duration_since(time.callback);
            let frames = (lag.as_nanos() * u128::from(rate) / 1_000_000_000)
                .min(u128::from(u64::MAX)) as u64;
            fill(data, frames);
        },
        move |_| error(),
        None,
    )?)
}

pub fn midi_input(
    client: &str,
    connection: &str,
    id: Option<&str>,
    index: Option<usize>,
    announce: bool,
    mut receive: impl FnMut(&[u8]) + Send + 'static,
) -> Result<MidiInputConnection<()>> {
    let mut input = midir::MidiInput::new(client)?;
    input.ignore(midir::Ignore::None);
    let ports = input.ports();
    let port = if let Some(id) = id {
        ports.into_iter().find(|port| port.id() == id)
    } else {
        index.and_then(|index| ports.get(index).cloned())
    };
    let port = port.ok_or(if announce {
        "selected MIDI input unavailable"
    } else {
        "MIDI input unavailable"
    })?;
    if announce {
        println!("MIDI input: {}", input.port_name(&port)?);
    }
    Ok(input.connect(&port, connection, move |_, bytes, _| receive(bytes), ())?)
}

#[cfg(test)]
mod tests {
    #[test]
    #[ignore = "lists the audio hardware of this machine"]
    fn native_t14_lists_input_devices() {
        let devices = super::Devices::enumerate().unwrap();
        for input in &devices.inputs {
            eprintln!(
                "input: {} · {} ch · {}–{} Hz",
                input.name, input.channels, input.min_rate, input.max_rate
            );
        }
        assert!(devices.inputs.iter().all(|input| input.channels > 0));
    }
}
