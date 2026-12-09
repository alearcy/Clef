pub use coordinator::Session;
use coordinator::cache::{Paths, Volatile};
#[cfg(test)]
use coordinator::*;
mod backend;
mod coordinator;
pub use backend::Backend;
mod snapshot;
#[cfg(test)]
use clef_model::project::ArrangementView;
pub use snapshot::{LoadFailure, Snapshot, TrackView};
mod actions;
pub use actions::{Action, SendEdit, TransportAction};
pub use clef_audio_io::Devices;
pub use clef_engine::recording::{NoteMark, NotePreview};
pub use clef_engine::transport::{Phase as TransportPhase, View as TransportView};
use clef_engine::{
    live::Configuration,
    multitrack::{Broker, Engine, InputFilter, Listener, LiveRoute},
    recording::{self, Captured, ControllerBaseline, Projection},
    transport::{Command as TransportCommand, Prepared, SampleMap},
};
use clef_model::{
    Plugin, Result,
    midi::{Arrangement, ClipEdit, ClipEditResult, CompEdit, Mode},
    project::{
        self, AudioSettings, Project, Send as TrackSend, TakeLanes, Track, TrackKind, TrackMode,
    },
    timeline::MAX_TICK,
};
#[cfg(test)]
use clef_plugin_host::{files, protocol};
use clef_plugin_host::{
    quarantine::{self, Entry},
    rpc::Instrument,
};
use std::{
    collections::HashMap,
    path::{Path, PathBuf},
    sync::mpsc,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
    },
    time::{Duration, Instant},
};
mod audio;
mod edit_history;
mod editing;
mod inserts;
mod instruments;
pub use inserts::{InsertAction, InsertView};
mod mixer;
pub use mixer::{Meter, MixChange};
mod recovery;
pub mod regression;
mod shortcuts;
pub use edit_history::HistoryView;
use edit_history::{
    ClipChange, Edit, History, InstrumentState, RecordPass, SourceRoute, SourceSend, TrackSlot,
};
use recovery::{Journal, RecentChange, Store};
mod audio_take;
pub use audio_take::MapGrid as PartGrid;
mod import;
pub use audio_take::{InterruptedView, TakeStopped};
pub use clef_engine::media::{PEAK_BLOCKS, Peaks};
pub use clef_engine::take::{LIVE_BLOCK, LivePeaks};
pub use import::{ImportProgress, ImportReport, load_peaks};
pub use recovery::{RecentProject, RecentStatus, RecoveryEntry};

#[cfg(test)]
mod tests;
