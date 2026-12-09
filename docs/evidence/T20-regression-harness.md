# T20 implementation and verification

## 2026-11-29 — Device-free session/audio foundation

T20 remains **In Progress**. This record covers the implemented scenarios only and
does not establish the full approved acceptance, all 72 historical workflow paths,
external app control, GUI, listening or hardware acceptance.

The prior P04 interview and approved specification were reused. No product, DSP or
plugin hosting foundation was changed. The working tree started clean on
`codex/p04-advance-t20`.

### Implementation

- Engine preparation is shared by physical-device startup and an explicit manual
  driver. The manual driver opens no audio or MIDI device. It advances the real
  `Mix::fill`, transport, instrument brokers, audio disk readers and routing broker.
- Queue retirement is shared with the callback, including epochs, tokens and
  transport generations. Driver waits and returned-buffer allocation are outside
  the callback. Missing packets produce bounded, frame-specific timeout errors.
- Disk readers can wait on their broker thread in manual mode. Production keeps
  its existing nonblocking/first-block bounded behavior. The manual path cannot
  silently accept a missing disk packet as a successful audio comparison.
- `clef_session::regression::Harness` owns a real session and a private temporary
  directory. Actions, history, saves, opens, plugin preparation and snapshots use
  their existing owners. Session device rescans exclude the manual engine.
- References in `fixtures/t20/` are analytically specified PCM24 WAVs. Their exact
  integer samples cover two instruments, a stereo audio track, track inserts, a
  post-fader send, a bus insert and Master processing at both supported test rates.
  Full decoded PCM is compared under fixed/uneven driver partitions, with zero
  tolerance and an actionable first-mismatch neighborhood.
- The native scenario explicitly depends on WindowServer and local Unix sockets;
  it is device-free, not display-independent. It is ignored by default and selected
  explicitly by the T20 runner. Native fixture failures remain failures.

### Reproduction

From the repository root:

```sh
rtk proxy python3 scripts/t20_regression.py
rtk proxy python3 scripts/t20_regression.py --scenario deterministic
rtk proxy python3 scripts/t20_regression.py --scenario native
```

The runner builds Clef and pinned fixture variants, bundles them, verifies copied
binaries against their build artifacts, compiles tests, then measures scenario
execution separately. Each run creates a new directory under
`docs/evidence/reports/T20/` with command logs, platform/toolchain/revision, dirty
working-tree status, fixture/reference hashes, exit/timeout results and actual WAVs.
The runner never replaces references. A 600-second execution-budget violation fails.
The recorded compilation time is the observed build time for that run; it is not
claimed to be a cold build when caches already exist.

CI retains its existing checks/fixtures jobs and original exact ignored selections.
The fixtures job additionally runs these implemented scenarios and uploads their
reports even on failure. This workflow edit is not evidence of a green CI execution.

### Coverage accounting

Four added deterministic cases cover silent clocks at both rates, readiness timeout,
a combined session history/save/reopen flow, and negative PCM alignment/gain/polarity/
length expectations. One added native scenario compares four full-session renders
(two rates times two partitions) to two independent reference WAVs. Existing callback
allocation and packet-generation proofs are reused and remain in the default suite.
These are five new test cases, not five fully automated historical workflows.

### Remaining after the foundation batch

This is the checkpoint before the external-control work below, not a replacement
for the specification's acceptance criteria.

- Full edit/undo/redo/reopen state **and audio** comparisons, including clip edits,
  committed mixer gestures, routing edits and track removal in a combined workflow.
- Complete routing matrix: pre/post, bypass with tail, mute/solo, unequal-latency
  paths, bus-chain PDC, injected lateness and isolated worker failure.
- Versioned migration fixtures and invalid/future/failed-save preservation oracles.
- Synthetic capture, punch/count-in/loops/modes, comp/Flatten/undo and forced-child
  termination/recovery scenarios.
- Private capability-gated launched-app control, correlated command completion,
  structured observations, shared dialog/file-picker handling and screenshots.
- Pointer/keyboard and local full-GUI evidence, complete 72-row coverage accounting,
  deliberate bad state/routing/migration expectations and their failure evidence.
