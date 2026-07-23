const $ = (id) => document.getElementById(id);

const state = {
  history: [],
  prediction: null,
  modelInfo: null,
  chartLimit: 120,
  hoverIndex: null,
  visible: { soil: true, temperature: true, humidity: true },
  pump: {
    status: null,
    config: null,
    events: [],
    apiAvailable: false,
    configLoaded: false,
    configDirty: false,
    refreshing: false,
    busy: false,
    stopBusy: false,
    testPending: false,
  },
};

const series = {
  soil: { field: "soil_percent", label: "Độ ẩm đất", color: "#54e6aa", unit: "%" },
  temperature: { field: "temperature_c", label: "Nhiệt độ", color: "#4bd8ee", unit: "°C" },
  humidity: { field: "air_humidity_pct", label: "Độ ẩm KK", color: "#78a8ff", unit: "%" },
};

function escapeHtml(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#039;");
}

function number(value, digits = 1) {
  return value == null || !Number.isFinite(Number(value)) ? "--" : Number(value).toFixed(digits);
}

function dateValue(value) {
  const parsed = value ? new Date(value) : null;
  return parsed && !Number.isNaN(parsed.getTime()) ? parsed : null;
}

function timeText(value, includeDate = false) {
  const parsed = dateValue(value);
  if (!parsed) return "--";
  return parsed.toLocaleString("vi-VN", includeDate
    ? { hour: "2-digit", minute: "2-digit", second: "2-digit", day: "2-digit", month: "2-digit", year: "numeric" }
    : { hour: "2-digit", minute: "2-digit", second: "2-digit" });
}

function historyMinutes() {
  if (state.history.length < 2) return 0;
  const first = dateValue(state.history[0].timestamp);
  const last = dateValue(state.history[state.history.length - 1].timestamp);
  if (!first || !last) return 0;
  return Math.max(0, (last - first) / 60000);
}

function setText(id, value) {
  const node = $(id);
  if (node) node.textContent = value;
}

const viewMeta = {
  overview: {
    title: "Smart Irrigation AI",
    subtitle: "ESP32 · DHT11 · Capacitive Soil Moisture · Module A–G",
  },
  pump: {
    title: "Quản lý bơm",
    subtitle: "Pump actuator · Điều khiển máy bơm an toàn tại ESP32",
  },
};

function activeViewFromHash() {
  return window.location.hash.toLowerCase() === "#pump" ? "pump" : "overview";
}

function setActiveView(view) {
  const activeView = viewMeta[view] ? view : "overview";
  document.body.dataset.activeView = activeView;

  document.querySelectorAll("[data-view-section]").forEach((section) => {
    section.hidden = section.dataset.viewSection !== activeView;
  });
  document.querySelectorAll(".nav-link[data-view-target]").forEach((link) => {
    const isActive = link.dataset.viewTarget === activeView;
    link.classList.toggle("active", isActive);
    if (isActive) link.setAttribute("aria-current", "page");
    else link.removeAttribute("aria-current");
  });

  setText("page-title", viewMeta[activeView].title);
  setText("page-subtitle", viewMeta[activeView].subtitle);
  document.title = activeView === "pump" ? "Quản lý bơm · Smart Irrigation AI" : "Smart Irrigation AI";
  window.scrollTo({ top: 0, behavior: "auto" });
  if (activeView === "overview") window.requestAnimationFrame(drawChart);
}

function initializeViewNavigation() {
  document.querySelectorAll("[data-view-target]").forEach((link) => {
    link.addEventListener("click", (event) => {
      event.preventDefault();
      const target = link.dataset.viewTarget;
      const nextHash = target === "pump" ? "#pump" : "#overview";
      if (window.location.hash === nextHash) setActiveView(target);
      else window.location.hash = nextHash;
    });
  });
  window.addEventListener("hashchange", () => setActiveView(activeViewFromHash()));
  setActiveView(activeViewFromHash());
}

// Initialize navigation before sensor/pump modules so a module-specific
// runtime error can never prevent switching between Overview and Pump views.
initializeViewNavigation();

