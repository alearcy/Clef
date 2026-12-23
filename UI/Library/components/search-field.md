---
name: Search field
kind: component
kit: SearchField, paintMatchHighlight, Icon::search, Icon::hidden
status: kit
source: [UI/ComposerStyleKit/Source/ComposerStyle.cpp, Source/Arrangement*.cpp, Source/Mixer.cpp]
tokens: [field, text, secondary, accent, create]
used-in: [arrangement, mixer]
snapshot: none yet (D101 mockup: https://claude.ai/artifact/CbWF2PXKiXCPw3KUzAWTeN)
---

# Search field

## Purpose
Filtering a list by name as you type: the D101 track search in the arrangement's track band and the
mixer's own channel search.

## Anatomy
A flat [text field](text-field.md) 22 high with
the `search` glyph in the left indent (`secondary`, `accent` while it filters), the hint text in
`secondary` ("Find track"), the live binding right-aligned in 11-px `disabled` while it is empty
("⌘F", `setShortcutHint`), and while it holds text a 9-pixel `close` glyph
at the right (`secondary`, `text` on hover, pointing-hand cursor), painted by the field: no button tile.
In the arrangement it starts 6 px inside the track panel and
the band's "+" is a flat `plus` glyph in `create` orange, in the global lanes' "+" column; in the mixer it starts at the first strip's edge.

## Behaviour
- The host filters on every change; matching is a trimmed, case-insensitive substring
  (`Source/TrackFilter.h`). The matched part of each shown name gets an `accent` wash at 45 %
  (`paintMatchHighlight`).
- Escape clears the text and returns focus to the surface it came from; a press on ✕ clears and keeps focus.
- A click elsewhere on the mixer focuses the mixer itself, never the field (the mixer accepts focus).
- A filter is view state: never saved, never an undo step, cleared when the document changes.
- A row hidden by a view preset (D54) that matches is shown with the `hidden` glyph (an eye crossed
  out) and its name in `secondary`; the arrangement adds an 11-px HIDDEN caption.
- Programmatic text (`setSearchText`) applies at once; JUCE's own change message is asynchronous.

## Do / Don't
- Don't filter the pinned bottom block or the mixer dock.
- Don't add a second search field style: reuse this one (the plugin list's field predates it).
