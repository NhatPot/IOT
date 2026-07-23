from __future__ import annotations

import csv
import ipaddress
import io
import json
import os
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Literal
from urllib.error import HTTPError, URLError
from urllib.request import Request as UrlRequest, urlopen

from fastapi import FastAPI, Header, HTTPException, Query, Request, Response
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from openpyxl import Workbook
from pydantic import BaseModel, Field, model_validator

from . import db
from . import pump
from .config import DEFAULT_DEVICE_ID, UI_DIR
from .ml import artifacts, predict_all


_pump_device_hosts: dict[str, str] = {}


class ReadingIn(BaseModel):
    device_id: str = Field(default=DEFAULT_DEVICE_ID, min_length=1, max_length=64)
    timestamp: datetime | None = None
    temperature_c: float | None = None
    air_humidity_pct: float | None = None
    soil_percent: float | None = None
    soil_dataset: float | None = None
    soil_raw: float | None = None
    soil_mV: float | None = None
    pump_prediction: int | None = None
    source: str = "esp32"


class PumpConfigUpdate(BaseModel):
    master_enabled: bool | None = None
    auto_enabled: bool | None = None
    shadow_mode: bool | None = None
    flow_ml_s: float | None = Field(default=None, gt=0, le=1000)
    manual_max_seconds: float | None = Field(default=None, ge=0.5, le=30)
    auto_pulse_seconds: float | None = Field(default=None, ge=0.5, le=30)
    soak_seconds: int | None = Field(default=None, ge=10, le=86400)
    max_auto_pulses: int | None = Field(default=None, ge=1, le=20)
    cooldown_minutes: int | None = Field(default=None, ge=1, le=1440)
    daily_max_seconds: float | None = Field(default=None, gt=0, le=60)
    soil_start_threshold: float | None = Field(default=None, ge=0, le=100)
    soil_stop_target: float | None = Field(default=None, ge=0, le=100)
    probability_threshold: float | None = Field(default=None, ge=0.5, le=1)
    stale_after_seconds: int | None = Field(default=None, ge=5, le=600)


class PumpCommandIn(BaseModel):
    device_id: str = Field(default=DEFAULT_DEVICE_ID, min_length=1, max_length=64)
    action: Literal["run", "stop"]
    mode: Literal["manual", "auto"] = "manual"
    duration_ms: int | None = Field(default=None, ge=0, le=30000)
    duration_seconds: float | None = Field(default=None, ge=0.5, le=30)
    idempotency_key: str | None = Field(default=None, min_length=1, max_length=128)
    reason: str | None = Field(default=None, max_length=500)

    @model_validator(mode="after")
    def finite_run_duration(self) -> "PumpCommandIn":
        if self.action == "run" and self.duration_ms is not None and self.duration_ms < 500:
            raise ValueError("RUN duration_ms must be at least 500 ms")
        return self


class PumpAckIn(BaseModel):
    device_id: str = Field(default=DEFAULT_DEVICE_ID, min_length=1, max_length=64)
    status: Literal["accepted", "running", "completed", "rejected", "failed", "stopped"]
    message: str | None = Field(default=None, max_length=500)
    actual_duration_ms: int | None = Field(default=None, ge=0, le=30000)


class PumpDeviceIn(BaseModel):
    device_id: str = Field(default=DEFAULT_DEVICE_ID, min_length=1, max_length=64)


class PumpStatusIn(BaseModel):
    device_id: str = Field(default=DEFAULT_DEVICE_ID, min_length=1, max_length=64)
    relay_on: bool
    mode: Literal["idle", "manual", "auto", "local", "edge_auto", "test"] = "idle"
    pump_state: str = Field(default="idle", min_length=1, max_length=32)
    control_enabled: bool | None = None
    active_command_id: str | None = Field(default=None, max_length=128)
    active_until: datetime | None = None
    remaining_ms: int = Field(default=0, ge=0, le=30000)
    firmware_uptime_ms: int | None = Field(default=None, ge=0)
    daily_runtime_ms: int | None = Field(default=None, ge=0)
    last_error: str | None = Field(default=None, max_length=500)


app = FastAPI(title="Smart Irrigation AI API", version="1.0.0")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=False,
    allow_methods=["*"],
    allow_headers=["*"],
)
app.mount("/ui", StaticFiles(directory=UI_DIR), name="ui")


@app.on_event("startup")
def startup() -> None:
    db.init_db()
    artifacts()


def latest_or_404(device_id: str) -> dict[str, Any]:
    row = db.latest(device_id)
    if row is None:
        raise HTTPException(status_code=404, detail="No readings for this device")
    return row


def prediction_for(device_id: str) -> dict[str, Any]:
    latest = latest_or_404(device_id)
    return predict_all(latest, db.recent(device_id, 2500))


@app.get("/", include_in_schema=False)
def dashboard() -> FileResponse:
    return FileResponse(
        UI_DIR / "index.html",
        headers={"Cache-Control": "no-store, max-age=0"},
    )