function renderCurrent() {
  const data = state.prediction || {};
  const latest = data.latest_reading || {};
  const current = data.current || {};
  const future = data.future || {};
  const derived = data.derived || {};
  const anomaly = data.anomaly || {};
  const minutes = historyMinutes();
  const progress = Math.min(100, minutes / 60 * 100);

  setText("temperature", number(latest.temperature_c));
  setText("humidity", number(latest.air_humidity_pct));
  setText("soil", number(latest.soil_percent));
  setText("soil-raw", latest.soil_raw == null ? "-- / 4095" : Math.round(latest.soil_raw) + " / 4095");
  setText("soil-mv", latest.soil_mv == null ? "-- mV" : Math.round(latest.soil_mv) + " mV");
  setText("soil-dataset", number(latest.soil_dataset, 2));
  setText("source", latest.source || "--");
  setText("sample-id", latest.id == null ? "--" : String(latest.id));
  setText("device-time", timeText(latest.timestamp));
  setText("updated", latest.timestamp ? "Cập nhật " + timeText(latest.timestamp, true) : "Chưa có dữ liệu");

  const need = current.need_watering_now;
  const recommendation = $("need-now");
  recommendation.textContent = need == null ? "--" : (Number(need) === 1 ? "CẦN TƯỚI" : "ĐỦ NƯỚC");
  recommendation.className = "recommendation " + (need == null ? "" : (Number(need) === 1 ? "bad" : "good"));
  const probability = current.need_watering_probability;
  const probabilityText = probability == null ? "--" : (Number(probability) * 100).toFixed(1) + "%";
  setText("probability", "Xác suất cần tưới " + probabilityText);
  setText("probability-badge", probabilityText);

  const historyNote = "Lịch sử " + Math.min(60, Math.floor(minutes)) + "/60 phút";
  setText("future30", future.soil_after_30m == null ? "--" : number(future.soil_after_30m) + "%");
  setText("future60", future.soil_after_60m == null ? "--" : number(future.soil_after_60m) + "%");
  setText("future30-note", future.soil_after_30m == null
    ? historyNote
    : (future.need_watering_after_30m ? "Có khả năng cần tưới" : "Dự kiến vẫn đủ nước"));
  setText("future60-note", future.soil_after_60m == null
    ? historyNote
    : (future.need_watering_after_60m ? "Có khả năng cần tưới" : "Dự kiến vẫn đủ nước"));

  const eta = derived.estimated_minutes_to_watering;
  setText("eta", eta == null ? "--" : (typeof eta === "number" ? eta + " phút" : String(eta)));
  const drying = derived.drying_class;
  setText("drying", drying == null
    ? historyNote
    : "Tốc độ khô: " + drying + " · " + number(derived.drying_rate_30m, 2));

  const anomalyValue = anomaly.sensor_anomaly;
  const anomalyNode = $("anomaly");
  anomalyNode.textContent = anomalyValue == null ? "--" : (anomalyValue ? "ANOMALY" : "NORMAL");
  anomalyNode.className = "prediction-value " + (anomalyValue == null ? "" : (anomalyValue ? "bad" : "good"));
  setText("anomaly-score", anomaly.anomaly_score == null
    ? historyNote
    : "Anomaly score: " + number(anomaly.anomaly_score, 4));

  setText("history-time", Math.min(60, Math.floor(minutes)) + " / 60 phút");
  setText("history-count", state.history.length.toLocaleString("vi-VN") + " mẫu");
  $("history-progress").style.width = progress.toFixed(1) + "%";
}

function renderModelInfo() {
  const info = state.modelInfo || {};
  const threshold = info.threshold && info.threshold.soil_moisture_threshold;
  const thresholdText = threshold == null ? "--" : number(threshold, 1) + "%";
  setText("threshold-inline", thresholdText);
  setText("threshold-device", thresholdText);
  const container = $("model-list");
  const models = Array.isArray(info.models) ? info.models : [];
  container.innerHTML = models.length
    ? models.map((item) => "<span>" + escapeHtml(item) + "</span>").join("")
    : "<span>Chưa tải được model registry</span>";
}

function renderTable() {
  const rows = state.history.slice().reverse().slice(0, 50);
  setText("table-count", String(rows.length));
  $("rows").innerHTML = rows.length ? rows.map((row) => {
    const need = Number(row.pump_prediction) === 1;
    return "<tr>" +
      "<td>" + escapeHtml(timeText(row.timestamp, true)) + "</td>" +
      "<td>" + number(row.temperature_c) + " °C</td>" +
      "<td>" + number(row.air_humidity_pct) + "%</td>" +
      "<td>" + (row.soil_raw == null ? "--" : Math.round(row.soil_raw)) + "</td>" +
      "<td>" + (row.soil_mv == null ? "--" : Math.round(row.soil_mv)) + "</td>" +
      "<td>" + number(row.soil_percent) + "%</td>" +
      "<td>" + number(row.soil_dataset, 2) + "</td>" +
      "<td><span class=\"state-badge " + (need ? "need" : "enough") + "\">" + (need ? "Cần tưới" : "Đủ nước") + "</span></td>" +
      "</tr>";
  }).join("") : "<tr><td colspan=\"8\" class=\"empty-cell\">Chưa có dữ liệu cảm biến</td></tr>";
}

function chartData() {
  return state.history
    .slice(-state.chartLimit)
    .filter((row) => dateValue(row.timestamp));
}

