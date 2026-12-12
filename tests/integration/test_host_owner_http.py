"""SYS-T-008/009: real HTTP commits, killed server, fresh disarmed recovery."""

import http.client
import json
import re
import sys
import tempfile
import time
from pathlib import Path

from test_host_persist_startup import running, stop


def port(output):
    return int(re.search(r"WC UI \+ API listening on http://127\.0\.0\.1:(\d+)", output)[1])


def request(number, path, body=None, expected=200):
    deadline = time.monotonic() + 3
    while True:
        result = request_once(number, path, body)
        status, raw = result
        if (expected == 200 and path == "/api/v1/operations/start" and body and
                body.get("idempotency_key") and status == 409 and
                json.loads(raw).get("error") == "suspended" and time.monotonic() < deadline):
            # A first network observation now requires elapsed time, not a GET tick.
            time.sleep(0.02)
            continue
        assert status == expected, (path, status, raw)
        return json.loads(raw)


def request_once(number, path, body):
    connection = http.client.HTTPConnection("127.0.0.1", number, timeout=3)
    try:
        payload = None if body is None else json.dumps(body, separators=(",", ":"))
        connection.request("GET" if body is None else "POST", path, payload,
                           {"Content-Type": "application/json"} if body is not None else {})
        response = connection.getresponse()
        raw = response.read().decode()
        return response.status, raw
    finally:
        connection.close()


def poll(number, path, predicate, timeout=10):
    deadline = time.monotonic() + timeout
    while True:
        result = request(number, path)
        if predicate(result):
            return result
        remaining = deadline - time.monotonic()
        assert remaining > 0, ("timed out", path, timeout, result)
        time.sleep(min(0.02, remaining))


def assert_request_only(result, command):
    assert result[f"{command}_requested"] and result["completion"] == "pending", result
    for field in ("success", "completed", "closed", "isolated", "isolation_quality", "outcome"):
        assert field not in result, ("request response overclaims completion/isolation", result)


