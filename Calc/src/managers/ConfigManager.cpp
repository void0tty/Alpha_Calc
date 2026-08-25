#include "managers/ConfigManager.h"
#include <SD.h>

bool ConfigManager::begin() {
    sdAvailable_ = SD.cardType() != CARD_NONE;
    if (!sdAvailable_) {
        resetToDefaults();
        return false;
    }

    if (!SD.exists(App::GRAPH_CACHE_DIR)) {
        SD.mkdir(App::GRAPH_CACHE_DIR);
    }

    if (!loadFromDisk()) {
        resetToDefaults();
        writeToDisk();
        return true; // regenerated, still usable
    }
    return true;
}

void ConfigManager::resetToDefaults() { data_ = Data{}; }

bool ConfigManager::loadFromDisk() {
    if (!SD.exists(App::CONFIG_PATH)) return false;
    File f = SD.open(App::CONFIG_PATH, FILE_READ);
    if (!f) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;

    data_.wolframApiKey     = doc["wolframApiKey"]     | data_.wolframApiKey;
    data_.theme             = static_cast<App::Theme>(doc["theme"] | static_cast<int>(data_.theme));
    data_.soundVolume       = doc["soundVolume"]       | data_.soundVolume;
    data_.keyClicksEnabled  = doc["keyClicksEnabled"]  | data_.keyClicksEnabled;
    data_.solveChimeEnabled = doc["solveChimeEnabled"] | data_.solveChimeEnabled;
    data_.brightness        = doc["brightness"]        | data_.brightness;
    data_.autoDimSeconds    = doc["autoDimSeconds"]    | data_.autoDimSeconds;
    data_.sleepSeconds      = doc["sleepSeconds"]      | data_.sleepSeconds;
    data_.animationSpeed    = doc["animationSpeed"]    | data_.animationSpeed;
    data_.naturalInputMode  = doc["naturalInputMode"]  | data_.naturalInputMode;
    data_.onboardingDone    = doc["onboardingDone"]    | data_.onboardingDone;
    return true;
}

bool ConfigManager::writeToDisk() const {
    if (!sdAvailable_) return false;

    JsonDocument doc;
    doc["wolframApiKey"]     = data_.wolframApiKey;
    doc["theme"]             = static_cast<int>(data_.theme);
    doc["soundVolume"]       = data_.soundVolume;
    doc["keyClicksEnabled"]  = data_.keyClicksEnabled;
    doc["solveChimeEnabled"] = data_.solveChimeEnabled;
    doc["brightness"]        = data_.brightness;
    doc["autoDimSeconds"]    = data_.autoDimSeconds;
    doc["sleepSeconds"]      = data_.sleepSeconds;
    doc["animationSpeed"]    = data_.animationSpeed;
    doc["naturalInputMode"]  = data_.naturalInputMode;
    doc["onboardingDone"]    = data_.onboardingDone;

    const char* tmpPath = "/config.tmp";
    if (SD.exists(tmpPath)) SD.remove(tmpPath);
    File f = SD.open(tmpPath, FILE_WRITE);
    if (!f) return false;
    bool ok = serializeJsonPretty(doc, f) > 0;
    f.close();
    if (!ok) return false;
    if (SD.exists(App::CONFIG_PATH)) SD.remove(App::CONFIG_PATH);
    return SD.rename(tmpPath, App::CONFIG_PATH);
}

void ConfigManager::setWolframApiKey(const String& key) { data_.wolframApiKey = key; writeToDisk(); }
void ConfigManager::setTheme(App::Theme t) { data_.theme = t; writeToDisk(); }
void ConfigManager::setSoundVolume(uint8_t v) { data_.soundVolume = v; writeToDisk(); }
void ConfigManager::setKeyClicksEnabled(bool en) { data_.keyClicksEnabled = en; writeToDisk(); }
void ConfigManager::setSolveChimeEnabled(bool en) { data_.solveChimeEnabled = en; writeToDisk(); }
void ConfigManager::setBrightness(uint8_t v) { data_.brightness = v; writeToDisk(); }
void ConfigManager::setAutoDimSeconds(uint16_t s) { data_.autoDimSeconds = s; writeToDisk(); }
void ConfigManager::setSleepSeconds(uint16_t s) { data_.sleepSeconds = s; writeToDisk(); }
void ConfigManager::setAnimationSpeed(uint8_t v) { data_.animationSpeed = v; writeToDisk(); }
void ConfigManager::setNaturalInputMode(bool en) { data_.naturalInputMode = en; writeToDisk(); }
void ConfigManager::setOnboardingDone(bool en) { data_.onboardingDone = en; writeToDisk(); }
