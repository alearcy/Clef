use app::App;
mod launch;
use app::dialogs::FormatDialog;
use app::files::{FileMode, FilePicker};
use app::project::{Confirm, Transition};
use app::tracks::{NewKind, NewTracks};
use app::workspace::panel_viewport;
pub use launch::run;
use launch::{QuitGate, clef_take_quit_request};
mod app;
use clef_model::{
    Plugin, Result,
    midi::CompEdit,
    project::{self, AudioSettings, TrackMode},
};
use clef_plugin_host::{
    catalog::{self, Catalog},
    quarantine,
};
use clef_session::{Action, Backend, Devices, Snapshot, TransportAction};
use eframe::egui::{self, Key, KeyboardShortcut, Modifiers};
use std::{
    path::PathBuf,
    sync::mpsc,
    time::{Duration, Instant},
};
mod arrangement;
mod audio_import;
mod audio_parts;
mod audio_takes;
mod commands;
mod menus;
mod palette;
mod primitives;
use commands::{Command, Context, Keymap};
#[doc(hidden)]
pub mod gallery;
mod mixer;
mod paint;
mod piano_roll;
mod startup;
mod theme;
use primitives::{
    list_row::ListRow,
    menu_button::{choice, menu_button},
    notice_box::{NoticeBox, Outcome},
    search_field::SearchField,
    text,
    text_button::TextButton,
    text_field::TextField,
    window_frame::{self, DialogKey, ToolWindow},
};
mod transport;
mod waveforms;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn redo_shortcut_never_falls_through_to_undo() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = App::new(ctx.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.edit_history = clef_session::HistoryView {
            labels: vec!["Add Track"],
            cursor: 1,
            available: true,
            ..Default::default()
        };
        let press_z = |app: &mut App, modifiers| {
            let _ = ctx.run_ui(
                egui::RawInput {
                    events: vec![egui::Event::Key {
                        key: Key::Z,
                        physical_key: None,
                        pressed: true,
                        repeat: false,
                        modifiers,
                    }],
                    ..Default::default()
                },
                |_| app.shortcuts(&ctx),
            );
        };
        press_z(
            &mut app,
            Modifiers::MAC_CMD | Modifiers::COMMAND | Modifiers::SHIFT,
        );
        assert_eq!(app.actions_in_flight, 0);
        press_z(&mut app, Modifiers::MAC_CMD | Modifiers::COMMAND);
        assert_eq!(app.actions_in_flight, 1);
    }
    fn press(key: Key, modifiers: Modifiers) -> egui::Event {
        egui::Event::Key {
            key,
            physical_key: None,
            pressed: true,
            repeat: false,
            modifiers,
        }
    }

    #[test]
    fn unmodified_shortcuts_wait_while_text_is_typed() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = App::new(ctx.clone(), PathBuf::new());
        app.view.project_open = true;
        app.keymap.set(
            Command::Commands,
            Some(KeyboardShortcut::new(Modifiers::NONE, Key::K)),
        );
        let field = egui::Id::new("typing");
        let mut text = String::new();
        let mut frame = |app: &mut App, events, focus: bool| {
            let _ = ctx.run_ui(
                egui::RawInput {
                    events,
                    ..Default::default()
                },
                |ui| {
                    app.shortcuts(&ctx);
                    let response = ui.add(egui::TextEdit::singleline(&mut text).id(field));
                    if focus {
                        response.request_focus();
                    } else {
                        response.surrender_focus();
                    }
                },
            );
        };
        frame(&mut app, vec![], true);
        frame(&mut app, vec![press(Key::K, Modifiers::NONE)], true);
        assert!(!app.commands_open, "a plain key fired while typing");
        frame(&mut app, vec![], false);
        frame(&mut app, vec![press(Key::K, Modifiers::NONE)], false);
        assert!(app.commands_open);
    }

    #[test]
    fn palette_shortcut_opens_it_and_a_clashing_assignment_asks_first() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = App::new(ctx.clone(), PathBuf::new());
        app.view.project_open = true;
        let run = |app: &mut App, events| {
            let _ = ctx.run_ui(
                egui::RawInput {
                    events,
                    ..Default::default()
                },
                |_| app.shortcuts(&ctx),
            );
        };
        let command = Modifiers::MAC_CMD | Modifiers::COMMAND;
        run(&mut app, vec![press(Key::P, command | Modifiers::SHIFT)]);
        assert!(app.palette.is_some());
        app.palette = None;

        app.rebinding = Some(Command::Play);
        run(&mut app, vec![press(Key::N, command)]);
        let new = KeyboardShortcut::new(Modifiers::COMMAND, Key::N);
        assert_eq!(app.rebind_conflict, Some((new, Command::New)));
        assert_eq!(app.keymap.shortcut(Command::Play), None);
        assert_eq!(app.keymap.shortcut(Command::New), Some(new));

        app.rebind_conflict = None;
        app.rebinding = Some(Command::Play);
        // (P is still held from the palette shortcut, so egui would report a repeat.)
        run(&mut app, vec![press(Key::L, Modifiers::NONE)]);
        assert_eq!(
            app.keymap.shortcut(Command::Play),
            Some(KeyboardShortcut::new(Modifiers::NONE, Key::L))
        );
        assert!(app.rebinding.is_none());
        assert_eq!(
            app.piano_roll.keys, app.keymap,
            "the roll sees remapped shortcuts"
        );
    }

    #[test]
    fn file_picker_lists_a_folder_once_until_navigation() {
        let folder = std::env::temp_dir().join(format!("clef-picker-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&folder);
        std::fs::create_dir_all(folder.join("Sub")).unwrap();
        for name in ["b.clef", "a.clef", ".hidden.clef", "notes.txt"] {
            std::fs::write(folder.join(name), []).unwrap();
        }
        let names = |app: &App| match app.file.as_ref().unwrap().listing.as_ref() {
            Some(Ok(entries)) => entries.iter().map(|e| e.name.clone()).collect::<Vec<_>>(),
            _ => Vec::new(),
        };
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        let mut picker = FilePicker::new(FileMode::Open, None);
        picker.folder.clone_from(&folder);
        app.file = Some(picker);
        let _ = context.run_ui(Default::default(), |ui| app.files(ui.ctx()));
        assert_eq!(names(&app), ["Sub", "a.clef", "b.clef"]);
        std::fs::write(folder.join("c.clef"), []).unwrap();
        let _ = context.run_ui(Default::default(), |ui| app.files(ui.ctx()));
        assert_eq!(
            names(&app),
            ["Sub", "a.clef", "b.clef"],
            "frames reuse the listing"
        );
        app.file.as_mut().unwrap().listing = None;
        let _ = context.run_ui(Default::default(), |ui| app.files(ui.ctx()));
        assert_eq!(names(&app), ["Sub", "a.clef", "b.clef", "c.clef"]);
        std::fs::remove_dir_all(&folder).unwrap();
    }
    #[test]
    fn import_picker_lists_audio_files_and_an_unsaved_project_asks_to_save_first() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-ui-import").unwrap();
        let folder = directory.0.clone();
        std::fs::create_dir_all(folder.join("Takes")).unwrap();
        for name in [
            "Vocal.wav",
            "Guitar.AIFF",
            "Mix.flac",
            "Song.mp3",
            "notes.txt",
            "a.clef",
        ] {
            std::fs::write(folder.join(name), []).unwrap();
        }
        std::fs::create_dir_all(folder.join("Song.clef").join("Audio")).unwrap();
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        let mut picker = FilePicker::new(FileMode::Import, None);
        picker.folder.clone_from(&folder);
        app.file = Some(picker);
        let _ = context.run_ui(Default::default(), |ui| app.files(ui.ctx()));
        let names = match app.file.as_ref().unwrap().listing.as_ref() {
            Some(Ok(entries)) => entries.iter().map(|e| e.name.clone()).collect::<Vec<_>>(),
            _ => Vec::new(),
        };
        assert_eq!(
            names,
            [
                "Song.clef",
                "Takes",
                "Guitar.AIFF",
                "Mix.flac",
                "Song.mp3",
                "Vocal.wav"
            ]
        );

        app.view.project_open = true;
        app.import_audio(vec![folder.join("notes.txt")], None, 0);
        assert!(app.import_ui_question().is_none(), "nothing to import");
        app.import_audio(vec![folder.join("Vocal.wav")], None, 960);
        assert!(
            matches!(app.import_ui_question(), Some(Transition::Import(files, None, 960)) if files.len() == 1),
            "an unsaved project asks to be saved first"
        );
        assert_eq!(app.actions_in_flight, 0, "nothing is sent before the save");
    }

    #[test]
    fn relink_opens_in_the_package_audio_folder() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-ui-relink").unwrap();
        let package = directory.0.join("Song.clef");
        std::fs::create_dir_all(package.join("Audio")).unwrap();
        let context = egui::Context::default();
        let mut app = App::new(context, PathBuf::new());
        app.view.project_open = true;
        app.view.path = Some(package.clone());
        let parts = std::sync::Arc::make_mut(&mut app.view.project.audio_parts);
        parts.media.push(clef_model::audio::Media {
            id: 2,
            file: "Take.wav".into(),
            channels: 1,
            rate: 48_000,
            frames: 48_000,
        });
        parts.tracks.insert(
            1,
            vec![clef_model::audio::AudioPart {
                id: 3,
                media: 2,
                start: 0,
                offset: 0,
                frames: 48_000,
                ..Default::default()
            }],
        );
        app.view.missing_media = [2].into();
        app.relink_part(3);
        let picker = app.file.as_ref().expect("the relink picker opens");
        assert!(matches!(picker.mode, FileMode::Relink(2)));
        assert_eq!(picker.folder, package.join("Audio"));
        assert_eq!(picker.name, "Take.wav");
    }

    #[test]
    fn record_with_armed_audio_asks_only_for_an_untitled_project() {
        let directory = clef_model::project::TemporaryDirectory::new("t14-ui-autosave").unwrap();
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.audio_armed.insert(1);
        app.dispatch_transport(Command::Record);
        assert!(
            matches!(app.import_ui_question(), Some(Transition::Record)),
            "an untitled project asks where to save"
        );
        assert_eq!(app.actions_in_flight, 0);

        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.audio_armed.insert(1);
        app.view.path = Some(directory.0.join("Legacy.clef"));
        app.dispatch_transport(Command::Record);
        assert!(app.import_ui_question().is_none(), "no save question");
        assert!(app.awaiting_save && app.file.is_none());
        assert!(matches!(app.pending_after_save, Some(Transition::Record)));
        assert_eq!(app.actions_in_flight, 1, "the save is sent at once");

        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.audio_armed.insert(1);
        app.view.path = Some(directory.0.join("Shared.clef"));
        app.view.read_only = true;
        app.dispatch_transport(Command::Record);
        assert!(
            matches!(app.import_ui_question(), Some(Transition::Record)),
            "a read-only project still asks for a name"
        );
    }

    #[test]
    fn dirty_project_transition_waits_for_confirmation_and_cancel_keeps_it() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.dirty = true;
        app.transition(Transition::New, &context);
        assert!(matches!(
            app.confirm,
            Some(Confirm::Unsaved(Transition::New))
        ));
        assert!(app.busy_since.is_none());
        app.resolve_confirmation(2, &context);
        assert!(app.view.dirty);
        assert!(app.confirm.is_none());
        assert!(app.busy_since.is_none());
    }
    #[test]
    fn closing_a_clean_project_with_only_view_changes_saves_without_a_prompt() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.view_unsaved = true;
        app.transition(Transition::Close, &context);
        assert!(app.confirm.is_none(), "no dialog for a view-only change");
        assert!(app.awaiting_close && !app.exiting);
        assert_eq!(app.actions_in_flight, 1);

        let mut app = App::new(context.clone(), PathBuf::new());
        app.transition(Transition::Close, &context);
        assert!(app.confirm.is_none() && !app.awaiting_close && app.exiting);
    }
    #[test]
    fn save_before_close_waits_for_success_and_failed_save_cancels_close() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.dirty = true;
        app.transition(Transition::Close, &context);
        app.resolve_confirmation(0, &context);
        assert!(app.file.is_some());
        assert!(app.pending_after_save.is_some());
        assert!(!app.exiting);
        // An invalid destination exercises the real asynchronous save failure path.
        app.file = None;
        app.awaiting_save = true;
        app.send(Action::Save {
            path: "/missing-parent-dir-clef/project.clef".into(),
            replace: false,
            track_name: None,
            use_retained: Vec::new(),
        });
        let deadline = std::time::Instant::now() + std::time::Duration::from_secs(3);
        while app.busy_since.is_some() && std::time::Instant::now() < deadline {
            std::thread::sleep(std::time::Duration::from_millis(10));
            app.poll(&context);
        }
        assert!(app.busy_since.is_none());
        assert!(!app.exiting);
        assert!(app.pending_after_save.is_none());
        assert!(app.view.dirty);
    }

    #[test]
    fn rejected_record_acknowledgement_clears_the_transport_lamp() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        // The session has no audio engine, so it rejects the submitted command.
        app.send(Action::Transport(TransportAction::Record));
        assert!(app.transport_ui.record_submitted);
        let deadline = Instant::now() + Duration::from_secs(3);
        while app.busy_since.is_some() && Instant::now() < deadline {
            std::thread::sleep(Duration::from_millis(10));
            app.poll(&context);
        }
        assert!(app.busy_since.is_none());
        assert!(!app.transport_ui.record_submitted);
        assert!(!app.view.recording);
    }
    #[test]
    fn discard_close_exits_and_commands_respect_session_state() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        assert!(!app.enabled(Command::Editor));
        app.view.dirty = true;
        app.transition(Transition::Close, &context);
        app.resolve_confirmation(1, &context);
        assert!(!app.exiting);
        let deadline = Instant::now() + Duration::from_secs(3);
        while !app.exiting && Instant::now() < deadline {
            std::thread::sleep(Duration::from_millis(10));
            app.poll(&context);
        }
        assert!(app.exiting);
    }
    #[test]
    fn buttons_share_a_borderless_hover_background() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let _app = App::new(context.clone(), PathBuf::new());
        let style = context.global_style();
        for widget in [
            &style.visuals.widgets.inactive,
            &style.visuals.widgets.hovered,
            &style.visuals.widgets.active,
            &style.visuals.widgets.open,
        ] {
            assert_eq!(widget.bg_stroke, egui::Stroke::NONE);
        }
        assert_eq!(style.visuals.widgets.inactive.bg_fill, theme::PANEL);
        assert_eq!(style.visuals.widgets.hovered.bg_fill, theme::FIELD);
        assert_eq!(style.visuals.widgets.active.bg_fill, theme::FIELD);
        assert!(!style.interaction.selectable_labels);
    }

    #[test]
    fn take_commands_need_a_lane_and_have_no_default_shortcut() {
        use clef_model::midi::{Event, Message, Mode};
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context, PathBuf::new());
        app.view.project_open = true;
        app.view.selected = Some(1);
        app.view.project.tracks.push(crate::project::Track {
            colour: None,
            id: 1,
            name: "Strings".into(),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            mix: Default::default(),
            inserts: Vec::new(),
            take_lanes: Default::default(),
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        });
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .record(
                1,
                Mode::NewTake,
                [0, 960],
                vec![
                    vec![Event {
                        tick: 100,
                        order: 0,
                        message: Message::Control([0xb0, 1, 10]),
                    }],
                    vec![Event {
                        tick: 500,
                        order: 0,
                        message: Message::Control([0xb0, 1, 20]),
                    }],
                ],
                false,
            )
            .unwrap();
        app.view.edit_history.available = true;
        for command in [
            Command::ShowTakeLanes,
            Command::RecordTrackGlobal,
            Command::RecordTrackMerge,
            Command::RecordTrackReplace,
            Command::RecordTrackNewTake,
        ] {
            assert!(app.enabled(command));
        }
        for command in [
            Command::UseWholeTake,
            Command::DeleteTake,
            Command::FlattenComp,
            Command::TakeToNewTrack,
            Command::RenameTake,
            Command::EditTake,
        ] {
            assert!(!app.enabled(command), "take command without a lane");
            assert!(
                app.keymap.shortcut(command).is_none(),
                "take command gained a default shortcut"
            );
        }
        app.arrangement_ui.focused_lane = Some((1, 0));
        for command in [
            Command::UseWholeTake,
            Command::DeleteTake,
            Command::FlattenComp,
            Command::TakeToNewTrack,
            Command::RenameTake,
            Command::EditTake,
        ] {
            assert!(app.enabled(command), "take command with a lane");
        }
    }

    #[test]
    fn staged_name_requires_unsaved_confirmation() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project.next_id = 2;
        app.view.selected = Some(1);
        app.view.project.tracks = vec![crate::project::Track {
            colour: None,
            id: 1,
            name: "Old".into(),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            mix: Default::default(),
            inserts: Vec::new(),
            take_lanes: Default::default(),
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            state: Default::default(),
        }];
        app.rename = "New name".into();
        assert!(app.has_unsaved_changes());
        app.transition(Transition::Close, &context);
        assert!(matches!(
            app.confirm,
            Some(Confirm::Unsaved(Transition::Close))
        ));
        assert!(!app.exiting);
    }
    #[test]
    fn switching_arrangement_clip_does_not_flash_a_widget_rect_warning() {
        let context = egui::Context::default();
        crate::theme::install_fonts(&context);
        let mut app = App::new(context.clone(), PathBuf::new());
        app.view.project_open = true;
        app.view.project.tracks = vec![
            crate::project::Track {
                colour: None,
                id: 1,
                name: "One".into(),
                plugin: None,
                instrument_bypassed: false,
                instrument_offline: false,
                record_mode: Default::default(),
                mix: Default::default(),
                inserts: Vec::new(),
                take_lanes: Default::default(),
                kind: Default::default(),
                output: None,
                sends: Vec::new(),
                state: Default::default(),
            },
            crate::project::Track {
                colour: None,
                id: 2,
                name: "Two".into(),
                plugin: None,
                instrument_bypassed: false,
                instrument_offline: false,
                record_mode: Default::default(),
                mix: Default::default(),
                inserts: Vec::new(),
                take_lanes: Default::default(),
                kind: Default::default(),
                output: None,
                sends: Vec::new(),
                state: Default::default(),
            },
        ];
        app.view.project.next_id = 3;
        for (track, tick) in [(1u64, 0u64), (2, 240)] {
            clef_model::midi::Arrangement::record(
                std::sync::Arc::make_mut(&mut app.view.project.midi),
                track,
                clef_model::midi::Mode::Merge,
                [0, 960],
                vec![vec![clef_model::midi::Event {
                    tick,
                    order: 1,
                    message: clef_model::midi::Message::Note {
                        channel: 2,
                        key: 60,
                        velocity: 90,
                        end: tick + 240,
                        release: 0,
                        release_order: 2,
                    },
                }]],
                false,
            )
            .unwrap();
        }
        let a = app.view.project.midi.clips(1)[0].id();
        app.piano_roll
            .open(a, app.view.project.midi.find_clip(a).unwrap().1);
        app.piano_roll_open = true;
        let render = |app: &mut App, events: Vec<egui::Event>| {
            context.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1280.0, 800.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &context),
            )
        };
        let first = render(&mut app, Vec::new());
        let mut clip_centers = first
            .shapes
            .iter()
            .filter_map(|clipped| match &clipped.shape {
                egui::Shape::Rect(rect)
                    if rect.fill == theme::track_colour(clef_model::project::TRACK_COLOURS[0])
                        && rect.rect.width() > 40.0
                        && rect.rect.height() > 30.0 =>
                {
                    Some(rect.rect.center())
                }
                _ => None,
            })
            .collect::<Vec<_>>();
        clip_centers.sort_by(|left, right| left.y.total_cmp(&right.y));
        assert_eq!(clip_centers.len(), 2, "both arrangement clips are visible");
        let button = |pos, pressed| egui::Event::PointerButton {
            pos,
            button: egui::PointerButton::Primary,
            pressed,
            modifiers: egui::Modifiers::NONE,
        };
        let mut warnings = Vec::new();
        for (frame, center) in [0usize, 1, 0]
            .into_iter()
            .enumerate()
            .map(|(frame, index)| (frame, clip_centers[index]))
        {
            for (step, events) in [
                ("move", vec![egui::Event::PointerMoved(center)]),
                ("press", vec![button(center, true)]),
                ("release", vec![button(center, false)]),
            ] {
                let output = render(&mut app, events);
                for clipped in output.shapes {
                    if let egui::Shape::Rect(rect) = clipped.shape
                        && rect.stroke.color == egui::Color32::RED
                        && rect.stroke.width >= 2.0
                    {
                        warnings.push((frame, step, rect.rect));
                    }
                }
            }
        }
        assert!(
            warnings.is_empty(),
            "switching clips painted widget-rect warnings: {warnings:?}"
        );
    }

    fn three_track_app() -> App {
        use clef_model::project::{Project, Track};
        let mut app = App::new(egui::Context::default(), PathBuf::new());
        let mut project = Project::default();
        for (id, name) in [(1, "Keys"), (2, "Bass"), (3, "Drums")] {
            project.tracks.push(Track {
                colour: None,
                id,
                name: name.into(),
                plugin: None,
                instrument_bypassed: false,
                instrument_offline: false,
                record_mode: Default::default(),
                take_lanes: Default::default(),
                mix: Default::default(),
                inserts: Vec::new(),
                kind: Default::default(),
                output: None,
                sends: Vec::new(),
                state: Default::default(),
            });
        }
        project.next_id = 4;
        app.view.project = project;
        app.view.project_open = true;
        app.view.selected = Some(1);
        app
    }

    #[test]
    fn t45_double_click_modifiers_choose_the_new_track_kind() {
        use egui::Modifiers;
        // One fresh app per gesture: a sent action keeps the UI busy until the session replies.
        let adds = |modifiers| {
            let mut app = three_track_app();
            let sent = app.actions_in_flight;
            app.add_track_by_gesture(modifiers);
            app.actions_in_flight - sent
        };
        assert_eq!(adds(Modifiers::NONE), 1, "plain double-click adds a track");
        assert_eq!(
            adds(Modifiers::COMMAND | Modifiers::SHIFT),
            1,
            "Cmd-Shift adds a bus"
        );
        assert_eq!(
            adds(Modifiers::COMMAND),
            1,
            "Cmd adds an audio track (T14 R11)"
        );
        for ignored in [
            Modifiers::SHIFT,
            Modifiers::ALT,
            Modifiers::COMMAND | Modifiers::ALT,
        ] {
            assert_eq!(adds(ignored), 0, "other modifiers add nothing");
        }
    }

    #[test]
    fn t45_double_click_adds_nothing_at_the_track_limit() {
        let mut app = three_track_app();
        let template = app.view.project.tracks[0].clone();
        app.view.project.tracks = (1..=crate::project::MAX_TRACKS as u64)
            .map(|id| clef_model::project::Track {
                id,
                ..template.clone()
            })
            .collect();
        let sent = app.actions_in_flight;
        app.add_track_by_gesture(egui::Modifiers::NONE);
        assert_eq!(app.actions_in_flight, sent);
    }

    #[test]
    fn t44_cmd_and_shift_clicks_build_the_track_selection() {
        let mut app = three_track_app();
        let order = [1, 2, 3];
        app.select_single_track(1);
        app.extend_track_selection(3, false, &order);
        assert_eq!(app.selected_tracks(), [1, 3]);
        assert!(!app.enabled(Command::Rename), "single-track commands wait");
        assert_eq!(app.command_label(Command::RemoveTrack), "Remove 2 Tracks…");
        app.view.selected = Some(3);
        app.extend_track_selection(1, true, &order);
        assert_eq!(
            app.selected_tracks(),
            [1, 2, 3],
            "Shift range from the anchor"
        );
        app.view.selected = Some(1);
        app.extend_track_selection(1, false, &order);
        assert_eq!(
            app.selected_tracks(),
            [1, 2, 3],
            "until the session moves the primary"
        );
        app.view.selected = Some(3);
        assert_eq!(
            app.selected_tracks(),
            [2, 3],
            "Cmd-click drops a selected track"
        );
        app.arrangement_ui.selection_dropping = None; // the session answered
        // A selection change made by the session leaves the selection to its primary track.
        app.view.selected = Some(1);
        assert_eq!(app.selected_tracks(), [1]);
    }

    #[test]
    fn t44_removal_asks_only_when_a_removed_track_holds_clips() {
        let ctx = egui::Context::default();
        let mut app = three_track_app();
        app.arrangement_ui.track_selection = vec![1, 2];
        let sent = app.actions_in_flight;
        app.dispatch(Command::RemoveTrack, &ctx);
        assert!(app.confirm.is_none(), "empty tracks go without a dialog");
        assert_eq!(app.actions_in_flight, sent + 1);
        assert!(app.arrangement_ui.track_selection.is_empty());

        let mut app = three_track_app();
        std::sync::Arc::make_mut(&mut app.view.project.midi)
            .edit(
                &clef_model::midi::ClipEdit::Create {
                    track: 2,
                    start: 0,
                    end: 960,
                },
                [1, 2, 3].into_iter(),
            )
            .unwrap();
        app.arrangement_ui.track_selection = vec![1, 2];
        app.dispatch(Command::RemoveTrack, &ctx);
        assert!(matches!(&app.confirm, Some(Confirm::Remove(ids)) if ids == &[1, 2]));
    }

    #[test]
    fn t44_backspace_on_a_focused_header_removes_the_track() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = three_track_app();
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 700.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        app.track_focus = Some(1);
        let _ = render(&mut app, vec![]);
        let _ = render(&mut app, vec![]);
        let sent = app.actions_in_flight;
        let _ = render(
            &mut app,
            vec![egui::Event::Key {
                key: egui::Key::Backspace,
                physical_key: None,
                pressed: true,
                repeat: false,
                modifiers: egui::Modifiers::NONE,
            }],
        );
        assert!(app.confirm.is_none());
        assert_eq!(app.actions_in_flight, sent + 1, "Remove Track was sent");
    }

    #[test]
    fn backspace_while_renaming_edits_the_name_and_keeps_the_track() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = three_track_app();
        let render = |app: &mut App, events| {
            ctx.run_ui(
                egui::RawInput {
                    screen_rect: Some(egui::Rect::from_min_size(
                        egui::Pos2::ZERO,
                        egui::vec2(1024.0, 700.0),
                    )),
                    events,
                    ..Default::default()
                },
                |ui| app.main_surface(ui, &ctx),
            )
        };
        app.arrangement_ui.renaming = Some(crate::arrangement::Renaming {
            track: 1,
            text: "Bass".into(),
            focus: true,
        });
        let _ = render(&mut app, vec![]);
        let _ = render(&mut app, vec![]);
        let sent = app.actions_in_flight;
        let _ = render(
            &mut app,
            vec![egui::Event::Key {
                key: egui::Key::Backspace,
                physical_key: None,
                pressed: true,
                repeat: false,
                modifiers: egui::Modifiers::NONE,
            }],
        );
        assert!(app.confirm.is_none());
        assert_eq!(app.actions_in_flight, sent, "no track was removed");
        let edit = app
            .arrangement_ui
            .renaming
            .as_ref()
            .expect("still renaming");
        assert_eq!(edit.text, "Bas");
    }

    fn press_in_dialog(
        ctx: &egui::Context,
        app: &mut App,
        key: egui::Key,
        draw: fn(&mut App, &egui::Context),
    ) {
        for events in [
            vec![],
            vec![egui::Event::Key {
                key,
                physical_key: None,
                pressed: true,
                repeat: false,
                modifiers: egui::Modifiers::NONE,
            }],
        ] {
            let _ = ctx.run_ui(
                egui::RawInput {
                    events,
                    ..Default::default()
                },
                |_| draw(app, ctx),
            );
        }
    }

    #[test]
    fn t44_return_confirms_and_escape_cancels_a_confirmation() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = three_track_app();
        app.confirm = Some(Confirm::Remove(vec![2]));
        let sent = app.actions_in_flight;
        press_in_dialog(&ctx, &mut app, egui::Key::Escape, App::confirmation);
        assert!(app.confirm.is_none());
        assert_eq!(app.actions_in_flight, sent, "Escape cancels");
        app.confirm = Some(Confirm::Remove(vec![2]));
        press_in_dialog(&ctx, &mut app, egui::Key::Enter, App::confirmation);
        assert!(app.confirm.is_none());
        assert_eq!(app.actions_in_flight, sent + 1, "Return removes the track");
    }

    #[test]
    fn t44_escape_closes_the_new_tracks_dialog() {
        let ctx = egui::Context::default();
        crate::theme::install_fonts(&ctx);
        let mut app = three_track_app();
        app.new_tracks = Some(Default::default());
        let sent = app.actions_in_flight;
        press_in_dialog(&ctx, &mut app, egui::Key::Escape, App::new_tracks_window);
        assert!(app.new_tracks.is_none());
        assert_eq!(app.actions_in_flight, sent);
    }
}
