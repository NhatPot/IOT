from __future__ import annotations

import json
import sqlite3
from datetime import datetime, timedelta, timezone
from typing import Any
from uuid import uuid4

from .config import DB_PATH, ensure_runtime_dirs


SCHEMA = """
CREATE TABLE IF NOT EXISTS readings (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  device_id TEXT NOT NULL,
  timestamp TEXT NOT NULL,
  temperature_c REAL,
  air_humidity_pct REAL,
  soil_percent REAL,
  soil_dataset REAL,
  soil_raw REAL,
  soil_mv REAL,
  pump_prediction INTEGER,
  source TEXT NOT NULL DEFAULT 'esp32',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_readings_device_time
  ON readings(device_id, timestamp);

CREATE TABLE IF NOT EXISTS pump_config (
  device_id TEXT PRIMARY KEY,
  master_enabled INTEGER NOT NULL DEFAULT 0,
  auto_enabled INTEGER NOT NULL DEFAULT 0,
  shadow_mode INTEGER NOT NULL DEFAULT 1,
  flow_ml_s REAL NOT NULL DEFAULT 26.6667,
  manual_max_seconds REAL NOT NULL DEFAULT 9.0,
  auto_pulse_seconds REAL NOT NULL DEFAULT 3.0,
  soak_seconds INTEGER NOT NULL DEFAULT 180,
  max_auto_pulses INTEGER NOT NULL DEFAULT 3,
  cooldown_minutes INTEGER NOT NULL DEFAULT 30,
  daily_max_seconds REAL NOT NULL DEFAULT 12.0,
  soil_start_threshold REAL NOT NULL DEFAULT 59.6,
  soil_stop_target REAL NOT NULL DEFAULT 65.0,
  probability_threshold REAL NOT NULL DEFAULT 0.8,
  stale_after_seconds INTEGER NOT NULL DEFAULT 30,
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS pump_state (
  device_id TEXT PRIMARY KEY,
  relay_on INTEGER NOT NULL DEFAULT 0,
  mode TEXT NOT NULL DEFAULT 'idle',
  pump_state TEXT NOT NULL DEFAULT 'disabled',
  control_enabled INTEGER NOT NULL DEFAULT 0,
  active_command_id TEXT,
  active_until TEXT,
  remaining_ms INTEGER NOT NULL DEFAULT 0,
  firmware_uptime_ms INTEGER,
  last_seen_at TEXT,
  last_error TEXT,
  last_auto_pulse_at TEXT,
  auto_cycle_started_at TEXT,
  auto_pulses_in_cycle INTEGER NOT NULL DEFAULT 0,
  daily_date TEXT,
  daily_runtime_ms INTEGER NOT NULL DEFAULT 0,
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS pump_commands (
  id TEXT PRIMARY KEY,
  device_id TEXT NOT NULL,
  action TEXT NOT NULL CHECK(action IN ('run', 'stop')),
  mode TEXT NOT NULL CHECK(mode IN ('manual', 'auto')),
  duration_ms INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL DEFAULT 'queued',
  created_at TEXT NOT NULL,
  expires_at TEXT NOT NULL,
  claimed_at TEXT,
  started_at TEXT,
  completed_at TEXT,
  requested_by TEXT NOT NULL,
  idempotency_key TEXT,
  source_reading_id INTEGER,
  message TEXT,
  actual_duration_ms INTEGER,
  metadata_json TEXT,
  UNIQUE(device_id, idempotency_key)
);
CREATE INDEX IF NOT EXISTS idx_pump_commands_next
  ON pump_commands(device_id, status, created_at);
CREATE INDEX IF NOT EXISTS idx_pump_commands_created
  ON pump_commands(device_id, created_at);

CREATE TABLE IF NOT EXISTS pump_events (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  device_id TEXT NOT NULL,
  timestamp TEXT NOT NULL,
  event_type TEXT NOT NULL,
  command_id TEXT,
  mode TEXT,
  message TEXT,
  data_json TEXT
);
CREATE INDEX IF NOT EXISTS idx_pump_events_device_time
  ON pump_events(device_id, timestamp DESC, id DESC);
"""


