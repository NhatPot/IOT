# Báo cáo triển khai phần mềm điều khiển máy bơm

## 1. Phạm vi phiên bản hiện tại

Phiên bản này hoàn thiện phần mềm điều khiển từ giao diện web đến ESP32 nhưng
chưa yêu cầu đấu relay hoặc máy bơm. GPIO26 được dành cho ngõ điều khiển relay.
Ngay khi khởi động, firmware đặt chân này ở mức LOW và khóa điều khiển.

Chế độ AI mặc định là `shadow_mode=true`: hệ thống chỉ ghi đề xuất, không tạo
lệnh RUN cho đến khi người vận hành chủ động cho phép.

## 2. Kiến trúc

Luồng điều khiển có ba lớp:

1. Giao diện web gửi yêu cầu trực tiếp đến AI Server trong mạng LAN nội bộ.
2. FastAPI kiểm tra giới hạn, trạng thái và lưu lệnh hữu hạn vào SQLite.
3. ESP32 lấy lệnh bằng polling, xác nhận lệnh với server rồi mới kích GPIO26.

ESP32 luôn là lớp cắt cuối. Timer `esp_timer` chạy độc lập với vòng lặp Arduino
và các lời gọi HTTP, do đó vẫn hạ GPIO26 khi web/server chậm. Server không gửi
lệnh bật relay trực tiếp và không có lệnh bật vô thời hạn.

## 3. Trạng thái an toàn mặc định

| Tham số | Mặc định | Ý nghĩa |
|---|---:|---|
| `master_enabled` | `false` | Khóa tổng mọi lệnh RUN |
| `auto_enabled` | `false` | Không tự tạo lệnh chạy |
| `shadow_mode` | `true` | AI chỉ ghi đề xuất |
| `flow_ml_s` | `26.6667` | Lưu lượng danh định 1,6 L/phút |
| `manual_max_seconds` | `9` | Giới hạn một lệnh thủ công |
| `auto_pulse_seconds` | `3` | Một xung tự động khoảng 80 mL |
| `soak_seconds` | `180` | Chờ nước thấm trước khi đánh giá lại |
| `max_auto_pulses` | `3` | Tối đa ba xung trong một chu kỳ |
| `cooldown_minutes` | `30` | Thời gian nghỉ sau chu kỳ |
| `daily_max_seconds` | `12` | Tổng thời gian RUN dự kiến trong ngày |
| `soil_start_threshold` | `59.6%` | Ngưỡng bắt đầu xét tưới |
| `soil_stop_target` | `65%` | Mục tiêu sau tưới |
| `probability_threshold` | `0.8` | Xác suất cần tưới tối thiểu |
| `stale_after_seconds` | `30` | Tuổi tối đa của dữ liệu cảm biến |

Firmware còn áp dụng giới hạn tuyệt đối không thể tăng từ server: tối đa 30
giây cho một lần chạy và 60 giây mỗi ngày. Ngân sách ngày được lưu bằng
`Preferences`, nên khởi động lại ESP32 không xóa giới hạn đã dùng.

Lệnh kiểm tra phần cứng `POST /api/pump/test/start` là ngoại lệ tách biệt với
RUN tưới: thời gian được đóng cứng ở 3 giây và vẫn dùng timer tự ngắt, nhưng
không đọc hoặc cộng `daily_max_seconds`. Mục đích duy nhất là kiểm tra relay,
nguồn và máy bơm; không dùng endpoint này cho lịch tưới thực tế.

Với lưu lượng danh định, lượng nước ước tính là:

| Thời gian | Lượng nước danh định |
|---:|---:|
| 1 giây | 26,7 mL |
| 3 giây | 80 mL |
| 5 giây | 133,3 mL |
| 9 giây | 240 mL |

Đây chỉ là ước tính. Lưu lượng thực phụ thuộc nguồn 5 V, chiều cao đẩy, ống và
mức nước. Cần đo thực nghiệm rồi cập nhật `flow_ml_s` trước khi bật tự động.

## 4. Quy tắc tạo lệnh tự động

AI Server chỉ ghi đề xuất hoặc tạo một xung tưới khi đồng thời thỏa các điều
kiện sau:

- master và auto đã được bật;
- dữ liệu mới, đầy đủ và nằm trong miền an toàn;
- Module A sẵn sàng và xác suất cần tưới đạt ngưỡng;
- ba mẫu độ ẩm đất gần nhất đều thấp và không dao động bất thường;
- Module B/C đã có đủ lịch sử để dự báo 30/60 phút;
- Module G đã sẵn sàng và không báo bất thường cảm biến;
- không có lệnh RUN khác đang chờ hoặc chạy;
- đã hết thời gian ngấm/cooldown và chưa vượt giới hạn ngày.

Ở `shadow_mode`, toàn bộ điều kiện vẫn được đánh giá nhưng hệ thống chỉ tạo sự
kiện `auto_recommendation`. Khi tắt shadow, mỗi lần chỉ tạo một xung ngắn; sau
đó hệ thống chờ nước ngấm rồi đọc lại cảm biến. Đây là cơ chế pulse-and-soak an
toàn hơn việc dự đoán một thời gian bơm dài trong một lần.

