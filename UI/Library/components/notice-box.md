---
name: Notice box
kind: component
kit: composer::style::NoticeBox, composer::style::NoticeContent
status: kit
tokens: [panel, divider, text, secondary, danger, peacock]
used-in: [quarantine-notice, arrangement, ara-editor, render]
snapshot: snapshots/audio-missing-notice.png
---

# Notice box

## Purpose
The notice shown once over the workspace when a project opens with something the composer must know about:
quarantined plugins (D88) and missing audio files (D05), and when a recording is interrupted (D106, F10). It is not a
general dialog: those are the [dialog](dialog.md).

## Anatomy
A solid `panel` box, 560 wide and centred, with a 1-pixel `divider` edge and no shadow, padded 16: the
`warning` glyph (16, `danger`) and the heading at 13 bold; two lines of `secondary` body text; 11-px uppercase
column captions; one 22-pixel row per entry (first column `danger`, second `text`, third `secondary`), at most
twelve, then "… and N more"; bottom right a secondary text button and the primary `peacock` button.

## Question form (D87)
`NoticeContent::question = true`: no warning glyph, no columns and no rows; the heading, two lines of `secondary`
text and the two buttons. Used only for a question that stands between a command and its effect ("Render ARA
edits first?", snapshot `snapshots/ara-render-question.png`); the primary button names what will happen
("Render and Reverse ↩"; D79 "Glue to Audio ↩" before MIDI with audio is rendered).

## Three-way question (D80)
`NoticeContent::cancel` non-empty adds a third text button left of the secondary one that only closes the box, as
Escape does: "12 files already exist in Renders." with **Cancel**, **Keep both** and the primary **Replace all ↩**
(D80 board 2).

## Stopped form (D106, F10)
[Recording stopped snapshot](../snapshots/recording-stopped.png)

The existing single-button form reports a recording interruption once. The heading is "Recording stopped"
with the last placed bar when available. The body identifies overflow, full disk, failed write or a changed
or disconnected audio device. Track · File · Kept shows the partial frame count for each placed input or
"No audio placed". A MIDI row asks the composer to check recorded notes. The notice never promises a
common end position. Close and Quit resume after dismissal. A later notice waits its turn.

## Behaviour
Return runs the primary button; Escape, a click outside the box or the secondary button closes it (the
secondary button runs its action first). While it shows it takes the keyboard. The owner keeps the one-line
form in the status row.

## Code
```cpp
style::NoticeContent content;
content.heading = "1 audio file is missing";
content.captions = { "File", "Parts", "Last location" };
content.rows.push_back({ "Room take 2.wav", "Room mics · 1 part", "Audio/ in this project" });
content.secondary = "Later"; content.primary = juce::String::fromUTF8("Relink… ↩");
auto box = std::make_unique<style::NoticeBox>(content, nullptr, relink, close);
```

## Freeze (D81)
The out-of-date question is the three-way question: "2 frozen tracks no longer match the project" (or "<Track> no
longer matches the project"), the cause and the track names as body, **Later** (closes; the tracks stay frozen and
marked), **Unfreeze** and the primary **Refreeze now ↩** (`snapshots/freeze-stale-question.png`). A frozen file
missing on open uses the stopped form: "1 frozen track was unfrozen", columns Track · File · Last location, **OK ↩**
(`snapshots/freeze-missing-notice.png`).
