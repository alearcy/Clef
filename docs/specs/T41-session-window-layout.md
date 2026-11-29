# T41 — Session Window Layout Cleanup

- **Status** — Done — 2026-11-22: rounds 1–6 implemented and confirmed by the user in the app; closed. 2026-11-22: round 4 (GUI review, Q1–Q7) drafted from the user's
  answers and approved by the user. 2026-11-22: round 3 (GUI review) approved by the user with the
  proposed defaults and implemented; awaiting the user's GUI check. 2026-11-22: round 2 (GUI review) approved by the user with the proposed defaults. 2026-11-21: Specification and proposed answers to the open questions
  approved by the user on 2026-11-21.
- **Priority** — P1 (user request: cleaner main window before further feature work).
- **Task** — [T41](../../TASKS.md)
- **Dependencies** — Builds on [T18](T18-ui-foundation.md) primitives and
  [T40](T40-editing-surfaces-cleanup.md) arrangement. Related exploration:
  [T42](T42-multi-project-tabs.md).

## Goal

Reorganise the main session window so the transport, tools, track headers, inspector, and
diagnostics each have one clear place, follow [docs/UI](../UI/README.md), and stop showing
debug text in the working area.

## Problems observed (2026-11-21, user screenshot `T12-listening-v2`)

1. Fit Width and Fit Height are one-way: after pressing them the tracks grow and there is no way
   back. The [tool row](../UI/views/tool-row.md) already specifies that pressing again returns to
   the previous view, lit `accent` while active.
2. Track headers are tall but only show name, a truncated plugin caption, and one glyph. Mute,
   Solo, Arm, and Monitor are missing.
3. The selected track header draws the [selection edge](../UI/components/selection-edge.md)
   only around its name slot, so the edge stops short of the arm control and the meter.
4. The transport is a floating box, not full width, and does not stand apart from the rest of the
   window.
