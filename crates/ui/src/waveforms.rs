//! T14 R29: the waveform peaks the arrangement draws, loaded off the UI thread.
//!
//! Each media's peaks are read from the package's cache, or rebuilt from the media, on a
//! background thread. Until they arrive the part draws without a waveform (pending), and the
//! arrangement keeps working.

use clef_session::Peaks;
use eframe::egui;
use std::{
    collections::HashMap,
    path::{Path, PathBuf},
    sync::{
        Arc, Mutex,
        atomic::{AtomicBool, Ordering},
    },
};

enum State {
    Pending,
    Ready(Arc<Peaks>),
    Failed,
}

#[derive(Default)]
pub struct Waveforms {
    package: Option<PathBuf>,
    /// Keyed by media ID and file name, so a relinked or renamed file loads again.
    states: Arc<Mutex<HashMap<(u64, String), State>>>,
    cancel: Arc<AtomicBool>,
}

impl Waveforms {
    /// The peaks of media `id` stored as `file` in `package`, starting a load when needed.
    pub fn get(
        &mut self,
        ctx: &egui::Context,
        package: Option<&Path>,
        id: u64,
        file: &str,
    ) -> Option<Arc<Peaks>> {
        if self.package.as_deref() != package {
            self.cancel.store(true, Ordering::Release);
            self.package = package.map(Path::to_owned);
            self.states = Arc::default();
            self.cancel = Arc::default();
        }
        let key = (id, file.to_owned());
        let mut states = self.states.lock().unwrap_or_else(|e| e.into_inner());
        match states.get(&key) {
            Some(State::Ready(peaks)) => return Some(peaks.clone()),
            Some(State::Pending | State::Failed) => return None,
            None => {}
        }
        let package = self.package.clone()?;
        states.insert(key.clone(), State::Pending);
        drop(states);
        let (states, cancel, ctx) = (self.states.clone(), self.cancel.clone(), ctx.clone());
        let spawned = std::thread::Builder::new()
            .name("clef-peaks".into())
            .spawn(move || {
                let state = match clef_session::load_peaks(&package, &key.1, &cancel) {
                    Some(peaks) => State::Ready(Arc::new(peaks)),
                    None => State::Failed,
                };
                if !cancel.load(Ordering::Acquire) {
                    states
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .insert(key, state);
                    ctx.request_repaint();
                }
            });
        if spawned.is_err() {
            self.states
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .insert((id, file.to_owned()), State::Failed);
        }
        None
    }
}

impl Waveforms {
    /// Peaks already in hand (the gallery's synthetic parts).
    pub fn preload(&mut self, id: u64, file: &str, peaks: Peaks) {
        self.states
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .insert((id, file.to_owned()), State::Ready(Arc::new(peaks)));
    }
}

impl Drop for Waveforms {
    fn drop(&mut self) {
        self.cancel.store(true, Ordering::Release);
    }
}
