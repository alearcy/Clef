---
name: About
kind: view
kit: composer::style::Dialog
status: kit
source: [Source/AboutView.h, Source/LicenseNotices.h, Source/MainComponentSettings.cpp]
components: [dialog]
snapshot: none
---

# About and Licenses

## Anatomy
The [dialog](../components/dialog.md) with a heading ("Clef" or "Licenses"), one message line, a read-only text body
and a single **Close** button (a notice: no cancelling button, Escape closes). The body is `AboutView`: a multi-line
`TextEditor` on `field` with a `divider` outline, `text` at `body` size, selection in `peacock`, no caret, no context
menu. Height: 150 for About, 340 for Licenses; the box keeps the dialog's 480 width.

## Behaviour
Opened by Window › About Clef (also in the application menu) and Window › Licenses. Both are registry commands.
The text scrolls and can be selected and copied. Source of the text: `Source/LicenseNotices.h`.
