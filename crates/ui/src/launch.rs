use super::*;

unsafe extern "C" {
    fn clef_install_quit_gate() -> bool;
    pub(crate) fn clef_take_quit_request() -> bool;
    fn clef_remove_quit_gate();
}
pub(crate) struct QuitGate;
impl Drop for QuitGate {
    fn drop(&mut self) {
        unsafe {
            clef_remove_quit_gate();
        }
    }
}
pub fn run(executable: PathBuf) -> Result<()> {
    eframe::run_native(
        "Clef",
        eframe::NativeOptions {
            viewport: egui::ViewportBuilder::default()
                .with_inner_size([1024.0, 640.0])
                .with_min_inner_size([760.0, 480.0])
                // T44: open maximised (zoomed, not full screen) on every launch.
                .with_maximized(true),
            ..Default::default()
        },
        Box::new(move |cc| {
            let mut app = App::new(cc.egui_ctx.clone(), executable);
            if !unsafe { clef_install_quit_gate() } {
                return Err("Could not install cancellable application quit".into());
            }
            app.quit_gate = Some(QuitGate);
            app.refresh_devices(cc.egui_ctx.clone());
            Ok(Box::new(app))
        }),
    )
    .map_err(|e| e.to_string().into())
}
