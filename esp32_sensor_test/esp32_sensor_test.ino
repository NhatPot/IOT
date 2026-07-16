#include <DHT.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <time.h>

#include "dashboard.h"
#include "ml_model_coefficients.h"
#include "secrets.h"

constexpr uint8_t DHT_PIN = 18;
constexpr uint8_t SOIL_PIN = 34;
constexpr uint8_t PUMP_RELAY_PIN = 26;
constexpr uint8_t DHT_TYPE = DHT11;

constexpr unsigned long READ_INTERVAL_MS = 2000;
constexpr unsigned long AI_SERVER_PUSH_INTERVAL_MS = 10000;
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;
constexpr unsigned long PUMP_COMMAND_POLL_INTERVAL_MS = 1000;
constexpr unsigned long PUMP_CONFIG_INTERVAL_MS = 5000;
constexpr unsigned long PUMP_STATUS_INTERVAL_MS = 5000;
constexpr unsigned long PUMP_TERMINAL_ACK_RETRY_INTERVAL_MS = 2000;
constexpr uint8_t SOIL_SAMPLE_COUNT = 20;
constexpr unsigned long SOIL_SAMPLE_DELAY_MS = 5;

// Cac gioi han nay la khoa an toan cuc bo va khong the bi server tang len.
constexpr uint32_t PUMP_HARD_MAX_RUN_MS = 30000UL;
constexpr uint32_t PUMP_HARD_MAX_DAILY_MS = 60000UL;
constexpr uint32_t PUMP_MIN_RUN_MS = 500UL;
constexpr uint32_t PUMP_DEFAULT_MANUAL_MAX_MS = 9000UL;
constexpr uint32_t PUMP_DEFAULT_AUTO_PULSE_MS = 3000UL;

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
unsigned long lastPumpCommandPollTime = 0;
unsigned long lastPumpConfigTime = 0;
unsigned long lastPumpStatusTime = 0;
unsigned long lastPumpTerminalAckRetryTime = 0;

Preferences pumpPreferences;
bool pumpPreferencesReady = false;
esp_timer_handle_t pumpDeadlineTimer = nullptr;
portMUX_TYPE pumpStateMux = portMUX_INITIALIZER_UNLOCKED;

volatile bool pumpRelayOn = false;
volatile bool pumpDeadlinePending = false;
volatile uint32_t pumpRunStartedMs = 0;
volatile uint32_t pumpScheduledDurationMs = 0;

bool pumpControlEnabled = false;
bool pumpStatusDirty = true;
uint32_t pumpManualMaxMs = PUMP_DEFAULT_MANUAL_MAX_MS;
uint32_t pumpAutoPulseMs = PUMP_DEFAULT_AUTO_PULSE_MS;
uint32_t pumpDailyMaxMs = PUMP_HARD_MAX_DAILY_MS;
uint32_t pumpDailyRuntimeMs = 0;
uint32_t pumpActiveBudgetBaseMs = 0;
uint32_t pumpActiveReservedMs = 0;
int32_t pumpDailyDateKey = 0;
float pumpFlowMlPerSecond = 0.0F;
String pumpState = "DISABLED";
String pumpMode = "idle";
String pumpActiveCommandId;
String pumpLastError;
String pendingTerminalAckId;
String pendingTerminalAckStatus;
String pendingTerminalAckMessage;
int32_t pendingTerminalAckActualMs = -1;

constexpr uint8_t PROCESSED_COMMAND_CACHE_SIZE = 8;
String processedPumpCommandIds[PROCESSED_COMMAND_CACHE_SIZE];
String processedPumpCommandStatuses[PROCESSED_COMMAND_CACHE_SIZE];
uint8_t processedPumpCommandWriteIndex = 0;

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

void appendJsonString(String& json, const String& value) {
  json += '"';
  for (size_t index = 0; index < value.length(); ++index) {
    const char character = value[index];
    switch (character) {
      case '"':
        json += F("\\\"");
        break;
      case '\\':
        json += F("\\\\");
        break;
      case '\n':
        json += F("\\n");
        break;
      case '\r':
        json += F("\\r");
        break;
      case '\t':
        json += F("\\t");
        break;
      default:
        if (static_cast<uint8_t>(character) >= 0x20) {
          json += character;
        }
        break;
    }
  }
  json += '"';
}

String aiServerBaseUrl() {
  String url = String(AI_SERVER_URL);
  while (url.endsWith("/")) {
    url.remove(url.length() - 1);
  }
  return url;
}

int findJsonValue(const String& json, const char* key) {
  const String needle = String('"') + key + '"';
  int position = json.indexOf(needle);
  if (position < 0) {
    return -1;
  }
  position = json.indexOf(':', position + needle.length());
  if (position < 0) {
    return -1;
  }
  ++position;
  while (position < static_cast<int>(json.length()) &&
         isspace(static_cast<unsigned char>(json[position]))) {
    ++position;
  }
  return position;
}

