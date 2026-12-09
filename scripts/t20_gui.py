"""Launched-app regression smoke using the private T20 endpoint (requires WindowServer)."""
import argparse
import hashlib
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import time
import uuid


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ci", action="store_true")
    parser.add_argument("--reports", type=Path, default=ROOT / "docs/evidence/reports/T20")
    args = parser.parse_args()
    output = args.reports.resolve() / (datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-gui-" + uuid.uuid4().hex[:8])
    output.mkdir(parents=True, exist_ok=False)
    descriptor = output / "instance.json"
    report = {"classification": "gui", "status": "failed", "steps": [], "screenshots": [],
              "states": {}, "trace_encoding": "state_ref plus per-response revision reconstructs the full state"}
    prefix = [] if args.ci else ["rtk", "proxy"]
    process = None
    counter = 0
    instance = None

    def request(operation, **fields):
        nonlocal counter
        counter += 1
        payload = {"id": f"request-{counter}", "operation": operation, "capability": instance["capability"], **fields}
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
            client.settimeout(12)
            client.connect(instance["socket"])
            client.sendall((json.dumps(payload) + "\n").encode())
            response = client.makefile("rb").readline(2 * 1024 * 1024)
        result = json.loads(response)
        stored = dict(result)
        if "state" in result:
            state = {key: value for key, value in result["state"].items() if key != "revision"}
            key = hashlib.sha256(json.dumps(state, sort_keys=True).encode()).hexdigest()
            report["states"].setdefault(key, state)
            stored.pop("state")
            stored.update(state_ref=key, revision=result["state"]["revision"])
        report["steps"].append({"request": {k: v for k, v in payload.items() if k != "capability"}, "response": stored})
        return result

    def wait(predicate, timeout=35):
        deadline = time.monotonic() + timeout
        while True:
            if process.poll() is not None:
                raise RuntimeError(f"app exited unexpectedly ({process.returncode})")
            result = request("state")
            if predicate(result["state"]):
                return result["state"]
            if time.monotonic() >= deadline:
                raise RuntimeError("state predicate timed out; inspect the action trace")
            time.sleep(0.02)

    def completed(request_id):
        state = wait(lambda s: s["results"].get(request_id, {}).get("outcome") in ("completed", "failed", "cancelled", "timed_out"))
        result = state["results"][request_id]
        if result["outcome"] != "completed":
            raise RuntimeError(f"{request_id}: {result}")
        return state

    def invoke(command):
        result = request("invoke", command=command)
        if result["outcome"] != "accepted":
            raise RuntimeError(f"{command}: {result['outcome']} ({result.get('error')})")
        return result["id"]

    def screenshot(label):
        result = request("screenshot")
        if result["outcome"] != "accepted":
            raise RuntimeError(f"screenshot rejected: {result}")
        state = completed(result["id"])
        source = state["results"][result["id"]]["screenshot"]
        target = output / f"{label}.png"
        shutil.copyfile(source, target)
        report["screenshots"].append(target.name)

    def check_stop_mode(label, *, returns_to_start):
        start = request("state")["state"]["transport"]["tick"]
        completed(invoke("transport.play"))
        playing = wait(lambda s: s["transport"]["tick"] >= start + 120)
        screenshot(f"playing-{label}")
        stopped = completed(invoke("transport.stop"))["transport"]["tick"]
        if returns_to_start:
            assert stopped == start, f"Return to Play Start stopped at {stopped}, expected {start}"
        else:
            observed = playing["transport"]["tick"]
            assert stopped >= observed, f"Keep Position stopped at {stopped}, expected at least {observed}"
        screenshot(f"stopped-{label}")

    try:
        report["executable_sha256"] = hashlib.sha256((ROOT / "target/debug/clef").read_bytes()).hexdigest()
        fixture_binary = ROOT / "vendor/rust-vst3-host/test_plugins/TestSynth.vst3/Contents/MacOS/TestSynth"
        fixture_source = ROOT / "target/debug/libvst3_host_testplug.dylib"
        assert fixture_binary.read_bytes() == fixture_source.read_bytes(), "rebuild and bundle default TestSynth before GUI checks"
        report["fixture_sha256"] = hashlib.sha256(fixture_binary.read_bytes()).hexdigest()
        stdout = (output / "stdout.log").open("w")
        stderr = (output / "stderr.log").open("w")
        process = subprocess.Popen(prefix + [str(ROOT / "target/debug/clef"), "regression-app", str(descriptor)],
                                   cwd=ROOT, stdout=stdout, stderr=stderr, start_new_session=True)
        deadline = time.monotonic() + 20
        while not descriptor.exists():
            if process.poll() is not None:
                launch_error = (output / "stderr.log").read_text().lower()
                if any(reason in launch_error for reason in ("windowserver", "display unavailable", "no available video device")):
                    report["status"] = "unsupported"
                raise RuntimeError("GUI launch unavailable; inspect stderr and rerun this command with WindowServer access")
            if time.monotonic() >= deadline:
                raise RuntimeError("instance descriptor timed out")
            time.sleep(0.02)
        instance = json.loads(descriptor.read_text())
        report["pid"] = instance["pid"]
        assert descriptor.stat().st_mode & 0o077 == 0, "capability file is not private"
        root = Path(instance["root"])
        assert root.stat().st_mode & 0o077 == 0, "instance directory is not private"
        wait(lambda s: bool(s["commands"]))
        screenshot("startup")
        denied = request("invoke", command="file.new", capability="invalid")
        assert denied["outcome"] == "rejected"
        assert request("invoke", command="nonexistent")["outcome"] == "rejected"
        assert request("invoke", command="edit.undo")["outcome"] == "rejected"

        pending = invoke("file.open")
        wait(lambda s: s["file_picker"])
        request("file", cancel=True)
        assert request("state")["state"]["results"][pending]["outcome"] == "cancelled"
        screenshot("cancelled-open")

        # Preparation writes only a disposable legacy fixture; the app exercises its normal Open path.
        plugin = {"path": str(ROOT / "vendor/rust-vst3-host/test_plugins/TestSynth.vst3"),
                  "id": "5445535453594E5450524F4300000001", "name": "TestSynth", "format": "VST3"}
        metadata = json.dumps({"version": 2, "next_id": 3, "state_lengths": [0, 0],
                               "tracks": [{"id": i, "name": f"Instrument {i}", "plugin": plugin} for i in (1, 2)]}).encode()
        fixture = root / "projects/Legacy.clef"
        fixture.write_bytes(b"CLEFPRJ2" + struct.pack("<II", len(metadata), 0) + metadata)
        original = fixture.read_bytes()
        pending = invoke("file.open")
        wait(lambda s: s["file_picker"])
        request("file", path=str(fixture))
        state = completed(pending)
        assert len(state["tracks"]) == 2
        assert all(t["ready"] for t in state["tracks"]), state
        screenshot("opened-fixture")

        selected = request("select", track=2)
        completed(selected["id"])
        assert request("state")["state"]["selected"] == 2
        completed(invoke("transport.stop-keep"))
        check_stop_mode("keep-position", returns_to_start=False)
        completed(invoke("transport.stop-return"))
        check_stop_mode("return-to-play-start", returns_to_start=True)
        before = request("state")["state"]["history"]["cursor"]
        completed(invoke("track.add"))
        assert request("state")["state"]["history"]["cursor"] == before + 1
        screenshot("edited")
        completed(invoke("edit.undo"))
        assert len(request("state")["state"]["tracks"]) == 2
        screenshot("undone")
        completed(invoke("edit.redo"))
        assert len(request("state")["state"]["tracks"]) == 3
        screenshot("redone")

        completed(request("select", track=2)["id"])
        completed(invoke("view.mixer"))
        offline = completed(invoke("instrument.offline"))
        assert not next(t for t in offline["tracks"] if t["id"] == 2)["ready"]
        screenshot("instrument-offline")
        completed(invoke("view.mixer"))

        pending = invoke("file.save-as")
        wait(lambda s: s["file_picker"])
        escaped = request("file", path=str(output / "Escaped.clef"))
        assert escaped["outcome"] == "rejected"
        destination = root / "projects/Saved.clef"
        request("file", path=str(destination))
        if request("state")["state"]["modal"]:
            request("confirm", choice=1)
        completed(pending)
        assert destination.is_dir()
        assert fixture.read_bytes() == original, "legacy source was modified"
        screenshot("saved")

        pending = invoke("file.open")
        wait(lambda s: s["file_picker"])
        request("file", path=str(destination))
        if request("state")["state"]["modal"]:
            request("confirm", choice=1)
        completed(pending)
        screenshot("reopened")
        check_stop_mode("reopened-return-to-play-start", returns_to_start=True)
        offline = completed(request("select", track=2)["id"])
        assert not next(t for t in offline["tracks"] if t["id"] == 2)["ready"]
        assert request("invoke", command="track.editor")["outcome"] == "rejected"
        completed(invoke("view.mixer"))
        online = completed(invoke("instrument.offline"))
        assert next(t for t in online["tracks"] if t["id"] == 2)["ready"]
        screenshot("instrument-reactivated")
        completed(invoke("view.mixer"))
        selected = request("select", track=1)
        completed(selected["id"])
        for opening in ("first", "second"):
            completed(invoke("track.editor"))
            screenshot(f"native-editor-{opening}-open")
            completed(invoke("track.close-editor"))
            screenshot(f"native-editor-{opening}-closed")

        # A real save transaction into an unwritable private folder must fail and preserve disk content.
        preserved_path = Path(request("state")["state"]["project"]["path"])
        preserved = (preserved_path / "Project").read_bytes()
        blocked = root / "projects/ReadOnly"
        blocked.mkdir()
        blocked.chmod(0o500)
        try:
            pending = invoke("file.save-as")
            wait(lambda s: s["file_picker"])
            failed_save = blocked / "Failed.clef"
            request("file", path=str(failed_save))
            state = wait(lambda s: s["results"].get(pending, {}).get("outcome") in ("failed", "timed_out"))
            assert state["results"][pending]["outcome"] == "failed"
            assert Path(state["project"]["path"]) == preserved_path
            assert not failed_save.exists()
            assert (preserved_path / "Project").read_bytes() == preserved
        finally:
            blocked.chmod(0o700)
        screenshot("failed-save")

        # Failed open preserves the current project and reports failure, not command completion.
        before = request("state")["state"]["project"]["path"]
        pending = invoke("file.open")
        wait(lambda s: s["file_picker"])
        request("file", path=str(root / "projects/Missing.clef"))
        if request("state")["state"]["modal"]:
            request("confirm", choice=1)
        state = wait(lambda s: s["results"].get(pending, {}).get("outcome") in ("failed", "timed_out"))
        assert state["results"][pending]["outcome"] == "failed"
        assert state["project"]["path"] == before
        screenshot("failed-open")
        closing = request("invoke", command="file.quit")
        assert closing["outcome"] == "accepted", closing
        if closing["state"]["modal"]:
            request("confirm", choice=1)
        assert process.wait(timeout=10) == 0, "app did not exit normally"
        try:
            request("state")
            raise RuntimeError("endpoint remained connected after child exit")
        except (OSError, ValueError):
            report["disconnected_after_exit"] = True
        report["status"] = "passed"
    except Exception as error:
        report["error"] = str(error)
    finally:
        if process is not None:
            if process.poll() is None:
                # Explicit disposable child teardown, including its isolated plugin workers.
                import signal
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
            report["exit"] = process.returncode
        if instance is not None:
            # Process termination cannot run Rust drops; delete only this verified private test root.
            root = Path(instance["root"])
            if root.name.startswith("clef-t20-app-") and root.parent.resolve() == Path(os.environ.get("TMPDIR", "/tmp")).resolve():
                shutil.rmtree(root, ignore_errors=True)
            report["cleanup"] = not root.exists()
        descriptor.unlink(missing_ok=True)
        (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        print(f"T20 GUI {report['status']}: {output / 'report.json'}")
    return {"passed": 0, "unsupported": 77}.get(report["status"], 1)


if __name__ == "__main__":
    raise SystemExit(main())
