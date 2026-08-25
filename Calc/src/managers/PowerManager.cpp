#include "managers/PowerManager.h"
#include <M5Cardputer.h>

void PowerManager::begin(ConfigManager* cfg) {
    cfg_ = cfg;
    lastActive_ = millis();
    dimmed_ = false;
    sleeping_ = false;
}

void PowerManager::poke() {
    lastActive_ = millis();
    if (dimmed_ || sleeping_) {
        uint8_t b = cfg_ ? cfg_->get().brightness : 80;
        M5Cardputer.Display.setBrightness(b);
        dimmed_ = false;
        sleeping_ = false;
    }
}

void PowerManager::loop() {
    if (!cfg_) return;
    uint32_t idle = (millis() - lastActive_) / 1000;
    uint16_t dimS = cfg_->get().autoDimSeconds;
    uint16_t slpS = cfg_->get().sleepSeconds;

    if (!dimmed_ && dimS > 0 && idle >= dimS) {
        M5Cardputer.Display.setBrightness(8);
        dimmed_ = true;
    }
    if (!sleeping_ && slpS > 0 && idle >= slpS) {
        M5Cardputer.Display.setBrightness(0);
        sleeping_ = true;
    }
}
