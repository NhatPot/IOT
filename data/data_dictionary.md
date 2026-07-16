# Data dictionary

## DS1 - Module A

Source: Mendeley Data `10.17632/fpdwmm7nrb.1`, downloaded to
`data/raw/dataset_1/DS1_Mendeley_original.csv`. The normalized working copy
`DS1_Soil_Moisture_Air_Temperature_Humidity_Motor.csv` has the same SHA-256
hash as the download.

| Canonical field | Source column | Unit / meaning |
|---|---|---|
| `soil_moisture` | `Soil Moisture` | Dataset-native soil moisture scale, approximately 314.5-984.8 |
| `temperature` | `Temperature` | Degrees Celsius |
| `humidity` | `Air Humidity` | Relative humidity percent |
| `motor_status` | `Pump Data` | 0 = off, 1 = on |

## DS2 - Modules B-G

Source: Mendeley Data `10.17632/jtsyb593fy.1`, CC BY 4.0, downloaded without
editing to `data/raw/dataset_2/Edge_IoT_Predictive_Irrigation_Dataset.xlsx`.

| Canonical field | Source column | Unit / meaning |
|---|---|---|
| `timestamp` | `Timestamp` | Local dataset time, one row every 30 minutes |
| `day` | `Day` | Dataset day index |
| `time` | `Time` | HH:MM text representation |
| `temperature` | `Temperature_C` | Degrees Celsius |
| `humidity` | `Humidity_pct` | Relative humidity percent |
| `soil_moisture` | `Soil_Moisture_pct` | Percent in DS2's native 0-100-style scale |
| `light_intensity` | `Light_Intensity` | Dataset-native light reading; optional for v1 |
| `pump_status` | `Pump_Status` | Recorded pump state; not used as a DS2 soil threshold |

The ESP32 `soil_percent` is mapped to the DS2 percent-like scale for B/C/G.
This is a modelling assumption and must be recalibrated with real soil samples
before pump control is enabled.
