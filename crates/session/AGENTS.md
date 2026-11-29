# Session Coordination

- Keep command effects, save transactions, cancellation and recovery here.
- Preserve stable track ownership across delayed worker replies. Retain project state on
  failed load or save and keep state-loss consent tied to the specific failure.

## Module map (P03)

- `actions.rs`: session commands and transport/send edits; re-exported at the crate root.
- `snapshot.rs`: immutable UI views, project queries and blob-free projection.
- `backend.rs`: background session loop, command acknowledgements and orderly shutdown.
- `coordinator/project.rs`: project coordination.
- `coordinator/history.rs`: history coordination.
- `coordinator/audio_tracks.rs`: audio tracks coordination.
- `coordinator/plugins.rs`: plugins coordination.
- `coordinator/recording.rs`: recording coordination.
- `coordinator/transport.rs`: transport coordination.
- `coordinator/tracks.rs`: tracks coordination.
- `coordinator/cache.rs`: cache coordination.
- `coordinator/mod.rs`: session state, construction, action dispatch, polling and teardown.
- `tests/history.rs`: history regression tests.
- `tests/project.rs`: project regression tests.
- `tests/audio.rs`: audio regression tests.
- `tests/plugins.rs`: plugins regression tests.
- `tests/recording.rs`: recording regression tests.
- `tests/mod.rs`: shared fixtures.
