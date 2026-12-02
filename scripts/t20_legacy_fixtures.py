#!/usr/bin/env python3
"""T20 M3: write the versioned legacy project fixtures in fixtures/t20/legacy/.

One-shot generator, not part of CI. For each project format version it checks out the last
revision that wrote that version in a temporary git worktree, copies
scripts/t20_legacy/writer.rs into that revision's model crate and runs it, so the project is
validated and written by the historical code. Version 1 (no writer in the repository's
history), version 7 (no revision wrote it) and the bus-shaped variants are built by hand from
the historical schema. The manifest records each fixture's source, file hashes and the
identity the harness expects after opening it.

Inputs (plugin states from the pinned fixture builds, the synthetic media) come from
`clef-regress legacy-inputs`; build Clef, the harness and the fixtures first
(scripts/t20_regress.sh does). Usage:

    python3 scripts/t20_legacy_fixtures.py [--work DIR]

The output folder must not exist yet: approved fixtures are never overwritten in place.
"""
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "fixtures/t20/legacy"
WRITER = ROOT / "scripts/t20_legacy/writer.rs"
PLACEHOLDER = "/clef-t20-fixture/"
QUARTER = 960
MAGIC_V1 = b"CLEFPRJ1"

# The last revision that wrote each version (T20 M3 requirements).
REVISIONS = {
    2: "64104c0",
    3: "cf909d1",
    4: "ca03e4d",
    5: "e4e9719",
    6: "7d3e92e",
    8: "bed495a",
    9: "92ebd99",
}

INSERTS = """    let insert_states = states("insert_states")?;
    for insert in project
        .tracks
        .iter_mut()
        .flat_map(|track| track.inserts.iter_mut())
        .chain(project.master_inserts.iter_mut())
    {
        if let Some(state) = insert_states.get(&insert.id) {
            insert.state = state.clone().into();
        }
    }"""
SAVE_FILE = "    project.save(Path::new(output), false)?;"
SAVE_PACKAGE = "    project.save_package(Path::new(output), false, None)?;"

LEGACY_AUDIO = {
    "device": "Legacy Device",
    "pair": [0, 1],
    "midi": "Legacy MIDI",
    "rate": 48000,
    "buffer": 256,
}
OVERRIDE_AUDIO = {
    "device": "Studio Interface",
    "pair": [2, 3],
    "midi": "Legacy MIDI",
    "rate": 48000,
    "buffer": 256,
}


def run(*args, cwd=None, env=None):
    print("+", " ".join(str(a) for a in args), flush=True)
    subprocess.run([str(a) for a in args], cwd=cwd, env=env, check=True)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


class Inputs:
    def __init__(self, directory):
        self.directory = directory
        self.records = json.loads((directory / "plugins.json").read_text())

    def plugin(self, fixture):
        record = self.records[fixture]
        return {
            "path": PLACEHOLDER + record["bundle"],
            "id": record["id"],
            "name": record["name"],
            "format": record["format"],
        }

    def state_file(self, fixture):
        return str(self.directory / "states" / f"{fixture}.state")

    def state(self, fixture):
        return (self.directory / "states" / f"{fixture}.state").read_bytes()


def note(tick, end, key, velocity=100):
    return {
        "tick": tick,
        "order": 0,
        "message": {
            "Note": {
                "channel": 0,
                "key": key,
                "velocity": velocity,
                "end": end,
                "release": 0,
                "release_order": 0,
            }
        },
    }


def clip(take, events, end=4 * QUARTER):
    return {
        "start": 0,
        "end": end,
        "takes": [{"id": take, "events": events}],
        "sections": [{"start": 0, "end": end, "take": take}],
    }


def mix(fader=0, pan=0, mute=False):
    return {
        "level": {"fader": fader, "pan": pan},
        "trim": 0,
        "width": 100,
        "mute": mute,
        "solo": False,
    }


KEYS_NOTES = [note(0, 100, 60), note(240, 340, 62), note(480, 580, 64)]
SYNTH_NOTES = [note(120, 600, 57, 90), note(120, 600, 64, 70)]


class Spec:
    """A fixture written by a historical revision."""

    def __init__(self, name, version, project, tracks=None, inserts=None, package=False):
        self.name = name
        self.version = version
        self.project = project
        self.tracks = tracks or {}
        self.inserts = inserts or {}
        self.package = package


