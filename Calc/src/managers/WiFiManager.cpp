#include "managers/WiFiManager.h"
#include "AppConfig.h"
#include <SD.h>
#include <ArduinoJson.h>
#include <algorithm>

void WifiMgr::begin() {
    WiFi.mode(WIFI_STA);
    loadSaved();
    if (!saved_.empty()) {
        status_ = WiFiStatus::Connecting;
        connect(saved_[0].ssid, saved_[0].password, 8000);
    }
}

void WifiMgr::loop() {
    if (paused_) return;

    if (status_ == WiFiStatus::Connected && WiFi.status() != WL_CONNECTED) {
        status_ = WiFiStatus::Disconnected;
    }

    if (status_ != WiFiStatus::Connected && !saved_.empty()) {
        uint32_t now = millis();
        if (now - lastReconnectAttempt_ >= RECONNECT_INTERVAL_MS) {
            lastReconnectAttempt_ = now;
            for (const auto& net : saved_) {
                if (connect(net.ssid, net.password, 5000)) break;
            }
        }
    }
}

std::vector<String> WifiMgr::scan() {
    status_ = WiFiStatus::Scanning;
    int n = WiFi.scanNetworks();
    std::vector<std::pair<String, int32_t>> results;
    results.reserve(n > 0 ? n : 0);
    for (int i = 0; i < n; i++) {
        results.push_back({WiFi.SSID(i), WiFi.RSSI(i)});
    }
    WiFi.scanDelete();
    std::sort(results.begin(), results.end(),
              [](const std::pair<String, int32_t>& a, const std::pair<String, int32_t>& b) {
                  return a.second > b.second;
              });
    std::vector<String> ssids;
    ssids.reserve(results.size());
    for (auto& r : results) ssids.push_back(r.first);
    status_ = (WiFi.status() == WL_CONNECTED) ? WiFiStatus::Connected
                                              : WiFiStatus::Disconnected;
    return ssids;
}

bool WifiMgr::connect(const String& ssid, const String& password, uint32_t timeoutMs) {
    status_ = WiFiStatus::Connecting;
    WiFi.begin(ssid.c_str(), password.c_str());
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
        delay(80);
    }
    if (WiFi.status() == WL_CONNECTED) {
        status_ = WiFiStatus::Connected;
        addOrUpdateSaved(ssid, password);
        return true;
    }
    status_ = WiFiStatus::Failed;
    return false;
}

void WifiMgr::disconnect() {
    WiFi.disconnect(true);
    status_ = WiFiStatus::Disconnected;
}

String WifiMgr::currentSSID() const {
    return (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : String("");
}

int8_t WifiMgr::rssi() const {
    return (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
}

void WifiMgr::forget(const String& ssid) {
    saved_.erase(std::remove_if(saved_.begin(), saved_.end(),
                                [&](const SavedNetwork& n) { return n.ssid == ssid; }),
                 saved_.end());
    persistSaved();
}

void WifiMgr::resetAll() {
    saved_.clear();
    persistSaved();
    disconnect();
}

bool WifiMgr::loadSaved() {
    if (!SD.exists(App::WIFI_DB_PATH)) return false;
    File f = SD.open(App::WIFI_DB_PATH, FILE_READ);
    if (!f) return false;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;
    saved_.clear();
    for (JsonObject net : doc["networks"].as<JsonArray>()) {
        saved_.push_back({net["ssid"].as<String>(), net["password"].as<String>()});
    }
    return true;
}

bool WifiMgr::persistSaved() const {
    JsonDocument doc;
    JsonArray arr = doc["networks"].to<JsonArray>();
    for (const auto& n : saved_) {
        JsonObject o = arr.add<JsonObject>();
        o["ssid"] = n.ssid;
        o["password"] = n.password;
    }
    if (SD.exists(App::WIFI_DB_PATH)) SD.remove(App::WIFI_DB_PATH);
    File f = SD.open(App::WIFI_DB_PATH, FILE_WRITE);
    if (!f) return false;
    bool ok = serializeJson(doc, f) > 0;
    f.close();
    return ok;
}

void WifiMgr::addOrUpdateSaved(const String& ssid, const String& password) {
    for (auto& n : saved_) {
        if (n.ssid == ssid) {
            if (n.password != password) {
                n.password = password;
                persistSaved();
            }
            return;
        }
    }
    saved_.push_back({ssid, password});
    persistSaved();
}
