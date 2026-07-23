from __future__ import annotations

import json
import math
from datetime import datetime, timedelta, timezone
from typing import Any

from . import db
from .config import PUMP_BACKEND_MAX_SECONDS


COMMAND_TTL_SECONDS = 30
STOP_TTL_SECONDS = 300


class PumpRuleError(ValueError):
    """A safe, user-facing pump-control rule was violated."""


def _now() -> datetime:
    return datetime.now(timezone.utc)


def _parse_time(value: Any) -> datetime:
    parsed = value if isinstance(value, datetime) else datetime.fromisoformat(str(value).replace("Z", "+00:00"))
    if parsed.tzinfo is None:
        parsed = parsed.replace(tzinfo=timezone.utc)
    return parsed.astimezone(timezone.utc)


def _command_public(command: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": command["id"],
        "action": command["action"],
        "mode": command["mode"],
        "duration_ms": int(command["duration_ms"]),
        "expires_at": command["expires_at"],
    }


def config(device_id: str) -> dict[str, Any]:
    return db.get_pump_config(device_id)


def reconcile_running_timeouts(device_id: str) -> list[dict[str, Any]]:
    timed_out = db.timeout_running_commands(device_id)
    if not timed_out:
        return []
    timed_out_ids = {row["id"] for row in timed_out}
    state = db.get_pump_state(device_id)
    for command in timed_out:
        db.append_pump_event(
            device_id,
            "command_timed_out",
            command_id=command["id"],
            mode=command["mode"],
            message="Backend watchdog closed a RUN command after its finite deadline",
        )
    if state.get("active_command_id") in timed_out_ids:
        # Do not claim the physical relay is OFF without fresh device telemetry.
        db.update_pump_state(
            device_id,
            {
                "mode": "idle",
                "pump_state": "watchdog_timeout",
                "active_command_id": None,
                "active_until": None,
                "remaining_ms": 0,
                "last_error": "Pump status stale after command deadline; awaiting device telemetry",
            },
        )
    return timed_out


def apply_config(device_id: str, changes: dict[str, Any]) -> dict[str, Any]:
    current = db.get_pump_config(device_id)
    merged = {**current, **changes}
    if float(merged["soil_stop_target"]) <= float(merged["soil_start_threshold"]):
        raise PumpRuleError("soil_stop_target must be greater than soil_start_threshold")
    if float(merged["manual_max_seconds"]) > PUMP_BACKEND_MAX_SECONDS:
        raise PumpRuleError(f"manual_max_seconds cannot exceed {PUMP_BACKEND_MAX_SECONDS:g} seconds")
    if float(merged["auto_pulse_seconds"]) > PUMP_BACKEND_MAX_SECONDS:
        raise PumpRuleError(f"auto_pulse_seconds cannot exceed {PUMP_BACKEND_MAX_SECONDS:g} seconds")
    if float(merged["manual_max_seconds"]) < 0.5 or float(merged["auto_pulse_seconds"]) < 0.5:
        raise PumpRuleError("Pump RUN limits must be at least 0.5 seconds")
    if float(merged["daily_max_seconds"]) > 60:
        raise PumpRuleError("daily_max_seconds cannot exceed the firmware hard limit of 60 seconds")
    updated = db.update_pump_config(device_id, changes)
    db.append_pump_event(
        device_id,
        "config_updated",
        message="Pump configuration updated",
        data_json=json.dumps(changes, ensure_ascii=False, separators=(",", ":")),
    )

    # Disabling the master is fail-safe: cancel all not-yet-running RUN commands
    # and place an idempotent STOP command for a possibly running device.
    if current["master_enabled"] and not updated["master_enabled"]:
        db.cancel_pending_runs(device_id, "Pump master switch disabled")
        emergency_stop(device_id, requested_by="config-master-off")
    elif current["auto_enabled"] and not updated["auto_enabled"]:
        db.cancel_pending_runs(device_id, "Automatic pumping disabled", mode="auto")
    return updated


