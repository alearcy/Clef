# D148 — Import from Clef Session

Status: spec and [mockup](https://claude.ai/artifact/WP2QDgUgfELXXVGT4VbwqK) approved 2026-12-25. Implemented;
automatic acceptance passes (`ImportSession`). The import from a real session with third-party plugins is open.

Extends [D110](D110-Project-Templates-And-Track-Presets.md) (track presets: capture, remapping, reconnection by
name) and [D17](D17-Commands-And-Shortcuts.md).

## Goal

Bring tracks from another Clef project into the open one, choosing whether inserts and sends come with them.

## Behaviour

1. **File › Import from Clef Session…** (registry command: Actions list, Commands search, assignable keystroke,
   no default binding). It asks for a `.clefproject`, then opens a dialog listing its tracks and folders.
   The source project is only read, never changed, and the open project is not replaced.
2. The dialog selects any number of tracks and folders; a folder brings its children. The source Master is not
   listed.
3. Five independent choices, all on by default, remembered for the next import:
   - **Parts**: MIDI and audio parts, including takes.
   - **Automation**: volume, pan and plugin parameters.
   - **Mixer settings**: volume, pan, mute and colour. Off: a new track's defaults.
   - **Inserts**: effect plugins and effect racks. Instruments, and the racks that hold them, always come.
   - **Sends**: aux sends and their levels.
4. **Send destinations**: an FX track of the open project with the same name is reused; otherwise it is imported,
   with its own inserts when Inserts is on. An imported FX is shared by all the imported tracks that send to it.
   With Sends off no FX track is added for a send.
5. **Outputs** reconnect by name, as for a track preset: otherwise the track goes to Master and the status line
   says so.
6. **Position**: parts keep their bar and beat and follow the open project's tempo and meter. The source tempo,
   meter, markers and key are not imported.
7. Tracks are placed as a track preset is (below the selection). The whole import is one undo step.
8. Audio files used by imported parts are copied into the open project, as for an audio file import. A frozen
   source track arrives unfrozen.
9. A missing plugin or audio file does not stop the import; the status line names what was not found. A file that
   is not a readable Clef project is refused with a message and changes nothing.

## Out of scope

Importing tempo, meter or markers; merging into an existing track; choosing individual parts or a time range;
templates and other DAWs' formats; an MCP tool.

## Acceptance

- Automatic: each choice on and off; FX reused by name, imported once, and absent with Sends off; folder import;
  parts at the same bar and beat under a different tempo; audio copied; one undo restores the project; source
  file unchanged; unreadable file refused; command registered and in the File menu.
- GUI: dialog compared with the approved mockup; import from a real session with third-party plugins.
