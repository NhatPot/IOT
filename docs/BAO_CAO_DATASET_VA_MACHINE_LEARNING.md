# BÁO CÁO DATASET, MACHINE LEARNING VÀ TÍCH HỢP AI

## Hệ thống tưới tiêu thông minh ESP32 + AI Server

**Phiên bản báo cáo:** 1.0  
**Ngày kiểm kê:** 15/07/2026  
**Phạm vi:** mã nguồn, dataset và model artifact đang có trong project  
**Trạng thái hệ thống:** giám sát và dự đoán; chưa điều khiển relay hoặc máy bơm thật

---

## 1. Tóm tắt điều hành

Project xây dựng hệ thống IoT giám sát môi trường cây trồng bằng ESP32, cảm biến DHT11 và cảm biến độ ẩm đất điện dung Capacitive Soil Moisture Sensor v1.2. ESP32 đọc dữ liệu, hiển thị dashboard cục bộ, thực hiện một phần suy luận ML tại biên và gửi dữ liệu qua Wi-Fi đến AI Server. AI Server lưu lịch sử trong SQLite, chạy các model scikit-learn, cung cấp REST API, dashboard thời gian thực và chức năng xuất CSV/Excel.

Phiên bản hiện tại sử dụng **hai dataset public để huấn luyện**:

1. **DS1** gồm 3.000 quan sát, dùng huấn luyện Module A để phân loại nhu cầu tưới hiện tại.
2. **DS2** gồm 960 quan sát liên tục trong 20 ngày, chu kỳ 30 phút, dùng huấn luyện Module B, C, G và tạo quy tắc cho Module D, E, F.

Tổng cộng có **4 model đã huấn luyện**:

- Module A: `StandardScaler + LogisticRegression`.
- Module B: `LinearRegression` dự đoán độ ẩm đất sau 30 phút.
- Module C: `LinearRegression` dự đoán độ ẩm đất sau 60 phút.
- Module G: `StandardScaler + IsolationForest` phát hiện bất thường.

Module D, E, F không có model riêng mà là các hàm suy luận từ kết quả B/C và thống kê DS2. Module H là lớp API tổng hợp. File log ESP32 và database SQLite **chưa được dùng để train**, chỉ là dữ liệu vận hành/kiểm thử thực tế.

Kết quả chính hiện có:

| Module | Bài toán | Chỉ số chính |
|---|---|---:|
| A | Phân loại cần tưới hiện tại | Accuracy 99,83%; F1 99,84% |
| B | Hồi quy độ ẩm sau 30 phút | MAE 1,188; RMSE 2,478; R² 0,883 |
| C | Hồi quy độ ẩm sau 60 phút | MAE 2,097; RMSE 3,876; R² 0,713 |
| G | Phát hiện bất thường không giám sát | 48/958 mẫu bị gắn anomaly với contamination 5% |

Các kết quả trên chứng minh pipeline có thể chạy hoàn chỉnh, nhưng chưa đủ để bật bơm tự động. Trước giai đoạn điều khiển cần hiệu chuẩn cảm biến trong đất thật, thu thêm dữ liệu tại chỗ, sửa bất nhất Module F, đánh giá thêm baseline và bổ sung lớp an toàn phần cứng.

---

## 2. Mục tiêu và phạm vi hệ thống

### 2.1. Mục tiêu kỹ thuật

- Đọc nhiệt độ và độ ẩm không khí bằng DHT11.
- Đọc ADC của cảm biến độ ẩm đất điện dung bằng ESP32.
- Quy đổi ADC thành độ ẩm đất 0-100% và sang thang DS1 khi cần.
- Dự đoán nhu cầu tưới hiện tại.
- Dự đoán độ ẩm đất sau 30 và 60 phút khi có đủ lịch sử.
- Ước lượng thời gian còn lại trước khi chạm ngưỡng tưới.
- Phân loại tốc độ biến đổi độ ẩm đất.
- Phát hiện mẫu cảm biến bất thường.
- Lưu dữ liệu trên server và hiển thị gần thời gian thực.
- Cho phép tải dữ liệu CSV và Excel để phân tích tiếp.

### 2.2. Ngoài phạm vi phiên bản hiện tại

- Chưa đóng/cắt relay hoặc máy bơm.
- Chưa có cơ chế fail-safe phần cứng cho máy bơm.
- Chưa dùng dữ liệu ESP32 tại nhà để tái huấn luyện model.
- Chưa huấn luyện LSTM, Random Forest hoặc ensemble.
- Chưa đánh giá chéo trên nhiều khu vườn, loại đất, mùa hoặc cảm biến khác nhau.
- Chưa triển khai HTTPS và xác thực bắt buộc trên mạng LAN.

---

## 3. Kiến trúc tổng thể

```mermaid
flowchart LR
    DHT[DHT11\nNhiệt độ + độ ẩm KK] --> ESP[ESP32 Dev Module]
    SOIL[Capacitive Soil Sensor v1.2\nADC đất] --> ESP
    ESP -->|Dashboard HTTP cục bộ| EDGEUI[ESP32 UI]
    ESP -->|POST mỗi 10 giây qua Wi-Fi| API[FastAPI AI Server]
    API --> DB[(SQLite)]
    DB --> ML[Module A-G]
    ML --> API
    API --> WEB[Dashboard AI]
    API --> EXPORT[CSV / Excel / REST API]
```

### 3.1. Phân bổ xử lý

| Thành phần | Trách nhiệm |
|---|---|
| ESP32 | Đọc cảm biến, hiệu chuẩn ADC, chạy A-F dạng hệ số nhẹ, API cục bộ, gửi mẫu lên server |
| AI Server | Lưu lịch sử, chạy A/B/C/G bằng model `.joblib`, tính D/E/F, API tổng hợp, xuất dữ liệu |
| Trình duyệt | Dashboard thời gian thực, biểu đồ, bảng dữ liệu, tải CSV/Excel |
| SQLite | Lưu bền vững dữ liệu ESP32 trên máy chạy AI Server |

Module G hiện chỉ chạy trên AI Server. Model Isolation Forest có kích thước khoảng 1,27 MB và chưa được chuyển thành mã suy luận C++ cho ESP32.

---

## 4. Danh mục dữ liệu trong project

### 4.1. Phân loại theo vai trò

