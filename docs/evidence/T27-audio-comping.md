# T27 — History and Verification

Historical record from [T27-audio-comping.md](../specs/T27-audio-comping.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Progress

- **Phase 1 (2026-11-23).** `crates/model/src/audio/` becomes a module: `fade.rs` (curves,
  crossfade shapes, joints, ramps), `takes.rs` (takes, regions, sections, cuts), `play.rs` (the
  painted piece list), `edits.rs` (reconciliation and the T27 edits). Decisions taken while
  implementing:
  - A crossfade is remembered on the upper part's edge as a joint with the overlap it was made
    for. After every edit the overlaps are compared with those before it: a new or changed one
    turns on (replacing both own fades), an unchanged one keeps its state, so an overlap saved
    before T27 keeps covering with no migration step.
  - Parts gain a sub-tick `nudge` (frames after the start tick) so flattened comps and
    Crossfade Selected Parts keep exact sample positions, and a `gain` (tenths of a dB) that
    carries a flattened take's gain; no control edits it in T27.
  - Take sections address takes by index; take gains and the Comp crossfade live with the audio
    parts, so each change is one audio-parts undo step.
  - Evidence: `cargo test -p clef-model` 77 passed, including sample-level checks that a cut
    crossfade keeps equal power, that 0 ms is a hard cut, that crossfades shorten to fit, and
    that Flatten renders identically to the comp (`tests_t27.rs`).

- **Phases 2–3 (2026-11-23).** The engine's disk plan (`crates/engine/src/disk.rs`) now takes
  the painted pieces: it indexes them into spans of the voices sounding together and the reader
  thread sums them with their ramps; each voice reads through its own file cache, so two passes
  of one loop file can crossfade. The device callback and the broker are unchanged. The session
  adds `Action::SoloTake`, `Action::SetAntiClick` (saved in `editing.json` beside the audio
  preferences), `Action::AudioTakeToNewTrack`, and `TransportAction::SetAudioRecordMode`; an
  audio edit that changes nothing records no step; Delete Take shifts the lane view state of
  the tracks it touched; a change to a track's takes, undo, redo, and save end its solo.
  Evidence: `cargo test` 367 passed (engine `a_crossfade_sums_both_parts_with_their_ramps_in_one_span`,
  session `t27_audio_edits_are_undo_steps_and_a_comp_edit_or_undo_ends_the_solo`), clippy clean.

- **Phase 4 (2026-11-23).** Recording freezes each audio track's effective mode at Record
  (its own, or the audio global mode). Merge is T14's placement; Replace removes the covered
  pieces and keeps the last complete pass; New take joins the touched parts into one part
  whose take 1 is what they played (as heard: several joined parts' own takes are not kept as
  separate takes), keeps an existing part's takes and appends to them, grows the part over the
  recorded range, and adds one take per complete pass (a loop pass cut short by Stop is dropped
  when an earlier pass is complete). Hosts made in one pass form a take group; members of an
  existing group that did not record get an empty take at the same index. Evidence:
  `new_take_joins_the_part_under_it_groups_tracks_and_fills_absent_members`,
  `replace_removes_the_covered_piece_and_loop_new_take_keeps_complete_passes`; `cargo test`
  369 passed, clippy clean. Recording through a real input stays hardware evidence.

- **Phases 5–6 (2026-11-23).** UI (`crates/ui/src/audio_takes.rs`, `audio_parts.rs`,
  `arrangement.rs`, `primitives/timeline.rs`, `transport.rs`, `audio_import.rs`, `lib.rs`): the
  record-mode chips, the audio inspector's Record row, the `T n` chip and lanes for audio tracks,
  audio lane bands, header rows, slip, cut drag, part fades, crossfade and cut X marks with their
  gestures and readouts, the part and lane menu rows, Settings › Editing, 24 registry commands
  (no default keystrokes) and the `link` icon. UI documentation updated: track lanes,
  arrangement, transport bar, settings, icons, index. Gallery stage `t27` (`examples/t27_gallery.rs`)
  renders `docs/UI/snapshots/egui/t27-takes-{lanes,solo,fades,settings}-{1024,760}.png`.

### Differences from the approved UI proposal

- **U1:** a project without audio tracks shows only `MIDI REC` (as before). With audio tracks,
  from 1100 points both chips show; below 1100 one `REC` chip holds both menus (the proposal moved
  them into Transport Settings below 860 points; at 1024 points two full chips do not fit).
- **U4:** the S toggle is the shared solo lamp (lit in the solo colour, not `accent`); the take gain
  is the shared value slider's track form (96 points, a 0 dB mark, the value beside it) rather
  than a groove with a cap. An audio take lane is at least 48 points (the user found the 24-point
  minimum pushed the S lamp out of the lane), so the two-row header always shows and the 24-point
  one-row form and gain chip are gone; `Plays …` shows from 64 points. There is no Take gain…
  call-out (Reset Take Gain is in the menu).
- **U5/D70:** Option + vertical drag steps shapes from the fade handle only (not anywhere on the
  curve); a fade, shape or cut-crossfade drag draws its result live, but fades and crossfades are
  not previewed while parts are moved; there is no hover chip on a part crossfade.
- **U7:** the shape choices are captioned rows in the part menu (the menu primitive has no
  submenus).
- **U8:** as proposed, but the Comp crossfade slider is 96 points.

## Verification — 2026-11-23

Automated (all on macOS arm64, `rtk cargo` with `--locked`):

- `cargo test` — 370 passed, 35 ignored (17 suites); `cargo clippy --all-targets -- -D warnings`
  clean; `cargo fmt --all --check` clean.
- Model: equal-power and equal-gain sums at comp cuts and part crossfades, 0 ms hard cut,
  crossfade fitting, Flatten sample-identical to the comp (`tests_t27.rs`), Crossfade Selected
  Parts extension and refusals, reconciliation keeping pre-T27 overlaps covering, groups, slip,
  take gain, solo, Delete Take down to an ordinary part, JSON round trip.
- Engine: summed voices and ramps in one span (`disk.rs`); the reader streaming test passes.
- Session: one undo step per audio edit, no step for a no-op, solo ended by a comp edit and by
  undo, Take to New Track and its undo, audio record mode separate from MIDI, the anti-click
  preference saved; recording commits in Merge, Replace and New take including joins, loop
  passes and groups (`audio_take.rs` tests).
- UI: every gallery control named (including the new stage), transport and session layouts fit
  at 760 and 1024 points, lane strip splitting.

GUI evidence: the gallery renders above, compared by eye with the approved mockup (differences
listed above). Not yet checked by the user.

### For the user to check (GUI, listening, hardware)

1. Record two New take passes on one audio track over an existing part; open `T n`; comp by Select
   drag; drag a cut; listen across cuts at 10 ms and 0 ms; drag a cut's X edge on the track row and
   Option-drag it to Equal gain.
2. Record two audio tracks together in New take; comp one and hear both follow; Unlink Takes.
3. Slip a take with Cmd-drag; change its take gain; Solo Take and back; save, reopen.
4. Drag fade handles, step shapes with Option, move one part over another and hear the crossfade;
   Remove Fades; Crossfade Selected Parts on two split parts.
5. Toggle Anti-click fades in Settings › Editing and hear a hard split; change Comp crossfade and
   undo it.
6. Flatten Comp and hear it unchanged; Take to New Track; Delete Take down to one.
7. Loop-record New take passes; Replace over an existing part.

### User check round 1 — 2026-11-23

The user reported four problems; all fixed:

1. **Take lane header unlike the mockup** (no gain slider): the take gain is now the value
   slider's track form with a 0 dB mark and the value beside it.
2. **`Autosave failed: invalid audio track state`**: project validation still rejected take lanes
   on audio tracks (a T14 rule). Every audio part edit validates the project, so this was also
   the cause of 3.
3. **Select drag on a take lane made no comp**: the comp edit failed that same validation once
   the lanes were shown.
4. **A fade appeared only on release**: the lane now draws the edit a fade, fade-shape,
   crossfade-shape or cut-crossfade drag will make, while the pointer moves.

Round 2: the user confirmed comp, fades and Flatten work, and asked for a taller minimum lane
height because the S lamp spilled out of short lanes. Audio take lanes are now at least 48 points
(`Track::take_lane_height`; MIDI lanes keep 24).

Also fixed: an audio take lane consumed Escape on every frame. Regression tests:
`audio_tracks_and_parts_round_trip_and_audio_tracks_hold_no_instrument` (model),
`t27_audio_edits_are_undo_steps_and_a_comp_edit_or_undo_ends_the_solo` with shown lanes
(session), `dragging_on_an_audio_take_lane_comps_the_range`,
`dragging_on_an_audio_take_lane_in_the_app_sends_a_comp` and
`a_fade_drag_previews_its_edit_until_release` (UI). Snapshots re-rendered.
