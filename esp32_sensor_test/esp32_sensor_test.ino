#include <DHT.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

#include "dashboard.h"
#include "ml_model_coefficients.h"
#include "secrets.h"

constexpr uint8_t DHT_PIN = 18;
constexpr uint8_t SOIL_PIN = 34;
constexpr uint8_t DHT_TYPE = DHT11;

constexpr unsigned long READ_INTERVAL_MS = 2000;
constexpr unsigned long AI_SERVER_PUSH_INTERVAL_MS = 10000;
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;
constexpr uint8_t SOIL_SAMPLE_COUNT = 20;
constexpr unsigned long SOIL_SAMPLE_DELAY_MS = 5;

constexpr float SOIL_RAW_DRY = 2646.57F;
constexpr float SOIL_RAW_WET = 1238.71F;

constexpr float DATASET_SOIL_MIN = 314.511F;
constexpr float DATASET_SOIL_MAX = 984.828F;
constexpr float DATASET_PUMP_THRESHOLD = 682.0F;

// Logistic Regression
constexpr float LR_INTERCEPT = MODEL_A_RAW_INTERCEPT;
constexpr float LR_W_MOISTURE = MODEL_A_RAW_COEF_SOIL;
constexpr float LR_W_TEMP = MODEL_A_RAW_COEF_TEMP;
constexpr float LR_W_HUMIDITY = MODEL_A_RAW_COEF_HUMIDITY;

constexpr float DATASET_TEMP_MEAN = 28.44F;
constexpr float DATASET_HUMIDITY_MEAN = 59.39F;

constexpr char HOSTNAME[] = "esp32-irrigation";
constexpr long UTC_OFFSET_SECONDS = 7L * 60L * 60L;

struct SensorReading {
  uint32_t sampleId;
  unsigned long uptimeMs;
  float temperature;
  float humidity;
  uint16_t soilRaw;
  uint32_t soilMilliVolts;
  float soilPercent;
  float soilDataset;
  uint8_t pumpPrediction;
  float pumpConfidence;
  float soilAfter30m;
  float soilAfter60m;
  float dryingRate30m;
  int16_t estimatedMinutesToWatering;
  bool futurePredictionValid;
  bool estimatedOver60Minutes;
  bool needWaterAfter30m;
  bool needWaterAfter60m;
  char dryingClass[9];
  bool dhtValid;
  char timestamp[32];
};

DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);
SensorReading latestReading = {};

unsigned long lastReadTime = 0;
unsigned long lastWifiReconnectAttempt = 0;
bool webServerStarted = false;
bool mdnsStarted = false;
bool fallbackApStarted = false;
wl_status_t previousWifiStatus = WL_NO_SHIELD;
unsigned long lastAiServerPushTime = 0;

struct HistorySample {
  float soilPercent;
  float temperature;
  float humidity;
  unsigned long capturedAt;
};

HistorySample historySamples[3] = {};
uint8_t historySampleCount = 0;
unsigned long lastHistoryCaptureTime = 0;
constexpr unsigned long HISTORY_INTERVAL_MS = 30UL * 60UL * 1000UL;

void updateEdgeFutureModules();

String currentIpAddress() {
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  if (fallbackApStarted) {
    return WiFi.softAPIP().toString();
  }
  return "";
}

void startFallbackAccessPoint() {
  if (fallbackApStarted) {
    return;
  }

  WiFi.mode(WIFI_AP_STA);
  fallbackApStarted =
      WiFi.softAP(FALLBACK_AP_SSID, FALLBACK_AP_PASSWORD);
  if (fallbackApStarted) {
    Serial.println("Wi-Fi nha khong kha dung. Da bat mang du phong:");
    Serial.print("  SSID: ");
    Serial.println(FALLBACK_AP_SSID);
    Serial.print("  Dashboard: http://");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("Khong khoi dong duoc Wi-Fi du phong.");
  }
}

