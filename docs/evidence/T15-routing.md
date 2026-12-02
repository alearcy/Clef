# T15 — History and Verification

Historical record from [T15-routing.md](../specs/T15-routing.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation Progress (2026-11-20)

- Model schema v4 with `TrackKind`, `Send`, per-track `output`, validation, v1/v2/v3
  migration and round-trip tests.
- Engine `PreparedMix` now publishes instrument channels, buses, sends and the solo set.
  The callback applies pre/post taps and bus matrices; the routing worker processes bus and
  master insert chains, aligns direct and bus paths, publishes bus meters and maintains the
  reported total latency. `Control::Send` provides the send-level knob range and formatting.
- Session actions for `AddBus`, `SetOutput` and `SendEdit` (add, remove, destination,
  pre/post, bypass, preview/commit level), undo entries, bus-removal refusal, persistence
  and bus meters in the mixer snapshot.
- Mixer UI: instrument bank on the left, bus bank docked immediately before Master; equal
  strip width and height across instruments, buses and Master; one-line width-bounded send
  rows with PRE/POST tap, destination menu, compact level knob and bypass; Add send… at the
  same height and in the same field style as Add effect…; Output menu with Master/bus/New
  Bus; `+ Bus`; and the shared command registry entry for **Add Bus**. The send knob popup
  shows only the live dB value and stays open while dragging. Clicking anywhere on a strip
  selects the channel and synchronizes mixer and sequencer selection. Insert and Plugin power
  buttons are centred in the gutter before the strip edge. Static labels are not selectable
  and show no text cursor. **Add send…** creates a new bus send or picks an existing bus;
  `Action::AddBusSend` records the bus and send as one undo step.
- Gallery: `t15_gallery` renders `buses`, `solo`, `long-sends` and `empty` at 1024 and 760.
  Snapshots are under `docs/UI/snapshots/egui/t15-*`.

## UI Feedback Pass (2026-11-20)

The second GUI review asked for these mixer corrections, implemented without changing the
approved routing model:

- The send knob popup shows only the dB value and stays open with the live value while the
  knob is dragged.
- Add send uses the shared Add field primitive, so its height matches Add effect exactly.
- Insert and Plugin power buttons sit in a compact gutter between the slot and the strip's
  trailing edge, and the send row uses the same power glyph instead of a text `B`.
- Static labels are no longer mouse-selectable and no longer show a text cursor; editable
  fields keep their native caret and selection.
- Clicking anywhere on a strip selects its channel, not only the name box; selection stays
  synchronized with the sequencer.
- Add send offers **New Bus Send…** and the existing buses in the same menu. The new action
  creates the bus and its send as one undo entry.

Evidence: the T15 gallery snapshots were regenerated, and the focused tests now cover the
Add send/Add effect height equality, bypass centring, whole-strip selection, the Add send
menu, the live value-only popup, and the one-step bus-plus-send undo.

## Crash Regression (2026-11-20)

The first live run crashed in the CoreAudio IO thread with a stack-guard protection fault
inside `RoutingInput::finish` → `rtrb::Producer<RoutingPacket>::push`. `RoutingPacket`
carried `buses: [[Frame; BLOCK]; MAX_TRACKS]` (about 128 KiB) by value and `finish` copied it
with `let packet = *self.pending`, overflowing the audio thread's small stack.

Fix: `RoutingPacket::buses` is now a heap `Vec<[Frame; BLOCK]>`; the callback moves the
buffer into the packet instead of copying it, keeps a spare buffer, and the routing worker
returns consumed buffers through a free ring. No audio-callback path constructs or copies a
64–128 KiB packet on the stack. Regression tests:
`routing_packet_moves_bus_buffers_through_the_handoff`,
`routing_handoff_fits_on_a_small_audio_thread_stack` (64 KiB stack), and the existing
allocation-free callback tests.

## Listening Pass Findings (2026-11-20)

- **Send bypass ignored.** In the mixer event dispatch, the `SendEnabled { enabled }` field
  shadowed the strip's `enabled` guard, so a bypass click (`enabled: false`) fell through and
  was dropped; only re-enabling worked. Fix: the strip guard now wraps the whole dispatch
  (`mixer_event`), and no event arm carries its own guard. Regression:
  `send_bypass_and_enable_both_reach_the_session`.
  Retest after that fix: the user still reports that bypass does not work. Added evidence:
  `t15_send_bypass_glyph_click_reaches_the_session` (a pointer click on the rendered glyph
  dispatches one edit) and a `SetEnabled` false/true round trip in
  `buses_outputs_sends_and_bus_removal_refusal_round_trip_without_workers`; the engine maps a
  disabled send to gain 0 and skips it. Open: what the user hears on bypass (a reverb tail
  continuing on the bus is expected; the send input stops), and whether the retest used a
  build after the fix. Rebuilt `target/debug/clef` on 2026-11-21 for the retest.
- **Send to a bus with a reverb insert.** Resolved by the user: the send works. The reported
  problem is the Stop behaviour: Stop fades the whole master output over 5 ms and keeps the
  output gate closed until Play or audition (a T12/T35 decision that removed a Stop crackle),
  so bus effect tails are cut. The user expects effect tails to continue after Stop; see
  [Stop and Tails](../specs/T15-routing.md#stop-and-tails-added-2026-11-21).

## Completion (2026-11-21)

The user confirmed on 2026-11-21, with `validation-output/T12-listening-v2.clef`:

- Listening: effect and instrument tails ring out after Stop; the send bypass works on the
  rebuilt binary.
- The remaining manual GUI pass (mixer, Output menu, solo states) and listening pass
  (pre/post, solo returns, bus PDC) were confirmed by the user at closure.

Automated evidence at completion: `cargo test --locked` 227 passed, 26 ignored; clippy and
`cargo fmt --all --check` clean.

Known limits carried forward (not blocking closure, by the user's decision):

- No native effect-fixture regression for bus-chain PDC; the routing math and dry handoff
  have unit coverage only.
- Send budget rejection at the project bound and a direct v1/v2 bus-shaped project test are
  untested.
- The full keyboard/accessibility interaction matrix for send controls, the Output menu and
  the dB popup is not covered beyond presence and bounds.
- The gaps listed below remain as recorded.

## Verification

Automated evidence recorded on 2026-11-20:

- `cargo test --locked`: 191 passed, 20 ignored.
- `cargo clippy --all-targets --locked -- -D warnings`: no issues.
- `cargo fmt --all --check`: clean.
- Model: `bus_output_and_sends_round_trip_and_reject_invalid_routing`,
  `v3_metadata_migrates_to_v4_defaults`.
- Engine: `bus_solo_propagates_upstream_and_send_returns_stay_audible`,
  `send_matrix_keeps_pan_and_fader_without_the_solo_gate`,
  `bus_output_and_send_sum_in_the_callback_without_allocation`,
  `routing_packet_moves_bus_buffers_through_the_handoff`,
  `routing_handoff_fits_on_a_small_audio_thread_stack`, and the existing
  `master_handoff_keeps_the_dry_signal_aligned_and_drops_late_wet_blocks`.
- Session: `buses_outputs_sends_and_bus_removal_refusal_round_trip_without_workers`,
  `add_send_to_new_bus_is_one_undo_step`.
- UI: `t15_mixer_exposes_bus_sends_output_and_add_bus_at_both_widths` (now checks Add send
  and Add effect share a height, the compact 14×20 insert bypass is centred, and the send
  bypass is the 14×16 glyph),
  `t15_buses_dock_right_and_strips_keep_one_width_and_height`,
  `t15_mixer_strip_click_selects_the_channel_and_reveals_it`,
  `t15_add_send_menu_can_create_a_bus_or_pick_an_existing_one`,
  `compact_send_knob_keeps_a_value_only_popup_visible_while_dragging`; the existing T11/T12
  gallery layout tests still pass.
- Gallery renders: [buses 1024](../UI/snapshots/egui/t15-buses-1024.png),
  [buses 760](../UI/snapshots/egui/t15-buses-760.png),
  [solo](../UI/snapshots/egui/t15-solo-1024.png),
  [long sends](../UI/snapshots/egui/t15-long-sends-1024.png),
  [empty](../UI/snapshots/egui/t15-empty-1024.png).

Verification not recorded at closure (see Completion for the user's decision):

- Native bus-chain PDC with the effect fixture: different track and bus chain latencies,
  direct and bus paths landing on the same sample, total-latency transition on a graph
  change. The routing math and dry handoff have unit coverage; the plugin-fixture leg is
  pending.
- Send budget rejection at the project bound, and a direct test of a v1/v2 project with a
  bus-shaped track table (the existing v1/v2 tests still pass).
- Accessibility pass for every send control, the Output menu and the dB popup, including
  keyboard pre/post, destination, bypass and remove; the current gallery test covers presence
  and horizontal bounds, not the full interaction matrix.
- Manual GUI pass of the mixer, Output menu and solo states; listening pass for pre/post,
  solo returns and PDC.
