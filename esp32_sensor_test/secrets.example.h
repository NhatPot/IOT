#pragma once

// Sao chep file nay thanh secrets.h va dien thong tin Wi-Fi cua ban.
constexpr char WIFI_SSID[] = "YOUR_WIFI_SSID";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
// AI Server tren cung mang LAN; de trong neu chi muon dung ESP32 doc lap.
constexpr char AI_SERVER_URL[] = "http://192.168.31.115:8000";
constexpr char AI_SERVER_API_KEY[] = "";

constexpr char FALLBACK_AP_SSID[] = "ESP32-Irrigation";
constexpr char FALLBACK_AP_PASSWORD[] = "CHANGE_ME_8_CHARS_MIN";