## 5. Cơ chế tránh kích nhầm

- Mọi lệnh RUN có thời hạn nhận 30 giây; lệnh quá hạn không được giao.
- ESP32 kiểm tra `expires_at`, đồng hồ, chế độ, thời lượng và ngân sách ngày.
- ESP32 phải nhận HTTP 2xx khi ACK `accepted` trước khi đặt GPIO26 HIGH.
- Server trả 409 nếu ACK đến trễ cho lệnh đã hủy hoặc hết hạn.
- Mã lệnh được cache trên ESP32 để bỏ qua lệnh trùng.
- SQLite dùng giao dịch để chỉ cho phép một RUN pending/active.
- Tắt master sẽ hủy RUN chưa chạy và xếp một lệnh STOP.
- Mọi STOP là một barrier nguyên tử: khóa master/auto, trở lại shadow mode, hủy
  RUN đang chờ và xếp đúng một STOP ưu tiên. Muốn chạy lại phải chủ động bật
  master sau khi STOP hoàn tất.
- STOP luôn hợp lệ, ưu tiên cao hơn RUN và ESP32 hạ relay trước khi gửi ACK.
- Mất cấu hình server làm ESP32 khóa điều khiển và dừng bơm đang chạy.

## 6. Bảo mật và khởi động server

Trang web dành cho một người vận hành duy nhất trong mạng LAN tin cậy nên các
API điều khiển bơm và kết nối ESP32 không yêu cầu token vì đây là đồ án một
người dùng trong mạng LAN tin cậy. Không mở cổng 8000 ra Internet. Máy chủ và
ESP32 vẫn giữ các giới hạn thời gian, cooldown, ngân sách chạy mỗi ngày, hàng
đợi lệnh hữu hạn và cơ chế dừng khẩn cấp.

## 7. API điều khiển

| Method | Endpoint | Mục đích | Xác thực |
|---|---|---|---|
| GET | `/api/v1/pump/config` | Đọc cấu hình | Công khai trong LAN |
| PUT | `/api/v1/pump/config` | Lưu cấu hình | Không cần token trong LAN |
| GET | `/api/v1/pump/status` | Đọc trạng thái tổng hợp | Công khai trong LAN |
| POST | `/api/v1/pump/status` | ESP32 báo trạng thái | Không cần khóa trong LAN |
| POST | `/api/v1/pump/commands` | Tạo RUN/STOP hữu hạn | Không cần token trong LAN |
| GET | `/api/v1/pump/commands/next` | ESP32 lấy lệnh kế tiếp | Không cần khóa trong LAN |
| POST | `/api/v1/pump/commands/{id}/ack` | ESP32 xác nhận lệnh | Không cần khóa trong LAN |
| POST | `/api/v1/pump/emergency-stop` | Xếp STOP khẩn cấp | Không cần token trong LAN |
| GET | `/api/v1/pump/events` | Đọc nhật ký | Công khai trong LAN |

Ví dụ lệnh thủ công ba giây:

```json
{
  "device_id": "esp32",
  "action": "run",
  "mode": "manual",
  "duration_ms": 3000
}
```

## 8. Kiểm tra phần mềm khi chưa đấu relay

1. Giữ `master_enabled=false`, `auto_enabled=false`, `shadow_mode=true`.
2. Chạy test backend: `python -m pytest ai_server/tests -q`.
3. Biên dịch firmware cho board `ESP32 Dev Module`; chưa cần upload nếu board
   không nối USB.
4. Khởi động server và mở `http://192.168.31.115:8000/`.
5. Kiểm tra cấu hình mặc định, biểu đồ và nhật ký.
6. Không mở cổng server ra Internet; giao diện web điều khiển trực tiếp trong
   mạng LAN và vẫn phải giữ relay/máy bơm ở trạng thái an toàn khi chưa đấu dây.

## 9. Quy trình chạy thật sau khi đấu phần cứng

Chỉ thực hiện khi bơm đã ngập nước và nguồn/relay đúng sơ đồ:

1. Đấu relay nhưng chưa cấp nguồn bơm; xác nhận GPIO26 LOW khi boot.
2. Dùng lệnh 1 giây để xác nhận đúng cực tính relay và nút STOP.
3. Ngâm bơm, đo lượng nước của vài lần chạy 5 giây; tính
   `flow_ml_s = tổng_mL / tổng_giây` và cập nhật giao diện.
4. Chạy thủ công 1–3 giây, theo dõi nước thấm và vị trí cảm biến trong chậu.
5. Thu thập tối thiểu hơn 60 phút dữ liệu để Module B/C và G sẵn sàng.
6. Bật master + auto nhưng giữ shadow; quan sát đề xuất ít nhất vài chu kỳ.
7. Chỉ tắt shadow khi đã thử STOP và có người giám sát lần chạy đầu tiên.
