"""SYS-T-009 host launch and network-only per-response crash durability."""

from contextlib import contextmanager
import http.client
import json
import selectors
import re
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def ports():
    # Reserve both simultaneously, then release immediately before host startup.
    with socket.socket() as wc, socket.socket() as sim:
        wc.bind(("127.0.0.1", 0))
        sim.bind(("127.0.0.1", 0))
        return wc.getsockname()[1], sim.getsockname()[1]


def stop(process, kill=False):
    if process.poll() is None:
        (process.kill if kill else process.terminate)()
    try:
        output, errors = process.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        output, errors = process.communicate(timeout=5)
        raise AssertionError(f"host did not stop: {output!r} {errors!r}")
    return output, errors


@contextmanager
def running(server, directory, *args):
    wc_port, sim_port = ports()
    process = subprocess.Popen(
        [server, "--wc-port", str(wc_port), "--sim-port", str(sim_port), *args],
        cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    )
    try:
        # Wait for flushed startup output without sleeps or unbounded polling.
        output = b""
        deadline = time.monotonic() + 5
        with selectors.DefaultSelector() as selector:
            selector.register(process.stdout, selectors.EVENT_READ)
            while b"Simulator UI + API listening on" not in output:
                remaining = deadline - time.monotonic()
                assert remaining > 0 and selector.select(remaining), "startup timed out"
                chunk = process.stdout.read1(8192)
                assert chunk, f"startup failed: {process.stderr.read()!r}"
                output += chunk
        # Port zero is assigned by the OS; the server publishes the bound port.
        match = re.search(rb"WC UI \+ API listening on http://[^:]+:(\d+)", output)
        assert match, output
        wc_port = int(match[1])
        with socket.create_connection(("127.0.0.1", wc_port), timeout=2) as client:
            client.sendall(b"GET / HTTP/1.0\r\n\r\n")
            assert client.recv(128).startswith(b"HTTP/1."), "host not serving"
        yield process, output.decode()
    finally:
        stop(process)


def rejected(server, directory, args, message=None):
    result = subprocess.run(
        [server, "--wc-port", "0", "--sim-port", "0", *args],
        cwd=directory, capture_output=True, text=True, timeout=5, check=False,
    )
    assert result.returncode != 0, args
    assert "listening on" not in result.stdout, args
    if message:
        assert message in result.stderr, (args, result.stderr)


def network_request(output, body=None, kill_after_success=None):
    port = int(re.search(r"WC UI \+ API listening on http://[^:]+:(\d+)", output)[1])
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
    try:
        connection.request("GET" if body is None else "POST", "/api/v1/config/network",
                           body=None if body is None else json.dumps(body),
                           headers={} if body is None else {"Content-Type": "application/json"})
        response = connection.getresponse()
        raw = response.read()
        # No sleep, poll, GET, clean shutdown or assertion between 200 and SIGKILL.
        if response.status == 200 and kill_after_success is not None:
            kill_after_success.kill()
        return response.status, json.loads(raw), raw
    finally:
        connection.close()


