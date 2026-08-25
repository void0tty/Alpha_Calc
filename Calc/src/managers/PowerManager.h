#pragma once
#include <Arduino.h>
#include "managers/ConfigManager.h"

class PowerManager {
public:
    void begin(ConfigManager* cfg);
    void poke();
    void loop();
    bool dimmed() const { return dimmed_; }

private:
    ConfigManager* cfg_ = nullptr;
    uint32_t lastActive_ = 0;
    bool dimmed_ = false;
    bool sleeping_ = false;
};
