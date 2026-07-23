from __future__ import annotations

from datetime import datetime, timedelta, timezone
from concurrent.futures import ThreadPoolExecutor

import pytest
from fastapi.testclient import TestClient

from ai_server.app import db, main, pump


@pytest.fixture()
def isolated_db(tmp_path, monkeypatch):
    path = tmp_path / "pump.sqlite3"
    monkeypatch.setattr(db, "DB_PATH", path)
    db.init_db()
    return path


@pytest.fixture()
def client(isolated_db):
    return TestClient(main.app)


def _enable(client: TestClient, **extra):
    body = {"master_enabled": True, **extra}
    response = client.put(
        "/api/v1/pump/config?device_id=esp32",
        json=body,
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert response.status_code == 200, response.text
    return response.json()


def _prediction(probability: float = 0.95) -> dict:
    return {
        "current": {
            "model_ready": True,
            "need_watering_now": 1,
            "need_watering_probability": probability,
        },
        "future": {
            "future_model_ready": True,
            "soil_after_30m": 20.0,
            "soil_after_60m": 18.0,
            "need_watering_after_30m": True,
            "need_watering_after_60m": True,
        },
        "anomaly": {
            "anomaly_model_ready": True,
            "sensor_anomaly": False,
            "anomaly_score": -0.1,
        },
    }


def _three_recent(device_id: str = "esp32") -> list[dict]:
    now = datetime.now(timezone.utc)
    rows = []
    for index, soil in enumerate((20.2, 20.1, 20.0), start=1):
        rows.append(
            {
                "id": index,
                "device_id": device_id,
                "timestamp": (now - timedelta(seconds=(3 - index) * 2)).isoformat(),
                "temperature_c": 30.0,
                "air_humidity_pct": 60.0,
                "soil_percent": soil,
            }
        )
    return rows


def test_schema_defaults_are_fail_safe(isolated_db):
    cfg = db.get_pump_config("esp32")
    assert cfg["master_enabled"] is False
    assert cfg["auto_enabled"] is False
    assert cfg["shadow_mode"] is True
    assert "reservoir_check_enabled" not in cfg
    assert cfg["manual_max_seconds"] == 9.0
    assert cfg["auto_pulse_seconds"] == 3.0
    assert cfg["soak_seconds"] == 180
    assert cfg["max_auto_pulses"] == 3


def test_web_control_requires_no_pump_token(client):
    assert client.get("/api/v1/pump/config").status_code == 200
    response = client.put("/api/v1/pump/config", json={"master_enabled": True})
    assert response.status_code == 200, response.text


def test_manual_command_poll_and_idempotent_ack(client):
    _enable(client)
    payload = {
        "device_id": "esp32",
        "action": "run",
        "mode": "manual",
        "duration_seconds": 3,
    }
    headers = {
        "X-Pump-Token": "test-control-token",
        "Idempotency-Key": "manual-click-1",
    }
    created = client.post("/api/v1/pump/commands", json=payload, headers=headers)
    assert created.status_code == 200, created.text
    command_id = created.json()["command"]["id"]
    assert created.json()["created"] is True

    duplicate = client.post("/api/v1/pump/commands", json=payload, headers=headers)
    assert duplicate.status_code == 200
    assert duplicate.json()["created"] is False
    assert duplicate.json()["command"]["id"] == command_id

    first_poll = client.get("/api/v1/pump/commands/next?device_id=esp32").json()["command"]
    second_poll = client.get("/api/v1/pump/commands/next?device_id=esp32").json()["command"]
    assert first_poll == second_poll
    assert first_poll == {
        "id": command_id,
        "action": "run",
        "mode": "manual",
        "duration_ms": 3000,
        "expires_at": first_poll["expires_at"],
    }

    accepted = client.post(
        f"/api/v1/pump/commands/{command_id}/ack",
        json={"device_id": "esp32", "status": "accepted"},
    )
    assert accepted.status_code == 200
    assert client.get("/api/v1/pump/commands/next").json() == {"command": None}

    completed_payload = {
        "device_id": "esp32",
        "status": "completed",
        "actual_duration_ms": 2950,
    }
    assert client.post(f"/api/v1/pump/commands/{command_id}/ack", json=completed_payload).status_code == 200
    # Duplicate terminal ACK must not add runtime twice.
    assert client.post(f"/api/v1/pump/commands/{command_id}/ack", json=completed_payload).status_code == 200
    status = client.get("/api/v1/pump/status").json()
    assert status["daily_runtime_ms"] == 2950
    assert status["relay_on"] is False


def test_duration_limits_and_stop_is_always_allowed(client):
    _enable(client)
    too_short = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_ms": 499},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert too_short.status_code == 422
    too_long = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 10},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert too_long.status_code == 409
    assert "9" in too_long.json()["detail"]

    # Disable master, then STOP remains accepted and is finite (zero duration).
    client.put(
        "/api/v1/pump/config",
        json={"master_enabled": False},
        headers={"X-Pump-Token": "test-control-token"},
    )
    stopped = client.post(
        "/api/v1/pump/emergency-stop",
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert stopped.status_code == 200
    assert stopped.json()["command"]["action"] == "stop"
    assert stopped.json()["command"]["duration_ms"] == 0

    body_stop = client.post(
        "/api/v1/pump/emergency-stop",
        json={"device_id": "esp32"},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert body_stop.status_code == 200


def test_device_endpoints_require_no_api_key(client):
    assert client.get("/api/v1/pump/commands/next").status_code == 200
    response = client.post(
        "/api/v1/pump/status",
        json={
            "relay_on": False,
            "pump_state": "disabled",
            "control_enabled": False,
            "daily_runtime_ms": 0,
        },
    )
    assert response.status_code == 200
    assert "reservoir_check_enabled" not in response.json()["state"]


def test_device_status_explicit_null_clears_stale_fields(client):
    first = client.post(
        "/api/v1/pump/status",
        json={
            "relay_on": False,
            "active_command_id": "old-command",
            "active_until": datetime.now(timezone.utc).isoformat(),
            "last_error": "old error",
        },
    )
    assert first.status_code == 200
    cleared = client.post(
        "/api/v1/pump/status",
        json={
            "relay_on": False,
            "active_command_id": None,
            "active_until": None,
            "last_error": None,
        },
    )
    assert cleared.status_code == 200
    state = cleared.json()["state"]
    assert state["active_command_id"] is None
    assert state["active_until"] is None
    assert state["last_error"] is None


def test_local_esp32_manual_run_is_independent_from_remote_master(client):
    response = client.post(
        "/api/v1/pump/status",
        json={
            "device_id": "esp32",
            "relay_on": True,
            "mode": "local",
            "pump_state": "running",
            "control_enabled": False,
            "active_command_id": "local-web-123",
            "remaining_ms": 3000,
            "daily_runtime_ms": 3000,
        },
    )
    assert response.status_code == 200, response.text
    assert response.json()["state"]["mode"] == "local"
    assert db.pending_pump_command("esp32") is None


def test_edge_auto_failover_run_is_not_emergency_stopped_by_server(client):
    response = client.post(
        "/api/v1/pump/status",
        json={
            "device_id": "esp32",
            "relay_on": True,
            "mode": "edge_auto",
            "pump_state": "running",
            "control_enabled": False,
            "active_command_id": "edge-ai-123",
            "remaining_ms": 2500,
            "daily_runtime_ms": 3000,
        },
    )
    assert response.status_code == 200, response.text
    assert response.json()["state"]["mode"] == "edge_auto"
    assert db.pending_pump_command("esp32") is None


def test_local_pump_test_is_forwarded_without_daily_server_command(client, monkeypatch):
    main._pump_device_hosts["esp32"] = "192.0.2.10"
    monkeypatch.setattr(
        main,
        "_post_pump_test_to_device",
        lambda host: {
            "accepted": True,
            "test_duration_ms": 3000,
            "counts_against_daily_limit": False,
        },
    )
    try:
        response = client.post("/api/v1/pump/test?device_id=esp32")
    finally:
        main._pump_device_hosts.pop("esp32", None)
    assert response.status_code == 200, response.text
    assert response.json()["device"]["counts_against_daily_limit"] is False
    assert db.pending_pump_command("esp32") is None


def test_device_test_mode_does_not_trigger_remote_safety_stop(client):
    response = client.post(
        "/api/v1/pump/status",
        json={
            "device_id": "esp32",
            "relay_on": True,
            "mode": "test",
            "pump_state": "running",
            "control_enabled": False,
            "active_command_id": "pump-test-123",
            "remaining_ms": 3000,
            "daily_runtime_ms": 60000,
        },
    )
    assert response.status_code == 200, response.text
    assert response.json()["state"]["mode"] == "test"
    assert db.pending_pump_command("esp32") is None


def test_reset_ai_session_clears_runtime_but_preserves_configuration(client, monkeypatch):
    _enable(client, auto_enabled=True, shadow_mode=False, daily_max_seconds=30)
    db.insert_reading(
        {
            "device_id": "esp32",
            "timestamp": datetime.now(timezone.utc).isoformat(),
            "temperature_c": 30.0,
            "air_humidity_pct": 60.0,
            "soil_percent": 20.0,
            "soil_dataset": 400.0,
            "soil_raw": 2600,
            "soil_mV": 2200,
            "pump_prediction": 1,
            "source": "esp32",
        }
    )
    db.update_pump_state(
        "esp32",
        {
            "relay_on": False,
            "mode": "idle",
            "pump_state": "idle",
            "active_command_id": None,
            "daily_runtime_ms": 29000,
            "auto_pulses_in_cycle": 3,
        },
    )
    db.append_pump_event("esp32", "old_event", mode="auto")
    main._pump_device_hosts["esp32"] = "192.0.2.10"
    monkeypatch.setattr(
        main,
        "_post_reset_ai_session_to_device",
        lambda host: {
            "accepted": True,
            "sensor_history_reset": True,
            "daily_runtime_reset": True,
        },
    )
    try:
        response = client.post("/api/v1/system/reset-ai-session?device_id=esp32")
    finally:
        main._pump_device_hosts.pop("esp32", None)

    assert response.status_code == 200, response.text
    assert response.json()["removed_readings"] == 1
    assert db.recent("esp32", 10) == []
    state = db.get_pump_state("esp32")
    assert state["daily_runtime_ms"] == 0
    assert state["auto_pulses_in_cycle"] == 0
    cfg = db.get_pump_config("esp32")
    assert cfg["master_enabled"] is True
    assert cfg["auto_enabled"] is True
    assert cfg["shadow_mode"] is False
    events = db.pump_events("esp32", 10)
    assert len(events) == 1
    assert events[0]["event_type"] == "ai_session_reset"


def test_reset_ai_session_requires_idle_pump(client, monkeypatch):
    db.update_pump_state(
        "esp32",
        {
            "relay_on": True,
            "mode": "local",
            "pump_state": "running",
            "active_command_id": "local-web-1",
            "remaining_ms": 1000,
        },
    )
    main._pump_device_hosts["esp32"] = "192.0.2.10"
    called = False

    def should_not_call(host):
        nonlocal called
        called = True
        return {"accepted": True}

    monkeypatch.setattr(main, "_post_reset_ai_session_to_device", should_not_call)
    try:
        response = client.post("/api/v1/system/reset-ai-session?device_id=esp32")
    finally:
        main._pump_device_hosts.pop("esp32", None)
    assert response.status_code == 409
    assert called is False


def test_config_cross_field_validation(client):
    response = client.put(
        "/api/v1/pump/config",
        json={"soil_start_threshold": 70, "soil_stop_target": 65},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert response.status_code == 422
    cfg = client.get("/api/v1/pump/config").json()
    assert cfg["soil_start_threshold"] == 59.6
    assert client.put(
        "/api/v1/pump/config",
        json={"daily_max_seconds": 61},
        headers={"X-Pump-Token": "test-control-token"},
    ).status_code == 422


def test_pump_actuation_requires_no_device_api_key(client):
    response = client.put(
        "/api/v1/pump/config",
        json={"master_enabled": True},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert response.status_code == 200, response.text
    command = client.post(
        "/api/v1/pump/commands",
        json={"device_id": "esp32", "action": "run", "mode": "manual", "duration_seconds": 1},
    )
    assert command.status_code == 200, command.text
    assert command.json()["command"]["duration_ms"] == 1000


def test_shadow_planner_records_recommendation_without_queue(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True, "auto_enabled": True})
    rows = _three_recent()
    result = pump.auto_plan_after_ingest(rows[-1], rows, _prediction())
    assert result["shadow"] is True
    assert result["queued"] is False
    assert db.pending_pump_command("esp32") is None
    assert db.pump_events("esp32", 10)[0]["event_type"] == "auto_recommendation"

    duplicate = pump.auto_plan_after_ingest(rows[-1], rows, _prediction())
    assert duplicate["reason"] == "recommendation already recorded"
    assert len([event for event in db.pump_events("esp32", 10) if event["event_type"] == "auto_recommendation"]) == 1


def test_live_auto_planner_queues_one_safe_pulse(isolated_db):
    db.update_pump_config(
        "esp32",
        {"master_enabled": True, "auto_enabled": True, "shadow_mode": False},
    )
    rows = _three_recent()
    result = pump.auto_plan_after_ingest(rows[-1], rows, _prediction())
    assert result["queued"] is True
    assert result["command"]["duration_ms"] == 3000
    assert result["recommendation"]["estimated_volume_ml"] == pytest.approx(80.0, abs=0.01)

    blocked = pump.auto_plan_after_ingest(rows[-1], rows, _prediction())
    assert blocked["queued"] is False
    assert blocked["reason"] == "another pump command is pending"


def test_concurrent_auto_plans_can_queue_only_one_run(isolated_db):
    db.update_pump_config(
        "esp32",
        {"master_enabled": True, "auto_enabled": True, "shadow_mode": False},
    )
    rows = _three_recent()
    with ThreadPoolExecutor(max_workers=2) as executor:
        results = list(
            executor.map(
                lambda _: pump.auto_plan_after_ingest(rows[-1], rows, _prediction()),
                range(2),
            )
        )
    assert sum(bool(result.get("queued")) for result in results) == 1
    with db.connection() as conn:
        count = conn.execute(
            "SELECT COUNT(*) FROM pump_commands WHERE device_id='esp32' AND action='run'"
        ).fetchone()[0]
    assert count == 1


def test_auto_planner_requires_future_and_clear_anomaly(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True, "auto_enabled": True})
    rows = _three_recent()
    prediction = _prediction()
    prediction["future"]["future_model_ready"] = False
    assert "future" in pump.auto_plan_after_ingest(rows[-1], rows, prediction)["reason"]
    prediction = _prediction()
    prediction["anomaly"]["sensor_anomaly"] = True
    assert "anomal" in pump.auto_plan_after_ingest(rows[-1], rows, prediction)["reason"]
    prediction = _prediction()
    prediction["future"]["soil_after_30m"] = -500
    assert "0-100" in pump.auto_plan_after_ingest(rows[-1], rows, prediction)["reason"]


def test_ingestion_calls_shadow_auto_planner(client, monkeypatch):
    _enable(client, auto_enabled=True)
    monkeypatch.setattr(main, "predict_all", lambda latest, recent: _prediction())
    now = datetime.now(timezone.utc)
    last_response = None
    for index in range(3):
        last_response = client.post(
            "/api/v1/readings",
            json={
                "device_id": "esp32",
                "timestamp": (now + timedelta(milliseconds=index)).isoformat(),
                "temperature_c": 30,
                "air_humidity_pct": 60,
                "soil_percent": 20 + index * 0.1,
            },
        )
        assert last_response.status_code == 200, last_response.text
    assert last_response is not None
    plan = last_response.json()["pump_plan"]
    assert plan["shadow"] is True
    assert plan["queued"] is False


def test_expired_command_is_never_delivered(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True})
    db.create_pump_command(
        device_id="esp32",
        action="run",
        mode="manual",
        duration_ms=1000,
        expires_at=(datetime.now(timezone.utc) - timedelta(seconds=1)).isoformat(),
        requested_by="test",
    )
    assert pump.next_command("esp32") is None
    assert db.pending_pump_command("esp32") is None


def test_cancelled_delivered_run_cannot_be_accepted_after_master_off(client):
    _enable(client)
    created = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 3},
        headers={"X-Pump-Token": "test-control-token"},
    ).json()["command"]
    delivered = client.get("/api/v1/pump/commands/next").json()["command"]
    assert delivered["id"] == created["id"]

    disabled = client.put(
        "/api/v1/pump/config",
        json={"master_enabled": False},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert disabled.status_code == 200

    late_ack = client.post(
        f"/api/v1/pump/commands/{created['id']}/ack",
        json={"device_id": "esp32", "status": "accepted"},
    )
    assert late_ack.status_code == 409
    assert "relay off" in late_ack.json()["detail"].lower()
    next_command = client.get("/api/v1/pump/commands/next").json()["command"]
    assert next_command["action"] == "stop"


def test_daily_cap_counts_manual_and_auto_run_commands(client):
    _enable(client)
    first = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 9},
        headers={"X-Pump-Token": "test-control-token"},
    ).json()["command"]
    assert client.get("/api/v1/pump/commands/next").status_code == 200
    assert client.post(
        f"/api/v1/pump/commands/{first['id']}/ack",
        json={"status": "completed", "actual_duration_ms": 8000},
    ).status_code == 200

    exceeds = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 4},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert exceeds.status_code == 409
    assert "daily" in exceeds.json()["detail"].lower()

    exact_limit = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 3},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert exact_limit.status_code == 200
    status = client.get("/api/v1/pump/status").json()
    assert status["scheduled_today_ms"] == 12000
    assert status["daily_runtime_ms"] == 8000


