# ESP32 Smart Irrigation + AI Server

The project contains the trained public-dataset pipeline, a FastAPI server,
the realtime dashboard, the ESP32 edge integration, and a fail-safe pump-control
software layer. Pump control is **locked and OFF by default**.

## Start the server

From the project root:

```powershell
python -m uvicorn ai_server.app.main:app --host 0.0.0.0 --port 8000
```

The dashboard and ESP32 API are intended for one operator on a trusted LAN and
do not require access tokens. The server still enforces finite run times,
cooldowns, daily limits and the ESP32 command checks. A dedicated pump-test
command is always finite at three seconds but intentionally does not consume
the irrigation daily budget. Do not expose port 8000 to the public Internet.

The server dashboard is `http://<computer-lan-ip>:8000/`.
The current development machine uses `http://192.168.31.115:8000/`.

## Retrain and test

```powershell
scripts\train_ai_models.ps1
```

This reads `data/raw/dataset_1` and `data/raw/dataset_2`, writes the four model
artifacts and metrics below `ai_server`, and regenerates
`esp32_sensor_test/ml_model_coefficients.h` for the edge modules.

## Device URLs

- ESP32 diagnostic dashboard: `http://192.168.31.114/`
- AI Server dashboard: `http://192.168.31.115:8000/`
- Unified API: `http://192.168.31.115:8000/api/v1/predict/all?device_id=esp32`

The IP address can change if the router gives a new DHCP lease. There is no
pump or relay connected in the current commissioning stage. GPIO26 is reserved
for the later relay driver, but firmware boots it LOW and keeps control disabled
until it receives valid server configuration.

## Pump-control commissioning

Read [`docs/PUMP_CONTROL.md`](docs/PUMP_CONTROL.md) before connecting a relay or
pump. It documents the state machine, API, default limits, software-only
checks, and the later supervised hardware commissioning sequence.

## Reset the AI runtime session

The **Reset dữ liệu AI** button in the sensor-log toolbar starts a new runtime
session on both the AI Server and ESP32. After an explicit confirmation it
removes sensor readings, old pump commands/events, the active watering-cycle
history and the daily runtime counter. Trained model artifacts, thresholds and
pump configuration are preserved. The reset is rejected while the relay or a
pump command is active.

This operation is intentionally destructive and can allow a new automatic
watering cycle on the same day. Use it only while supervising the system and
after checking the actual soil moisture and water already delivered.