def specs(inputs):
    p = inputs.plugin
    v2 = Spec(
        "v2",
        2,
        {
            "version": 2,
            "next_id": 3,
            "audio": LEGACY_AUDIO,
            "tracks": [
                {"id": 1, "name": "Keys", "plugin": p("SteadyClap"), "mix": mix(-60, 20)},
                {"id": 2, "name": "Synth", "plugin": p("TestSynth")},
            ],
            "midi": {
                "mode": "Replace",
                "tracks": {"1": [clip(1, KEYS_NOTES)], "2": [clip(2, SYNTH_NOTES)]},
                "next_take": 3,
            },
            "master": {"fader": -20, "pan": 0},
        },
        tracks={1: "SteadyClap", 2: "TestSynth"},
    )
    v3 = Spec(
        "v3",
        3,
        {
            "version": 3,
            "next_id": 5,
            "audio": LEGACY_AUDIO,
            "record_mode": "Replace",
            "tracks": [
                {
                    "id": 1,
                    "name": "Keys",
                    "plugin": p("SteadyClap"),
                    "record_mode": "NewTake",
                    "take_lanes": {"visible": True, "lanes": [{"name": "Lead take"}]},
                    "inserts": [
                        {"id": 3, "plugin": p("SteadyInsertClap"), "bypassed": True}
                    ],
                },
                {"id": 2, "name": "Sketch", "plugin": None, "instrument_offline": False},
            ],
            "master_inserts": [{"id": 4, "plugin": p("FixedLatencyInsertClap")}],
            "midi": {
                "mode": "Merge",
                "tracks": {"1": [clip(1, KEYS_NOTES)]},
                "next_take": 2,
            },
        },
        tracks={1: "SteadyClap"},
        inserts={3: "SteadyInsertClap", 4: "FixedLatencyInsertClap"},
    )
    v4 = Spec(
        "v4",
        4,
        {
            "version": 4,
            "next_id": 9,
            "audio": LEGACY_AUDIO,
            "tracks": [
                {
                    "id": 1,
                    "name": "Keys",
                    "plugin": p("SteadyClap"),
                    "output": 3,
                    "sends": [{"id": 8, "target": 4, "level": -120, "pre": False}],
                },
                {
                    "id": 2,
                    "name": "Synth",
                    "plugin": p("TestSynth"),
                    "sends": [{"id": 5, "target": 4, "level": -60, "pre": True}],
                    "mix": mix(-30),
                },
                {
                    "id": 3,
                    "name": "Bus A",
                    "plugin": None,
                    "kind": "Bus",
                    "inserts": [{"id": 6, "plugin": p("SteadyInsertClap")}],
                },
                {
                    "id": 4,
                    "name": "Bus B",
                    "plugin": None,
                    "kind": "Bus",
                    "inserts": [{"id": 7, "plugin": p("FixedLatencyInsertClap")}],
                    "mix": mix(-20),
                },
            ],
            "midi": {
                "mode": "Merge",
                "tracks": {"1": [clip(1, KEYS_NOTES)], "2": [clip(2, SYNTH_NOTES)]},
                "next_take": 3,
            },
        },
        tracks={1: "SteadyClap", 2: "TestSynth"},
        inserts={6: "SteadyInsertClap", 7: "FixedLatencyInsertClap"},
    )
    plugin_free = {
        "next_id": 3,
        "tracks": [
            {"id": 1, "name": "Sketch", "plugin": None, "mix": mix(-40, -30)},
            {"id": 2, "name": "Group", "plugin": None, "kind": "Bus", "mix": mix(0, 0, True)},
        ],
        "midi": {"mode": "Merge", "tracks": {"1": [clip(1, KEYS_NOTES)]}, "next_take": 2},
    }
    v5 = Spec("v5", 5, {"version": 5, "audio": OVERRIDE_AUDIO, **plugin_free})
    v6_project = {
        "version": 6,
        **plugin_free,
        "arrangement_view": {
            "snap": "Bar",
            "offset": QUARTER,
            "zoom_milli": 96000,
            "track_height": 96,
        },
        "piano_roll_view": {"zoom_milli": 120000, "row_height": 16},
    }
    v6_project["tracks"] = [
        {**plugin_free["tracks"][0], "colour": [200, 40, 40]},
        # A default hue that T18 later retired: it must load as its replacement.
        {**plugin_free["tracks"][1], "colour": [0x2E, 0x7D, 0x6E]},
    ]
    v6 = Spec("v6", 6, v6_project)
    v8 = Spec(
        "v8",
        8,
        {
            **v6_project,
            "version": 8,
            "format": {
                "bits": "Int16",
                "counter": "Smpte",
                "smpte_fps": 24,
                "second_ruler": "Samples",
            },
        },
    )
    media_frames = 44100 // 4
    v9 = Spec(
        "v9",
        9,
        {
            "version": 9,
            "next_id": 6,
            "tracks": [
                {"id": 1, "name": "Keys", "plugin": p("SteadyClap")},
                {
                    "id": 2,
                    "name": "Media",
                    "plugin": None,
                    "kind": {"Audio": {"format": "Stereo", "monitor": "Off"}},
                    "mix": mix(-35),
                },
                {"id": 3, "name": "Bus", "plugin": None, "kind": "Bus"},
            ],
            "midi": {"mode": "Merge", "tracks": {"1": [clip(1, KEYS_NOTES)]}, "next_take": 2},
            "format": {"bits": "Float32", "counter": "Time", "smpte_fps": 25},
            "audio_parts": {
                "media": [
                    {
                        "id": 4,
                        "file": "Synthetic.wav",
                        "channels": 2,
                        "rate": 44100,
                        "frames": media_frames,
                    }
                ],
                "tracks": {
                    "2": [
                        {
                            "id": 5,
                            "media": 4,
                            "start": QUARTER // 2,
                            "frames": media_frames,
                            "name": "Synthetic",
                        }
                    ]
                },
            },
        },
        tracks={1: "SteadyClap"},
        package=True,
    )
    return [v2, v3, v4, v5, v6, v8, v9]


