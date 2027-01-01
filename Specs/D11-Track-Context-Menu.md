# D11 — Track context menu: rename and delete

Status: DONE. User accepted 2026-10-25. Depends on D03/D08. Requested 2026-10-25.

## Scope and acceptance

Right-clicking a track header opens a menu with Rename Track and Delete Track, targeting the clicked track even when another track is selected. Use the existing JUCE interface and Tracktion model/history.

> **Rename was superseded by [D20](D20-Inline-Track-Renaming.md) on 2026-10-26.** The menu opens the
> shared inline editor there, never the dialog described below; the rename requirements are kept only
> as this task's history. Delete, its confirmation and the empty-project rules remain current, and the
> track menu is the surface that later backlog work extends (D50 pin, D54 track views).

- Rename presents the current name for editing. Confirm applies it everywhere the track name appears; cancel leaves it unchanged. Reject blank names.
- Delete removes the track and its contents, routes and hosted instrument through the owning model. Selection and the piano roll recover safely, including when deleting the active or final track; do not leave stale references.
- Rename and deletion are undoable/redoable. Undo restores deleted content, routing and instrument state. Save/reopen preserves the resulting project.
- Keep these actions available through a keyboard-accessible menu as well as right-click.

## Populated-track deletion confirmation — 2026-10-25

Deleting a track containing MIDI or audio parts now opens a confirmation popup naming the track. Cancel (the default action) leaves track, parts, selection and history unchanged. Delete track removes the captured track and all its parts through the existing undoable model operation. Empty tracks delete immediately. Both header and keyboard-accessible menus share this confirmation path.

Validation:

- Automated: `rtk proxy cmake --build build-tracktion-matched -j 4` passed; `rtk proxy ctest --test-dir build-tracktion-matched --output-on-failure` passed 4/4. Focused coverage distinguishes populated, empty and stale tracks.
- GUI: confirmation Cancel/Delete gestures remain unverified. CUA app binding repeatedly failed with `Computer Use server error -10005: timeoutReached`, using bundle ID, full app path and display name. Inventory still reported Composer DAW running; no app process was forcibly terminated.
- Manual acceptance still needed: delete a track with a part, cancel and verify both remain; repeat and confirm deletion, verify track and original part disappear, then Undo restores both. An empty track should delete without a popup. The former last-part replacement behavior is superseded by the empty-project requirement below.
- Listening/hardware: not exercised; this change adds a UI confirmation and does not change the deletion model.

## Empty sequencer after final-track deletion — 2026-10-25

- Confirmed final-track deletion leaves zero tracks/parts and invalid track/part selections. The arrangement fills the editor area and shows **No tracks yet** with guidance to add a track or import MIDI. Piano roll, note inspector and MIDI editing controls are hidden; track/instrument/routing actions are disabled where no track exists.
- Empty projects save/reopen normally. Add Track remains available; adding a MIDI part reopens the editor. Undo/Redo restore/remove the deleted track with its content and plugin state.
- Model reads tolerate absent selections; note edits, part seeking, routing and instrument loading reject invalid empty-project actions. File validation still checks existing MIDI/audio content.
- Tracktion scene state is initialized before clearing new/open/import history: restoring the final track must not create that internal tree recursively during Undo.
- Automated: `rtk proxy cmake --build build-tracktion-matched -j 4` passed; `rtk proxy ctest --test-dir build-tracktion-matched --output-on-failure` passed 4/4. Regressions cover zero-track save/reopen, empty-track and populated-track Undo/Redo, safe no-selection reads, rejection of stale editing/routing, creating a track/part after emptiness, plus existing audio/routing/plugin restoration.
- GUI: the running app contains unsaved changes and was left intact. Restart into the rebuilt app, cancel then confirm final-track deletion, verify the empty state and hidden MIDI editor, Undo/Redo, then add a track and MIDI part to reopen the editor. These gestures remain pending.
- Listening/hardware: not exercised; no DSP or scheduling changes.

## Final-part deletion — 2026-10-25

The composer confirmed the final-track empty-state behavior works, then requested the same ability for the final MIDI part. **Elimina parte** is now enabled whenever a part is selected. Deleting the last part leaves its track intact and closes the MIDI editor through the existing no-part state. Undo restores the part and its notes; Redo deletes it again. Save/reopen retains tracks without parts, and **+ Parte** can reopen the editor with a new part.

Validation: `rtk proxy cmake --build build-tracktion-matched -j 4` passed; `rtk proxy ctest --test-dir build-tracktion-matched --output-on-failure` passed 4/4. Focused regressions verify final-part deletion, stale-target rejection, retained track, note restoration through Undo/Redo, partless save/reopen, and creation of a new part. User confirmed the final-part behavior works and requested D11 closure on 2026-10-25. Listening/hardware were not exercised.

## Shift selection and batch deletion — 2026-10-25

- Click a track header to select it; Shift-click another header to select the inclusive range from the original anchor, in the order the surface shows its channels (arrangement rows, mixer strips, visibility panel); an FX track, bus or hidden track that lies elsewhere or is not shown never joins. All selected headers are highlighted. Plain track/part selection and creating/opening a project reset the range; routing/instrument controls continue to use the active endpoint.
- **Extend Track Selection Up / Down** (Shift+Up / Shift+Down, assignable) move the end of the range by one row shown, growing or shrinking it from the anchor, and scroll that row into view. They act while the track headers have the keys; a selected part, a time range or notes keep their own.
- Right-click inside the range or open **Track...** to use **Delete Selected Tracks**. Right-click outside the range still targets only the clicked track, preserving D11 targeting. Rename is disabled for a group.
- Delete/Backspace with the track-header timeline focused deletes the selected tracks. Piano-roll note deletion and text editing retain their own focus behavior.
- Both deletion paths capture stable identities. If any selected track has MIDI or audio parts, one popup names all targets; Cancel is the default and preserves them. Empty groups delete immediately. Repeated Delete cannot replace an outstanding confirmation.
- The shared batch operation validates every identity before mutation, deduplicates targets, retains plugin-state/editor/pending-load cleanup, and deletes through Tracktion in one transaction. One Undo restores the group, its order and content; Redo removes it again. Selection safely recovers after deleting all tracks.

Validation:

- Build: `rtk proxy cmake --build build-tracktion-matched --target ComposerDAWApp ProjectSessionTests -j 4` passed.
- Automated: `rtk proxy ctest --test-dir build-tracktion-matched --output-on-failure` passed 4/4. Added forward/backward/shrinking ranges, invalid selection, atomic stale-target rejection, duplicate/empty targets, one-step batch Undo/Redo with notes/order, save/reopen, Shift-header gestures and immediate empty-track Backspace deletion. Existing single-track content/routing/plugin checks exercise the shared deletion path.
- Native GUI (CUA): selected Piano and Traccia 2 with Shift, inspected both highlighted headers, pressed macOS Delete/Backspace and saw a popup naming both even though only Piano contained a part. Cancel preserved both tracks and the part. The Track... menu showed the same group confirmation; confirming removed both and closed the MIDI editor. One Undo restored both and the original part. Right-clicking a selected header also opened the group deletion confirmation; cancelled successfully.
- Test limitation: a draft dialog test crashed in JUCE's display lookup when creating an alert from the headless terminal process. Popup checks are recorded above as native GUI evidence; the automated suite covers the model, gestures and empty deletion without opening a dialog. No exhaustive VoiceOver, listening or hardware checks; no DSP/scheduling changes. Composer acceptance of this follow-up remains separate.

## Evidence

[History and evidence](../Evidence/D11-Track-Context-Menu.md).