| Mã | File | Vai trò | Có dùng để train? |
|---|---|---|---|
| DS1 gốc | [`data/raw/dataset_1/DS1_Mendeley_original.csv`](../data/raw/dataset_1/DS1_Mendeley_original.csv) | Bản tải từ Mendeley | Có, thông qua bản working giống hệt |
| DS1 working | [`data/raw/dataset_1/DS1_Soil_Moisture_Air_Temperature_Humidity_Motor.csv`](../data/raw/dataset_1/DS1_Soil_Moisture_Air_Temperature_Humidity_Motor.csv) | Nguồn trực tiếp của Module A | Có |
| DS1 archive | [`data/datasets/Soil Moisture, Air Temperature and humidity, and Water Motor onoff Monitor data.AmritpalKaur (1).csv`](../data/datasets/Soil%20Moisture,%20Air%20Temperature%20and%20humidity,%20and%20Water%20Motor%20onoff%20Monitor%20data.AmritpalKaur%20%281%29.csv) | Bản lưu ban đầu | Không đọc trực tiếp bởi script |
| DS2 gốc | [`data/raw/dataset_2/Edge_IoT_Predictive_Irrigation_Dataset.xlsx`](../data/raw/dataset_2/Edge_IoT_Predictive_Irrigation_Dataset.xlsx) | Nguồn của B/C/G và D/E/F | Có |
| DS2 processed | [`data/processed/ds2_features.csv`](../data/processed/ds2_features.csv) | Bảng đặc trưng/target do script tạo | Có, là dữ liệu trung gian có thể kiểm toán |
| ESP32 CSV | [`data/esp32_sensor_data_2026-07-14T17-24-34-448Z.csv`](../data/esp32_sensor_data_2026-07-14T17-24-34-448Z.csv) | Log thử nghiệm cảm biến | Không |
| SQLite runtime | `data/runtime/smart_irrigation.sqlite3` | Lịch sử ESP32 đang nhận trên server | Không |

Ba bản DS1 có cùng SHA-256 nên nội dung hoàn toàn giống nhau. Việc tách `raw`, `processed` và log vận hành giúp bảo toàn dữ liệu gốc và truy vết được pipeline.

### 4.2. Nguồn và giấy phép

#### DS1