5. Snap and the fit glyphs share space with the transport area instead of sitting in a tool row.
6. "Audio active" is shown under the project title.
7. The selected-track inspector floats at the right, half height.
8. The inspector shows a debug MIDI status line ("MIDI input unavailable / not selected /
   selected track").
9. A standalone Settings button duplicates the menu entry.
10. Device and engine diagnostics (sample rate, buffer, lead, plugin latency, clipped samples,
    Track diagnostics) sit as plain text at the bottom of the window.
11. The vertical zoom controls are not aligned with the horizontal ones at the corner they share.

## Decisions (2026-11-21)

Interview answers from the user, 2026-11-21:

1. **Fit glyphs are toggles.** Pressing Fit Width or Fit Height again restores the view saved
   before the fit. Each glyph is lit `accent` while its fit is active. Any manual zoom of that
   axis ends the fit state, and the saved view is discarded.
2. **Track header controls.** Every instrument header shows Arm, Mute, and Solo, in the
   order of the [track header](../UI/views/track-header.md) anatomy (right to left before the
   meter: Solo, Mute, Arm), using the existing primitives. Monitor is deferred to
   [T14](T14-audio-recording.md) (user decision, 2026-11-21): Clef has no monitor function yet,
   and it is defined for audio tracks. Header controls reuse
   ([mute and solo](../UI/components/mute-solo.md),
   [track-state button](../UI/components/track-state-button.md)).
3. **Selection edge.** The selected header draws the selection edge (the 1.5-point `accent`
   outline) around the whole header, not around the name slot only. Correction recorded
   2026-11-21: the first draft called the outline itself wrong; the selection edge is an outline
   by design.
4. **Transport.** Full window width, separated from the rest by a region shadow
   ([shadows](../UI/components/shadows.md), "Region"), as in the Composer DAW reference. The
   region shadow is implemented as a primitive, with its doc and golden.
5. **Tool row under the transport.** Snap, Fit Width, Fit Height, Add Instrument Track, and a
   track search field move into a [tool row](../UI/views/tool-row.md) below the transport. Add
   Instrument Track and the search field sit at the left, above the track headers.
6. **Remove "Audio active".**
7. **Project title stays where it is.** Multi-project tabs are a separate exploratory task,
   [T42](T42-multi-project-tabs.md).
8. **Left column.** The inspector moves to the left. One column of `inspectorWidth`: the
   inspector in the top half, the selected track's [channel strip](../UI/views/channel-strip.md)
   in the bottom half, each with its own scroll. The channel strip reuses the mixer strip code.
9. **Remove the debug MIDI status line** from the inspector.
10. **The in-window menu bar stays** (File / Edit / … is Clef's own, not the OS menu).
11. **Remove the Settings button.** Settings remains in the menu. Commands… stays.
12. **Transport format readout.** The transport shows the sample rate and the recording bit depth,
    for example `48 kHz · 24-bit`. Finding during implementation (2026-11-21): Clef records MIDI
    only, so no recording bit depth exists yet (the engine's 24-bit WAV writer is the offline
    render, not a recording format). The transport shows the device sample rate now; the bit
    depth joins it when [T14](T14-audio-recording.md) defines the audio recording format.
13. **Status bar.** The remaining diagnostics (requested and actual buffer, lead, plugin latency,
    clipped samples) move to one compact status row at the bottom of the window, `secondary`
    text. Track diagnostics becomes a panel opened from the Window menu.
16. **Editor and Mixer buttons in the status bar** (added at approval, 2026-11-21). Centred in the
    status row, two clickable labels behave as buttons: **Editor** opens the editor of the selected
    track (the MIDI piano roll today, the audio editor once T14 exists) and **Mixer** opens the
    mixer. Each is lit while its view is open and closes it on a second click.
14. **Master row unchanged** for now.
15. **Zoom controls.** The horizontal zoom controls stay as they are. The vertical zoom controls
    move so that both pairs meet cleanly at the shared bottom-right corner of the arrangement.

## Round 2 — GUI review (2026-11-22)

The user checked the first implementation in the running app and left 15 comments on the
screenshot (Claude Design canvas "T41 GUI review"). Interview answers the same day are marked
**(user)**; items marked **(proposed)** are defaults written for approval.

### Layout fixes

R1. **Transport margins.** The transport band keeps the 12-point side margins of the rest of
    the window instead of bleeding to the window edges; region shadow unchanged.
R2. **Snap moves into the transport**, after the musical position.
R3. **Tool row order.** Track search first, then a create-tracks glyph as tall as the search field
    (24 points), coloured orange **(user)**: the existing `CREATE` role (#E0913A, D101: the "+" that creates a track), so no new token; the fit toggles move to the
    right end of the row.
R4. **Left drawer toggle.** A glyph at the left end of the status row shows and hides the left
    drawer; hidden, the drawer gives its width to the arrangement. Saved per window session only
    **(proposed)**.
R5. **Editor | Mixer** are flat clickable texts with a divider between them, not buttons: the
    [tabs](../UI/components/tabs.md) look, `accent` while shown, `secondary` otherwise, and a
    click on the shown one hides it.
R6. **Drawer split by content.** The inspector takes the height of its content; the strip area
    takes the rest. No empty half.
R7. **Two strips, as in Logic.** The strip area shows the selected track's strip and, beside it,
    the strip of its output destination (its bus, else Master).
R8. **Inspector buttons removed.** Rename, Move Up / Down, Remove Track, Open Editor and Close
    Editor leave the inspector. Remove Track stays a command and a header context-menu entry;
    plugin editors open from their slot in the strip.
R9. **"Audio active."** no longer appears in the status message.

### Interaction

R10. **Inline rename.** Double-click a header's name to edit it in place. Enter commits; Tab
     commits and starts renaming the next track (Shift+Tab the previous one); Escape cancels.
R11. **Drag to reorder.** Press on a header (not on its controls) and drag vertically past
     4 points: the header lifts and follows the pointer, and the other headers slide out of its
     way with a short animation (about 120 ms ease-out) **(user: animation, no accent line)**.
     Release moves the track as one undo step; Escape cancels and everything slides back.
R12. **Drag-paint Mute and Solo** **(user: not Arm; Arm stays single-track)**. Pressing a lamp
     toggles it; dragging over the same lamp of other tracks (vertically in headers,
     horizontally in the mixer) sets them to the same new state. The gesture is one undo step
     **(proposed)**.

### Create tracks dialog

R13. The create glyph (and a Track menu entry "New Tracks…", **(proposed)**) opens a dialog
     **(user)**: number of tracks (1 up to the project limit), type (Instrument / Bus), name
     (numbered "Name 1…n" when more than one), and for Instrument tracks an optional instrument
     plugin loaded on each new track. Add Instrument Track and Add Bus stay quick commands.

### Counters and project format

R14. **Wider position display.** The segment display holds bar.beat.tick and a second counter
     the user picks by clicking it **(user)**: time `h:mm:ss.mmm`, samples at the running rate,
     or SMPTE `hh:mm:ss:ff`. SMPTE frame rate is chosen in the same menu: 24, 25, 30, default
     25 **(proposed)**. The choice is saved with the project **(proposed)**.
R15. **Format readout.** Beside the counters, on two small rows: the project sample rate
     (`48 kHz`) and bit depth (`24-bit`). Clicking either opens a Project Format dialog.
R16. **Project Format dialog.** Sample rate sets the rate of the project's audio override
     (T39) **(user)**, creating the override from the current settings when the project has
     none, and restarts audio at that rate; a rate the device refuses leaves everything unchanged
     with a clear error. Bit depth: 16, 24, or 32-bit float, default 24 **(user)**, saved in the
     project and used by audio recording once T14 exists. Project format version 7 adds the bit
     depth and the counter choice; older projects load with the defaults.

## Round 3 — GUI review (2026-11-22)

The user left 15 comments on four screenshots (Claude Design canvas "Clef screenshot review":
Mixer, Editor + Piano Roll, Editor with no clip, Editor after round 2). Interview answers the
same day are marked **(user)**; items marked **(proposed)** are defaults written for approval.

### Bottom panel: Editor and Mixer

S1. **The mixer docks like the editor.** It opens in the bottom panel under the arrangement,
    not over the whole workspace. Editor and Mixer are exclusive **(user)**: opening one closes
    the other, as the Editor | Mixer tabs in the status row already show.
S2. **Panel window controls.** The right end of the panel's tool row holds three glyph buttons,
    the same for Editor and Mixer: **Detach** (moves the panel into its own OS window, an egui
    viewport, which can sit on another monitor), **Half / Full** (toggles the panel between half
    the editing column's height and the whole of it, the arrangement hidden; lit `accent` while
    Full), and **Close** (X). The piano roll's text "Close" button is removed **(user)**.
    **(proposed)** The detached window has the same row with Attach in place of Detach; closing
    it closes the panel; the next open uses the last mode (docked or detached). Mode and
    Half / Full are window-session state, not saved in the project.
S3. **No panel titles.** The "Mixer" and "Piano Roll" headings are removed.
S4. **"+ Bus" removed** from the mixer **(user)**: buses are created from New Tracks… and the
    Add Bus command.

### Piano roll

S5. **Fit glyphs right-aligned** in the piano roll tool row, just left of the S2 controls.
S6. **MIDI Functions drawer.** The MIDI Functions toggle opens a drawer inside the editor, left
    of the keyboard, instead of a row above the grid. Its sections (Quantize, Transpose,
    Humanize) are stacked vertically, each an accordion that expands and collapses with a
    quick animation (about 120 ms ease-out, as R11) **(proposed)**. Several sections may be open
    at once; open state is window-session only **(proposed)**.
S7. **Velocity handles.** Each velocity stem ends in a filled dot (lollipop) that is the grab
    target; the dot takes the note colour, `accent` outline when selected **(proposed)**.
S8. **Keyboard shading.** A light shadow gives the keys depth without skeuomorphism: white keys
    get a faint bottom-edge shade, black keys a short drop shadow onto the white keys
    **(proposed)**, from existing shadow tokens.

### Empty states

S9. **One empty-state primitive**, centred horizontally and vertically in its area: a large
    icon (48 points, `secondary`) above one line of text. Used by the editor with no clip
    selected ("Select a MIDI clip in the arrangement."), the mixer with no tracks ("No tracks
    yet."), and the arrangement with no tracks ("No tracks yet.") **(proposed wording)**, each
    with its own icon (piano keys, faders, track lanes) **(proposed)**. Doc and golden in
    `docs/UI/components/`.

### Arrangement

S10. **Resizable track column.** The divider between track headers and timeline can be dragged;
     a command (View → Wider / Narrower Track Column, **proposed**) steps it by 20 points. Width
     range 160–400 points, default the current width **(proposed)**; saved with the window
     session only **(proposed)**.
S11. **Ruler labels and a second ruler.** The left end of each ruler, above the track headers,
     carries a label naming its unit ("Bars"). A context menu on the label adds or removes a
     second ruler below the first whose unit is Time, Samples, or SMPTE, chosen from the same
     menu. Its unit is independent of the transport's second counter **(user)** and saved with
     the project **(proposed)**, so the project format version moves to 8.

### Transport

S12. **Format readout as digits.** The sample rate and bit depth use the transport's segment
     digits like the counters, on two rows: sample rate on top (`48.0` with `kHz`), bit depth
     below (`24` with `bit`) **(user layout; proposed unit captions)**. Clicking still opens
     Project Format (R15).

Not changed: the transport's second counter (R14) remains independent of the S11 ruler.

## Round 4 — GUI review (2026-11-22)

Seven comments from the user on the running app (screenshot of `T12-listening-v2` with the New
Tracks dialog open). Interview answers recorded as **(user)**.

Q1. **Windows open centred.** Every floating tool window (New Tracks, Project Format, Audio/MIDI
    Settings, Choose Instrument, confirmations, History, Commands…) opens centred on Clef's
    window **(user: all)**. egui places windows inside the app window, not on the physical
    display. A window the user moves keeps its place for the session (egui memory), as before.
Q2. **Segmented control is flat (user).** The depth rule stays: *raised* for every control you
    press or type into, *recessed* only for travels other controls move along (fader grooves,
    scroll tracks). The segmented control becomes *flat*: a `field` well with a 1-point
    `divider` edge, no top light and no inner shadow; the lit segment is a flat `peacock` fill.
    Foundations › Depth names the three cases.
Q3. **New Tracks keeps its instrument.** Not reproduced: the dialog keeps the chosen instrument
    (new UI test) and the session loads it on every new track (new native test with TestSynth).
    The user had to apply Audio/MIDI Settings to start audio **(user)**. Hazard found on that
    path: starting audio at a rate other than the workers' clears every track runtime, which
    silently drops an instrument load still in flight, so the new track stays empty. Audio now
    waits to start automatically until no instrument is loading (Settings already refused to
    apply while one loads). Why audio did not start on its own is not known; the status row
    shows the reason when it fails.
    **Root cause found after the user's retest (2026-11-22):** Kontakt 7, Opus, SINE Player and
    Falcon (VST3) fail with "unsupported VST3 stereo audio bus layout"; Zebra2 and ZebraHZ load.
    The VST3 bridge (`native/vst3_bridge.cpp`, `stereo_buses`) accepts an instrument only with
    exactly one stereo output bus and no input bus, so multi-output or sidechain instruments are
    refused by New Tracks and Choose Instrument alike. The user saw no message. Supporting those
    layouts is a plugin-hosting change outside T41, to be agreed with the user in its own task.
Q4. **Loop lane label.** The header column carries "Loop" (caption, `secondary`, right-aligned)
    beside the loop lane, like the ruler labels.
Q5. **Editor zoom glyphs meet at the corner (user).** The piano roll's vertical bar still scrolls
    only the pitch grid, but its −/+ sit at the bottom of the column beside the horizontal bar,
    the same distance from the corner as the horizontal −/+, as in the arrangement. The column
    beside the controller lanes stays empty.
Q6, Q7. **No red outlines.** Debug builds outlined widgets in red for one frame when Full height
    was toggled and when another track was selected with the editor open: egui's
    `warn_if_rect_changes_id` flags a widget whose ID changes at the same rect. Fixed at the
    source: the lower panel draws in a global ID scope (egui's automatic IDs otherwise count the
    widgets its parent drew before, and Full height skips the arrangement), and channel strips, insert rows and send rows
    use positional IDs, so the drawer swapping one track's strip for another moves no ID. A
    gallery test fails on any red outline across those transitions.

## Round 5 — New Tracks while plugins scan (2026-11-22)

P1. Opening New Tracks with an empty catalog starts the plugin scan (about 10 seconds for the
    user's 156 bundles). Until it ended, the Instrument menu offered only "None" and the caption
    said "No instruments scanned yet". Now the menu reads "Scanning…" and is disabled, with a
    spinner and "Scanning plugins in isolated processes…", until the scan ends. After the scan
    an empty catalog says "No instruments found. Install a VST3 or CLAP instrument, then Window ›
    Rescan Plugins." Keeping the catalog between launches belongs to T16.

## Round 6 — Search and keyboard in plugin pickers (2026-11-22)

User request after round 5, behaviour approved in the interview **(user)**.

K1. The New Tracks instrument menu, the insert effect picker and Choose Instrument share one
    [search list](../UI/components/search-list.md). It opens with the search field focused.
    Typing filters by name and format. ↑/↓ move the highlight, starting on the current choice,
    else the first match, and skipping disabled entries. Return picks; Escape closes without a
    change; the pointer works as before. The list scrolls to keep the highlight visible.
K2. The New Tracks menu stays open while the field is clicked and closes on a pick, a cancel
    or a click outside (`search_menu_button`).

## Scope

In scope: the items above, their UI documentation updates (transport bar, tool row, track header,
window, multitrack session, channel strip, scroll and zoom bars, shadows, and `docs/UI/index.md`),
and the gallery goldens for new or changed primitives.

Out of scope: multi-project tabs (T42), Master row changes, clip colours and MIDI preview
rendering, menu bar changes.

## Acceptance criteria

1. Fit Width and Fit Height toggle: second press restores the previous zoom and scroll on that
   axis; lit while active; a manual zoom clears the lit state. Covered by a unit test.
2. Each instrument header shows working Arm, Mute, and Solo controls, dispatched through
   the command registry, with tooltips that show live shortcuts.
3. The selected header shows the selection edge around the whole header.
4. The transport spans the window width and casts a region shadow; nothing else uses it as a rule.
5. The tool row sits under the transport with Add Instrument Track, track search, Snap, and the fit
   glyphs; the transport no longer hosts them.
6. "Audio active", the inspector MIDI debug line, and the Settings button are gone.
7. The left column holds the inspector (top half) and the selected track's channel strip (bottom
   half); the right inspector is gone.
8. The transport shows `<rate> kHz` (the bit depth follows with T14); the status row shows the other diagnostics;
   Window → Track Diagnostics opens the diagnostics panel.
9. The status row shows centred Editor and Mixer buttons that toggle the piano roll of the
   selected track and the mixer, lit while open.
10. The vertical and horizontal zoom controls meet at the corner without overlap or gap.
11. `cargo fmt`, `clippy -D warnings`, and `cargo test` pass; gallery goldens updated; the user
    checks the GUI.

## Resolved questions (approved 2026-11-21)

1. **Track search behaviour.** Does typing filter the visible tracks, or only highlight and scroll
   to the first match? Decision: filter, Escape clears.
2. **Default track height.** With header controls added, what is the minimum row height that
   keeps all four controls visible? Decision: the header density rule in the track header doc;
   below 30 points the controls switch to compact targets.
3. **Left column toggles.** Should the inspector and channel strip each be hideable (giving their
   space to the other or to the timeline)? Decision: not in this task.

## Evidence Archive

See [T41 history and verification](../evidence/T41-session-window-layout.md) for progress,
commands, results, failures and verification limits.
