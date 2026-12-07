//! T53: an instrument track's MIDI input route: its labels and its Input and Channel controls.
use crate::app::App;
use crate::primitives::{
    menu_button::{choice, menu_button},
    text,
};
use clef_audio_io::Devices;
use clef_model::project::{MidiRoute, Track};
use clef_session::{Action, Snapshot};
use eframe::egui;

/// A device's name: its connected name, else "MIDI input".
fn device_name(id: &str, devices: &Devices) -> String {
    devices
        .midi
        .iter()
        .find(|(present, _)| present == id)
        .map_or_else(|| "MIDI input".to_owned(), |(_, name)| name.clone())
}

/// Whether the running audio has the device open (always true while audio is off, when
/// nothing can be said yet).
fn device_open(id: &str, view: &Snapshot) -> bool {
    view.audio.is_none()
        || view
            .midi_inputs
            .iter()
            .any(|(input, open)| input == id && *open)
}

/// The input half of a route: "All inputs", a device, or "<device> · Unavailable".
pub fn input_label(route: &MidiRoute, view: &Snapshot, devices: &Devices) -> String {
    match &route.device {
        None => "All inputs".into(),
        Some(id) if device_open(id, view) => device_name(id, devices),
        Some(id) => format!("{} · Unavailable", device_name(id, devices)),
    }
}

/// The channel half of a route: "All channels" or "Ch 10".
pub fn channel_label(channel: Option<u8>) -> String {
    channel.map_or_else(|| "All channels".into(), |channel| format!("Ch {channel}"))
}

/// The whole route (R14): "All inputs · All channels", "Drums · Ch 10",
/// "Drums · Unavailable".
pub fn route_label(route: &MidiRoute, view: &Snapshot, devices: &Devices) -> String {
    let input = input_label(route, view, devices);
    if input.ends_with("Unavailable") {
        input
    } else {
        format!("{input} · {}", channel_label(route.channel))
    }
}

impl App {
    /// T53 R14: the Input and Channel menu buttons of an instrument track. The menu lists All
    /// inputs and the enabled devices; an armed track keeps its route while it records.
    pub(crate) fn midi_route_controls(&mut self, ui: &mut egui::Ui, track: &Track) {
        let route = track.midi_input.clone();
        let enabled = !(self.view.recording && self.view.armed.contains(&track.id))
            && self.busy_since.is_none();
        let enabled_inputs: Vec<String> = self
            .view
            .audio
            .as_ref()
            .or(self.view.project.audio.as_ref())
            .or(self.view.audio_preferences.as_ref())
            .map(|audio| audio.midi.clone())
            .unwrap_or_default();
        let (_, chosen) = menu_button(
            ui,
            ("midi-input-device", track.id),
            "Input",
            Some("MIDI input"),
            &input_label(&route, &self.view, &self.devices),
            enabled,
            |ui| {
                if choice(ui, "All inputs", route.device.is_none()) {
                    return Some(None);
                }
                let mut ids = enabled_inputs.clone();
                // A saved device that is no longer enabled stays listed while chosen.
                if let Some(current) = &route.device
                    && !ids.contains(current)
                {
                    ids.push(current.clone());
                }
                ids.into_iter()
                    .find(|id| {
                        let label = input_label(
                            &MidiRoute {
                                device: Some(id.clone()),
                                channel: None,
                            },
                            &self.view,
                            &self.devices,
                        );
                        choice(ui, &label, route.device.as_ref() == Some(id))
                    })
                    .map(Some)
            },
        );
        let mut next = route.clone();
        if let Some(Some(device)) = chosen {
            next.device = device;
        }
        let (_, chosen) = menu_button(
            ui,
            ("midi-input-channel", track.id),
            "Channel",
            Some("MIDI channel"),
            &channel_label(route.channel),
            enabled,
            |ui| {
                if choice(ui, "All channels", route.channel.is_none()) {
                    return Some(None);
                }
                (1..=16_u8)
                    .find(|&channel| {
                        choice(
                            ui,
                            &channel_label(Some(channel)),
                            route.channel == Some(channel),
                        )
                    })
                    .map(Some)
            },
        );
        if let Some(Some(channel)) = chosen {
            next.channel = channel;
        }
        if enabled_inputs.is_empty() {
            text::caption(ui, "Enable MIDI inputs in Audio/MIDI Settings.");
        }
        if next != route && enabled {
            self.send(Action::SetMidiInput(track.id, next));
        }
    }
}
