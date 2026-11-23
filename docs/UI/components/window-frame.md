---
name: Window frame
kind: component
status: shared
impl: gallery
api: ui::primitives::window_frame::{ToolWindow, Modal, frame}
tokens: [panel, divider, text]
used-in: [settings, command-palette, edit-history, multitrack-session, transport-bar]
snapshot: snapshots/egui/t18-window-frame-1024.png
evidence: [t18-window-frame, t18-notice-box, t18-command-palette]
---

# Window frame

## Purpose

The in-app frame of Clef's floating tool windows: Audio/MIDI Settings, Commands / Keyboard
Shortcuts, Edit History, Choose Instrument, Quarantined Plugins, file windows, Tempo and Meter Map
and Transport Settings. It also frames the modal confirmation, recovery and effect-picker dialogs.
It is never a repaint of the OS title bar; native window chrome stays untouched.

## API

```rust
pub fn frame() -> egui::Frame; // PANEL fill, 1-point DIVIDER edge, 4-point corners, 12 inset
impl<'a> ToolWindow<'a> {
    pub fn new(title: &'a str) -> Self;              // default width 360
    pub fn width(self, width: f32) -> Self;
    pub fn position(self, position: egui::Pos2) -> Self; // default position; else centred
    pub fn show<R>(self, ctx: &egui::Context, open: &mut bool, draw: impl FnOnce(&mut egui::Ui) -> R)
        -> Option<R>;
}
```

## Anatomy and behaviour

An `egui::Window` titled in `BODY` bold `TEXT`, closable, not collapsible, using `frame()`. No
shadow (foundations, depth). It opens centred on Clef's window (T41 round 4, user decision)
unless the owner passes `position`; once moved, egui keeps its place for the session. Modal
dialogs are centred by `egui::Modal`. Dialogs built on `egui::Modal` pass `frame().inner_margin(16)`. The
window id stays derived from the title, so saved positions survive the migration.

## Usage

```rust
ToolWindow::new("Audio/MIDI Settings").width(580.0).show(ctx, &mut open, |ui| { /* … */ });
```

## Do / Don't

- Don't construct `egui::Window` in a surface; use `ToolWindow`.
- Don't add a shadow, a gradient or a second border.

## Evidence

[Gallery](../snapshots/egui/t18-window-frame-1024.png); every surface snapshot that opens a tool
window (T08 history, T09 arrangement split confirmation).

## Dialog keys (T44)

[T44](../../specs/T44-track-selection-and-removal.md): in every dialog with a primary button,
Return runs that button and Escape cancels or closes the dialog — the confirmation dialog, New
Tracks, Project Format, the Open/Save/Locate file picker and the startup recovery dialog (the notice
box, Choose Instrument, the effect picker and the command palette already did). Both keys wait
while a menu or popup inside the dialog is open, and app shortcuts bound to plain Return or Escape
pause while such a dialog is open. API: `window_frame::dialog_key(ctx) -> Option<DialogKey>`.

## Modal — T50

```rust
window_frame::Modal::new(id)   // padding 16, centred, closes on Escape or a click outside
    .padding(12)               // inner padding
    .top(1.0 / 6.0)            // hang the top edge at a fraction of the window's height
    .persistent()              // only the dialog's own buttons and keys close it
    .show(ctx, |ui| …) -> (R, bool /* dismissed */)
```

The one modal a surface may open: the window frame over a dimmed window. The notice box, the
command palette (`top`, padding 12) and the confirmation dialog (`persistent`, with
`dialog_key` for Return and Escape) are built on it. `egui::Modal` appears nowhere else.