bool readJsonString(const String& json, const char* key, String& value) {
  int position = findJsonValue(json, key);
  if (position < 0 || json[position] != '"') {
    return false;
  }
  ++position;
  value = "";
  while (position < static_cast<int>(json.length())) {
    const char character = json[position++];
    if (character == '"') {
      return true;
    }
    if (character == '\\' && position < static_cast<int>(json.length())) {
      const char escaped = json[position++];
      switch (escaped) {
        case 'n':
          value += '\n';
          break;
        case 'r':
          value += '\r';
          break;
        case 't':
          value += '\t';
          break;
        default:
          value += escaped;
          break;
      }
    } else {
      value += character;
    }
  }
  return false;
}

bool readJsonNumber(const String& json, const char* key, double& value) {
  const int position = findJsonValue(json, key);
  if (position < 0) {
    return false;
  }
  const char* start = json.c_str() + position;
  char* end = nullptr;
  value = strtod(start, &end);
  return end != start;
}

bool readJsonBool(const String& json, const char* key, bool& value) {
  const int position = findJsonValue(json, key);
  if (position < 0) {
    return false;
  }
  if (json.substring(position, position + 4) == "true") {
    value = true;
    return true;
  }
  if (json.substring(position, position + 5) == "false") {
    value = false;
    return true;
  }
  return false;
}

int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned shiftedMonth = month > 2 ? month - 3U : month + 9U;
  const unsigned dayOfYear =
      (153U * shiftedMonth + 2U) / 5U +
      day - 1U;
  const unsigned dayOfEra =
      yearOfEra * 365U + yearOfEra / 4U - yearOfEra / 100U + dayOfYear;
  return static_cast<int64_t>(era) * 146097LL +
         static_cast<int64_t>(dayOfEra) - 719468LL;
}

bool parseIso8601Utc(const String& value, time_t& epoch) {
  if (value.length() < 19) {
    return false;
  }
  int year = 0;
  int month = 0;
  int day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  if (sscanf(value.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour,
             &minute, &second) != 6) {
    return false;
  }
  if (month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) {
    return false;
  }

  int timezonePosition = 19;
  while (timezonePosition < static_cast<int>(value.length()) &&
         value[timezonePosition] != 'Z' && value[timezonePosition] != '+' &&
         value[timezonePosition] != '-') {
    ++timezonePosition;
  }
  int offsetSeconds = 0;
  if (timezonePosition >= static_cast<int>(value.length())) {
    return false;
  }
  if (value[timezonePosition] != 'Z') {
    int offsetHour = 0;
    int offsetMinute = 0;
    if (sscanf(value.c_str() + timezonePosition + 1, "%d:%d", &offsetHour,
               &offsetMinute) != 2 ||
        offsetHour > 23 || offsetMinute > 59) {
      return false;
    }
    offsetSeconds = (offsetHour * 60 + offsetMinute) * 60;
    if (value[timezonePosition] == '-') {
      offsetSeconds = -offsetSeconds;
    }
  }

  const int64_t seconds =
      daysFromCivil(year, static_cast<unsigned>(month),
                    static_cast<unsigned>(day)) *
          86400LL +
      hour * 3600LL + minute * 60LL + second - offsetSeconds;
  epoch = static_cast<time_t>(seconds);
  return true;
}

int32_t currentLocalDateKey() {
  const time_t now = time(nullptr);
  if (now < 1700000000) {
    return 0;
  }
  struct tm timeInfo;
  localtime_r(&now, &timeInfo);
  return (timeInfo.tm_year + 1900) * 10000 + (timeInfo.tm_mon + 1) * 100 +
         timeInfo.tm_mday;
}

void persistPumpDailyBudget() {
  if (!pumpPreferencesReady) {
    return;
  }
  pumpPreferences.putInt("date", pumpDailyDateKey);
  pumpPreferences.putUInt("runtime", pumpDailyRuntimeMs);
}

void persistActivePumpCommand() {
  if (!pumpPreferencesReady || pumpActiveCommandId.length() == 0) {
    return;
  }
  pumpPreferences.putString("active_id", pumpActiveCommandId);
  pumpPreferences.putString("active_mode", pumpMode);
  pumpPreferences.putUInt("active_ms", pumpActiveReservedMs);
}

void clearPersistedActivePumpCommand() {
  if (!pumpPreferencesReady) {
    return;
  }
  pumpPreferences.remove("active_id");
  pumpPreferences.remove("active_mode");
  pumpPreferences.remove("active_ms");
}

void syncPumpDailyBudget() {
  const int32_t dateKey = currentLocalDateKey();
  if (dateKey == 0 || dateKey == pumpDailyDateKey || pumpRelayOn ||
      (pumpDailyDateKey != 0 && dateKey < pumpDailyDateKey)) {
    return;
  }
  pumpDailyDateKey = dateKey;
  pumpDailyRuntimeMs = 0;
  persistPumpDailyBudget();
  pumpStatusDirty = true;
}

