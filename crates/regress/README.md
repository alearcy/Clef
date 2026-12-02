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
```

The script builds `clef`, `clef-regress`, TestSynth and the T02/T12 fixture plugins, then
runs `clef-regress run` with the given arguments. The exit status is 0 when every variant
passed, 1 when a variant failed and 2 when the run could not start (missing fixture,
missing `clef` binary, unusable report directory).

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

## Classification

`NativeFixture` scenarios load fixture plugins into isolated worker processes. They need
local Unix sockets and, on macOS, a WindowServer session, but no audio or MIDI device.

## Adding or changing a reference

1. Run the scenario and inspect the candidate `*.actual.wav` and the report.
2. Explain the expected content: onset, levels and routing. For a change, explain the
   cause of the difference.
3. Copy the candidate into `fixtures/t20/references/<scenario>/` in a reviewed change and
   update `fixtures/t20/references/README.md`, including its SHA-256.
