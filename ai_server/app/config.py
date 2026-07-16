from __future__ import annotations

import os
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[2]
AI_ROOT = PROJECT_ROOT / "ai_server"
MODEL_DIR = AI_ROOT / "models"
CONFIG_DIR = AI_ROOT / "configs"
UI_DIR = AI_ROOT / "ui"
DB_PATH = Path(
    os.getenv(
        "AI_DB_PATH",
        str(PROJECT_ROOT / "data" / "runtime" / "smart_irrigation.sqlite3"),
    )
)
AI_API_KEY = os.getenv("AI_API_KEY", "").strip()
DS1_SOIL_MIN = 314.511
DS1_SOIL_MAX = 984.828
DEFAULT_DEVICE_ID = "esp32"


def ensure_runtime_dirs() -> None:
    DB_PATH.parent.mkdir(parents=True, exist_ok=True)

