#!/usr/bin/env bash
# T20: build Clef, the regression harness and the pinned fixture plugins, then run the
# selected (or all) scenarios. Arguments go to `clef-regress run`, for example:
#   scripts/t20_regress.sh --scenario multitrack-render --report-dir /tmp/t20
# Without --report-dir the run writes a new directory under docs/evidence/reports/T20/.
# Exit status: 0 passed, 1 a scenario failed, 2 the run could not start.
set -euo pipefail
cd "$(dirname "$0")/.."
test "$(uname -s)" = Darwin || { echo "T20 fixtures are built for macOS" >&2; exit 2; }

cargo build --locked -p clef -p clef-regress
# TestSynth (VST3 instrument).
cargo build --locked -p vst3-host-testplug
CARGO_TARGET_DIR="$PWD/target" PROFILE=debug bash vendor/rust-vst3-host/scripts/bundle-test-plugin.sh
# T02 impulse instruments and T12 insert effects.
cargo build --locked -p vst3-host-testplug --features clef-latency-fixture --target-dir target/latency-vst3
cargo build --locked -p clef-clap-latency-fixture
python3 scripts/t02_bundle_latency_fixtures.py
cargo build --locked -p vst3-host-testplug --features clef-insert-fixture --target-dir target/t12-vst3-fixture
cargo build --locked -p clef-clap-latency-fixture --features effect-fixture --target-dir target/t12-clap-fixture
python3 scripts/t12_bundle_insert_fixtures.py
# T20 M2 variants: steady, fixed-latency, late-block and fault fixtures.
python3 scripts/t20_build_fixtures.py

exec target/debug/clef-regress run "$@"