def network_crash_durability(server, root):
    directory = root / "network-crash"
    args = ("--state-dir", str(directory))
    snapshot = directory / "wc_state.json"
    for revision, body in enumerate((
        {"ssid": "original", "passphrase": "old-crash-secret"},
        {"ssid": "replacement", "passphrase": "new-crash-secret"},
        {"ssid": "renamed"},  # Omission must retain the replacement secret.
        {"ssid": "cleared", "passphrase": ""},
    )):
        with running(server, root, *args) as (process, output):
            code, current, _ = network_request(output)
            assert code == 200 and current["revision"] == revision, current
            assert current["persistence_scope"] == "host_snapshot", current
            assert current["write_fenced"] is False, current
            if revision:
                before = snapshot.read_bytes()
                code, stale, _ = network_request(output, {
                    "ssid": "stale-secret-clear", "passphrase": "", "expected_revision": revision - 1,
                })
                assert code == 409 and stale["error"] == "stale_revision", stale
                assert snapshot.read_bytes() == before, "stale clear changed snapshot"
                assert current["passphrase_set"] is True, current
            code, committed, raw = network_request(
                output, {**body, "expected_revision": revision}, kill_after_success=process)
            assert code == 200 and committed["revision"] == revision + 1, committed
            assert committed["ssid"] == body["ssid"], committed
            assert b"crash-secret" not in raw, "response disclosed secret"
            process.wait(timeout=5)
            assert process.returncode == -9, process.returncode
        assert snapshot.is_file(), "successful POST was not persisted before SIGKILL"
        if revision in (1, 2):
            assert b"new-crash-secret" in snapshot.read_bytes(), "replacement secret lost"
        if revision == 2:
            assert b"old-crash-secret" not in snapshot.read_bytes(), "omission restored old secret"
    with running(server, root, *args) as (_, output):
        code, current, raw = network_request(output)
        assert code == 200 and current["revision"] == 4, current
        assert current["ssid"] == "cleared" and current["passphrase_set"] is False, current
        assert b"crash-secret" not in raw