function drawChart() {
  const canvas = $("chart");
  const stage = canvas.parentElement;
  const data = chartData();
  $("chart-empty").style.display = data.length < 2 ? "grid" : "none";
  const rect = canvas.getBoundingClientRect();
  const width = Math.max(320, rect.width);
  const height = Math.max(260, rect.height);
  const dpr = Math.min(2, window.devicePixelRatio || 1);
  if (canvas.width !== Math.round(width * dpr) || canvas.height !== Math.round(height * dpr)) {
    canvas.width = Math.round(width * dpr);
    canvas.height = Math.round(height * dpr);
  }
  const ctx = canvas.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, width, height);
  if (data.length < 2) return;

  const pad = { left: 50, right: 18, top: 18, bottom: 36 };
  const plotW = width - pad.left - pad.right;
  const plotH = height - pad.top - pad.bottom;
  const xAt = (index) => pad.left + index / Math.max(1, data.length - 1) * plotW;
  const yAt = (value) => pad.top + (100 - Math.max(0, Math.min(100, value))) / 100 * plotH;

  ctx.font = "11px Inter, Segoe UI, sans-serif";
  ctx.textBaseline = "middle";
  for (let tick = 0; tick <= 100; tick += 20) {
    const y = yAt(tick);
    ctx.strokeStyle = "rgba(119, 222, 183, .105)";
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(pad.left, y); ctx.lineTo(width - pad.right, y); ctx.stroke();
    ctx.fillStyle = "#709789";
    ctx.textAlign = "right";
    ctx.fillText(String(tick), pad.left - 10, y);
  }

  const labelCount = Math.min(5, data.length);
  for (let index = 0; index < labelCount; index++) {
    const dataIndex = Math.round(index * (data.length - 1) / Math.max(1, labelCount - 1));
    const x = xAt(dataIndex);
    ctx.fillStyle = "#709789";
    ctx.textAlign = index === 0 ? "left" : (index === labelCount - 1 ? "right" : "center");
    ctx.fillText(timeText(data[dataIndex].timestamp), x, height - 13);
  }

  const threshold = state.modelInfo && state.modelInfo.threshold && Number(state.modelInfo.threshold.soil_moisture_threshold);
  if (Number.isFinite(threshold)) {
    const y = yAt(threshold);
    ctx.save();
    ctx.setLineDash([6, 6]);
    ctx.strokeStyle = "rgba(245, 201, 106, .5)";
    ctx.beginPath(); ctx.moveTo(pad.left, y); ctx.lineTo(width - pad.right, y); ctx.stroke();
    ctx.restore();
    ctx.fillStyle = "rgba(245, 201, 106, .88)";
    ctx.textAlign = "left";
    ctx.fillText("Ngưỡng " + threshold.toFixed(1) + "%", pad.left + 7, y - 10);
  }

  ctx.save();
  ctx.beginPath(); ctx.rect(pad.left, pad.top, plotW, plotH); ctx.clip();
  Object.entries(series).forEach(([key, definition]) => {
    if (!state.visible[key]) return;
    const points = data.map((row, index) => ({ x: xAt(index), y: yAt(Number(row[definition.field])), value: Number(row[definition.field]) }))
      .filter((point) => Number.isFinite(point.value));
    if (points.length < 2) return;
    if (key === "soil") {
      const gradient = ctx.createLinearGradient(0, pad.top, 0, pad.top + plotH);
      gradient.addColorStop(0, "rgba(84,230,170,.20)"); gradient.addColorStop(1, "rgba(84,230,170,0)");
      ctx.beginPath(); ctx.moveTo(points[0].x, pad.top + plotH);
      points.forEach((point) => ctx.lineTo(point.x, point.y));
      ctx.lineTo(points[points.length - 1].x, pad.top + plotH); ctx.closePath(); ctx.fillStyle = gradient; ctx.fill();
    }
    ctx.beginPath();
    points.forEach((point, index) => index ? ctx.lineTo(point.x, point.y) : ctx.moveTo(point.x, point.y));
    ctx.strokeStyle = definition.color;
    ctx.lineWidth = key === "soil" ? 2.6 : 2;
    ctx.lineJoin = "round"; ctx.lineCap = "round"; ctx.stroke();
  });
  ctx.restore();

  if (state.hoverIndex != null && data[state.hoverIndex]) {
    const x = xAt(state.hoverIndex);
    ctx.strokeStyle = "rgba(231,255,246,.28)"; ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(x, pad.top); ctx.lineTo(x, pad.top + plotH); ctx.stroke();
    Object.entries(series).forEach(([key, definition]) => {
      if (!state.visible[key]) return;
      const value = Number(data[state.hoverIndex][definition.field]);
      if (!Number.isFinite(value)) return;
      ctx.beginPath(); ctx.arc(x, yAt(value), 4, 0, Math.PI * 2); ctx.fillStyle = definition.color; ctx.fill();
      ctx.strokeStyle = "#061712"; ctx.lineWidth = 2; ctx.stroke();
    });
  }
}

function updateTooltip(event) {
  const data = chartData();
  const canvas = $("chart");
  const tooltip = $("chart-tooltip");
  if (data.length < 2) return;
  const rect = canvas.getBoundingClientRect();
  const padLeft = 50, padRight = 18;
  const plotWidth = rect.width - padLeft - padRight;
  const relative = Math.max(0, Math.min(plotWidth, event.clientX - rect.left - padLeft));
  const index = Math.round(relative / plotWidth * (data.length - 1));
  const row = data[index];
  state.hoverIndex = index;
  tooltip.innerHTML = "<strong>" + escapeHtml(timeText(row.timestamp, true)) + "</strong>" +
    "<span style=\"color:#54e6aa\">Đất: " + number(row.soil_percent) + "%</span><br>" +
    "<span style=\"color:#4bd8ee\">Nhiệt độ: " + number(row.temperature_c) + "°C</span><br>" +
    "<span style=\"color:#78a8ff\">Không khí: " + number(row.air_humidity_pct) + "%</span>";
  tooltip.hidden = false;
  const stageRect = canvas.parentElement.getBoundingClientRect();
  const tooltipWidth = 184;
  let left = event.clientX - stageRect.left;
  if (left + tooltipWidth + 20 > stageRect.width) left -= tooltipWidth + 28;
  tooltip.style.left = Math.max(4, left) + "px";
  tooltip.style.top = Math.max(60, Math.min(stageRect.height - 70, event.clientY - stageRect.top)) + "px";
  drawChart();
}

function setConnected(connected, message) {
  const dot = $("status-dot");
  dot.className = "status-dot " + (connected ? "ok" : "error");
  setText("connection", message);
  setText("footer-status", connected ? "AI Server trực tuyến" : "Mất kết nối server");
}

async function getJson(url) {
  const response = await fetch(url, { cache: "no-store" });
  if (!response.ok) {
    const body = await response.json().catch(() => ({}));
    throw new Error(body.detail || "HTTP " + response.status);
  }
  return response.json();
}

