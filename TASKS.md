# Tasks

Each task has a separate specification in `docs/specs/`. Requirements, decisions, progress, and verification evidence belong in that specification or its linked supporting documents. This index lists open work only: when a task is completed, its row is removed and the specification becomes the record of that work.

The post-T03 order was approved on 2026-11-17. Its tasks are `Todo`: their
specifications are planning drafts until the corresponding interview and specification
approval are complete. See the [post-T03 backlog proposal](docs/planning/post-T03-backlog.md)
for the rationale, priorities, and open product decisions.

On 2026-11-20 the user reordered the open work: T15 moves ahead of T13 and becomes P1
because it is the next task after T11/T12, while T13 is deferred to the end, after T23 and
before T29.

Rows follow the dependency chain: a task is placed after the work it extends or depends on,
even when its priority is lower; the note column records priority. The numeric ID is a stable
identifier and is not renumbered when a task is inserted. T26–T29 were added on 2026-11-18 from
decisions already taken in the external Composer DAW project; each specification cites the
reference and remains a planning draft.

## Open work

| Task | Status | Specification | Next step / dependency |
| --- | --- | --- | --- |
| T20 — Automated App Regression Harness | In Progress | [T20 specification](docs/specs/T20-regression-harness.md) | Extend historical workflow coverage (M57, M58, M63 and other baseline/unmeasured rows); final CI remains open. All manual checks passed 2026-12-09. |
| T51 — Open Plugin Editor on Add | Todo | [T51 specification](docs/specs/T51-open-editor-on-plugin-add.md) | Raised 2026-12-09; priority and interview pending. |
| T52 — Drag Handles and Pointer Cursors | Todo | [T52 specification](docs/specs/T52-drag-handles-and-cursors.md) | Raised 2026-12-09; priority, interview and UI proposal pending. |
| T53 — Per-Track MIDI Input Selection | Todo | [T53 specification](docs/specs/T53-per-track-midi-input.md) | Raised 2026-12-09; default Any; priority and interview pending. |
| T28 — FX Rack and Virtual Cable Graph | Todo | [T28 specification](docs/specs/T28-fx-rack.md) | P2. After T12 and T15; audio and MIDI nodes connected by virtual cables. |
| T16 — Plugin Management and Hosting Robustness | Todo | [T16 specification](docs/specs/T16-plugin-management.md) | P2. After T12; compatibility target required. |
| T17 — Device Resilience and Preferences | Todo | [T17 specification](docs/specs/T17-device-resilience.md) | P2. After T04; extends T03 device handling. |
| T19 — Performance, Scale, and Realtime Safety | Todo | [T19 specification](docs/specs/T19-performance.md) | P2. After T04/T11/T12/T14; measurable targets must be agreed first. |
| T21 — AU Hosting | Todo | [T21 specification](docs/specs/T21-au-hosting.md) | P3. After T12; needs AU validation decision. |
| T22 — Native MIDI/Audio Tools | Todo | [T22 specification](docs/specs/T22-native-tools.md) | P3. After T06/T10/T11 and T28; rack placement, behavior to agree. |
| T23 — Packaging and Cross-Platform Groundwork | Todo | [T23 specification](docs/specs/T23-packaging.md) | P3. After a stable feature set; distribution and platform scope to agree. |
| T13 — Export and Bounce | Todo | [T13 specification](docs/specs/T13-export.md) | P1, deferred to the end on 2026-11-20; after T23 and before T29, which needs its render path. |
| T29 — ARA 2 Hosting and Audio Part Editing | Todo | [T29 specification](docs/specs/T29-ara2-hosting.md) | P3. After T14, T13, and T16; ARA host probe gates implementation. |
| T42 — Multi-Project Window with Tabs (Exploratory) | Todo | [T42 specification](docs/specs/T42-multi-project-tabs.md) | P3. After T41; interview required. |
