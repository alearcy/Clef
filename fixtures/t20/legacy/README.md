# T20 Legacy Project Fixtures

Versioned projects of every Clef project format, for the T20 M3 `migration` and
`migration-failures` scenarios (`crates/regress`). See the
[T20 specification](../../../docs/specs/T20-regression-harness.md), M3 requirements.

`manifest.json` is the authority: for each fixture it records the format version, the
source, whether the current decoder must accept it, the SHA-256 of every file and the
identity the harness expects after opening it (track order, IDs and names, plugin IDs,
opaque state length and SHA-256, inserts and the next identity). The harness checks every
fixture against its hashes before use and fails on a mismatch. It never writes here.

## Provenance

Generated on 2026-12-02 by `scripts/t20_legacy_fixtures.py` from the T20 M3 working tree
based on `47c4e01`, macOS 26.2 arm64. The script checks out the last revision that wrote each
version in a temporary git worktree and runs `scripts/t20_legacy/writer.rs` there, so the
historical validation and writer produce the file.

| Fixture | Version | Source | Contents |
| --- | --- | --- | --- |
| `v1.clef` | 1 | hand-built: no revision in the repository wrote version 1 | One TestSynth track with its opaque state, legacy audio settings |
| `v1-empty.clef` | 1 | hand-built | No track |
| `v1-bus-shaped.clef` | 1 | hand-built from `v1` | A `kind` field in the track: must be rejected |
| `v2.clef` | 2 | `64104c0` | Keys (steady CLAP impulse instrument, fader −6 dB, pan +20) and Synth (TestSynth) with MIDI clips; arrangement mode Replace; Master −2 dB; device settings |
| `v2-bus-shaped.clef` | 2 | hand-built from `v2` | A bus track and a send, fields version 4 introduced: accepted |
| `v3.clef` | 3 | `cf909d1` | A bypassed steady insert on Keys, a fixed-latency Master insert, take lanes, record modes |
| `v4.clef` | 4 | `ca03e4d` | Keys output to Bus A (steady insert), pre-fader send from Synth and post-fader send from Keys to Bus B (fixed-latency insert) |
| `v5.clef` | 5 | `e4e9719` | No plugin: an instrument track and a muted bus, audio settings override |
| `v6.clef` | 6 | `7d3e92e` | The v5 tracks without the override, with a custom colour, a default hue retired by T18, arrangement and piano-roll views |
| `v7.clef` | 7 | hand-built from `v8`: no revision wrote version 7 | Project format (16-bit, SMPTE at 24 fps) without the second ruler |
| `v8.clef` | 8 | `bed495a` | As v7 with the second ruler in samples |
| `v9.clef/` | 9 | `92ebd99` | Package: Keys, a stereo audio track with a part of `Audio/Synthetic.wav` (seed `0x74200003`, 1/4 s at 44.1 kHz), a bus, 32-bit float format |

Plugin paths are the placeholder `/clef-t20-fixture/<bundle>`. The harness opens each fixture
as it is (its plugins are then missing), then a staged copy whose container it re-encodes
with the current fixture bundle paths. Opaque plugin states were saved through the session
from the pinned fixture builds (`clef-regress legacy-inputs`), so the plugins accept them.
The package holds no `Peaks/` folder, because git keeps no empty folder.

## Changing a fixture

Fixtures are not regenerated to make a failure disappear. To change one, explain why in a
reviewed change: remove this folder, build Clef, the harness and the fixtures
(`scripts/t20_regress.sh` does), run `python3 scripts/t20_legacy_fixtures.py`, restore this
README and update it. The generator refuses to write over an existing folder. The historical
revisions build with the current stable toolchain and their own `Cargo.lock`.
