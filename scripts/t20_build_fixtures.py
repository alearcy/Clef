"""Build and bundle the T20 M2 CLAP fixture variants on macOS; no installed plugins change.

Each variant is a build of `fixtures/clap-latency` with its own feature set and plugin ID.
They share one target directory, so only the fixture crate recompiles between variants.
"""
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys

assert sys.platform == "darwin"
TARGET = Path("target/t20-fixtures")
LIBRARY = TARGET / "debug" / "libclef_clap_latency_fixture.dylib"
VARIANTS = [
    ("ClefSteadyCLAP", "steady-fixture"),
    ("ClefSteadyInsertCLAP", "effect-fixture,steady-fixture"),
    ("ClefFixedLatencyInsertCLAP", "effect-fixture,fixed-latency-fixture"),
    ("ClefLateInsertCLAP", "effect-fixture,late-block-fixture"),
    ("ClefFaultCLAP", "fault-fixture"),
    ("ClefFaultInsertCLAP", "effect-fixture,fault-fixture"),
]

for name, features in VARIANTS:
    subprocess.run(
        ["cargo", "build", "--locked", "-p", "clef-clap-latency-fixture",
         "--features", features, "--target-dir", str(TARGET)],
        check=True,
    )
    bundle = Path("validation-output/fixtures") / f"{name}.clap"
    executable = bundle / "Contents/MacOS" / name
    executable.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(LIBRARY, executable)
    with (bundle / "Contents/Info.plist").open("wb") as output:
        plistlib.dump(dict(CFBundleExecutable=name, CFBundleIdentifier=f"dev.clef.{name}",
                          CFBundleName=name, CFBundlePackageType="BNDL", CFBundleVersion="1"),
                      output)
    assert executable.read_bytes() == LIBRARY.read_bytes()
    print(bundle)
