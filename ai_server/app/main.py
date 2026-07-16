from __future__ import annotations

import csv
import io
import os
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from fastapi import FastAPI, Header, HTTPException, Query, Response
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from openpyxl import Workbook
from pydantic import BaseModel, Field

from . import db
from .config import AI_API_KEY, DEFAULT_DEVICE_ID, UI_DIR
from .ml import artifacts, predict_all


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


def authorize(api_key: str | None) -> None:
    if AI_API_KEY and api_key != AI_API_KEY:
        raise HTTPException(status_code=401, detail="Invalid API key")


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
    return FileResponse(UI_DIR / "index.html")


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
def ingest(reading: ReadingIn, x_api_key: str | None = Header(default=None)) -> dict[str, Any]:
    authorize(x_api_key)
    timestamp = reading.timestamp or datetime.now(timezone.utc)
    data = reading.model_dump()
    data["timestamp"] = timestamp.isoformat()
    row_id = db.insert_reading(data)
    row = db.latest(reading.device_id)
    assert row is not None
    return {"accepted": True, "reading_id": row_id, "prediction": predict_all(row, db.recent(reading.device_id, 2500))}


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