def connection() -> sqlite3.Connection:
    ensure_runtime_dirs()
    conn = sqlite3.connect(DB_PATH, timeout=10)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA foreign_keys=ON")
    return conn


def init_db() -> None:
    with connection() as conn:
        conn.executescript(SCHEMA)
        # Lightweight additive migrations keep existing runtime databases usable.
        columns = {row[1] for row in conn.execute("PRAGMA table_info(pump_state)")}
        additions = {
            "pump_state": "TEXT NOT NULL DEFAULT 'disabled'",
            "control_enabled": "INTEGER NOT NULL DEFAULT 0",
        }
        for name, declaration in additions.items():
            if name not in columns:
                conn.execute(f"ALTER TABLE pump_state ADD COLUMN {name} {declaration}")
        command_columns = {row[1] for row in conn.execute("PRAGMA table_info(pump_commands)")}
        if "started_at" not in command_columns:
            conn.execute("ALTER TABLE pump_commands ADD COLUMN started_at TEXT")


def insert_reading(data: dict[str, Any]) -> int:
    now = datetime.now(timezone.utc).isoformat()
    with connection() as conn:
        cursor = conn.execute(
            """
            INSERT INTO readings(
              device_id, timestamp, temperature_c, air_humidity_pct,
              soil_percent, soil_dataset, soil_raw, soil_mv,
              pump_prediction, source, created_at
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            (
                data["device_id"],
                data["timestamp"],
                data.get("temperature_c"),
                data.get("air_humidity_pct"),
                data.get("soil_percent"),
                data.get("soil_dataset"),
                data.get("soil_raw"),
                data.get("soil_mv", data.get("soil_mV")),
                data.get("pump_prediction"),
                data.get("source", "esp32"),
                now,
            ),
        )
        return int(cursor.lastrowid)


def _rows(sql: str, params: tuple[Any, ...]) -> list[dict[str, Any]]:
    with connection() as conn:
        return [dict(row) for row in conn.execute(sql, params).fetchall()]


def latest(device_id: str) -> dict[str, Any] | None:
    values = _rows(
        "SELECT * FROM readings WHERE device_id=? ORDER BY timestamp DESC, id DESC LIMIT 1",
        (device_id,),
    )
    return values[0] if values else None


def recent(device_id: str, limit: int = 2000) -> list[dict[str, Any]]:
    limit = max(1, min(int(limit), 10000))
    values = _rows(
        f"SELECT * FROM readings WHERE device_id=? ORDER BY timestamp DESC, id DESC LIMIT {limit}",
        (device_id,),
    )
    return list(reversed(values))


def all_readings(device_id: str, limit: int = 10000) -> list[dict[str, Any]]:
    return recent(device_id, limit)


def reset_ai_session(device_id: str) -> dict[str, int]:
    """Clear runtime learning/actuation history while preserving configuration."""
    ensure_pump_config(device_id)
    now = utc_iso()
    today = utc_now().date().isoformat()
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        reading_count = int(conn.execute(
            "SELECT COUNT(*) FROM readings WHERE device_id=?", (device_id,)
        ).fetchone()[0])
        command_count = int(conn.execute(
            "SELECT COUNT(*) FROM pump_commands WHERE device_id=?", (device_id,)
        ).fetchone()[0])
        event_count = int(conn.execute(
            "SELECT COUNT(*) FROM pump_events WHERE device_id=?", (device_id,)
        ).fetchone()[0])
        conn.execute("DELETE FROM readings WHERE device_id=?", (device_id,))
        conn.execute("DELETE FROM pump_commands WHERE device_id=?", (device_id,))
        conn.execute("DELETE FROM pump_events WHERE device_id=?", (device_id,))
        conn.execute(
            """
            UPDATE pump_state SET
              relay_on=0, mode='idle', pump_state='idle',
              active_command_id=NULL, active_until=NULL, remaining_ms=0,
              last_error=NULL, last_auto_pulse_at=NULL,
              auto_cycle_started_at=NULL, auto_pulses_in_cycle=0,
              daily_date=?, daily_runtime_ms=0, updated_at=?
            WHERE device_id=?
            """,
            (today, now, device_id),
        )
        conn.execute(
            """
            INSERT INTO pump_events(
              device_id, timestamp, event_type, mode, message, data_json
            ) VALUES (?, ?, 'ai_session_reset', 'system', ?, ?)
            """,
            (
                device_id,
                now,
                "Sensor history and pump runtime session reset by operator",
                json.dumps(
                    {
                        "removed_readings": reading_count,
                        "removed_commands": command_count,
                        "removed_events": event_count,
                    },
                    separators=(",", ":"),
                ),
            ),
        )
    return {
        "removed_readings": reading_count,
        "removed_commands": command_count,
        "removed_events": event_count,
    }


PUMP_BOOL_FIELDS = {
    "master_enabled",
    "auto_enabled",
    "shadow_mode",
}
PUMP_CONFIG_FIELDS = PUMP_BOOL_FIELDS | {
    "flow_ml_s",
    "manual_max_seconds",
    "auto_pulse_seconds",
    "soak_seconds",
    "max_auto_pulses",
    "cooldown_minutes",
    "daily_max_seconds",
    "soil_start_threshold",
    "soil_stop_target",
    "probability_threshold",
    "stale_after_seconds",
}


class PendingPumpCommandError(RuntimeError):
    pass


class PumpCommandTransitionError(RuntimeError):
    pass


class PumpCommandGateError(RuntimeError):
    pass


def utc_now() -> datetime:
    return datetime.now(timezone.utc)


def utc_iso(value: datetime | None = None) -> str:
    return (value or utc_now()).astimezone(timezone.utc).isoformat()


def _pump_config_dict(row: sqlite3.Row) -> dict[str, Any]:
    result = dict(row)
    # Older runtime databases may still contain this retired column. Keep it
    # out of the public API without rewriting the user's SQLite history.
    result.pop("reservoir_check_enabled", None)
    for name in PUMP_BOOL_FIELDS:
        result[name] = bool(result[name])
    return result


def ensure_pump_config(device_id: str) -> None:
    now = utc_iso()
    with connection() as conn:
        conn.execute(
            "INSERT OR IGNORE INTO pump_config(device_id, updated_at) VALUES (?, ?)",
            (device_id, now),
        )
        conn.execute(
            "INSERT OR IGNORE INTO pump_state(device_id, updated_at) VALUES (?, ?)",
            (device_id, now),
        )


def get_pump_config(device_id: str) -> dict[str, Any]:
    ensure_pump_config(device_id)
    with connection() as conn:
        row = conn.execute("SELECT * FROM pump_config WHERE device_id=?", (device_id,)).fetchone()
    assert row is not None
    return _pump_config_dict(row)


def update_pump_config(device_id: str, changes: dict[str, Any]) -> dict[str, Any]:
    invalid = set(changes) - PUMP_CONFIG_FIELDS
    if invalid:
        raise ValueError(f"Unknown pump config fields: {', '.join(sorted(invalid))}")
    ensure_pump_config(device_id)
    if changes:
        stored = {
            name: int(value) if name in PUMP_BOOL_FIELDS else value
            for name, value in changes.items()
        }
        assignments = ", ".join(f"{name}=?" for name in stored)
        with connection() as conn:
            conn.execute(
                f"UPDATE pump_config SET {assignments}, updated_at=? WHERE device_id=?",
                (*stored.values(), utc_iso(), device_id),
            )
    return get_pump_config(device_id)


def _pump_state_dict(row: sqlite3.Row) -> dict[str, Any]:
    result = dict(row)
    result.pop("reservoir_check_enabled", None)
    result.pop("reservoir_ok", None)
    result["relay_on"] = bool(result["relay_on"])
    result["control_enabled"] = bool(result["control_enabled"])
    return result


def get_pump_state(device_id: str) -> dict[str, Any]:
    ensure_pump_config(device_id)
    with connection() as conn:
        row = conn.execute("SELECT * FROM pump_state WHERE device_id=?", (device_id,)).fetchone()
    assert row is not None
    return _pump_state_dict(row)


def update_pump_state(device_id: str, changes: dict[str, Any]) -> dict[str, Any]:
    allowed = {
        "relay_on", "mode", "pump_state", "control_enabled",
        "active_command_id", "active_until", "remaining_ms",
        "firmware_uptime_ms", "last_seen_at", "last_error",
        "last_auto_pulse_at", "auto_cycle_started_at", "auto_pulses_in_cycle",
        "daily_date", "daily_runtime_ms",
    }
    invalid = set(changes) - allowed
    if invalid:
        raise ValueError(f"Unknown pump state fields: {', '.join(sorted(invalid))}")
    ensure_pump_config(device_id)
    if changes:
        stored = dict(changes)
        for name in ("relay_on", "control_enabled"):
            if name in stored and stored[name] is not None:
                stored[name] = int(bool(stored[name]))
        assignments = ", ".join(f"{name}=?" for name in stored)
        with connection() as conn:
            conn.execute(
                f"UPDATE pump_state SET {assignments}, updated_at=? WHERE device_id=?",
                (*stored.values(), utc_iso(), device_id),
            )
    return get_pump_state(device_id)


def append_pump_event(
    device_id: str,
    event_type: str,
    *,
    command_id: str | None = None,
    mode: str | None = None,
    message: str | None = None,
    data_json: str | None = None,
) -> int:
    with connection() as conn:
        cursor = conn.execute(
            """
            INSERT INTO pump_events(device_id, timestamp, event_type, command_id, mode, message, data_json)
            VALUES (?, ?, ?, ?, ?, ?, ?)
            """,
            (device_id, utc_iso(), event_type, command_id, mode, message, data_json),
        )
        return int(cursor.lastrowid)


def pump_events(device_id: str, limit: int = 100) -> list[dict[str, Any]]:
    limit = max(1, min(int(limit), 1000))
    return _rows(
        f"SELECT * FROM pump_events WHERE device_id=? ORDER BY timestamp DESC, id DESC LIMIT {limit}",
        (device_id,),
    )


def latest_pump_event(device_id: str, event_type: str) -> dict[str, Any] | None:
    rows = _rows(
        "SELECT * FROM pump_events WHERE device_id=? AND event_type=? "
        "ORDER BY timestamp DESC, id DESC LIMIT 1",
        (device_id, event_type),
    )
    return rows[0] if rows else None


def expire_pump_commands(device_id: str) -> int:
    now = utc_iso()
    with connection() as conn:
        cursor = conn.execute(
            """
            UPDATE pump_commands
            SET status='expired', completed_at=?, message=COALESCE(message, 'Command TTL expired')
            WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at<=?
            """,
            (now, device_id, now),
        )
        return int(cursor.rowcount)


def timeout_running_commands(device_id: str, grace_seconds: int = 30) -> list[dict[str, Any]]:
    """Fail RUN commands that outlived their finite device deadline plus grace."""
    now_dt = utc_now()
    now = utc_iso(now_dt)
    timed_out: list[dict[str, Any]] = []
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        rows = conn.execute(
            "SELECT * FROM pump_commands WHERE device_id=? AND status='running'",
            (device_id,),
        ).fetchall()
        for row in rows:
            started_raw = row["started_at"] or row["claimed_at"] or row["created_at"]
            try:
                started = datetime.fromisoformat(str(started_raw).replace("Z", "+00:00"))
                if started.tzinfo is None:
                    started = started.replace(tzinfo=timezone.utc)
            except (TypeError, ValueError):
                started = now_dt - timedelta(seconds=grace_seconds + 31)
            deadline = started.astimezone(timezone.utc) + timedelta(
                milliseconds=max(0, int(row["duration_ms"])),
                seconds=max(0, grace_seconds),
            )
            if now_dt >= deadline:
                conn.execute(
                    """
                    UPDATE pump_commands
                    SET status='failed', completed_at=?,
                        message='Backend watchdog timeout after finite pump deadline'
                    WHERE id=? AND status='running'
                    """,
                    (now, row["id"]),
                )
                timed_out.append(dict(row))
    return timed_out


def create_pump_command(
    *,
    device_id: str,
    action: str,
    mode: str,
    duration_ms: int,
    expires_at: str,
    requested_by: str,
    idempotency_key: str | None = None,
    source_reading_id: int | None = None,
    message: str | None = None,
    metadata_json: str | None = None,
    command_id: str | None = None,
    require_no_pending_run: bool = False,
) -> tuple[dict[str, Any], bool]:
    """Create a command and return ``(command, created)`` atomically."""
    ensure_pump_config(device_id)
    command_id = command_id or str(uuid4())
    now = utc_iso()
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        conn.execute(
            "UPDATE pump_commands SET status='expired', completed_at=?, "
            "message=COALESCE(message, 'Command TTL expired') "
            "WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at<=?",
            (now, device_id, now),
        )
        if idempotency_key:
            existing = conn.execute(
                "SELECT * FROM pump_commands WHERE device_id=? AND idempotency_key=?",
                (device_id, idempotency_key),
            ).fetchone()
            if existing is not None:
                return dict(existing), False
        if require_no_pending_run and action == "run":
            cfg = conn.execute(
                "SELECT * FROM pump_config WHERE device_id=?",
                (device_id,),
            ).fetchone()
            if cfg is None or not bool(cfg["master_enabled"]):
                raise PumpCommandGateError("Pump master switch is disabled")
            if mode == "auto" and (
                not bool(cfg["auto_enabled"]) or bool(cfg["shadow_mode"])
            ):
                raise PumpCommandGateError("Automatic pumping is disabled or in shadow mode")
            if mode == "manual" and duration_ms > round(float(cfg["manual_max_seconds"]) * 1000):
                raise PumpCommandGateError("Manual duration exceeds the current configured limit")
            if mode == "auto" and duration_ms > round(float(cfg["auto_pulse_seconds"]) * 1000):
                raise PumpCommandGateError("Automatic duration exceeds the configured pulse limit")
            day_prefix = utc_now().date().isoformat() + "%"
            scheduled = conn.execute(
                """
                SELECT COALESCE(SUM(duration_ms), 0) FROM pump_commands
                WHERE device_id=? AND created_at LIKE ? AND action='run'
                  AND status NOT IN ('rejected', 'expired', 'cancelled')
                """,
                (device_id, day_prefix),
            ).fetchone()[0]
            if int(scheduled or 0) + duration_ms > round(float(cfg["daily_max_seconds"]) * 1000):
                raise PumpCommandGateError("Daily RUN limit would be exceeded")
            pending = conn.execute(
                """
                SELECT id, action FROM pump_commands
                WHERE device_id=? AND status IN ('queued', 'delivered', 'running')
                LIMIT 1
                """,
                (device_id,),
            ).fetchone()
            if pending is not None:
                raise PendingPumpCommandError(f"{pending['action']}:{pending['id']}")
        cursor = conn.execute(
            """
            INSERT INTO pump_commands(
              id, device_id, action, mode, duration_ms, status, created_at,
              expires_at, requested_by, idempotency_key, source_reading_id,
              message, metadata_json
            ) VALUES (?, ?, ?, ?, ?, 'queued', ?, ?, ?, ?, ?, ?, ?)
            """,
            (
                command_id, device_id, action, mode, duration_ms, now, expires_at,
                requested_by, idempotency_key, source_reading_id, message, metadata_json,
            ),
        )
        assert cursor.rowcount == 1
        row = conn.execute("SELECT * FROM pump_commands WHERE id=?", (command_id,)).fetchone()
    assert row is not None
    return dict(row), True


def queue_emergency_stop(
    *,
    device_id: str,
    expires_at: str,
    requested_by: str,
    message: str,
) -> tuple[dict[str, Any], bool, int]:
    """Atomically latch control OFF, cancel waiting RUNs, and queue/reuse STOP."""
    ensure_pump_config(device_id)
    now = utc_iso()
    command_id = str(uuid4())
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        conn.execute(
            """
            UPDATE pump_config
            SET master_enabled=0, auto_enabled=0, shadow_mode=1, updated_at=?
            WHERE device_id=?
            """,
            (now, device_id),
        )
        conn.execute(
            "UPDATE pump_commands SET status='expired', completed_at=?, "
            "message=COALESCE(message, 'Command TTL expired') "
            "WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at<=?",
            (now, device_id, now),
        )
        cancelled = conn.execute(
            """
            UPDATE pump_commands
            SET status='cancelled', completed_at=?, message='Cancelled by emergency stop'
            WHERE device_id=? AND action='run' AND status IN ('queued', 'delivered')
            """,
            (now, device_id),
        ).rowcount
        existing = conn.execute(
            """
            SELECT * FROM pump_commands
            WHERE device_id=? AND action='stop' AND status IN ('queued', 'delivered', 'running')
            ORDER BY created_at ASC LIMIT 1
            """,
            (device_id,),
        ).fetchone()
        if existing is not None:
            return dict(existing), False, int(cancelled)
        conn.execute(
            """
            INSERT INTO pump_commands(
              id, device_id, action, mode, duration_ms, status, created_at,
              expires_at, requested_by, message
            ) VALUES (?, ?, 'stop', 'manual', 0, 'queued', ?, ?, ?, ?)
            """,
            (command_id, device_id, now, expires_at, requested_by, message),
        )
        row = conn.execute("SELECT * FROM pump_commands WHERE id=?", (command_id,)).fetchone()
    assert row is not None
    return dict(row), True, int(cancelled)


def get_pump_command(command_id: str, device_id: str | None = None) -> dict[str, Any] | None:
    if device_id is None:
        params: tuple[Any, ...] = (command_id,)
        sql = "SELECT * FROM pump_commands WHERE id=?"
    else:
        params = (command_id, device_id)
        sql = "SELECT * FROM pump_commands WHERE id=? AND device_id=?"
    rows = _rows(sql, params)
    return rows[0] if rows else None


def get_pump_command_by_idempotency(device_id: str, key: str) -> dict[str, Any] | None:
    rows = _rows(
        "SELECT * FROM pump_commands WHERE device_id=? AND idempotency_key=? LIMIT 1",
        (device_id, key),
    )
    return rows[0] if rows else None


def pending_pump_command(device_id: str, action: str | None = None) -> dict[str, Any] | None:
    expire_pump_commands(device_id)
    params: list[Any] = [device_id]
    action_sql = ""
    if action is not None:
        action_sql = " AND action=?"
        params.append(action)
    rows = _rows(
        "SELECT * FROM pump_commands WHERE device_id=? "
        "AND status IN ('queued', 'delivered', 'running')" + action_sql +
        " ORDER BY created_at ASC LIMIT 1",
        tuple(params),
    )
    return rows[0] if rows else None


def next_pump_command(device_id: str) -> dict[str, Any] | None:
    """Return the same unacknowledged command until the device ACKs it."""
    ensure_pump_config(device_id)
    now = utc_iso()
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        conn.execute(
            "UPDATE pump_commands SET status='expired', completed_at=?, "
            "message=COALESCE(message, 'Command TTL expired') "
            "WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at<=?",
            (now, device_id, now),
        )
        row = conn.execute(
            """
            SELECT * FROM pump_commands
            WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at>?
            ORDER BY CASE action WHEN 'stop' THEN 0 ELSE 1 END,
                     CASE status WHEN 'delivered' THEN 0 ELSE 1 END,
                     created_at ASC
            LIMIT 1
            """,
            (device_id, now),
        ).fetchone()
        if row is None:
            return None
        if row["status"] == "queued":
            conn.execute(
                "UPDATE pump_commands SET status='delivered', claimed_at=? WHERE id=? AND status='queued'",
                (now, row["id"]),
            )
            row = conn.execute("SELECT * FROM pump_commands WHERE id=?", (row["id"],)).fetchone()
    return dict(row) if row is not None else None


def acknowledge_pump_command(
    command_id: str,
    device_id: str,
    status: str,
    message: str | None,
    actual_duration_ms: int | None,
) -> tuple[dict[str, Any] | None, bool, str | None]:
    mapped = {
        "accepted": "running",
        "running": "running",
        "completed": "completed",
        "stopped": "completed",
        "rejected": "rejected",
        "failed": "failed",
    }[status]
    terminal = {"completed", "rejected", "failed", "expired", "cancelled"}
    now = utc_iso()
    with connection() as conn:
        conn.execute("BEGIN IMMEDIATE")
        conn.execute(
            "UPDATE pump_commands SET status='expired', completed_at=?, "
            "message=COALESCE(message, 'Command TTL expired') "
            "WHERE device_id=? AND status IN ('queued', 'delivered') AND expires_at<=?",
            (now, device_id, now),
        )
        row = conn.execute(
            "SELECT * FROM pump_commands WHERE id=? AND device_id=?",
            (command_id, device_id),
        ).fetchone()
        if row is None:
            return None, False, None
        previous_status = str(row["status"])
        if status in {"accepted", "running"}:
            if previous_status not in {"delivered", "running"}:
                raise PumpCommandTransitionError(
                    f"Command is already {previous_status}; device must keep the relay OFF"
                )
            if previous_status == "running":
                started_raw = row["started_at"] or row["claimed_at"] or row["created_at"]
                try:
                    started = datetime.fromisoformat(str(started_raw).replace("Z", "+00:00"))
                    if started.tzinfo is None:
                        started = started.replace(tzinfo=timezone.utc)
                    deadline = started.astimezone(timezone.utc) + timedelta(
                        milliseconds=max(0, int(row["duration_ms"])), seconds=30
                    )
                    if utc_now() >= deadline:
                        raise PumpCommandTransitionError(
                            "Command exceeded its finite deadline; device must keep the relay OFF"
                        )
                except (TypeError, ValueError):
                    raise PumpCommandTransitionError(
                        "Command has an invalid start deadline; device must keep the relay OFF"
                    )
            if row["action"] == "run":
                cfg = conn.execute(
                    "SELECT * FROM pump_config WHERE device_id=?",
                    (device_id,),
                ).fetchone()
                if cfg is None or not bool(cfg["master_enabled"]):
                    raise PumpCommandTransitionError(
                        "Pump master switch is disabled; device must keep the relay OFF"
                    )
                if row["mode"] == "auto" and (
                    not bool(cfg["auto_enabled"]) or bool(cfg["shadow_mode"])
                ):
                    raise PumpCommandTransitionError(
                        "Automatic pumping is disabled or in shadow mode; device must keep the relay OFF"
                    )
        elif previous_status == "queued":
            raise PumpCommandTransitionError("Command was not delivered to this device")

        transitioned = previous_status not in terminal and not (
            previous_status == "running" and mapped == "running"
        )
        if transitioned:
            completed_at = now if mapped in terminal else None
            conn.execute(
                """
                UPDATE pump_commands
                SET status=?, completed_at=COALESCE(?, completed_at),
                    started_at=COALESCE(?, started_at),
                    message=COALESCE(?, message),
                    actual_duration_ms=COALESCE(?, actual_duration_ms)
                WHERE id=?
                """,
                (
                    mapped,
                    completed_at,
                    now if mapped == "running" else None,
                    message,
                    actual_duration_ms,
                    command_id,
                ),
            )
        row = conn.execute("SELECT * FROM pump_commands WHERE id=?", (command_id,)).fetchone()
    return (dict(row) if row is not None else None), transitioned, previous_status


def cancel_pending_runs(device_id: str, message: str, mode: str | None = None) -> int:
    now = utc_iso()
    mode_sql = ""
    params: list[Any] = [now, message, device_id]
    if mode is not None:
        mode_sql = " AND mode=?"
        params.append(mode)
    with connection() as conn:
        cursor = conn.execute(
            """
            UPDATE pump_commands SET status='cancelled', completed_at=?, message=?
            WHERE device_id=? AND action='run' AND status IN ('queued', 'delivered')
            """ + mode_sql,
            tuple(params),
        )
        return int(cursor.rowcount)


def scheduled_runtime_ms_today(device_id: str, mode: str | None = None) -> int:
    day_prefix = utc_now().date().isoformat() + "%"
    mode_sql = ""
    params: list[Any] = [device_id, day_prefix]
    if mode is not None:
        mode_sql = " AND mode=?"
        params.append(mode)
    with connection() as conn:
        value = conn.execute(
            """
            SELECT COALESCE(SUM(duration_ms), 0) FROM pump_commands
            WHERE device_id=? AND created_at LIKE ? AND action='run'
              AND status NOT IN ('rejected', 'expired', 'cancelled')
            """ + mode_sql,
            tuple(params),
        ).fetchone()[0]
    return int(value or 0)
