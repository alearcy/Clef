# Applying the kit to Clef

## Ownership and lifetime

The kit has no Tracktion include or model dependency. It paints JUCE components, so it can coexist with the verified Tracktion/JUCE pairing and later Windows builds. On macOS the parent CMake directory must enable OBJCXX before importing the kit; the existing DAW root already does. Do not create another Edit, track list, plugin chain, automation model, command registry or undo stack to use it. Do not edit `/Users/arcy/dev/JUCE` or the checked-out engine.

`LookAndFeel` is a member that must outlive its styled controls. Set it on the containing component, detach with `setLookAndFeel(nullptr)` before it dies, and assign it explicitly to independently hosted dialogs/popups as the existing app already does. Avoid process-global `setDefaultLookAndFeel` so hosted third-party windows are not inadvertently restyled.

## Existing source integration points

These were inspected on 2026-10-26; none is changed by installing the kit.

| Existing file | Applying the style |
| --- | --- |
| `Source/ComposerTheme.h` | Adopted role adapter over this kit (`composer::palette`) plus `foregroundOn` and `applyComposerLookAndFeel(style::LookAndFeel&)`. Keep it a thin naming layer; never reintroduce literal colours or a second palette. |
| `Source/MainComponent.h/.cpp` | Own the new LookAndFeel with safe lifetime; replace toolbar text buttons with ToolButton; retain explicit editor visibility and native field editing. Use the left inspector label Plugin and one set of M/S controls below pan. |
| `Source/Arrangement.cpp` | Its custom painting has hard-coded light colours. Replace those semantic roles; use `layoutTrackHeader` for both painting and real button hit areas. Keep fixed headers during horizontal scroll, range selection, track heights, view collapse and inline rename behavior. |
| `Source/PianoRoll.cpp/.h` | Apply canvas/grid/note roles to custom painting. Keep arrangement and piano-roll tool states independent. Preserve resize, marquee, velocity, selection, keyboard and tempo-coordinate behavior. |
| `Source/Commands.cpp`, `Source/MainCommands.cpp` | Restyle custom command-search rows and native shortcut UI; retain the sole action registry and `updateCommandHints()` flow. |
| `Source/ProjectSession.*`, `TrackFolders.h`, `TrackRouting.h` | Supply existing identities, folder depth/role, part positions, track colours and live parameter values. Do not change their behavior as a side effect of styling. |

Do not simply map every old `palette::green` to one new colour: content uses track colours, active control glyphs use `colours::accent`, and structural separators use neutral tokens.

## Track and folder headers

```cpp
const auto r = composer::style::layoutTrackHeader(headerBounds, folderDepth);
muteButton.setBounds(r.mute);
soloButton.setBounds(r.solo);
recordButton.setBounds(r.record);
// Paint the row/name with paintTrackHeader; real buttons retain their own events/accessibility.
```

Depth 0 is ungrouped; each level adds exactly 16 logical pixels to the name position, leaving the M/S/record columns fixed. Nesting saturates before the name overflows. Below 160 logical pixels, controls use the returned overflow area; the host must expose the same actions through a real keyboard-accessible overflow button and its registry. An ellipsised name needs a full tooltip. Folder rows use `paintFolderHeader`, without connector lines. Folder collapse must reuse existing view state, not hide/delete model tracks.

Use the existing `ValueTree`/track identities in event callbacks, not row indexes. Keep visual folders distinct from explicit bus folders and separate FX-return/bus channels. `ChannelRole` is a drawing role, never permission to infer or change audio routing.

## Folder part previews

Build a message-thread view of the real child parts and pass their **absolute project beats** as `FolderPart` values. If starting with Tracktion seconds, convert through the edit's tempo sequence; never assume `seconds * BPM / 60` for a changing tempo map. Include only the children in the folder, with a stable child-row index and the real track colour. Treat audio and MIDI parts as region rectangles. Actual audio waveforms are outside this kit.

`folderPartBounds` maps start/duration onto the same visible beat range as the timeline, clips both edges and rejects invalid data. `paintFolderPreview` keeps every rectangle inside the folder stripe. Refresh when part timing, colour, folder membership or view range changes. These previews are read-only; do not manufacture editable duplicate clips.

## Piano roll and controller lanes

