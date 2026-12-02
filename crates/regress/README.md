# clef-regress

The T20 deterministic application regression harness. It launches isolated test instances
of the real session (`Session::test_instance`). The engine runs on its manual driver instead
of an audio device. The harness builds projects through session actions, renders audio at
explicit sample positions and compares it with approved references in
`fixtures/t20/references/`. See the [T20 specification](../../docs/specs/T20-regression-harness.md).

## Run

```sh
scripts/t20_regress.sh                                 # build everything, run all scenarios
scripts/t20_regress.sh --scenario multitrack-render    # one scenario
scripts/t20_regress.sh --report-dir "$RUNNER_TEMP/t20" # CI: report outside the repository
target/debug/clef-regress list                         # scenarios and their classification
target/debug/clef-regress legacy-inputs DIR            # M3 generator inputs (see below)
```

The script builds `clef`, `clef-regress`, TestSynth, the T02/T12 fixture plugins and the
T20 variants of the CLAP fixture (`scripts/t20_build_fixtures.py`: steady instrument and
effect, fixed 257-sample latency, one late block, worker termination), then runs
`clef-regress run` with the given arguments. The exit status is 0 when every variant
passed, 1 when a variant failed and 2 when the run could not start (missing fixture,
missing `clef` binary, unusable report directory).

`clef-regress legacy-inputs DIR` writes the inputs of the legacy fixture generator
(`scripts/t20_legacy_fixtures.py`): the opaque states of the fixture plugins it uses, saved
through the session, their scanned records, and the synthetic media of the version 9
package. Only the generator needs it; see `fixtures/t20/legacy/README.md`.

Set `CLEF_T20_KEEP=1` to keep the temporary instance roots for inspection. `CLEF_ROOT`
overrides the repository root that fixtures and references are read from.

## Reports

Each run creates a new directory, `<UTC time>-<revision>-<pid>`. By default it is created
under `docs/evidence/reports/T20/`; an existing directory is never reused. It contains:

- `run.json`: revision and whether the tree was modified, platform, toolchain, fixture
  identities (scanned ID, name, format, SHA-256 of the bundle executable), the selected
  scenarios, the pass/fail summary and the wall-clock time of the scenarios.
- `<scenario>/scenario.json`: for each variant, the rate, buffer, partition, seed and frames,
  the action trace with outcomes, the resulting project state (without plugin state blobs)
  and the comparison. A comparison records rate, frame count, onset and tail on both sides,
  the number of differing samples, the peak difference, and the first mismatch with its
  neighbouring frames.
- `<scenario>/<variant>.actual.wav`, written only when a reference is missing or differs.
- `<scenario>/<variant>-<stage>.{expected,actual}.wav`, written only when a relational
  oracle fails (for example undo against the baseline render), and
  `worker-faults/<variant>-twin-<label>.wav` when a check against a fault-free twin fails.

## Scenarios

| Scenario | Proves |
| --- | --- |
| `multitrack-render` | Whole-session render: two instruments, media, track/bus/Master inserts, an output assignment and a send |
| `history-reopen` | Four undoable content edits; undo equals the baseline audio, redo and reopen equal the edited reference; previews and view changes add no history |
| `routing` | Pre/post sends, bus gain without inserts, a PDC-aligned fixed-latency bus chain, and fader, mute, solo and send-disable changes at exact frames |
| `worker-faults` | Instrument and bus effect worker termination and one injected late block, each compared with a fault-free twin |
| `migration` | Legacy fixtures v1–v9 (`fixtures/t20/legacy/`) opened verbatim and staged: identity, opaque state and defaults, one edit, Save As a new package, reopen, unchanged sources; v2, v4 and v9 render against references; `in-place` converts a single file to a package on its own path |
| `migration-failures` | Nine invalid inputs (including the rejected bus-shaped v1) and three failed saves (read-only folder, existing destination, missing parent) leave the session and the disk unchanged |

Scenarios that check state only have no reference: their variants pass when every check
passes, and the report records the checked state.

Mid-render changes use `Instance::render_with` cues: the action is built and applied between
two callbacks at an exact render frame, after the driver has settled, and a callback that
would span the cue is split there.

## Classification

`NativeFixture` scenarios load fixture plugins into isolated worker processes. They need
local Unix sockets and, on macOS, a WindowServer session, but no audio or MIDI device.
`Deterministic` scenarios load no plugin and render nothing: they use session actions and
files in the instance's private root only.

## Adding or changing a reference

1. Run the scenario and inspect the candidate `*.actual.wav` and the report.
2. Explain the expected content: onset, levels and routing. For a change, explain the
   cause of the difference.
3. Copy the candidate into `fixtures/t20/references/<scenario>/` in a reviewed change and
   update `fixtures/t20/references/README.md`, including its SHA-256.
