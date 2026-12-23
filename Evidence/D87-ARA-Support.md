# D87 — ARA 2 support: edit audio parts in Melodyne and other ARA plugins · evidence

[Specification](../Specs/D87-ARA-Support.md)

## Implementation (2026-11-14)

- **Build**: `ARA_SDK_DIR` is required whenever `TRACKTION_ENGINE_SOURCE_DIR` is set (root `CMakeLists.txt`);
  `ComposerSession` defines `JUCE_PLUGINHOST_ARA=1 TRACKTION_ENABLE_ARA=1`. Documented in
  `Research/TracktionProbe/README.md`.
- **Model** (`Source/ProjectSessionAra.cpp`): a part is in ARA when its clip's stretch mode is `ara` and it names
  the plugin. `editWithAra`, `renderAra`, `removeAra`, `reconcileAra`, `araEditorPlugin`, `showAraSelection`.
  Only VST3 ARA plugins are offered: Tracktion's host binds no other format.
- **Unavailable plugin**: the part is *dormant* (`composerAraDormant` on the clip, set and cleared without undo):
  the clip keeps `araPluginDescription`, plays through the normal stretcher, and wakes when the plugin is back
  (project open, plugin scan, quarantine change, undo/redo). The Edit's `ARADOCUMENT` is kept by Tracktion.
- **Render ARA to audio**: the part is copied with its ARA archive into a scratch Edit and rendered there (no
  gain, fades, track or master stage, anti-click off) to a 32-bit float WAV at the file's rate and channels,
  named "<part> ARA.wav" in the package's `Audio/`. Nothing in the project changes while it renders.
- **Copy, duplicate, split**: the copy's state carries the plugin's archive (Tracktion restores it); the source
  never keeps a stale archive.
- **Editor panel** (`Source/AraEditorPanel.h`): the embedded editor is the component Tracktion owns as the
  plugin's window (`ProjectSession::embeddedPluginEditor`), so its lifetime follows the ARA instance.
- **Commands**: `araEdit`, `araRender`, `araRemove` appended to the registry enum; part menu, Edit menu, Commands
  search (one "Edit with <plugin>" result per plugin replaces the generic row).

### Changes from the user's first GUI pass (2026-11-14)

- **Render is reversible** (asked: "as Studio One does, frozen rather than written for ever"; decisions: the same
  command returns, the badge stays fainter). A rendered part keeps its plugin, the plugin's edits and what it
  played (`composerAraRendered`, `composerAraSource/Speed/Offset/Reversed` on the clip, saved with the project).
  **Edit with <plugin>** on it restores the original file and the edits, through any trim, slip or stretch made
  since; a part reversed since must be reversed back first. **Remove ARA** on it discards the way back and keeps
  the rendered file. The name-row badge stays at 45 % ink; the tooltip ends "ARA: Melodyne, rendered". This
  replaces "Render … replaces the part with a normal audio part" above.
- **Transport keys in the embedded editor**: the plugin's native view took Space. Play / Stop, Stop and Go to
  project start are now picked up before the plugin under their live bindings (`Source/AraKeyMonitor.mm`); Record
  (a plain letter by default) stays with the plugin, which may be taking text. This narrows "record, locate" in
  Behaviour › Editing.
- **Overlays**: the plugin's native view covered the render question; the editor now hides while a question or
  Commands search shows.
- **Detach button**: shows the arrow coming back in while detached.
- **Quarantine**: there is no quarantine control in Settings › Plugins (D88 quarantines from a plugin slot). To see
  the unavailable state, load the plugin on an insert and use the slot's Quarantine plugin, or remove the plugin
  from the list.

### Changes from the user's second GUI pass (2026-11-14)

- **Detach button**: its state now updates at once when the editor is detached (it only did at the next refresh).
- **Quarantine**: an ARA plugin is in no slot, so D88's Quarantine plugin and Release plugin from quarantine now
  also act on the selected ARA part's plugin (part menu, Commands search); `quarantinePlugin` accepts a plugin
  used only by ARA parts.
- **Render loader**: an overlay with the parts' names and the kit sweep bar (moved from the D97 loading screen
  into the kit) shows while Render ARA to Audio runs.
- **Slow open** (Examples/Audio.composer, three ARA parts of 47–236 s, a 6 MB ARA archive): measured headless in
  Debug, 7.4 s to open, 7.0 s of it inside Tracktion's Edit load while Melodyne restores its document (the time
  is in Melodyne's own code; no part is re-analysed). Not changed: it is the plugin's restore, on the loader
  thread behind the loading screen.

### Findings in Tracktion's ARA host (reported, not patched)

1. Creating an ARA proxy outside an undo step writes the new plugin instance's state through the Edit's undo
   manager: an empty undo step that also ends the redo history. The app sets proxies up itself
   (`setUpAra`: new transaction, `setupARA`, `undoCurrentTransactionOnly`), which also restores the redo history,
   and does so eagerly after open, undo/redo, paste, duplicate, split and import.