def create_command(
    *,
    device_id: str,
    action: str,
    mode: str,
    duration_ms: int,
    requested_by: str,
    idempotency_key: str | None = None,
    message: str | None = None,
) -> tuple[dict[str, Any], bool]:
    # Every public STOP has emergency semantics. A generic STOP must never sit
    # ahead of an older RUN and allow that RUN to execute afterward.
    if action == "stop":
        return emergency_stop(
            device_id,
            requested_by=requested_by,
            message=message or "STOP requested through pump command API",
        )
    reconcile_running_timeouts(device_id)
    cfg = db.get_pump_config(device_id)
    if action == "stop":
        duration_ms = 0
    else:
        if idempotency_key:
            existing = db.get_pump_command_by_idempotency(device_id, idempotency_key)
            if existing is not None:
                return existing, False
        if not cfg["master_enabled"]:
            raise PumpRuleError("Pump master switch is disabled")
        if mode == "auto" and (not cfg["auto_enabled"] or cfg["shadow_mode"]):
            raise PumpRuleError("Automatic pumping is disabled or still in shadow mode")
        if duration_ms < 500:
            raise PumpRuleError("RUN duration must be at least 500 ms")
        backend_max_ms = int(PUMP_BACKEND_MAX_SECONDS * 1000)
        if duration_ms > backend_max_ms:
            raise PumpRuleError(f"RUN duration cannot exceed {backend_max_ms} ms")
        if mode == "manual" and duration_ms > round(float(cfg["manual_max_seconds"]) * 1000):
            raise PumpRuleError(
                f"Manual duration exceeds configured limit of {cfg['manual_max_seconds']:g} seconds"
            )
        total_scheduled = db.scheduled_runtime_ms_today(device_id)
        daily_limit_ms = round(float(cfg["daily_max_seconds"]) * 1000)
        if total_scheduled + duration_ms > daily_limit_ms:
            raise PumpRuleError(
                f"Daily RUN limit of {cfg['daily_max_seconds']:g} seconds would be exceeded"
            )
        pending = db.pending_pump_command(device_id, "run")
        if pending is not None:
            if idempotency_key and pending.get("idempotency_key") == idempotency_key:
                return pending, False
            raise PumpRuleError("Another RUN command is already pending or active")

    expires_at = db.utc_iso(_now() + timedelta(seconds=STOP_TTL_SECONDS if action == "stop" else COMMAND_TTL_SECONDS))
    try:
        command, created = db.create_pump_command(
            device_id=device_id,
            action=action,
            mode=mode,
            duration_ms=duration_ms,
            expires_at=expires_at,
            requested_by=requested_by,
            idempotency_key=idempotency_key,
            message=message,
            require_no_pending_run=action == "run",
        )
    except db.PendingPumpCommandError as exc:
        if str(exc).startswith("stop:"):
            raise PumpRuleError("Emergency STOP barrier is active; re-enable control after STOP completes") from exc
        raise PumpRuleError("Another RUN command is already pending or active") from exc
    except db.PumpCommandGateError as exc:
        raise PumpRuleError(str(exc)) from exc
    if created:
        db.append_pump_event(
            device_id,
            "command_queued",
            command_id=command["id"],
            mode=mode,
            message=message or f"{action.upper()} command queued",
            data_json=json.dumps(_command_public(command), separators=(",", ":")),
        )
    return command, created


def emergency_stop(
    device_id: str,
    requested_by: str = "web",
    message: str = "Emergency stop requested",
) -> tuple[dict[str, Any], bool]:
    expires_at = db.utc_iso(_now() + timedelta(seconds=STOP_TTL_SECONDS))
    command, created, cancelled_runs = db.queue_emergency_stop(
        device_id=device_id,
        expires_at=expires_at,
        requested_by=requested_by,
        message=message,
    )
    if created:
        db.append_pump_event(
            device_id,
            "command_queued",
            command_id=command["id"],
            mode="manual",
            message="Emergency STOP command queued",
            data_json=json.dumps(_command_public(command), separators=(",", ":")),
        )
        db.append_pump_event(
            device_id,
            "emergency_stop",
            command_id=command["id"],
            mode="manual",
            message=f"Emergency stop latched control OFF; cancelled {cancelled_runs} waiting RUN command(s)",
        )
    return command, created


