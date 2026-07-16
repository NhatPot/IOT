# Training code and artifacts

The actual model-training core is in
[`train_all.py`](train_all.py). It is intentionally shared by the individual
entrypoints so that a single change to feature engineering or preprocessing
cannot make the models disagree.

## Individual modules

```powershell
python ai_server/training/train_module_a.py  # DS1 Logistic Regression
python ai_server/training/train_module_b.py  # DS2 Linear Regression, +30m
python ai_server/training/train_module_c.py  # DS2 Linear Regression, +60m
python ai_server/training/train_module_g.py  # DS2 Isolation Forest
```

## Complete reproducible run

```powershell
python ai_server/training/train_all.py
```

The complete run also creates the DS2 processed feature file, threshold and
derived-module configuration, metrics, and the ESP32 header
`esp32_sensor_test/ml_model_coefficients.h`.

## What is stored

| Path | Purpose |
|---|---|
| `ai_server/models/` | Serialized scikit-learn models (`.joblib`) |
| `ai_server/configs/` | Feature order, scaler, coefficients, threshold and derived rules |
| `ai_server/reports/` | Accuracy/precision/recall/F1 or MAE/RMSE/R² metrics |
| `ai_server/exports/` | Exported coefficients for inspection |
| `data/processed/ds2_features.csv` | Auditable DS2 feature/target table |
| `esp32_sensor_test/ml_model_coefficients.h` | B/C/D/E/F edge coefficients generated from the train run |

The `.joblib` files are inference artifacts, not training source. The Python
files in this directory are the source of truth for retraining.