2. A proxy kept alive by the playback graph after its clip stopped naming its plugin is destroyed outside an ARA
   editing scope (Melodyne reports an API violation). The app frees the playback graph around every step that
   takes a part out of ARA (`AraGraphRelease`), as D88's quarantine does.
3. Undo and redo drop a clip's proxy without capturing the plugin's edits; the app captures them before every
   undo and redo.
4. A plugin list scanned before ARA was enabled records no ARA extension: Melodyne must be removed from the list
   and scanned again once (Settings › Plugins).

### Differences from the approved mockup

- Board 2's header also holds the lower panel's existing close button, right of the detach button.
- Board 4's question is the kit notice box in a new question form (no glyph, no columns); its text ends
  "then reverses it." / "then opens Normalise." / "then opens Strip Silence.".
- The part menu's ARA group sits after Delete and before the fade rows (the board shows only the ARA rows).
- The plugin's native view is black in component snapshots; boards 2 and 3 are compared on header and notice.

### Verification (automatic)

- `ctest -R AraPlayback` (`TransportTests --ara`, with Melodyne 5.4.2): entering keeps the part and is one undo
  step; render where the part sits and after a move; 150 % edge stretch rendered by the plugin with no proxy;
  save and reopen with the same notes and no new analysis; copy and split are live ARA parts with the notes;
  two ARA parts, one leaves, redo history kept; Render ARA to audio matches the ARA render (largest difference
  below 0.02) and reverses; Remove ARA; undo of each; plugin removed from the list: opens, flagged, plays the
  original file, save keeps `ARAPLUGIN` and the description, live again when the plugin is back.
- `ctest -R AraUI` (`ProjectSessionTests --ara-ui`): registry, Commands search, availability, part menu, panel
  (embedded editor, minimum height, detach, re-attach, MIDI height back), badges, tooltips, unavailable notice,
  the render question, snapshots `UI/Library/snapshots/ara-*.png`.
- Full `ctest` in `build-tracktion-matched`: 35/35 passed.

Not verified automatically: listening, a real pitch edit carried through Render ARA to audio, copy and split
(only unedited analysis was compared), keyboard routing inside the plugin's editor, the plugin's cursor
following the transport, multi-track selection in the plugin, crash-guard behaviour with a crashing ARA plugin.

## Risks

- Embedding a plugin editor in the panel: minimum size, focus and key routing differ per plugin; only Melodyne
  is checked.
- Tracktion's ARA host is exercised here beyond the probe (copy/paste, split, stretch, undo of delete); a defect
  found there is reported, not patched.
- Real-time: ARA model edits during playback rely on Tracktion's try-lock; listening checks are required.

## RePitch analysed without end (2026-12-12)

RePitch kept 70 % of a core for 5+ minutes with one part (140 % with three) while Melodyne settled. A `sample` of the
process showed the loop: the plugin notifies content changed, Tracktion's `notifyARAContentChanged` calls
`ARAClipPlayer::contentHasChanged`, `internalUpdateContent` sends every playback region's properties again
(`updateRange`) even when nothing changed, and RePitch runs `UpdateAraDatabase` / `ExportVst3Region` and notifies
again. `cmake/TracktionMidiSafety.cmake` now generates `ComposerARAFileReader.cpp` that sends them only when the
clip's position, length, offset, speed, loop, name or colour changed. Three bass parts with RePitch: CPU 109 / 132 /
83 % in the first 15 s, then about 10 % and under 30 % afterwards.

## Slow opening and lost edits (2026-12-23)

`Examples/Audio.clefproject` (837 audio parts, 6 in ARA, 5 of them Melodyne parts saved asleep), copies only, with the real
plugins:

| | Open | Melodyne parts |
| --- | --- | --- |
| Before | 134.5 s (over 3 minutes in the app) | all 5 analysed again: 225, 115, 115, 228, 49 notes; the save shrank Melodyne's state |
| After | 5 to 8 s | all 5 restored without analysis: 86, 43, 43, 91, 16 notes, the same after saving, reopening and moving the project |

- **Slow**: Tracktion restored each plugin's whole archive once per audio part, in ARA or not. Only parts in ARA count now, and
  parts with saved IDs are not searched under the IDs of older versions.
- **Lost, sleeping parts**: a part woke after its plugin's document had been restored, so it started empty, and the next save
  replaced the stored edits. `keepStoredEdits` gives the part the stored archive before it wakes or a save can drop it.
- **Lost, moved project** (found by reading): of several pieces of one file only the first was mapped from its saved ID.
- `TransportTests --ara` covers two pieces reopened, moved, asleep and awake in the same session, and saved asleep: PASS.
