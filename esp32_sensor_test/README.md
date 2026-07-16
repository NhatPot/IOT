# ESP32 Smart Irrigation Monitor

Firmware doc DHT11 va cam bien do am dat dien dung, cung cap API HTTP va
dashboard web truc tiep tu ESP32. He thong hien chi du doan nhu cau tuoi,
chua dieu khien relay hoac may bom.

## Phan cung va chan ket noi

| Thiet bi | Chan ESP32 |
|---|---|
| DHT11 DATA | GPIO18 |
| Soil Moisture AOUT | GPIO34 (ADC1) |
| Nguon hai cam bien | 3V3 |
| GND hai cam bien | GND chung |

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

