"""Actual-host clean checkpoints; explicit synthetic model, not physical qualification."""

import http.client
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from test_host_persist_startup import running, stop
from test_host_owner_http import port, request, request_once


PREFIX = "/api/v1"
WARMING = {"missing_session", "stale_session", "quiescence", "readiness", "clock"}
OBSERVATION_SECONDS = 4.0


def observation_window(seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        yield
        time.sleep(0.01)


def transition(number, action, body):
    """Unlike the shared strict helper, warming may return either 200 or 409."""
    connection = http.client.HTTPConnection("127.0.0.1", number, timeout=3)
    path = f"{PREFIX}/control/{action}"
    try:
        connection.request("POST", path, json.dumps(body), {"Content-Type": "application/json"})
        response = connection.getresponse()
        raw = response.read().decode()
        assert response.status in (200, 409), (path, response.status, raw)
        return response.status, json.loads(raw)
    finally:
        connection.close()


def close_when_ready(number, desired):
    for _ in observation_window(OBSERVATION_SECONDS):
        status, result = transition(number, "clean-close", {
            "expected_revision": "1", "desired_enable_on_restart": desired,
        })
        if status == 200:
            assert result["reason"] == "ok", result
            assert result["transition_acknowledged"] and result["durable_acknowledged"], result
            state = result["run"]
            assert state["closed"] and not state["owned"] and not state["revoked"], result
            assert state["phase"] == "closed" and state["closed_eligibility"], result
            assert state["close"]["desired_enable_on_restart"] is desired, result
            assert state["close"]["config_revision"] == "1", result
            assert state["close"]["budget_profile_id"] == "1", result
            assert state["close"]["policy_count"] == 1, result
            return state
        # Terminal readback can precede the next actual tick's policy flush.
        assert result["reason"] in WARMING | {"busy"}, result
        assert not result["transition_acknowledged"] and not result["durable_acknowledged"], result
        assert result["run"]["owned"] and not result["run"]["closed"], result
    raise AssertionError(f"CLOSE did not qualify within {OBSERVATION_SECONDS} seconds: {result}")


def closed_ticks(number, expected, count=20):
    for _ in range(count):
        result = request(number, f"{PREFIX}/control/run")
        state = result["run"]
        assert state["closed"] and not state["owned"] and not state["revoked"], result
        assert state["run_token_highwater"] == expected["run_token_highwater"], result
        assert state["previous_closed_token"] == expected["previous_closed_token"], result
        assert state["close"] == expected["close"], result
        assert not request(number, f"{PREFIX}/control")["pump"]["running"]
        assert not request(number, f"{PREFIX}/watering/status")["active"]
        time.sleep(0.01)


def budget(number):
    water = request(number, f"{PREFIX}/budget")
    assert water["tank_known"] and not water["uncertain"], water
    assert water["profile_id"] == "1", water
    return water


def retained(number, zones, water, operations):
    assert request(number, f"{PREFIX}/config/owner")["revision"] == "1"
    assert request(number, f"{PREFIX}/config/owner/zones") == zones
    # CLOSED cold recovery stages its time rebase until OPEN; readiness is not inventory.
    expected = {key: value for key, value in water.items() if key != "ready"}
    assert {key: value for key, value in budget(number).items() if key != "ready"} == expected, \
        "cold restart, compaction or retry changed known budget"
    assert not request(number, f"{PREFIX}/watering/status")["active"]
    assert not request(number, f"{PREFIX}/control")["pump"]["running"]
    for intent, terminal in operations:
        readback = request(number, f"{PREFIX}/operations?id={terminal['id']}")
        assert readback["id"] == terminal["id"] and readback["phase"] == 10, readback
        assert readback["outcome"] == 1 and readback["isolation_quality"] == 2, readback
        repeated = request(number, f"{PREFIX}/operations/start", intent)
        assert repeated["duplicate"] and not repeated["new_admission"], repeated
        for field in ("id", "phase", "outcome", "isolation_quality", "common_meter_ul", "uncertain_ul"):
            assert repeated[field] == terminal[field], (field, repeated, terminal)
    assert {key: value for key, value in budget(number).items() if key != "ready"} == expected, \
        "old idempotency key drew or reserved water again"
    assert not request(number, f"{PREFIX}/control")["pump"]["running"]


def deliver(number, key, operations, busy_close=False):
    before = budget(number)
    assert before["ready"], before
    intent = {"zone_id": "1", "expected_revision": "1", "idempotency_key": key}
    admitted = request(number, f"{PREFIX}/operations/start", intent)
    assert admitted["new_admission"] and not admitted["duplicate"], admitted
    assert admitted["requested_ul"] == "5000" and admitted["reserved_ul"] == "5000", admitted
    if operations:
        assert int(admitted["id"]) > int(operations[-1][1]["id"]), admitted
    for _ in observation_window(OBSERVATION_SECONDS):
        if request(number, f"{PREFIX}/control")["pump"]["running"]:
            break
    else:
        raise AssertionError(f"operation never reached actual PC pump output: {admitted}")
    if busy_close:
        status, denied = transition(number, "clean-close", {
            "expected_revision": "1", "desired_enable_on_restart": True,
        })
        assert status == 409 and denied["reason"] == "busy", denied
        assert not denied["transition_acknowledged"] and not denied["durable_acknowledged"], denied
        assert denied["run"]["owned"] and not denied["run"]["closed"], denied
        assert request(number, f"{PREFIX}/control")["pump"]["running"], "busy CLOSE stopped delivery"
        assert request(number, f"{PREFIX}/watering/status")["active"], "busy CLOSE cancelled job"
    # Polling observes time; it must not advance the controller's clock.
    for _ in observation_window(61.1):
        terminal = request(number, f"{PREFIX}/operations?id={admitted['id']}")
        if terminal["phase"] == 10:
            break
    else:
        raise AssertionError(f"real qualified operation never completed: {terminal}")
    assert terminal["outcome"] == 1 and terminal["isolation_quality"] == 2, terminal
    assert terminal["uncertain_ul"] == "0" and terminal["common_meter_ul"] is not None, terminal
    measured = int(terminal["common_meter_ul"])
    assert measured > 0, terminal
    after = budget(number)
    assert after["ready"], after
    assert int(after["inventory_ul"]) == int(before["inventory_ul"]) - measured, after
    assert int(after["spendable_ul"]) == int(before["spendable_ul"]) - measured, after
    assert int(after["lifetime_conservative_charge_ul"]) == int(before["lifetime_conservative_charge_ul"]) + measured
    operations.append((intent, terminal))
    return after


def compact(server, directory, state, profile):
    protected = (state / "control-config.bin", state / "control-clock.bin", profile)
    original = {path: path.read_bytes() for path in protected}
    result = subprocess.run(
        [server, "--state-dir", str(state), "--control-profile", str(profile), "--compact-control"],
        cwd=directory, capture_output=True, text=True, timeout=15,
    )
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    assert "Control journal compacted:" in result.stdout, result.stdout
    assert "listening on" not in result.stdout and "snapshot restored" not in result.stdout
    # Zero reclaimed bytes is valid when the safe publication retains every fact.
    assert all(path.read_bytes() == value for path, value in original.items())


def main():
    server, fixture, example = (str(Path(value).resolve()) for value in sys.argv[1:4])
    sandbox = Path("/tmp/kilo/clean-integration-host")
    sandbox.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="http-", dir=sandbox) as name:
        root = Path(name)
        profile = root / "profile.json"
        data = json.loads(Path(example).read_text(encoding="utf-8"))
        data["clock_bytes"] = 32768
        data["flow_observation"] = {"meter_qualified": True, "quiet_us": "100000", "max_age_us": "50000"}
        data["clean_model_session_qualified"] = True
        data["devices"] = [{"role": "pc", "serial": 2147483649, "address": 5},
                           {"role": "vc", "serial": 1, "address": 1}]
        data["zones"] = [data["zones"][0]]
        data["budget"].update(initial_inventory_ul="10000000", capacity_ul="50000000", reserve_ul="1000000")
        profile.write_text(json.dumps(data), encoding="utf-8")
        state = root / "state"
        args = ("--state-dir", str(state), "--fixture", fixture, "--control-profile", str(profile))
        zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                "outlet": 0, "plant_count": 1, "network": 2, "policy": 1, "basis": 1,
                "dose_ul": "5000", "volume_limit_ul": "1000000", "max_runtime_us": "60000000",
                "manual_dose_ul": "5000", "manual_basis": 1, "manual_max_runtime_us": "60000000",
                "recurrence": {"kind": 3, "weekday_mask": 0, "n_days": 1, "day_of_month": 0,
                               "anchor_epoch": str((int(time.time()) // 86400 + 366) * 86400),
                               "hour": 0, "minute": 0, "window_minutes": 60}}
        operations = []
        with running(server, root, *args, "--provision-control") as (process, output):
            number = port(output)
            initial = budget(number)
            assert initial["inventory_ul"] == "10000000" and initial["spendable_ul"] == "9000000"
            configured = request(number, f"{PREFIX}/config/owner/zones", {"expected_revision": "0", "zone": zone})
            assert configured["revision"] == "1" and configured["effective_revision"] == "1", configured
            zones = request(number, f"{PREFIX}/config/owner/zones")
            assert zones["total"] == 1 and zones["zones"][0]["id"] == "1", zones
            request(number, f"{PREFIX}/control/arm", {"expected_revision": "1"})
            water = deliver(number, "00000000000000000000000000000001", operations, busy_close=True)
            closed = close_when_ready(number, True)
            assert closed["close"]["operation_id_highwater"] == operations[-1][1]["id"], closed
            closed_ticks(number, closed)
            retained(number, zones, water, operations)
            stop(process, kill=True)
            assert process.returncode < 0

        # Normal startup only, never provisioning/enabling/refilling. The fresh
        # qualified scope comes from the host provider, not any HTTP proof input.
        for cycle in range(3):
            if cycle:
                compact(server, root, state, profile)
            with running(server, root, *args) as (process, output):
                number = port(output)
                previous = closed
                for _ in observation_window(OBSERVATION_SECONDS):
                    opened = request(number, f"{PREFIX}/control/run")["run"]
                    if opened["owned"]:
                        break
                    assert opened["closed"] and not opened["revoked"], opened
                else:
                    raise AssertionError(f"qualified desired-enabled cold restart did not auto-open: {opened}")
                assert opened["phase"] == "open" and not opened["closed"] and not opened["revoked"], opened
                assert opened["guard_version"] == 2 and opened["config_revision"] == "1", opened
                assert int(opened["run_token_highwater"]) > int(previous["run_token_highwater"]), opened
                assert opened["previous_closed_token"] == previous["close"]["run_token"], opened
                assert opened["close"] == previous["close"], opened
                retained(number, zones, water, operations)
                water = deliver(number, f"{cycle + 2:032x}", operations)
                closed = close_when_ready(number, cycle != 2)
                assert closed["close"]["run_token"] == opened["run_token_highwater"], closed
                assert closed["close"]["operation_id_highwater"] == operations[-1][1]["id"], closed
                closed_ticks(number, closed)
                stop(process, kill=True)
                assert process.returncode < 0

        compact(server, root, state, profile)
        with running(server, root, *args) as (process, output):
            number = port(output)
            closed_ticks(number, closed, count=40)
            retained(number, zones, water, operations)
            denied = request(number, f"{PREFIX}/control/clean-open", {
                "expected_revision": "1", "explicit_enable": False,
            }, expected=409)
            assert denied["reason"] == "desired_disabled", denied
            opened = request(number, f"{PREFIX}/control/clean-open", {
                "expected_revision": "1", "explicit_enable": True,
            })
            assert opened["transition_acknowledged"] and opened["durable_acknowledged"], opened
            assert opened["run"]["owned"] and opened["run"]["guard_version"] == 2, opened
            assert int(opened["run"]["run_token_highwater"]) > int(closed["run_token_highwater"]), opened
            assert opened["run"]["previous_closed_token"] == closed["close"]["run_token"], opened
            closed = close_when_ready(number, True)
            closed_ticks(number, closed)
            request(number, f"{PREFIX}/watering/abort", {})
            revoked = request(number, f"{PREFIX}/control/run")["run"]
            assert revoked["revoked"] and not revoked["owned"] and not revoked["closed_eligibility"], revoked
            stop(process, kill=True)
            assert process.returncode < 0

        with running(server, root, *args) as (_, output):
            number = port(output)
            for _ in range(40):
                revoked = request(number, f"{PREFIX}/control/run")["run"]
                assert revoked["revoked"] and not revoked["owned"] and not revoked["closed_eligibility"], revoked
                assert revoked["run_token_highwater"] == closed["run_token_highwater"], revoked
            for _ in observation_window(OBSERVATION_SECONDS):
                status, raw = request_once(number, f"{PREFIX}/control/clean-open", {
                    "expected_revision": "1", "explicit_enable": True,
                })
                denied = json.loads(raw)
                assert denied["run"]["revoked"] and not denied["run"]["owned"], denied
                assert not denied["transition_acknowledged"] and not denied["durable_acknowledged"], denied
                if status == 503:
                    break
                assert status == 409 and denied["reason"] in WARMING, denied
            else:
                raise AssertionError(f"revoked cold OPEN never reached storage fence: {denied}")
            # Revoked cold history is fenced before a live store is attached.
            assert denied["reason"] == "storage_failure" and denied["run"]["revoked"], denied
            request(number, f"{PREFIX}/operations/start", {
                "zone_id": "1", "expected_revision": "1", "idempotency_key": "f" * 32,
            }, expected=409)
            retained(number, zones, water, operations)

        # Canonical profile identity alone is not model-session or meter proof.
        unqualified = dict(data)
        del unqualified["clean_model_session_qualified"]
        del unqualified["flow_observation"]
        unqualified_profile = root / "unqualified.json"
        unqualified_profile.write_text(json.dumps(unqualified), encoding="utf-8")
        with running(server, root, "--state-dir", str(root / "unqualified"), "--fixture", fixture,
                     "--control-profile", str(unqualified_profile), "--provision-control") as (_, output):
            number = port(output)
            request(number, f"{PREFIX}/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, f"{PREFIX}/control/arm", {"expected_revision": "1"})
            for _ in observation_window(OBSERVATION_SECONDS):
                status, denied = transition(number, "clean-close", {
                    "expected_revision": "1", "desired_enable_on_restart": True,
                })
                assert status == 409 and not denied["durable_acknowledged"] and not denied["run"]["closed"], denied
                if denied["reason"] in {"missing_session", "qualification"}:
                    break
                assert denied["reason"] in WARMING | {"busy"}, denied
            else:
                raise AssertionError(f"unqualified profile never reached qualification fence: {denied}")
            for _ in range(40):
                status, denied = transition(number, "clean-close", {
                    "expected_revision": "1", "desired_enable_on_restart": True,
                })
                assert status == 409 and denied["reason"] in {"missing_session", "qualification"}, denied
                assert not denied["durable_acknowledged"] and not denied["run"]["closed"], denied
            # The sole transition endpoint rejects raw session/proof fields.
            request(number, f"{PREFIX}/control/clean-close", {
                "expected_revision": "1", "desired_enable_on_restart": True,
                "session": {"qualified": True}, "proof": "synthetic",
            }, expected=400)
    print("Actual-host synthetic-qualified delivery, busy CLOSE, three cold auto-open cycles, "
          "offline compaction, retained keys/budget, desired-disabled and revoked restart, "
          "and unqualified-profile refusal passed.")


if __name__ == "__main__":
    main()
