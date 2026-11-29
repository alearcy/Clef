use super::*;

#[derive(Default)]
pub(crate) struct Volatile {
    pub(crate) refreshed: Option<Instant>,
    pub(crate) tracks: HashMap<u64, String>,
}
impl Volatile {
    /// Whether volatile diagnostics may be read again; marks them read when they may.
    pub(crate) fn due(&mut self, now: Instant) -> bool {
        let due = self
            .refreshed
            .is_none_or(|at| now.saturating_duration_since(at) >= VOLATILE_INTERVAL);
        if due {
            self.refreshed = Some(now);
        }
        due
    }
    /// The diagnostics of `id`, read now if due or not yet known, and otherwise retained.
    pub(crate) fn track(&mut self, due: bool, id: u64, read: impl FnOnce() -> String) -> String {
        match self.tracks.entry(id) {
            std::collections::hash_map::Entry::Occupied(mut entry) => {
                if due {
                    entry.insert(read());
                }
                entry.get().clone()
            }
            std::collections::hash_map::Entry::Vacant(entry) => entry.insert(read()).clone(),
        }
    }
}
/// Plugin bundle existence, checked once per path and rechecked on the rescan cadence so
/// refreshes and UI frames make no filesystem calls.
#[derive(Default)]
pub(crate) struct Paths {
    pub(crate) checked: Option<Instant>,
    pub(crate) exists: HashMap<PathBuf, bool>,
}
impl Paths {
    pub(crate) fn exists(&mut self, path: &std::path::Path) -> bool {
        if let Some(&exists) = self.exists.get(path) {
            return exists;
        }
        let exists = path.exists();
        self.exists.insert(path.to_owned(), exists);
        exists
    }
    pub(crate) fn rescan<'a>(
        &mut self,
        now: Instant,
        paths: impl Iterator<Item = &'a std::path::Path>,
    ) {
        if self
            .checked
            .is_some_and(|at| now.saturating_duration_since(at) < RESCAN_INTERVAL)
        {
            return;
        }
        self.checked = Some(now);
        self.exists = paths.map(|path| (path.to_owned(), path.exists())).collect();
    }
}
