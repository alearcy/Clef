use super::*;

#[derive(Clone, Copy)]
pub(crate) enum FileMode {
    Open,
    Locate,
    Save,
    /// T14: Import Audio… lists audio files.
    Import,
    /// T14 R32: locate the missing file of a media.
    Relink(u64),
}
pub(crate) struct FilePicker {
    pub(crate) mode: FileMode,
    pub(crate) folder: PathBuf,
    pub(crate) name: String,
    pub(crate) error: String,
    /// The listing of `folder`, read once per folder: navigating or reopening the picker
    /// reads it again, and frames do no directory I/O.
    pub(crate) listing: Option<std::result::Result<Vec<PickerEntry>, String>>,
}
pub(crate) struct PickerEntry {
    pub(crate) path: PathBuf,
    pub(crate) name: String,
    pub(crate) folder: bool,
}
pub(crate) fn list_folder(
    folder: &std::path::Path,
    mode: FileMode,
) -> std::result::Result<Vec<PickerEntry>, String> {
    let mut entries: Vec<_> = std::fs::read_dir(folder)
        .map_err(|error| error.to_string())?
        .filter_map(|entry| entry.ok().map(|entry| entry.path()))
        .filter_map(|path| {
            // T14: a `*.clef` folder is a project package, picked as one item; looking for
            // audio, it opens like a folder so its `Audio/` files can be reached.
            let audio = matches!(mode, FileMode::Import | FileMode::Relink(_));
            let folder = path.is_dir() && (audio || !clef_model::project::is_package(&path));
            let name = path.file_name()?.to_string_lossy().into_owned();
            let file = if audio {
                audio_import::is_audio_file(&path)
            } else {
                path.extension().is_some_and(|e| e == "clef")
            };
            (!name.starts_with('.') && (folder || file)).then_some(PickerEntry {
                path,
                name,
                folder,
            })
        })
        .collect();
    entries.sort_by(|a, b| (!a.folder, a.path.file_name()).cmp(&(!b.folder, b.path.file_name())));
    Ok(entries)
}
impl FilePicker {
    pub(crate) fn new(mode: FileMode, current: Option<&PathBuf>) -> Self {
        let folder = current
            .and_then(|p| p.parent().map(|p| p.to_owned()))
            .unwrap_or_else(|| {
                std::env::var_os("HOME")
                    .map(PathBuf::from)
                    .unwrap_or_else(|| PathBuf::from("/"))
            });
        Self {
            mode,
            folder,
            name: current
                .and_then(|p| p.file_name())
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or_else(|| "Untitled.clef".into()),
            error: String::new(),
            listing: None,
        }
    }
}
impl App {
    pub(crate) fn files(&mut self, ctx: &egui::Context) {
        let Some(picker) = &mut self.file else {
            return;
        };
        let mut open = true;
        let mut chosen = None;
        let mut navigate = None;
        let title = match picker.mode {
            FileMode::Open => "Open Project",
            FileMode::Locate => "Locate Project",
            FileMode::Save => "Save Project",
            FileMode::Import => "Import Audio",
            FileMode::Relink(_) => "Relink Missing Audio",
        };
        let key = window_frame::dialog_key(ctx);
        if key == Some(DialogKey::Cancel) {
            open = false;
        }
        ToolWindow::new(title)
            .width(620.0)
            .show(ctx, &mut open, |ui| {
                text::caption(ui, &picker.folder.display().to_string());
                if TextButton::new("Parent Folder").show(ui).clicked() {
                    navigate = picker.folder.parent().map(|p| p.to_owned());
                }
                let listing = picker
                    .listing
                    .get_or_insert_with(|| list_folder(&picker.folder, picker.mode));
                egui::ScrollArea::vertical()
                    .max_height(260.0)
                    .show(ui, |ui| match listing {
                        Ok(entries) => {
                            for entry in entries.iter() {
                                let label = format!(
                                    "{}{}",
                                    entry.name,
                                    if entry.folder { "/" } else { "" }
                                );
                                if ListRow::new(&label)
                                    .selected(picker.name == entry.name)
                                    .show(ui)
                                    .clicked()
                                {
                                    if entry.folder {
                                        navigate = Some(entry.path.clone());
                                    } else {
                                        picker.name.clone_from(&entry.name);
                                    }
                                }
                            }
                        }
                        Err(error) => {
                            text::danger(ui, error.as_str());
                        }
                    });
                text::caption(ui, "File name or absolute path");
                TextField::new(&mut picker.name, "File name or absolute path").show(ui);
                if !picker.error.is_empty() {
                    text::danger(ui, &picker.error);
                }
                if TextButton::new(title).primary(true).show(ui).clicked()
                    || key == Some(DialogKey::Confirm)
                {
                    let mut path = picker.folder.join(picker.name.trim());
                    if picker.name.trim().is_empty() {
                        picker.error = "Enter a project file name.".into();
                    } else {
                        if matches!(picker.mode, FileMode::Save) && path.extension().is_none() {
                            path.set_extension("clef");
                        }
                        chosen = Some((picker.mode, path));
                    }
                }
            });
        if let Some(folder) = navigate {
            picker.folder = folder;
            picker.listing = None;
        }
        if !open {
            self.cancel_file();
        }
        if let Some((mode, path)) = chosen {
            self.choose_file(mode, path, ctx);
        }
    }
    pub(crate) fn cancel_file(&mut self) {
        self.file = None;
        self.pending_after_save = None;
        self.retained_approved.clear();
    }
    pub(crate) fn choose_file(&mut self, mode: FileMode, path: PathBuf, ctx: &egui::Context) {
        self.file = None;
        match mode {
            FileMode::Open => self.transition(Transition::Open(path), ctx),
            FileMode::Locate => {
                if let Some(old) = self.startup.selected.clone() {
                    self.send(Action::RelinkRecent(old, path));
                }
            }
            FileMode::Import => {
                let (track, at) = self.import_target();
                self.import_audio(vec![path], track, at);
            }
            FileMode::Relink(media) => {
                self.send(Action::RelinkMedia(media, path));
                self.next_relink();
            }
            FileMode::Save => {
                if path.exists() {
                    self.confirm = Some(Confirm::Overwrite(path));
                } else {
                    self.awaiting_save = true;
                    self.send(Action::Save {
                        path,
                        replace: false,
                        track_name: self.view.selected.map(|id| (id, self.rename.clone())),
                        use_retained: self.retained_approved.clone(),
                    });
                }
            }
        }
    }
}
