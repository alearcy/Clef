# T15 — Buses, Sends, Groups, and Routing

**Status:** Done — completed on 2026-11-21. Specification and written UI proposal approved on 2026-11-20; Stop and Tails added and approved on 2026-11-21. See [Completion](../evidence/T15-routing.md#completion-2026-11-21).
**Priority:** P1.
**Date:** 2026-11-20.
**Task:** [T15](../../TASKS.md)
**Roadmap:** [Post-T03 backlog](../planning/post-T03-backlog.md)
**Depends on:** T11 mixer; T12 effects.
**UI proposal:** [T15 routing proposal](../UI/proposals/T15-routing.html) (UI Canvas design
`d_mwovwiw007m6`, revision 5). Provisional Clef UI; the [T18](T18-ui-foundation.md)
design-system acceptance is still outstanding.

## Decisions

The interview on 2026-11-20 agreed:

1. **One bus type.** A bus is an audio-only summing channel used as a group or as an FX
   return. There is no separate FX-return type; the role is the name and the way the user
   feeds it.
2. **One routing level.** Instrument tracks output to Master or to one bus. Every bus outputs
   to Master. Buses are not nested and cannot output to another bus.
3. **No fixed send count.** A channel has no fixed send slots. Each instrument track may have
   at most one send to each bus. A project-wide bound keeps the device callback bounded (see
   [Realtime bounds](#realtime-bounds)).
4. **Solo in place with upstream propagation.** Soloing a bus makes the tracks that output to
   it audible. A send from a soloed track keeps its destination bus audible, so FX returns
   are not cut by solo. Mute wins over solo.
5. **Routing in the mixer.** Each strip has a Sends section and an Output menu. The track
   context menu exposes the same commands. The arrangement does not show bus rows; buses
   live in the mixer bank.
6. **Compact send row.** One line per send: pre/post tap glyph, destination slot, level
   knob, bypass glyph. The dB value appears only in a popup anchored to the knob, never as a
   permanent second line. Three send rows are visible before the section scrolls.
7. **Value-only dB popup.** On hover and while the knob is dragged, the popup shows only the
   current dB value and updates live with the gesture. It is rendered in the tooltip layer,
   so it stays visible above the send list's scroll area and cannot be clipped.

## Goal

Turn the direct-to-master mix into a small routing graph that supports groups, FX returns and
sends, with defined solo/mute behaviour, delay compensation across the graph, and rejection
of invalid routing without losing the last valid project.

## Scope

- Bus track kind: stereo summing channel with name, inserts, Gain, Pan, Width, fader, mute,
  solo and meter. No instrument, clips, recording, arm or take lanes.
- Per-channel output assignment: Master or one bus.
- Sends from instrument tracks to buses: destination, level, pre/post-fader, bypass. No fixed
  slot count; one send per destination bus per track.
- Bus creation from the mixer and from a track's Output menu, including **New Bus…** and
  **Route to New Bus** (one undo step).
- Sends section and Output menu in the mixer; commands also in the track context menu.
- Solo-in-place across tracks, buses and returns; mute precedence.
- PDC across track inserts, bus inserts and master inserts; graph changes publish at block
  boundaries off the device callback.
- Persistence in project schema v4 with migration from v3, v2 and v1.
- Undo/redo for output assignment, sends, bus creation and bus removal.
- Bus metering after the bus fader.
- Failure reporting for invalid output/send targets, duplicate sends, a bus with sources,
  and a deleted or missing bus.

## Out of Scope

- Nested buses, bus-to-bus outputs, folder tracks, sidechain routing, a full routing matrix.
- Sends from buses (only instrument tracks send).
- Automation of send level, output or routing.
- Multiple outputs per channel, mono buses, surround.
- Offline render/export (T13).

## Signal Path

```text
instrument track
  instrument worker -> Gain (trim) -> inserts -> pre-fader tap ---- send gain ----+
                                               |                                  |
                                               v                                  |
                                        Width -> Pan -> fader -> mute/solo gate    |
                                               |                                  |
                                               +-------- post-fader tap --- send --+
                                               |                                  |
                                               v                                  v
                                         direct to Master                    bus sum
                                                                                  |
                                                                       Gain -> inserts
                                                                                  |
                                                                       Width -> Pan
                                                                          -> fader
                                                                       -> mute/solo gate
                                                                                  |
                                                                                  v
                                                                             Master sum
                                                                                  |
                                                                       Master inserts
                                                                                  |
                                                                       Pan -> fader
                                                                                  v
                                                                          meter / output
```

- **Pre-fader tap** is after Gain and inserts, before Width/Pan/fader. It is a stereo tap
  with no pan applied.
- **Post-fader tap** is after Width, Pan and fader.
- Both taps are gated by the track's mute/solo gate. A muted track sends nothing.
- Send gain is applied to the tap before it reaches the bus sum.
- A bus receives direct outputs and sends at unity gain; its own Gain, inserts, Width, Pan,
  fader and mute/solo gate follow, then it goes to Master.
- The metronome/click bypasses tracks and buses, is summed into the master path before the
  master inserts, and follows the existing master gain.

## Model

Project schema version becomes **4**.

```rust
pub enum TrackKind {
    Instrument,
    Bus,
}

pub struct Send {
    pub id: u64,
    pub target: u64,   // bus track id
    pub level: i16,    // fader units: -601 (silence) .. +60 (0.1 dB steps)
    pub pre: bool,     // true = pre-fader, false = post-fader
    pub enabled: bool,
}

pub struct Track {
    // existing fields
    pub kind: TrackKind,          // serde default Instrument
    pub output: Option<u64>,      // None = Master, Some(id) = bus id
    pub sends: Vec<Send>,         // instrument tracks only
}
```

Rules validated by `Project::validate`:

- Every track id is unique and below `next_id`; buses count toward `MAX_TRACKS`.
- A bus has `plugin = None`, empty `state`, no clips in the MIDI arrangement, no take
  lanes, and no `instrument_bypassed`/`instrument_offline`.
- `output` is `None` or an existing bus. An instrument track may output to a bus; a bus must
  output to Master (`None`). No self-routing or cycles are representable.
- Sends exist only on instrument tracks. `target` is an existing bus, never the source's own
  track, and duplicate targets on one track are rejected.
- `level` is within `Control::Fader` bounds; `id` is unique across tracks, inserts and sends.
- Project-wide send edges are at most `MAX_SEND_EDGES` (512). This is not a UI slot count; it
  keeps the device callback's per-sample work bounded. The edit reports a clear error when
  the budget would be exceeded.
- A bus with at least one direct source or send cannot be removed. The edit is refused with
  the number of sources that must be reassigned first.

Migration:

- v1 and v2 decode as today, then every track is `Instrument`, `output = None`, `sends = []`.
- v3 decodes with the same defaults.
- Saving writes v4. Reading a v4 file without the new fields uses the same defaults, so a
  hand-edited or older tool's file still opens.

## Solo and Mute

Let `solo_active` mean at least one unmuted channel has `solo` set.

- **No solo:** every unmuted track and bus is audible.
- **Mute:** a muted channel never contributes and never propagates solo. A channel with both
  mute and solo is silent and does not count as soloed.
- **Upstream set:** with solo active, an instrument track is in the set when it is soloed or
  when its output bus is soloed. A bus is in the set when it is soloed or when an in-set
  track outputs to it.
- **Bus audibility:** a bus is audible when it is in the set, or when an audible send targets
  it, or when a soloed bus is its destination.
- **Direct output:** an instrument track's direct output is audible only when the track is in
  the set.
- **Send audibility:** a send is audible when its source track is in the set, or when its
  destination bus is soloed. A send from a non-soloed track into a soloed FX return is
  therefore heard without making the source's dry output audible.
- **FX returns:** a bus made audible only by sends passes only the audible sends; its other
  direct inputs stay gated at their source.
- **Master:** always audible; its fader, pan and inserts still apply.

The matrix gates are computed in `PreparedMix` off the device callback. The device callback
only applies the prepared matrices and send gains.

## Realtime Bounds

- `MAX_SEND_EDGES = 512` project-wide; one send per destination bus per track.
- Bus count is bounded by `MAX_TRACKS` (128). The callback's bus scratch buffers are
  preallocated; it never allocates, locks, formats text, logs or waits.
- Insert chains and bus topology are prepared and published off the callback. Graph changes
  are published at a block boundary. A change during playback may produce a bounded
  transition, counted by the existing transition counters; it must not stall or crash the
  callback.
- Bus insert workers remain isolated plugin workers. The callback does not call plugins.
- The routing stage keeps a dry fallback so a late bus/master worker cannot silence healthy
  paths. A missed block is metered as a transition, not as audio corruption.

## PDC

- Track workers keep their existing alignment to the maximum track latency.
- A bus's path latency is its insert-chain latency. Buses with shorter chains are delayed to
  the maximum bus-chain latency.
- Master inserts add their chain latency after the bus sum.
- Total reported latency is
  `max_track_latency + lead + max_bus_chain_latency + master_chain_latency`, where `lead` is
  the existing worker scheduling lead. The transport, recording compensation, metronome and
  meters use this value.
- When the graph or a chain latency changes, the engine republishes the routing stage and
  total latency at a block boundary; the existing transition and stale-output protections
  apply.
- A direct-to-Master path with no inserts keeps its current zero-routing-latency behaviour.

## Stop and Tails (added 2026-11-21)

Approved by the user on 2026-11-21, implemented and confirmed by listening the same day.

Raised in the listening pass: Stop cut the reverb tail of a bus. Decisions taken with the user
on 2026-11-21:

- **Stop lets tails ring.** Instrument release tails and every effect tail (track inserts, bus
  inserts, master inserts) keep sounding after Stop until they decay. Stop releases held clip
  notes (the scheduler's existing clip clear on a generation change) and stops scheduling new
  clip events; it no longer fades or closes the output.
- **A second Stop is a panic.** Stop while already stopped fades the output to silence over
  5 ms, sends the panic MIDI events (all notes off, sustain off) to every instrument, and
  keeps the output gate closed until Play, Record or live audition.
- **Play over a tail.** Play while a tail is ringing does not cut it; the tail decays under the
  new playback.
- Tracked inside T15.

Cause and design. Stop did two things that cut tails: the transport faded and closed the output
gate, and the engine advanced the packet-validity generation, so track and routing packets
already rendered ahead (up to the scheduling lead) were discarded. The discard left a gap of
about one lead, after which the decaying tail returned; the T12/T35 "Stop crackle" was that
dip and return, and the closed gate hid it. The engine already keeps the validity generation
unchanged on Play from stopped. The change:

1. The callback advances the packet-validity generation only for a discontinuity while
   playing (Locate or a loop/range change during playback), not on the transition to
   stopped. Track, bus and master streams then stay contiguous through Stop and through a
   following Play.
2. A Stop request while playing no longer fades or closes the gate. Record end and stop frame
   are still captured at the request.
3. Stop while stopped (panic) keeps the existing 5 ms fade and closed gate and adds the panic
   MIDI to every track worker.

Accepted consequences and limits:

- Audio already rendered ahead of the Stop (at most the scheduling lead, about 21 ms with a
  256-frame buffer) still plays, including clip content in that window; then notes release.
- The panic does not reset plugin internal state. If Play follows the panic while a long effect
  tail is still decaying inside the plugin, its remainder can be heard when the gate reopens.
- Locate during playback keeps its existing bounded transition.

Acceptance:

- Automated: Stop while playing keeps the transport gain at 1 and leaves the validity
  generation unchanged; packets rendered before the Stop are consumed without a gap (a
  continuous track tone through Stop produces no zero run); bus/master routing packets stay
  matched through Stop; Stop while stopped fades to 0, queues the panic and keeps the gate
  closed until Play or audition; Locate while playing still discards stale packets; no
  callback allocation.
- Listening (user, `T12-listening-v2`): the bus reverb tail and an instrument release ring
  out after Stop with no click, dip or return; a second Stop silences everything; Play during
  a tail keeps the tail under the new playback.

Implementation: `Renderer::request_stop` stops at once without a fade; while stopped it counts
a panic and fades to 0 (`Renderer::panics`). `Stop` no longer closes the gate; Play and
audition reopen it after a panic. The callback publishes the panic count on
`Clock::panics`, and each track worker calls `Scheduler::panic`, which replaces the next block
with the panic MIDI set and forgets held voices. The callback advances the packet-validity
generation only when both the previous and the new projection are playing.

Automated evidence (2026-11-21): `stop_keeps_the_output_open_and_a_second_stop_is_a_panic`
(replaces `stop_fades_out_and_keeps_the_requested_stop_frame`),
`only_a_discontinuity_while_playing_discards_rendered_audio`,
`recording_clock_and_stop_keep_rendered_tail_packets_without_allocating` (replaces
`recording_clock_and_stop_flush_old_packets_without_allocating`; the pre-Stop block now plays,
no callback allocation), `panic_replaces_the_block_with_the_panic_set_and_forgets_held_voices`.
Full suite: 227 passed, 26 ignored; clippy and fmt clean.

## Persistence and Undo

- Output assignment, send add/remove/level/pre-post/bypass/destination, bus creation and bus
  removal are project edits.
- A continuous send-level gesture is one undo entry; Escape restores the gesture's starting
  value.
- **Route to New Bus** creates the bus and assigns the source in one undo step.
- Undo/redo restores the previous routing without asking for confirmation; redo of a removed
  bus restores the bus and its sends.
- A refused edit leaves both the project and the last valid routing untouched.

## UI Proposal

The written proposal is [T15-routing.html](../UI/proposals/T15-routing.html); the UI Canvas
design is `d_mwovwiw007m6`, revision 5. It shows three states: normal mixer, Output menu, and
solo on Drum Bus.

### Mixer layout

```text
Mixer
  toolbar: Mixer title, + Bus
  bank: instrument strips left, bus strips docked right before Master
  status: sample rate, buffer, PDC, solo, selection

instrument strip
  Gain
  Inserts (Plugin row, effects, Add effect…)
  Sends
    [tap pre/post] [destination slot] [level knob] [bypass]
    …
    Add send…
  Pan / Width
  Fader + meter
  Mute / Solo
  Output: Master ▾ | Bus name ▾
  Name

bus strip
  Gain
  Inserts (effects, Add effect…)
  Inputs (read-only source count and names)
  Pan / Width
  Fader + meter
  Mute / Solo
  Output: Master
  Name with BUS role tag

master strip
  Inserts
  Pan
  Fader + meter
  MONO
  Output: Device
  Name
```

- The Sends/Inputs section has one fixed height on every strip, and every strip has the same
  width and output row height, so Pan, fader, meter and name line up across instruments,
  buses and Master. The send list scrolls inside its section.
- The send row is one line and width-bounded: the `PRE` / `POST` tap toggles pre/post, the
  slot opens the destination menu, the compact knob changes level, the bypass glyph
  enables/disables. No permanent dB text and no strip widening. **Add send…** uses the same
  full-width field row and exact height as **Add effect…**.
- The send knob popup shows only the value, for example `-2.9 dB`, never the channel or
  routing label. It stays visible while the knob is dragged and follows the live level. It is
  rendered in the tooltip layer, not inside the scrolling send list.
- **Add send…** opens a menu that first offers **New Bus Send…** and then the buses that do
  not already receive a send from this track. **New Bus Send…** creates the bus and the send
  as one undo step, so a send can be created without leaving the send menu. With no buses the
  new-send action is still available and no dead rows appear.
- The Output menu lists Master and all buses, ticks the current destination, and ends with
  **New Bus…**. A bus's output menu shows Master only. A track's context menu offers the
  same commands and **Route to New Bus**.
- Buses are selected and renamed from their mixer strip; they do not appear as arrangement
  rows. Selecting a bus retargets the mixer focus but does not arm or load an instrument.
- Clicking anywhere on a strip selects the channel, not only its name box. Mixer and
  sequencer selection are synchronized: selecting an instrument in the mixer highlights and
  reveals it in the sequencer, and selecting it in the sequencer highlights and reveals its
  mixer strip.
- Insert and Plugin power buttons are centred in the gutter between the slot and the strip's
  trailing edge, so the bypass column is balanced rather than flush right.
- Static labels across the UI are not mouse-selectable and do not show a text cursor; only
  editable text fields accept a caret and selection.
- Long names truncate in the strip and are complete in the tooltip and accessible name.
- Keyboard: Tab reaches every send control; Enter/Space on the slot opens the destination
  menu; Space/Enter on the tap toggles pre/post; the knob follows the existing fader
  conventions; Delete removes a focused send. Escape closes the popup and menus.
- States: no buses, one send, three sends, more than three sends (scroll), pre, post,
  bypassed, output menu open, bus selected, bus soloed with upstream tracks, bus with
  sources refusing removal.

The UI change protocol applies: the proposal is approved; the implementation must add the
gallery cases and goldens for the new states at 1024 and 760 points, and update
[the mixer view](../UI/views/mixer.md) and [channel strip](../UI/views/channel-strip.md)
documentation in the same change.

## Commands

New or extended registry commands (titles in English, as the rest of the registry):

- `Add Bus`
- `Route to New Bus`
- `Output Master` / `Output to Bus…` (menu-driven destination choices)
- `Add Send…`
- `Remove Send`
- `Send Pre-Fader` / `Send Post-Fader`
- `Bypass Send`

Existing `Rename`, `Move Up`, `Move Down` and `Remove Track…` apply to buses where sensible;
bus removal is refused while it has sources.

## Failure and Edge Cases

- Sending to a missing or deleted bus is impossible after validation; a project that fails
  validation is rejected rather than partially loaded.
- Removing a bus with sources is refused with a clear message; the last valid routing stays.
- Adding a send to a bus that already has one selects the existing send instead of creating
  a duplicate.
- Output to the current bus is a no-op and does not create an undo entry.
- A bus with no inputs exports/plays silence and can be removed.
- An empty project has Master only; `+ Bus` is still available.
- A bus insert failure follows T12: the slot is marked failed, its dry signal passes, and
  the rest of the graph keeps running.
- A send level is clamped to the fader bounds; the popup shows the exact value including
  `-∞`.
- The master output remains fixed; buses cannot be assigned an audio-device output.

## Known Gaps at Closure

- Bus-chain PDC has unit coverage for the routing math and dry handoff, but no native
  effect-fixture regression yet. The T12 ignored native effect tests remain the model.
- The track context menu still lacks dedicated **Output…**, **Sends…** and **Route to New
  Bus** entries; the mixer exposes the same actions. The command registry has **Add Bus**.
- Bus strips show the number of sources, not their names.
- Solo gating is enforced by meters and the engine; the mixer does not visually dim excluded
  strips in this provisional pass.
- T18 design-system acceptance is still outstanding; this is provisional mixer work.

## Open Questions

- Whether sends should also be available from buses in a later task. This specification says
  no; the routing graph stays one level.
- Whether folders and nested buses should follow. Deferred; they need a separate graph design.
- Whether automation of send level and output is included in the automation task. Deferred.

## Current Decisions and Verification Boundaries

Mixer feedback requires a live value-only send popup, matching Add send/Add effect field
heights, centred compact power controls, non-selectable static labels, whole-strip selection,
and a New Bus Send operation creating the bus and send as one undo entry.

The user's 2026-11-21 closure accepts GUI and listening checks while retaining the gaps below:
no native effect-fixture bus-chain PDC regression, no project-bound send-budget rejection or
direct v1/v2 bus-shaped fixture test, and incomplete keyboard/accessibility interaction coverage.
The approved Stop and Tails section owns the final Stop behavior.

## Evidence Archive

See [T15 history and verification](../evidence/T15-routing.md) for progress,
commands, results, failures and verification limits.