def test_backend_watchdog_releases_stale_running_command(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True})
    command, _ = pump.create_command(
        device_id="esp32",
        action="run",
        mode="manual",
        duration_ms=1000,
        requested_by="test",
    )
    assert pump.next_command("esp32")["id"] == command["id"]
    pump.acknowledge(
        command_id=command["id"],
        device_id="esp32",
        status="accepted",
        message=None,
        actual_duration_ms=None,
    )
    old = (datetime.now(timezone.utc) - timedelta(seconds=60)).isoformat()
    with db.connection() as conn:
        conn.execute("UPDATE pump_commands SET started_at=? WHERE id=?", (old, command["id"]))
    db.update_pump_state(
        "esp32",
        {"relay_on": True, "active_command_id": command["id"], "pump_state": "running"},
    )

    state = pump.status("esp32")
    assert db.get_pump_command(command["id"])["status"] == "failed"
    assert state["pump_state"] == "watchdog_timeout"
    assert state["active_command_id"] is None
    # Last physical relay value is deliberately retained until fresh telemetry.
    assert state["relay_on"] is True
    replacement, created = pump.create_command(
        device_id="esp32",
        action="run",
        mode="manual",
        duration_ms=1000,
        requested_by="test",
    )
    assert created is True
    assert replacement["id"] != command["id"]


