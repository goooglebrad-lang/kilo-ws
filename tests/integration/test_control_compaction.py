"""FLS-T-005: actual offline publication, no startup writes or lost retry facts."""

import fcntl
import json
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from test_host_persist_startup import running, stop
from test_host_owner_http import port, request


def records(image):
    result = []
    offset = 0
    while offset < len(image) and image[offset] != 255:
        assert offset + 15 <= len(image)
        sequence = int.from_bytes(image[offset + 2:offset + 10], "little")
        kind, length = image[offset + 10:offset + 12]
        assert sequence == len(result) + 1 and length <= 128
        end = offset + 15 + length
        assert end <= len(image)
        result.append((kind, image[offset + 12:offset + 12 + length]))
        offset = end
    assert all(value == 255 for value in image[offset:]), "non-erased journal tail"
    return result


def main():
    server, fixture, example = (str(Path(value).resolve()) for value in sys.argv[1:4])
    with tempfile.TemporaryDirectory(prefix="irrigation-publication-") as name:
        root = Path(name)
        profile = root / "profile.json"
        data = json.loads(Path(example).read_text(encoding="utf-8"))
        data["clock_bytes"] = 16384
        profile.write_text(json.dumps(data), encoding="utf-8")
        state = root / "state"
        args = ("--state-dir", str(state), "--control-profile", str(profile))

        def compact(expected=0, extra=()):
            result = subprocess.run([server, *args, "--compact-control", *extra],
                                    cwd=root, capture_output=True, text=True, timeout=15)
            assert result.returncode == expected, (result.returncode, result.stdout, result.stderr)
            assert "listening on" not in result.stdout and "snapshot restored" not in result.stdout
            return result

        # Parser failures cannot create even a missing state directory.
        invalid_dir = root / "missing"
        for extra in (("--provision-control",), ("--enable-control",), ("--ephemeral",),
                      ("--fixture", fixture), ("--wc-port", "0"), ("--speed", "1")):
            result = subprocess.run([server, "--state-dir", str(invalid_dir), "--control-profile",
                                     str(profile), "--compact-control", *extra],
                                    cwd=root, capture_output=True, timeout=5)
            assert result.returncode != 0 and not invalid_dir.exists()
        compact(expected=1)
        assert not state.exists()

        with running(server, root, *args, "--fixture", fixture, "--provision-control") as (process, output):
            number = port(output)
            zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                    "outlet": 0, "plant_count": 4, "network": 2, "policy": 1, "basis": 1,
                    "dose_ul": "50000", "volume_limit_ul": "1000000", "max_runtime_us": "60000000",
                    "manual_dose_ul": "50000", "manual_basis": 1, "manual_max_runtime_us": "60000000",
                    "recurrence": {"kind": 3, "weekday_mask": 0, "n_days": 1, "day_of_month": 0,
                                   "anchor_epoch": str((int(time.time()) // 86400 + 366) * 86400),
                                   "hour": 0, "minute": 0, "window_minutes": 60}}
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})
            intent = {"zone_id": "1", "expected_revision": "1",
                      "idempotency_key": "abcdef0123456789abcdef0123456789"}
            admitted = request(number, "/api/v1/operations/start", intent)
            compact(expected=1)  # A live owner must retain all locks and authority.
            # The first guard already has a durable policy baseline. Wait for
            # actual dispatch as well as a superseded policy before a wet crash.
            deadline = time.monotonic() + 4
            while True:
                current = records((state / "control-operations.bin").read_bytes())
                policy_ids = [int.from_bytes(payload[2:10], "little")
                              for kind, payload in current
                              if kind == 9]
                dispatched = any(kind == 5 and int.from_bytes(payload[1:9], "little") == int(admitted["id"])
                                 for kind, payload in current)
                if dispatched and len(policy_ids) > len(set(policy_ids)):
                    break
                assert time.monotonic() < deadline, "fixture produced no superseded policy before deadline"
                time.sleep(0.02)
            stop(process, kill=True)

        operation = state / "control-operations.bin"
        temp = state / ".control-operations.compact.tmp"
        protected = [state / "control-config.bin", state / "control-clock.bin", profile]
        original = operation.read_bytes()
        immutable = {file: file.read_bytes() for file in protected}
        original_records = records(original)
        latest = {int.from_bytes(payload[2:10], "little"): index
                  for index, (kind, payload) in enumerate(original_records) if kind == 9}
        expected_records = [(kind, payload) for index, (kind, payload) in enumerate(original_records)
                            if kind != 9 or latest[int.from_bytes(payload[2:10], "little")] == index]
        assert len(expected_records) < len(original_records), "fixture produced no superseded policy"

        for maintenance in (False, True):
            alias_args = [server, "--persist", str(temp), "--control-profile", str(profile)]
            if maintenance:
                alias_args.append("--compact-control")
            else:
                alias_args.extend(("--wc-port", "0", "--sim-port", "0"))
            refused = subprocess.run(alias_args, cwd=root, capture_output=True, text=True, timeout=5)
            assert refused.returncode != 0 and "unsafe storage namespace" in refused.stderr
            assert not temp.exists() and not Path(str(temp) + ".lock").exists()
            assert operation.read_bytes() == original

        # All rejection paths must preserve source bytes, and must not delete an
        # unrelated stale temp, even when it resembles a valid compact journal.
        for value in (b"stale", original):
            temp.write_bytes(value)
            compact(expected=1)
            assert operation.read_bytes() == original and temp.read_bytes() == value
            temp.unlink()
        temp.symlink_to(profile)
        compact(expected=1)
        assert operation.read_bytes() == original and temp.is_symlink()
        temp.unlink()
        temp.hardlink_to(operation)
        compact(expected=1)
        assert operation.read_bytes() == original and temp.read_bytes() == original
        temp.unlink()
        corrupt = bytearray(original)
        corrupt[0] ^= 1
        operation.write_bytes(corrupt)
        compact(expected=1)
        assert operation.read_bytes() == corrupt and not temp.exists()
        operation.write_bytes(original)
        for target in (state / ".control.lock", state / "control-config.bin", operation,
                       state / "control-clock.bin"):
            with target.open("r+b") as locked:
                fcntl.flock(locked.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                compact(expected=1)
                assert operation.read_bytes() == original and not temp.exists()

        # Maintenance must not parse compatibility snapshots or save runtime
        # configuration, clocks, REBASE, guard, terminal or inventory evidence.
        compatibility = state / "wc_state.json"
        compatibility.write_bytes(b"deliberately invalid compatibility image")
        immutable[compatibility] = compatibility.read_bytes()
        old_inode = operation.stat().st_ino
        result = compact()
        assert "Control journal compacted:" in result.stdout
        assert operation.stat().st_ino != old_inode and not temp.exists()
        assert records(operation.read_bytes()) == expected_records
        assert all(file.read_bytes() == before for file, before in immutable.items())
        match = re.search(r"reclaimed (\d+) bytes", result.stdout)
        assert match and int(match[1]) > 0
        compacted = operation.read_bytes()
        result = compact()
        assert "reclaimed 0 bytes" in result.stdout
        assert operation.read_bytes() == compacted
        compatibility.unlink()

        with running(server, root, *args, "--fixture", fixture) as (_, output):
            number = port(output)
            retained = request(number, "/api/v1/operations/start", intent)
            assert retained["duplicate"] and retained["id"] == admitted["id"]
            assert retained["phase"] == 10 and retained["outcome"] == 4
            assert not retained["new_admission"]
            assert not request(number, "/api/v1/control")["pump"]["running"]
            request(number, "/api/v1/control/arm", {"expected_revision": "1"}, expected=409)
    print("Offline CLI publication, rejection/no-startup-write, inode locking and retained interrupted-key recovery passed.")


if __name__ == "__main__":
    main()
