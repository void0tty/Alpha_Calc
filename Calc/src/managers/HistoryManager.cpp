#include "managers/HistoryManager.h"
#include "AppConfig.h"
#include <SD.h>
#include <ArduinoJson.h>

bool HistoryManager::begin() {
    items_.clear();
    load();
    return true;
}

void HistoryManager::add(const String& query, const String& answer) {
    items_.insert(items_.begin(), {query, answer});
    if ((int)items_.size() > App::HISTORY_MAX) items_.pop_back();
    save();
}

void HistoryManager::clear() {
    items_.clear();
    save();
}

bool HistoryManager::load() {
    if (!SD.exists(App::HISTORY_PATH)) return false;
    File f = SD.open(App::HISTORY_PATH, FILE_READ);
    if (!f) return false;
    JsonDocument doc;
    auto err = deserializeJson(doc, f);
    f.close();
    if (err) return false;
    items_.clear();
    for (JsonObject o : doc["items"].as<JsonArray>()) {
        items_.push_back({o["q"].as<String>(), o["a"].as<String>()});
    }
    return true;
}

bool HistoryManager::save() const {
    JsonDocument doc;
    JsonArray arr = doc["items"].to<JsonArray>();
    for (const auto& it : items_) {
        JsonObject o = arr.add<JsonObject>();
        o["q"] = it.query;
        o["a"] = it.answer;
    }
    if (SD.exists(App::HISTORY_PATH)) SD.remove(App::HISTORY_PATH);
    File f = SD.open(App::HISTORY_PATH, FILE_WRITE);
    if (!f) return false;
    bool ok = serializeJson(doc, f) > 0;
    f.close();
    return ok;
}
