# D92 — Scissors tool and Split at playhead

Status: specified 2026-11-01 (composer interview).

## Behaviour

- Fifth editing tool beside Select, Draw, Paint, Erase, on **both** surfaces: arrangement (cuts MIDI parts) and piano roll (cuts notes). Glyph `Icon::scissors`, pointer carries it (hotspot on the pivot).
- Press = one cut at the pointer beat. Hold and drag = a cut at every grid line the pointer crosses (Paint-style stroke, previewed as vertical lines). Release commits **one** undo step.
- Snap follows the adaptive grid (D39); **Alt** cuts at the exact pointer tick (free).
- Targets: the item under the pointer; if it belongs to the selection, every selected item crossed by a cut line. In the arrangement, on a part of one of several selected tracks, every part of those tracks crossed by it. Items not crossed are untouched. Pieces shorter than 1/960 beat are never made.
- Piano roll: a crossed note becomes adjacent notes (same pitch, velocity). Arrangement: a crossed part becomes adjacent parts (same track, name, routing); each piece normalises its clip offset to 0.
- Arrangement, notes crossing a cut: ask **Split notes** (default; notes are cut at the line and the remainder starts the next part) / **Keep notes whole** (a crossing note stays whole in the left part and the right part does not receive it) / Cancel. No question when no note crosses.
- Commands (registry, Actions list, Commands search, user-assignable): `Arrangement: Scissors tool` and `Piano Roll: Scissors tool` (default **C**, each in its own context), `Split at playhead` (default **Cmd+T**): cuts selected parts / selected notes at the playhead, or all parts on the selected track / all crossed notes of the shown parts when nothing is selected.

## Invariants

- Tracktion model and undo; no second model. One gesture = one transaction; a refused or cancelled cut leaves no history.
- Notes of an uncut part stay untouched, including notes hidden by the part offset.

## Acceptance

Automatic: split note/part at a beat and across a stroke, one undo restores, keep-whole vs split notes, tiny pieces refused, command registered with default `C`. GUI and listening checks are recorded separately.