uint32_t pumpRemainingMs() {
  bool relayOn;
  uint32_t startedAt;
  uint32_t duration;
  portENTER_CRITICAL(&pumpStateMux);
  relayOn = pumpRelayOn;
  startedAt = pumpRunStartedMs;
  duration = pumpScheduledDurationMs;
  portEXIT_CRITICAL(&pumpStateMux);
  if (!relayOn) {
    return 0;
  }
  const uint32_t elapsed = millis() - startedAt;
  return elapsed >= duration ? 0 : duration - elapsed;
}

String pumpTelemetryJson(bool includeConfiguration) {
  String json;
  json.reserve(includeConfiguration ? 720 : 520);
  json += F("{\"device_id\":\"esp32\",\"relay_on\":");
  json += pumpRelayOn ? F("true") : F("false");
  json += F(",\"mode\":");
  appendJsonString(json, pumpMode);
  json += F(",\"pump_state\":");
  appendJsonString(json, pumpState);
  json += F(",\"active_command_id\":");
  if (pumpActiveCommandId.length() == 0) {
    json += F("null");
  } else {
    appendJsonString(json, pumpActiveCommandId);
  }
  json += F(",\"remaining_ms\":");
  json += pumpRemainingMs();
  json += F(",\"daily_runtime_ms\":");
  json += pumpDailyRuntimeMs;
  json += F(",\"control_enabled\":");
  json += pumpControlEnabled ? F("true") : F("false");
  json += F(",\"firmware_uptime_ms\":");
  json += millis();
  json += F(",\"last_error\":");
  if (pumpLastError.length() == 0) {
    json += F("null");
  } else {
    appendJsonString(json, pumpLastError);
  }
  json += F(",\"pending_terminal_ack_id\":");
  if (pendingTerminalAckId.length() == 0) {
    json += F("null");
  } else {
    appendJsonString(json, pendingTerminalAckId);
  }
  if (includeConfiguration) {
    json += F(",\"limits\":{\"hard_max_run_ms\":");
    json += PUMP_HARD_MAX_RUN_MS;
    json += F(",\"hard_max_daily_ms\":");
    json += PUMP_HARD_MAX_DAILY_MS;
    json += F(",\"manual_max_ms\":");
    json += pumpManualMaxMs;
    json += F(",\"auto_pulse_ms\":");
    json += pumpAutoPulseMs;
    json += F(",\"daily_max_ms\":");
    json += pumpDailyMaxMs;
    json += F("},\"flow_ml_s\":");
    appendJsonFloat(json, pumpFlowMlPerSecond, 2);
  }
  json += '}';
  return json;
}

void pumpDeadlineCallback(void*) {
  // esp_timer chay tren timer task, doc lap voi cac HTTP call trong Arduino loop.
  portENTER_CRITICAL(&pumpStateMux);
  digitalWrite(PUMP_RELAY_PIN, LOW);
  pumpRelayOn = false;
  pumpDeadlinePending = true;
  portEXIT_CRITICAL(&pumpStateMux);
}

bool isProcessedPumpCommand(const String& commandId) {
  for (uint8_t index = 0; index < PROCESSED_COMMAND_CACHE_SIZE; ++index) {
    if (processedPumpCommandIds[index] == commandId) {
      return true;
    }
  }
  return false;
}

String processedPumpCommandStatus(const String& commandId) {
  for (uint8_t index = 0; index < PROCESSED_COMMAND_CACHE_SIZE; ++index) {
    if (processedPumpCommandIds[index] == commandId) {
      return processedPumpCommandStatuses[index];
    }
  }
  return "";
}

void rememberProcessedPumpCommand(const String& commandId,
                                  const char* status) {
  if (commandId.length() == 0) {
    return;
  }
  for (uint8_t index = 0; index < PROCESSED_COMMAND_CACHE_SIZE; ++index) {
    if (processedPumpCommandIds[index] == commandId) {
      processedPumpCommandStatuses[index] = status;
      return;
    }
  }
  processedPumpCommandIds[processedPumpCommandWriteIndex] = commandId;
  processedPumpCommandStatuses[processedPumpCommandWriteIndex] = status;
  processedPumpCommandWriteIndex =
      (processedPumpCommandWriteIndex + 1) % PROCESSED_COMMAND_CACHE_SIZE;
}