def test_emergency_stop_atomically_cancels_waiting_run_and_latches_control_off(client):
    _enable(client, auto_enabled=True)
    run = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 3},
        headers={"X-Pump-Token": "test-control-token"},
    ).json()["command"]
    stopped = client.post(
        "/api/v1/pump/emergency-stop",
        json={"device_id": "esp32"},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert stopped.status_code == 200
    assert db.get_pump_command(run["id"])["status"] == "cancelled"
    cfg = client.get("/api/v1/pump/config").json()
    assert cfg["master_enabled"] is False
    assert cfg["auto_enabled"] is False
    assert cfg["shadow_mode"] is True
    stop = client.get("/api/v1/pump/commands/next").json()["command"]
    assert stop["action"] == "stop"
    # STOP ACK remains valid while master is latched OFF.
    assert client.post(
        f"/api/v1/pump/commands/{stop['id']}/ack",
        json={"status": "accepted"},
    ).status_code == 200


def test_pending_stop_is_atomic_barrier_against_reenabled_run(client):
    _enable(client)
    stop = client.post(
        "/api/v1/pump/emergency-stop",
        headers={"X-Pump-Token": "test-control-token"},
    ).json()["command"]
    # Even if a user re-enables master before the device completes STOP,
    # the pending STOP remains an atomic barrier against a new RUN.
    _enable(client)
    blocked = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "duration_seconds": 1},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert blocked.status_code == 409
    assert "stop barrier" in blocked.json()["detail"].lower()
    assert db.get_pump_command(stop["id"])["status"] == "queued"