async function getJsonOrNull(url) {
  const response = await fetch(url, { cache: "no-store" });
  if (response.status === 404) return null;
  if (!response.ok) {
    const body = await response.json().catch(() => ({}));
    throw new Error(body.detail || "HTTP " + response.status);
  }
  return response.json();
}

async function refresh() {
  try {
    const [prediction, history, modelInfo] = await Promise.all([
      getJsonOrNull("/api/v1/predict/all?device_id=esp32"),
      getJson("/api/v1/readings/history?device_id=esp32&limit=600"),
      getJson("/api/v1/model-info"),
    ]);
    state.prediction = prediction;
    state.history = Array.isArray(history) ? history : [];
    state.modelInfo = modelInfo;
    renderCurrent();
    renderModelInfo();
    renderTable();
    drawChart();
    setConnected(true, "AI Server đang hoạt động");
  } catch (error) {
    setConnected(false, error && error.message ? error.message : "Không kết nối được AI Server");
  }
}

document.querySelectorAll(".series-button").forEach((button) => {
  button.addEventListener("click", () => {
    const key = button.dataset.series;
    state.visible[key] = !state.visible[key];
    button.classList.toggle("active", state.visible[key]);
    drawChart();
  });
});

$("chart-range").addEventListener("change", (event) => {
  state.chartLimit = Number(event.target.value) || 120;
  state.hoverIndex = null;
  $("chart-tooltip").hidden = true;
  drawChart();
});

$("chart").addEventListener("mousemove", updateTooltip);
$("chart").addEventListener("mouseleave", () => {
  state.hoverIndex = null;
  $("chart-tooltip").hidden = true;
  drawChart();
});

let resizeTimer;
window.addEventListener("resize", () => {
  clearTimeout(resizeTimer);
  resizeTimer = setTimeout(drawChart, 120);
});

refresh();
setInterval(refresh, 2000);

async function resetAiSession() {
  const confirmed = window.confirm(
    "Reset toàn bộ phiên AI hiện tại?\n\n" +
    "Thao tác sẽ xóa nhật ký cảm biến, lệnh/chu kỳ bơm cũ và đặt lại thời gian bơm trong ngày. " +
    "Cấu hình mô hình và các ngưỡng an toàn vẫn được giữ. Relay phải đang TẮT."
  );
  if (!confirmed) return;

  const button = $("reset-ai-session");
  button.disabled = true;
  const previousText = button.textContent;
  button.textContent = "Đang reset…";
  try {
    const response = await fetch("/api/v1/system/reset-ai-session?device_id=esp32", {
      method: "POST",
      cache: "no-store",
    });
    const body = await response.json().catch(() => ({}));
    if (!response.ok || body.accepted !== true) {
      throw new Error(body.detail || body.error || "Không reset được phiên AI.");
    }
    state.history = [];
    state.prediction = null;
    renderCurrent();
    renderTable();
    drawChart();
    showToast(`Đã reset ${Number(body.removed_readings || 0)} mẫu. AI đang thu thập dữ liệu mới.`, "success");
    await refreshPump();
  } catch (error) {
    showToast(error.message || "Không reset được phiên AI.", "error");
  } finally {
    button.disabled = false;
    button.textContent = previousText;
  }
}

$("reset-ai-session").addEventListener("click", resetAiSession);

// ---------------------------------------------------------------------------
// Pump control. Sensor monitoring remains independent if the actuator API is
// disabled or unavailable.
// ---------------------------------------------------------------------------

const PUMP_DEVICE_ID = "esp32";

function firstValue(object, keys, fallback = null) {
  if (!object || typeof object !== "object") return fallback;
  for (const key of keys) {
    if (object[key] !== undefined && object[key] !== null) return object[key];
  }
  return fallback;
}

function booleanValue(value, fallback = false) {
  if (value === undefined || value === null) return fallback;
  if (typeof value === "string") return ["1", "true", "on", "yes", "enabled"].includes(value.toLowerCase());
  return Boolean(value);
}

function setPumpMessage(id, message, kind = "") {
  const node = $(id);
  if (!node) return;
  node.textContent = message;
  node.className = "field-help" + (kind ? " " + kind : "");
}

function showToast(message, kind = "") {
  const toast = document.createElement("div");
  toast.className = "toast" + (kind ? " " + kind : "");
  toast.textContent = message;
  $("toast-region").appendChild(toast);
  window.setTimeout(() => toast.remove(), 5200);
}

function describePumpError(status, detail) {
  const text = typeof detail === "string"
    ? detail
    : (detail && (detail.detail || detail.message || detail.error));
  if (status === 401 || status === 403) return "API không cho phép thao tác này. Hãy kiểm tra cấu hình máy chủ.";
  if (status === 409) return text || "Lệnh bị từ chối do máy bơm đang bận hoặc còn trong thời gian chờ.";
  if (status === 422) return text || "Thông số máy bơm không hợp lệ. Hãy kiểm tra lại các giới hạn.";
  if (status === 503) return "Hệ thống điều khiển bơm chưa sẵn sàng. ESP32 có thể chưa kết nối hoặc chức năng bơm chưa được kích hoạt.";
  if (status === 0) return "Không kết nối được API máy bơm. Phần giám sát cảm biến vẫn hoạt động bình thường.";
  return text || "API máy bơm trả về lỗi HTTP " + status + ".";
}