@app.get("/health")
def health() -> dict[str, Any]:
    return {"status": "ok", "service": "smart-irrigation-ai", "models_loaded": True}


@app.get("/api/v1/model-info")
def model_info() -> dict[str, Any]:
    a = artifacts()
    return {
        "module_a": a["a_config"],
        "threshold": a["threshold"],
        "derived": a["derived"],
        "models": ["A: LogisticRegression", "B: LinearRegression 30m", "C: LinearRegression 60m", "G: IsolationForest"],
    }


@app.post("/api/v1/readings")
def ingest(reading: ReadingIn) -> dict[str, Any]:
    timestamp = reading.timestamp or datetime.now(timezone.utc)
    data = reading.model_dump()
    data["timestamp"] = timestamp.isoformat()
    row_id = db.insert_reading(data)
    row = db.latest(reading.device_id)
    assert row is not None
    recent = db.recent(reading.device_id, 2500)
    prediction = predict_all(row, recent)
    try:
        pump_plan = pump.auto_plan_after_ingest(row, recent, prediction)
    except Exception as exc:  # Sensor ingestion must remain available in fail-safe OFF mode.
        pump_plan = {"evaluated": False, "queued": False, "reason": f"auto planner safe failure: {exc}"}
    return {"accepted": True, "reading_id": row_id, "prediction": prediction, "pump_plan": pump_plan}


