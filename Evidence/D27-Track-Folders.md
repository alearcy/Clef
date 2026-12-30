# D27 — Visual folders convertible to buses · evidence

[Specification](../Specs/D27-Track-Folders.md)

## Validation

Record automated tests, native GUI launch/gestures, listening and physical hardware separately. Implementation and validation have not started. Delegate focused DSP, latency/PDC, sample-accurate or critical real-time validation to the configured DSP specialist only when relevant.

## Implementation (2026-10-26)

- **Folder definitions live in the Tracktion edit state** (`composerFolders` with one `FOLDER` child per folder: `id`, `name`, `colour`, optional `parent`, optional `bus`), and membership is a `composerFolderId` property on each track state. Both are musical/structural state, so they persist with the document and participate in Tracktion undo. Folder ids are generated in `Source/TrackFolders.h`/`ProjectSession` and never reused.
- **Collapse is view state**: `collapsedFolders` is a session-memory set, so toggling it never dirties the document, never enters undo and is not saved (it resets on reopen). Nothing in the model depends on it.
- **A visual folder changes presentation only.** Creating one writes the folder definition plus membership; channel outputs, plugins, sends and clips are untouched. Members are indented under the folder header row; nesting is a `parent` id and is rejected when it would close a hierarchy cycle.
- **Conversion to a bus** is one undoable transaction: it creates a `bus` channel (D26 role) named and coloured like the folder, moves it immediately before the first member, records each member's current output descriptor in the folder's `ORIGINALROUTES` log, and routes the members into it. A nested folder's new bus is routed into its parent folder's bus, so nesting sums upward. `folderOutputPreview` lists every output that will change; the arrangement shows that list in the confirmation before applying.
- **Conversion back refuses to guess.** `folderConversionConflicts` reports a member routed elsewhere, a bus channel hosting a non-default plugin, an outside route into the bus, a missing bus channel or a nested bus folder; the conversion fails with those conflicts and mutates nothing. When clean, it restores each saved output descriptor, drops the log and deletes the bus channel in the same transaction. `convertFolderToVisual` is offered only for bus folders and `folderToBus` only for visual folders, so the command registry never exposes a no-op.
- **Membership changes are routing changes in bus mode**: moving a channel into a bus folder records its output and routes it into the bus; moving it out restores the recorded output (or the master output when no record exists). Every route change is validated for feedback loops *before* any mutation, so a rejected move is atomic.
- **Remove vs delete are separate**: `removeFolder` (with its command) keeps the channels, re-homes them to the parent folder and drops the definition, converting a bus folder back first; `deleteFolderWithContents` (own command, own confirmation naming the channels) deletes the folder and its channels with explicit route disconnection, in one undoable transaction.
- **Presentation and accessibility**: folder header rows render a disclosure triangle, folder name, colour wash/strip and, for a visual folder, a "visual folder" subtitle — no channel controls, so a visual folder never pretends to have an audio channel. A bus folder row *is* the channel row (no duplicate), so its mute/solo/sends/effects/output controls are the D26 channel strip; at narrow column widths mute/solo move into the row's overflow menu to keep the folder name readable. Members are indented, a folder guide line marks membership, collapsed members keep their model state and remain editable while hidden, and `Arrangement::rowInfo`/`rowOfTrackIndex` expose the row model read-only for checks and accessibility work.
- **Commands** (appended ids, no renumbering): Group tracks in folder, Move tracks to folder, Collapse or expand folder, Convert folder to bus, Convert bus folder to visual, Remove folder keep tracks, Delete folder and tracks. All appear in Actions/Commands search, accept user-assigned keystrokes, are enabled only when a folder target exists (except grouping), and folder/flag menus show live bindings. Folder rename, colour, nesting and membership targets are parameter choices inside those surfaces, following the existing colour/output precedent.

## Revision 2026-10-30 (user review)

- Visual folder rows are resizable by their lower edge (`folderHeight`/`setFolderHeight`, FOLDER attribute, undoable) and start at the Normal height; name on the top line, subtitle under it.
- Nested headers step right as a whole (12 px per depth) and the gutter carries one continuous rail per enclosing folder in its colour, replacing the short guide line that collided with the controls.
- Folder colour is chosen with the shared colour picker (plus Reset), not a swatch list. A bus folder's strip washes like a track's.
- Evidence: `ArrangementStateChecks::folderLayout` (default/validated/undoable height, row height, header offsets, ruler entry); render `folder-layout.png`, inspected. Full ctest 5/5. Native gestures not driven.

## Acceptance and evidence (2026-10-26)

### Automated

Debug macOS arm64, local Tracktion 3.5.0 / its JUCE 9.0.5 submodule: `cmake --build build-tracktion-matched --parallel 8` and `ctest --test-dir build-tracktion-matched --output-on-failure` → 4/4 passed (MidiEditing, ProjectSession, Transport, TracktionFeasibility); the app bundle builds.

