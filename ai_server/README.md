# Smart Irrigation AI Server

The server is the reference implementation for Modules A-G and the unified
Module H API. The ESP32 can run the lightweight A-F inference locally, while
this server keeps the durable history and runs the Isolation Forest anomaly
detector.

## Train artifacts

From the project root:

```powershell
python ai_server/training/train_all.py
```

The command reads the immutable copies in `data/raw/dataset_1` and
`data/raw/dataset_2`, writes model/config/report artifacts below `ai_server`,
and exports the raw-space Module A coefficients to
`ai_server/exports/module_a_coefficients.h`.

## Run the API

```powershell
python -m uvicorn ai_server.app.main:app --host 0.0.0.0 --port 8000
```

Open `http://localhost:8000/` for the dashboard and `http://localhost:8000/docs`
for the OpenAPI view.