void printVisibleWifiNetworks() {
  Serial.println("Dang quet cac mang Wi-Fi 2.4 GHz ma ESP32 nhin thay...");
  const int networkCount = WiFi.scanNetworks(false, true);
  bool targetSeen = false;

  if (networkCount <= 0) {
    Serial.println("Khong tim thay mang Wi-Fi 2.4 GHz nao.");
  } else {
    for (int index = 0; index < networkCount; ++index) {
      const String ssid = WiFi.SSID(index);
      Serial.print("  SSID=");
      Serial.print(ssid);
      Serial.print(", RSSI=");
      Serial.print(WiFi.RSSI(index));
      Serial.print(" dBm, channel=");
      Serial.print(WiFi.channel(index));
      Serial.print(", auth=");
      Serial.println(static_cast<int>(WiFi.encryptionType(index)));
      if (ssid == WIFI_SSID) {
        targetSeen = true;
      }
    }
  }

  Serial.print("SSID muc tieu '");
  Serial.print(WIFI_SSID);
  Serial.println(targetSeen ? "' DA DUOC TIM THAY." : "' KHONG DUOC TIM THAY.");
  WiFi.scanDelete();
}

uint16_t readSoilRawAverage() {
  uint32_t total = 0;
  for (uint8_t i = 0; i < SOIL_SAMPLE_COUNT; ++i) {
    total += analogRead(SOIL_PIN);
    delay(SOIL_SAMPLE_DELAY_MS);
  }
  return static_cast<uint16_t>(total / SOIL_SAMPLE_COUNT);
}

float calculateSoilPercent(uint16_t soilRaw) {
  const float percent =
      (SOIL_RAW_DRY - soilRaw) * 100.0F / (SOIL_RAW_DRY - SOIL_RAW_WET);
  if (percent < 0.0F) {
    return 0.0F;
  }
  if (percent > 100.0F) {
    return 100.0F;
  }
  return percent;
}

float convertToDatasetScale(float soilPercent) {
  return DATASET_SOIL_MIN +
         (soilPercent / 100.0F) * (DATASET_SOIL_MAX - DATASET_SOIL_MIN);
}

void updateTimestamp(char* buffer, size_t bufferSize) {
  const time_t now = time(nullptr);
  if (now < 1700000000) {
    buffer[0] = '\0';
    return;
  }

  struct tm timeInfo;
  localtime_r(&now, &timeInfo);
  strftime(buffer, bufferSize, "%Y-%m-%dT%H:%M:%S+07:00", &timeInfo);
}

void sampleSensors() {
  latestReading.uptimeMs = millis();
  latestReading.temperature = dht.readTemperature();
  latestReading.humidity = dht.readHumidity();
  latestReading.dhtValid =
      !isnan(latestReading.temperature) && !isnan(latestReading.humidity);
  latestReading.soilRaw = readSoilRawAverage();
  latestReading.soilMilliVolts = analogReadMilliVolts(SOIL_PIN);
  latestReading.soilPercent = calculateSoilPercent(latestReading.soilRaw);
  latestReading.soilDataset =
      convertToDatasetScale(latestReading.soilPercent);

  // Logistic Regression.
  const float lrTemp =
      latestReading.dhtValid ? latestReading.temperature : DATASET_TEMP_MEAN;
  const float lrHumidity =
      latestReading.dhtValid ? latestReading.humidity : DATASET_HUMIDITY_MEAN;
  const float z = LR_INTERCEPT +
                  LR_W_MOISTURE * latestReading.soilDataset +
                  LR_W_TEMP * lrTemp + LR_W_HUMIDITY * lrHumidity;
  latestReading.pumpConfidence = 1.0F / (1.0F + expf(-z));
  latestReading.pumpPrediction = (z > 0.0F) ? 1 : 0;
  updateEdgeFutureModules();

  latestReading.sampleId++;
  updateTimestamp(latestReading.timestamp, sizeof(latestReading.timestamp));

  Serial.print("sample_id=");
  Serial.print(latestReading.sampleId);
  Serial.print(", dht_status=");
  Serial.print(latestReading.dhtValid ? "OK" : "ERROR");
  if (latestReading.dhtValid) {
    Serial.print(", temperature_c=");
    Serial.print(latestReading.temperature, 1);
    Serial.print(", air_humidity_pct=");
    Serial.print(latestReading.humidity, 1);
  } else {
    Serial.print(", temperature_c=NA, air_humidity_pct=NA");
  }
  Serial.print(", soil_raw=");
  Serial.print(latestReading.soilRaw);
  Serial.print(", soil_mV=");
  Serial.print(latestReading.soilMilliVolts);
  Serial.print(", soil_percent=");
  Serial.print(latestReading.soilPercent, 1);
  Serial.print(", soil_dataset=");
  Serial.print(latestReading.soilDataset, 2);
  Serial.print(", pump_prediction=");
  Serial.print(latestReading.pumpPrediction);
  Serial.print(", pump_confidence=");
  Serial.print(latestReading.pumpConfidence, 4);
  Serial.print(", watering_prediction=");
  Serial.println(latestReading.pumpPrediction == 1 ? "NEED_WATER"
                                                   : "ENOUGH_WATER");
}