`Tests/TrackFoldersChecks.h` covers: visual grouping that leaves outputs and roles untouched; membership per channel; rejected bus membership and blank names; rename (with undo/redo), colour and nesting including cycle rejection; collapse that does not dirty the document, keeps membership, hides member and nested rows while keeping unrelated rows and keeping the hidden channel editable; the row model (header before members, indentation depth, single row per bus folder without a duplicate); save/reopen of folders, names, colours, nesting and membership with collapse reset and a clean document; conversion to a bus (preview text, bus channel role/name, members routed, Tracktion's own `getInputTracks` summing list containing both members) with undo/redo; membership moved in and out of a bus folder with output restoration; conversion-back conflicts for a changed member route and for a bus hosting an effect, then a clean conversion back that restores every saved output and removes the bus; nested bus folders summing into the parent bus and blocking the parent's conversion back until handled; remove-keeps-tracks and delete-with-contents with one undo restoring folder and channels; and folder-target resolution for commands. `Tests/CommandChecks.h` registers the seven folder actions, verifies they carry no default keystrokes, are discoverable in search, are enabled only with a folder target, that grouping creates a folder through the shared command, and that folder-mode enablement flips correctly.

Rendered evidence: `--render-commands <dir>` writes `d27-folders.png` (visual folder with a nested folder and indented members) and `d27-bus-folder.png` (bus folder row carrying the channel controls). These checks do not prove audible summing, fader/pan effect on the bus, or latency compensation.

### Native GUI

The rebuilt Debug app was launched with `open -n` and its process verified. Folder drag targets, disclosure clicks, context menus, inline folder rename, keyboard-only navigation and VoiceOver were not driven manually.

### Listening, latency/PDC and hardware

Not performed. No audio interface, plugin or listening environment was used, so summing gain, bus solo/mute by ear, PDC and real-time behaviour remain unverified.

### DSP specialist

Not delegated: this session exposes no subagent/delegation tool and no substitute model was used. Sample-accurate verification of folder-bus summing stays open.

## Follow-up 2026-10-26 — multi-selection grouping, contained-channel routing, drag and drop

- **Multi-selection grouping:** a track-context action on one of several selected channels used to collapse the selection to that channel before invoking the shared command, so only one channel joined the folder. `onTrackCommand` now keeps an existing multi-channel selection (and only selects the target when it is outside it), so *Group tracks in folder* and *Move to folder* apply to every selected channel. The folder's own context menu also gained *Move Selected Tracks Into This Folder* as a direct action.
- **Every contained channel feeds the folder bus:** conversion used the folder's direct members only, so channels inside a nested folder kept their own output and bypassed the bus. Membership is now resolved through the whole folder chain (`folderTracksDeep`), and a single membership rule (`applyFolderRouting`) picks the innermost enclosing bus folder — so nested channels route into the folder bus, nested bus folders sum into the parent bus, and a channel that leaves every bus folder regains the output recorded before it was first routed.
- **Output restoration is chain-aware:** the saved-output lookup walks the membership chain, so a channel inside a nested folder restores the route its *ancestor* bus recorded instead of falling back to the master output. A route is never re-recorded when the channel already feeds that bus, so no previous output is lost.
- **Mouse drag inside the sequencer:** dragging a channel header now reorders channels and moves them in or out of folders in one undoable gesture. The drop position decides membership — dropping under a folder header (or under one of its members) joins that folder, dropping under a channel outside it leaves the folder — and the indicator is drawn on the header column. Dropping at the very top uses a direct state move because Tracktion's insert point always names a preceding track. Bus channels (folder headers) are not draggable; parts keep their existing drag behaviour.
- **Evidence:** `Tests/TrackFoldersChecks.h` adds `checkFolderDragAndSelection` (multi-channel grouping, conversion routing for every contained channel, reorder inside a bus folder that keeps routing with one-step undo, drag out that restores the previous output with one-step undo, drag in from outside, reorder to the very top and to the end, and rejection of bus-channel drags). `Tests/CommandChecks.h` verifies that a context action on one of two selected channels groups both. Automated only: the mouse gesture itself, drop indicator placement and haptics across scrolling were not driven manually.

## User acceptance

2026-10-26: after trying multi-selection grouping, contained-channel bus routing and drag reorder/membership, the user confirmed "funziona" and asked to close the task. Audible summing and formal gesture checks remain unrecorded.

## Scrolling while a header is dragged — 2026-12-30

Composer: "quando trascino una traccia oltre lo spazio visibile, deve scrollare il sequencer mentre tengo ancora in drag la traccia".

- `Timeline::scrollTrackDrag` scrolls the rows from a 24 px zone at their visible top and bottom (between the sticky blocks),
  2 to 24 px every 30 ms with the distance; `beginDragAutoRepeat` keeps it going while the pointer rests.
- Debug `ctest` ProjectSession passed (`ArrangementStateChecks::trackDragScroll`: no scroll inside, partway drop at the visible
  edge, to the end, back to the top, one undo step). The full suite was not run. The gesture by hand is not verified.
