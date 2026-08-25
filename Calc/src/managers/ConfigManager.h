#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "AppConfig.h"

class ConfigManager {
public:
    struct Data {
        String     wolframApiKey    = "";
        App::Theme theme            = App::Defaults::theme;
        uint8_t    soundVolume      = App::Defaults::soundVolume;
        bool       keyClicksEnabled = App::Defaults::keyClicksEnabled;
        bool       solveChimeEnabled = App::Defaults::solveChimeEnabled;
        uint8_t    brightness       = App::Defaults::brightness;
        uint16_t   autoDimSeconds   = App::Defaults::autoDimSeconds;
        uint16_t   sleepSeconds     = App::Defaults::sleepSeconds;
        uint8_t    animationSpeed   = App::Defaults::animationSpeed;
        bool       naturalInputMode = false;
        // False until the first-boot tutorial has been finished (or
        // skipped) once. Re-run any time from Settings > How to Use,
        // which doesn't touch this flag -- it only gets set the first
        // time, so a manual replay never re-triggers itself on next boot.
        bool       onboardingDone  = false;
    };

    bool begin();
    const Data& get() const { return data_; }
    bool sdAvailable() const { return sdAvailable_; }

    void setWolframApiKey(const String& key);
    void setTheme(App::Theme t);
    void setSoundVolume(uint8_t v);
    void setKeyClicksEnabled(bool en);
    void setSolveChimeEnabled(bool en);
    void setBrightness(uint8_t v);
    void setAutoDimSeconds(uint16_t s);
    void setSleepSeconds(uint16_t s);
    void setAnimationSpeed(uint8_t v);
    void setNaturalInputMode(bool en);
    void setOnboardingDone(bool en);

    bool hasApiKey() const { return data_.wolframApiKey.length() > 0; }

private:
    Data data_;
    bool sdAvailable_ = false;

    bool loadFromDisk();
    void resetToDefaults();
    bool writeToDisk() const;
};