async function pumpRequest(url, options = {}) {
  const mutation = options.method && options.method !== "GET";
  const headers = { Accept: "application/json", ...(options.headers || {}) };
  if (mutation) {
    headers["Content-Type"] = "application/json";
  }
  let response;
  try {
    response = await fetch(url, { cache: "no-store", ...options, headers });
  } catch (_error) {
    const error = new Error(describePumpError(0));
    error.status = 0;
    throw error;
  }
  const contentType = response.headers.get("content-type") || "";
  const body = contentType.includes("application/json")
    ? await response.json().catch(() => ({}))
    : await response.text().catch(() => "");
  if (!response.ok) {
    const error = new Error(describePumpError(response.status, body));
    error.status = response.status;
    error.body = body;
    throw error;
  }
  return body;
}

function normalizePumpConfig(response) {
  return response && response.config && typeof response.config === "object" ? response.config : (response || {});
}

function normalizePumpStatus(response) {
  return response && response.status && typeof response.status === "object" ? response.status : (response || {});
}

function normalizePumpEvents(response) {
  if (Array.isArray(response)) return response;
  if (response && Array.isArray(response.events)) return response.events;
  if (response && Array.isArray(response.items)) return response.items;
  return [];
}

function configValue(config, name, fallback) {
  const aliases = {
    master_enabled: ["master_enabled", "control_enabled", "pump_enabled"],
    auto_enabled: ["auto_enabled", "automatic_enabled"],
    shadow_mode: ["shadow_mode", "simulation_mode"],
    flow_ml_s: ["flow_ml_s", "flow_rate_ml_s"],
    soil_start_threshold: ["soil_start_threshold", "soil_start_pct", "start_threshold_pct"],
    soil_stop_target: ["soil_stop_target", "soil_target_pct", "soil_target", "target_soil_pct"],
    probability_threshold: ["probability_threshold", "min_probability", "minimum_probability", "ai_probability_threshold"],
    auto_pulse_seconds: ["auto_pulse_seconds", "pulse_seconds", "pulse_duration_seconds"],
    soak_seconds: ["soak_seconds", "soak_duration_seconds"],
    max_auto_pulses: ["max_auto_pulses", "max_pulses", "maximum_pulses"],
    cooldown_minutes: ["cooldown_minutes", "cooldown_min"],
    manual_max_seconds: ["manual_max_seconds"],
    daily_max_seconds: ["daily_max_seconds"],
    stale_after_seconds: ["stale_after_seconds"],
  };
  return firstValue(config, aliases[name] || [name], fallback);
}

function populatePumpConfig(config, force = false) {
  if (!config || typeof config !== "object") return;
  if (state.pump.configDirty && !force) return;
  const form = $("pump-config-form");
  const defaults = {
    master_enabled: false,
    auto_enabled: false,
    shadow_mode: true,
    flow_ml_s: 26.7,
    soil_start_threshold: 59.6,
    soil_stop_target: 65,
    probability_threshold: 0.8,
    auto_pulse_seconds: 3,
    soak_seconds: 180,
    max_auto_pulses: 3,
    cooldown_minutes: 30,
    manual_max_seconds: 9,
    daily_max_seconds: 12,
    stale_after_seconds: 30,
  };
  Object.entries(defaults).forEach(([name, fallback]) => {
    const input = form.elements.namedItem(name);
    if (!input) return;
    const value = configValue(config, name, fallback);
    if (input.type === "checkbox") input.checked = booleanValue(value, fallback);
    else input.value = value;
  });
  state.pump.config = config;
  state.pump.configLoaded = true;
  state.pump.configDirty = false;
  $("config-dirty").hidden = true;
  const manualMax = Math.max(1, Math.min(9, Number(configValue(config, "manual_max_seconds", 9)) || 9));
  $("manual-duration").max = String(manualMax);
  if (Number($("manual-duration").value) > manualMax) $("manual-duration").value = String(Math.floor(manualMax));
  renderManualEstimate();
}

function renderPumpStatus() {
  const status = state.pump.status || {};
  const config = state.pump.config || {};
  const relayOn = booleanValue(firstValue(status, ["relay_on", "pump_on", "running", "is_running"], false));
  const masterEnabled = booleanValue(firstValue(status, ["master_enabled", "control_enabled", "pump_enabled"], configValue(config, "master_enabled", false)));
  const autoEnabled = booleanValue(firstValue(status, ["auto_enabled", "automatic_enabled"], configValue(config, "auto_enabled", false)));
  const shadowMode = booleanValue(firstValue(status, ["shadow_mode", "simulation_mode"], configValue(config, "shadow_mode", true)));
  const remainingSeconds = firstValue(status, ["remaining_seconds", "run_remaining_seconds", "seconds_remaining"], null);
  const remainingMs = Number(firstValue(status, ["remaining_ms"], 0));
  const remaining = remainingSeconds == null ? remainingMs / 1000 : Number(remainingSeconds);
  const flow = Number(configValue(config, "flow_ml_s", 26.6667));
  const dailyRuntimeMs = Number(firstValue(status, ["daily_runtime_ms"], 0));
  const dailyVolumeValue = firstValue(status, ["daily_volume_ml", "today_volume_ml", "water_today_ml"], null);
  const dailyVolume = dailyVolumeValue == null ? dailyRuntimeMs / 1000 * flow : Number(dailyVolumeValue);
  const dailyLimitSeconds = Number(configValue(config, "daily_max_seconds", NaN));
  const dailyLimitVolume = dailyLimitSeconds * flow;
  const runtimeState = String(firstValue(status, ["state", "runtime_state", "pump_state"], relayOn ? "RUNNING" : "IDLE"));
  const mode = String(firstValue(status, ["active_mode", "mode", "command_mode"], relayOn ? "MANUAL" : (autoEnabled ? "AUTO" : (shadowMode ? "SHADOW" : "OFF")))).toUpperCase();

  const relayNode = $("pump-relay");
  relayNode.textContent = relayOn ? "ĐANG BẬT" : "TẮT";
  relayNode.className = relayOn ? "on" : "";
  setText("pump-control-state", masterEnabled ? "Điều khiển đã được cho phép" : "Điều khiển đang khóa");
  setText("pump-remaining", Number.isFinite(remaining) ? Math.max(0, remaining).toFixed(1) : "0.0");
  setText("pump-runtime-state", runtimeState.replaceAll("_", " "));
  setText("pump-daily-volume", Number.isFinite(dailyVolume) ? Math.max(0, dailyVolume).toFixed(0) : "0");
  setText("pump-daily-limit", Number.isFinite(dailyLimitVolume)
    ? "Giới hạn ≈ " + dailyLimitVolume.toFixed(0) + " mL · " + dailyLimitSeconds.toFixed(1) + " giây/ngày"
    : "Giới hạn -- mL/ngày");

  const badge = $("pump-mode-badge");
  badge.textContent = relayOn ? mode + " · ĐANG CHẠY" : (shadowMode ? "SHADOW MODE" : (autoEnabled ? "AUTO SẴN SÀNG" : "MANUAL"));
  badge.className = "mode-badge " + (shadowMode ? "shadow" : (mode.includes("AUTO") ? "auto" : "manual")) + (relayOn ? " running" : "");
}

