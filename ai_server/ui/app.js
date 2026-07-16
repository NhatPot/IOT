const $ = (id) => document.getElementById(id);

const state = {
  history: [],
  prediction: null,
  modelInfo: null,
  chartLimit: 120,
  hoverIndex: null,
  visible: { soil: true, temperature: true, humidity: true },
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

async function refresh() {
  try {
    const [prediction, history, modelInfo] = await Promise.all([
      getJson("/api/v1/predict/all?device_id=esp32"),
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