- Tên: *Soil Moisture, Air temperature, humidity, and Motor on/off Monitoring data*.
- Tác giả: Amritpal Kaur, Devershi Pallavi Bhatt, Linesh Raja.
- Công bố: 24/07/2023, Version 1.
- DOI: [10.17632/fpdwmm7nrb.1](https://doi.org/10.17632/fpdwmm7nrb.1).
- Trang dữ liệu: [Mendeley Data - DS1](https://data.mendeley.com/datasets/fpdwmm7nrb/1).
- Giấy phép: CC BY-NC 3.0.
- Mô tả nguồn cho biết dữ liệu được thu từ cảm biến độ ẩm đất điện dung và DHT11.

#### DS2

- Tên: *Environmental Sensor Dataset for LSTM-Based Predictive Irrigation in Smart Home Gardening Using Edge IoT*.
- Tác giả: Md Nazmul Howlader, Fatema Tuz Zohora Priyanka.
- Công bố: 01/06/2026, Version 1.
- DOI: [10.17632/jtsyb593fy.1](https://doi.org/10.17632/jtsyb593fy.1).
- Trang dữ liệu: [Mendeley Data - DS2](https://data.mendeley.com/datasets/jtsyb593fy/1).
- Giấy phép: CC BY 4.0.
- Tên dataset có chữ "LSTM-Based", nhưng project chỉ sử dụng dữ liệu và chủ động chọn Linear Regression cho baseline nhẹ, dễ giải thích.

> Khi công bố báo cáo hoặc đưa dữ liệu vào phụ lục, phải trích dẫn đúng DOI và tuân thủ giấy phép. DS1 có điều kiện phi thương mại `NC`.

---

## 5. Phân tích DS1

### 5.1. Cấu trúc

DS1 có 3.000 dòng, 4 cột, không có giá trị thiếu và không có dòng trùng hoàn toàn.

| Cột gốc | Tên chuẩn trong code | Kiểu | Ý nghĩa |
|---|---|---|---|
| `Soil Moisture` | `soil_moisture` | float | Độ ẩm đất theo thang native DS1 |
| `Temperature` | `temperature` | float | Nhiệt độ không khí, °C |
| `Air Humidity` | `humidity` | float | Độ ẩm tương đối, % |
| `Pump Data` | `motor_status` | int | 0 = không tưới, 1 = tưới |

### 5.2. Thống kê mô tả

| Biến | Min | Q1 | Trung vị | Trung bình | Q3 | Max | Độ lệch chuẩn |
|---|---:|---:|---:|---:|---:|---:|---:|
| Soil Moisture | 314,511 | 501,363 | 666,579 | 662,420 | 821,867 | 984,828 | 187,936 |
| Temperature (°C) | 18,002 | 23,321 | 28,362 | 28,443 | 33,596 | 38,993 | 6,019 |
| Air Humidity (%) | 38,000 | 48,662 | 58,975 | 59,387 | 70,138 | 81,267 | 12,428 |

Phân bố nhãn:

| Nhãn `Pump Data` | Số dòng | Tỷ lệ |
|---:|---:|---:|
| 0 | 1.431 | 47,7% |
| 1 | 1.569 | 52,3% |

Hai lớp khá cân bằng. Accuracy của baseline luôn đoán lớp phổ biến nhất chỉ đạt 52,3%.

### 5.3. Quan hệ giữa nhãn và độ ẩm đất

- Lớp 1 có `Soil Moisture` từ 314,511 đến 681,693.
- Lớp 0 có `Soil Moisture` từ 395,465 đến 984,828.
- Quy tắc đơn giản `Soil Moisture < 682 => bật bơm` đã đạt 99,93% trên toàn DS1.

Điều này giải thích vì sao Logistic Regression đạt kết quả rất cao: mô hình chủ yếu học lại một ranh giới theo độ ẩm đất. Đây là baseline hợp lệ cho demo, nhưng không được diễn giải là đã tổng quát tốt cho mọi loại đất/cảm biến.

### 5.4. Tiền xử lý và chia dữ liệu

Pipeline Module A trong [`train_all.py`](../ai_server/training/train_all.py):

1. Đổi tên bốn cột về tên chuẩn.
2. Chỉ giữ ba feature và một target.
3. Loại dòng thiếu bằng `dropna()`; dữ liệu hiện tại không mất dòng nào.
4. Chuyển target thành `int`.
5. Chia 80% train và 20% test bằng `train_test_split`.
6. Dùng `stratify=y` để giữ tỷ lệ lớp.
7. Dùng `random_state=42` để tái lập.
8. Chuẩn hóa bằng `StandardScaler` nằm trong cùng `Pipeline` với model để tránh xử lý không nhất quán lúc inference.

Kích thước:

- Train: 2.400 dòng.
- Test: 600 dòng.

### 5.5. Cấu hình Logistic Regression

| Thuộc tính | Giá trị |
|---|---|
| Feature order | `soil_moisture`, `temperature`, `humidity` |
| StandardScaler mean | 661,526928; 28,413507; 59,312653 |
| StandardScaler scale | 186,336299; 6,055451; 12,341333 |
| `max_iter` | 2.000 |
| `random_state` | 42 |
| Ngưỡng phân lớp | Probability >= 0,5 |
| Positive class | 1 = cần tưới |

Mô hình xác suất:

```text
p(cần tưới) = 1 / (1 + exp(-z))
```

Sau khi gộp phép chuẩn hóa vào hệ số raw, phương trình đang xuất sang ESP32 là:

```text
z = 36,34087954
    - 0,0531816917 * soil_moisture
    + 0,0005945043 * temperature
    - 0,0011698634 * humidity
```

Tại nhiệt độ và độ ẩm trung bình của DS1, biên `z = 0` tương ứng `soil_moisture ≈ 682,346`, gần đúng ngưỡng 682 đã quan sát trong dataset.

### 5.6. Kết quả Module A

| Chỉ số | Giá trị |
|---|---:|
| Accuracy | 0,998333 |
| Precision | 0,996825 |
| Recall | 1,000000 |
| F1-score | 0,998410 |

Confusion matrix, hàng là nhãn thật và cột là nhãn dự đoán theo thứ tự `[0, 1]`:

|  | Dự đoán 0 | Dự đoán 1 |
|---|---:|---:|
| Thật 0 | 285 | 1 |
| Thật 1 | 0 | 314 |

Mô hình bỏ sót 0 mẫu cần tưới trong tập test, nhưng có 1 false positive. Kết quả cần được trình bày cùng hạn chế "target gần như là một quy tắc ngưỡng độ ẩm".

---

## 6. Phân tích DS2

### 6.1. Cấu trúc và chất lượng chuỗi thời gian

DS2 có một sheet tên `Sheet1`, gồm 960 dòng và 8 cột gốc.

| Cột | Kiểu | Vai trò trong project |
|---|---|---|
| `Timestamp` | datetime dạng chuỗi | Sắp xếp, tạo lag và target |
| `Day` | int | Chỉ số ngày, giữ để kiểm toán |
| `Time` | string | Thời gian HH:MM, giữ để kiểm toán |
| `Temperature_C` | float | Feature B/C/G |
| `Humidity_pct` | int | Feature B/C/G |
| `Soil_Moisture_pct` | float | Feature chính và target B/C |
| `Light_Intensity` | int | Có trong raw nhưng không dùng ở v1 |
| `Pump_Status` | int | Giữ trong processed, không dùng làm target B/C/G |

Kiểm tra chất lượng:

- Không có ô thiếu trong dữ liệu gốc.
- Không có dòng trùng.
- Không có timestamp trùng.
- Từ `2026-04-01 00:00` đến `2026-04-20 23:30`.
- Mọi khoảng thời gian liên tiếp đều đúng 30 phút.
- 20 ngày x 48 mẫu/ngày = 960 mẫu.

### 6.2. Thống kê mô tả

| Biến | Min | Q1 | Trung vị | Trung bình | Q3 | Max | Độ lệch chuẩn |
|---|---:|---:|---:|---:|---:|---:|---:|
| Temperature_C (°C) | 25,0 | 25,5 | 29,0 | 29,161 | 32,525 | 35,0 | 3,390 |
| Humidity_pct (%) | 61 | 66 | 75 | 74,484 | 83 | 88 | 8,563 |
| Soil_Moisture_pct | 46,6 | 59,6 | 63,6 | 65,773 | 68,325 | 85,0 | 9,155 |
| Light_Intensity | 0 | 0 | 25 | 287,390 | 640,25 | 949 | 347,984 |

Phân bố `Pump_Status` rất lệch:

| Pump_Status | Số dòng | Tỷ lệ |
|---:|---:|---:|
| 0 | 932 | 97,08% |
| 1 | 28 | 2,92% |

Project không dùng `Pump_Status` của DS2 làm target phân loại, do đó sự mất cân bằng này không trực tiếp ảnh hưởng B/C/G.

### 6.3. Tạo đặc trưng

Script chuyển tên cột, parse timestamp, sắp xếp tăng dần, loại timestamp trùng và xác nhận chu kỳ 30 phút. Sau đó tạo:

| Đặc trưng | Công thức/ý nghĩa |
|---|---|
| `soil_now` | Độ ẩm đất tại thời điểm hiện tại |
| `temperature` | Nhiệt độ hiện tại |
| `humidity` | Độ ẩm không khí hiện tại |
| `soil_30m_ago` | `soil_now.shift(1)` |
| `soil_60m_ago` | `soil_now.shift(2)` |
| `soil_change_30m` | `soil_now - soil_30m_ago` |
| `rolling_mean_3` | Trung bình 3 mẫu hiện tại, -30m, -60m |
| `rolling_std_3` | Độ lệch chuẩn tổng thể của 3 mẫu, `ddof=0` |
| `hour_of_day` | Giờ + phút/60 |
| `soil_after_30m` | `soil_now.shift(-1)` |
| `soil_after_60m` | `soil_now.shift(-2)` |

File processed vẫn có 960 dòng để giữ lineage. Các giá trị NaN chỉ xuất hiện tự nhiên ở biên chuỗi do lag/rolling/target:

- `soil_30m_ago`, `soil_change_30m`, `soil_after_30m`: thiếu 1 dòng.
- `soil_60m_ago`, `rolling_mean_3`, `rolling_std_3`, `soil_after_60m`: thiếu 2 dòng.

Khi train, từng module tự loại đúng các dòng không đủ feature/target.

### 6.4. Cách chia train/test cho chuỗi thời gian

B và C không shuffle. Sau khi bỏ NaN:

- Dùng 80% dòng đầu theo thời gian để train.
- Dùng 20% dòng cuối để test.

| Module | Dòng dùng được | Train | Test |
|---|---:|---:|---:|
| B, target +30 phút | 957 | 765 | 192 |
| C, target +60 phút | 956 | 764 | 192 |
| G, không cần target | 958 | Huấn luyện toàn bộ 958 | Không có tập test có nhãn anomaly |

Cách chia B/C đúng nguyên tắc tránh rò rỉ tương lai từ việc shuffle chuỗi thời gian. Tuy nhiên, project chưa có walk-forward validation hoặc `TimeSeriesSplit`.

---

## 7. Cấu hình và kết quả Module B/C

### 7.1. Công thức

Hai model đều là hồi quy tuyến tính không chuẩn hóa feature:

```text
y_hat = intercept + sum(coefficient_i * feature_i)
```

B và C dùng cùng thứ tự 9 feature nhưng có target, hệ số và file model riêng.

### 7.2. Hệ số đã huấn luyện

| Feature | Module B, +30m | Module C, +60m |
|---|---:|---:|
| Intercept | 18,89484575 | 32,39273761 |
| `soil_now` | 0,60647265 | 0,58072042 |
| `temperature` | -0,24283330 | -0,38836120 |
| `humidity` | -0,10819961 | -0,17294727 |
| `soil_30m_ago` | 0,13004733 | 0,11893507 |
| `soil_60m_ago` | -0,02904915 | -0,04050721 |
| `soil_change_30m` | 0,47642532 | 0,46178536 |
| `rolling_mean_3` | 0,23582361 | 0,21971609 |
| `rolling_std_3` | 0,20880653 | 0,21444751 |
| `hour_of_day` | -0,01290431 | -0,02440688 |

Đơn vị output được ghi là `DS2 soil moisture percent-like scale`.

### 7.3. Kết quả

| Module | Target | MAE | RMSE | R² |
|---|---|---:|---:|---:|
| B | `soil_after_30m` | 1,187750 | 2,478132 | 0,882534 |
| C | `soil_after_60m` | 2,097135 | 3,876059 | 0,712629 |

Sai số tăng ở mốc 60 phút là hợp lý vì khoảng dự báo xa hơn.

### 7.4. So sánh baseline persistence bổ sung

Phép kiểm tra độc lập trên đúng tập test đã dùng trong code, với baseline `dự đoán tương lai = soil_now`:

| Horizon | Model | MAE | RMSE | R² |
|---|---|---:|---:|---:|
| +30m | Linear Regression B | 1,188 | 2,478 | 0,883 |
| +30m | Persistence baseline | **0,994** | 2,608 | 0,870 |
| +60m | Linear Regression C | 2,097 | 3,876 | 0,713 |
| +60m | Persistence baseline | **1,753** | 4,084 | 0,681 |

Linear Regression cải thiện RMSE và R², nhưng MAE lại cao hơn baseline ở cả hai horizon. Vì vậy báo cáo khoa học không nên chỉ kết luận model "tốt" dựa trên R²; cần nêu rõ trade-off và tiếp tục thử nghiệm feature/model sau khi có dữ liệu thật.

### 7.5. Đa cộng tuyến

Trong 9 feature có các quan hệ tuyến tính chính xác:

```text
soil_change_30m = soil_now - soil_30m_ago
rolling_mean_3 = (soil_now + soil_30m_ago + soil_60m_ago) / 3
```

Ma trận feature có rank 7 trong khi có 9 cột, condition number chưa chuẩn hóa khoảng `2,74 x 10^16`. Do đó hệ số riêng lẻ của B/C không ổn định về mặt diễn giải dù dự đoán tổng thể vẫn chạy. Nên bỏ feature dư thừa hoặc dùng Ridge/ElasticNet trong nghiên cứu mở rộng.

---

## 8. Module D, E, F suy luận từ kết quả

### 8.1. Module D - Cần tưới trong tương lai

Ngưỡng tưới DS2 là phân vị 25% của `Soil_Moisture_pct`:

```text
threshold_DS2 = 59,6
need_after_30m = predicted_soil_30m < 59,6
need_after_60m = predicted_soil_60m < 59,6
```

Ngưỡng này là lựa chọn thống kê của project, chưa phải ngưỡng sinh học đã kiểm chứng cho một giống cây cụ thể.

### 8.2. Module E - Thời gian còn lại trước khi cần tưới

Module E nội suy tuyến tính theo từng đoạn:

- Nếu hiện tại đã `<= threshold`: trả 0 phút.
- Nếu dự đoán +30 phút cắt ngưỡng: nội suy trong 0-30 phút.
- Nếu dự đoán +60 phút cắt ngưỡng: nội suy trong 30-60 phút.
- Nếu +60 phút vẫn trên ngưỡng: trả `> 60 phút`.
- Nếu chưa đủ lịch sử hoặc prediction thiếu: trả `null`.

Các trường hợp biên đã có unit test trong [`test_derived.py`](../ai_server/tests/test_derived.py).

### 8.3. Module F - Phân loại tốc độ khô

Cấu hình hiện được lấy từ phân vị của `soil_change_30m` trên DS2:

```text
q33 = -0,6
q66 = 0,1
```

Mã runtime server và ESP32 lại tính:

```text
rate = soil_now - soil_60m_ago
```

Sau đó đang gán:

- `rate < -0,6` => `SLOW`.
- `-0,6 <= rate <= 0,1` => `NORMAL`.
- `rate > 0,1` => `FAST`.

#### Vấn đề cần sửa trước khi dùng Module F trong kết luận đồ án

1. Ngưỡng được học từ biến đổi 30 phút nhưng runtime so sánh biến đổi 60 phút.
2. Biến ESP32 tên `dryingRate30m` nhưng thực chất lấy mẫu cách 60 phút.
3. Với định nghĩa `current - past`, giá trị âm lớn về độ lớn mới biểu thị đất giảm ẩm nhanh. Nhãn hiện tại gán giá trị âm mạnh thành `SLOW` và giá trị dương thành `FAST`, ngược trực giác vật lý.

Trong báo cáo kết quả nên ghi Module F là **đã triển khai kỹ thuật nhưng cần hiệu chỉnh quy ước dấu/thời gian trước khi nghiệm thu chức năng**.

---

## 9. Module G - Isolation Forest

### 9.1. Mục đích

Module G phát hiện tổ hợp cảm biến khác thường mà không cần nhãn anomaly. Đây là unsupervised anomaly detection, không phải bộ phân loại có ground truth.

### 9.2. Feature và pipeline

Thứ tự 6 feature:

1. `soil_now`
2. `temperature`
3. `humidity`
4. `soil_change_30m`
5. `rolling_mean_3`
6. `rolling_std_3`

Cấu hình:

| Thuộc tính | Giá trị |
|---|---|
| Pipeline | `StandardScaler + IsolationForest` |
| Số cây | 100 |
| `contamination` | 0,05 |
| `random_state` | 42 |
| `n_jobs` | -1 |
| Dòng train | 958 |
| Định nghĩa score API | `-decision_function`; càng lớn càng bất thường |

### 9.3. Kết quả trên tập train DS2

| Nhóm | Số dòng |
|---|---:|
| Normal | 910 |
| Anomaly | 48 |

Khoảng `decision_function` là từ -0,115043 đến 0,201023. Số anomaly gần 5% là hệ quả trực tiếp của tham số `contamination=0.05`, không phải bằng chứng rằng model đạt accuracy 95%. Muốn đánh giá precision/recall của G cần bộ dữ liệu có nhãn bất thường hoặc quy trình chuyên gia xác nhận thủ công.

---

## 10. Bảng tổng hợp Module A-H

| Module | Chức năng | Dataset | Phương pháp | Train? | Chạy trên ESP32 | Chạy trên server |
|---|---|---|---|---:|---:|---:|
| A | Cần tưới ngay và xác suất | DS1 | StandardScaler + Logistic Regression | Có | Có, hệ số raw | Có, `.joblib` |
| B | Độ ẩm sau 30 phút | DS2 | Linear Regression | Có | Có, sau khi đủ lịch sử | Có |
| C | Độ ẩm sau 60 phút | DS2 | Linear Regression | Có | Có, sau khi đủ lịch sử | Có |
| D | Cần tưới sau 30/60 phút | Output B/C | So ngưỡng 59,6 | Không | Có | Có |
| E | Số phút còn lại | Output B/C | Nội suy tuyến tính từng đoạn | Không | Có | Có |
| F | Tốc độ khô | DS2 + lịch sử | Phân vị q33/q66 | Không | Có, cần sửa logic | Có, cần sửa logic |
| G | Bất thường cảm biến | DS2 | StandardScaler + Isolation Forest | Có | Không | Có |
| H | API hợp nhất | A-G | FastAPI backend | Không | Client | Có |

---

## 11. Tích hợp cảm biến và quy đổi thang đo

### 11.1. Chân và cấu hình đọc

| Thành phần | ESP32 |
|---|---|
| DHT11 DATA | GPIO18 |
| Soil Sensor AOUT | GPIO34, ADC1 |
| Nguồn cảm biến | 3V3 |
| GND | GND chung |

Firmware dùng ADC 12-bit, miền lý thuyết 0-4095. Mỗi lần đọc đất lấy trung bình 20 mẫu, cách nhau 5 ms.

### 11.2. Hiệu chuẩn hai điểm hiện tại

```text
SOIL_RAW_DRY = 2646,57
SOIL_RAW_WET = 1238,71
```

Quy đổi:

```text
soil_percent = (SOIL_RAW_DRY - raw)
               / (SOIL_RAW_DRY - SOIL_RAW_WET) * 100
soil_percent được chặn trong [0, 100]
```

Với cảm biến điện dung đang dùng, ADC giảm khi độ ẩm tăng. Do đó raw gần 2647 tương ứng khoảng 0% và raw gần 1239 tương ứng khoảng 100% theo hiệu chuẩn hiện tại.

Hai điểm hiện có chủ yếu là trạng thái ngoài môi trường và cắm trong nước. Nước không đại diện đầy đủ cho đất bão hòa. Trước điều khiển thật cần đo nhiều mẫu đất, nhiều mức ẩm và lặp lại theo loại đất.

### 11.3. Mapping sang thang DS1 cho Module A

```text
DS1_MIN = 314,511
DS1_MAX = 984,828
soil_dataset = DS1_MIN + soil_percent / 100 * (DS1_MAX - DS1_MIN)
```

Biên Logistic khoảng 682,346 tương ứng khoảng 54,87% trên mapping ESP32. Hằng `DATASET_PUMP_THRESHOLD = 682` tương ứng khoảng 54,82%.

### 11.4. Thang DS2 cho B/C/D/F/G

B/C/G được train bằng `Soil_Moisture_pct` DS2, miền 46,6-85,0. Runtime dùng trực tiếp `soil_percent` 0-100 của ESP32 làm `soil_now`. Đây là giả định hai đại lượng có cùng ý nghĩa phần trăm, nhưng hiện chưa có phép hiệu chuẩn vật lý chứng minh chúng tương đương.

Không được dùng giá trị `soil_dataset` của DS1 làm đầu vào B/C/G. Hai thang có mục đích khác nhau:

- `soil_dataset`: mapping 314,511-984,828 dành cho A.
- `soil_percent`: phần trăm 0-100 dành cho B/C/D/E/F/G.

---

## 12. Dữ liệu ESP32 thực tế hiện có

### 12.1. File CSV thử nghiệm cố định

File [`esp32_sensor_data_2026-07-14T17-24-34-448Z.csv`](../data/esp32_sensor_data_2026-07-14T17-24-34-448Z.csv) có:

- 369 mẫu.
- Khoảng thời gian 00:11:55 đến 00:24:31 ngày 15/07/2026, GMT+7.
- Chu kỳ trung vị 2 giây, min 2 giây, max 6 giây.
- Không có giá trị thiếu và không có dòng trùng.

| Biến | Min | Trung vị | Trung bình | Max |
|---|---:|---:|---:|---:|
| Temperature (°C) | 32,0 | 32,4 | 32,470 | 32,9 |
| Air Humidity (%) | 57 | 57 | 57 | 57 |
| Soil raw | 1194 | 2645 | 2539,16 | 2682 |
| Soil mV | 1112 | 2301 | 2214,12 | 2402 |
| Soil percent | 0 | 0,1 | 7,678 | 100 |
| Soil dataset | 314,51 | 315,26 | 365,975 | 984,83 |

Trong 369 mẫu có 344 mẫu được dự đoán cần tưới, tương đương 93,22%. Log chứa cả trạng thái cảm biến ngoài môi trường và thử trong nước, nên không phải phân bố tự nhiên của một chậu cây.

### 12.2. Database runtime

ESP32 gửi một mẫu lên server mỗi 10 giây. SQLite lưu:

- `device_id`, `timestamp`.
- `temperature_c`, `air_humidity_pct`.
- `soil_percent`, `soil_dataset`, `soil_raw`, `soil_mv`.
- `pump_prediction`, `source`, `created_at`.

Database là dữ liệu động nên số dòng thay đổi liên tục. Nó phục vụ history feature, dashboard và export; chưa nằm trong pipeline train hiện tại.

### 12.3. Đánh giá mức độ đại diện

Log ESP32 hiện chưa đủ để train model tổng quát vì:

- Khoảng thời gian ngắn.
- Độ ẩm không khí hầu như không thay đổi.
- Độ ẩm đất tập trung gần 0%, xen một số mẫu thử nước gần 100%.
- Không có nhãn tưới do người dùng/chuyên gia xác nhận độc lập.
- Chưa có dữ liệu cây trồng, loại đất, thời điểm tưới, lượng nước và phản ứng sau tưới.

---

## 13. Cơ chế lịch sử 30/60 phút

### 13.1. AI Server

ESP32 gửi dữ liệu khoảng mỗi 10 giây. Khi dự đoán tương lai, server tìm:

- Mẫu hiện tại.
- Mẫu gần mốc -30 phút, sai số cho phép tối đa 8 phút.
- Mẫu gần mốc -60 phút, sai số cho phép tối đa 8 phút.

Khi chưa đủ hai lag, B/C/G và D/E/F trả `null` hoặc trạng thái `model_ready=false`. Vì vậy hệ thống cần khoảng 60 phút lịch sử liên tục sau khi database bắt đầu nhận dữ liệu để có output đầy đủ.

### 13.2. ESP32 edge

Firmware giữ 3 mẫu lịch sử, mỗi mẫu cách 30 phút. Sau lần thu thứ ba, ESP32 mới có đủ hiện tại/-30m/-60m để chạy B-F cục bộ. Dữ liệu này nằm trong RAM và bị mất khi reset hoặc mất điện.

---

## 14. AI Server, API và lưu trữ

### 14.1. Công nghệ

- Python 3.13.9 tại môi trường đã kiểm kê.
- FastAPI.
- Uvicorn.
- pandas, NumPy.
- scikit-learn.
- joblib.
- openpyxl.
- SQLite chuẩn Python.
- HTML/CSS/JavaScript thuần cho dashboard.

### 14.2. Endpoint chính

| Method | Endpoint | Chức năng |
|---|---|---|
| GET | `/health` | Trạng thái server/model |
| POST | `/api/v1/readings` | Nhận dữ liệu ESP32 |
| GET | `/api/v1/readings/latest` | Mẫu mới nhất |
| GET | `/api/v1/readings/history` | Lịch sử cảm biến |
| GET | `/api/v1/predict/current` | Kết quả A |
| GET | `/api/v1/predict/future` | Kết quả B/C/D |
| GET | `/api/v1/predict/anomaly` | Kết quả G |
| GET | `/api/v1/predict/all` | JSON tổng hợp A-G, Module H |
| GET | `/api/v1/model-info` | Model registry, threshold, cấu hình |
| GET | `/api/v1/export.csv` | Xuất lịch sử CSV |
| GET | `/api/v1/export.xlsx` | Xuất lịch sử Excel |
| GET | `/docs` | OpenAPI/Swagger UI |

### 14.3. Chu kỳ hoạt động

- ESP32 đọc cảm biến: 2 giây.
- ESP32 cập nhật dashboard cục bộ/API: gần 2 giây.
- ESP32 đẩy server: 10 giây.
- AI dashboard tải prediction/history/model-info: 2 giây.

---

## 15. Mã huấn luyện và khả năng tái lập

### 15.1. Nguồn sự thật

Core train đầy đủ nằm tại [`ai_server/training/train_all.py`](../ai_server/training/train_all.py). Các file `train_module_a.py`, `train_module_b.py`, `train_module_c.py`, `train_module_g.py` chỉ là entrypoint gọi lại hàm trong core, giúp tránh sai khác feature engineering giữa các lần train.

### 15.2. Lệnh tái huấn luyện

Từ thư mục gốc project:

```powershell
python ai_server/training/train_all.py
python -m pytest ai_server/tests -q
```

Hoặc:

```powershell
scripts\train_ai_models.ps1
```

Cài đặt và chạy toàn bộ từ đầu:

```powershell
scripts\setup_ai_server.ps1
scripts\run_ai_server.ps1
```

### 15.3. Đầu ra của một lần train

- Bốn file `.joblib` trong `ai_server/models/`.
- JSON cấu hình trong `ai_server/configs/`.
- JSON metric trong `ai_server/reports/`.
- `data/processed/ds2_features.csv`.
- Header hệ số cho ESP32 tại `esp32_sensor_test/ml_model_coefficients.h`.
- Header hệ số A để kiểm tra tại `ai_server/exports/module_a_coefficients.h`.

### 15.4. Phiên bản thư viện

Ràng buộc trong `requirements.txt`:

```text
pandas>=3.0,<4
numpy>=2.0,<3
scikit-learn>=1.7,<2
scipy>=1.14,<2
joblib>=1.4,<2
fastapi>=0.115,<1
uvicorn[standard]>=0.34,<1
openpyxl>=3.1,<4
pytest>=8,<10
httpx>=0.27,<1
```

Môi trường được kiểm kê:

| Gói | Phiên bản |
|---|---:|
| Python | 3.13.9 |
| pandas | 3.0.3 |
| NumPy | 2.4.0 |
| scikit-learn | 1.9.0 |
| joblib | 1.5.3 |
| FastAPI | 0.115.0 |
| Uvicorn | 0.30.6 |
| openpyxl | 3.1.5 |

**Lưu ý:** Uvicorn đang chạy được nhưng phiên bản 0.30.6 thấp hơn ràng buộc `>=0.34` trong `requirements.txt`. Trước khi đóng gói môi trường báo cáo nên chạy lại `pip install -r ai_server/requirements.txt` và lưu `pip freeze` để tránh khác biệt môi trường.

### 15.5. Kết quả test

Tại thời điểm kiểm kê:

```text
3 passed in 0.02s
```

Test hiện mới bao phủ D/E/F. Chưa có automated test cho quá trình train, metric regression, API ingestion, mapping cảm biến và parity giữa ESP32 với Python.

---

## 16. Model artifact và cấu hình

| Artifact | Kích thước | SHA-256 |
|---|---:|---|
| `model_a_logistic.joblib` | 1.713 B | `39ad34f30feca986f40e39c928e71e91934fd08e60a958482e2da5c79c0ad0f9` |
| `model_b_linear_30m.joblib` | 1.135 B | `1713e32b6868dfc518de4ae3235f9abbacbc9f0c199819fceedc939481c1aca8` |
| `model_c_linear_60m.joblib` | 1.135 B | `219b6c311c81f67128414a0dd6501d203553b26a564c08689e0a30584f1c852d` |
| `model_g_isolation_forest.joblib` | 1.270.496 B | `56d2323c5237ec58bf098fa45fb9a8a4f407c8f1dbe6b814524407da78fdd0c5` |

Các model được tạo lúc khoảng 11:34 ngày 15/07/2026 theo timestamp của project.

> File `.joblib` chỉ là artifact inference. Mã Python trong `ai_server/training/` mới là nguồn để tái huấn luyện và kiểm toán thuật toán.

---

## 17. Data lineage và checksum

| File dữ liệu | SHA-256 |
|---|---|
| DS1 original | `30021b341d45ae5f3f94f653091b822a47cc78097cd1a79681f4bd93bfe3803d` |
| DS1 working | `30021b341d45ae5f3f94f653091b822a47cc78097cd1a79681f4bd93bfe3803d` |
| DS1 archive | `30021b341d45ae5f3f94f653091b822a47cc78097cd1a79681f4bd93bfe3803d` |
| DS2 original XLSX | `840cb77e743ca6846d6d097cf054cb67c33f2286c547ab1a05adfc78be222686` |
| DS2 processed CSV | `4a07e497e529e569de6f48a6ba421d84c6877fe896702adc60d734cd7d984ba5` |
| ESP32 CSV thử nghiệm | `aa090d6f293afa7d8aa209d9f1cd72e98c1cb439fb8135bffc1faeb6c5c9aedd` |

Checksum giúp chứng minh file gốc không bị thay đổi và cho phép tái lập đúng kết quả metric.

---

## 18. Các hạn chế khoa học và kỹ thuật

### 18.1. Hạn chế dữ liệu

- DS1 không có cấu trúc thời gian rõ để dự báo 30/60 phút.
- Nhãn DS1 gần như được sinh từ một ngưỡng soil moisture, làm kết quả A rất cao nhưng bài toán đơn giản.
- DS2 chỉ có 960 mẫu từ một hệ thống trong 20 ngày.
- DS2 không đại diện cho nhiều loại đất, cây, mùa và điều kiện khí hậu.
- Dữ liệu ESP32 tại nhà hiện quá ngắn và không cân bằng để train.
- Chưa có ground truth độ ẩm thể tích VWC hoặc phương pháp cân khối lượng đất.
- Chưa có nhãn anomaly để đánh giá G bằng precision/recall.

### 18.2. Hạn chế mô hình

- B/C chưa có time-series cross-validation.
- B/C có đa cộng tuyến chính xác giữa các feature.
- B/C chưa chặn output về miền vật lý 0-100 hoặc miền DS2 46,6-85,0.
- B/C chưa lưu khoảng tin cậy hoặc độ bất định của prediction.
- MAE của B/C chưa vượt persistence baseline trong phép kiểm tra bổ sung.
- A chưa được kiểm tra trên dữ liệu cảm biến thực có nhãn độc lập.
- G dùng contamination cố định 5%, cần xác nhận thủ công.
- F đang bất nhất giữa 30/60 phút và quy ước nhãn theo dấu.

### 18.3. Hạn chế triển khai

- Lịch sử edge nằm trong RAM, reset sẽ phải chờ lại 60 phút.
- ESP32 gửi HTTP thường, chưa mã hóa TLS.
- API key có thể để trống; cấu hình hiện phù hợp demo LAN hơn production.
- Chưa giới hạn số lần tưới, thời gian bơm tối đa, thời gian nghỉ hoặc bảo vệ cạn nước.
- Chưa có watchdog riêng cho actuator vì actuator chưa triển khai.
- IP LAN có thể đổi theo DHCP.

---

## 19. Kế hoạch cải tiến đề xuất

### Mức ưu tiên 1 - phải làm trước khi bật bơm

1. Sửa Module F về cùng horizon và đúng quy ước dấu.
2. Hiệu chuẩn cảm biến đất bằng đất thật tại ít nhất 5-10 mức ẩm, lặp lại nhiều lần.
3. Xác định ngưỡng tưới theo loại cây/đất, không chỉ dùng phân vị dataset.
4. Thêm relay driver cách ly, diode/bảo vệ phù hợp và nguồn bơm riêng.
5. Thêm giới hạn thời gian bơm, khóa chống bật liên tục, phát hiện bồn cạn và chế độ manual override.
6. Chỉ cho phép actuator chạy khi DHT/soil hợp lệ, dữ liệu không anomaly và kết nối ở trạng thái an toàn.

### Mức ưu tiên 2 - nâng độ tin cậy ML

1. Thu dữ liệu ESP32 nhiều ngày/tuần trong chậu thật.
2. Ghi sự kiện tưới, lượng nước, loại đất, cây, ánh sáng và nhãn chuyên gia.
3. Tạo train/validation/test theo thời gian, giữ test cuối hoàn toàn độc lập.
4. So sánh B/C với persistence, Ridge, ElasticNet và mô hình cây nhẹ.
5. Loại feature tuyến tính dư thừa hoặc dùng regularization.
6. Thêm walk-forward validation và báo cáo sai số theo ngày/khung giờ.
7. Kiểm tra prediction ngoài miền, thêm clipping hoặc validation rule có ghi log.
8. Tạo tập anomaly có nhãn bằng cách mô phỏng rút cảm biến, chập, ADC cố định, spike và mất dữ liệu.

### Mức ưu tiên 3 - vận hành và bảo mật

1. Chỉ vận hành trong mạng LAN tin cậy và không công khai cổng server ra Internet.
2. Dùng reverse proxy HTTPS nếu truy cập ngoài LAN.
3. Cố định IP bằng DHCP reservation hoặc dùng mDNS.
4. Tạo backup/rotation cho SQLite.
5. Ghi version firmware, model và calibration kèm từng bản ghi.
6. Thêm cảnh báo stale data khi ESP32 ngừng gửi.

---

## 20. Cấu trúc đề xuất cho báo cáo đồ án

Có thể dùng file này làm nguồn cho các chương:

### Chương 1 - Giới thiệu

- Bài toán tưới thủ công và lãng phí nước.
- Mục tiêu IoT + AI.
- Phạm vi chỉ dự đoán, chưa điều khiển bơm ở bản hiện tại.

### Chương 2 - Cơ sở lý thuyết

- ESP32, ADC 12-bit, DHT11 và cảm biến điện dung.
- Logistic Regression và sigmoid.
- Linear Regression, MAE, RMSE, R².
- Isolation Forest và anomaly score.
- REST API, FastAPI, SQLite.

### Chương 3 - Dữ liệu và phương pháp

- Nguồn, DOI, giấy phép DS1/DS2.
- Data dictionary và thống kê mô tả.
- Chia train/test.
- Feature engineering lag/rolling/time.
- Cấu hình A/B/C/G và quy tắc D/E/F.
- Mapping cảm biến ESP32 sang thang model.

### Chương 4 - Thiết kế hệ thống

- Sơ đồ khối cảm biến -> ESP32 -> Wi-Fi -> AI Server -> dashboard.
- Chân kết nối và chu kỳ lấy mẫu.
- API, database và giao diện.
- Edge inference so với server inference.

### Chương 5 - Kết quả

- Metric A/B/C.
- Phân bố anomaly G.
- Biểu đồ dữ liệu ESP32.
- Screenshot dashboard ESP32 và AI Server.
- So sánh Linear Regression với persistence baseline.

### Chương 6 - Thảo luận và hướng phát triển

- Domain shift DS1/DS2 so với cảm biến thật.
- Hạn chế hiệu chuẩn hai điểm.
- Đa cộng tuyến B/C.
- Không có ground truth anomaly.
- Bất nhất Module F và kế hoạch sửa.
- Lớp an toàn bắt buộc trước điều khiển bơm.

---

## 21. Checklist tái lập thí nghiệm

- [ ] Xác nhận checksum DS1/DS2 đúng mục 17.
- [ ] Tạo môi trường Python mới và cài `requirements.txt`.
- [ ] Lưu `python --version` và `pip freeze`.
- [ ] Chạy `python ai_server/training/train_all.py`.
- [ ] So sánh JSON metric với `ai_server/reports/`.
- [ ] Chạy `python -m pytest ai_server/tests -q`.
- [ ] Kiểm tra bốn `.joblib` được sinh.
- [ ] Kiểm tra `ml_model_coefficients.h` được cập nhật.
- [ ] Khởi động server và kiểm tra `/health`.
- [ ] Gửi một mẫu ESP32 và kiểm tra `/api/v1/readings/latest`.
- [ ] Chờ đủ 60 phút lịch sử trước khi đánh giá B-G online.
- [ ] Lưu model version, firmware version và calibration cùng kết quả demo.

---

## 22. Tài liệu và file nguồn của project

### Tài liệu thiết kế

- [`Ke_hoach_module_ML_du_lieu_public_ESP32.pdf`](proposal/Ke_hoach_module_ML_du_lieu_public_ESP32.pdf)
- [`De_xuat_do_an_IoT_tuoi_tieu_AI_Server.pdf`](proposal/De_xuat_do_an_IoT_tuoi_tieu_AI_Server.pdf)
- [`data_dictionary.md`](../data/data_dictionary.md)

### Mã huấn luyện

- [`train_all.py`](../ai_server/training/train_all.py)
- [`train_module_a.py`](../ai_server/training/train_module_a.py)
- [`train_module_b.py`](../ai_server/training/train_module_b.py)
- [`train_module_c.py`](../ai_server/training/train_module_c.py)
- [`train_module_g.py`](../ai_server/training/train_module_g.py)

### Mã inference và API

- [`ml.py`](../ai_server/app/ml.py)
- [`derived.py`](../ai_server/app/derived.py)
- [`main.py`](../ai_server/app/main.py)
- [`db.py`](../ai_server/app/db.py)

### Firmware

- [`esp32_sensor_test.ino`](../esp32_sensor_test/esp32_sensor_test.ino)
- [`ml_model_coefficients.h`](../esp32_sensor_test/ml_model_coefficients.h)
- [`dashboard.h`](../esp32_sensor_test/dashboard.h)

### Metric và config

- [`metrics_a.json`](../ai_server/reports/metrics_a.json)
- [`metrics_b.json`](../ai_server/reports/metrics_b.json)
- [`metrics_c.json`](../ai_server/reports/metrics_c.json)
- [`metrics_g.json`](../ai_server/reports/metrics_g.json)
- [`threshold.json`](../ai_server/configs/threshold.json)
- [`derived_modules.json`](../ai_server/configs/derived_modules.json)

---

## 23. Tài liệu tham khảo

1. Kaur, A., Bhatt, D. P., & Raja, L. (2023). *Soil Moisture, Air temperature, humidity, and Motor on/off Monitoring data*. Mendeley Data, Version 1. [https://doi.org/10.17632/fpdwmm7nrb.1](https://doi.org/10.17632/fpdwmm7nrb.1).
2. Howlader, M. N., & Priyanka, F. T. Z. (2026). *Environmental Sensor Dataset for LSTM-Based Predictive Irrigation in Smart Home Gardening Using Edge IoT*. Mendeley Data, Version 1. [https://doi.org/10.17632/jtsyb593fy.1](https://doi.org/10.17632/jtsyb593fy.1).
3. scikit-learn. *LogisticRegression documentation*. [https://scikit-learn.org/stable/modules/generated/sklearn.linear_model.LogisticRegression.html](https://scikit-learn.org/stable/modules/generated/sklearn.linear_model.LogisticRegression.html).
4. scikit-learn. *LinearRegression documentation*. [https://scikit-learn.org/stable/modules/generated/sklearn.linear_model.LinearRegression.html](https://scikit-learn.org/stable/modules/generated/sklearn.linear_model.LinearRegression.html).
5. scikit-learn. *IsolationForest documentation*. [https://scikit-learn.org/stable/modules/generated/sklearn.ensemble.IsolationForest.html](https://scikit-learn.org/stable/modules/generated/sklearn.ensemble.IsolationForest.html).

---

## 24. Kết luận

Project đã có đầy đủ nền tảng của một pipeline IoT + Machine Learning có thể trình diễn và tái lập: hai dataset public được lưu nguyên bản, mã tiền xử lý/huấn luyện, bốn model artifact, metric, cấu hình, hệ số edge, firmware ESP32, database, API và dashboard. Module A đạt kết quả phân loại rất cao; B/C có khả năng dự báo chuỗi thời gian ở mức baseline; G đã hoạt động theo cơ chế phát hiện bất thường không giám sát.

Giá trị lớn nhất của phiên bản hiện tại là chứng minh kiến trúc đầu-cuối hoạt động. Để chuyển từ demo sang hệ thống tưới tự động đáng tin cậy, bước tiếp theo không phải chỉ tăng độ phức tạp model, mà là nâng chất lượng hiệu chuẩn và dữ liệu thực tế, sửa Module F, đánh giá theo thời gian với baseline, bổ sung bảo mật và thiết kế lớp an toàn cho actuator.