function setPumpApiState(available, message) {
  state.pump.apiAvailable = available;
  const badge = $("pump-api-badge");
  badge.className = "pump-badge " + (available ? "online" : "offline");
  badge.innerHTML = "<span></span>" + escapeHtml(message);
  $("pump-run").disabled = !available || state.pump.busy;
}

function renderPumpEvents() {
  const events = state.pump.events.slice(0, 30);
  setText("pump-events-summary", events.length ? events.length + " sự kiện đã tải từ server" : "Chưa có hoạt động máy bơm được ghi nhận");
  $("pump-events").innerHTML = events.length ? events.map((event) => {
    const eventData = event && event.data && typeof event.data === "object" ? event.data : {};
    const view = { ...eventData, ...event };
    const actionRaw = String(firstValue(view, ["action", "event_type", "type", "status"], "EVENT"));
    const action = actionRaw.toUpperCase();
    const mode = String(firstValue(view, ["mode", "command_mode", "source"], "SYSTEM")).toUpperCase();
    const durationSeconds = firstValue(view, ["duration_seconds", "actual_duration_seconds", "run_seconds"], null);
    const durationMs = Number(firstValue(view, ["actual_duration_ms", "duration_ms"], NaN));
    const duration = durationSeconds == null ? durationMs / 1000 : Number(durationSeconds);
    const volume = Number(firstValue(view, ["volume_ml", "estimated_volume_ml", "water_ml"], NaN));
    const timestamp = firstValue(view, ["timestamp", "created_at", "occurred_at"], null);
    const reason = firstValue(view, ["reason", "message", "detail"], "");
    const isStop = action.includes("STOP") || action.includes("CANCEL");
    const isError = action.includes("ERROR") || action.includes("FAIL") || action.includes("REJECT");
    const isShadow = mode.includes("SHADOW") || action.includes("SHADOW");
    const kind = isError ? "error" : (isStop ? "stop" : (isShadow ? "shadow" : "run"));
    const icon = isError ? "!" : (isStop ? "■" : (isShadow ? "AI" : "▶"));
    const details = [Number.isFinite(duration) ? duration.toFixed(1) + " giây" : "", Number.isFinite(volume) ? volume.toFixed(0) + " mL" : "", reason].filter(Boolean).join(" · ");
    return "<article class=\"pump-event " + kind + "\">" +
      "<span class=\"event-icon\">" + icon + "</span>" +
      "<div class=\"pump-event-copy\"><strong>" + escapeHtml(action.replaceAll("_", " ")) + "</strong><span>" + escapeHtml(details || "Không có thông tin bổ sung") + "</span></div>" +
      "<div class=\"pump-event-meta\">" + escapeHtml(mode) + "<br>" + escapeHtml(timeText(timestamp, true)) + "</div>" +
      "</article>";
  }).join("") : "<div class=\"pump-event-empty\">Chưa có lệnh điều khiển máy bơm.</div>";
}

async function refreshPump() {
  if (state.pump.refreshing) return;
  state.pump.refreshing = true;
  try {
    const tasks = [
      pumpRequest("/api/v1/pump/status"),
      pumpRequest("/api/v1/pump/events?device_id=" + encodeURIComponent(PUMP_DEVICE_ID) + "&limit=30"),
    ];
    // Keep clean forms synchronized with changes made by another tab or by an
    // operator calling the API. populatePumpConfig still refuses to overwrite
    // a form as soon as the local user starts editing it.
    if (!state.pump.configDirty) tasks.push(pumpRequest("/api/v1/pump/config"));
    const results = await Promise.allSettled(tasks);
    const statusResult = results[0];
    if (statusResult.status === "fulfilled") {
      state.pump.status = normalizePumpStatus(statusResult.value);
      setPumpApiState(true, "API bơm trực tuyến");
      renderPumpStatus();
    } else {
      const error = statusResult.reason;
      setPumpApiState(false, error && error.status === 503 ? "Bơm chưa sẵn sàng" : "API bơm ngoại tuyến");
      setText("pump-runtime-state", error && error.message ? error.message : "Không đọc được trạng thái");
    }
    if (results[1].status === "fulfilled") {
      state.pump.events = normalizePumpEvents(results[1].value);
      renderPumpEvents();
    }
    if (results[2] && results[2].status === "fulfilled" && !state.pump.configDirty) {
      populatePumpConfig(normalizePumpConfig(results[2].value));
      renderPumpStatus();
    }
  } finally {
    state.pump.refreshing = false;
  }
}

