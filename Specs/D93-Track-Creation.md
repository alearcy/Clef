# D93 — Track creation: Tracks menu, Add Multiple Tracks, one-step sends and buses

Status: CLOSED 2026-11-02 — user acceptance: "funziona tutto". Extends [D13](D13-Quick-Track-Creation.md) (quick creation), [D26](D26-FX-And-Bus-Tracks.md)
(FX/bus roles, sends, outputs) and [D56](D56-Mixer-Bank.md) (mixer bank and dock).

## Problem

D26 creation commands exist but are orphaned: no menu-bar entry, the D13 `+` is gone, the mixer has no
creation gesture, and the Sends menu needs two trips (create the return, then reopen to send into it).

## Scope

- **Native `Tracks` menu** (between Edit and View): `New Audio/MIDI Track`, `New FX Track`, `New Bus Track`,
  `Add Multiple Tracks…`, then `Route Selected to New Bus` and `Send Selected to New FX Track`. Every item is a
  D17 registry command with an assignable keystroke and a live binding in the menu. "Hybrid" never appears in
  the UI; the role stays `hybrid` in the model.
- **English only.** Default names become `Track N`, `FX N`, `Bus N`; touched undo/error strings in English.
- **Double-click** on empty sequencer track-column space (D13, unchanged) and on empty space in the mixer
  bank's musical area creates one Audio/MIDI track. The FX/bus dock does nothing on double-click. No `+`.
- **Placement:** Audio/MIDI tracks go to the end of the musical tracks; FX, bus and master stay pinned at the
  bottom.
- **Add Multiple Tracks dialog:** type (Audio/MIDI, FX, Bus), count (1–64), base name (numbered `Name 1…n`,
  default per type), colour (shared colour picker; none = default), output (Master, an existing bus, or New bus
  that gathers them), "Put in a new folder", and — Audio/MIDI only — an instrument (none or a VST3/AU instrument,
  one instance per track; each entry ends with its format, "Opus · AU", "Opus · VST3"). One undo step creates everything except instrument loads, which use the existing
  asynchronous loader per track.
- **Sends can target buses (interview answer 1b).** Every bus owns an Aux Return, created with the bus; older
  buses gain one silently on open. Send menus list FX and bus destinations, excluding self and any destination
  that would close a feedback loop. The feedback check follows outputs and sends together for both `setSend`
  and `setTrackOutput`.
- **One-step creation from the Sends menu:** `New FX Track` and `New Bus Track` create the destination and the
  send (post-fader, 0 dB) in one undo step, and keep the source selected.
- **From selection:** `Route Selected to New Bus` creates a bus named from the selection's common name prefix
  (fallback `Bus N`, no inherited colour) and routes each selected compatible track's output to it.
  `Send Selected to New FX Track` creates one FX track and a post-fader 0 dB send from each selected track that
  accepts sends. Both are one undo step.
- **Top bar:** remove the settings gear. Audio settings and keybindings stay in the macOS app menu, Commands
  search, and the File menu on non-macOS builds.

## Non-goals

`+` buttons; mixer dock double-click; Output-menu "new bus"; template saving; per-track instrument choice in the
dialog.

## Acceptance

Tracks menu shows the six items with live keys; each creates the right role with English names, at the right
place, undoable in one step. Mixer and sequencer empty double-clicks create one Audio/MIDI track. The dialog
creates N tracks with colour, output, folder and (Audio/MIDI) instrument. A send to a new FX or bus track is
created in one step. Sends to buses work, feedback loops through any mix of outputs and sends are rejected, and
bus/FX deletion lists incoming sends. Save/reopen keeps everything. The gear is gone.

## Later decisions

Decisions taken during feedback. Where they differ from the text above, they win.

- The track context menu adds *Route to New Bus* / *Send to New FX Track* (plural for a multi-selection).

## Evidence

[History and evidence](../Evidence/D93-Track-Creation.md).
