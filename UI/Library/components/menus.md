---
name: Menus
kind: component
kit: composer::style::LookAndFeel (drawPopupMenu*, drawMenuBar*), isDestructiveMenuLabel
status: kit
tokens: [field, divider, peacock, text, secondary, danger, disabled]
used-in: [every surface]
snapshot: snapshots/menus.png
---

# Menus

## Purpose
Context menus, pop-up menus (from menu buttons and chips) and the Windows in-window menu bar. On
macOS the menus are the system menu bar (F05); settings entries live in the app menu.

## Anatomy
- `panel` surface, 1-pixel `divider` edge, 4 pixels padding and 8 px corners on transparent windows. The platform owns the window shadow.
- Rows 26 high, 13-px regular system text; a 16-pixel tick column (stroked check in the row's ink); the live
  shortcut right-aligned in 12-px `secondary`, omitted when unbound; a solid ▸ (4 × 6, `secondary`)
  for a submenu.
- Separators: a 1-pixel `divider` line in a 9-pixel row. Section headers: 11-px bold `secondary` in a
  22-pixel caption row, sized by the kit (never JUCE's default 1.5 × row height and 1.25 × width).
- Labels with non-ASCII characters (…, ▸, ·) are built with `juce::String::fromUTF8`, or they render as mojibake.
- Highlighted row: `peacock` fill, 2-pixel corners, `text`.
- Destructive entries (label starts with Delete, Remove, Clear; or marked: Replace, Write) in
  `danger`; disabled entries `disabled`.

## Behaviour
Every menu is a projection of the command registry: same name, enablement and live shortcut. Menus
anchor to their invoking control (F04). Keep them short and relevant; command search covers the
rest. A menu that toggles several items in one visit (mixer Sections) stays open until Escape,
a click outside or its button: its rows are kit `ToggleMenuItem`s, painted as every menu row
(UI10.6).
- Motion (UI13): kit menus fade in over `base`. JUCE closes a menu window at once, so menus have
  no exit fade; native macOS menus keep the system's own animation.

## Do / Don't
- Don't add a second action list or a menu entry with private behaviour.
- Don't nest frequent actions more than one submenu deep.

## Rows that say why
A menu row has no tooltip. A D150 or D151 row that is unavailable ends with the reason in brackets (`rowWithReason`): "Add Linked MIDI Tracks…
(Load an instrument first)".
