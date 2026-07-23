#pragma once

const char DASHBOARD_HTML[] PROGMEM = R"DASHBOARD(
<!doctype html>
<html lang="vi">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <meta name="theme-color" content="#071c18">
  <title>ESP32 Smart Irrigation Monitor</title>
  <style>
    :root {
      color-scheme: dark;
      --bg: #061411;
      --panel: rgba(13, 39, 33, .88);
      --panel-2: rgba(17, 49, 41, .78);
      --line: rgba(155, 255, 211, .14);
      --text: #edfdf6;
      --muted: #9fc5b6;
      --green: #5ee9a4;
      --cyan: #60d8e8;
      --amber: #ffc768;
      --red: #ff7a7a;
      --shadow: 0 18px 45px rgba(0, 0, 0, .28);
    }
    * { box-sizing: border-box; }
    body {
      margin: 0;
      min-height: 100vh;
      font-family: Inter, ui-sans-serif, system-ui, -apple-system, "Segoe UI", sans-serif;
      color: var(--text);
      background:
        radial-gradient(circle at 15% 0%, rgba(36, 136, 99, .24), transparent 34rem),
        radial-gradient(circle at 100% 10%, rgba(38, 124, 142, .18), transparent 32rem),
        linear-gradient(155deg, #04100e, var(--bg));
    }
    body::before {
      content: "";
      position: fixed;
      inset: 0;
      pointer-events: none;
      opacity: .22;
      background-image: linear-gradient(var(--line) 1px, transparent 1px),
                        linear-gradient(90deg, var(--line) 1px, transparent 1px);
      background-size: 44px 44px;
      mask-image: linear-gradient(to bottom, black, transparent 80%);
    }
    .shell { width: min(1240px, calc(100% - 28px)); margin: 0 auto; padding: 28px 0 44px; }
    header {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 20px;
      margin-bottom: 22px;
    }
    .brand { display: flex; align-items: center; gap: 14px; }
    .logo {
      width: 48px; height: 48px; display: grid; place-items: center;
      border: 1px solid rgba(94, 233, 164, .35);
      border-radius: 15px;
      background: linear-gradient(145deg, rgba(94,233,164,.20), rgba(96,216,232,.08));
      box-shadow: inset 0 0 24px rgba(94,233,164,.08), var(--shadow);
      font-size: 24px;
    }
    h1 { margin: 0; font-size: clamp(20px, 3vw, 31px); letter-spacing: -.03em; }
    .subtitle { margin-top: 4px; color: var(--muted); font-size: 13px; }
    .status-pill {
      display: inline-flex; align-items: center; gap: 8px;
      padding: 9px 13px; border-radius: 999px;
      border: 1px solid var(--line); background: rgba(8, 29, 24, .78);
      color: var(--muted); font-size: 13px; white-space: nowrap;
    }
    .dot { width: 9px; height: 9px; border-radius: 50%; background: var(--amber); box-shadow: 0 0 12px currentColor; }
    .status-pill.online .dot { background: var(--green); }
    .status-pill.offline .dot { background: var(--red); }
    .grid { display: grid; grid-template-columns: repeat(12, 1fr); gap: 14px; }
    .panel {
      position: relative; overflow: hidden;
      border: 1px solid var(--line); border-radius: 20px;
      background: linear-gradient(145deg, var(--panel), rgba(7, 26, 22, .88));
      box-shadow: var(--shadow); backdrop-filter: blur(12px);
    }
    .metric { grid-column: span 3; min-height: 148px; padding: 19px; }
    .metric::after {
      content: ""; position: absolute; width: 100px; height: 100px;
      right: -35px; bottom: -45px; border-radius: 50%;
      background: var(--accent, var(--green)); opacity: .12; filter: blur(4px);
    }
    .metric-label { color: var(--muted); font-size: 12px; text-transform: uppercase; letter-spacing: .09em; }
    .metric-value { margin-top: 15px; font-size: clamp(29px, 4vw, 43px); font-weight: 720; letter-spacing: -.04em; }
    .metric-unit { margin-left: 5px; color: var(--muted); font-size: 15px; font-weight: 500; }
    .metric-note { margin-top: 8px; color: var(--muted); font-size: 12px; }
    .prediction { --accent: var(--green); }
    .prediction.need { --accent: var(--amber); }
    .prediction .metric-value { font-size: clamp(21px, 3vw, 30px); }
    .chart-panel { grid-column: span 8; padding: 20px; }
    .detail-panel { grid-column: span 4; padding: 20px; }
    .pump-panel { grid-column: span 12; padding: 20px; }
    .table-panel { grid-column: span 12; padding: 20px; }
    .panel-head { display: flex; align-items: center; justify-content: space-between; gap: 12px; margin-bottom: 17px; }
    .panel-title { font-size: 16px; font-weight: 680; }
    .legend { display: flex; flex-wrap: wrap; gap: 12px; color: var(--muted); font-size: 11px; }
    .legend span::before { content: ""; display: inline-block; width: 8px; height: 8px; margin-right: 5px; border-radius: 50%; background: var(--c); }
    canvas { width: 100%; height: 270px; display: block; }
    .details { display: grid; gap: 1px; border: 1px solid var(--line); border-radius: 14px; overflow: hidden; }
    .detail-row { display: flex; justify-content: space-between; gap: 12px; padding: 12px 13px; background: rgba(255,255,255,.025); font-size: 13px; }
    .detail-row span:first-child { color: var(--muted); }
    .detail-row strong { text-align: right; font-variant-numeric: tabular-nums; }
    .toolbar { display: flex; align-items: center; flex-wrap: wrap; gap: 9px; }
    button {
      border: 1px solid rgba(94,233,164,.24); border-radius: 11px;
      padding: 9px 12px; color: var(--text); background: rgba(94,233,164,.09);
      font: inherit; font-size: 12px; font-weight: 650; cursor: pointer;
      transition: transform .16s ease, background .16s ease, border-color .16s ease;
    }
    button:hover { transform: translateY(-1px); background: rgba(94,233,164,.16); border-color: rgba(94,233,164,.42); }
    button.secondary { border-color: var(--line); background: rgba(255,255,255,.035); color: var(--muted); }
    button.primary { border-color: rgba(94,233,164,.52); background: linear-gradient(135deg, rgba(35,139,99,.88), rgba(20,91,70,.88)); }
    button.emergency { border-color: rgba(255,199,104,.58); background: linear-gradient(135deg, rgba(164,104,21,.82), rgba(112,63,15,.82)); color: #ffe2a8; }
    button.danger { border-color: rgba(255,122,122,.55); background: rgba(255,122,122,.12); color: #ffb2b2; }
    button:disabled { cursor: not-allowed; opacity: .45; transform: none; }
    .pump-status-grid { display: grid; grid-template-columns: repeat(4, minmax(0,1fr)); gap: 10px; }
    .pump-status-card { min-height: 92px; padding: 13px; border: 1px solid var(--line); border-radius: 14px; background: rgba(255,255,255,.025); }
    .pump-status-card span { display: block; color: var(--muted); font-size: 10px; text-transform: uppercase; letter-spacing: .08em; }
    .pump-status-card strong { display: block; margin-top: 9px; font-size: 19px; }
    .pump-status-card strong.on { color: var(--green); }
    .pump-status-card small { display: block; margin-top: 5px; color: #779f90; font-size: 10px; }
    .pump-safety { margin: 12px 0; padding: 10px 12px; border: 1px solid rgba(255,199,104,.22); border-radius: 12px; background: rgba(255,199,104,.055); color: #d8bf89; font-size: 11px; line-height: 1.5; }
    .edge-failover { margin: 12px 0; padding: 13px; border: 1px solid rgba(96,216,232,.18); border-radius: 14px; background: rgba(96,216,232,.035); }
    .edge-head { display: flex; align-items: center; justify-content: space-between; gap: 10px; margin-bottom: 10px; }
    .edge-head strong { font-size: 13px; }
    .edge-head span { color: var(--muted); font-size: 10px; }
    .edge-grid { display: grid; grid-template-columns: repeat(4,minmax(0,1fr)); gap: 8px; }
    .edge-item { padding: 10px; border: 1px solid rgba(155,255,211,.10); border-radius: 11px; background: rgba(3,18,15,.42); }
    .edge-item span { display: block; color: var(--muted); font-size: 9px; text-transform: uppercase; letter-spacing: .07em; }
    .edge-item strong { display: block; margin-top: 6px; font-size: 12px; }
    .edge-item small { display: block; margin-top: 4px; color: #779f90; font-size: 9px; line-height: 1.35; }
    .edge-actions { display: flex; justify-content: flex-end; gap: 8px; margin-top: 9px; }
    .edge-actions button { padding: 7px 10px; font-size: 10px; }
    .pump-controls { display: grid; grid-template-columns: minmax(250px,.8fr) minmax(300px,1.2fr); gap: 14px; align-items: end; }
    .preset-group { display: grid; grid-template-columns: repeat(3,1fr); gap: 8px; }
    .preset-group button.active { border-color: rgba(94,233,164,.58); background: rgba(94,233,164,.18); color: var(--green); }
    .duration-label { display: block; margin: 11px 0 6px; color: var(--muted); font-size: 11px; }
    .duration-input { display: flex; align-items: center; overflow: hidden; border: 1px solid var(--line); border-radius: 11px; background: rgba(3,18,15,.62); }
    .duration-input input { width: 100%; min-width: 0; padding: 10px 12px; border: 0; outline: 0; background: transparent; color: var(--text); font: inherit; font-weight: 700; }
    .duration-input span { padding-right: 12px; color: var(--muted); font-size: 11px; }
    .pump-actions { display: grid; grid-template-columns: repeat(3,minmax(0,1fr)); gap: 9px; }
    .pump-actions button { min-height: 42px; }
    .pump-message { min-height: 17px; margin: 9px 2px 0; color: var(--muted); font-size: 11px; }
    .pump-message.success { color: var(--green); }
    .pump-message.error { color: var(--red); }
    .table-wrap { overflow: auto; max-height: 350px; border: 1px solid var(--line); border-radius: 14px; }
    table { width: 100%; border-collapse: collapse; min-width: 950px; font-size: 12px; }
    th { position: sticky; top: 0; z-index: 1; background: #11352c; color: #ccebdd; text-align: left; font-weight: 650; }
    th, td { padding: 10px 12px; border-bottom: 1px solid rgba(155,255,211,.08); white-space: nowrap; }
    td { color: #c5dfd4; font-variant-numeric: tabular-nums; }
    tbody tr:hover { background: rgba(94,233,164,.035); }
    .empty { padding: 28px; color: var(--muted); text-align: center; }
    .footnote { margin: 12px 2px 0; color: #779f90; font-size: 11px; line-height: 1.5; }
    @media (max-width: 900px) {
      .metric { grid-column: span 6; }
      .chart-panel, .detail-panel { grid-column: span 12; }
      .pump-status-grid { grid-template-columns: repeat(2, minmax(0,1fr)); }
      .edge-grid { grid-template-columns: repeat(2, minmax(0,1fr)); }
    }
    @media (max-width: 560px) {
      .shell { width: min(100% - 18px, 1240px); padding-top: 18px; }
      header { align-items: flex-start; flex-direction: column; }
      .metric { grid-column: span 12; min-height: 126px; }
      .panel-head { align-items: flex-start; flex-direction: column; }
      .pump-status-grid, .pump-controls, .pump-actions, .edge-grid { grid-template-columns: 1fr; }
      canvas { height: 220px; }
    }
  </style>
</head>
<body>
  <main class="shell">
    <header>
      <div class="brand">
        <div class="logo">🌱</div>
        <div>
          <h1>Smart Irrigation Monitor</h1>
          <div class="subtitle">ESP32 · DHT11 · Capacitive Soil Moisture v1.2</div>
        </div>
      </div>
      <div id="connection" class="status-pill"><span class="dot"></span><span>Đang kết nối...</span></div>
    </header>

    <section class="grid">
      <article class="panel metric" style="--accent:var(--cyan)">
        <div class="metric-label">Nhiệt độ không khí</div>
        <div class="metric-value"><span id="temperature">--</span><span class="metric-unit">°C</span></div>
        <div class="metric-note" id="dhtStatus">DHT11 đang chờ dữ liệu</div>
      </article>
      <article class="panel metric" style="--accent:#77a7ff">
        <div class="metric-label">Độ ẩm không khí</div>
        <div class="metric-value"><span id="humidity">--</span><span class="metric-unit">%</span></div>
        <div class="metric-note">Relative humidity</div>
      </article>
      <article class="panel metric" style="--accent:var(--green)">
        <div class="metric-label">Độ ẩm đất</div>
        <div class="metric-value"><span id="soilPercent">--</span><span class="metric-unit">%</span></div>
        <div class="metric-note">Hiệu chuẩn 2 điểm khô / nước</div>
      </article>
      <article id="predictionCard" class="panel metric prediction">
        <div class="metric-label">Khuyến nghị hiện tại</div>
        <div id="prediction" class="metric-value">--</div>
        <div id="predictionNote" class="metric-note">Chưa điều khiển bơm</div>
      </article>

      <article class="panel pump-panel">
        <div class="panel-head">
          <div>
            <div class="panel-title">Bơm thủ công tại ESP32</div>
            <div class="subtitle">Điều khiển cục bộ, vẫn hoạt động khi AI Server mất kết nối</div>
          </div>
          <div id="localPumpBadge" class="status-pill"><span class="dot"></span><span>Đang kiểm tra</span></div>
        </div>
        <div class="pump-status-grid">
          <div class="pump-status-card"><span>Relay</span><strong id="localPumpRelay">TẮT</strong><small id="localPumpState">Đang chờ lệnh</small></div>
          <div class="pump-status-card"><span>Thời gian còn lại</span><strong><b id="localPumpRemaining">0.0</b> giây</strong><small>Tự ngắt bằng timer trên ESP32</small></div>
          <div class="pump-status-card"><span>Đã bơm hôm nay</span><strong id="localPumpDaily">0 / 12 giây</strong><small id="localPumpVolume">≈ 0 mL</small></div>
          <div class="pump-status-card"><span>Nguồn điều khiển</span><strong id="localPumpMode">CỤC BỘ</strong><small>Không cần AI Server</small></div>
        </div>
        <div class="pump-safety"><strong>Chế độ an toàn:</strong> lệnh luôn có thời hạn và relay tự tắt trên ESP32. Chỉ chạy khi máy bơm đã ngập trong nước và relay được đấu đúng sơ đồ.</div>
        <div class="edge-failover">
          <div class="edge-head"><strong>AI dự phòng trên ESP32</strong><span>Tiếp quản sau 30 giây mất AI Server</span></div>
          <div class="edge-grid">
            <div class="edge-item"><span>AI Server</span><strong id="edgeServerState">ĐANG KIỂM TRA</strong><small id="edgeServerNote">Chờ đồng bộ cấu hình</small></div>
            <div class="edge-item"><span>Chính sách đã lưu</span><strong id="edgePolicyState">CHƯA CÓ</strong><small id="edgePolicyNote">Master · Auto · Shadow</small></div>
            <div class="edge-item"><span>Quyết định hiện tại</span><strong id="edgeDecision">ĐANG KHỞI ĐỘNG</strong><small id="edgeDecisionNote">Cần 3 mẫu ổn định</small></div>
            <div class="edge-item"><span>Chu kỳ tự động</span><strong id="edgeCycle">0 / 3 XUNG</strong><small id="edgeWait">Sẵn sàng đánh giá</small></div>
          </div>
          <div class="edge-actions">
            <button id="edgePause" class="danger" type="button" onclick="setEdgePause(true)">Tạm dừng AI dự phòng</button>
            <button id="edgeResume" type="button" onclick="setEdgePause(false)">Bật lại AI dự phòng</button>
          </div>
        </div>
        <div class="pump-controls">
          <div>
            <div class="preset-group" role="group" aria-label="Thời gian bơm nhanh">
              <button type="button" data-pump-seconds="1" onclick="setPumpDuration(1)">1 giây</button>
              <button type="button" class="active" data-pump-seconds="3" onclick="setPumpDuration(3)">3 giây</button>
              <button type="button" data-pump-seconds="5" onclick="setPumpDuration(5)">5 giây</button>
            </div>
            <label class="duration-label" for="localPumpDuration">Thời gian chạy thủ công (1–9 giây)</label>
            <div class="duration-input"><input id="localPumpDuration" type="number" min="1" max="9" step="1" value="3" inputmode="numeric"><span>giây</span></div>
          </div>
          <div>
            <div class="pump-actions">
              <button id="localPumpEmergency" class="emergency" type="button" onclick="requestPumpTest()">KIỂM TRA BƠM · 3 GIÂY</button>
              <button id="localPumpRun" class="primary" type="button" onclick="requestLocalPump()">Xác nhận chạy bơm · ≈ 80 mL</button>
              <button id="localPumpStop" class="danger" type="button" onclick="stopLocalPump()">DỪNG NGAY</button>
            </div>
            <div id="localPumpMessage" class="pump-message">Lệnh được xử lý trực tiếp trên ESP32 và không phụ thuộc AI Server.</div>
          </div>
        </div>
      </article>

      <article class="panel chart-panel">
        <div class="panel-head">
          <div class="panel-title">Biểu đồ 60 mẫu gần nhất</div>
          <div class="legend">
            <span style="--c:var(--green)">Đất %</span>
            <span style="--c:var(--cyan)">Nhiệt độ °C</span>
            <span style="--c:#77a7ff">Không khí %</span>
          </div>
        </div>
        <canvas id="chart" aria-label="Biểu đồ cảm biến"></canvas>
      </article>

      <aside class="panel detail-panel">
        <div class="panel-head"><div class="panel-title">Thông tin thiết bị</div></div>
        <div class="details">
          <div class="detail-row"><span>ADC đất</span><strong id="soilRaw">--</strong></div>
          <div class="detail-row"><span>Điện áp đất</span><strong id="soilMv">--</strong></div>
          <div class="detail-row"><span>Thang dataset</span><strong id="soilDataset">--</strong></div>
          <div class="detail-row"><span>Ngưỡng dataset</span><strong>682.00</strong></div>
          <div class="detail-row"><span>Wi‑Fi RSSI</span><strong id="rssi">--</strong></div>
          <div class="detail-row"><span>Địa chỉ IP</span><strong id="ip">--</strong></div>
          <div class="detail-row"><span>Mẫu số</span><strong id="sampleId">--</strong></div>
          <div class="detail-row"><span>Cập nhật</span><strong id="updatedAt">--</strong></div>
        </div>
        <p class="footnote">Dự đoán cảm biến và điều khiển thủ công cục bộ là hai chức năng độc lập.</p>
      </aside>

      <article class="panel table-panel">
        <div class="panel-head">
          <div>
            <div class="panel-title">Nhật ký trong trình duyệt</div>
            <div class="subtitle"><span id="recordCount">0</span> / 5.000 mẫu được lưu cục bộ</div>
          </div>
          <div class="toolbar">
            <button type="button" onclick="exportXlsx()">Xuất Excel .xlsx</button>
            <button type="button" onclick="exportCsv()">Xuất CSV</button>
            <button class="secondary" type="button" onclick="clearRecords()">Xóa dữ liệu</button>
          </div>
        </div>
        <div class="table-wrap">
          <table>
            <thead><tr><th>Thời gian</th><th>Nhiệt độ</th><th>Ẩm KK</th><th>ADC đất</th><th>mV</th><th>Ẩm đất</th><th>Dataset</th><th>Dự đoán</th></tr></thead>
            <tbody id="tableBody"><tr><td colspan="8" class="empty">Đang chờ mẫu đầu tiên...</td></tr></tbody>
          </table>
        </div>
        <p class="footnote">Dữ liệu được ghi khi trang này đang mở và được giữ trong localStorage của trình duyệt. Excel/CSV được tạo trực tiếp trên thiết bị đang xem, không gửi dữ liệu ra Internet.</p>
      </article>
    </section>
  </main>

  <script>
    const STORAGE_KEY = 'esp32_irrigation_records_v1';
    const MAX_RECORDS = 5000;
    const CHART_RECORDS = 60;
    const headers = [
      'timestamp','sample_id','dht_status','temperature_c','air_humidity_pct',
      'soil_raw','soil_mV','soil_percent','soil_dataset','pump_prediction','watering_prediction'
    ];
    let records = loadRecords();
    let lastSampleId = records.length ? records[records.length - 1].sample_id : -1;
    let pollTimer;
    let pumpPollTimer;
    let latestLocalPump = null;
    let localPumpBusy = false;

    const $ = id => document.getElementById(id);
    const show = (value, digits = 1) => value == null ? '--' : Number(value).toFixed(digits);

    function loadRecords() {
      try {
        const parsed = JSON.parse(localStorage.getItem(STORAGE_KEY) || '[]');
        return Array.isArray(parsed) ? parsed.slice(-MAX_RECORDS) : [];
      } catch (_) { return []; }
    }

    function saveRecords() {
      try { localStorage.setItem(STORAGE_KEY, JSON.stringify(records)); } catch (_) {}
    }

    function setConnection(state, text) {
      const el = $('connection');
      el.className = 'status-pill ' + state;
      el.lastElementChild.textContent = text;
    }

    function updateDashboard(d) {
      $('temperature').textContent = show(d.temperature_c, 1);
      $('humidity').textContent = show(d.air_humidity_pct, 1);
      $('soilPercent').textContent = show(d.soil_percent, 1);
      $('soilRaw').textContent = d.soil_raw == null ? '--' : `${d.soil_raw} / 4095`;
      $('soilMv').textContent = d.soil_mV == null ? '--' : `${d.soil_mV} mV`;
      $('soilDataset').textContent = show(d.soil_dataset, 2);
      $('rssi').textContent = d.wifi_rssi == null ? '--' : `${d.wifi_rssi} dBm`;
      $('ip').textContent = d.ip || location.hostname;
      $('sampleId').textContent = d.sample_id ?? '--';
      $('dhtStatus').textContent = d.dht_status === 'OK' ? 'DHT11 hoạt động bình thường' : 'DHT11 đọc lỗi';
      $('updatedAt').textContent = new Date().toLocaleTimeString('vi-VN');

      const needWater = Number(d.pump_prediction) === 1;
      $('prediction').textContent = needWater ? 'CẦN TƯỚI' : 'ĐỦ NƯỚC';
      $('predictionNote').textContent = needWater ? 'Mô hình đề xuất bật bơm' : 'Mô hình đề xuất tắt bơm';
      $('predictionCard').classList.toggle('need', needWater);
      if (d.pump) updateLocalPump(d.pump);
    }

    function pumpErrorText(code) {
      const messages = {
        missing_seconds: 'Chưa chọn thời gian chạy.',
        invalid_seconds: 'Thời gian chạy không hợp lệ.',
        seconds_must_be_an_integer: 'Thời gian phải là số nguyên.',
        seconds_must_be_between_1_and_9: 'Thời gian phải từ 1 đến 9 giây.',
        duration_exceeds_local_limit: 'Thời gian vượt giới hạn thủ công đã cấu hình.',
        daily_runtime_limit_reached: 'Đã hết tổng thời gian bơm cho phép trong ngày.',
        pump_busy: 'Máy bơm đang thực hiện một lệnh khác.',
        deadline_timer_unavailable: 'Timer tự ngắt của ESP32 chưa sẵn sàng.',
        pump_nvs_unavailable: 'Bộ nhớ giới hạn an toàn chưa sẵn sàng.'
      };
      return messages[code] || code || 'ESP32 từ chối lệnh bơm.';
    }

    function setLocalPumpMessage(text, kind = '') {
      const el = $('localPumpMessage');
      el.textContent = text;
      el.className = 'pump-message' + (kind ? ' ' + kind : '');
    }

    function selectedPumpSeconds() {
      return Number($('localPumpDuration').value);
    }

    function updatePumpEstimate() {
      const seconds = selectedPumpSeconds();
      const flow = Number(latestLocalPump?.flow_ml_s) || 26.6667;
      const volume = Number.isFinite(seconds) ? Math.max(0, seconds * flow) : 0;
      $('localPumpRun').textContent = `Xác nhận chạy bơm · ≈ ${volume.toFixed(0)} mL`;
      document.querySelectorAll('[data-pump-seconds]').forEach(button => {
        button.classList.toggle('active', Number(button.dataset.pumpSeconds) === seconds);
      });
    }

    function edgeDecisionText(code) {
      const labels = {
        startup_grace: 'CHỜ KHỞI ĐỘNG',
        server_control: 'SERVER ĐANG ĐIỀU KHIỂN',
        no_cached_policy: 'CHƯA CÓ CẤU HÌNH',
        master_disabled: 'KHÓA TỔNG ĐANG TẮT',
        auto_disabled: 'TỰ ĐỘNG ĐANG TẮT',
        paused_locally: 'ĐÃ TẠM DỪNG TẠI ESP32',
        shadow_mode: 'CHỈ DỰ ĐOÁN',
        local_safety_unavailable: 'KHÓA AN TOÀN LỖI',
        sensor_invalid: 'CẢM BIẾN KHÔNG HỢP LỆ',
        soil_target_reached: 'ĐÃ ĐẠT MỤC TIÊU',
        soil_above_start: 'CHƯA CẦN TƯỚI',
        confidence_below_threshold: 'AI CHƯA ĐỦ TIN CẬY',
        waiting_stable_readings: 'ĐANG XÁC NHẬN MẪU',
        soil_readings_unstable: 'SỐ LIỆU CHƯA ỔN ĐỊNH',
        pump_busy: 'BƠM ĐANG BẬN',
        pumping: 'ĐANG BƠM TỰ ĐỘNG',
        soaking: 'ĐANG CHỜ NGẤM',
        cooldown: 'ĐANG COOLDOWN',
        daily_runtime_limit_reached: 'ĐÃ HẾT HẠN MỨC NGÀY'
      };
      if (String(code || '').startsWith('start_rejected:')) return 'LỆNH BỊ TỪ CHỐI';
      return labels[code] || String(code || 'CHƯA XÁC ĐỊNH').replaceAll('_', ' ').toUpperCase();
    }

    function updateLocalPump(pump) {
      latestLocalPump = pump || {};
      const relayOn = Boolean(pump?.relay_on);
      const available = Boolean(pump?.local_control_available);
      const remainingMs = Math.max(0, Number(pump?.remaining_ms) || 0);
      const dailyMs = Math.max(0, Number(pump?.daily_runtime_ms) || 0);
      const dailyLimitMs = Math.max(1000, Number(pump?.limits?.daily_max_ms) || 12000);
      const manualLimitMs = Math.min(9000, Math.max(1000, Number(pump?.limits?.manual_max_ms) || 9000));
      const flow = Number(pump?.flow_ml_s) || 26.6667;

      $('localPumpRelay').textContent = relayOn ? 'ĐANG BẬT' : 'TẮT';
      $('localPumpRelay').className = relayOn ? 'on' : '';
      $('localPumpState').textContent = relayOn ? 'Đang bơm và tự đếm ngược' : (available ? 'Sẵn sàng nhận lệnh cục bộ' : 'Điều khiển cục bộ chưa sẵn sàng');
      $('localPumpRemaining').textContent = (remainingMs / 1000).toFixed(1);
      $('localPumpDaily').textContent = `${(dailyMs / 1000).toFixed(1)} / ${(dailyLimitMs / 1000).toFixed(0)} giây`;
      $('localPumpVolume').textContent = `≈ ${(dailyMs / 1000 * flow).toFixed(0)} mL hôm nay`;
      $('localPumpMode').textContent = pump?.mode === 'local' ? 'WEB ESP32' : (pump?.mode === 'edge_auto' ? 'AI ESP32' : (pump?.mode === 'test' ? 'TEST 3 GIÂY' : String(pump?.mode || 'CỤC BỘ').toUpperCase()));

      const edge = pump?.edge_auto || {};
      const serverReachable = Boolean(pump?.ai_server_reachable);
      $('edgeServerState').textContent = serverReachable ? 'TRỰC TUYẾN' : (edge.decision === 'startup_grace' ? 'ĐANG CHỜ' : 'MẤT KẾT NỐI');
      const lastSeen = Number(pump?.ai_server_last_seen_ms_ago);
      $('edgeServerNote').textContent = serverReachable ? 'Server giữ quyền điều khiển' : (Number.isFinite(lastSeen) ? `Lần cuối ${Math.round(lastSeen / 1000)} giây trước` : 'Chưa kết nối từ lúc khởi động');
      const policyLive = Boolean(edge.policy_cached && edge.master_enabled && edge.auto_enabled && !edge.shadow_mode && !edge.paused);
      $('edgePolicyState').textContent = !edge.policy_cached ? 'CHƯA CÓ' : (edge.paused ? 'TẠM DỪNG' : (policyLive ? 'SẴN SÀNG' : (edge.shadow_mode ? 'SHADOW MODE' : 'ĐANG KHÓA')));
      $('edgePolicyNote').textContent = `Ngưỡng ${Number(edge.soil_start_threshold ?? 0).toFixed(1)}% · AI ≥ ${(Number(edge.probability_threshold ?? 0) * 100).toFixed(0)}%`;
      $('edgeDecision').textContent = edgeDecisionText(edge.decision);
      $('edgeDecisionNote').textContent = `${Number(edge.stable_readings || 0)} / ${Number(edge.required_stable_readings || 3)} mẫu ổn định`;
      $('edgeCycle').textContent = `${Number(edge.pulses_in_cycle || 0)} / ${Number(edge.max_pulses || 3)} XUNG`;
      const waitMs = Math.max(0, Number(edge.wait_remaining_ms) || 0);
      $('edgeWait').textContent = waitMs > 0 ? `Còn ${Math.ceil(waitMs / 1000)} giây` : (edge.failover_active ? 'AI cục bộ đang giám sát' : 'Chưa tiếp quản relay');
      $('edgePause').disabled = Boolean(edge.paused);
      $('edgeResume').disabled = !Boolean(edge.paused);

      const badge = $('localPumpBadge');
      badge.className = 'status-pill ' + (available ? 'online' : 'offline');
      badge.lastElementChild.textContent = available ? 'Điều khiển cục bộ sẵn sàng' : 'Chưa sẵn sàng';
      $('localPumpDuration').max = String(Math.max(1, Math.floor(manualLimitMs / 1000)));
      $('localPumpRun').disabled = localPumpBusy || !available || relayOn;
      $('localPumpEmergency').disabled = localPumpBusy || !available || relayOn;
      updatePumpEstimate();
    }

    function setPumpDuration(seconds) {
      $('localPumpDuration').value = String(seconds);
      updatePumpEstimate();
    }

    async function pollLocalPump() {
      try {
        const response = await fetch('/api/pump/status', { cache: 'no-store' });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        updateLocalPump(await response.json());
      } catch (_) {
        const badge = $('localPumpBadge');
        badge.className = 'status-pill offline';
        badge.lastElementChild.textContent = 'Mất kết nối điều khiển';
      }
    }

    async function runLocalPump(seconds, testMode = false) {
      const maximum = Number($('localPumpDuration').max) || 9;
      if (!Number.isInteger(seconds) || seconds < 1 || (!testMode && seconds > maximum)) {
        setLocalPumpMessage(`Thời gian phải là số nguyên từ 1 đến ${maximum} giây.`, 'error');
        return;
      }
      const flow = Number(latestLocalPump?.flow_ml_s) || 26.6667;
      const prompt = testMode
        ? `KIỂM TRA BƠM trong ${seconds} giây (≈ ${(seconds * flow).toFixed(0)} mL)? Lần test này không tính vào hạn mức tưới ngày. Hãy chắc chắn máy bơm đang ngập nước.`
        : `Chạy máy bơm cục bộ trong ${seconds} giây (≈ ${(seconds * flow).toFixed(0)} mL)?`;
      if (!confirm(prompt)) return;
      localPumpBusy = true;
      $('localPumpRun').disabled = true;
      $('localPumpEmergency').disabled = true;
      setLocalPumpMessage(testMode ? 'Đang gửi lệnh kiểm tra trực tiếp đến ESP32...' : 'Đang gửi lệnh trực tiếp đến ESP32...');
      try {
        const endpoint = testMode ? '/api/pump/test/start' : `/api/pump/manual/start?seconds=${seconds}`;
        const response = await fetch(endpoint, { method: 'POST', cache: 'no-store' });
        const data = await response.json().catch(() => ({}));
        if (!response.ok || data.accepted !== true) throw new Error(pumpErrorText(data.error));
        if (data.pump) updateLocalPump(data.pump);
        setLocalPumpMessage(`${testMode ? 'Kiểm tra bơm' : 'Máy bơm'} đang chạy ${seconds} giây và sẽ tự tắt trên ESP32.${testMode ? ' Lần chạy này không trừ hạn mức ngày.' : ''}`, 'success');
      } catch (error) {
        setLocalPumpMessage(error.message || 'Không gửi được lệnh bơm.', 'error');
      } finally {
        localPumpBusy = false;
        await pollLocalPump();
      }
    }

    async function requestLocalPump() {
      await runLocalPump(selectedPumpSeconds(), false);
    }

    async function requestPumpTest() {
      await runLocalPump(3, true);
    }

    async function stopLocalPump() {
      $('localPumpStop').disabled = true;
      setLocalPumpMessage('Đang dừng relay...');
      try {
        const response = await fetch('/api/pump/manual/stop', { method: 'POST', cache: 'no-store' });
        const data = await response.json().catch(() => ({}));
        if (!response.ok || data.accepted !== true) throw new Error(pumpErrorText(data.error));
        if (data.pump) updateLocalPump(data.pump);
        setLocalPumpMessage('Relay đã tắt.', 'success');
      } catch (error) {
        setLocalPumpMessage(error.message || 'Không gửi được lệnh dừng.', 'error');
      } finally {
        $('localPumpStop').disabled = false;
        await pollLocalPump();
      }
    }

    async function setEdgePause(paused) {
      const action = paused ? 'tạm dừng' : 'bật lại';
      if (!confirm(`${action[0].toUpperCase() + action.slice(1)} AI dự phòng trên ESP32?`)) return;
      $('edgePause').disabled = true;
      $('edgeResume').disabled = true;
      try {
        const response = await fetch(paused ? '/api/pump/edge/pause' : '/api/pump/edge/resume', { method: 'POST', cache: 'no-store' });
        const data = await response.json().catch(() => ({}));
        if (!response.ok || data.accepted !== true) throw new Error(data.error || 'ESP32 từ chối thay đổi.');
        if (data.pump) updateLocalPump(data.pump);
        setLocalPumpMessage(paused ? 'AI dự phòng đã tạm dừng và relay edge đã tắt.' : 'AI dự phòng đã bật lại; ESP32 sẽ xác nhận lại 3 mẫu trước khi bơm.', 'success');
      } catch (error) {
        setLocalPumpMessage(error.message || 'Không thay đổi được AI dự phòng.', 'error');
      } finally {
        await pollLocalPump();
      }
    }

    function appendRecord(d) {
      if (d.sample_id == null || d.sample_id === lastSampleId) return;
      lastSampleId = d.sample_id;
      records.push({
        timestamp: d.timestamp || new Date().toISOString(),
        sample_id: d.sample_id,
        dht_status: d.dht_status,
        temperature_c: d.temperature_c,
        air_humidity_pct: d.air_humidity_pct,
        soil_raw: d.soil_raw,
        soil_mV: d.soil_mV,
        soil_percent: d.soil_percent,
        soil_dataset: d.soil_dataset,
        pump_prediction: d.pump_prediction,
        watering_prediction: d.watering_prediction
      });
      if (records.length > MAX_RECORDS) records.splice(0, records.length - MAX_RECORDS);
      saveRecords();
      renderRecords();
    }

    async function poll() {
      try {
        const response = await fetch('/api/readings', { cache: 'no-store' });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const data = await response.json();
        updateDashboard(data);
        appendRecord(data);
        setConnection('online', 'ESP32 đang trực tuyến');
      } catch (error) {
        setConnection('offline', 'Mất kết nối ESP32');
      }
    }

    function renderRecords() {
      $('recordCount').textContent = records.length.toLocaleString('vi-VN');
      const recent = records.slice(-50).reverse();
      $('tableBody').innerHTML = recent.length ? recent.map(r => `
        <tr>
          <td>${escapeHtml(formatTime(r.timestamp))}</td>
          <td>${show(r.temperature_c, 1)} °C</td>
          <td>${show(r.air_humidity_pct, 1)} %</td>
          <td>${r.soil_raw ?? '--'}</td>
          <td>${r.soil_mV ?? '--'}</td>
          <td>${show(r.soil_percent, 1)} %</td>
          <td>${show(r.soil_dataset, 2)}</td>
          <td>${Number(r.pump_prediction) === 1 ? 'Cần tưới' : 'Đủ nước'}</td>
        </tr>`).join('') : '<tr><td colspan="8" class="empty">Đang chờ mẫu đầu tiên...</td></tr>';
      drawChart();
    }

    function formatTime(value) {
      const date = new Date(value);
      return Number.isNaN(date.getTime()) ? String(value || '') : date.toLocaleString('vi-VN');
    }

    function escapeHtml(value) {
      return String(value).replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
    }

    function drawChart() {
      const canvas = $('chart');
      const rect = canvas.getBoundingClientRect();
      if (!rect.width) return;
      const dpr = Math.max(1, window.devicePixelRatio || 1);
      canvas.width = Math.round(rect.width * dpr);
      canvas.height = Math.round(rect.height * dpr);
      const ctx = canvas.getContext('2d');
      ctx.scale(dpr, dpr);
      const width = rect.width, height = rect.height;
      const pad = { left: 38, right: 10, top: 10, bottom: 24 };
      const plotW = width - pad.left - pad.right;
      const plotH = height - pad.top - pad.bottom;
      ctx.clearRect(0, 0, width, height);
      ctx.font = '10px system-ui';
      ctx.textAlign = 'right';
      ctx.textBaseline = 'middle';
      for (let value = 0; value <= 100; value += 20) {
        const y = pad.top + plotH * (1 - value / 100);
        ctx.strokeStyle = 'rgba(155,255,211,.10)';
        ctx.beginPath(); ctx.moveTo(pad.left, y); ctx.lineTo(width - pad.right, y); ctx.stroke();
        ctx.fillStyle = '#789f90'; ctx.fillText(String(value), pad.left - 8, y);
      }
      const data = records.slice(-CHART_RECORDS);
      if (data.length < 2) return;
      const series = [
        ['soil_percent', '#5ee9a4'],
        ['temperature_c', '#60d8e8'],
        ['air_humidity_pct', '#77a7ff']
      ];
      for (const [key, color] of series) {
        ctx.strokeStyle = color; ctx.lineWidth = 2; ctx.lineJoin = 'round'; ctx.lineCap = 'round';
        ctx.beginPath(); let started = false;
        data.forEach((row, index) => {
          const value = Number(row[key]);
          if (!Number.isFinite(value)) return;
          const x = pad.left + (index / (data.length - 1)) * plotW;
          const y = pad.top + plotH * (1 - Math.max(0, Math.min(100, value)) / 100);
          started ? ctx.lineTo(x, y) : ctx.moveTo(x, y); started = true;
        });
        ctx.stroke();
      }
    }

    function csvValue(value) {
      if (value == null) return '';
      const text = String(value);
      return /[",\r\n]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
    }

    function exportCsv() {
      if (!records.length) return alert('Chưa có dữ liệu để xuất.');
      const csv = '\ufeff' + [headers, ...records.map(r => headers.map(h => r[h]))]
        .map(row => row.map(csvValue).join(',')).join('\r\n');
      downloadBlob(new Blob([csv], { type: 'text/csv;charset=utf-8' }), fileName('csv'));
    }

    function columnName(index) {
      let name = '';
      for (let n = index + 1; n; n = Math.floor((n - 1) / 26)) name = String.fromCharCode(65 + (n - 1) % 26) + name;
      return name;
    }

    function xmlEscape(value) {
      return String(value).replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[ch]));
    }

    function xlsxCell(ref, value, style = 0) {
      const styleAttr = style ? ` s="${style}"` : '';
      if (value == null || value === '') return `<c r="${ref}"${styleAttr}/>`;
      if (typeof value === 'number' && Number.isFinite(value)) return `<c r="${ref}"${styleAttr}><v>${value}</v></c>`;
      return `<c r="${ref}"${styleAttr} t="inlineStr"><is><t>${xmlEscape(value)}</t></is></c>`;
    }

    function buildSheetXml() {
      const allRows = [headers, ...records.map(r => headers.map(h => r[h]))];
      const rowsXml = allRows.map((row, rowIndex) => {
        const cells = row.map((value, colIndex) => xlsxCell(`${columnName(colIndex)}${rowIndex + 1}`, value, rowIndex === 0 ? 1 : 0)).join('');
        return `<row r="${rowIndex + 1}">${cells}</row>`;
      }).join('');
      return `<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
        <worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">
          <dimension ref="A1:K${allRows.length}"/>
          <sheetViews><sheetView workbookViewId="0"><pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews>
          <cols><col min="1" max="1" width="23" customWidth="1"/><col min="2" max="11" width="18" customWidth="1"/></cols>
          <sheetData>${rowsXml}</sheetData><autoFilter ref="A1:K${allRows.length}"/>
        </worksheet>`;
    }

    const CRC_TABLE = (() => {
      const table = new Uint32Array(256);
      for (let n = 0; n < 256; n++) {
        let c = n;
        for (let k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
        table[n] = c >>> 0;
      }
      return table;
    })();

    function crc32(bytes) {
      let crc = 0xffffffff;
      for (const byte of bytes) crc = CRC_TABLE[(crc ^ byte) & 0xff] ^ (crc >>> 8);
      return (crc ^ 0xffffffff) >>> 0;
    }

    function makeZip(files) {
      const encoder = new TextEncoder();
      const now = new Date();
      const dosTime = (now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() >> 1);
      const dosDate = ((Math.max(1980, now.getFullYear()) - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDate();
      const localParts = [], centralParts = [];
      let offset = 0;

      for (const file of files) {
        const name = encoder.encode(file.name);
        const data = typeof file.data === 'string' ? encoder.encode(file.data) : file.data;
        const crc = crc32(data);
        const local = new Uint8Array(30 + name.length + data.length);
        const lv = new DataView(local.buffer);
        lv.setUint32(0, 0x04034b50, true); lv.setUint16(4, 20, true); lv.setUint16(6, 0, true);
        lv.setUint16(8, 0, true); lv.setUint16(10, dosTime, true); lv.setUint16(12, dosDate, true);
        lv.setUint32(14, crc, true); lv.setUint32(18, data.length, true); lv.setUint32(22, data.length, true);
        lv.setUint16(26, name.length, true); lv.setUint16(28, 0, true);
        local.set(name, 30); local.set(data, 30 + name.length); localParts.push(local);

        const central = new Uint8Array(46 + name.length);
        const cv = new DataView(central.buffer);
        cv.setUint32(0, 0x02014b50, true); cv.setUint16(4, 20, true); cv.setUint16(6, 20, true);
        cv.setUint16(8, 0, true); cv.setUint16(10, 0, true); cv.setUint16(12, dosTime, true); cv.setUint16(14, dosDate, true);
        cv.setUint32(16, crc, true); cv.setUint32(20, data.length, true); cv.setUint32(24, data.length, true);
        cv.setUint16(28, name.length, true); cv.setUint16(30, 0, true); cv.setUint16(32, 0, true);
        cv.setUint16(34, 0, true); cv.setUint16(36, 0, true); cv.setUint32(38, 0, true); cv.setUint32(42, offset, true);
        central.set(name, 46); centralParts.push(central); offset += local.length;
      }

      const centralSize = centralParts.reduce((sum, part) => sum + part.length, 0);
      const end = new Uint8Array(22);
      const ev = new DataView(end.buffer);
      ev.setUint32(0, 0x06054b50, true); ev.setUint16(4, 0, true); ev.setUint16(6, 0, true);
      ev.setUint16(8, files.length, true); ev.setUint16(10, files.length, true);
      ev.setUint32(12, centralSize, true); ev.setUint32(16, offset, true); ev.setUint16(20, 0, true);
      return new Blob([...localParts, ...centralParts, end], { type: 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet' });
    }

    function exportXlsx() {
      if (!records.length) return alert('Chưa có dữ liệu để xuất.');
      const files = [
        { name: '[Content_Types].xml', data: `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/><Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/></Types>` },
        { name: '_rels/.rels', data: `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>` },
        { name: 'xl/workbook.xml', data: `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets><sheet name="Sensor Data" sheetId="1" r:id="rId1"/></sheets></workbook>` },
        { name: 'xl/_rels/workbook.xml.rels', data: `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/></Relationships>` },
        { name: 'xl/styles.xml', data: `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><fonts count="2"><font><sz val="11"/><name val="Calibri"/></font><font><b/><color rgb="FFFFFFFF"/><sz val="11"/><name val="Calibri"/></font></fonts><fills count="3"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill><fill><patternFill patternType="solid"><fgColor rgb="FF176B4D"/><bgColor indexed="64"/></patternFill></fill></fills><borders count="1"><border/></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="2"><xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/><xf numFmtId="0" fontId="1" fillId="2" borderId="0" xfId="0" applyFont="1" applyFill="1"/></cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>` },
        { name: 'xl/worksheets/sheet1.xml', data: buildSheetXml() }
      ];
      downloadBlob(makeZip(files), fileName('xlsx'));
    }

    function fileName(extension) {
      const stamp = new Date().toISOString().replace(/[:.]/g, '-');
      return `esp32_sensor_data_${stamp}.${extension}`;
    }

    function downloadBlob(blob, name) {
      const url = URL.createObjectURL(blob);
      const link = document.createElement('a');
      link.href = url; link.download = name; document.body.appendChild(link); link.click(); link.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
    }

    function clearRecords() {
      if (!records.length || confirm('Xóa toàn bộ dữ liệu đã lưu trong trình duyệt?')) {
        records = []; lastSampleId = -1; localStorage.removeItem(STORAGE_KEY); renderRecords();
      }
    }

    window.addEventListener('resize', drawChart);
    $('localPumpDuration').addEventListener('input', updatePumpEstimate);
    renderRecords();
    updatePumpEstimate();
    poll();
    pollLocalPump();
    pollTimer = setInterval(poll, 2000);
    pumpPollTimer = setInterval(pollLocalPump, 750);
  </script>
</body>
</html>
)DASHBOARD";
