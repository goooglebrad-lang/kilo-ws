"""Bounded live FIFO/deadline evidence and atomic queued-only cancellation."""

import json
import sys
import tempfile
import time
from pathlib import Path

from test_host_owner_http import poll, port, request
from test_host_persist_startup import running


def inspect_queue(number):
    value = request(number, "/api/v1/operations/queue")
    assert value["source"] == "owner" and value["read_only"] and not value["permission"], value
    assert value["time_basis"] == "live_owner_run_monotonic_us_not_utc", value
    assert value["civil_time_basis"] == "original_local_calendar_epoch_s_not_utc", value
    assert value["waiting_capacity"] == value["durable_live_capacity"] == 4, value
    assert value["waiting_count"] == len(value["waiting"]) <= 4, value
    ids = [row["id"] for row in value["waiting"]]
    assert len(ids) == len(set(ids)) and all(int(item) > 0 for item in ids), value
    assert [row["position"] for row in value["waiting"]] == list(range(1, len(ids) + 1)), value
    if value["active"]:
        assert value["active"]["id"] not in ids, value
    assert value["durable_live_count"] <= 4, value
    for row in value["waiting"] + ([value["active"]] if value["active"] else []):
        assert row["requested_ul"] == "200000", row
        if value["monotonic_valid"]:
            observed, deadline = int(value["observed_at_us"]), int(row["deadline_us"])
            assert row["deadline_reached"] == (observed >= deadline), (value, row)
            assert int(row["remaining_at_observation_us"]) == max(0, deadline - observed), (value, row)
        else:
            assert row["deadline_reached"] is None and row["remaining_at_observation_us"] is None, row
    return value


def main():
    server, fixture, example = (str(Path(arg).resolve()) for arg in sys.argv[1:4])
    with tempfile.TemporaryDirectory(prefix="irrigation-live-queue-") as name:
        root = Path(name)
        data = json.loads(Path(example).read_text(encoding="utf-8"))
        data["flow_observation"] = {"meter_qualified": True, "quiet_us": "100000", "max_age_us": "50000"}
        data["clean_model_session_qualified"] = True
        profile = root / "profile.json"
        profile.write_text(json.dumps(data), encoding="utf-8")
        args = ("--state-dir", str(root), "--fixture", fixture,
                "--control-profile", str(profile), "--provision-control")
        with running(server, root, *args) as (_, output):
            number = port(output)
            empty = inspect_queue(number)
            assert empty["active"] is None and not empty["waiting"], empty
            before = request(number, "/api/v1/budget")
            assert inspect_queue(number)["waiting_count"] == 0
            assert request(number, "/api/v1/budget") == before, "queue read changed water accounting"
            assert request(number, "/api/v1/operations/authority")["identity"] == empty["authority"]
            request(number, "/api/v1/operations/queue?offset=0", expected=400)
            for body in ({}, {"authority": empty["authority"], "id": "0"},
                         {"authority": empty["authority"].upper(), "id": "1"},
                         {"authority": empty["authority"], "id": 1},
                         {"authority": empty["authority"], "id": "1", "extra": True}):
                request(number, "/api/v1/operations/cancel-queued", body, expected=400)
            zone = {"id": "0", "pc_serial": 2147483649, "vc_serial": 1, "soil_serial": 1,
                    "outlet": 0, "plant_count": 4, "network": 2, "policy": 1, "basis": 1,
                    "dose_ul": "50000", "volume_limit_ul": "1000000", "max_runtime_us": "60000000",
                    "manual_dose_ul": "50000", "manual_basis": 1, "manual_max_runtime_us": "60000000",
                    "recurrence": {"kind": 3, "weekday_mask": 0, "n_days": 1, "day_of_month": 0,
                                   "anchor_epoch": str((int(time.time()) // 86400 + 366) * 86400),
                                   "hour": 0, "minute": 0, "window_minutes": 60}}
            request(number, "/api/v1/config/owner/zones", {"expected_revision": "0", "zone": zone})
            request(number, "/api/v1/control/arm", {"expected_revision": "1"})

            def admit(key):
                return request(number, "/api/v1/operations/start", {
                    "zone_id": "1", "expected_revision": "1", "idempotency_key": key * 32})

            first = admit("1")
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            second, third, fourth = admit("2"), admit("3"), admit("4")
            full = inspect_queue(number)
            assert full["active"]["id"] == first["id"], full
            assert [row["id"] for row in full["waiting"]] == [second["id"], third["id"], fourth["id"]], full
            assert full["durable_live_count"] == 4, full
            original = {row["id"]: row["deadline_us"] for row in full["waiting"]}
            repeated = inspect_queue(number)
            assert {row["id"]: row["deadline_us"] for row in repeated["waiting"]} == original
            water = request(number, "/api/v1/budget")
            request(number, "/api/v1/operations/cancel-queued", {"authority": "b" * 32, "id": third["id"]}, expected=409)
            assert request(number, "/api/v1/budget") == water, "stale authority changed accounting"
            rejected = request(number, "/api/v1/operations/cancel-queued", {
                "authority": full["authority"], "id": first["id"]}, expected=409)
            assert rejected["error"] == "not_queued", rejected
            assert request(number, "/api/v1/control")["pump"]["running"], "queued-only cancel stopped active work"

            def cancel(operation_id):
                result = request(number, "/api/v1/operations/cancel-queued", {
                    "authority": full["authority"], "id": operation_id})
                assert result == {"authority": full["authority"], "id": operation_id,
                                  "queued_cancellation": "committed", "physical_isolation_confirmed": False}, result
                return result

            cancel(third["id"])
            after = inspect_queue(number)
            assert [row["id"] for row in after["waiting"]] == [second["id"], fourth["id"]], after
            assert after["active"]["id"] == first["id"], after
            freed = request(number, "/api/v1/budget")
            assert int(freed["spendable_ul"]) == int(water["spendable_ul"]) + 200000, (water, freed)
            request(number, "/api/v1/operations/cancel-queued", {
                "authority": full["authority"], "id": third["id"]}, expected=409)
            assert request(number, "/api/v1/budget") == freed, "repeated cancellation credited twice"
            cancel(fourth["id"])

            # A row observed waiting may be active when confirmation reaches the owner.
            # The authority-bound operation must refuse, never reinterpret this as STOP.
            poll(number, "/api/v1/operations/queue",
                 lambda value: value["active"] is not None and value["active"]["id"] == second["id"], timeout=30)
            raced = request(number, "/api/v1/operations/cancel-queued", {
                "authority": full["authority"], "id": second["id"]}, expected=409)
            assert raced["error"] == "not_queued", raced
            poll(number, "/api/v1/control", lambda value: value["pump"]["running"])
            poll(number, "/api/v1/operations?id=" + second["id"], lambda value: value["phase"] == 10, timeout=30)
            for operation_id in (first["id"], second["id"]):
                assert request(number, "/api/v1/operations?id=" + operation_id)["outcome"] == 1
            ended = inspect_queue(number)
            assert ended["active"] is None and not ended["waiting"], ended
            request(number, "/api/v1/operations/cancel-queued", {
                "authority": ended["authority"], "id": second["id"]}, expected=409)
            emergency = request(number, "/api/v1/operations/abort", {})
            assert emergency["abort_requested"] and emergency["completion"] == "pending", emergency


if __name__ == "__main__":
    main()