bool postPumpAck(const String& commandId, const char* status,
                 const String& message, int32_t actualDurationMs = -1) {
  if (AI_SERVER_URL[0] == '\0' || WiFi.status() != WL_CONNECTED) {
    return false;
  }
  WiFiClient client;
  HTTPClient http;
  const String url = aiServerBaseUrl() + "/api/v1/pump/commands/" + commandId +
                     "/ack";
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(client, url)) {
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  String json;
  json.reserve(240);
  json += F("{\"device_id\":\"esp32\",\"status\":");
  appendJsonString(json, status);
  if (message.length() > 0) {
    json += F(",\"message\":");
    appendJsonString(json, message);
  }
  if (actualDurationMs >= 0) {
    json += F(",\"actual_duration_ms\":");
    json += actualDurationMs;
  }
  json += '}';
  const int responseCode = http.POST(json);
  http.end();
  return responseCode >= 200 && responseCode < 300;
}

void persistPendingTerminalAck() {
  if (!pumpPreferencesReady) {
    return;
  }
  pumpPreferences.putString("ack_id", pendingTerminalAckId);
  pumpPreferences.putString("ack_status", pendingTerminalAckStatus);
  pumpPreferences.putString("ack_msg", pendingTerminalAckMessage);
  pumpPreferences.putInt("ack_ms", pendingTerminalAckActualMs);
}

void clearPendingTerminalAck() {
  pendingTerminalAckId = "";
  pendingTerminalAckStatus = "";
  pendingTerminalAckMessage = "";
  pendingTerminalAckActualMs = -1;
  if (pumpPreferencesReady) {
    pumpPreferences.remove("ack_id");
    pumpPreferences.remove("ack_status");
    pumpPreferences.remove("ack_msg");
    pumpPreferences.remove("ack_ms");
  }
}

bool retryPendingTerminalAck() {
  if (pendingTerminalAckId.length() == 0 ||
      pendingTerminalAckStatus.length() == 0) {
    return true;
  }
  if (!postPumpAck(pendingTerminalAckId, pendingTerminalAckStatus.c_str(),
                   pendingTerminalAckMessage, pendingTerminalAckActualMs)) {
    return false;
  }
  clearPendingTerminalAck();
  return true;
}

void sendOrQueueTerminalAck(const String& commandId, const char* status,
                            const String& message,
                            int32_t actualDurationMs) {
  // Ghi NVS truoc HTTP de ACK terminal khong mat khi mat mang/reboot.
  pendingTerminalAckId = commandId;
  pendingTerminalAckStatus = status;
  pendingTerminalAckMessage = message;
  pendingTerminalAckActualMs = actualDurationMs;
  persistPendingTerminalAck();
  lastPumpTerminalAckRetryTime = millis();
  retryPendingTerminalAck();
}

void postPumpStatus() {
  if (AI_SERVER_URL[0] == '\0' || WiFi.status() != WL_CONNECTED) {
    return;
  }
  WiFiClient client;
  HTTPClient http;
  const String url = aiServerBaseUrl() + "/api/v1/pump/status";
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(client, url)) {
    pumpLastError = "pump_status_begin_failed";
    return;
  }
  http.addHeader("Content-Type", "application/json");
  const int responseCode = http.POST(pumpTelemetryJson(false));
  if (responseCode < 200 || responseCode >= 300) {
    pumpLastError = "pump_status_http_" + String(responseCode);
  }
  http.end();
}

void finalizeActivePump(const char* acknowledgementStatus,
                        const String& reason) {
  if (pumpActiveCommandId.length() == 0) {
    digitalWrite(PUMP_RELAY_PIN, LOW);
    portENTER_CRITICAL(&pumpStateMux);
    pumpRelayOn = false;
    pumpDeadlinePending = false;
    portEXIT_CRITICAL(&pumpStateMux);
    return;
  }

  if (pumpDeadlineTimer != nullptr) {
    esp_timer_stop(pumpDeadlineTimer);
  }
  digitalWrite(PUMP_RELAY_PIN, LOW);

  uint32_t startedAt;
  uint32_t scheduledDuration;
  portENTER_CRITICAL(&pumpStateMux);
  startedAt = pumpRunStartedMs;
  scheduledDuration = pumpScheduledDurationMs;
  pumpRelayOn = false;
  pumpDeadlinePending = false;
  portEXIT_CRITICAL(&pumpStateMux);

  uint32_t actualDuration = millis() - startedAt;
  if (actualDuration > scheduledDuration) {
    actualDuration = scheduledDuration;
  }
  pumpDailyRuntimeMs = pumpActiveBudgetBaseMs + actualDuration;
  if (pumpDailyRuntimeMs > PUMP_HARD_MAX_DAILY_MS) {
    pumpDailyRuntimeMs = PUMP_HARD_MAX_DAILY_MS;
  }
  persistPumpDailyBudget();

  const String completedCommandId = pumpActiveCommandId;
  pumpActiveCommandId = "";
  pumpMode = "idle";
  pumpState = pumpControlEnabled ? "idle" : "disabled";
  if (reason.length() > 0 && acknowledgementStatus[0] != 'c') {
    pumpLastError = reason;
  }
  pumpStatusDirty = true;
  rememberProcessedPumpCommand(completedCommandId, acknowledgementStatus);
  sendOrQueueTerminalAck(completedCommandId, acknowledgementStatus, reason,
                         static_cast<int32_t>(actualDuration));
  clearPersistedActivePumpCommand();
}