- Full cold-build measurement, green CI on the final task revision, and all manual
  acceptance required for closure. No completion date is recorded.

### Observed verification

- `rtk cargo check --locked`: passed.
- `rtk cargo build --locked`: passed; `rtk proxy python3 scripts/bundle-clef.py`
  rebuilt and verified `target/Clef.app` against the executable.
- `rtk cargo test --locked`: 383 passed, 37 ignored across 17 suites. The prior
  baseline discovered 415 cases; the implemented additions bring discovery to 420
  (four default cases plus one explicitly selected native case).
- `rtk cargo fmt --all --check`: passed.
- `rtk cargo clippy --all-targets --locked -- -D warnings`: passed.
- `rtk proxy git diff --check`: passed.
- `rtk proxy python3 scripts/t20_regression.py`, with sandbox escalation for private
  worker sockets: all five selected cases passed. Execution of the compiled test
  executables took **15.392 seconds**, separately from **48.383 seconds** of observed
  cached build/test compilation. This is below the 600-second execution budget;
  a cold build has not been measured.
- Successful raw evidence: [run report](reports/T20/20261129T213611Z-451d6f7a/report.json).
  The directory also contains four actual WAVs and stdout/stderr per command.
- Earlier failed runs remain available: [initial readiness failure](reports/T20/20261129T212947Z-3459776f/report.json),
  [PCM mismatch](reports/T20/20261129T213202Z-0919d9c4/report.json), and
  [explicit sandbox socket denial](reports/T20/20261129T213511Z-69725578/report.json).
  Readiness validation now refuses failed instrument/insert loads before rendering;
  it does not turn missing workers into a passing silent reference. Manual-mode
  effect deadlines and disk waits use bounded two-second worker-side budgets rather
  than physical-device deadlines. Production deadlines are unchanged.
- Graphify's code graph was refreshed to 15,165 nodes / 30,298 edges. It warns of
  partial extraction in 29 C++ files and 71 files with no extracted symbols. Direct
  owning-source inspection was used; documentation semantic extraction was not rerun.
- Partial context measurement: the four initial guidance/index documents (`RTK.md`,
  `work-on-task/SKILL.md`, root `AGENTS.md`, `TASKS.md`) contain 1,953 words at
  verification. This is a corpus-size sample, not total context consumption or
  measured token savings. RTK's project savings query could not open its tracking
  database in the sandbox, so no savings total is claimed.
- CI configuration was updated, but no task revision has been pushed or executed on
  CI. No GUI, listening or physical-hardware acceptance is claimed. T20 is not closed.

## 2026-11-29 — External app control

Implemented `clef regression-app DESCRIPTOR`, using a private temporary root, local
Unix socket, 32-byte random capability, bounded queue and 64 KiB request limit.
Normal launches have no endpoint. Commands use the existing registry, availability
and `App::dispatch`; selection, confirmation and file picking share the UI handlers.
Backend acknowledgments are correlated with monotonic action tickets, and accepted
commands remain pending until actions and relevant readiness predicates complete.
The endpoint reports completed/rejected/cancelled/failed/timed-out outcomes, project,
history, routing, worker, modal, picker and command-availability observations with
monotonic revisions. It excludes capability values and opaque state blobs.

The backend runs the same manual driver in the disposable launched app. The GUI
probe found that the existing Save resume path called `start_audio` directly;
test-driver selection now belongs to that shared owner and persists across restarts.
An added default session assertion verifies that Save retains a manual 44.1 kHz
engine. The callback/broker share the backend's existing silence flag.

Three added deterministic UI cases verify disabled/unknown/duplicate requests,
file-root and symlink rejection, and action-ticket error correlation. The GUI smoke
checks the actual capability boundary, Open cancellation, two loaded TestSynth
instruments, selection, Play/Stop, add-track edit, Undo/Redo, Save As/reopen, original
editor open/close, rejected path escape, failed save/open with source preservation,
normal process exit and endpoint disconnection. It captures eleven main-viewport
screenshots; original-editor visible content remains separate human acceptance.

