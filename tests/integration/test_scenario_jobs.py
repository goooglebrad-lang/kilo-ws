"""Actual requested fixtures, isolated HAL state, and no owner authority grant."""
import http.client
import json
import re
import sys
import tempfile
import time
from pathlib import Path
from test_host_persist_startup import running


def request(port, route, payload=None, expected=200):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    try:
        conn.request("GET" if payload is None else "POST", "/api/v1" + route,
                     None if payload is None else json.dumps(payload),
                     {} if payload is None else {"Content-Type": "application/json"})
        response = conn.getresponse(); raw = response.read()
        if expected is None:
            return response.status, json.loads(raw)
        assert response.status == expected, (route, response.status, raw)
        return json.loads(raw)
    finally:
        conn.close()


def done(port, identity):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        state = request(port, "/scenarios/job?id=" + identity)
        if not state["active"]:
            return state
        time.sleep(0.01)
    raise AssertionError("isolated scenario did not terminate")


def main():
    server, fixture, example = [str(Path(s).resolve()) for s in sys.argv[1:4]]
    with tempfile.TemporaryDirectory(prefix="irrigation-scenario-http-") as directory:
        root = Path(directory)
        with running(server, root, "--ephemeral", "--fixture", fixture) as (_, output):
            sim = int(re.search(r"Simulator UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            assert request(sim, "/scenarios/catalog", expected=503)["error"] == "scenario_service_unavailable"
            assert request(sim, "/scenarios/run", {}, 503)["error"] == "scenario_service_unavailable"
        with running(server, root, "--ephemeral", "--fixture", fixture, "--scenario-jobs") as (_, output):
            wc = int(re.search(r"WC UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            sim = int(re.search(r"Simulator UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            catalog = request(sim, "/scenarios/catalog")
            assert catalog["scope"] == "isolated_headless_model" and not catalog["physical_qualification"]
            assets = {item["id"]: item for item in catalog["scenarios"]}
            generation = catalog["generation"]
            request(sim, "/scenarios/run", {}, 400)
            request(sim, "/scenarios/run", {"scenario_id": "../default", "catalog_generation": generation}, 404)
            request(sim, "/scenarios/run", {"scenario_id": "sc001-drop-delivery-ack", "catalog_generation": "stale"}, 409)
            request(sim, "/control", {"action": "pause"})
            initial = request(wc, "/control/run")["run"]
            engine_before = request(sim, "/engine")
            results = []
            for selected in ("sc001-drop-delivery-ack", "sc002-corrupt-control-frame"):
                if selected not in assets:
                    # Stable declared IDs are not selection paths; discover the exact registered file.
                    wanted = "SC001" if not results else "SC002"
                    selected = next(key for key, value in assets.items() if value["declared_id"] == wanted)
                started = request(sim, "/scenarios/run", {"scenario_id": selected, "catalog_generation": generation}, 202)
                assert started["scenario_id"] == selected and started["fixture_digest"] == assets[selected]["digest"]
                assert started["progress_known"] is False
                result = done(sim, started["job_id"])
                assert result["state"] == "passed" and result["result_verified"], result
                assert not result["shared_owner_coverage"] and not result["physical_qualification"]
                report = json.loads(bytes.fromhex(result["output_hex"]).decode())
                assert report["scenario"] == assets[selected]["declared_id"] and report["passed"] is True
                assert len(report["assertions"]) == assets[selected]["assertions"]
                results.append(result)
            assert results[0]["job_id"] != results[1]["job_id"]
            assert results[0]["fixture_digest"] != results[1]["fixture_digest"]
            request(sim, "/scenarios/cancel", {"job_id": results[0]["job_id"]}, 404)
            assert request(wc, "/control/run")["run"] == initial
            engine_after = request(sim, "/engine")
            assert engine_after["generation"] == engine_before["generation"], "child reset the live HAL/world"
            assert engine_after["now_us"] == engine_before["now_us"], "a job/status read advanced the paused live world"

        profile = json.loads(Path(example).read_text())
        profile["clean_model_session_qualified"] = True
        profile["clock_bytes"] = 32768
        profile["flow_observation"] = {"meter_qualified": True, "quiet_us": "100000", "max_age_us": "50000"}
        profile["devices"] = [{"role": "pc", "serial": 2147483649, "address": 5},
                              {"role": "vc", "serial": 1, "address": 1}]
        profile["zones"] = [profile["zones"][0]]
        profile_file = root / "profile.json"; profile_file.write_text(json.dumps(profile))
        namespace = root / "owner"
        with running(server, root, "--state-dir", str(namespace), "--control-profile", str(profile_file),
                     "--fixture", fixture, "--provision-control", "--scenario-jobs") as (_, output):
            wc = int(re.search(r"WC UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            sim = int(re.search(r"Simulator UI \+ API listening on http://[^:]+:(\d+)", output)[1])
            zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                    "outlet": 0, "plant_count": 1, "network": 2, "policy": 0, "basis": 0}
            request(wc, "/config/owner/zones", {"expected_revision": "0", "zone": zone})
            ready_by = time.monotonic() + 3
            while True:
                code, state = request(wc, "/control/arm", {"expected_revision": "1"}, None)
                if code == 200:
                    break
                assert code == 409 and time.monotonic() < ready_by, state
                time.sleep(0.01)
            before = request(wc, "/control/run")["run"]
            catalog = request(sim, "/scenarios/catalog"); asset = catalog["scenarios"][0]
            request(sim, "/scenarios/run", {"scenario_id": asset["id"], "catalog_generation": catalog["generation"]}, 409)
            assert request(wc, "/control/run")["run"] == before, "model start implicitly stopped the owner"
            deadline = time.monotonic() + 4
            while True:
                conn = http.client.HTTPConnection("127.0.0.1", wc, timeout=5)
                conn.request("POST", "/api/v1/control/clean-close", json.dumps({
                    "expected_revision": "1", "desired_enable_on_restart": False}), {"Content-Type": "application/json"})
                response = conn.getresponse(); state = json.loads(response.read()); code = response.status; conn.close()
                if code == 200:
                    break
                assert code == 409 and time.monotonic() < deadline, state
                time.sleep(0.02)
            frozen = request(wc, "/control/run")["run"]
            budget = request(wc, "/budget")
            clock = request(wc, "/status")
            started = request(sim, "/scenarios/run", {"scenario_id": asset["id"], "catalog_generation": catalog["generation"]}, 202)
            assert done(sim, started["job_id"])["result_verified"]
            assert request(wc, "/control/run")["run"] == frozen
            assert request(wc, "/budget") == budget
            assert request(wc, "/status")["time_valid"] == clock["time_valid"]
            assert not request(wc, "/control/readiness?zone_id=1")["selected_zone"]["armed"]
    print("Requested fixture identity, exact verdicts, job scoping, isolated HAL and no owner re-enable passed.")


if __name__ == "__main__":
    main()