float edgeLinearPrediction(float intercept, const float* coefficients,
                           const float* features) {
  float prediction = intercept;
  for (uint8_t index = 0; index < 9; ++index) {
    prediction += coefficients[index] * features[index];
  }
  return prediction;
}

void resetEdgeFutureModules() {
  latestReading.soilAfter30m = NAN;
  latestReading.soilAfter60m = NAN;
  latestReading.dryingRate30m = NAN;
  latestReading.estimatedMinutesToWatering = -1;
  latestReading.futurePredictionValid = false;
  latestReading.estimatedOver60Minutes = false;
  latestReading.needWaterAfter30m = false;
  latestReading.needWaterAfter60m = false;
  latestReading.dryingClass[0] = '\0';
}

void updateEdgeFutureModules() {
  const unsigned long now = millis();
  if (historySampleCount == 0 ||
      now - lastHistoryCaptureTime >= HISTORY_INTERVAL_MS) {
    HistorySample current = {
        latestReading.soilPercent,
        latestReading.dhtValid ? latestReading.temperature : DATASET_TEMP_MEAN,
        latestReading.dhtValid ? latestReading.humidity : DATASET_HUMIDITY_MEAN,
        now};
    if (historySampleCount < 3) {
      historySamples[historySampleCount++] = current;
    } else {
      historySamples[0] = historySamples[1];
      historySamples[1] = historySamples[2];
      historySamples[2] = current;
    }
    lastHistoryCaptureTime = now;
  }

  if (historySampleCount < 3) {
    resetEdgeFutureModules();
    return;
  }

  const HistorySample& soil60 = historySamples[0];
  const HistorySample& soil30 = historySamples[1];
  const HistorySample& current = historySamples[2];
  const float rollingMean =
      (current.soilPercent + soil30.soilPercent + soil60.soilPercent) / 3.0F;
  const float diffCurrent = current.soilPercent - rollingMean;
  const float diff30 = soil30.soilPercent - rollingMean;
  const float diff60 = soil60.soilPercent - rollingMean;
  const float rollingStd =
      sqrtf((diffCurrent * diffCurrent + diff30 * diff30 +
             diff60 * diff60) /
            3.0F);

  float hourOfDay = 12.0F;
  const time_t nowTime = time(nullptr);
  if (nowTime >= 1700000000) {
    struct tm timeInfo;
    localtime_r(&nowTime, &timeInfo);
    hourOfDay = static_cast<float>(timeInfo.tm_hour) +
                static_cast<float>(timeInfo.tm_min) / 60.0F;
  }

  const float features[9] = {
      current.soilPercent,
      current.temperature,
      current.humidity,
      soil30.soilPercent,
      soil60.soilPercent,
      current.soilPercent - soil30.soilPercent,
      rollingMean,
      rollingStd,
      hourOfDay};
  latestReading.soilAfter30m =
      edgeLinearPrediction(MODULE_B_INTERCEPT, MODULE_B_COEFFICIENTS, features);
  latestReading.soilAfter60m =
      edgeLinearPrediction(MODULE_C_INTERCEPT, MODULE_C_COEFFICIENTS, features);
  latestReading.needWaterAfter30m =
      latestReading.soilAfter30m < DS2_SOIL_THRESHOLD;
  latestReading.needWaterAfter60m =
      latestReading.soilAfter60m < DS2_SOIL_THRESHOLD;
  latestReading.dryingRate30m = current.soilPercent - soil60.soilPercent;
  if (latestReading.dryingRate30m < DRYING_RATE_Q33) {
    strncpy(latestReading.dryingClass, "SLOW", sizeof(latestReading.dryingClass));
  } else if (latestReading.dryingRate30m <= DRYING_RATE_Q66) {
    strncpy(latestReading.dryingClass, "NORMAL", sizeof(latestReading.dryingClass));
  } else {
    strncpy(latestReading.dryingClass, "FAST", sizeof(latestReading.dryingClass));
  }
  latestReading.dryingClass[sizeof(latestReading.dryingClass) - 1] = '\0';

  const float currentSoil = current.soilPercent;
  latestReading.estimatedOver60Minutes = false;
  if (currentSoil <= DS2_SOIL_THRESHOLD) {
    latestReading.estimatedMinutesToWatering = 0;
  } else if (latestReading.soilAfter30m <= DS2_SOIL_THRESHOLD) {
    const float denominator = currentSoil - latestReading.soilAfter30m;
    latestReading.estimatedMinutesToWatering =
        denominator <= 0.0F
            ? 30
            : static_cast<int16_t>(constrain(
                  30.0F * (currentSoil - DS2_SOIL_THRESHOLD) / denominator,
                  0.0F, 30.0F));
  } else if (latestReading.soilAfter60m <= DS2_SOIL_THRESHOLD) {
    const float denominator =
        latestReading.soilAfter30m - latestReading.soilAfter60m;
    latestReading.estimatedMinutesToWatering =
        denominator <= 0.0F
            ? 60
            : static_cast<int16_t>(constrain(
                  30.0F +
                      30.0F * (latestReading.soilAfter30m -
                               DS2_SOIL_THRESHOLD) /
                          denominator,
                  30.0F, 60.0F));
  } else {
    latestReading.estimatedMinutesToWatering = -1;
    latestReading.estimatedOver60Minutes = true;
  }
  latestReading.futurePredictionValid = true;
}

