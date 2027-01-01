# D26 — Dedicated FX and bus tracks

Status: CLOSED 2026-10-26 — user acceptance: "funziona". Automated checks and native GUI launch are recorded below; audible routing, latency/PDC measurement and formal host/listening validation stay open. Routing foundation for D25 and bus-mode folders in D27.

## Scope

- Add dedicated auxiliary FX-return and subgroup/bus channel roles, visibly distinct from the hybrid tracks created by the existing Add Track action.
- FX returns receive sends; subgroup buses receive explicit track/bus outputs. Neither is a normal MIDI/audio clip lane or an instrument track; do not expose clip creation, recording or VI loading as if it were a hybrid track.
- Provide name, colour, mute/solo, gain/fader, pan, meters, external audio-effect inserts and output routing through Tracktion. Share channel operations with D25 rather than duplicate their state.
- Hybrid tracks retain MIDI/audio capability and their existing creation command. Provide separate create-FX/create-bus commands and clear track-type labels.
- Sends have independent level, enable and pre/post-fader settings. Outputs route to a compatible bus or enabled interface output group. Define supported mono/stereo behavior and solo-through-bus/send semantics before implementation.
- Reject direct and indirect feedback cycles before mutation. Deleting or disconnecting a bus handles incoming routes explicitly, without silently rerouting audio; undo restores identity, plugins and connections. Missing destinations remain visibly unresolved on reopen.
- Define a safe compatibility strategy for existing projects and unavailable plugins; preserve opaque plugin state and the existing F02 hardware workflow.

## Acceptance

Route two hybrid tracks into a subgroup and send both to an FX return hosting an external effect. Verify independent dry/wet paths, pre/post-fader behavior, mute/solo propagation, cycle rejection, deletion/undo and save/reopen. Verify FX/bus tracks cannot accidentally act as hybrid clip/recording tracks. Record audible routing and latency/PDC evidence separately from model tests.

## Shared requirements

Use Tracktion state, routing and history, not a parallel UI model. Musical changes support undo/redo and save/reopen; view-only changes do not dirty the project. Preserve older projects and stable track identities. Every new user action uses the shared D17 command registry, appears in Actions/keyboard shortcuts and Commands search, supports a user-assigned keystroke, and exposes live bindings in menus/tooltips. Preserve context-aware availability and native text editing.

## Manual acceptance

1. Create two hybrid tracks, one bus and one FX return; confirm `FX`/`BUS` badges and that the FX/bus headers offer Sends/Audio effects/Output instead of In/FX 1.
2. In *Edit track sends*, create a send to `FX 1` at a low level, then route both hybrid tracks to the bus with *Choose bus or master output*.
3. Load an external effect on the FX return, then confirm dry + wet paths are audible independently, that muting the send removes only the wet path, and that pre-fader follows the source fader while post-fader does not.
4. Solo the bus and confirm both sources are audible through it; mute the bus and confirm only the bus path disappears.
5. Try routing the bus back into a source and confirm the feedback loop is rejected; delete the routed bus and confirm the “Disconnect and delete?” prompt, then undo and confirm routes, plugins and sends return.
6. Save, reopen, and confirm roles, routes, sends and the effect are restored; then remove the FX effect editor scroll and confirm the channel is a normal Tracktion channel.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- Toggling MIDI monitoring and editing a send's level or power do not stop playback. Nor do
  creating, moving or removing a send, a new FX track, bus or insert rack, and adding or removing an insert (2027-01-01);
  during a recording they end the take first.

## Evidence

[History and evidence](../Evidence/D26-FX-And-Bus-Tracks.md).