def next_command(device_id: str) -> dict[str, Any] | None:
    reconcile_running_timeouts(device_id)
    command = db.next_pump_command(device_id)
    return _command_public(command) if command else None


def acknowledge(
    *,
    command_id: str,
    device_id: str,
    status: str,
    message: str | None,
    actual_duration_ms: int | None,
) -> dict[str, Any]:
    try:
        command, transitioned, _previous_status = db.acknowledge_pump_command(
            command_id, device_id, status, message, actual_duration_ms
        )
    except db.PumpCommandTransitionError as exc:
        raise PumpRuleError(str(exc)) from exc
    if command is None:
        raise KeyError(command_id)
    if transitioned:
        event_type = "command_running" if status in {"accepted", "running"} else f"command_{status}"
        db.append_pump_event(
            device_id,
            event_type,
            command_id=command_id,
            mode=command["mode"],
            message=message,
            data_json=json.dumps(
                {"status": status, "actual_duration_ms": actual_duration_ms},
                separators=(",", ":"),
            ),
        )
        if status in {"accepted", "running"}:
            duration = int(command["duration_ms"])
            db.update_pump_state(
                device_id,
                {
                    "mode": command["mode"],
                    "pump_state": "running",
                    "active_command_id": command_id,
                    "active_until": db.utc_iso(_now() + timedelta(milliseconds=duration)),
                    "remaining_ms": duration,
                    "last_seen_at": db.utc_iso(),
                },
            )
        elif status in {"completed", "stopped", "rejected", "failed"}:
            state = db.get_pump_state(device_id)
            changes: dict[str, Any] = {
                "relay_on": False,
                "mode": "idle",
                "pump_state": "idle",
                "active_command_id": None,
                "active_until": None,
                "remaining_ms": 0,
                "last_seen_at": db.utc_iso(),
            }
            if command["action"] == "run" and status in {"completed", "stopped"}:
                today = _now().date().isoformat()
                prior = state["daily_runtime_ms"] if state.get("daily_date") == today else 0
                runtime = actual_duration_ms if actual_duration_ms is not None else int(command["duration_ms"])
                changes.update({"daily_date": today, "daily_runtime_ms": prior + max(0, runtime)})
            if status == "failed":
                changes["last_error"] = message or "Pump command failed"
            db.update_pump_state(device_id, changes)
    return command


def update_status(device_id: str, payload: dict[str, Any]) -> dict[str, Any]:
    reconcile_running_timeouts(device_id)
    before = db.get_pump_state(device_id)
    changes = dict(payload)
    changes.pop("device_id", None)
    changes["last_seen_at"] = db.utc_iso()
    state = db.update_pump_state(device_id, changes)
    if before["relay_on"] != state["relay_on"] or before["pump_state"] != state["pump_state"]:
        db.append_pump_event(
            device_id,
            "device_status_changed",
            command_id=state.get("active_command_id"),
            mode=state.get("mode"),
            message=f"Device state: {state['pump_state']}; relay={'on' if state['relay_on'] else 'off'}",
        )
    cfg = db.get_pump_config(device_id)
    if (
        state["relay_on"]
        and state.get("mode") not in {"local", "edge_auto", "test"}
        and (not cfg["master_enabled"] or state.get("control_enabled") is False)
    ):
        emergency_stop(device_id, requested_by="status-safety-interlock")
    return state


def status(device_id: str) -> dict[str, Any]:
    reconcile_running_timeouts(device_id)
    expired = db.expire_pump_commands(device_id)
    if expired:
        db.append_pump_event(
            device_id,
            "commands_expired",
            message=f"{expired} command(s) expired before acknowledgement",
        )
    state = db.get_pump_state(device_id)
    cfg = db.get_pump_config(device_id)
    pending = db.pending_pump_command(device_id)
    return {
        **state,
        "master_enabled": cfg["master_enabled"],
        "auto_enabled": cfg["auto_enabled"],
        "shadow_mode": cfg["shadow_mode"],
        "pending_command": _command_public(pending) if pending else None,
        "scheduled_today_ms": db.scheduled_runtime_ms_today(device_id),
        "auto_scheduled_today_ms": db.scheduled_runtime_ms_today(device_id, "auto"),
    }