Successful local GUI evidence:
[run report](reports/T20/20261129T215812Z-gui-ae40142d/report.json).
Earlier full GUI traces are preserved losslessly as `report.json.gz`; the
[archive index](reports/T20/gui-archive.json) records original hashes and byte sizes.
Current GUI traces deduplicate state snapshots by content hash and retain each
response revision, allowing reconstruction without repetitive multi-megabyte states.

The single entry point now accepts `--scenario gui`; `all` runs deterministic,
native and GUI scenarios. Test compilation precedes execution of the discovered
test binaries, so the execution budget does not include Cargo recompilation or
build-lock waits. A GUI environment reported unsupported yields an explicit report
and exit 77 locally; CI may continue for that case under the approved policy.
Actual GUI failures remain blocking. Cold-build timing, full capture/comp/recovery,
the remaining routing/migration workflows, all 72 coverage rows and final-revision
CI remain open. T20 is not closed.

## 2026-12-01 — Capture, project migration, routing and UI evidence

- Exercised synthetic audio, grouped takes, punch/count-in/loop modes, explicit
  comp/fade/Flatten comparisons, one-step undo and forced-process recovery.
  The native MIDI test also proved capture targeting, Merge/Replace/New Take,
  exact event timing and release velocity, history, save/reopen and rendered audio.
  The [first MIDI run](reports/T20/20261201T222020Z-8a4d2445/14-native.log) exposed
  that Undo restores the previous clips while the take allocator retains its
  high-water mark. The corrected test asserts both behaviors.
- Added fixed project containers for versions 1–8 and the v9 media package.
  Open, edit, Save As and reopen cover stable identities, historical defaults,
  opaque state, exact decoded media and source-byte preservation. The test
  rejects future and v1 bus-shaped input and preserves both the live edited
  project and an existing destination when Save As fails.
- Extended the native comparison through clip move, committed mixer pan, send
  bypass, track removal, Undo, Redo and Save As/reopen. The history test asserts
  each edit boundary and excludes drag previews and view-only changes from history.
- The routing matrix checks pre/post fader taps, bus mute, soloed-source returns,
  gain with no bus inserts, and two bus inserts with 257 samples of latency.
  A CLAP fixture's echo verifies continuing bus output after bypassing its send.
  The real worker fault fixture covers injected lateness, manual driver recovery
  and isolated worker exit with exact PCM on the surviving routes.
- The runner hashes all five bundled variants and the project/media inputs.
  Nine pre-existing egui pointer and keyboard cases are explicitly selected.
  The [historical coverage review](T20-workflow-coverage.md) accounts for all 72
  rows and records the remaining workflow gaps.
- One launched-app [run](reports/T20/20261201T223330Z-177b0e8d/report.json) timed
  out waiting for the screenshot after Stop. The app now retries within the
  same deadline and accepts only matching root-viewport replies. A deterministic
  egui test verifies retries, stale replies and a correct capture.
- All four [deliberate negative expectations](reports/T20/20261201T222717Z-negative-2e633538/report.json)
  failed as expected, with diagnostics for audio alignment, Undo state, send
  routing and legacy identity. The test sources were restored after each case.

### Verification

- `rtk proxy python3 scripts/t20_regression.py` passed 14 deterministic, two native
  and nine egui selections, followed by the launched-app smoke. The added suite
  ran in **42.44 seconds**, separately from **8.06 seconds** of cached builds and
  test compilation. The smoke saved eleven screenshots and confirmed clean child
  exit and cleanup. [Warm run](reports/T20/20261201T223720Z-32c17919/report.json)
- `rtk proxy python3 scripts/t20_regression.py --scenario gui` passed on the next
  disposable launch. [GUI rerun](reports/T20/20261201T223811Z-fb6498ae/report.json)
- The full suite also passed from an empty target directory in a temporary source
  copy. Cargo's installed dependency cache was retained and incremental compilation
  was disabled. Compilation and fixture builds took **84.38 seconds**. Execution
  took **36.97 seconds** and the smoke saved all eleven screenshots.
  [Cold run](reports/T20/cold/20261201T223831Z-32edf468/report.json)
