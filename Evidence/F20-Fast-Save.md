# F20 — Fast manual save and autosave (evidence)

Spec: [F20-Fast-Save.md](../Specs/F20-Fast-Save.md).

## 2026-12-20 — Root causes found and fixed

### Root causes identified
1. **Unconditional external plugin flush on manual save (`⌘S`), pre/post-recording checkpoints and templates**: `ProjectSession::save()` called `te::EditFileOperations(*edit).writeToFile(xml, false)` → `Edit::flushState()`, which flushed every plugin in the edit (suspending processing, calling `getStateInformation()`, Base64-encoding chunks) even when untouched.
2. **Hidden Tracktion double-flush in `AudioTrack::flushStateToValueTree()`**: `AudioTrack` inherits `ClipTrack::flushStateToValueTree()` → `Track::flushStateToValueTree()`, which loops over `getAllPlugins()` and unconditionally calls `flushPluginStateToValueTree()` on every plugin of every audio track. This had silently defeated selective plugin flushing in periodic autosave (`444c8dd`) as well as flushing every plugin twice in `Edit::flushState()`. Fixed by flushing track clips (`item->flushStateToValueTree()`) and `at->getOutput().flushStateToValueTree()` directly after selective plugin flushing.
3. **Repeated flushes of closed editors and double flush in `pollRecovery()`**: `pluginsShownSinceSave` kept closed editors until the next manual save, so every 60 s autosave re-flushed closed plugins and `pollRecovery()` flushed them twice when `!isModified()` triggered `synchronisePluginState()`. Added `pluginsNeedingFlush` (dropped once flushed after window close) and `openPluginsAlreadyFlushed` handoff from `synchronisePluginState()`.
4. **Undo/Redo restored plugin sync**: `deleteTracksInTransaction()` flushes plugin state inside the undo transaction, so undoing track deletion recreates the live plugin with the flushed state and then reverts `IDs::state` in the `ValueTree`. Added tracking in `undoTransaction()` and `redoTransaction()` so newly restored `ExternalPlugin` instances are marked in `pluginsNeedingFlush`.
5. **Blocking manual save on in-flight background autosave**: `save()` called `waitForRecoveryWorker()` without cancellation, waiting for an in-flight autosave (including XML write, re-parse and media carry) only to immediately retire it. Added `RecoveryWorker::cancel` checked between stages.
6. **Redundant XML temporary file and full disk re-parse on autosave**: replaced `XmlElement::writeTo(File)` (which created a second `TemporaryFile` inside `projectPackage::save` / staging directory) with a buffered 256 KB `FileOutputStream` (`writeXmlDirect`, `lineWrapLength = INT_MAX`), and replaced `readDocument(stage)` in `RecoveryWorker::writeCheckpointFiles` with in-memory `validateDocumentState(state)` plus written-size bounds verification.
7. **Unnecessary `stop()` and `edit->state` full-tree walk on idle saves**: `flushForSave()` now skips `stop()` (and its all-plugin `midiPanic()` + 48 MIDI messages per hardware device) when already stopped/idle; `removeUnusedWarpCopies()` checks `Audio/` for `* warp *.wav` files before walking `edit->state` and collects only warp-reference strings instead of inserting multi-MB plugin Base64 strings into a `std::set`.

### Automated verification
Command:
```bash
cmake --build build-release --target ProjectSessionTests TransportTests -j8
ctest --test-dir build-release --output-on-failure -R "^(FastSave|SessionRecoveryStorage|SessionRecoveryUI|AudioRecording|Transport|Templates|AudioEditingSession|StretchSession)$"
```
Result (2026-12-20, `build-release`, RelWithDebInfo):
- `SessionRecoveryUI`: Passed (1.26 s)
- `SessionRecoveryStorage`: Passed (0.70 s)
- `FastSave`: Passed (2.15 s)
  - `PASS: F20 fast save and autosave (initial 20-plugin save=245.728 ms, untouched save=17.7584 ms, periodic autosave message thread=0.107542 ms)`
- `AudioEditingSession`: Passed (2.66 s)
- `StretchSession`: Passed (0.60 s)
- `Templates`: Passed (1.84 s)
- `Transport`: Passed (24.91 s)
- `AudioRecording`: Passed (6.27 s)

Note on `ProjectSession` aggregate test: running `ProjectSession` hits a pre-existing unrelated failure in `Tests/CommandChecks.h:452` (`ids.size() == 630`, currently 631 after D138 added `Check for Updates...` in commit `57619cb`). F20's `HostedInstrumentChecks` and 20-plugin benchmark run in the dedicated `FastSave` test.

### Manual verification on Mac (2026-12-20)
- Composer tested `Clef.app` (`build-release`, RelWithDebInfo) on Mac and confirmed: "ok decisamente meglio".
