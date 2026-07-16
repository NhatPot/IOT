from __future__ import annotations

import json
from datetime import datetime, timedelta
from functools import lru_cache
from pathlib import Path
from typing import Any

import joblib
import numpy as np
import pandas as pd

from .config import CONFIG_DIR, DS1_SOIL_MAX, DS1_SOIL_MIN, MODEL_DIR
from .derived import drying_class, estimate_minutes, need_after


BC_FEATURES = [
    "soil_now",
    "temperature",
    "humidity",
    "soil_30m_ago",
    "soil_60m_ago",
    "soil_change_30m",
    "rolling_mean_3",
    "rolling_std_3",
    "hour_of_day",
]
G_FEATURES = [
    "soil_now",
    "temperature",
    "humidity",
    "soil_change_30m",
    "rolling_mean_3",
    "rolling_std_3",
]


def _read_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


@lru_cache(maxsize=1)
def artifacts() -> dict[str, Any]:
    return {
        "a": joblib.load(MODEL_DIR / "model_a_logistic.joblib"),
        "b": joblib.load(MODEL_DIR / "model_b_linear_30m.joblib"),
        "c": joblib.load(MODEL_DIR / "model_c_linear_60m.joblib"),
        "g": joblib.load(MODEL_DIR / "model_g_isolation_forest.joblib"),
        "threshold": _read_json(CONFIG_DIR / "threshold.json"),
        "derived": _read_json(CONFIG_DIR / "derived_modules.json"),
        "a_config": _read_json(CONFIG_DIR / "module_a.json"),
    }


def _parse_time(value: Any) -> datetime:
    if isinstance(value, datetime):
        return value
    return datetime.fromisoformat(str(value).replace("Z", "+00:00"))


def soil_dataset_from_percent(value: float | None) -> float | None:
    if value is None:
        return None
    bounded = max(0.0, min(100.0, float(value)))
    return DS1_SOIL_MIN + bounded / 100.0 * (DS1_SOIL_MAX - DS1_SOIL_MIN)


def current_prediction(reading: dict[str, Any]) -> dict[str, Any]:
    model = artifacts()["a"]
    soil = reading.get("soil_dataset")
    if soil is None:
        soil = soil_dataset_from_percent(reading.get("soil_percent"))
    temperature = reading.get("temperature_c")
    humidity = reading.get("air_humidity_pct")
    if soil is None or temperature is None or humidity is None:
        return {
            "need_watering_now": None,
            "need_watering_probability": None,
            "model_ready": False,
        }
    frame = pd.DataFrame(
        [[float(soil), float(temperature), float(humidity)]],
        columns=["soil_moisture", "temperature", "humidity"],
    )
    probability = float(model.predict_proba(frame)[0, 1])
    return {
        "need_watering_now": int(probability >= 0.5),
        "need_watering_probability": probability,
        "model_ready": True,
    }


def _nearest_before(records: list[dict[str, Any]], target: datetime, tolerance_minutes: int = 8) -> dict[str, Any] | None:
    candidates = []
    for record in records:
        try:
            timestamp = _parse_time(record["timestamp"])
        except (TypeError, ValueError, KeyError):
            continue
        if timestamp <= target and record.get("soil_percent") is not None:
            candidates.append((target - timestamp, record))
    if not candidates:
        return None
    delta, record = min(candidates, key=lambda item: item[0])
    return record if delta <= timedelta(minutes=tolerance_minutes) else None


def history_features(records: list[dict[str, Any]]) -> dict[str, float] | None:
    if not records:
        return None
    records = sorted(records, key=lambda row: _parse_time(row["timestamp"]))
    current = records[-1]
    current_time = _parse_time(current["timestamp"])
    lag30 = _nearest_before(records[:-1], current_time - timedelta(minutes=30))
    lag60 = _nearest_before(records[:-1], current_time - timedelta(minutes=60))
    values = [current, lag30, lag60]
    if any(row is None for row in values):
        return None
    soil_values = [float(row["soil_percent"]) for row in values]
    current_soil, soil30, soil60 = soil_values
    numeric = [current.get("temperature_c"), current.get("air_humidity_pct")]
    if any(value is None for value in numeric):
        return None
    return {
        "soil_now": current_soil,
        "temperature": float(current["temperature_c"]),
        "humidity": float(current["air_humidity_pct"]),
        "soil_30m_ago": soil30,
        "soil_60m_ago": soil60,
        "soil_change_30m": current_soil - soil30,
        "rolling_mean_3": float(np.mean(soil_values)),
        "rolling_std_3": float(np.std(soil_values, ddof=0)),
        "hour_of_day": current_time.hour + current_time.minute / 60.0,
    }


def future_prediction(features: dict[str, float] | None) -> dict[str, Any]:
    if features is None:
        return {
            "soil_after_30m": None,
            "soil_after_60m": None,
            "future_model_ready": False,
        }
    frame = pd.DataFrame([[features[name] for name in BC_FEATURES]], columns=BC_FEATURES)
    a = artifacts()
    return {
        "soil_after_30m": float(a["b"].predict(frame)[0]),
        "soil_after_60m": float(a["c"].predict(frame)[0]),
        "future_model_ready": True,
    }


def anomaly_prediction(features: dict[str, float] | None) -> dict[str, Any]:
    if features is None:
        return {"sensor_anomaly": None, "anomaly_score": None, "anomaly_model_ready": False}
    frame = pd.DataFrame([[features[name] for name in G_FEATURES]], columns=G_FEATURES)
    model = artifacts()["g"]
    label = int(model.predict(frame)[0])
    score = float(-model.decision_function(frame)[0])
    return {
        "sensor_anomaly": bool(label == -1),
        "anomaly_score": score,
        "anomaly_model_ready": True,
    }


def predict_all(latest: dict[str, Any] | None, records: list[dict[str, Any]]) -> dict[str, Any]:
    if latest is None:
        return {"model_ready": False}
    a = artifacts()
    threshold = float(a["threshold"]["soil_moisture_threshold"])
    current = current_prediction(latest)
    features = history_features(records)
    future = future_prediction(features)
    anomaly = anomaly_prediction(features)
    predicted30 = future["soil_after_30m"]
    predicted60 = future["soil_after_60m"]
    current_soil = latest.get("soil_percent")
    need30 = need_after(predicted30, threshold)
    need60 = need_after(predicted60, threshold)
    q33 = float(a["derived"]["drying_rate_q33"])
    q66 = float(a["derived"]["drying_rate_q66"])
    drying_label, drying_rate = drying_class(
        features.get("soil_now") if features else None,
        features.get("soil_60m_ago") if features else None,
        q33,
        q66,
    )
    return {
        "device_id": latest["device_id"],
        "timestamp": latest["timestamp"],
        "sample_id": latest["id"],
        "current": current,
        "future": {
            **future,
            "need_watering_after_30m": need30,
            "need_watering_after_60m": need60,
            "threshold": threshold,
        },
        "derived": {
            "estimated_minutes_to_watering": estimate_minutes(
                current_soil,
                predicted30,
                predicted60,
                threshold,
            ),
            "drying_class": drying_label,
            "drying_rate_30m": drying_rate,
        },
        "anomaly": anomaly,
        "latest_reading": latest,
    }