def main():
    server = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="irrigation-startup-") as name:
        root = Path(name)
        invalid_dir = root / "invalid"
        invalid_dir.mkdir()
        invalid = [
            ["--ephemeral", "--persist", "state"],
            ["--persist", "state", "--ephemeral"],
            ["--ephemeral", "--state-dir", "state"],
            ["--persist", "state", "--state-dir", "dir"],
            ["--persist", ""], ["--state-dir", ""],
            ["--persist"], ["--state-dir"], ["--unknown"],
            ["--ephemeral", "--ephemeral"],
        ]
        for option in ("--wc-port", "--sim-port"):
            invalid.extend([option, value] for value in (
                "", "-1", "65536", "99999999999999999999999999", "12x", "1.5", "+2", " 2",
            ))
        invalid.extend(["--speed", value] for value in (
            "", "0", "-1", "nan", "inf", "1e999", "1e100", "1001", "1x", "1e-999",
        ))
        for args in invalid:
            rejected(server, invalid_dir, args)
        assert not list(invalid_dir.iterdir()), "invalid CLI created artifacts"

        ephemeral_dir = root / "ephemeral"
        ephemeral_dir.mkdir()
        with running(server, ephemeral_dir, "--ephemeral", "--speed", "0.5") as (_, output):
            assert "Ephemeral mode" in output
            code, current, _ = network_request(output)
            assert code == 200 and current["persistence_scope"] == "ephemeral", current
            assert current["write_fenced"] is False, current
        assert not list(ephemeral_dir.iterdir()), "ephemeral mode created artifacts"

        default_dir = root / "default"
        default_dir.mkdir()
        state = default_dir / ".run" / "wc_state.json"
        with running(server, default_dir) as (_, output):
            assert str(state) in output
            assert "no per-response crash durability guarantee" in output
            assert "No existing WC snapshot" in output
            assert not state.exists(), "startup must not write a missing image"
            rejected(server, default_dir, [], "persistence lock failed")
            rejected(server, root, ["--persist", str(state)], "persistence lock failed")
            alias = root / "alias"
            alias.symlink_to(state.parent, target_is_directory=True)
            rejected(server, root, ["--persist", str(alias / state.name)], "persistence lock failed")
        assert state.is_file() and state.stat().st_size > 0
        saved = state.read_bytes()
        with running(server, root, "--persist", str(state)) as (_, output):
            assert "snapshot restored" in output
            assert state.read_bytes() == saved, "startup rewrote existing image"
        assert state.read_bytes() == saved, "unchanged restart changed snapshot format"

        # Existing arbitrary filenames remain accepted without migration.
        arbitrary = root / "legacy-arbitrary.bin"
        arbitrary.write_bytes(saved)
        with running(server, root, "--persist", str(arbitrary)):
            assert arbitrary.read_bytes() == saved
        assert arbitrary.read_bytes() == saved

        # Independent namespaces can be live concurrently. Kill releases locks
        # even though the sidecar files intentionally remain on disk.
        first, second = root / "first", root / "second"
        with running(server, root, "--state-dir", str(first)) as (owner, _):
            with running(server, root, "--state-dir", str(second)):
                rejected(server, root, ["--state-dir", str(first)], "persistence lock failed")
                # Lock refusal precedes loading even when the input is corrupt.
                (first / "wc_state.json").write_bytes(b"corrupt")
                rejected(server, root, ["--state-dir", str(first)], "persistence lock failed")
                (first / "wc_state.json").unlink()
                stop(owner, kill=True)
                assert owner.returncode < 0
                with running(server, root, "--state-dir", str(first)):
                    pass

        corrupt = root / "corrupt.bin"
        for payload in (b"", b"invalid existing state", b"\xff" * 65536, saved + b"trailing"):
            corrupt.write_bytes(payload)
            rejected(server, root, ["--persist", str(corrupt)], "persist load failed")
            assert corrupt.read_bytes() == payload, "startup rewrote rejected image"
            assert not Path(str(corrupt) + ".sd").exists()
        rejected(server, root, ["--persist", str(corrupt / "child")], "persist load failed")
        rejected(server, root, ["--persist", str(root / "missing" / "state")], "persist load failed")
        assert not (root / "missing").exists()
        rejected(server, root, ["--state-dir", str(corrupt)], "cannot create state directory")
        rejected(server, root, ["--persist", str(first)], "persist load failed")
        lock_conflict = root / "blocked"
        Path(str(lock_conflict) + ".lock").mkdir()
        rejected(server, root, ["--persist", str(lock_conflict)], "persistence lock failed")
        assert not lock_conflict.exists()
        # Compatibility snapshots must never rename over live typed media/locks.
        for index, reserved in enumerate(("control-config.bin", "control-operations.bin",
                                          "control-clock.bin", ".control.lock")):
            directory = root / f"reserved-{index}"
            directory.mkdir()
            rejected(server, root, ["--persist", str(directory / reserved)], "unsafe storage namespace")
            assert not list(directory.iterdir()), "namespace rejection created media/locks"

        for index, suffix in enumerate(("", ".sd", ".lock", ".sd.lock")):
            directory = root / f"profile-alias-{index}"
            directory.mkdir()
            snapshot = directory / "state.bin"
            profile = Path(str(snapshot) + suffix)
            profile.write_bytes(b"profile bytes must survive")
            rejected(server, root, ["--persist", str(snapshot), "--control-profile", str(profile)],
                     "unsafe storage namespace")
            assert profile.read_bytes() == b"profile bytes must survive"
            assert len(list(directory.iterdir())) == 1

        for kind in ("symlink", "hardlink"):
            directory = root / f"inode-{kind}"
            directory.mkdir()
            snapshot = directory / "state.bin"
            profile = directory / "profile.json"
            profile.write_bytes(b"unchanged profile")
            sidecar = Path(str(snapshot) + ".sd")
            if kind == "symlink":
                sidecar.symlink_to(profile)
            else:
                sidecar.hardlink_to(profile)
            rejected(server, root, ["--persist", str(snapshot), "--control-profile", str(profile)],
                     "unsafe storage namespace")
            assert profile.read_bytes() == b"unchanged profile"
            assert not snapshot.exists()
            assert len(list(directory.iterdir())) == 2
        network_crash_durability(server, root)
    print(f"Host launch/namespace cases passed, including {len(invalid)} invalid CLI cases; "
          "default/explicit restore, ephemeral, isolation, lock release and corrupt-byte preservation.")
    print("Network POST/SIGKILL/restart preserves revisions and secrets; stale clear refused.")


if __name__ == "__main__":
    main()