function readPumpConfigForm() {
  const form = $("pump-config-form");
  const numeric = (name) => Number(form.elements.namedItem(name).value);
  return {
    device_id: PUMP_DEVICE_ID,
    master_enabled: form.elements.namedItem("master_enabled").checked,
    auto_enabled: form.elements.namedItem("auto_enabled").checked,
    shadow_mode: form.elements.namedItem("shadow_mode").checked,
    flow_ml_s: numeric("flow_ml_s"),
    soil_start_threshold: numeric("soil_start_threshold"),
    soil_stop_target: numeric("soil_stop_target"),
    probability_threshold: numeric("probability_threshold"),
    auto_pulse_seconds: numeric("auto_pulse_seconds"),
    soak_seconds: numeric("soak_seconds"),
    max_auto_pulses: numeric("max_auto_pulses"),
    cooldown_minutes: numeric("cooldown_minutes"),
    manual_max_seconds: numeric("manual_max_seconds"),
    daily_max_seconds: numeric("daily_max_seconds"),
    stale_after_seconds: numeric("stale_after_seconds"),
  };
}

function validatePumpConfig(config) {
  const numericFields = ["flow_ml_s", "soil_start_threshold", "soil_stop_target", "probability_threshold", "auto_pulse_seconds", "soak_seconds", "max_auto_pulses", "cooldown_minutes", "manual_max_seconds", "daily_max_seconds", "stale_after_seconds"];
  if (numericFields.some((name) => !Number.isFinite(config[name]))) return "Tất cả thông số cấu hình phải là số hợp lệ.";
  if (config.soil_stop_target <= config.soil_start_threshold) return "Độ ẩm mục tiêu phải lớn hơn ngưỡng bắt đầu tưới.";
  if (config.auto_enabled && !config.master_enabled) return "Phải bật ‘Cho phép điều khiển’ trước khi bật chế độ tự động.";
  if (config.probability_threshold < 0 || config.probability_threshold > 1) return "Xác suất AI tối thiểu phải nằm trong khoảng 0 đến 1.";
  if (config.daily_max_seconds > 60) return "Giới hạn mỗi ngày không được vượt khóa cứng 60 giây của ESP32.";
  return "";
}

function renderManualEstimate() {
  const duration = Math.max(1, Math.min(9, Number($("manual-duration").value) || 3));
  const flowInput = $("pump-config-form").elements.namedItem("flow_ml_s");
  const flow = Number(flowInput.value) || 26.7;
  const volume = duration * flow;
  setText("manual-estimate", "≈ " + volume.toFixed(0) + " mL");
  setText("confirm-duration", duration.toFixed(0) + " giây");
  setText("confirm-volume", "≈ " + volume.toFixed(0) + " mL");
  setText("confirm-description", "Máy bơm sẽ chạy thủ công trong " + duration.toFixed(0) + " giây và tự dừng theo deadline trên ESP32.");
}

async function sendManualRun() {
  if (state.pump.busy) return;
  const duration = Number($("manual-duration").value);
  const manualMax = Math.max(1, Math.min(9, Number(configValue(state.pump.config || {}, "manual_max_seconds", 9)) || 9));
  if (!Number.isInteger(duration) || duration < 1 || duration > manualMax) {
    setPumpMessage("manual-help", "Thời gian thủ công phải là số nguyên từ 1 đến " + manualMax + " giây.", "error");
    showToast("Thời gian chạy không hợp lệ.", "error");
    return;
  }
  state.pump.busy = true;
  $("pump-run").disabled = true;
  $("pump-test").disabled = true;
  try {
    await pumpRequest("/api/v1/pump/commands", {
      method: "POST",
      body: JSON.stringify({ device_id: PUMP_DEVICE_ID, action: "run", mode: "manual", duration_ms: duration * 1000, requested_by: "web" }),
    });
    setPumpMessage("manual-help", "Đã gửi lệnh chạy " + duration + " giây. ESP32 sẽ tự dừng theo thời hạn.", "success");
    showToast("Đã gửi lệnh bơm thủ công " + duration + " giây.", "success");
    await refreshPump();
  } catch (error) {
    setPumpMessage("manual-help", error.message, "error");
    showToast(error.message, "error");
  } finally {
    state.pump.busy = false;
    $("pump-run").disabled = !state.pump.apiAvailable;
    $("pump-test").disabled = !state.pump.apiAvailable;
  }
}

async function sendPumpTest() {
  if (state.pump.busy) return;
  state.pump.busy = true;
  $("pump-run").disabled = true;
  $("pump-test").disabled = true;
  try {
    await pumpRequest("/api/v1/pump/test?device_id=" + encodeURIComponent(PUMP_DEVICE_ID), { method: "POST" });
    setPumpMessage("manual-help", "Đã chạy kiểm tra bơm 3 giây. Lần test này không trừ hạn mức tưới ngày.", "success");
    showToast("Đã gửi lệnh kiểm tra bơm 3 giây.", "success");
    await refreshPump();
  } catch (error) {
    setPumpMessage("manual-help", error.message, "error");
    showToast(error.message, "error");
  } finally {
    state.pump.busy = false;
    state.pump.testPending = false;
    $("pump-run").disabled = !state.pump.apiAvailable;
    $("pump-test").disabled = !state.pump.apiAvailable;
  }
}

