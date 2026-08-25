#include "managers/SoundManager.h"
#include <M5Cardputer.h>

void SoundManager::begin(ConfigManager* cfg) {
    cfg_ = cfg;
    M5Cardputer.Speaker.begin();
    applyVolume();
}

void SoundManager::applyVolume() {
    if (!cfg_) return;
    uint8_t v = cfg_->get().soundVolume;
    M5Cardputer.Speaker.setVolume((uint8_t)((v * 255) / 100));
}

void SoundManager::keyClick() {
    if (!cfg_ || !cfg_->get().keyClicksEnabled || cfg_->get().soundVolume == 0) return;
    uint32_t now = millis();
    if (now - lastClickMs_ < 25) return;
    lastClickMs_ = now;
    M5Cardputer.Speaker.tone(1650, 18);
}

void SoundManager::navTick() {
    if (!cfg_ || !cfg_->get().keyClicksEnabled || cfg_->get().soundVolume == 0) return;
    M5Cardputer.Speaker.tone(980, 16);
}

void SoundManager::solveChime() {
    if (!cfg_ || !cfg_->get().solveChimeEnabled || cfg_->get().soundVolume == 0) return;
    M5Cardputer.Speaker.tone(880, 70);
    delay(70);
    M5Cardputer.Speaker.tone(1175, 90);
}

void SoundManager::errorBlip() {
    if (!cfg_ || cfg_->get().soundVolume == 0) return;
    M5Cardputer.Speaker.tone(220, 120);
}