def write_with_revision(spec, inputs, work, target):
    revision = REVISIONS[spec.version]
    tree = work / f"worktree-v{spec.version}"
    run("git", "-C", ROOT, "worktree", "add", "--detach", tree, revision)
    try:
        writer = WRITER.read_text()
        writer = writer.replace("    // @INSERTS", INSERTS if spec.version >= 3 else "")
        writer = writer.replace(
            "    // @SAVE", SAVE_PACKAGE if spec.package else SAVE_FILE
        )
        examples = tree / "crates/model/examples"
        examples.mkdir(exist_ok=True)
        (examples / "t20_legacy.rs").write_text(writer)
        description = {
            "project": spec.project,
            "track_states": {str(k): inputs.state_file(v) for k, v in spec.tracks.items()},
            "insert_states": {str(k): inputs.state_file(v) for k, v in spec.inserts.items()},
        }
        description_path = work / f"{spec.name}.json"
        description_path.write_text(json.dumps(description, indent=2))
        output = work / "out" / (spec.name + ".clef")
        env = dict(**__import__("os").environ, CARGO_TARGET_DIR=str(target))
        run(
            "cargo", "run", "--locked", "-q", "-p", "clef-model", "--example", "t20_legacy",
            "--", description_path, output,
            cwd=tree, env=env,
        )
        if spec.package:
            shutil.copy(inputs.directory / "Synthetic.wav", output / "Audio" / "Synthetic.wav")
            # Git keeps no empty folder (the rebuildable Peaks cache), so the checked-in
            # package must not depend on one.
            for folder in sorted(output.rglob("*"), reverse=True):
                if folder.is_dir() and not any(folder.iterdir()):
                    folder.rmdir()
        return output
    finally:
        run("git", "-C", ROOT, "worktree", "remove", "--force", tree)


def container(magic, metadata, state):
    return magic + struct.pack("<II", len(metadata), len(state)) + metadata + state


def parse(data):
    length, total = struct.unpack("<II", data[8:16])
    return data[:8], data[16 : 16 + length], data[16 + length :]


def hand_built(inputs, written, work):
    """v1, v1-empty, v1-bus-shaped, v7 and v2-bus-shaped, built from the historical schema."""
    out = work / "out"
    v1_track = {"name": "Legacy Piano", "plugin": inputs.plugin("TestSynth")}
    state = inputs.state("TestSynth")

    def v1(track, payload):
        metadata = json.dumps(
            {"version": 1, "track": track, "audio": LEGACY_AUDIO}, separators=(",", ":")
        ).encode()
        return container(MAGIC_V1, metadata, payload)

    (out / "v1.clef").write_bytes(v1(v1_track, state))
    (out / "v1-empty.clef").write_bytes(v1(None, b""))
    (out / "v1-bus-shaped.clef").write_bytes(v1({**v1_track, "kind": "Bus"}, state))

    # v7: the v8 file of bed495a with version 7 and without the version 8 second ruler.
    magic, metadata, payload = parse(written["v8"].read_bytes())
    meta = json.loads(metadata)
    meta["version"] = 7
    meta["format"].pop("second_ruler")
    (out / "v7.clef").write_bytes(
        container(magic, json.dumps(meta, separators=(",", ":")).encode(), payload)
    )

    # v2-bus-shaped: the v2 file of 64104c0 with a bus track and a send, fields that only
    # version 4 introduced.
    magic, metadata, payload = parse(written["v2"].read_bytes())
    meta = json.loads(metadata)
    meta["tracks"][0]["sends"] = [{"id": 4, "target": 3, "level": -60}]
    meta["tracks"].append({"id": 3, "name": "Legacy Bus", "plugin": None, "kind": "Bus"})
    meta["next_id"] = 5
    meta["state_lengths"].append(0)
    (out / "v2-bus-shaped.clef").write_bytes(
        container(magic, json.dumps(meta, separators=(",", ":")).encode(), payload)
    )