async function sendEmergencyStop() {
  // E-STOP is deliberately independent from a pending RUN request. A user
  // must still be able to latch control OFF while the RUN HTTP call is slow.
  if (state.pump.stopBusy) return;
  state.pump.stopBusy = true;
  const controller = new AbortController();
  const timeoutId = window.setTimeout(() => controller.abort(), 4000);
  $("pump-stop").disabled = true;
  try {
    await pumpRequest("/api/v1/pump/emergency-stop", {
      method: "POST",
      body: JSON.stringify({ device_id: PUMP_DEVICE_ID }),
      signal: controller.signal,
    });
    // Emergency state from the server is authoritative; discard any stale
    // unsaved form that could otherwise re-enable master/auto by accident.
    state.pump.configDirty = false;
    state.pump.configLoaded = false;
    $("config-dirty").hidden = true;
    setPumpMessage("manual-help", "Đã chốt DỪNG NGAY và khóa master/auto. Muốn chạy lại phải bật master sau khi STOP hoàn tất.", "success");
    showToast("Đã chốt dừng khẩn cấp và khóa điều khiển.", "success");
    await refreshPump();
  } catch (error) {
    setPumpMessage("manual-help", error.message, "error");
    showToast(error.message, "error");
  } finally {
    window.clearTimeout(timeoutId);
    state.pump.stopBusy = false;
    $("pump-stop").disabled = false;
  }
}

document.querySelectorAll(".preset-button").forEach((button) => {
  button.addEventListener("click", () => {
    $("manual-duration").value = button.dataset.duration;
    document.querySelectorAll(".preset-button").forEach((item) => item.classList.toggle("active", item === button));
    renderManualEstimate();
  });
});

$("manual-duration").addEventListener("input", () => {
  document.querySelectorAll(".preset-button").forEach((button) => button.classList.toggle("active", button.dataset.duration === $("manual-duration").value));
  renderManualEstimate();
});

$("pump-config-form").addEventListener("input", (event) => {
  if (event.target.disabled) return;
  state.pump.configDirty = true;
  $("config-dirty").hidden = false;
  setPumpMessage("config-message", "Có thay đổi chưa lưu. Dữ liệu làm mới sẽ không ghi đè form này.");
  if (event.target.name === "flow_ml_s") renderManualEstimate();
});

$("config-auto").addEventListener("change", () => {
  if ($("config-auto").checked && !$("config-master").checked) {
    $("config-master").checked = true;
    showToast("Đã bật khóa tổng cùng với chế độ tự động.");
  }
});

$("pump-config-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const config = readPumpConfigForm();
  const invalid = validatePumpConfig(config);
  if (invalid) {
    setPumpMessage("config-message", invalid, "error");
    showToast(invalid, "error");
    return;
  }
  const button = $("save-pump-config");
  button.disabled = true;
  button.textContent = "Đang lưu…";
  try {
    const response = await pumpRequest("/api/v1/pump/config", { method: "PUT", body: JSON.stringify(config) });
    const savedConfig = normalizePumpConfig(response);
    state.pump.configDirty = false;
    $("config-dirty").hidden = true;
    populatePumpConfig(Object.keys(savedConfig).length ? savedConfig : config, true);
    renderPumpStatus();
    setPumpMessage("config-message", "Đã lưu cấu hình vận hành trên AI Server.", "success");
    showToast("Đã lưu cấu hình máy bơm.", "success");
  } catch (error) {
    setPumpMessage("config-message", error.message, "error");
    showToast(error.message, "error");
  } finally {
    button.disabled = false;
    button.textContent = "Lưu cấu hình an toàn";
  }
});

$("pump-run").addEventListener("click", () => {
  state.pump.testPending = false;
  const duration = Number($("manual-duration").value);
  const manualMax = Math.max(1, Math.min(9, Number(configValue(state.pump.config || {}, "manual_max_seconds", 9)) || 9));
  if (!Number.isInteger(duration) || duration < 1 || duration > manualMax) {
    setPumpMessage("manual-help", "Thời gian thủ công phải là số nguyên từ 1 đến " + manualMax + " giây.", "error");
    return;
  }
  renderManualEstimate();
  const dialog = $("pump-confirm");
  if (typeof dialog.showModal === "function") dialog.showModal();
  else if (window.confirm($("confirm-description").textContent)) sendManualRun();
});

$("pump-test").addEventListener("click", () => {
  state.pump.testPending = true;
  $("manual-duration").value = "3";
  document.querySelectorAll(".preset-button").forEach((button) => button.classList.toggle("active", button.dataset.duration === "3"));
  renderManualEstimate();
  setText("confirm-description", "Kiểm tra bơm sẽ chạy đúng 3 giây, tự dừng trên ESP32 và không trừ hạn mức tưới ngày.");
  const dialog = $("pump-confirm");
  if (typeof dialog.showModal === "function") dialog.showModal();
  else if (window.confirm($("confirm-description").textContent)) sendPumpTest();
});

$("confirm-run").addEventListener("click", (event) => {
  event.preventDefault();
  $("pump-confirm").close();
  if (state.pump.testPending) sendPumpTest();
  else sendManualRun();
});

$("pump-stop").addEventListener("click", () => {
  sendEmergencyStop();
});

renderManualEstimate();
refreshPump();
setInterval(refreshPump, 2000);