void stopPumpImmediately(const String& reason) {
  if (pumpActiveCommandId.length() > 0 || pumpRelayOn) {
    finalizeActivePump("stopped", reason);
  } else {
    digitalWrite(PUMP_RELAY_PIN, LOW);
    portENTER_CRITICAL(&pumpStateMux);
    pumpRelayOn = false;
    pumpDeadlinePending = false;
    portEXIT_CRITICAL(&pumpStateMux);
  }
}

void finalizePumpDeadlineIfNeeded() {
  bool deadlinePending;
  portENTER_CRITICAL(&pumpStateMux);
  deadlinePending = pumpDeadlinePending;
  portEXIT_CRITICAL(&pumpStateMux);
  if (deadlinePending) {
    finalizeActivePump("completed", "deadline_reached");
  }
}

uint32_t secondsToLimitedMilliseconds(double seconds, uint32_t hardLimit) {
  if (seconds <= 0.0) {
    return 0;
  }
  const double milliseconds = seconds * 1000.0;
  if (milliseconds >= static_cast<double>(hardLimit)) {
    return hardLimit;
  }
  return static_cast<uint32_t>(milliseconds + 0.5);
}

void disablePumpControl(const String& reason) {
  pumpControlEnabled = false;
  pumpState = pumpRelayOn ? "stopping" : "disabled";
  pumpLastError = reason;
  if (pumpRelayOn || pumpActiveCommandId.length() > 0) {
    stopPumpImmediately(reason);
  }
  pumpStatusDirty = true;
}

void fetchPumpConfiguration() {
  if (AI_SERVER_URL[0] == '\0' || WiFi.status() != WL_CONNECTED) {
    disablePumpControl("pump_config_unavailable");
    return;
  }
  WiFiClient client;
  HTTPClient http;
  const String url = aiServerBaseUrl() +
                     "/api/v1/pump/config?device_id=esp32";
  http.setConnectTimeout(1500);
  http.setTimeout(2000);
  if (!http.begin(client, url)) {
    disablePumpControl("pump_config_begin_failed");
    return;
  }
  const int responseCode = http.GET();
  if (responseCode < 200 || responseCode >= 300) {
    http.end();
    disablePumpControl("pump_config_http_" + String(responseCode));
    return;
  }
  const String response = http.getString();
  http.end();

  bool masterEnabled = false;
  double manualMaxSeconds = 0.0;
  double autoPulseSeconds = 0.0;
  double dailyMaxSeconds = 0.0;
  double flowMlPerSecond = 0.0;
  if (!readJsonBool(response, "master_enabled", masterEnabled) ||
      !readJsonNumber(response, "manual_max_seconds", manualMaxSeconds) ||
      !readJsonNumber(response, "auto_pulse_seconds", autoPulseSeconds) ||
      !readJsonNumber(response, "daily_max_seconds", dailyMaxSeconds) ||
      !readJsonNumber(response, "flow_ml_s", flowMlPerSecond)) {
    disablePumpControl("pump_config_invalid_json");
    return;
  }

  pumpManualMaxMs = secondsToLimitedMilliseconds(
      manualMaxSeconds, PUMP_HARD_MAX_RUN_MS);
  pumpAutoPulseMs = secondsToLimitedMilliseconds(
      autoPulseSeconds, PUMP_HARD_MAX_RUN_MS);
  pumpDailyMaxMs = secondsToLimitedMilliseconds(
      dailyMaxSeconds, PUMP_HARD_MAX_DAILY_MS);
  pumpFlowMlPerSecond =
      flowMlPerSecond > 0.0 ? static_cast<float>(flowMlPerSecond) : 0.0F;

  pumpControlEnabled = masterEnabled && pumpDeadlineTimer != nullptr &&
                       pumpPreferencesReady;
  pumpState = pumpRelayOn ? "running"
                          : (pumpControlEnabled ? "idle" : "disabled");
  if (!pumpControlEnabled &&
      (pumpRelayOn || pumpActiveCommandId.length() > 0)) {
    stopPumpImmediately("master_disabled");
  }
  if (masterEnabled && !pumpPreferencesReady) {
    pumpLastError = "pump_nvs_unavailable";
    pumpState = "fault";
  } else if (masterEnabled && pumpDeadlineTimer == nullptr) {
    pumpLastError = "deadline_timer_unavailable";
    pumpState = "fault";
  } else if (pumpControlEnabled) {
    pumpLastError = "";
  }
  pumpStatusDirty = true;
}