void appendJsonFloat(String& json, float value, uint8_t digits) {
  if (isnan(value)) {
    json += F("null");
  } else {
    json += String(value, static_cast<unsigned int>(digits));
  }
}

void pushLatestReadingToAiServer() {
  if (AI_SERVER_URL[0] == '\0' || WiFi.status() != WL_CONNECTED ||
      latestReading.sampleId == 0) {
    return;
  }

  WiFiClient client;
  HTTPClient http;
  String url = String(AI_SERVER_URL);
  if (url.endsWith("/")) {
    url.remove(url.length() - 1);
  }
  url += "/api/v1/readings";

  http.setConnectTimeout(2500);
  http.setTimeout(2500);
  if (!http.begin(client, url)) {
    Serial.println("AI Server: khong khoi tao duoc ket noi HTTP.");
    return;
  }
  http.addHeader("Content-Type", "application/json");
  if (AI_SERVER_API_KEY[0] != '\0') {
    http.addHeader("X-API-Key", AI_SERVER_API_KEY);
  }

  String json;
  json.reserve(520);
  json += F("{\"device_id\":\"esp32\",\"timestamp\":");
  if (latestReading.timestamp[0] == '\0') {
    json += F("null");
  } else {
    json += '"';
    json += latestReading.timestamp;
    json += '"';
  }
  json += F(",\"temperature_c\":");
  appendJsonFloat(json, latestReading.temperature, 1);
  json += F(",\"air_humidity_pct\":");
  appendJsonFloat(json, latestReading.humidity, 1);
  json += F(",\"soil_percent\":");
  appendJsonFloat(json, latestReading.soilPercent, 1);
  json += F(",\"soil_dataset\":");
  appendJsonFloat(json, latestReading.soilDataset, 2);
  json += F(",\"soil_raw\":");
  json += latestReading.soilRaw;
  json += F(",\"soil_mV\":");
  json += latestReading.soilMilliVolts;
  json += F(",\"pump_prediction\":");
  json += latestReading.pumpPrediction;
  json += F(",\"source\":\"esp32\"}");

  const int responseCode = http.POST(json);
  if (responseCode > 0) {
    Serial.print("AI Server HTTP ");
    Serial.print(responseCode);
    Serial.print(", sample_id=");
    Serial.println(latestReading.sampleId);
  } else {
    Serial.print("AI Server loi HTTP: ");
    Serial.println(http.errorToString(responseCode));
  }
  http.end();
}

