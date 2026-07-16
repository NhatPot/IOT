from __future__ import annotations

import sqlite3
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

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
"""


def connection() -> sqlite3.Connection:
    ensure_runtime_dirs()
    conn = sqlite3.connect(DB_PATH)
    conn.row_factory = sqlite3.Row
    return conn


def init_db() -> None:
    with connection() as conn:
        conn.executescript(SCHEMA)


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