bool pumpCommandExpired(const String& expiresAt, String& reason) {
  const time_t now = time(nullptr);
  if (now < 1700000000) {
    reason = "clock_not_synchronized";
    return true;
  }
  time_t expiresEpoch;
  if (!parseIso8601Utc(expiresAt, expiresEpoch)) {
    reason = "invalid_expires_at";
    return true;
  }
  if (expiresEpoch <= now) {
    reason = "command_expired";
    return true;
  }
  return false;
}

void rejectPumpCommand(const String& commandId, const String& reason) {
  pumpLastError = reason;
  rememberProcessedPumpCommand(commandId, "rejected");
  postPumpAck(commandId, "rejected", reason);
  pumpStatusDirty = true;
}

void startPumpCommand(const String& commandId, String mode,
                      uint32_t requestedDurationMs) {
  mode.toLowerCase();
  if (!pumpControlEnabled) {
    rejectPumpCommand(commandId, "control_disabled");
    return;
  }
  if (pumpRelayOn || pumpActiveCommandId.length() > 0) {
    rejectPumpCommand(commandId, "pump_busy");
    return;
  }
  if (pendingTerminalAckId.length() > 0) {
    rejectPumpCommand(commandId, "terminal_ack_pending");
    return;
  }
  if (mode != "manual" && mode != "auto") {
    rejectPumpCommand(commandId, "invalid_mode");
    return;
  }

  const uint32_t modeLimit = mode == "manual" ? pumpManualMaxMs
                                               : pumpAutoPulseMs;
  if (requestedDurationMs < PUMP_MIN_RUN_MS ||
      requestedDurationMs > modeLimit ||
      requestedDurationMs > PUMP_HARD_MAX_RUN_MS) {
    rejectPumpCommand(commandId, "duration_exceeds_limit");
    return;
  }
  const uint32_t effectiveDailyLimit =
      pumpDailyMaxMs < PUMP_HARD_MAX_DAILY_MS ? pumpDailyMaxMs
                                              : PUMP_HARD_MAX_DAILY_MS;
  if (pumpDailyRuntimeMs >= effectiveDailyLimit ||
      requestedDurationMs > effectiveDailyLimit - pumpDailyRuntimeMs) {
    rejectPumpCommand(commandId, "daily_runtime_limit_reached");
    return;
  }

  // Ghi y dinh chay va tam giu budget truoc HTTP ACK. Neu mat dien tai bat ky
  // diem nao sau day, boot sau se tat relay va ACK stopped tu NVS.
  pumpActiveBudgetBaseMs = pumpDailyRuntimeMs;
  pumpActiveReservedMs = requestedDurationMs;
  pumpDailyRuntimeMs += requestedDurationMs;
  pumpActiveCommandId = commandId;
  pumpMode = mode;
  pumpState = "authorizing";
  persistPumpDailyBudget();
  persistActivePumpCommand();

  // ACK accepted phai thanh cong truoc khi dong relay.
  if (!postPumpAck(commandId, "accepted", "validated")) {
    rememberProcessedPumpCommand(commandId, "failed");
    pumpLastError = "accepted_ack_unconfirmed";
    pumpDailyRuntimeMs = pumpActiveBudgetBaseMs;
    persistPumpDailyBudget();
    pumpActiveCommandId = "";
    pumpMode = "idle";
    pumpState = pumpControlEnabled ? "idle" : "disabled";
    sendOrQueueTerminalAck(commandId, "failed", pumpLastError, 0);
    clearPersistedActivePumpCommand();
    pumpStatusDirty = true;
    return;
  }
  rememberProcessedPumpCommand(commandId, "accepted");
  pumpState = "running";
  pumpLastError = "";
  portENTER_CRITICAL(&pumpStateMux);
  pumpRunStartedMs = millis();
  pumpScheduledDurationMs = requestedDurationMs;
  pumpDeadlinePending = false;
  portEXIT_CRITICAL(&pumpStateMux);

  if (pumpDeadlineTimer == nullptr ||
      esp_timer_start_once(pumpDeadlineTimer,
                           static_cast<uint64_t>(requestedDurationMs) * 1000ULL) !=
          ESP_OK) {
    pumpDailyRuntimeMs = pumpActiveBudgetBaseMs;
    persistPumpDailyBudget();
    pumpActiveCommandId = "";
    pumpMode = "idle";
    pumpState = "fault";
    pumpLastError = "deadline_timer_start_failed";
    rememberProcessedPumpCommand(commandId, "failed");
    sendOrQueueTerminalAck(commandId, "failed", pumpLastError, 0);
    clearPersistedActivePumpCommand();
    pumpStatusDirty = true;
    return;
  }

  bool relayActivated = false;
  portENTER_CRITICAL(&pumpStateMux);
  if (!pumpDeadlinePending) {
    pumpRelayOn = true;
    digitalWrite(PUMP_RELAY_PIN, HIGH);
    relayActivated = true;
  }
  portEXIT_CRITICAL(&pumpStateMux);
  if (!relayActivated) {
    finalizeActivePump("stopped", "deadline_elapsed_before_relay_on");
    return;
  }
  rememberProcessedPumpCommand(commandId, "running");
  pumpStatusDirty = true;
  if (!postPumpAck(commandId, "running", "relay_on")) {
    // Server co the da huy/expire command giua ACK accepted va running.
    // Trong moi loi HTTP/409, uu tien tat relay ngay.
    finalizeActivePump("stopped", "running_ack_rejected");
  }
}

