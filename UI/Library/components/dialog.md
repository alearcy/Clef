---
name: Dialog
kind: component
kit: composer::style::Dialog, composer::style::ScopedDialog
status: kit
source: [UI/ComposerStyleKit/Source/ComposerStyleDialog.h, UI/ComposerStyleKit/Source/ComposerStyleDialog.cpp]
tokens: [panel, divider, text, secondary, danger, peacock, background]
used-in: [document, arrangement, piano-roll, fx-rack, browser, render, assistant, settings, transcription, stem-separation, import-session]
snapshot: snapshots/dialog-save.png
---

# Dialog

## Purpose
Every question, text prompt and warning the app asks. No stock JUCE message box or alert window is used: the
box is in the kit's style, with kit buttons, over the window it concerns. Native macOS file choosers stay as they
are. The [notice box](notice-box.md) stays the once-on-open list of problems; this is the general dialog.

## Anatomy
A dimmed window (`background` darkened, 62 %) with a solid `panel` box, 480 wide (or the window less 24) and
centred, a 1-pixel `divider` edge, no shadow, padded 16. The heading at 13 bold in `text` (24 high), 8 below it the
message in `secondary` 12 px, wrapped over as many lines as it needs. Each input follows 12 below, 24 high
(22 for the control): a text field, a password field (bullets) or a choice (the kit combo box). With more than one
input each has an 11-px uppercase `secondary` caption above it. 20 below, the button row, 24 high, minimum 96 wide
(text plus 40), 8 apart, right aligned (`snapshots/dialog-save.png`, `snapshots/dialog-two-inputs.png`).

## Buttons
Result 0 is the cancelling button and sits left; Escape and a click outside the box run it. The first other button
given is the primary one: rightmost, `peacock` fill and a trailing Return arrow (the label keeps " ↩"; the button draws it as an icon, centred on the text line), run by Return (also inside a text field). The
remaining buttons sit between them, the later given further left. A `danger` button ("Don't save") has `danger`
text and no other change. With no cancelling button (a notice) the one button is primary and Escape runs it.

## Behaviour
It is a child of the content of the window the owner lives in, so it covers a document window or a dialog window but
never a title bar, and follows the window's size. While it shows it takes the keyboard and swallows every key and
click: nothing under it answers. The first text field has the focus with its text selected.
Return does nothing while the body keeps the primary button disabled (`button(result)->setEnabled(false)`). A second box over the
same window is refused: its callback runs at once as cancelled. Closing returns the keyboard to where it was.
- Motion (UI13): the dialog and its dimmed backdrop fade in over `base` and fade out over `fast`.
  The box does not scale: it is painted with the backdrop as one overlay.

## Code
```cpp
messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Delete track?")
    .withMessage("Delete Violas and all its parts? This can be undone.").withAssociatedComponent(this)
    .withButton("Delete", 1).withButton("Cancel", 0),
    [safe](const style::Dialog::Answer& answer) { if (safe && answer.result == 1) safe->deleteTrack(); });
```
`withTextField(id, label, text, secret)` and `withChoice(id, label, items, selected)` add inputs, read back with
`answer.text(id)` and `answer.index(id)`; `withContent(component, height)` puts a body of the caller's own under the
message, 16 below it (the [MusicXML export](../views/musicxml-export.md)'s track list); `withWidth(w)` widens the box
for such a body (the [transcription](../views/transcription.md) dialog, 720), and `Dialog::containing(body)->setContentHeight(h)`
resizes the box when the body opens a section; the body gets at most what fits in the window less 24 and scrolls
itself beyond that; a callback may take just an `int`. The owner keeps the returned
`ScopedDialog`: dropping or overwriting it closes the box without calling back. `Dialog::notify(anchor, heading,
message)` shows a one-button warning nobody keeps.

## Wording
Questions name what will happen and the primary button repeats it ("Delete track", "Replace"). The save question
names the document: "Save changes to “Adagio”?" with Cancel, Don't save and **Save ↩**.


The box has the panel corner radius (`metrics::panelRadius`). Heading is 15 px bold and the message 13 px: a dialog is read at a glance.

## Add linked MIDI tracks (D151)
[D151](https://claude.ai/artifact/LriNwLTwd4vrSxro5vDbYo); snapshot `linked-tracks-dialog.png`. A body with the number of tracks between − and + (and, when the rack holds several, the
instrument above it), then "Channels 5 to 8. 12 channels are free." The primary button repeats the number: "Add 4 tracks".
