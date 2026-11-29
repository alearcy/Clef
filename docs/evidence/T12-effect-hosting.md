# T12 — History and Verification

Historical record from [T12-effect-hosting.md](../specs/T12-effect-hosting.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Implementation and Verification (2026-11-19, updated 2026-11-20)

### Model and persistence

- `Project::Insert` stores a stable slot identity, `Plugin` identity, bypass, and opaque
  state. Track chains and `master_inserts` are persisted in project version 3; state bytes
  follow track state bytes in chain order. State size remains bounded per slot and across
  the project.
- Version 1 and 2 projects decode with empty insert chains, so older projects open
  unchanged. Version 3 keeps the same metadata shape for projects that only use T11
  fields.
- Insert identities share the project identity space with tracks; duplicate or
  out-of-range identities are rejected. A missing plugin path is preserved rather than
  discarded so the slot can be restored or removed later.

### Hosting and discovery

- The VST3 scanner reports effect classes separately from instruments and checks a stereo
  main input/output path in the disposable scanner process. CLAP discovery requires the
  `audio-effect` feature and a compatible stereo main input; instruments remain filtered
  out of the insert picker.
- Effect workers use the existing isolated worker path with an explicit `effect-worker`
  role. VST3 and CLAP processing accepts one stereo input block and produces one stereo
  output block; auxiliary CLAP/VST3 inputs are fed silence and a stereo main path is
  required.
- Quarantine entries record whether the plugin was hosted as an effect, so a blocked
  effect stays visible in the picker as unavailable instead of reappearing as an
  instrument.
- VST3 editor feedback is not lost when a plugin sends it from its audio thread. The
  bridge's `MessageProxy` queues bounded `IConnectionPoint` notifications in both
  directions and delivers them from the worker's main-thread poll; the SDK proxy dropped
  those off-thread messages. This restores analyzer and meter feedback from effects such
  as FabFilter Pro-Q 4 VST3, whose CLAP build already updates internally.

### Engine

- `Engine::inserts` builds a per-target `Chain` on the worker or broker thread. A track
  chain runs after instrument processing and Gain; the Master chain runs on a dedicated
  bounded broker between the stereo sum and the Master fader. No chain allocation,
  locking, or plugin RPC runs on the device callback.
- Each slot keeps its own dry delay. Bypassed, failed, missing, and late slots pass the
  aligned dry signal; a late or crashed worker cannot stall later stages or healthy
  tracks. A latency change restarts the slot, bumps the compensation generation, counts
  transition frames, and discards stale output.
- A bypass toggle crossfades wet and dry over 5 ms instead of stepping between them. A
  bypass-only chain replacement keeps the same stages and dry delays: `Engine::set_insert_chain`
  does not bump the compensation epoch when the effect sequence is unchanged, and
  `Processor::set_chain` retargets the crossfade without rebuilding the delays. Stopping the
  transport fades the final five milliseconds before the transport commit, so an abrupt cut
  does not click; the stop frame and record end are captured at the request, not after the fade.
  The output gate then stays closed while stopped: reopening it after the fade would unmute the
  instrument release tail a few milliseconds later, producing a dip and return. Live audition
  explicitly reopens the gate through `Engine::audition`; Play reopens it immediately.
  Superseded on 2026-11-21 by T15 [Stop and Tails](../specs/T15-routing.md#stop-and-tails-added-2026-11-21):
  Stop keeps the output open and the streams contiguous; only a second Stop fades and closes it.
- Chain latency is included in the track's reported latency and the maximum
  compensation delay. Master latency is added to the published transport latency. The
  prepared chain is rejected if total compensation exceeds the bounded capacity, and the
  previous chain remains published.
- The Master broker has a fixed dry buffer sized from the maximum compensation and the
  device lead, a bounded packet ring, and a deadline per block. A missed Master packet
  falls back to the aligned dry signal.

### Session and UI

- Session reconciliation prepares all affected chains before publishing a project edit;
  a preparation failure returns the cause and leaves the prior chain and project state
  intact. Add, remove, move, bypass, and insertion-position edits share one history edit
  and preserve slot state.
- The insert picker lists only `catalog.effects`, supports search, Rescan, Cancel, and
  opens for the visible gap position. Add, open editor, bypass, move, remove, and
  insert-after are shared commands. Dragging reorders slots.
- The mixer shows an `Inserts` section on every instrument strip and Master with 20-point
  slot rows, the 5-point insertion gap, the vector power glyph, and the `Add effect…`
  row. Long names truncate with full accessible text and tooltips. The T35 Plugin row and
  up to two effect rows plus Add reserve the same height in every strip so Pan, fader, and
  name stay aligned; longer chains scroll inside the section.
- The UI documentation and index now describe the T12 states and link the gallery
  renders.

### Evidence

Rebuild the deterministic fixtures without installing plugins:

```sh
rtk cargo build -p vst3-host-testplug --features clef-insert-fixture --target-dir target/t12-vst3-fixture --locked
rtk cargo build -p clef-clap-latency-fixture --features effect-fixture --target-dir target/t12-clap-fixture --locked
rtk proxy python3 scripts/t12_bundle_insert_fixtures.py
```

The script writes `ClefInsertVST3.vst3` and `ClefInsertCLAP.clap` under
`validation-output/fixtures/` and verifies the copied binaries byte for byte. The bundles
stay local and are not installed as system plugins.

- Automated, locked workspace suite: **177 passed, 0 failed, 20 ignored**; build,
  `cargo fmt --all --check`, and `cargo clippy --all-targets --locked -- -D warnings`
  passed.
- Native integration evidence, run explicitly with the bundled local fixtures:
  - `--test insert_effects` — VST3 and CLAP effect discovery, instrument filtering,
    stereo processing, latency restart, and state/latency restore: **1 passed**.
  - `clef-engine` serial chain and bypass test: **1 passed**; it also asserts that a
    bypass-only replacement keeps the same stage topology.
  - `clef-engine` bypass crossfade test: **1 passed**; the largest sample step stayed below
    0.09 while the wet/dry amplitude changed over 5 ms. The same test fails with a one-sample
    ramp, so it detects the old click.
  - `clef-engine` bypass/crash dry-path test with a delayed slot: **1 passed**.
  - `clef-engine` transport stop declick test: **1 passed**; the gain falls monotonically over
    240 samples, the stop frame is preserved, the stopped gate remains closed after the fade,
    and `resume_gate` reopens it only for live audition.
  - `clef-session` nine-insert track chain plus Master, insertion undo/redo, move
    undo/redo, bypass undo/redo, remove undo/redo, save and reopen: **1 passed**.
  - Existing T02 and T03 native hosting regressions: **4 passed**.
- GUI evidence: seven effect states plus the T35 Plugin states rendered at 1024×768 and
  760×768 by the `t12_gallery` example. Renders reviewed for empty, populated, hovered insertion gap, bypassed,
  missing, failed, and long-chain states at both widths. Snapshots are linked from the
  [mixer view](../UI/views/mixer.md#clef-t12).
- Realtime evidence: the callback proof test covers zero allocations in the Master
  handoff and drops late wet blocks; the engine fault test covers a crashed slot with a
  delayed neighbour remaining aligned. The T02/T03 callback and regression suites still
  pass.
- VST3 editor feedback: a manual native probe loaded the installed FabFilter Pro-Q 4
  VST3 as an effect, opened its editor, and processed audio. The bridge relayed 609
  connection-point messages to the controller; before the change the SDK proxy discarded
  them and the analyzer stayed blank while audio passed. The probe was temporary and is
  not part of the committed suite.

### Listening setup (prepared 2026-11-20)

`validation-output/T12-listening-v2.clef` is a local, git-ignored project for the
device/listening pass. It uses fresh copies of the two fixture bundles under
`validation-output/fixtures/listen/`, so a stale quarantine entry for the earlier fixture path
cannot block it. It contains three online TestSynth tracks playing the same sustained chord:

- **VST3 Pro-Q** with an active FabFilter Pro-Q 4 VST3 insert.
- **CLAP Pro-Q** with an active FabFilter Pro-Q 4 CLAP insert.
- **CLAP 257** with the bundled Clef CLAP Insert Fixture restored to 257 samples of latency.
- **Master** with the bundled Clef VST3 Insert Fixture restored to 257 samples of latency.

The zero-latency and 257-sample tracks share the same notes, so a latency-compensation fault is
audible as flam or comb filtering rather than as a level change. The fixture insert states are
the four-byte `257` parameter value; an empty state would select their default zero latency.
The project was read and validated through `Project::read`/`validate_storage` and opened by
the session with all three tracks online and the Master insert present. A local probe then loaded
all four insert workers through the project: Pro-Q 4 VST3 and CLAP loaded at zero latency, while
the CLAP fixture and the Master VST3 fixture both reported exactly 257 samples. A six-second
muted playback probe with a clean quarantine registry reported all three tracks Ready, all four
inserts without error, and no new quarantine entry. An earlier fixture path had acquired a
`worker exchange deadline exceeded` entry at 09:31; that stale record blocks the old path but
does not reproduce with the fresh copies. The fixture states also pass the existing
`insert_effects` integration test.

### Completion (2026-11-20)

The task is complete. The user listening pass with `validation-output/T12-listening-v2.clef`
confirmed audible VST3 and CLAP processing, bypass, the Pro-Q 4 VST3 analyzer, latency
alignment with two different insert latencies through a delayed Master chain, and restored
sound and settings after reopening the project. The remaining Stop crackle was traced to the
stopped output gate reopening after the transport fade and unmuting the decaying instrument
tail; the gate now stays closed until Play or live audition. The retest after relaunching
`target/debug/clef` passed.

Automated evidence at completion: **177 passed, 0 failed, 20 ignored**; build, `cargo fmt
--all --check`, and `cargo clippy --all-targets --locked -- -D warnings` passed. The native
insert, editor and engine regressions listed above also pass.