void addApiHeaders() {
  server.sendHeader(F("Cache-Control"), F("no-store, no-cache, must-revalidate"));
  server.sendHeader(F("Access-Control-Allow-Origin"), F("*"));
}

void handleRoot() {
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.send_P(200, "text/html; charset=utf-8", DASHBOARD_HTML);
}

void handleApiReadings() {
  String json;
  json.reserve(640);
  json += F("{\"sample_id\":");
  json += latestReading.sampleId;
  json += F(",\"uptime_ms\":");
  json += latestReading.uptimeMs;
  json += F(",\"timestamp\":");
  if (latestReading.timestamp[0] == '\0') {
    json += F("null");
  } else {
    json += '\"';
    json += latestReading.timestamp;
    json += '\"';
  }
  json += F(",\"dht_status\":\"");
  json += latestReading.dhtValid ? F("OK") : F("ERROR");
  json += F("\",\"temperature_c\":");
  appendJsonFloat(json, latestReading.temperature, 1);
  json += F(",\"air_humidity_pct\":");
  appendJsonFloat(json, latestReading.humidity, 1);
  json += F(",\"soil_raw\":");
  json += latestReading.soilRaw;
  json += F(",\"soil_mV\":");
  json += latestReading.soilMilliVolts;
  json += F(",\"soil_percent\":");
  appendJsonFloat(json, latestReading.soilPercent, 1);
  json += F(",\"soil_dataset\":");
  appendJsonFloat(json, latestReading.soilDataset, 2);
  json += F(",\"pump_prediction\":");
  json += static_cast<unsigned int>(latestReading.pumpPrediction);
  json += F(",\"pump_confidence\":");
  appendJsonFloat(json, latestReading.pumpConfidence, 4);
  json += F(",\"watering_prediction\":\"");
  json += latestReading.pumpPrediction == 1 ? F("NEED_WATER")
                                            : F("ENOUGH_WATER");
  json += F("\",\"soil_after_30m\":");
  appendJsonFloat(json, latestReading.soilAfter30m, 2);
  json += F(",\"soil_after_60m\":");
  appendJsonFloat(json, latestReading.soilAfter60m, 2);
  json += F(",\"need_watering_after_30m\":");
  if (!latestReading.futurePredictionValid) {
    json += F("null");
  } else {
    json += latestReading.needWaterAfter30m ? F("true") : F("false");
  }
  json += F(",\"need_watering_after_60m\":");
  if (!latestReading.futurePredictionValid) {
    json += F("null");
  } else {
    json += latestReading.needWaterAfter60m ? F("true") : F("false");
  }
  json += F(",\"estimated_minutes_to_watering\":");
  if (!latestReading.futurePredictionValid) {
    json += F("null");
  } else if (latestReading.estimatedOver60Minutes) {
    json += F("\"> 60 phut\"");
  } else {
    json += latestReading.estimatedMinutesToWatering;
  }
  json += F(",\"drying_class\":");
  if (!latestReading.futurePredictionValid) {
    json += F("null");
  } else {
    json += '"';
    json += latestReading.dryingClass;
    json += '"';
  }
  json += F(",\"drying_rate_30m\":");
  appendJsonFloat(json, latestReading.dryingRate30m, 2);
  json += F(",\"wifi_rssi\":");
  if (WiFi.status() == WL_CONNECTED) {
    json += WiFi.RSSI();
  } else {
    json += F("null");
  }
  json += F(",\"ip\":\"");
  json += currentIpAddress();
  json += F("\"}");

  addApiHeaders();
  server.send(200, "application/json; charset=utf-8", json);
}

