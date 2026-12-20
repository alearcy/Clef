# F20 — Fast manual save and autosave

Extends [D05](D05-Audio-Editing.md), [D108](D108-Session-Recovery.md) and [F03](F03-Window-Session-Transport-Polish.md).

## Behaviour

1. **Selective plugin state flush on save, autosave and templates.** Saving a project (`⌘S`, Save As), writing a recovery checkpoint (periodic, pre-recording or post-recording) and saving a project template flush only the external plugins whose state may have changed since the last flush:
   - plugins whose editor window is currently open;
   - plugins whose editor window was opened since the last flush (flushed once after the window closes, then cleared from the flush-needed set while remaining tracked for dirty-state checks until manual save);
   - external plugins restored by Undo or Redo (flushed once on the next save or checkpoint so their `ValueTree` matches the restored live instance);
   - newly created external plugins that have not yet written state to their `ValueTree`;
   - plugins marked changed by Tracktion's `ChangedPluginsList` (`audioProcessorParameterChanged`, `audioProcessorChanged`, parameter automation, editor resize).
   Built-in Tracktion plugins, modifiers, track clips, audio track outputs and ARA documents (when ARA clips are present) are still flushed normally, without calling `AudioTrack::flushStateToValueTree()` (which in Tracktion delegates to `Track::flushStateToValueTree()` and would unconditionally re-flush every plugin on the track).
2. **No redundant plugin flush during periodic autosave.** When periodic autosave runs `synchronisePluginState()` on an unmodified document, plugins flushed there are not flushed a second time during the same checkpoint tick.
3. **Cancellable background autosave.** An in-flight background recovery checkpoint checks a cancellation flag between stages (XML serialisation, validation, media carry and publication). Starting a manual save, retiring recovery, opening a new document or destroying the session cancels any in-flight background checkpoint instead of blocking until it finishes.
4. **In-memory checkpoint validation and single-pass XML write.** Manual save and recovery checkpoints write `Project.xml` directly through a buffered `FileOutputStream` into their existing atomic staging target (avoiding a redundant second `TemporaryFile` and rename). Recovery checkpoints validate document schema, XML nesting depth, articulations, directions, audio clip ranges and file size without re-reading and re-parsing the written XML file from disk.
5. **Fast idle save.** `flushForSave()` stops transport only when playback, recording, playlist playback, chord capture or live notes are active, avoiding unnecessary MIDI panic across all plugins and hardware devices when saving an already stopped session.
6. **Zero-cost warp cleanup when no warp copies exist.** `removeUnusedWarpCopies()` checks the package's `Audio/` folder for warp-copy filenames before scanning `edit->state`, and when warp copies do exist, collects only audio reference strings instead of inserting multi-megabyte plugin state chunks into a `std::set`.

## Out of scope

Changing the `.clefproject` on-disk XML format, moving manual save (`⌘S`) to an asynchronous background job, or patching Tracktion Engine's `ExternalPlugin`.

## Acceptance

1. **Automated:**
   - Saving a project with multiple external plugins flushes only plugins that are newly created, open, shown since the last flush, or notified as changed; untouched external plugins are not flushed again.
   - Opening, editing and closing a plugin editor captures its state on the first autosave or manual save; subsequent autosaves and manual saves do not re-flush the closed untouched plugin.
   - An external plugin whose parameter changes via host notification is flushed and round-trips through save and reopen.
   - A manual save while a background recovery checkpoint is in flight cancels the worker cleanly, saves the document and retires recovery without error.
   - Recovery checkpoints remain valid and reopenable, reject invalid state, and preserve D108 storage-failure retention and retry semantics.
   - `ProjectSession`, `SessionRecoveryStorage`, `SessionRecoveryUI`, `AudioRecording` and `Transport` tests pass.
2. **Manual on Mac:**
   - Composer saves (`⌘S`) and lets periodic autosave run on a real multi-track orchestral session with hosted instruments and confirms responsive save and no UI hitch.

## Evidence

[History and evidence](../Evidence/F20-Fast-Save.md).