def test_delayed_pre_emergency_run_request_fails_after_stop_completed(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True})
    # Represents a request that already read the old master=true config.
    pump.emergency_stop("esp32")
    stop = pump.next_command("esp32")
    pump.acknowledge(
        command_id=stop["id"],
        device_id="esp32",
        status="accepted",
        message=None,
        actual_duration_ms=None,
    )
    pump.acknowledge(
        command_id=stop["id"],
        device_id="esp32",
        status="stopped",
        message=None,
        actual_duration_ms=0,
    )
    with pytest.raises(db.PumpCommandGateError, match="master switch is disabled"):
        db.create_pump_command(
            device_id="esp32",
            action="run",
            mode="manual",
            duration_ms=1000,
            expires_at=(datetime.now(timezone.utc) + timedelta(seconds=30)).isoformat(),
            requested_by="delayed-request",
            require_no_pending_run=True,
        )


def test_concurrent_emergency_and_run_leave_no_executable_run(isolated_db):
    db.update_pump_config("esp32", {"master_enabled": True})

    def try_run():
        try:
            return pump.create_command(
                device_id="esp32",
                action="run",
                mode="manual",
                duration_ms=1000,
                requested_by="race-test",
            )
        except pump.PumpRuleError:
            return None

    with ThreadPoolExecutor(max_workers=2) as executor:
        results = list(executor.map(lambda fn: fn(), (try_run, lambda: pump.emergency_stop("esp32"))))
    assert len(results) == 2
    with db.connection() as conn:
        executable_runs = conn.execute(
            """
            SELECT COUNT(*) FROM pump_commands
            WHERE device_id='esp32' AND action='run' AND status IN ('queued','delivered','running')
            """
        ).fetchone()[0]
        pending_stops = conn.execute(
            """
            SELECT COUNT(*) FROM pump_commands
            WHERE device_id='esp32' AND action='stop' AND status IN ('queued','delivered','running')
            """
        ).fetchone()[0]
    assert executable_runs == 0
    assert pending_stops == 1


