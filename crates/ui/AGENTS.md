# Clef UI

- Follow the [UI index](../../docs/UI/index.md) and the affected view. Read the
  [dense editing rules](../../docs/UI/contract.md#dense-editing-surfaces) for timeline,
  arrangement, and piano-roll rendering.
- Use session commands and views for application behavior. Preserve keyboard and
  accessibility paths and keep Clef-owned controls in egui.

## Module map (P03)

`src/lib.rs` is the module/alias index. The public entry points remain `run` and `gallery`.

| Module | Responsibility |
| --- | --- |
| `launch.rs` | Startup and the existing native quit gate (platform glue only) |
| `control.rs` | T20 opt-in disposable-app control, capability boundary, observations and screenshots |
| `app/mod.rs` | App state, initialization, backend polling and eframe lifecycle |
| `app/commands.rs` | Availability, dispatch, shortcuts, palette and command windows; declared as `command_dispatch` to retain the registry namespace |
| `commands.rs` | Existing command registry and keymap (distinct from app dispatch) |
| `app/project.rs` | Project transitions, save/close confirmations and rename |
| `app/tracks.rs` | Track dialog, selection and removal |
| `app/files.rs` | Picker state, cached directory listing and file dialogs |
| `app/dialogs.rs` | Format/settings, plugin picker, load/quarantine notices and diagnostics |
| `app/workspace.rs` | Main composition, columns, inspector, docked/detached panel and status |
| `primitives/mod.rs` | Primitive module declarations; individual primitive implementations stay in place |
| `arrangement.rs`, `arrangement/takes.rs` | Arrangement core and existing take/comp lane composition/interaction |
| `transport.rs`, `transport/audio_parts.rs` | Transport/header composition and audio-part drawing |
| `piano_roll.rs`, `mixer.rs` | Existing piano roll and mixer surfaces |
| `audio_import.rs`, `audio_parts.rs`, `audio_takes.rs`, `waveforms.rs` | Existing audio editing and waveform support |
| `midi_route.rs` | T53: an instrument track's MIDI input route labels and its Input and Channel controls |
| `startup.rs`, `menus.rs`, `palette.rs` | Existing startup, menus and palette composition |
| `theme.rs`, `paint.rs` | Design tokens and primitive painting helpers |
| `gallery.rs`, `gallery/fixtures.rs` | Stable gallery registry/rendering and fixture data |
| `tests.rs`, surface `tests.rs` files | Existing regression tests with their original qualified paths |
| `harness_tests.rs` | T20: app-level egui raw-input regressions against the real session backend (M13 pointer, M59, M68) |

Extracted app fields and methods retain their previous effective crate scope through internal
visibility. Preserve field/drop order, widget IDs, command routing and keyboard/accessibility
behavior. File location is not permission to introduce a raw widget into a surface.