void handleApiStatus() {
  String json;
  json.reserve(320);
  json += F("{\"device\":\"ESP32 Smart Irrigation\",\"hostname\":\"");
  json += HOSTNAME;
  json += F("\",\"wifi_connected\":");
  json += WiFi.status() == WL_CONNECTED ? F("true") : F("false");
  json += F(",\"ip\":\"");
  json += currentIpAddress();
  json += F("\",\"fallback_ap\":");
  json += fallbackApStarted ? F("true") : F("false");
  json += F(",\"read_interval_ms\":");
  json += READ_INTERVAL_MS;
  json += F(",\"calibration\":{\"raw_dry\":");
  json += String(SOIL_RAW_DRY, 2);
  json += F(",\"raw_wet\":");
  json += String(SOIL_RAW_WET, 2);
  json += F("},\"dataset\":{\"min\":");
  json += String(DATASET_SOIL_MIN, 3);
  json += F(",\"max\":");
  json += String(DATASET_SOIL_MAX, 3);
  json += F(",\"pump_threshold\":");
  json += String(DATASET_PUMP_THRESHOLD, 1);
  json += F("}}");

  addApiHeaders();
  server.send(200, "application/json; charset=utf-8", json);
}

void handleNotFound() {
  addApiHeaders();
  if (server.uri().startsWith("/api/")) {
    server.send(404, "application/json; charset=utf-8",
                "{\"error\":\"Not found\"}");
  } else {
    server.sendHeader(F("Location"), F("/"));
    server.send(302, "text/plain", "");
  }
}

void startWebServer() {
  if (webServerStarted) {
    return;
  }
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/readings", HTTP_GET, handleApiReadings);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.onNotFound(handleNotFound);
  server.begin();
  webServerStarted = true;
  Serial.println("HTTP server da khoi dong tai cong 80.");
}

void startMdns() {
  if (mdnsStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
    Serial.print("mDNS: http://");
    Serial.print(HOSTNAME);
    Serial.println(".local");
  }
}

bool connectWiFi() {
  Serial.print("Dang ket noi Wi-Fi SSID: ");
  Serial.println(WIFI_SSID);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  const unsigned long startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < 30000) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi da ket noi. IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("Dashboard: http://");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println("Chua ket noi duoc Wi-Fi. ESP32 se tu thu lai moi 10 giay.");
  printVisibleWifiNetworks();
  startFallbackAccessPoint();
  return false;
}

void maintainWiFi() {
  const wl_status_t currentStatus = WiFi.status();
  if (currentStatus == WL_CONNECTED) {
    if (previousWifiStatus != WL_CONNECTED) {
      Serial.print("Wi-Fi da ket noi lai. IP: ");
      Serial.println(WiFi.localIP());
      mdnsStarted = false;
      startMdns();
    }
  } else if (millis() - lastWifiReconnectAttempt >=
             WIFI_RECONNECT_INTERVAL_MS) {
    lastWifiReconnectAttempt = millis();
    Serial.println("Dang thu ket noi lai Wi-Fi...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  previousWifiStatus = currentStatus;
}

void printStartupInformation() {
  Serial.println();
  Serial.println("========================================");
  Serial.println("ESP32 SMART IRRIGATION API + DASHBOARD");
  Serial.println("DHT11 DATA : GPIO18");
  Serial.println("SOIL AOUT  : GPIO34 (ADC1)");
  Serial.print("RAW_DRY    : ");
  Serial.println(SOIL_RAW_DRY, 2);
  Serial.print("RAW_WET    : ");
  Serial.println(SOIL_RAW_WET, 2);
  Serial.println("Chu ky cap nhat: 2 giay");
  Serial.println("Chi du doan, chua dieu khien bom.");
  Serial.println("========================================");
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  printStartupInformation();

  dht.begin();
  analogReadResolution(12);
  pinMode(SOIL_PIN, INPUT);
  latestReading.temperature = NAN;
  latestReading.humidity = NAN;
  latestReading.pumpConfidence = 0.0F;

  connectWiFi();
  configTime(UTC_OFFSET_SECONDS, 0, "pool.ntp.org", "time.nist.gov");
  startWebServer();
  startMdns();

  delay(2000);
  sampleSensors();
  lastReadTime = millis();
  lastAiServerPushTime = millis();
  previousWifiStatus = WiFi.status();
}

void loop() {
  server.handleClient();
  maintainWiFi();

  const unsigned long currentTime = millis();
  if (currentTime - lastReadTime >= READ_INTERVAL_MS) {
    lastReadTime = currentTime;
    sampleSensors();
  }

  if (currentTime - lastAiServerPushTime >= AI_SERVER_PUSH_INTERVAL_MS) {
    lastAiServerPushTime = currentTime;
    pushLatestReadingToAiServer();
  }

  delay(2);
}
