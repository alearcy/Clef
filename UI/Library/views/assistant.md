---
name: Assistant
kind: view
status: app-local
source: [Source/AssistantPanel.cpp, Source/MainComponentAssistant.cpp]
components: [text-button, text-field, checkbox, segmented-control, menus]
snapshot: snapshots/assistant.png
---

# Assistant

D89: the AI drawer, its confirmations and Settings › Assistant. Approved mockup in
[D89](../../../Specs/D89-AI-Assistant-MCP.md).

## Anatomy

- **Drawer**: right dock, 340 wide, one at a time with Playlist, Monitor FX and Browser; ASSISTANT toggle in
  the status row left of BROWSER. Bold title and the close tool button (28 px, the editor's and mixer's); a "Model: provider · model ▾" button and + (new
  conversation); the conversation on a `canvas` well; the message field; under it an 11-px `secondary` line
  naming what is sent, and ■ Stop in `danger` while a turn runs.
- **Conversation**: the composer's words in a `content` bubble at the right; answers as plain 13-px text; each
  tool call a 22-pixel row: ✓ `accent`, ● running, ✕ `danger`, then the title and a short result. A click
  expands it (▾, `content` wash) to its arguments and undo name. MCP calls follow a dot and the client's name.
- **Confirmation**: a 460 × 240 solid `surface` box over a dimmed window: source in 11-px `secondary`, 13-px bold
  heading, what will happen, the path field (with Change… for a render folder), Refuse and Allow (`peacock`)
  or Delete in `danger`.
- **Status row**: "● MCP" in `accent` while a client is connected; the running turn in the status text.

## States

Off ("Turn on"), no key ("Add key…"), error (text in `danger`, Retry), stopped turn (note in `secondary`).

## Behaviour

Return sends, Shift-Return makes a line. Escape refuses a confirmation; no key allows it. While one is up no
command runs.
