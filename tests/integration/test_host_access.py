"""Host allowlist/origin denial precedes owner mutation, not authentication."""
import http.client
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from test_host_persist_startup import running


def exchange(port, path, method="GET", body=None, headers=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
    payload = None if body is None else json.dumps(body)
    try:
        connection.putrequest(method, path, skip_host=True)
        for key, value in headers if headers is not None else [("Host", f"127.0.0.1:{port}")]:
            connection.putheader(key, value)
        if payload is not None:
            connection.putheader("Content-Type", "application/json")
            connection.putheader("Content-Length", str(len(payload)))
        connection.endheaders(None if payload is None else payload.encode())
        response = connection.getresponse()
        raw = response.read().decode()
        try:
            data = json.loads(raw)
        except ValueError:
            data = raw
        return response.status, data
    finally:
        connection.close()


def main():
    server, fixture, example = map(lambda s: str(Path(s).resolve()), sys.argv[1:4])
    with tempfile.TemporaryDirectory(prefix="irrigation-host-access-") as name:
        root = Path(name)
        launcher = root / "launcher.sh"
        shutil.copyfile(Path(__file__).resolve().parents[2] / "start.sh", launcher)
        clean_env = os.environ.copy()
        for key in ("BIND", "ALLOW_LAN", "TRUSTED_HOSTS", "WC_PORT", "SIM_PORT", "SCENARIO_JOBS"):
            clean_env.pop(key, None)
        def launcher_command(values, expected=0):
            result = subprocess.run(["bash", str(launcher), "--dry-run"], cwd=root,
                env={**clean_env, **values}, capture_output=True, text=True, timeout=3)
            assert result.returncode == expected, (values, result.stdout, result.stderr)
            assert not (root / ".run").exists(), "launcher inspection wrote runtime state"
            return shlex.split(result.stdout) if expected == 0 else []
        local = launcher_command({})
        assert local[local.index("--bind") + 1] == "127.0.0.1" and "--allow-lan" not in local
        assert "--scenario-jobs" not in local
        assert "--scenario-jobs" in launcher_command({"SCENARIO_JOBS": "1"})
        launcher_command({"SCENARIO_JOBS": "2"}, 1)
        for values in ({"BIND": "0.0.0.0"}, {"ALLOW_LAN": "2"}, {"WC_PORT": "0"},
                       {"WC_PORT": "8+1"}, {"SIM_PORT": "65536"},
                       {"BIND": "0.0.0.0", "ALLOW_LAN": "1"}):
            launcher_command(values, 1)
        lan = launcher_command({"BIND": "0.0.0.0", "ALLOW_LAN": "1", "TRUSTED_HOSTS": "garden.local,192.168.1.20"})
        assert "--allow-lan" in lan and lan.count("--trusted-host") == 2
        assert "garden.local" in lan and "192.168.1.20" in lan
        quoted = launcher_command({"TRUSTED_HOSTS": "evil;touch not_created"})
        assert quoted[quoted.index("--trusted-host") + 1] == "evil;touch not_created"
        assert not (root / "not_created").exists(), "launcher evaluated a host name as shell syntax"
        for options in (("--bind", "0.0.0.0"), ("--bind", "0.0.0.0", "--allow-lan"),
                        ("--trusted-host", "*"), ("--trusted-host", "http://evil.test"),
                        ("--trusted-host", "host:8080")):
            untouched = root / "must-not-be-created"
            result = subprocess.run([server, "--state-dir", str(untouched), "--fixture", fixture,
                                     "--control-profile", example, "--provision-control", *options],
                                    cwd=root, capture_output=True, text=True, timeout=4)
            assert result.returncode != 0 and "listening on" not in result.stdout, result
            assert "access policy" in result.stderr or "--trusted-host" in result.stderr, result.stderr
            assert not untouched.exists(), "invalid access policy touched persistence"
        args = ("--state-dir", str(root), "--fixture", fixture, "--control-profile", example,
                "--provision-control", "--wc-port", "0", "--sim-port", "0")
        with running(server, root, *args) as (_, output):
            wc = int(re.search(r"WC UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            sim = int(re.search(r"Simulator UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            def get(path):
                code, data = exchange(wc, path)
                assert code == 200, (path, code, data)
                return data
            zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                    "outlet": 0, "plant_count": 1, "network": 2, "policy": 0, "basis": 0}
            assert exchange(wc, "/api/v1/config/owner/zones", "POST",
                            {"expected_revision": "0", "zone": zone})[0] == 200
            deadline = time.monotonic() + 3
            while True:
                code, data = exchange(wc, "/api/v1/control/arm", "POST", {"expected_revision": "1"})
                if code == 200:
                    break
                assert time.monotonic() < deadline, (code, data)
                time.sleep(0.02)
            before = get("/api/v1/control/run")["run"]
            budget = get("/api/v1/budget")
            for port in (wc, sim):
                trusted = f"127.0.0.1:{port}"
                bad_headers = [
                    [("Host", f"evil.test:{port}")], [("Host", f"localhost.evil:{port}")],
                    [("Host", f"127.0.0.1:{sim if port == wc else wc}")], [],
                    [("Host", trusted), ("Origin", "null")],
                    [("Host", trusted), ("Origin", f"http://evil.test:{port}")],
                    [("Host", trusted), ("Origin", f"https://{trusted}")],
                    [("Host", trusted), ("Sec-Fetch-Site", "cross-site")],
                    [("Host", trusted), ("Sec-Fetch-Site", "same-site")],
                ]
                for headers in bad_headers:
                    for method, path, payload in (("GET", "/api/v1/config/owner", None),
                            ("POST", "/api/v1/operations/abort", {}),
                            ("OPTIONS", "/api/v1/operations/abort", None)):
                        code, denied = exchange(port, path, method, payload, headers)
                        assert code == 403 and denied["layer"] == "transport", (headers, code, denied)
                        assert denied["mutation_dispatched"] is False
                assert exchange(port, "/api/v1/status" if port == wc else "/api/v1/engine", headers=[("Host", trusted),
                    ("Origin", f"http://{trusted}"), ("Sec-Fetch-Site", "same-origin")])[0] == 200
                assert exchange(port, "/api/v1/operations/abort", "OPTIONS", headers=[
                    ("Host", trusted), ("Origin", f"http://{trusted}")])[0] == 204
                assert exchange(port, "/api/v1/status", headers=[("Host", trusted), ("Host", trusted)])[0] == 400
            assert get("/api/v1/control/run")["run"] == before, "denied requests changed control authority"
            assert get("/api/v1/budget") == budget, "denied requests changed the ledger"
            assert get("/api/v1/config/owner")["revision"] == "1"
            code, accepted = exchange(wc, "/api/v1/operations/abort", "POST", {}, [
                ("Host", f"localhost:{wc}"), ("Origin", f"http://localhost:{wc}"),
                ("Sec-Fetch-Site", "same-origin")])
            assert code == 200 and accepted["control_suspended"] and accepted["durable_result"] == 0, accepted
        for bind in ((), ("--bind", "0.0.0.0", "--allow-lan")):
            with running(server, root, "--ephemeral", "--trusted-host", "garden.local", *bind) as (_, output):
                wc = int(re.search(r"WC UI \+ API listening on http://[^:]+:(\d+)", output)[1])
                assert exchange(wc, "/api/v1/status", headers=[("Host", f"garden.local:{wc}"),
                    ("Origin", f"http://garden.local:{wc}")])[0] == 200
                assert exchange(wc, "/api/v1/status", headers=[("Host", f"unlisted.local:{wc}")])[0] == 403
    print("Trusted hosts, strict API origins, transport denial/no-mutation and explicit host opt-in passed.")


if __name__ == "__main__":
    main()