Feed the roll with the same absolute project beats the arrangement uses (or the part-local beats, consistently) and let the kit map them; the host owns zoom, scroll and the chosen quantization. `paintKeybed`, `paintPitchRows`, `paintRollGrid`, `paintRollRuler` and `paintPlayhead` are pure painters over a rectangle plus a visible beat range — they read no model and start no timer. The keybed's sounding overload takes a 128-entry flag array and a colour: the host decides what sounds (live input or playback); the kit only lights the matching keys and paints nothing else. `keybedKeyBounds` returns the same key rectangle the keybed paints, so a host can hit-test keys without duplicating the piano geometry.

```cpp
const auto area = gridArea; // right of the keybed, below the ruler
paintPitchRows(g, area, lowestPitch, highestPitch, rowHeight);
paintRollGrid(g, area, viewStartBeat, viewLengthBeats, beatsPerBar, gridBeats);
paintNote(g, noteBounds, trackColour, NoteState::primary);
const auto stack = layoutLaneStack(laneArea, controllerHeights, roll::velocityLaneHeight);
paintVelocityLane(g, stack.velocity, velocityBars, trackColour, viewStartBeat, viewLengthBeats);
paintControllerLane(g, stack.controllers[0], points, style, viewStartBeat, viewLengthBeats);
```

Velocity and controller values crossing the kit are normalised `0…1`; convert MIDI `0…127` in the host. Note identity, selection, quantization, gain laws and smoothing stay in the application. `NoteState::recordingPreview` is for the transient live-input preview only; committed Tracktion notes must replace it on the next refresh.

Velocity is always the bottom lane. Additional lanes are one controller each, in the composer's order, above velocity, using the real controller data of the selected part. The kit does not add, remove, resize or persist lanes: those are application actions and must go through the existing command registry (Actions list, Commands search, user-assignable keys, live hints) with one Tracktion transaction per edit and view-state persistence that creates no undo step. See [D28](../../Specs/D28-MIDI-Controller-Lanes.md).

A bent controller segment carries its quadratic control point on its first `ControllerPoint` (`controlBeat`, `controlValue`, NaN for straight); the host computes it from the same curve it plays. `paintControllerLane` takes optional `ControllerBendHandle`s and paints them as the automation lanes' hollow rings; `controllerLanePosition` returns where the lane paints a (beat, value), so hosts hit-test handles where they are drawn. A segment that crosses the view with both points outside it is still painted.

Lane headers occupy the keybed column. Place real buttons or menu attachments inside the rectangles returned by `layoutLaneHeader`; painting the chevron and remove glyph is not an interaction. An empty controller must keep the kit's explicit no-data state instead of hiding the lane.

## Tools and commands

ToolButton has a semantic JUCE button name/title and a non-rendered label, tooltip support, standard button keyboard behavior and native command binding. No active-state border or underline is painted. A keyboard-only focus circle is a separate focus cue and must remain visible for keyboard users.

Bind existing Select/Draw commands through `Commands`; set enablement and toggle state from that registry/context, not a private mutually exclusive controller. Add Erase/Paint only in their own behavior task, including Actions, Commands search, user mappings, live hints and tests. An icon in this kit is not a claim those editing modes exist. Do not intercept ordinary text-editor editing keys. Keep the registry's live hints when bindings change or are removed.

## Faders, pan and meters

The LookAndFeel paints a standard JUCE linear vertical/horizontal Slider and rotary pan control. The host owns the value range, scaling/skew, dB-to-gain law, double-click reset, automation/undo transaction and parameter attachment. Do not infer the audio gain law from the preview's illustrative -60 to +6 dB range. Other Slider modes deliberately retain the base renderer until explicitly designed.

`paintLevelMeter` expects a normalised UI peak. The host owns decibel conversion, smoothing/hold/clip logic and an accessible value representation. `paintPerformance` takes optional CPU/Disk fractions and renders missing/nonfinite values as dashes; a positive `problems` count adds the D135 warning glyph and count. `PerformanceReadout` is the clickable transport readout built on it. Supply real providers or unavailable state; do not ship the mockup's sample 18% / 2% values. Repaint using existing message-thread cadence and thread-safe snapshots. No kit method reads an audio device, locks an audio callback or installs a timer.

## Adoption checks

Build and test the selected app task after applying it. Separately check native resize/scroll, folder collapse, tool focus/shortcuts, field typing, command search, selected-note contrast, plugin windows and VoiceOver. Listening, hardware, PDC and real-time safety remain separate evidence. The kit checks do not substitute for those gates.
