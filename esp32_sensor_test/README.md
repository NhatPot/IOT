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
- `POST /api/pump/manual/start?seconds=3`: chay bom cuc bo 1-9 giay.
- `POST /api/pump/test/start`: chay test co dinh 3 giay, khong cong han muc ngay.
- `POST /api/pump/manual/stop`: dung relay ngay lap tuc.
- `POST /api/pump/edge/pause`: khoa AI du phong tai ESP32 va tat xung edge.
- `POST /api/pump/edge/resume`: bo khoa, sau do bat buoc xac nhan lai 3 mau.
- `POST /api/system/reset-ai-session`: xoa lich su AI cuc bo, chu ky tuoi va
  bo dem bom trong ngay; chi chap nhan khi relay dang tat.

Lenh thu cong tren dashboard ESP32 duoc xu ly cuc bo va khong can AI Server.
Lenh tu dong/tu xa van co the duoc tao tren AI Server. Firmware hoat dong theo
kien truc hybrid:

- Lay cau hinh moi 5 giay tai `GET /api/v1/pump/config`.
- Luu ban cau hinh an toan cuoi cung vao NVS, gom khoa tong, Auto AI, Shadow,
  nguong dat, xac suat, thoi gian xung, cho ngam, cooldown va han muc ngay.
- Hoi lenh moi 1 giay tai `GET /api/v1/pump/commands/next`.
- Gui ACK `accepted`, `running`, `completed`, `stopped`, `rejected` hoac
  `failed` ve AI Server.
- Gui telemetry may bom dinh ky ve `POST /api/v1/pump/status`.

## AI tu dong ngoai tuyen (hybrid failover)

Khi AI Server hoat dong, server giu quyen lap lich va ESP32 khong tu tao xung
bom. Neu ESP32 khong dong bo duoc cau hinh server trong hon 30 giay, firmware
chuyen sang AI edge bang ban cau hinh da luu. Lan khoi dong ma chua gap server
co thoi gian cho an toan 45 giay.

ESP32 chi dong relay tu dong khi tat ca dieu kien sau dung:

- Cau hinh cuoi co `master_enabled=true`, `auto_enabled=true` va
  `shadow_mode=false`.
- DHT11 va cam bien dat hop le, mau khong cu, ADC khong o muc loi 0/4095.
- Ba mau lien tiep deu thap hon nguong bat dau, chenh le toi da 5%, mo hinh
  Logistic Regression deu de xuat tuoi va xac suat dat nguong cau hinh.
- Bom khong ban, khong trong thoi gian cho ngam/cooldown, chua het so xung va
  chua cham gioi han tong thoi gian trong ngay.

Moi xung edge dung `auto_pulse_seconds`. Sau xung, ESP32 cho
`soak_seconds`, do lai va chi bom tiep neu van thieu nuoc. Sau
`max_auto_pulses`, ESP32 bat buoc cho `cooldown_minutes`. Khi dat dat muc tieu,
chu ky duoc xoa. Trang thai chu ky va thoi diem tuoi duoc luu NVS de reboot
khong bo qua cooldown.

Khi AI Server quay lai, ESP32 tat xung edge dang chay (neu co), dong bo cau
hinh moi va tra quyen lap lich cho server. Dashboard ESP32 hien ro trang thai
server, chinh sach cache, quyet dinh edge, so mau on dinh, so xung va thoi gian
cho con lai.

Nut `DUNG NGAY` khi dang o che do failover dong thoi lat khoa tam dung AI edge,
nen bom khong tu bat lai sau vai mau. Khoa nay duoc luu NVS va chi duoc go bang
nut `Bat lai AI du phong` tren dashboard ESP32.

Do day la do an mot nguoi dung trong mang LAN, request giua ESP32 va AI Server
khong can API key. Cac gioi han thoi gian va khoa an toan may bom van duoc kiem
tra tren ca server va firmware.

## Khoa an toan may bom

- Relay OFF ngay khi boot. Dieu khien tu AI Server phu thuoc `master_enabled`,
  nhung bom thu cong cuc bo van san sang neu timer va NVS khoi tao thanh cong.
- Mat/loi AI Server vo hieu hoa dieu khien tu xa; lenh thu cong cuc bo van
  hoat dong va AI edge co the tiep quan neu chinh sach cuoi cho phep.
- Lenh tuoi thu cong/tu dong co gioi han cung: toi da 30 giay moi lan va 60
  giay moi ngay. Lenh `test` la ngoai le co chu dich: moi lan van co dinh 3
  giay va tu ngat, nhung khong doc/ghi bo dem tuoi theo ngay.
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

Dashboard goi API cam bien moi 2 giay, hien thi the thong so, bieu do 60 mau,
bang 50 mau gan nhat va khu dieu khien bom cuc bo voi nut nhanh 1/3/5 giay,
thoi gian tuy chon 1-9 giay, nut `KIEM TRA BOM` co dinh 3 giay, dem nguoc va
`DUNG NGAY`. Nut test phai qua xac nhan va timer tu ngat, nhung khong bi chan
boi tong thoi gian tuoi trong ngay. Toi da 5.000 mau duoc luu
trong `localStorage` cua trinh duyet, tuong duong khoang 2 gio 46 phut neu
trang luon duoc mo.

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