void handleRemoteStopCommand(const String& commandId) {
  // Tat phan cung truoc moi HTTP ACK; STOP luon hop le va idempotent.
  const bool hadActivePump = pumpRelayOn || pumpActiveCommandId.length() > 0;
  stopPumpImmediately("remote_stop");
  if (!isProcessedPumpCommand(commandId)) {
    rememberProcessedPumpCommand(commandId, "accepted");
    postPumpAck(commandId, "accepted", "stop_applied");
  }
  rememberProcessedPumpCommand(commandId, "completed");
  postPumpAck(commandId, "completed",
              hadActivePump ? "pump_stopped" : "already_stopped", 0);
  pumpStatusDirty = true;
}

void processPumpCommandResponse(const String& response) {
  const int commandPosition = findJsonValue(response, "command");
  if (commandPosition < 0 ||
      response.substring(commandPosition, commandPosition + 4) == "null") {
    return;
  }

  String commandId;
  String action;
  String mode;
  String expiresAt;
  double durationNumber = 0.0;
  if (!readJsonString(response, "id", commandId) ||
      !readJsonString(response, "action", action) ||
      !readJsonString(response, "mode", mode) ||
      !readJsonNumber(response, "duration_ms", durationNumber) ||
      !readJsonString(response, "expires_at", expiresAt) ||
      commandId.length() == 0) {
    pumpLastError = "invalid_command_json";
    pumpStatusDirty = true;
    return;
  }

  action.toLowerCase();
  if (action == "stop") {
    handleRemoteStopCommand(commandId);
    return;
  }

  if (isProcessedPumpCommand(commandId)) {
    if (commandId == pumpActiveCommandId && pumpRelayOn) {
      postPumpAck(commandId, "running", "duplicate_command_ignored");
    } else {
      String previousStatus = processedPumpCommandStatus(commandId);
      if (previousStatus.length() == 0 || previousStatus == "accepted") {
        previousStatus = "failed";
      }
      postPumpAck(commandId, previousStatus.c_str(),
                  "duplicate_command_ignored");
    }
    return;
  }
  if (action != "run") {
    rejectPumpCommand(commandId, "invalid_action");
    return;
  }

  String expiryReason;
  if (pumpCommandExpired(expiresAt, expiryReason)) {
    rejectPumpCommand(commandId, expiryReason);
    return;
  }
  if (durationNumber <= 0.0 ||
      durationNumber > static_cast<double>(UINT32_MAX)) {
    rejectPumpCommand(commandId, "invalid_duration");
    return;
  }
  startPumpCommand(commandId, mode,
                   static_cast<uint32_t>(durationNumber + 0.5));
}

void pollPumpCommand() {
  if (AI_SERVER_URL[0] == '\0' || WiFi.status() != WL_CONNECTED) {
    return;
  }
  WiFiClient client;
  HTTPClient http;
  const String url = aiServerBaseUrl() +
                     "/api/v1/pump/commands/next?device_id=esp32";
  http.setConnectTimeout(1200);
  http.setTimeout(1800);
  if (!http.begin(client, url)) {
    pumpLastError = "pump_command_begin_failed";
    return;
  }
  const int responseCode = http.GET();
  if (responseCode >= 200 && responseCode < 300) {
    const String response = http.getString();
    http.end();
    processPumpCommandResponse(response);
    return;
  }
  pumpLastError = "pump_command_http_" + String(responseCode);
  pumpStatusDirty = true;
  http.end();
}

