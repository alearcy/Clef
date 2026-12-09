# Session Coordination

- Keep command effects, save transactions, cancellation and recovery here.
- Preserve stable track ownership across delayed worker replies. Retain project state on
  failed load or save and keep state-loss consent tied to the specific failure.

## Module map (P03)

`src/lib.rs` preserves public paths and the existing internal aliases; it contains no session
implementation. Begin with the owning module below rather than reading every module.

| Module | Responsibility |
| --- | --- |
| `actions.rs` | Application, transport and send commands |
| `snapshot.rs` | UI views, project queries and projection without plugin state blobs |
| `backend.rs` | Background loop, command acknowledgements, notifications and shutdown |
| `coordinator/mod.rs` | Session state, construction, action dispatch, poll/refresh and teardown |
| `coordinator/project.rs` | Project installation/capture, recents, checkpoints, autosave, rename and view persistence |
| `coordinator/history.rs` | Edit recording, the held record-pass step (T52), plugin-state capture and history seeking/playback publication |
| `coordinator/tracks.rs` | Stable track ownership, creation/removal/selection, bus/output/send edits and worker attachment |
| `coordinator/plugins.rs` | Load/editor jobs, completion handling and quarantine |
| `coordinator/transport.rs` | Engine start, play preparation, transport commands and transport views |
| `coordinator/recording.rs` | MIDI capture of every armed instrument track, live listeners and their routes (T53), and clip/comp edits; declared as `midi_recording` to retain the engine `recording` namespace |
| `coordinator/audio_tracks.rs` | Track/input configuration, disk broker synchronization, monitor latency and missing media |
| `coordinator/cache.rs` | Existing diagnostics and plugin-path caches |
| `audio.rs`, `editing.rs`, `shortcuts.rs` | Existing audio, editing and shortcut preferences |
| `audio_take.rs`, `import.rs` | Existing audio take/import transactions and recovery |
| `edit_history.rs`, `recovery.rs` | History model/storage and recovery persistence |
| `regression.rs` | T20 disposable session driver and exact decoded-PCM regression oracle |
| `inserts.rs`, `instruments.rs`, `mixer.rs` | Existing effect/instrument/mixer operations |
| `tests/mod.rs` | Shared test fixtures |
| `tests/{history,project,audio,plugins,recording}.rs` | Existing tests; `project.rs` is declared as `projects` to preserve the model namespace |
| `tests/record_pass.rs` | T52: one record pass of MIDI and audio is one undo step |
| `tests/multi_midi.rs` | T53: several armed MIDI tracks, their input routes and their one record step |

Root-private state originally had effective crate visibility. Extracted internal fields and
methods use crate visibility where sibling implementations and tests still need that access;
this does not expose them outside `clef-session`. Preserve declaration order and lifecycle
ordering during future changes.