- `rtk cargo check --locked`, `rtk cargo build --locked`,
  `rtk cargo clippy --all-targets --locked -- -D warnings`,
  `rtk cargo fmt --all --check` and `rtk proxy git diff --check` passed.
  `rtk cargo test --locked` passed 393 tests with 39 ignored across 17 suites.
  The changed CLAP effect fixture also passed Clippy with its `effect-fixture`
  feature enabled.
- `rtk proxy python3 scripts/bundle-clef.py` rebuilt `target/Clef.app`.
  `rtk proxy cmp target/debug/clef target/Clef.app/Contents/MacOS/clef` matched.
- Graphify's code refresh produced 15,269 nodes and 30,603 edges. Reports note
  partial parsing in 29 C++ files and no symbols in 71 scanned files.
  Context measurement covers 5,522 words in root AGENTS, TASKS, the T20
  specification, RTK and work-on-task guidance.

### User acceptance on the local build

- **Plugin editors:** on 2026-12-02, the user clarified that a black flash occurs
  with every plugin they tried to open. For Glass Strings, the earlier report
  placed the flash on the first opening only. The visual check remains open.
  The parameter save/reopen result was not separately reported.
- **Audio tails:** the user marked the send-bypass and Stop listening workflow OK.
- **Recording:** the user marked the physical recording workflow OK as a group.
  The MIDI modes, interface, loopback and timing checks were not reported separately.

The remaining historical workflow coverage, manual acceptance outside these results,
and CI on the task revision remain open. T20 remains In Progress.

## 2026-12-02 — Transport settings and offline instrument reopening

- The launched-app smoke exercises both Stop modes against the playhead observed
  during playback. It repeats Return to Play Start after opening the saved project.
  The deterministic session case compares the complete saved and reopened timeline
  after editing the tempo and meter map, loop locators and enable flag, click,
  count-in and Stop mode. Reopen starts at tick zero.
- The existing native TestSynth regression verifies exact captured state bytes, stable
  track identity, the Offline flag and absence of an instrument runtime after reopen.
  The app exercise uses the Mixer command path to take the second instrument offline,
  verifies editor access is disabled after reopening, and brings it online again.
  An earlier [GUI attempt](reports/T20/20261201T231652Z-7c0ee2eb/report.json) hit
  the availability gate with the Mixer closed. The final sequence opens it first.
- The GUI smoke captures Undo, Redo and reopen checkpoints. It opens and closes
  the original TestSynth editor twice, recording command outcomes and main-viewport
  screenshots. The editor flash remains an open visual check. Source inspection
  identified a candidate for the first-open symptom: eframe 0.34.3's Glow path
  skips rendering while hidden, then invokes its first-frame visibility hook before
  swapping buffers on the first visible frame. A compositor trace is needed to
  attribute the reported flash to that sequence.

### Verification

- The [full run](reports/T20/20261201T231759Z-2f6505a9/report.json) passed 15
  deterministic, three native and nine egui selections, followed by the GUI smoke.
  Execution took **39.56 seconds**, separately from **5.92 seconds** for cached
  builds and test compilation. The GUI report contains 22 screenshots and confirms
  exit code zero and private-root cleanup. Run directory timestamps are in UTC.
- `rtk cargo check --locked`, `rtk cargo build --locked`,
  `rtk cargo fmt --all --check`, `rtk cargo clippy --all-targets --locked -- -D warnings`
  and `rtk proxy git diff --check` passed. `rtk cargo test --locked` passed
  394 tests with 39 ignored across 17 suites.
- `rtk proxy python3 scripts/bundle-clef.py` rebuilt `target/Clef.app` and
  `rtk proxy cmp target/debug/clef target/Clef.app/Contents/MacOS/clef` matched.
- Graphify refreshed the code graph to 15,271 nodes and 30,615 edges. The partial
  context measurement was 5,562 words across RTK guidance, `work-on-task`, root
  `AGENTS.md`, `TASKS.md` and the T20 specification.
