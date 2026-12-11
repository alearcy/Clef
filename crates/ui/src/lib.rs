use app::App;
mod launch;
use app::dialogs::FormatDialog;
use app::files::{FileMode, FilePicker};
use app::project::{Confirm, Transition};
use app::tracks::{NewKind, NewTracks};
use app::workspace::panel_viewport;
pub use launch::run;
use launch::{QuitGate, clef_take_quit_request};
mod app;
mod control;
use clef_model::{
    Plugin, Result,
    midi::CompEdit,
    project::{self, AudioSettings, TrackMode},
};
use clef_plugin_host::{
    catalog::{self, Catalog},
    quarantine,
};
use clef_session::{Action, Backend, Devices, Snapshot, TransportAction};
pub use control::run_regression;
use eframe::egui::{self, Key, KeyboardShortcut, Modifiers};
use std::{
    path::PathBuf,
    sync::mpsc,
    time::{Duration, Instant},
};
mod arrangement;
mod audio_import;
mod audio_parts;
mod audio_takes;
mod commands;
mod edit_tools;
mod menus;
mod midi_route;
mod palette;
mod primitives;
use commands::{Command, Context, Keymap};
#[doc(hidden)]
pub mod gallery;
mod mixer;
mod paint;
mod piano_roll;
mod startup;
mod theme;
use primitives::{
    list_row::ListRow,
    menu_button::{choice, menu_button},
    notice_box::{NoticeBox, Outcome},
    search_field::SearchField,
    text,
    text_button::TextButton,
    text_field::TextField,
    window_frame::{self, DialogKey, ToolWindow},
};
mod transport;
mod waveforms;

#[cfg(test)]
mod harness_tests;
#[cfg(test)]
mod tests;