def events(device_id: str, limit: int) -> list[dict[str, Any]]:
    result = db.pump_events(device_id, limit)
    for event in result:
        raw = event.pop("data_json", None)
        try:
            event["data"] = json.loads(raw) if raw else None
        except json.JSONDecodeError:
            event["data"] = {"raw": raw}
    return result


def _eligible_for_auto(
    latest: dict[str, Any],
    recent: list[dict[str, Any]],
    prediction: dict[str, Any],
    cfg: dict[str, Any],
) -> tuple[bool, str]:
    try:
        age = (_now() - _parse_time(latest["timestamp"])).total_seconds()
    except (KeyError, TypeError, ValueError):
        return False, "invalid timestamp"
    if age < -60 or age > int(cfg["stale_after_seconds"]):
        return False, "sensor data is stale"

    temperature = latest.get("temperature_c")
    humidity = latest.get("air_humidity_pct")
    soil = latest.get("soil_percent")
    values = (temperature, humidity, soil)
    if any(value is None or not math.isfinite(float(value)) for value in values):
        return False, "sensor data is incomplete"
    if not (-20 <= float(temperature) <= 80 and 0 <= float(humidity) <= 100 and 0 <= float(soil) <= 100):
        return False, "sensor data is outside safe bounds"

    current = prediction.get("current", {})
    if not current.get("model_ready"):
        return False, "current model is not ready"
    probability = current.get("need_watering_probability")
    if probability is None or float(probability) < float(cfg["probability_threshold"]):
        return False, "watering probability is below threshold"
    if float(soil) > float(cfg["soil_start_threshold"]):
        return False, "soil is above the start threshold"

    eligible_rows: list[dict[str, Any]] = []
    for row in reversed(recent):
        value = row.get("soil_percent")
        if value is None:
            continue
        eligible_rows.append(row)
        if len(eligible_rows) == 3:
            break
    if len(eligible_rows) < 3:
        return False, "three stable readings are required"
    stable_values = [float(row["soil_percent"]) for row in eligible_rows]
    if any(value > float(cfg["soil_start_threshold"]) for value in stable_values) or max(stable_values) - min(stable_values) > 5.0:
        return False, "three low-soil readings are not stable"

    future = prediction.get("future", {})
    if not future.get("future_model_ready"):
        return False, "future models are not ready"
    predicted = [future.get("soil_after_30m"), future.get("soil_after_60m")]
    if any(value is None or not math.isfinite(float(value)) for value in predicted):
        return False, "future prediction is invalid"
    if any(not 0 <= float(value) <= 100 for value in predicted):
        return False, "future prediction is outside the physical 0-100% range"
    if min(float(value) for value in predicted) > float(cfg["soil_stop_target"]):
        return False, "future soil prediction recovers above target"

    anomaly = prediction.get("anomaly", {})
    if not anomaly.get("anomaly_model_ready") or anomaly.get("sensor_anomaly") is not False:
        return False, "anomaly model is not ready or sensor is anomalous"
    if db.pending_pump_command(latest["device_id"]) is not None:
        return False, "another pump command is pending"
    return True, "eligible"


