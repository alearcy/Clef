# D62 — Automation record modes: Read, Touch, Latch, Write

Status: implemented 2026-11-06. Mockup: board 16 of the
[FX Composer canvas](https://claude.ai/artifact/LyNxXbKmBtQNC1qAitpPPk) ("16 · D62"), accepted 2026-11-06.
Extends [D61](D61-Automation-Lanes.md) (lanes, Region | Track, lane R, global Read, read hold).

## Decisions (composer, 2026-11-06)

1. **Per-channel mode**: every track, FX return, bus and master has one mode: **Read** (default),
   **Touch**, **Latch**, **Write**. No Off: lane R and the global Read chip (D61) cover suspension.
2. **Writes on playback**, Record not needed: a channel not in Read writes whenever the transport plays.
3. **Sources**: DAW controls (volume, pan, width, mute, sends in mixer and inspector), plugin windows
   (VST3/AU gestures), macros and rack-node controls, MIDI controllers learned to a macro or parameter.
   A plugin inside a rack belongs to the rack's channel.
4. **Destination follows the lane**: a Track lane writes the parameter's curve; a Region lane writes into
   the part under the playhead, and outside every part nothing is written (one status message per pass).
5. **New lane**: moving a parameter without a lane in Touch/Latch/Write creates a Track lane, opens it
   last under its track and records on it.
6. **Touch**: writes while the control is held; on release the value glides back to the existing curve.
   Glide time is a Setting (default 250 ms, 0 = jump). A MIDI CC source releases 500 ms after its last
   message (fixed).
7. **Latch**: starts on the first move, then holds the last value until stop; at the stop position the old
   curve resumes with the glide.
8. **Write**: from play start to stop every existing lane of the channel is replaced with the control's
   current value (untouched lanes become flat; moved ones follow the hand); parameters moved without a lane
   get one (5). After the pass the channel switches to **Latch**.
   An untouched lane holds the value its curve has at the position where playback starts.
9. **Loop**: Latch and Write keep writing across wraps, each pass overwriting the last; Touch writes only
   while held.
10. **Pass end**: on stop the written points are thinned (redundant points removed, shape kept) and the
    whole pass is **one undo step** across every channel that wrote.
11. **Switches**: global Read off suspends playback and writing everywhere. Writing to a lane whose R is
    off turns its R back on, inside the pass's undo step.
12. **Where**: a mode chip in the arrangement track header, in every mixer strip and a mode menu in the
    track inspector, all showing the same live state; global commands.

## Model

- Mode: Tracktion's own `Track::automationMode`, saved with the track, one undo step; schema 3 (the shared
  D61–D66 bump; no new version).
- The writing is ours (`ProjectSession::AutomationTouch`, `Source/ProjectSessionAutomation.cpp`), Tracktion's
  recorder kept off (`setWritingAutomation(false)`): it ignores rack macros and rack plugins (no owner track)
  and Region curves. A pass opens with play or record and lands at stop. Moves come from Tracktion's
  `ParameterChangeHandler` (hand moves only), kept as runs of (seconds, value) while the parameter's curves
  are held (bypassed, no undo step), and written at stop onto the lane's curve with D61's thinning (1 %),
  all channels in one transaction with the Write → Latch change. No second curve model.
- D61's read hold stays for Read; in Touch/Latch/Write the hold lasts while the run is open.

## Commands

Registry, Actions list, Commands search, user-assignable keystroke, live bindings in menus and tooltips;
no default keys. Automation mode: Read / Touch / Latch / Write (selected channels), Automation mode: cycle
(selected channels), Automation mode: all channels to Read.

## Acceptance

Automatic: mode per channel saved and undone; no write in Read or with global Read off; Touch writes only
while held and glides back (glide 0 jumps); CC release after 500 ms; Latch holds to stop then resumes;
Write flattens untouched lanes and drops to Latch; new lane created on move; Region lane writes into its
part and refuses outside; R re-enabled by a write; loop wraps overwrite for Latch/Write; thinning on stop;
one undo step per pass across channels; save/reopen schema 3. Snapshot of the real header, strip and
inspector against board 16. GUI gestures, listening and hardware (a CC controller) recorded separately.

## Evidence

[History and evidence](../Evidence/D62-Automation-Record-Modes.md).