def test_auto_does_not_restart_after_emergency_latch(isolated_db):
    db.update_pump_config(
        "esp32",
        {"master_enabled": True, "auto_enabled": True, "shadow_mode": False},
    )
    pump.emergency_stop("esp32")
    rows = _three_recent()
    result = pump.auto_plan_after_ingest(rows[-1], rows, _prediction())
    assert result["evaluated"] is False
    assert result["reason"] == "automatic control disabled"
    assert db.pending_pump_command("esp32", "run") is None


def test_generic_stop_command_uses_atomic_emergency_barrier(client):
    _enable(client, auto_enabled=True)
    run = client.post(
        "/api/v1/pump/commands",
        json={"action": "run", "mode": "manual", "duration_seconds": 3},
        headers={"X-Pump-Token": "test-control-token"},
    ).json()["command"]

    response = client.post(
        "/api/v1/pump/commands",
        json={"action": "stop", "mode": "manual", "reason": "UI stop button"},
        headers={"X-Pump-Token": "test-control-token"},
    )
    assert response.status_code == 200
    assert response.json()["command"]["action"] == "stop"
    assert db.get_pump_command(run["id"])["status"] == "cancelled"
    cfg = client.get("/api/v1/pump/config").json()
    assert cfg["master_enabled"] is False
    assert cfg["auto_enabled"] is False
    assert cfg["shadow_mode"] is True
    assert db.pending_pump_command("esp32", "run") is None
    assert client.get("/api/v1/pump/commands/next").json()["command"]["action"] == "stop"