void initializePumpControl() {
  // LOW truoc OUTPUT de han che xung bat relay khi boot.
  digitalWrite(PUMP_RELAY_PIN, LOW);
  pinMode(PUMP_RELAY_PIN, OUTPUT);
  digitalWrite(PUMP_RELAY_PIN, LOW);
  pumpControlEnabled = false;
  pumpRelayOn = false;
  pumpState = "disabled";
  pumpMode = "idle";

  const esp_timer_create_args_t timerArguments = {
      .callback = &pumpDeadlineCallback,
      .arg = nullptr,
      .dispatch_method = ESP_TIMER_TASK,
      .name = "pump_deadline",
      .skip_unhandled_events = true};
  if (esp_timer_create(&timerArguments, &pumpDeadlineTimer) != ESP_OK) {
    pumpDeadlineTimer = nullptr;
    pumpLastError = "deadline_timer_create_failed";
    pumpState = "fault";
  }

  pumpPreferencesReady = pumpPreferences.begin("pump-ctrl", false);
  if (!pumpPreferencesReady) {
    pumpLastError = "pump_nvs_unavailable";
    pumpState = "fault";
  } else {
    pumpDailyDateKey = pumpPreferences.getInt("date", 0);
    pumpDailyRuntimeMs = pumpPreferences.getUInt("runtime", 0);
    if (pumpDailyRuntimeMs > PUMP_HARD_MAX_DAILY_MS) {
      pumpDailyRuntimeMs = PUMP_HARD_MAX_DAILY_MS;
    }

    pendingTerminalAckId = pumpPreferences.getString("ack_id", "");
    pendingTerminalAckStatus = pumpPreferences.getString("ack_status", "");
    pendingTerminalAckMessage = pumpPreferences.getString("ack_msg", "");
    pendingTerminalAckActualMs = pumpPreferences.getInt("ack_ms", -1);
    if (pendingTerminalAckId.length() == 0 ||
        pendingTerminalAckStatus.length() == 0) {
      clearPendingTerminalAck();
    }

    const String recoveredActiveId =
        pumpPreferences.getString("active_id", "");
    const uint32_t recoveredActiveMs =
        pumpPreferences.getUInt("active_ms", 0);
    if (recoveredActiveId.length() > 0) {
      // GPIO da LOW. Tao terminal ACK neu reset/mat dien xay ra khi command RUN
      // dang authorizing/running. Neu ACK terminal cu da co thi giu ACK cu.
      if (pendingTerminalAckId.length() == 0) {
        pendingTerminalAckId = recoveredActiveId;
        pendingTerminalAckStatus = "stopped";
        pendingTerminalAckMessage = "recovered_after_reset_relay_forced_off";
        pendingTerminalAckActualMs =
            static_cast<int32_t>(recoveredActiveMs);
        persistPendingTerminalAck();
      }
      rememberProcessedPumpCommand(recoveredActiveId, "stopped");
      clearPersistedActivePumpCommand();
      pumpLastError = "active_command_recovered_after_reset";
      pumpStatusDirty = true;
    }
  }
  syncPumpDailyBudget();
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
  json += F("\",\"pump\":");
  json += pumpTelemetryJson(true);
  json += '}';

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
  json += F("},\"pump\":");
  json += pumpTelemetryJson(true);
  json += '}';

  addApiHeaders();
  server.send(200, "application/json; charset=utf-8", json);
}

void handleApiPumpStatus() {
  addApiHeaders();
  server.send(200, "application/json; charset=utf-8",
              pumpTelemetryJson(true));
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
  server.on("/api/pump/status", HTTP_GET, handleApiPumpStatus);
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
  Serial.println("PUMP RELAY : GPIO26 (HIGH=ON, LOW=OFF)");
  Serial.print("RAW_DRY    : ");
  Serial.println(SOIL_RAW_DRY, 2);
  Serial.print("RAW_WET    : ");
  Serial.println(SOIL_RAW_WET, 2);
  Serial.println("Chu ky cap nhat: 2 giay");
  Serial.println("Pump boot  : DISABLED; cho cau hinh tu AI Server");
  Serial.println("Pump caps  : 30 giay/lan, 60 giay/ngay");
  Serial.println("========================================");
}

void setup() {
  Serial.begin(115200);
  initializePumpControl();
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
  lastPumpConfigTime = millis() - PUMP_CONFIG_INTERVAL_MS;
  lastPumpCommandPollTime = millis() - PUMP_COMMAND_POLL_INTERVAL_MS;
  lastPumpStatusTime = millis() - PUMP_STATUS_INTERVAL_MS;
  previousWifiStatus = WiFi.status();
}

void loop() {
  finalizePumpDeadlineIfNeeded();
  server.handleClient();
  maintainWiFi();
  syncPumpDailyBudget();

  const unsigned long currentTime = millis();
  if (currentTime - lastPumpConfigTime >= PUMP_CONFIG_INTERVAL_MS) {
    lastPumpConfigTime = currentTime;
    fetchPumpConfiguration();
  } else if (pendingTerminalAckId.length() > 0 &&
             currentTime - lastPumpTerminalAckRetryTime >=
                 PUMP_TERMINAL_ACK_RETRY_INTERVAL_MS) {
    lastPumpTerminalAckRetryTime = currentTime;
    retryPendingTerminalAck();
  } else if (currentTime - lastPumpCommandPollTime >=
             PUMP_COMMAND_POLL_INTERVAL_MS) {
    lastPumpCommandPollTime = currentTime;
    pollPumpCommand();
  } else if (pumpStatusDirty ||
             currentTime - lastPumpStatusTime >= PUMP_STATUS_INTERVAL_MS) {
    lastPumpStatusTime = currentTime;
    pumpStatusDirty = false;
    postPumpStatus();
  }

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
