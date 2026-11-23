//! Window frame: the in-app frame of Clef's floating tool windows (settings, commands, history,
//! picker). Never a repaint of the OS title bar.
use crate::theme::{self, text};
use eframe::egui::{self, Context, Stroke, Ui};

/// The frame every Clef tool window uses: `panel` fill, 1-point `divider` edge, no shadow.
pub fn frame() -> egui::Frame {
    egui::Frame::new()
        .fill(theme::PANEL)
        .stroke(Stroke::new(1.0_f32, theme::DIVIDER))
        .corner_radius(4)
        .inner_margin(12)
}

/// A titled, closable tool window. Returns the content's value while the window is open.
#[must_use]
pub struct ToolWindow<'a> {
    title: &'a str,
    width: f32,
    position: Option<egui::Pos2>,
}

impl<'a> ToolWindow<'a> {
    pub fn new(title: &'a str) -> Self {
        Self {
            title,
            width: 360.0,
            position: None,
        }
    }

    pub fn width(mut self, width: f32) -> Self {
        self.width = width;
        self
    }

    pub fn position(mut self, position: egui::Pos2) -> Self {
        self.position = Some(position);
        self
    }

    pub fn show<R>(
        self,
        ctx: &Context,
        open: &mut bool,
        draw: impl FnOnce(&mut Ui) -> R,
    ) -> Option<R> {
        let mut window = egui::Window::new(
            egui::RichText::new(self.title)
                .font(text::font(text::BODY))
                .strong()
                .color(theme::TEXT),
        )
        .open(open)
        .collapsible(false)
        .frame(frame())
        .default_width(self.width);
        // T41 round 4 (Q1): a window opens centred on Clef's window unless its owner places
        // it; once moved, egui keeps its place for the session.
        window = match self.position {
            Some(position) => window.default_pos(position),
            None => window
                .pivot(egui::Align2::CENTER_CENTER)
                .default_pos(ctx.content_rect().center()),
        };
        window.show(ctx, draw).and_then(|inner| inner.inner)
    }
}

/// A modal dialog in the window frame (T50): centred, or hung from a fraction of the window's
/// height, over a dimmed window. The one place a surface gets a modal from.
#[must_use]
pub struct Modal {
    id: egui::Id,
    padding: i8,
    top: Option<f32>,
    dismissible: bool,
}

impl Modal {
    pub fn new(id: egui::Id) -> Self {
        Self {
            id,
            padding: 16,
            top: None,
            dismissible: true,
        }
    }

    /// Inner padding in points (16 by default).
    pub fn padding(mut self, padding: i8) -> Self {
        self.padding = padding;
        self
    }

    /// A dialog that only its own buttons and keys close: Escape and a click outside are left
    /// to the owner (see [`dialog_key`]).
    pub fn persistent(mut self) -> Self {
        self.dismissible = false;
        self
    }

    /// Hangs the dialog's top edge at `fraction` of the window's height instead of centring.
    pub fn top(mut self, fraction: f32) -> Self {
        self.top = Some(fraction);
        self
    }

    /// Returns the content's value and whether a click outside asked to close the dialog.
    pub fn show<R>(self, ctx: &Context, draw: impl FnOnce(&mut Ui) -> R) -> (R, bool) {
        let mut modal = egui::Modal::new(self.id).frame(frame().inner_margin(self.padding));
        if let Some(fraction) = self.top {
            let content = ctx.content_rect();
            modal = modal.area(
                egui::Modal::default_area(self.id)
                    .pivot(egui::Align2::CENTER_TOP)
                    .fixed_pos(egui::pos2(
                        content.center().x,
                        content.top() + content.height() * fraction,
                    )),
            );
        }
        let response = modal.show(ctx, draw);
        let dismissed = self.dismissible && response.should_close();
        (response.inner, dismissed)
    }
}

/// What Return or Escape asks of an open dialog (T44).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DialogKey {
    /// Return: the dialog's primary button.
    Confirm,
    /// Escape: Cancel, or closing the dialog.
    Cancel,
}

/// Consumes an unmodified Return or Escape for the open dialog. Both wait while a menu or popup
/// inside the dialog is open, so it closes first.
pub fn dialog_key(ctx: &Context) -> Option<DialogKey> {
    if egui::Popup::is_any_open(ctx) {
        return None;
    }
    ctx.input_mut(|input| {
        if input.consume_key(egui::Modifiers::NONE, egui::Key::Enter) {
            Some(DialogKey::Confirm)
        } else if input.consume_key(egui::Modifiers::NONE, egui::Key::Escape) {
            Some(DialogKey::Cancel)
        } else {
            None
        }
    })
}
