"""Explicit idle crash recovery through real HTTP; synthetic model evidence only."""

import json
import sys
import tempfile
import time
from pathlib import Path

from test_clean_control_http import compact, observation_window, transition, WARMING
from test_host_owner_http import port, request
from test_host_persist_startup import running, stop


def disarmed(number, expected=None):
    state = request(number, "/api/v1/control/run")["run"]
    assert not state["owned"] and not state["revoked"], state
    assert not request(number, "/api/v1/control")["pump"]["running"]
    assert not request(number, "/api/v1/watering/status")["active"]
    if expected is not None:
        assert state["recovered"] and state["closed"], state
        assert not state["close"]["desired_enable_on_restart"], state
        assert state["close"] == expected["close"], (state, expected)
    return state


def main():
    server, fixture, example = (str(Path(value).resolve()) for value in sys.argv[1:4])
    with tempfile.TemporaryDirectory(prefix="idle-recovery-") as name:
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
        state_dir = root / "state"
        args = ("--state-dir", str(state_dir), "--fixture", fixture, "--control-profile", str(profile))
        zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                "outlet": 0, "plant_count": 1, "network": 2, "policy": 1, "basis": 1,
                "dose_ul": "50000", "volume_limit_ul": "1000000", "max_runtime_us": "60000000",
                "manual_dose_ul": "50000", "manual_basis": 1, "manual_max_runtime_us": "60000000",
                "recurrence": {"kind": 3, "weekday_mask": 0, "n_days": 1, "day_of_month": 0,
                               "anchor_epoch": str((int(time.time()) // 86400 + 366) * 86400),
                               "hour": 0, "minute": 0, "window_minutes": 60}}
        with running(server, root, *args, "--provision-control") as (process, output):
            number = port(output)
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})
            # Preserve supported idle edits after the v2 config-bound first guard.
            zone.update(id="1", dose_ul="60000")
            edited = request(number, "/api/v1/config/owner/zones", {"expected_revision": "1", "zone": zone})
            assert edited["revision"] == "2", edited
            request(number, "/api/v1/control/arm", {"expected_revision": "2"})
            opened = request(number, "/api/v1/control/run")["run"]
            assert opened["owned"] and opened["guard_version"] == 2, opened
            before = request(number, "/api/v1/budget")
            stop(process, kill=True)
            assert process.returncode < 0

        recovery = {"expected_revision": "2", "expected_run_token": opened["run_token_highwater"],
                    "expected_operation_highwater": opened["operation_id_highwater"]}
        with running(server, root, *args) as (process, output):
            number = port(output)
            for _ in range(10):
                crashed = disarmed(number)
                assert not crashed["closed"] and not crashed["recovered"], crashed
                time.sleep(0.01)
            status, denied = transition(number, "recover", {**recovery, "expected_revision": "0"})
            assert status == 409 and denied["reason"] == "stale_revision", denied
            for _ in observation_window(4):
                status, result = transition(number, "recover", recovery)
                if status == 200:
                    break
                assert result["reason"] in WARMING, result
            else:
                raise AssertionError(("idle recovery did not qualify", result))
            assert result["transition_acknowledged"] and result["durable_acknowledged"], result
            recovered = disarmed(number, result["run"])
            assert recovered["close"]["run_token"] == opened["run_token_highwater"], recovered
            assert recovered["close"]["operation_id_highwater"] == "0", recovered
            assert request(number, "/api/v1/budget")["inventory_ul"] == before["inventory_ul"]
            # Lost-response retry returns the committed immutable audit, without another record.
            audit_bytes = (state_dir / "control-operations.bin").read_bytes()
            status, retry = transition(number, "recover", recovery)
            assert status == 200 and retry["run"]["close"] == recovered["close"], retry
            assert (state_dir / "control-operations.bin").read_bytes() == audit_bytes
            stop(process, kill=True)

        compact(server, root, state_dir, profile)
        with running(server, root, *args) as (process, output):
            number = port(output)
            for _ in range(30):
                disarmed(number, recovered)
                time.sleep(0.01)
            status, retry = transition(number, "recover", recovery)
            assert status == 200 and retry["run"]["close"] == recovered["close"], retry
            status, denied = transition(number, "clean-open", {"expected_revision": "2", "explicit_enable": False})
            assert status == 409 and denied["reason"] == "desired_disabled", denied
            for _ in observation_window(4):
                status, result = transition(number, "clean-open", {"expected_revision": "2", "explicit_enable": True})
                if status == 200:
                    break
                assert result["reason"] in WARMING, result
            else:
                raise AssertionError(("separate explicit OPEN failed", result))
            assert result["run"]["owned"] and not result["run"]["recovered"], result
            assert int(result["run"]["run_token_highwater"]) > int(opened["run_token_highwater"]), result
            admitted = request(number, "/api/v1/operations/start", {
                "zone_id": "1", "expected_revision": "2", "idempotency_key": "00000000000000000000000000000031"})
            for _ in observation_window(4):
                if request(number, "/api/v1/control")["pump"]["running"]:
                    break
            else:
                raise AssertionError(("wet crash setup never reached pump", admitted))
            wet = request(number, "/api/v1/control/run")["run"]
            stop(process, kill=True)

        with running(server, root, *args) as (process, output):
            number = port(output)
            wet_request = {"expected_revision": "2", "expected_run_token": wet["run_token_highwater"],
                           "expected_operation_highwater": wet["operation_id_highwater"]}
            for _ in observation_window(0.5):
                status, denied = transition(number, "recover", wet_request)
                assert status == 409 and denied["reason"] == "recovery", denied
                assert not denied["transition_acknowledged"] and not denied["run"]["recovered"], denied
                assert not request(number, "/api/v1/control")["pump"]["running"]
            assert request(number, "/api/v1/budget")["uncertain"]
            stop(process, kill=True)
    print("idle SIGKILL recovery, immutable retry, compact/restart disarm, explicit OPEN, wet fencing: PASS")


if __name__ == "__main__":
    main()