def main():
    server = str(Path(sys.argv[1]).resolve())
    fixture = str(Path(sys.argv[2]).resolve())
    example = Path(sys.argv[3]).resolve()
    with tempfile.TemporaryDirectory(prefix="irrigation-http-owner-") as name:
        root = Path(name)
        profile = root / "profile.json"
        data = json.loads(example.read_text(encoding="utf-8"))
        # Exercise optional checkpoint attachment on interrupted-operation recovery.
        data["clock_bytes"] = 32768
        data["devices"].append({"role": "vc", "serial": 2, "address": 2})
        data["zones"].append({**data["zones"][0], "zone_id": "2", "destination": 1,
                              "vc_serial": 2, "soil_serial": 2})
        profile.write_text(json.dumps(data), encoding="utf-8")
        args = ("--state-dir", str(root), "--fixture", fixture,
                "--control-profile", str(profile))
        zone = {
            "id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
            "outlet": 0, "plant_count": 4, "network": 2, "policy": 1, "basis": 1,
            "dose_ul": "50000", "volume_limit_ul": "1000000", "max_runtime_us": "60000000",
            "manual_dose_ul": "50000", "manual_basis": 1, "manual_max_runtime_us": "60000000",
            "recurrence": {"kind": 3, "weekday_mask": 0, "n_days": 1, "day_of_month": 0,
                           "anchor_epoch": str((int(time.time()) // 86400 + 366) * 86400),
                           "hour": 0, "minute": 0, "window_minutes": 60},
        }
        with running(server, root, *args, "--provision-control") as (process, output):
            number = port(output)
            initial = request(number, "/api/v1/config/owner")
            assert initial["durable"] and initial["ready"] and initial["revision"] == "0"
            water = request(number, "/api/v1/budget")
            assert water["tank_known"] and water["inventory_ul"] == "10000000"
            assert water["spendable_ul"] == "9000000" and water["profile_id"] == "1"
            result = request(number, "/api/v1/config/owner/zones",
                             {"expected_revision": "0", "zone": zone})
            assert result["revision"] == "1" and result["effective_revision"] == "1", result
            zone["id"] = "1"
            request(number, "/api/v1/config/owner/zones",
                    {"expected_revision": "0", "zone": zone}, expected=409)
            result = request(number, "/api/v1/config/owner/zones",
                             {"expected_revision": "1", "zone": zone})
            assert result["revision"] == "1", "no-op advanced revision"
            unrelated = {"id": "0", "pc_serial": 2147483649, "vc_serial": 2,
                         "soil_serial": 2, "outlet": 0, "plant_count": 1,
                         "network": 2, "policy": 0, "basis": 0}
            result = request(number, "/api/v1/config/owner/zones",
                             {"expected_revision": "1", "zone": unrelated})
            assert result["revision"] == "2" and result["effective_revision"] == "2"
            for path, body in (("/api/v1/config/watering", {"portion_ml": 1}),
                               ("/api/v1/control/pump", {"run": True}),
                               ("/api/v1/config/zones/add", {"line_id": 1})):
                request(number, path, body, expected=409)
            request(number, "/api/v1/control/arm", {"expected_revision": "0"}, expected=409)
            # The acknowledged typed commit, not a compatibility snapshot, owns bytes.
            assert (root / "control-config.bin").is_file()
            assert not (root / "wc_state.json").exists(), "test reached periodic snapshot"
            stop(process, kill=True)
            assert process.returncode < 0

        # This field is a one-time explicit provisioning input, never a refill.
        data["budget"]["initial_inventory_ul"] = "50000000"
        profile.write_text(json.dumps(data), encoding="utf-8")
        with running(server, root, *args) as (process, output):
            number = port(output)
            water = request(number, "/api/v1/budget")
            assert water["inventory_ul"] == "10000000" and water["spendable_ul"] == "9000000"
            recovered = request(number, "/api/v1/config/owner/zones")
            assert recovered["revision"] == "2" and recovered["effective_revision"] == "2"
            assert recovered["total"] == 2 and recovered["zones"][0]["plant_count"] == 4
            assert recovered["zones"][0]["dose_ul"] == "50000"
            assert not request(number, "/api/v1/watering/status")["active"]
            clock = request(number, "/api/v1/status")
            assert clock["time_valid"] and clock["time_source"] == "manual", clock
            assert clock["time_age_us"] >= 0 and clock["time_uncertainty_us"] >= 0, clock
            run_before_readiness = request(number, "/api/v1/control/run")["run"]
            for _ in range(3):
                diagnostic = request(number, "/api/v1/control/readiness?zone_id=1")
                assert diagnostic["readable"] and diagnostic["effective_revision"] == "2", diagnostic
                assert int(diagnostic["observed_at_us"]) >= 0, diagnostic
                assert not diagnostic["eligibility_complete"] and not diagnostic["admission_eligible"], diagnostic
                assert not diagnostic["selected_zone"]["armed"], diagnostic
                assert "zone_disarmed" in {r["code"] for r in diagnostic["selected_zone"]["reasons"]}, diagnostic
            assert request(number, "/api/v1/control/run")["run"] == run_before_readiness
            unknown = request(number, "/api/v1/control/readiness?zone_id=999")
            assert not unknown["selected_zone"]["exists"], unknown
            assert request(number, "/api/v1/control/readiness?zone_id=01", expected=400)["reason"] == "invalid_request"
            request(number, "/api/v1/control/arm", {"expected_revision": "2"})
            request(number, "/api/v1/watering/start", {"vc_serial": "VC-0001"}, expected=409)
            intent = {"zone_id": "1", "expected_revision": "2",
                      "idempotency_key": "fedcba9876543210fedcba9876543210"}
            admitted = request(number, "/api/v1/operations/start", intent)
            operation_id = admitted["id"]
            assert admitted["new_admission"] and not admitted["duplicate"]
            assert admitted["requested_ul"] == "200000", admitted
            assert admitted["reserved_ul"] == "200000", "ADMIT lacks an actual shared reservation"
            assert admitted["effective_revision"] == "2", "unrelated-zone edit left stale admission revision"
            reserved = request(number, "/api/v1/budget")
            assert reserved["inventory_ul"] == "10000000" and reserved["spendable_ul"] == "8800000"
            repeated = request(number, "/api/v1/operations/start", intent)
            assert repeated["id"] == operation_id and repeated["duplicate"]
            assert not repeated["new_admission"]
            unchanged = request(number, "/api/v1/budget")
            assert unchanged["spendable_ul"] == reserved["spendable_ul"], "retry reserved water twice"
            request(number, "/api/v1/operations/start", {**intent, "expected_revision": "3"}, expected=409)
            assert request(number, f"/api/v1/operations?id={operation_id}")["id"] == operation_id
            # Bounded observation of the real network's physical pump output,
            # not merely a controller queue flag or an acknowledgement.
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            # Inspect saved and unsaved policy while real model output is active.
            # Validation must not enter the mutation/disarm/rebind path.
            inspection_config = request(number, "/api/v1/config/owner/zones")
            saved_zone = next(zone for zone in inspection_config["zones"] if zone["id"] == "1")
            draft_zone = json.loads(json.dumps(saved_zone))
            draft_zone["moisture"].pop("dose_ul", None)  # Derived readback field is not writable.
            validation = request(number, "/api/v1/config/owner/validate", {
                "expected_revision": inspection_config["revision"], "zone": draft_zone})
            assert validation["valid"] and not validation["permission"] and not validation["reservation"], validation
            assert validation["revision"] == inspection_config["revision"] and validation["effective_dose_ul"] == "200000", validation
            explanation = request(number, "/api/v1/config/owner/explain?zone_id=1&expected_revision=" + inspection_config["revision"])
            assert explanation["zone"] == saved_zone and explanation["effective_dose_ul"] == "200000", explanation
            assert explanation["plant_multiplier"] == 4 and not explanation["permission"], explanation
            assert explanation["classifications"]["presence_history"] == "unsupported", explanation
            bad_zone = json.loads(json.dumps(draft_zone))
            bad_zone["max_runtime_us"] = str(int(saved_zone["recurrence"]["window_minutes"]) * 60 * 1000000 + 1)
            rejected_draft = request(number, "/api/v1/config/owner/validate", {
                "expected_revision": inspection_config["revision"], "zone": bad_zone})
            assert not rejected_draft["valid"] and rejected_draft["field"] and rejected_draft["reason"], rejected_draft
            assert not rejected_draft["permission"] and not rejected_draft["reservation"], rejected_draft
            assert request(number, "/api/v1/config/owner/zones") == inspection_config
            assert request(number, "/api/v1/budget")["spendable_ul"] == reserved["spendable_ul"]
            assert request(number, "/api/v1/control")["pump"]["running"], "inspection disarmed active watering"
            assert request(number, "/api/v1/operations/authority")["retained_lookup"] is True
            lookup = request(number, "/api/v1/operations?id=" + operation_id)
            assert lookup["read_only"] and not lookup["permission"] and lookup["lookup_scope"] == "retained_journal", lookup
            assert not lookup["complete_history"] and lookup["id"] == operation_id, lookup
            absent = request(number, "/api/v1/operations?id=18446744073709551615", expected=404)
            assert absent["error"] == "not_retained", absent
            queued_intent = {**intent, "idempotency_key": "22222222222222222222222222222222"}
            queued = request(number, "/api/v1/operations/start", queued_intent)
            assert queued["new_admission"] and queued["phase"] == 2 and int(queued["id"]) > int(operation_id), queued
            queued_again = request(number, "/api/v1/operations/start", queued_intent)
            assert queued_again["duplicate"] and queued_again["id"] == queued["id"], queued_again
            waiting_budget = request(number, "/api/v1/budget")
            assert waiting_budget["spendable_ul"] == "8600000", waiting_budget
            queue_state = request(number, "/api/v1/control/readiness?zone_id=1")
            assert queue_state["busy"] and not queue_state["global_ready"], queue_state
            assert queue_state["queue"] == {"waiting": 1, "capacity": 4, "admitted": 2,
                "admission_capacity": 4, "has_capacity": True, "deadline_includes_wait": True}, queue_state
            request(number, "/api/v1/operations/stop", {"id": queued["id"]})
            cancelled = request(number, "/api/v1/operations?id=" + queued["id"])
            assert cancelled["phase"] == 10 and cancelled["outcome"] == 2, cancelled
            assert request(number, "/api/v1/budget")["spendable_ul"] == reserved["spendable_ul"]
            # Keep a distinct undispatched admission over the real process crash.
            queued_intent = {**intent, "idempotency_key": "55555555555555555555555555555555"}
            queued = request(number, "/api/v1/operations/start", queued_intent)
            assert queued["new_admission"] and queued["phase"] == 2, queued
            request(number, "/api/v1/operations/stop", {"id": "18446744073709551614"}, expected=404)
            assert request(number, "/api/v1/control")["pump"]["running"], "rejected admission/wrong-ID STOP affected active run"
            active_history = request(number, "/api/v1/operations/history?offset=0")
            assert active_history["source"] == "owner" and active_history["read_only"]
            assert active_history["coverage"] == "recent_owner_projection" and not active_history["complete_history"]
            assert active_history["entries"][0]["id"] == queued["id"]
            active_row = next(row for row in active_history["entries"] if row["id"] == operation_id)
            assert active_row["requested_ul"] == admitted["requested_ul"]
            assert active_history["authority"] == request(number, "/api/v1/budget")["authority"]
            assert request(number, "/api/v1/operations/history?offset=1", expected=400)["error"] == "invalid_query"
            stop(process, kill=True)

        with running(server, root, *args) as (_, output):
            number = port(output)
            assert request(number, "/api/v1/config/owner")["revision"] == "2"
            assert not request(number, "/api/v1/watering/status")["active"]
            assert not request(number, "/api/v1/control")["pump"]["running"]
            water = request(number, "/api/v1/budget")
            assert water["uncertain"] and not water["tank_known"] and water["inventory_ul"] is None
            assert water["spendable_ul"] == "0"
            assert int(water["conservative_inventory_ul"]) <= 10000000, "restart refilled uncertain water"
            repeated = request(number, "/api/v1/operations/start", intent)
            assert repeated["id"] == operation_id and repeated["duplicate"]
            assert repeated["phase"] == 10, "recovered operation must be terminal, not replayed"
            assert repeated["outcome"] == 4, "interrupted physical delivery must remain uncertain"
            cancelled_queue = request(number, "/api/v1/operations/start", queued_intent)
            assert cancelled_queue["id"] == queued["id"] and cancelled_queue["duplicate"], cancelled_queue
            assert cancelled_queue["phase"] == 10 and cancelled_queue["outcome"] == 2, cancelled_queue
            assert cancelled_queue["uncertain_ul"] == "0", cancelled_queue
            recovered_history = request(number, "/api/v1/operations/history")
            retained = next(row for row in recovered_history["entries"] if row["id"] == operation_id)
            assert retained["outcome"] == 4 and retained["phase"] == 10
            assert retained["requested_ul"] == repeated["requested_ul"]
            assert retained["common_meter_ul"] == repeated["common_meter_ul"]
            assert recovered_history["authority"] == active_history["authority"]
            assert request(number, "/api/v1/operations/history?offset=0&generation=" +
                           active_history["generation"], expected=409)["error"] == "snapshot_changed"
            request(number, "/api/v1/operations/start",
                    {**intent, "idempotency_key": "123456789abcdef0123456789abcdef0"}, expected=409)
            request(number, "/api/v1/control/arm", {"expected_revision": "2"}, expected=409)

        data["budget"]["initial_inventory_ul"] = "10000000"
        profile.write_text(json.dumps(data), encoding="utf-8")
        stop_args = ("--state-dir", str(root / "stop-case"), "--fixture", fixture,
                     "--control-profile", str(profile), "--provision-control")
        with running(server, root, *stop_args) as (_, output):
            number = port(output)
            zone["id"] = "0"
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "1", "zone": unrelated})
            request(number, "/api/v1/control/arm", {"expected_revision": "2"})
            admitted = request(number, "/api/v1/operations/start", intent)
            assert admitted["effective_revision"] == "2"
            repeated = request(number, "/api/v1/operations/start", intent)
            assert repeated["duplicate"] and repeated["id"] == admitted["id"]
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            run_before = request(number, "/api/v1/control/run")["run"]
            assert run_before["owned"] and not run_before["revoked"], run_before
            legacy = request(number, "/api/v1/watering/stop",
                             {"vc_serial": "VC-0001"}, expected=409)
            assert legacy["error"] == "operation_id_required", legacy
            assert legacy["endpoint"] == "/api/v1/operations/stop", legacy
            request(number, "/api/v1/operations/stop", {"id": "18446744073709551614"}, expected=404)
            assert request(number, "/api/v1/control")["pump"]["running"], "legacy/wrong-ID STOP stopped active run"
            stopped = request(number, "/api/v1/operations/stop", {"id": admitted["id"]})
            assert_request_only(stopped, "stop")
            terminal = poll(number, f"/api/v1/operations?id={admitted['id']}",
                            lambda value: value["phase"] == 10)
            assert terminal["outcome"] in (2, 3, 4), "interrupted watering reported success"
            assert not request(number, "/api/v1/control")["pump"]["running"]
            run_after = request(number, "/api/v1/control/run")["run"]
            assert run_after["owned"] and not run_after["revoked"], run_after
            assert run_after["run_token_highwater"] == run_before["run_token_highwater"], run_after

        abort_args = ("--state-dir", str(root / "abort-case"), "--fixture", fixture,
                      "--control-profile", str(profile))
        abort_intent = {**intent, "expected_revision": "1"}
        with running(server, root, *abort_args, "--provision-control") as (process, output):
            number = port(output)
            zone["id"] = "0"
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})
            admitted = request(number, "/api/v1/operations/start", abort_intent)
            aborted_id = admitted["id"]
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            for _ in range(2):
                aborted = request(number, "/api/v1/operations/abort", {})
                assert_request_only(aborted, "abort")
                assert aborted["control_suspended"] and aborted["durable"], aborted
                assert aborted["durable_result"] == 0, aborted
                assert isinstance(aborted["recovery_required"], bool), aborted
                assert isinstance(aborted["recovery_commands_pending"], bool), aborted
                revoked = request(number, "/api/v1/control/run")["run"]
                assert revoked["phase"] == "revoked" and revoked["revoked"], revoked
                assert not revoked["closed_eligibility"] and not revoked["closed"], revoked
                inhibited = request(number, "/api/v1/control/readiness?zone_id=1")
                assert inhibited["run_revoked"] and inhibited["control_suspended"], inhibited
                assert {"run_revoked", "control_suspended"} <= {r["code"] for r in inhibited["reasons"]}, inhibited
            refused = request(number, "/api/v1/operations/start",
                              {**abort_intent, "idempotency_key": "33333333333333333333333333333333"},
                              expected=409)
            assert not refused.get("new_admission", False), refused
            retained = request(number, f"/api/v1/operations?id={aborted_id}")
            assert retained["id"] == aborted_id and retained["outcome"] != 1, retained
            # Kill without a clean close: acknowledged revocation itself must survive.
            stop(process, kill=True)
            assert process.returncode < 0

        with running(server, root, *abort_args) as (_, output):
            number = port(output)
            revoked = request(number, "/api/v1/control/run")["run"]
            assert revoked["phase"] == "revoked" and revoked["revoked"], revoked
            assert not revoked["closed_eligibility"] and not revoked["owned"], revoked
            assert not request(number, "/api/v1/control")["pump"]["running"]
            retained = request(number, f"/api/v1/operations?id={aborted_id}")
            assert retained["phase"] == 10 and retained["outcome"] != 1, retained
            request(number, "/api/v1/operations/start",
                    {**abort_intent, "idempotency_key": "44444444444444444444444444444444"}, expected=409)
            request(number, "/api/v1/control/arm", {"expected_revision": "1"}, expected=409)
            # Read-only confirmation; never attempt a clean-open or generic resume.
            assert request(number, "/api/v1/control/run")["run"]["revoked"]

        # Qualification is explicit and synthetic; the normal example leaves it
        # absent, so electrical acknowledgements alone never settle inventory.
        data["flow_observation"] = {"meter_qualified": True, "quiet_us": "100000",
                                    "max_age_us": "50000"}
        data["budget"]["initial_inventory_ul"] = "10000000"
        profile.write_text(json.dumps(data), encoding="utf-8")
        qualified_args = ("--state-dir", str(root / "qualified-flow"), "--fixture", fixture,
                          "--control-profile", str(profile), "--provision-control")
        with running(server, root, *qualified_args) as (_, output):
            number = port(output)
            zone["id"] = "0"
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})
            qualified_intent = {**intent, "expected_revision": "1"}
            admitted = request(number, "/api/v1/operations/start", qualified_intent)
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            second_intent = {**qualified_intent, "idempotency_key": "66666666666666666666666666666666"}
            second = request(number, "/api/v1/operations/start", second_intent)
            assert second["phase"] == 2 and second["new_admission"], second
            # The server advances on wall-clock ticks, independently of GETs.
            observation_timeout = (int(zone["max_runtime_us"]) +
                                   int(data["flow_observation"]["quiet_us"])) / 1_000_000 + 10
            def fifo_finished(snapshot):
                rows = {row["id"]: row for row in snapshot["entries"]}
                first_row, second_row = rows[admitted["id"]], rows[second["id"]]
                # One owner snapshot avoids a race between independent GETs.
                # Dispatch of the next operation follows the first durable terminal;
                # absent actual-start timestamps must remain unknown, not invented.
                if second_row["phase"] != 2:
                    assert first_row["phase"] == 10, (first_row, second_row)
                return first_row["phase"] == 10 and second_row["phase"] == 10

            poll(number, "/api/v1/operations/history", fifo_finished, timeout=observation_timeout)
            terminal = request(number, f"/api/v1/operations?id={admitted['id']}")
            assert terminal["outcome"] == 1 and terminal["isolation_quality"] == 2, terminal
            assert terminal["uncertain_ul"] == "0" and terminal["common_meter_ul"] is not None
            measured = int(terminal["common_meter_ul"])
            second_terminal = request(number, f"/api/v1/operations?id={second['id']}")
            assert second_terminal["outcome"] == 1 and second_terminal["isolation_quality"] == 2, second_terminal
            measured += int(second_terminal["common_meter_ul"])
            water = request(number, "/api/v1/budget")
            assert water["ready"] and water["tank_known"] and not water["uncertain"], water
            assert int(water["inventory_ul"]) == 10000000 - measured, water
            assert int(water["spendable_ul"]) == 9000000 - measured, water
            assert int(water["lifetime_conservative_charge_ul"]) == measured, water
            repeated = request(number, "/api/v1/operations/start", qualified_intent)
            assert repeated["duplicate"] and repeated["id"] == admitted["id"]
            assert request(number, "/api/v1/budget")["inventory_ul"] == water["inventory_ul"]

        del data["flow_observation"]
        data["budget"]["initial_inventory_ul"] = data["budget"]["reserve_ul"]
        profile.write_text(json.dumps(data), encoding="utf-8")
        poor_args = ("--state-dir", str(root / "reserve-only"), "--fixture", fixture,
                     "--control-profile", str(profile), "--provision-control")
        with running(server, root, *poor_args) as (_, output):
            number = port(output)
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})
            poor_intent = {**intent, "expected_revision": "1"}
            deadline = time.monotonic() + 3
            while True:
                rejected = request(number, "/api/v1/operations/start", poor_intent, expected=409)
                if rejected["error"] != "suspended":
                    break
                assert time.monotonic() < deadline, ("reserve-only owner never became ready", rejected)
                assert not rejected.get("new_admission", False), rejected
                time.sleep(0.02)
            assert rejected["error"] == "insufficient_water", rejected
            water = request(number, "/api/v1/budget")
            assert water["tank_known"] and water["spendable_ul"] == "0" and water["high_water_id"] == "0"
            assert not request(number, "/api/v1/control")["pump"]["running"]
    print("HTTP CAS/no-op/legacy-guard, keyed retries/readback, scoped STOP independence, durable repeated ABORT/revoked cold restart, SIGKILL recovery and qualified model settlement passed.")


if __name__ == "__main__":
    main()
