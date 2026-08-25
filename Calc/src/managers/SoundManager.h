#pragma once
#include <Arduino.h>
#include "managers/ConfigManager.h"

class SoundManager {
public:
    void begin(ConfigManager* cfg);
    void applyVolume();
    void keyClick();
    void navTick();
    void solveChime();
    void errorBlip();

private:
    ConfigManager* cfg_ = nullptr;
    uint32_t lastClickMs_ = 0;
};