@app.get("/api/v1/readings/latest")
def latest_reading(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return latest_or_404(device_id)


@app.get("/api/v1/readings/history")
def history(device_id: str = DEFAULT_DEVICE_ID, limit: int = Query(default=120, ge=1, le=10000)) -> list[dict[str, Any]]:
    return db.recent(device_id, limit)


@app.get("/api/v1/predict/all")
@app.get("/predict/all")
def predict_all_endpoint(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return prediction_for(device_id)


@app.get("/api/v1/predict/current")
@app.get("/predict/current")
def predict_current_endpoint(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return prediction_for(device_id)["current"]


@app.get("/api/v1/predict/future")
@app.get("/predict/future")
def predict_future_endpoint(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return prediction_for(device_id)["future"]


@app.get("/api/v1/predict/anomaly")
@app.get("/predict/anomaly")
def predict_anomaly_endpoint(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return prediction_for(device_id)["anomaly"]


@app.get("/api/v1/pump/config")
def pump_config(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return pump.config(device_id)


@app.put("/api/v1/pump/config")
def update_pump_config(
    update: PumpConfigUpdate,
    device_id: str = DEFAULT_DEVICE_ID,
) -> dict[str, Any]:
    try:
        return pump.apply_config(device_id, update.model_dump(exclude_none=True))
    except pump.PumpRuleError as exc:
        raise HTTPException(status_code=422, detail=str(exc)) from exc


@app.get("/api/v1/pump/status")
def pump_status(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    return pump.status(device_id)


@app.post("/api/v1/pump/status")
def report_pump_status(
    report: PumpStatusIn,
    request: Request,
) -> dict[str, Any]:
    if request.client is not None:
        try:
            ipaddress.ip_address(request.client.host)
        except ValueError:
            pass
        else:
            _pump_device_hosts[report.device_id] = request.client.host
    # Preserve explicit JSON null so firmware can clear stale nullable state,
    # while omitted optional fields remain unchanged.
    changes = report.model_dump(exclude={"device_id"}, exclude_unset=True)
    if report.active_until is not None:
        changes["active_until"] = report.active_until.isoformat()
    state = pump.update_status(report.device_id, changes)
    return {"accepted": True, "state": state}


def _post_to_esp32(host: str, path: str, operation: str) -> dict[str, Any]:
    address = f"[{host}]" if ":" in host else host
    target = f"http://{address}{path}"
    outbound = UrlRequest(target, data=b"", method="POST")
    try:
        with urlopen(outbound, timeout=4) as response:
            payload = json.loads(response.read().decode("utf-8"))
    except HTTPError as exc:
        detail = exc.read().decode("utf-8", errors="replace")
        raise HTTPException(status_code=409, detail=f"ESP32 rejected {operation}: {detail}") from exc
    except (URLError, TimeoutError, json.JSONDecodeError) as exc:
        raise HTTPException(status_code=503, detail=f"Cannot reach the ESP32 {operation} API") from exc
    if payload.get("accepted") is not True:
        raise HTTPException(status_code=409, detail=str(payload.get("error") or f"ESP32 rejected {operation}"))
    return payload


def _post_pump_test_to_device(host: str) -> dict[str, Any]:
    return _post_to_esp32(host, "/api/pump/test/start", "pump test")


def _post_reset_ai_session_to_device(host: str) -> dict[str, Any]:
    return _post_to_esp32(
        host, "/api/system/reset-ai-session", "AI session reset"
    )


@app.post("/api/v1/pump/test")
def test_pump(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    host = _pump_device_hosts.get(device_id)
    if not host:
        raise HTTPException(status_code=503, detail="ESP32 address is not available; wait for device telemetry")
    return {"accepted": True, "device": _post_pump_test_to_device(host)}


@app.post("/api/v1/system/reset-ai-session")
def reset_ai_session(device_id: str = DEFAULT_DEVICE_ID) -> dict[str, Any]:
    state = pump.status(device_id)
    if state.get("relay_on") or state.get("active_command_id"):
        raise HTTPException(
            status_code=409,
            detail="Pump must be idle before resetting the AI session",
        )
    host = _pump_device_hosts.get(device_id)
    if not host:
        raise HTTPException(
            status_code=503,
            detail="ESP32 address is not available; wait for device telemetry",
        )
    device_result = _post_reset_ai_session_to_device(host)
    removed = db.reset_ai_session(device_id)
    return {
        "accepted": True,
        "device_id": device_id,
        "device": device_result,
        **removed,
    }


@app.post("/api/v1/pump/commands")
def create_pump_command(
    request: PumpCommandIn,
    idempotency_key: str | None = Header(default=None, alias="Idempotency-Key"),
) -> dict[str, Any]:
    if request.action == "run":
        if request.duration_ms is not None and request.duration_seconds is not None:
            raise HTTPException(status_code=422, detail="Provide duration_ms or duration_seconds, not both")
        if request.duration_ms is None and request.duration_seconds is None:
            raise HTTPException(status_code=422, detail="RUN requires a finite duration")
        duration_ms = request.duration_ms if request.duration_ms is not None else round(float(request.duration_seconds) * 1000)
    else:
        duration_ms = 0
    try:
        command, created = pump.create_command(
            device_id=request.device_id,
            action=request.action,
            mode=request.mode,
            duration_ms=duration_ms,
            requested_by="web",
            idempotency_key=idempotency_key or request.idempotency_key,
            message=request.reason,
        )
    except pump.PumpRuleError as exc:
        raise HTTPException(status_code=409, detail=str(exc)) from exc
    return {"accepted": True, "created": created, "command": command}


@app.get("/api/v1/pump/commands/next")
def next_pump_command(
    device_id: str = DEFAULT_DEVICE_ID,
) -> dict[str, Any]:
    return {"command": pump.next_command(device_id)}


@app.post("/api/v1/pump/commands/{command_id}/ack")
def acknowledge_pump_command(
    command_id: str,
    ack: PumpAckIn,
) -> dict[str, Any]:
    try:
        command = pump.acknowledge(
            command_id=command_id,
            device_id=ack.device_id,
            status=ack.status,
            message=ack.message,
            actual_duration_ms=ack.actual_duration_ms,
        )
    except KeyError as exc:
        raise HTTPException(status_code=404, detail="Pump command not found for this device") from exc
    except pump.PumpRuleError as exc:
        raise HTTPException(status_code=409, detail=str(exc)) from exc
    return {"accepted": True, "command": command}


@app.post("/api/v1/pump/emergency-stop")
def emergency_stop(
    request: PumpDeviceIn | None = None,
    device_id: str | None = None,
) -> dict[str, Any]:
    target_device = request.device_id if request is not None else (device_id or DEFAULT_DEVICE_ID)
    command, created = pump.emergency_stop(target_device)
    return {"accepted": True, "created": created, "command": command}


@app.get("/api/v1/pump/events")
def pump_events(
    device_id: str = DEFAULT_DEVICE_ID,
    limit: int = Query(default=100, ge=1, le=1000),
) -> list[dict[str, Any]]:
    return pump.events(device_id, limit)


def export_rows(device_id: str) -> list[dict[str, Any]]:
    return db.all_readings(device_id, 10000)


@app.get("/api/v1/export.csv")
def export_csv(device_id: str = DEFAULT_DEVICE_ID) -> Response:
    rows = export_rows(device_id)
    output = io.StringIO()
    if rows:
        writer = csv.DictWriter(output, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)
    return Response(
        content=output.getvalue(),
        media_type="text/csv; charset=utf-8",
        headers={"Content-Disposition": f'attachment; filename="{device_id}_readings.csv"'},
    )


@app.get("/api/v1/export.xlsx")
def export_xlsx(device_id: str = DEFAULT_DEVICE_ID) -> StreamingResponse:
    rows = export_rows(device_id)
    workbook = Workbook()
    sheet = workbook.active
    sheet.title = "Sensor Data"
    if rows:
        headers = list(rows[0].keys())
        sheet.append(headers)
        for row in rows:
            sheet.append([row.get(key) for key in headers])
        sheet.freeze_panes = "A2"
        sheet.auto_filter.ref = sheet.dimensions
    stream = io.BytesIO()
    workbook.save(stream)
    stream.seek(0)
    return StreamingResponse(
        stream,
        media_type="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        headers={"Content-Disposition": f'attachment; filename="{device_id}_readings.xlsx"'},
    )
