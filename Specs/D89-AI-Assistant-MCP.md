# D89 — AI assistant and MCP command server

Status: done; automated checks and manual acceptance pass. Spec and mockup approved (interview held in P04).

Design: [Claude Design mockup](https://claude.ai/artifact/RsfMqn83EmDLW6Qzy4vFk1), approved — the Assistant
drawer during a turn, the confirmation dialogs, Settings › Assistant and the drawer states. The UI follows it.

## Goal

The composer drives Clef in words: an AI reads the open project and acts on it — tracks and folders, parts,
notes and chords, mixer, automation, FX racks, bounce and render — through the same model, history and
command registry as the mouse and keyboard. Two entry points share one tool layer:

- **In-app chat**: a panel inside Clef that calls the model with an API key the composer imports.
- **External MCP**: MCP clients (Claude Code, Claude Desktop, other tools) drive the running app.

## Design

### Tool layer (one, shared)

- A `ToolLayer` owned by the app translates a tool call (name + JSON arguments) into calls on
  `ProjectSession` and the command registry, and returns JSON. Both entry points call only this layer.
- It runs every tool on the message thread, as the GUI does. Network I/O, JSON parsing and the agent loop run
  on a background thread; never on the audio thread.
- Each tool call is one Tracktion undo transaction, named after the tool (`AI: add track`), so Cmd-Z undoes
  exactly one call. A failing call leaves no partial change.
- Results carry stable identities (track, folder, part, plugin IDs already used by the model), never indexes
  that shift.

Tools in the first version:

| Group | Tools |
|---|---|
| Read | project summary (tempo, meter, markers, length, selection, playhead); tracks and folders tree; parts of a track; notes, controllers and chords of a part (range-limited); mixer state; automation lanes and points; FX rack contents; installed plugin list |
| Commands | `list_commands` (ID, name, category, availability in the current context); `run_command` by stable name. Unavailable commands are refused, as in Commands search |
| Tracks | create track (MIDI/audio/FX/bus) and folder, rename, colour, move into/out of folder, delete |
| Content | create/move/resize/delete parts; insert, edit, delete notes (pitch, start, length, velocity in bars/beats); write chords on the chord lane; tempo, meter and marker points |
| Instruments | load an installed instrument on a MIDI track (replacing one asks first) |
| Mixer | volume, pan, mute, solo, sends, outputs |
| Automation | add lane for a parameter, write/replace/delete points in a range |
| FX rack | create a rack on a track, insert/remove/reorder plugins (installed only), set plugin parameters, bypass |
| Render | bounce selection/track and render project, using the existing bounce and render paths |

Times are exchanged in bars and beats (with an option for seconds); pitches as MIDI numbers with note names
in results.

### In-app chat

- The **Assistant** drawer is a right side drawer like Browser and Playlist (340 wide), toggled by ASSISTANT
  in the status row. Opening it focuses the message field; the commands that switch the right drawer
  (Browser, playlist) and the lower panel (EDITOR, MIXER, FX RACKS) stay available while typing there.
  A Model menu and **+** (new conversation) at the top; the conversation, where each tool
  call is a row (✓, ● running, ✕ failed, name, short result) that expands to its details and undo name; the
  message field and **Stop**, which cancels the running turn between tool calls. Calls made by an MCP client
  are listed in the drawer too, under the client's name.
- States: no key ("Add key…"), off ("Turn on"), errors on the failed row and provider errors with **Retry**,
  stopped turn. The status row shows an MCP dot while a client is connected.
- Providers: Anthropic Messages API, and any OpenAI-compatible Chat Completions endpoint (OpenAI, local
  servers such as Ollama or LM Studio) with a configurable base URL and model name. One adapter per protocol;
  tool definitions come from the tool layer.
- The API key is stored in the system credential store (macOS Keychain now; Windows Credential Manager and
  libsecret when those platforms arrive), one key per provider, never in the project or in settings files.
  Settings › Assistant shows the chat switch, provider (two raised buttons), the masked key with Replace… and
  Remove, the endpoint (editable for OpenAI-compatible), the model, the reasoning effort ([D132](D132-Assistant-Effort.md)), and for MCP the switch, connection
  status, the client configuration with Copy, and New token.
- Confirmation dialogs name their source (Assistant with its model, or the MCP client), say what will
  happen, and offer Refuse plus Allow (file access, with the path and Change…) or Delete in `danger`.
- The conversation lives with the open document for the session only; it is not saved in the project.
- The project data sent to the provider is only what tools return; the panel says so.

### External MCP server

- Protocol: MCP over stdio, JSON-RPC 2.0, `tools/list` and `tools/call` from the same tool layer.
- A small bundled executable `clef-mcp` is what the client launches. It connects to the running app over a
  loopback TCP connection (`127.0.0.1`, random port), authenticated by a random token; port and token are in a
  file readable only by the user in the app's support folder, rewritten each time the server starts. This works
  unchanged on macOS, Windows and Linux (JUCE sockets). If the app is not running, `clef-mcp` returns a clear
  error.
- Settings show the client configuration to copy (path to `clef-mcp`).

### Safety

- Both the chat and the MCP server are **off by default**. They are enabled in Settings or with a command; a
  visible indicator shows when an MCP client is connected or the chat is running a turn.
- **Destructive actions ask in the app first**: delete tracks, folders, parts or plugins; new, open, close or
  revert document; anything that discards unsaved work. The composer confirms or refuses in a dialog; refusal
  is returned to the AI as the tool result.
- **File access asks**: any tool that reads or writes a file (save, save as, bounce, render, import, export)
  shows the path in a confirmation dialog before it runs; without confirmation nothing touches disk. Paths are
  never chosen silently. Change… is offered for the render folder; bounce files always go to the project's `Audio/`.
- Recording, audio/MIDI device settings and plugin scanning are not exposed.

### Commands

New registry actions (with Actions list, Commands search and assignable keystrokes): toggle AI chat panel,
enable/disable MCP server, stop AI turn, set/remove API key.

## Out of scope

Recording through the AI, audio-device and plugin-scan control, voice input, saving conversations in the
project, providers beyond Anthropic and OpenAI-compatible, a remote (non-loopback) server, AI-generated audio.

## Acceptance

Automated:

- Tool-layer tests on a headless `ProjectSession`: each tool group, one undo per call, refused unavailable
  commands, refused destructive and file actions without confirmation, stable identities in results.
- MCP protocol tests: `clef-mcp` handshake, `tools/list`, `tools/call`, wrong token refused.
- Provider adapters tested against recorded responses (no network in CI).

Manual (with the composer's own key):

1. Import an API key; confirm it appears in Keychain and not in settings files.
2. In the chat: "create a folder with three string tracks, write a four-bar progression and a melody, add an
   FX rack with a plugin to the folder, then bounce". The tracks, folder, parts, chords, notes and rack appear;
   the bounce asks for the path first.
3. Undo step by step: each Cmd-Z undoes one tool call; redo restores it.
4. Ask to delete a track: the confirmation dialog appears; refusing keeps the track.
5. Repeat steps 2–3 from Claude Code through `clef-mcp`.
6. Same scenario with an OpenAI-compatible endpoint.
7. Disable both: `clef-mcp` reports the app is not accepting connections; the chat panel is unavailable.

## Resolved points

- Transport: stdio bridge + loopback TCP with token, chosen for macOS/Windows/Linux portability.
- Registry exposed through two generic tools rather than one tool per command, to keep the tool list short.
- Undo is per tool call only; a chat turn is never grouped into one undo step.

## Evidence

[History and evidence](../Evidence/D89-AI-Assistant-MCP.md).
