# P03 — Split the large source files

Status: done. History: [Evidence](../Evidence/P03-Split-Large-Files.md).

## Goal

Smaller source files, so an agent reads only the part a task touches.

## Behaviour

- Reorganisation only: no behaviour change, no public API renaming, no improvements made while moving.
- Files follow existing boundaries (the `ProjectSession*.cpp` split is the model). `CMakeLists.txt` lists a new
  file in every target that compiles the original.
- Target: no file above about 2,500 lines where the boundaries allow it; otherwise the reason is written down.
- `AGENTS.md` carries the rule that keeps it so.

## Files

Headers marked private are included only by the files of their own group.

| Original | Split into |
| --- | --- |
| `ProjectSession.h` | `ProjectSessionTypes.h` (the public nested types, in a base class, so `ProjectSession::X` stays valid); private `ProjectSessionInternals.h` (private helper types, 2026-12-25) |
| `ProjectSessionRacks.cpp` | `ProjectSessionMacros.cpp`; private `ProjectSessionRackHelpers.h` |
| `ProjectSession.cpp` | `ProjectSession{Devices,Transport,Mixer,Editing,Document,Folders,Markers}.cpp`; private `ProjectSessionHelpers.h` |
| `MainComponent.cpp` | `MainComponent{Settings,Menus,Render,Document,TimelineMenus}.cpp`; private `MainComponentHelpers.h` |
| `PianoRoll.cpp` | private `PianoRollViews.h` |
| `RackEditor.cpp` | `RackEditorNodeView.cpp`; private `RackEditorDisplays.h`, `RackEditorViews.h` |
| `Arrangement.cpp` | private `ArrangementTimeline.h` with `ArrangementTimeline{Headers,Lanes,Mouse,Paint,Inline,Audio}.cpp`; `ArrangementMenus.cpp`, private `ArrangementHelpers.h` |

## Acceptance

Same tests green, same behaviour, no source file above about 2,500 lines.

## Metrics

| File | Lines before | After | Largest file split from it |
| --- | --- | --- | --- |
| `Source/Arrangement.cpp` | 9,719 | 1,464 | `ArrangementTimeline.h` 1,970 |
| `Source/ProjectSession.cpp` | 8,557 | 1,439 | `ProjectSessionMixer.cpp` 1,603 |
| `Source/RackEditor.cpp` | 5,259 | 1,742 | `RackEditorNodeView.cpp` 1,942 |
| `Source/MainComponent.cpp` | 4,939 | 2,418 | `MainComponentMenus.cpp` 775 |
| `Source/PianoRoll.cpp` | 3,606 | 1,777 | `PianoRollViews.h` 1,845 |
| `Source/ProjectSession.h` | 2,758 | 2,259 | `ProjectSessionTypes.h` 509 |
| `Source/ProjectSessionRacks.cpp` | 2,530 | 1,099 | `ProjectSessionMacros.cpp` 1,447 |