- The [P04 pull request](https://github.com/alearcy/Clef/pull/5) still points to its
  specification revision. CI on the T20 implementation and manual acceptance of
  plugin editor presentation remain open.

## 2026-12-09 — Transparent first reveal of plugin editors

- The user reported the flash on the first opening only and approved option B.
  `NativeWindow::present` now orders the editor window on screen at alpha 0, keeps
  repainting for three frames so eframe presents its surface and the plugin draws,
  then restores alpha 1 and focuses the window. `hide` cancels a pending reveal.
  `clef_plugin_window_set_alpha` in `native/plugin_view_mac.mm` sets the alpha of the
  eframe-owned window.
- A full `cargo build` initially failed on stale workspace artifacts compiled from a
  former `/Users/arcy/dev/clef-main` checkout (CMake source path and an outdated
  `clef-model`). `cargo clean` for the workspace packages fixed it.
- `rtk cargo build --locked`, `rtk cargo fmt --all --check`,
  `rtk cargo clippy --all-targets --locked -- -D warnings` passed. `rtk cargo test --locked`
  passed 394 tests with 39 ignored across 17 suites. `target/Clef.app` was rebuilt and
  matches `target/debug/clef`.
- Screen capture from the agent session still returns black frames, so no compositor
  recording exists yet. The user tried the rebuilt app on 2026-12-09 and accepted the
  editor presentation: no flash on the first opening.

## 2026-12-09 — Agent-driven UI checks (computer use)

- Screen capture works after the user granted Screen Recording. The agent drove
  `target/Clef.app` in the background and used full-screen control only to open egui
  popups, which background control refuses. Observations are recorded in the
  [coverage table](T20-workflow-coverage.md) for M10, M38 and M51; each keeps a user
  visual review. A full plugin scan on this machine took over a minute.

### Finding — project stays dirty after Save with a loaded instrument

- Reproduced twice in the launched app on 2026-12-09, once with a project saved to
  `Examples/T20-ui-checks.clef`. New project, add an instrument track, load Glass
  Strings VST3, then File > Save (also Save As). The package is written (the `Project`
  file is rewritten, 14179 bytes) but the title keeps "Unsaved changes" and File >
  Close Clef asks "Save changes before continuing?".
- The same sequence with an instrument track that has no plugin ends clean, as does
  an empty project. The defect therefore involves a loaded instrument runtime.
- `has_unsaved_changes` is `view.dirty || selected track name != rename buffer`
  (`crates/ui/src/app/project.rs`). The save path clears `view.dirty`
  (`crates/session/src/coordinator/mod.rs`) and `plugins.rs`/`history.rs` recompute it
  from `other_changes`, `edits.dirty()` and `runtime.editor`. The responsible term is
  not yet identified.
- This contradicts the M34 expectation of no quit prompt after a clean save, for any
  project with an instrument. No existing automated test covers it.

### Fix — attaching an instrument no longer dirties the project

- Cause: `Session::attach` (`crates/session/src/coordinator/tracks.rs`) called
  `mark_other_change` whenever a loaded instrument was attached to the engine. Save
  stops audio and restarts it, so every Save re-attached the instrument and made the
  project dirty again. Attaching is not a project edit. `attach` still sets
  `touched`, which drives state-loss detection.
- Regression: `saving_a_project_with_a_loaded_instrument_leaves_it_clean` in
  `crates/session/src/regression/save_tests.rs` (native, ignored) adds an instrument
  track with the latency fixture, starts the engine, saves and asserts the session is
  clean and stays clean. It failed before the change ("dirty immediately after Save")
  and passes after it.
- `rtk cargo fmt --all --check`, `rtk cargo clippy --all-targets --locked -- -D warnings`
  and `rtk cargo test --locked` passed (394 passed, 40 ignored). The native ignored
  suite run single-threaded had 5 failures before the change (including the new test)
  and 4 after; those 4 depend on audio devices and are not touched by this change.
  Their individual names were not compared.
- Launched app: `Examples/T20-ui-checks.clef` (Glass Strings) opens clean, stays clean
  after File > Save, and File > Close Clef quits without a prompt.

## 2026-12-09 — Agent-driven UI checks, second group

- Observed with computer use on `target/Clef.app`. Scratch copies of `rec.clef` and the
  T35 template were opened; Examples/T20-ui-checks.clef was edited and discarded, not saved.
  Background control could not type into egui text fields, so full-screen control was used
  for the Open Project path field and the arrangement and piano roll steps.
- **M21/M22**: releasing a new loop range left no artifact; Stop stayed dim after Loop and
  Metronome toggles.
- **M40**: the Output menu lists Master and New Bus…; Solo shows lit in the track header,
  inspector strip and mixer strip together.
- **M45**: a Bus 1 send was added and its knob dragged, then Mute toggled. The two inputs
  were sequential; synthetic input cannot overlap them, so the concurrent case stays manual.
- **M19**: in Edit History the slider drag selected Create Clip (one clip) and returned to
  Duplicate (two clips). Clicking the list entries does nothing; selection is by slider only.
- **M20**: Split at Playhead on a clip with no notes splits at once. With a note across the
  cut a confirmation appears; Escape leaves the project unchanged and Split Notes splits the
  clip and truncates the note. Audio clips are not editable by these commands.
- **M29**: in the T35 copy, "Glass Offline B" stays Offline on selection and loads after
  the slot menu's Bring Instrument Online. The other two tracks opened Ready. Listening and
  the remaining tracks stay manual.
- **M11**: Fit Arrangement to Width and horizontal scroll behaved on two projects.
- **M48/M49**: `t18_gallery` renders were reviewed from a scratch directory (menu bar,
  mute/solo states). The gallery is a separate example binary, not a page of the app.
- The user confirmed the visual checks on 2026-12-09: M11, M19, M20, M21, M22, M40, M48 and M49 are
  Complete. M29 (listening) and M45 (true concurrency) keep their manual remainder.

## 2026-12-09 — Agent-driven UI checks, third group

- Observed with computer use on `target/Clef.app` (bundle `com.arcidiaco.clef`; the bundle
  `com.arcidiaco.clef.juce` is the legacy JUCE build and was launched by mistake once, not used).
  The startup recovery prompt for another project's unsaved copy was answered Later, untouched.
- **M69**: scratch project `rec` (four audio take lanes). Dragging the Take 1 lane seam up
  by about 35 points left every lane at the 48-point minimum with its S button, gain slider
  and caption fully inside the lane. Visual confirmation by the user is pending.
- M60 (four-minute media) and M70 (tooltip, sweep bar, rename, record-mode menus) were not run.

## 2026-12-09 — Agent-driven UI checks, M70

- Observed with computer use (full-screen control, needed for hover, menus and animation) on
  `target/Clef.app` with scratch project `rec`. The `rec` project was not saved.
- **Tooltip**: hovering Play showed the themed tooltip "Play (L)".
- **Record-mode menus**: MIDI REC and AUDIO REC chips read "MIDI REC Merge ▾" / "AUDIO REC New take ▾";
  each opens a menu of three entries ("… Record Mode: Merge / Replace / New take") with a tick on
  the current one; choosing an entry updated the chip.
- **Take-lane rename**: double-click on a take name opens the field; typing and Return commit
  ("Chorus" shown in the lane). Observation: the first attempt, typing straight after the
  double-click with `cmd+a` and no wait, left the name unchanged; later attempts with a one-second
  wait worked. Probably focus timing of the automation, not confirmed as an app defect.
- **Sweep bar**: New Tracks dialog during plugin scan; the accent highlight moved across the track
  between frames 0.4 s apart. Rate and 30 % width were not measured.
- Visual confirmation by the user is pending.

## 2026-12-09 — Agent-driven UI checks, M60

- Observed with computer use (full-screen control, needed to type the path) on `target/Clef.app`
  with scratch project `rec`, which was not saved. Media: a generated 44.1 kHz stereo 16-bit
  four-minute sine WAV (42 MB) outside the repository.
- Track > Import Audio imported it with a progress dialog (about 25 s) and placed the part on the
  selected Comp track. Fit Arrangement to Width showed the whole part, from bar 1 to the right edge
  of the timeline at about 3:50, with the waveform drawn across the full width. Scrolling right
  afterwards moved to empty space past the part end.
- Not checked: Fit Width on a part longer than the arrangement end margin, and import time on
  other media. Visual confirmation by the user is pending.

## 2026-12-09 — User confirmation of M60, M69, M70 and M72

- The user checked, in `target/Clef.app`, every step of the agreed table and reported all
  as passing: M60 (four-minute import, Fit Width, scroll to the end), M69 (minimum lane
  height contains S, gain and caption), M70 (Play tooltip, MIDI/AUDIO REC mode menus,
  take-lane rename, New Tracks sweep bar) and M72 (TestSynth editor opens from the Track
  menu with visible content). The four rows are Complete in the coverage table.
- The user also reported that listening checks with the Audient interface and hardware
  MIDI passed. Asked to itemize, the user confirmed all eight proposed groups: physical
  MIDI instruments (M01–M03, M06, M07, M15, M17), MIDI record modes (M17, M62, M67), Audient
  recording (M52–M55, M67), Audient startup/preferences/fallback/buffer (M39, M46), mix
  listening (M24, M26, M32, M35, M41–M43, M47), audio take listening (M61, M63–M66), sound
  after reopen/offline/bypass (M04, M05, M09, M27, M29, M30, M37) and split-device drift
  (M56). Rows whose only open dimension was that manual remainder are Complete; M29, M30,
  M56, M63 and M66 keep their automation gap open.
- The user then ran the last eight manual checks (M08, M18, M25, M34, M36, M44, M45, M50)
  and reported all passing with no defects. Three improvement requests were raised and
  filed as draft tasks: T51 (open the editor when a plugin is added), T52 (drag handles and
  pointer cursors) and T53 (per-track MIDI input, default Any). Coverage: 59 complete,
  13 rows with an open automation gap only.

## 2026-12-09 — Reconciliation with `main` and the last workflow tests

- `main` had gained a second T20 implementation (`crates/regress`, milestones M1–M4) made on
  another PC, plus T52 and T53. The user decided that only T52 and T53 come from `main`; this
  branch's harness, the control endpoint, the coverage accounting and its product fixes win.
  CI changes on `main` are not taken.
- Ported onto this branch: T52 (one record pass, one undo step), T53 (several armed MIDI
  tracks, per-track input route, `Track.midi_input`, project version 10, the engine clock and
  routing split, the MIDI router) with its UI, gallery snapshots and docs. The T52 timing
  test was rewritten on this branch's `Harness`; the T53 `regress` scenario was not ported
  (its session tests `tests/multi_midi.rs` were). `crates/regress` and the other `main` T20
  files are not part of this branch.
- New workflow tests (all passing): media import/relink (M57, M58), takes and comping (M28,
  M63, M66), loop/tempo/fader/long take (M13, M14, M33, M56), offline template and bypass
  (M29, M30) and egui locator, take preview and recovered waveform (M13, M59, M68).
  They are registered in `scripts/t20_regression.py`.
- Coverage: 69 of 72 rows complete. M14 (Tempo Map dialog), M28 (rendered MIDI comp) and M56
  (real clock drift) keep their stated gap.
- Defect found by T20: Open keeps the previous document's Solo Take (task T57, ignored
  reproduction `take_tests::opening_a_project_does_not_inherit_a_solo_take_from_the_previous_document`).
  Take to New Track does not carry the take gain; the user chose to remove take gain
  (task T58).

## 2026-12-09 — Closure

- macOS CI on PR #16 passed both jobs (`checks`, `fixtures`) on revision `60bc1df`; the
  closing commit only changes specifications, the task index and evidence.
- All manual checks required by the specification passed (historical checks and the twelve T53
  GUI checks). Coverage is 69 of 72 workflows; M14 (Tempo Map dialog), M28 (rendered MIDI
  comp) and M56 (real clock drift) keep their stated gaps.
- Runnable app: `target/Clef.app`, rebuilt from this branch.