def identity(inputs, tracks, master, track_states, insert_states):
    def state(fixture):
        data = inputs.state(fixture) if fixture else b""
        return {"length": len(data), "sha256": sha256(data)}

    def insert(entry):
        return {
            "id": entry["id"],
            "plugin": entry["plugin"]["id"],
            "state": state(insert_states.get(entry["id"])),
        }

    return (
        [
            {
                "id": t["id"],
                "name": t["name"],
                "plugin": t["plugin"]["id"] if t.get("plugin") else None,
                "state": state(track_states.get(t["id"])),
                "inserts": [insert(i) for i in t.get("inserts", [])],
            }
            for t in tracks
        ],
        [insert(i) for i in master],
    )


def manifest(inputs, all_specs):
    by_name = {s.name: s for s in all_specs}
    v1_track = {"id": 1, "name": "Legacy Piano", "plugin": inputs.plugin("TestSynth")}
    entries = []

    def add(name, version, source, accepted, tracks, master, next_id, track_states, insert_states):
        path = name + ".clef"
        files = {}
        target = OUTPUT / path
        for file in sorted([target] if target.is_file() else target.rglob("*")):
            if file.is_file():
                files[str(file.relative_to(OUTPUT))] = sha256(file.read_bytes())
        ids = identity(inputs, tracks, master, track_states, insert_states)
        entries.append(
            {
                "name": name,
                "path": path,
                "version": version,
                "source": source,
                "accepted": accepted,
                "files": files,
                "tracks": ids[0] if accepted else [],
                "master_inserts": ids[1] if accepted else [],
                "next_id": next_id if accepted else 0,
            }
        )

    add("v1", 1, "hand-built (version 1 schema)", True, [v1_track], [], 2, {1: "TestSynth"}, {})
    add("v1-empty", 1, "hand-built (version 1 schema)", True, [], [], 1, {}, {})
    add("v1-bus-shaped", 1, "hand-built from v1", False, [], [], 0, {}, {})
    for name in ["v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9"]:
        spec = by_name.get(name)
        source_spec = spec or by_name["v8"]
        project = source_spec.project
        if spec:
            source = REVISIONS[spec.version]
        else:
            source = "hand-built from v8 (bed495a): version 7, no second ruler"
        add(
            name,
            int(name[1:]),
            source,
            True,
            project["tracks"],
            project.get("master_inserts", []),
            project["next_id"],
            source_spec.tracks,
            source_spec.inserts,
        )
    v2 = by_name["v2"]
    bus_tracks = [
        {**v2.project["tracks"][0]},
        v2.project["tracks"][1],
        {"id": 3, "name": "Legacy Bus", "plugin": None},
    ]
    add("v2-bus-shaped", 2, "hand-built from v2 (64104c0)", True, bus_tracks, [], 5, v2.tracks, {})
    return {"placeholder": PLACEHOLDER, "fixtures": entries}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--work", type=Path, help="scratch folder (default: a new temporary one)")
    args = parser.parse_args()
    if OUTPUT.exists():
        sys.exit(f"{OUTPUT} exists; remove it in a reviewed change before regenerating")
    work = args.work or Path(tempfile.mkdtemp(prefix="clef-t20-legacy-"))
    work.mkdir(parents=True, exist_ok=True)
    (work / "out").mkdir(exist_ok=True)
    inputs_dir = work / "inputs"
    if not inputs_dir.exists():
        run(ROOT / "target/debug/clef-regress", "legacy-inputs", inputs_dir)
    inputs = Inputs(inputs_dir)
    all_specs = specs(inputs)
    target = work / "target"
    written = {s.name: write_with_revision(s, inputs, work, target) for s in all_specs}
    hand_built(inputs, written, work)
    shutil.copytree(work / "out", OUTPUT)
    data = json.dumps(manifest(inputs, all_specs), indent=2) + "\n"
    (OUTPUT / "manifest.json").write_text(data)
    print(f"wrote {OUTPUT}")


if __name__ == "__main__":
    main()
