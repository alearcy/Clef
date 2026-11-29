# Clef UI

- Follow the [UI index](../../docs/UI/index.md) and the affected view. Read the
  [dense editing rules](../../docs/UI/contract.md#dense-editing-surfaces) for timeline,
  arrangement, and piano-roll rendering.
- Use session commands and views for application behavior. Preserve keyboard and
  accessibility paths and keep Clef-owned controls in egui.

- `primitives/mod.rs`: primitives ownership extracted from the crate root (P03).

- `app/commands.rs`: commands ownership extracted from the crate root (P03).

- `app/project.rs`: project ownership extracted from the crate root (P03).

- `app/tracks.rs`: tracks ownership extracted from the crate root (P03).

- `app/workspace.rs`: workspace ownership extracted from the crate root (P03).

- `app/dialogs.rs`: dialogs ownership extracted from the crate root (P03).

- `app/files.rs`: files ownership extracted from the crate root (P03).

- `launch.rs`: launch ownership extracted from the crate root (P03).

- `app/mod.rs`: core ownership extracted from the crate root (P03).

- `tests.rs`: tests ownership extracted from the crate root (P03).
- `arrangement/tests.rs`: extracted tests ownership for arrangement (P03).
- `arrangement/takes.rs`: extracted takes ownership for arrangement (P03).
- `gallery/fixtures.rs`: extracted fixtures ownership for gallery (P03).
- `gallery/tests.rs`: extracted tests ownership for gallery (P03).
- `piano_roll/tests.rs`: extracted tests ownership for piano_roll (P03).
- `transport/audio_parts.rs`: extracted audio_parts ownership for transport (P03).
- `transport/tests.rs`: extracted tests ownership for transport (P03).
