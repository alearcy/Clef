//! Tooltip (T50): the one way a surface attaches hover text. The look is the themed egui
//! tooltip; the text format is the contract's.
use eframe::egui::Response;

/// Plain hover text.
pub fn tooltip(response: Response, text: impl Into<String>) -> Response {
    response.on_hover_text(text.into())
}

/// A command's hover text: `"{title} ({shortcut})"`, or the title alone when unbound.
pub fn command_text(title: &str, shortcut: &str) -> String {
    if shortcut.is_empty() {
        title.to_owned()
    } else {
        format!("{title} ({shortcut})")
    }
}

/// Hover text for a control bound to a command.
pub fn command(response: Response, title: &str, shortcut: &str) -> Response {
    response.on_hover_text(command_text(title, shortcut))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_unbound_command_shows_its_title_alone() {
        assert_eq!(command_text("Split", "S"), "Split (S)");
        assert_eq!(command_text("Split", ""), "Split");
    }
}
