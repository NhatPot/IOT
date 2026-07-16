# ESP32 Smart Irrigation Monitor

Firmware doc DHT11 va cam bien do am dat dien dung, cung cap API HTTP,
dashboard web truc tiep tu ESP32 va lop dieu khien relay may bom an toan.
ESP32 nhan lenh tu AI Server; AI Server khong dieu khien GPIO truc tiep.

## Phan cung va chan ket noi

| Thiet bi | Chan ESP32 |
|---|---|
| DHT11 DATA | GPIO18 |
| Soil Moisture AOUT | GPIO34 (ADC1) |
| Relay IN qua transistor NPN | GPIO26 (HIGH = ON, LOW = OFF) |
| Nguon hai cam bien | 3V3 |
| GND hai cam bien | GND chung |

Khong noi GPIO26 truc tiep vao IN cua module relay 5V neu chua do dien ap.
Dung tang dem NPN/MOSFET va dien tro keo xuong de relay luon OFF luc ESP32
khoi dong/reset.

## Wi-Fi

Thong tin Wi-Fi cuc bo nam trong `secrets.h`. File nay duoc `.gitignore` de
tranh dua mat khau len Git.

ESP32 chi ho tro Wi-Fi 2.4 GHz. Neu khong ket noi duoc Wi-Fi nha, firmware se
phat mang du phong co ten `ESP32-Irrigation`. Mat khau mang du phong nam trong
`secrets.h`.

Dia chi truy cap:

- Khi vao duoc Wi-Fi nha: xem IP tren Serial Monitor hoac mo
  `http://esp32-irrigation.local`.
- Khi dung mang du phong: ket noi dien thoai/may tinh vao mang ESP32 va mo
  `http://192.168.4.1`.

## API

- `GET /api/readings`: mau cam bien moi nhat, cap nhat moi 2 giay.
- `GET /api/status`: thong tin ket noi, hieu chuan va nguong dataset.
- `GET /api/pump/status`: trang thai relay, lenh, thoi gian con lai va gioi han.

API tren ESP32 chi cho doc. Lenh RUN/STOP duoc tao tren AI Server. Firmware:

- Lay cau hinh moi 5 giay tai `GET /api/v1/pump/config`.
- Hoi lenh moi 1 giay tai `GET /api/v1/pump/commands/next`.
- Gui ACK `accepted`, `running`, `completed`, `stopped`, `rejected` hoac
  `failed` ve AI Server.
- Gui telemetry may bom dinh ky ve `POST /api/v1/pump/status`.

Do day la do an mot nguoi dung trong mang LAN, request giua ESP32 va AI Server
khong can API key. Cac gioi han thoi gian va khoa an toan may bom van duoc kiem
tra tren ca server va firmware.

## Khoa an toan may bom

- Relay OFF ngay khi boot; `master_enabled` mac dinh OFF cho den khi tai duoc
  cau hinh hop le tu AI Server.
- Mat/loi API cau hinh se vo hieu hoa dieu khien. Lenh STOP van luon hop le.
- Gioi han cung trong firmware: toi da 30 giay moi lan va 60 giay moi ngay.
  Cau hinh server chi co the giam, khong the tang hai gioi han nay.
- Bo dem ngay duoc luu trong NVS, nen khoi dong lai ESP32 khong xoa han muc.
- `esp_timer` one-shot ngat GPIO26 doc lap voi cac HTTP call; relay van tu tat
  dung deadline neu server cham hoac mat ket noi giua mot lan chay.
- Moi command co ID va duoc cache de request lap khong lam bom chay lai.
- Command dang chay va ACK ket thuc duoc luu trong NVS. Neu mat dien/reset,
  GPIO26 van OFF khi boot va firmware gui lai ACK `stopped`; neu ACK ket thuc
  bi mat mang, firmware thu lai ma khong bat relay lan nua.
- Lenh het han, thoi gian he thong chua dong bo, duration khong hop le hoac da
  vuot han muc deu bi tu choi.
- Khong co lenh ON vo thoi han: moi lenh RUN bat buoc co `duration_ms`.

Han muc ngay duoc tinh theo thoi gian thuc relay da ON. Truoc khi relay ON,
firmware tam giu toan bo thoi gian yeu cau trong NVS; neu mat dien giua lan
bom, han muc van duoc tinh theo huong bao thu.

Vi du:

```json
{
  "sample_id": 42,
  "timestamp": "2026-07-14T23:59:00+07:00",
  "dht_status": "OK",
  "temperature_c": 32.4,
  "air_humidity_pct": 57.0,
  "soil_raw": 1238,
  "soil_mV": 1150,
  "soil_percent": 100.0,
  "soil_dataset": 984.83,
  "pump_prediction": 0,
  "watering_prediction": "ENOUGH_WATER",
  "wifi_rssi": -55,
  "ip": "192.168.1.50"
}
```

## Dashboard va xuat du lieu

Dashboard goi API moi 2 giay, hien thi the thong so, bieu do 60 mau va bang 50
mau gan nhat. Toi da 5.000 mau duoc luu trong `localStorage` cua trinh duyet,
tuong duong khoang 2 gio 46 phut neu trang luon duoc mo.

Nut `Xuat Excel .xlsx` tao workbook OOXML truc tiep trong trinh duyet. Nut
`Xuat CSV` tao file UTF-8 co the mo bang Excel.

ESP32 van doc cam bien khi dashboard dong, nhung phien ban nay khong ghi lich
su vao flash de tranh hao mon bo nho. Muon ghi lien tuc khi khong mo trinh
duyet, can bo sung microSD, database hoac server o giai doan sau.

## Nap chuong trinh

Chon `ESP32 Dev Module`, dung Serial Monitor `115200 baud`, sau do nap file
`esp32_sensor_test.ino`. Can cai cac thu vien:

- DHT sensor library
- Adafruit Unified Sensor
