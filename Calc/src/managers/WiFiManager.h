#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <vector>

struct SavedNetwork {
    String ssid;
    String password;
};

enum class WiFiStatus : uint8_t {
    Disconnected,
    Scanning,
    Connecting,
    Connected,
    Failed
};

class WifiMgr {
public:
    void begin();
    void loop();
    void pauseReconnect(bool pause) { paused_ = pause; }

    std::vector<String> scan();
    bool connect(const String& ssid, const String& password, uint32_t timeoutMs = 15000);
    void disconnect();
    void forget(const String& ssid);
    void resetAll();

    WiFiStatus status() const { return status_; }
    String currentSSID() const;
    int8_t rssi() const;
    const std::vector<SavedNetwork>& savedNetworks() const { return saved_; }

private:
    std::vector<SavedNetwork> saved_;
    WiFiStatus status_ = WiFiStatus::Disconnected;
    uint32_t lastReconnectAttempt_ = 0;
    bool paused_ = false;
    static constexpr uint32_t RECONNECT_INTERVAL_MS = 12000;

    bool loadSaved();
    bool persistSaved() const;
    void addOrUpdateSaved(const String& ssid, const String& password);
};