def auto_plan_after_ingest(
    latest: dict[str, Any],
    recent: list[dict[str, Any]],
    prediction: dict[str, Any],
) -> dict[str, Any]:
    """Evaluate one conservative pulse after ingestion; never blocks ingestion."""
    device_id = latest["device_id"]
    cfg = db.get_pump_config(device_id)
    if not cfg["master_enabled"] or not cfg["auto_enabled"]:
        return {"evaluated": False, "reason": "automatic control disabled"}
    reconcile_running_timeouts(device_id)
    state = db.get_pump_state(device_id)
    if state.get("relay_on") or state.get("active_command_id"):
        return {"evaluated": True, "queued": False, "reason": "pump is already active on the device"}
    eligible, reason = _eligible_for_auto(latest, recent, prediction, cfg)
    if not eligible:
        return {"evaluated": True, "queued": False, "reason": reason}

    pulse_ms = round(float(cfg["auto_pulse_seconds"]) * 1000)
    scheduled = db.scheduled_runtime_ms_today(device_id)
    daily_limit_ms = round(float(cfg["daily_max_seconds"]) * 1000)
    if scheduled + pulse_ms > daily_limit_ms:
        return {"evaluated": True, "queued": False, "reason": "daily automatic runtime limit reached"}

    now = _now()
    last_pulse = _parse_time(state["last_auto_pulse_at"]) if state.get("last_auto_pulse_at") else None
    pulses = int(state.get("auto_pulses_in_cycle") or 0)
    if last_pulse is not None:
        elapsed = (now - last_pulse).total_seconds()
        if pulses >= int(cfg["max_auto_pulses"]):
            cooldown = int(cfg["cooldown_minutes"]) * 60
            if elapsed < cooldown:
                return {"evaluated": True, "queued": False, "reason": "automatic cycle cooldown is active"}
            pulses = 0
        elif elapsed < int(cfg["soak_seconds"]):
            return {"evaluated": True, "queued": False, "reason": "soil soak interval is active"}

    recommendation = {
        "source_reading_id": latest.get("id"),
        "duration_ms": pulse_ms,
        "estimated_volume_ml": round(float(cfg["flow_ml_s"]) * pulse_ms / 1000.0, 2),
        "probability": prediction["current"]["need_watering_probability"],
        "soil_percent": latest.get("soil_percent"),
        "pulse_number": pulses + 1,
        "max_auto_pulses": int(cfg["max_auto_pulses"]),
    }
    if cfg["shadow_mode"]:
        previous = db.latest_pump_event(device_id, "auto_recommendation")
        if previous is not None:
            elapsed = (now - _parse_time(previous["timestamp"])).total_seconds()
            if elapsed < int(cfg["soak_seconds"]):
                return {"evaluated": True, "queued": False, "shadow": True, "reason": "recommendation already recorded"}
        db.append_pump_event(
            device_id,
            "auto_recommendation",
            mode="auto",
            message="Shadow mode: automatic pulse recommended but not executed",
            data_json=json.dumps(recommendation, separators=(",", ":")),
        )
        return {"evaluated": True, "queued": False, "shadow": True, "recommendation": recommendation}

    expires_at = db.utc_iso(now + timedelta(seconds=COMMAND_TTL_SECONDS))
    try:
        command, created = db.create_pump_command(
            device_id=device_id,
            action="run",
            mode="auto",
            duration_ms=pulse_ms,
            expires_at=expires_at,
            requested_by="auto-planner",
            idempotency_key=f"auto-reading-{latest.get('id')}",
            source_reading_id=latest.get("id"),
            message="Automatic pulse after AI safety gates",
            metadata_json=json.dumps(recommendation, separators=(",", ":")),
            require_no_pending_run=True,
        )
    except db.PendingPumpCommandError:
        return {"evaluated": True, "queued": False, "reason": "another pump command is pending"}
    except db.PumpCommandGateError as exc:
        return {"evaluated": True, "queued": False, "reason": str(exc)}
    if created:
        db.update_pump_state(
            device_id,
            {
                "last_auto_pulse_at": db.utc_iso(now),
                "auto_cycle_started_at": state.get("auto_cycle_started_at") or db.utc_iso(now),
                "auto_pulses_in_cycle": pulses + 1,
            },
        )
        db.append_pump_event(
            device_id,
            "auto_command_queued",
            command_id=command["id"],
            mode="auto",
            message="AI safety gates passed; automatic pulse queued",
            data_json=json.dumps(recommendation, separators=(",", ":")),
        )
    return {
        "evaluated": True,
        "queued": created,
        "shadow": False,
        "command": _command_public(command),
        "recommendation": recommendation,
    }
