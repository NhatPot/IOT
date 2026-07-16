# ESP32 Smart Irrigation + AI Server

The project now contains the trained public-dataset pipeline, a FastAPI server,
the realtime dashboard, and the ESP32 edge integration.

## Start the server

From the project root:

```powershell
python -m uvicorn ai_server.app.main:app --host 0.0.0.0 --port 8000
```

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
pump-control code in this version; all outputs are predictions only.

