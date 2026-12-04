//! T20 M4: the order in which `Mix::fill` sums the track slots.

/// The order in which the callback sums the track slots: by track id, then slot. Re-sorted on
/// the callback only when a slot's track id changes, in place and without allocation.
pub(super) struct SumOrder {
    pub(super) slots: Vec<usize>,
    ids: Vec<u64>,
}

impl SumOrder {
    pub(super) fn new(count: usize) -> Self {
        Self {
            slots: (0..count).collect(),
            ids: vec![0; count],
        }
    }

    /// Record `id` for `slot`; returns whether it changed.
    pub(super) fn note(&mut self, slot: usize, id: u64) -> bool {
        let changed = self.ids[slot] != id;
        self.ids[slot] = id;
        changed
    }

    pub(super) fn sort(&mut self) {
        let ids = &self.ids;
        self.slots.sort_unstable_by_key(|&slot| (ids[slot], slot));
    }
}
