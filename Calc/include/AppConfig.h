#pragma once
#include <Arduino.h>

namespace App {

    static constexpr const char* FIRMWARE_NAME = "Cardputer ADV Calc";
    static constexpr const char* FIRMWARE_VER  = "1.0.0";

    static constexpr const char* CONFIG_PATH     = "/config.txt";
    static constexpr const char* HISTORY_PATH    = "/history.json";
    static constexpr const char* WIFI_DB_PATH    = "/wifi_saved.json";
    static constexpr const char* GRAPH_CACHE_DIR = "/graphs";
    static constexpr const char* LAST_GIF_PATH   = "/graphs/last.gif";
    static constexpr const char* LAST_RAW_PATH   = "/graphs/last.raw";

    static constexpr int SCREEN_W = 240;
    static constexpr int SCREEN_H = 135;

    // Result-page pod image. The screen is only 240px wide, but asking
    // Wolfram to *render* at 240px (what this used to do) squeezes every
    // pod's text down to fit that width at the source — that's what made
    // it unreadable, not just the on-device display. Ask for a somewhat
    // wider, more legible image instead and let the user pan across it
    // (fn+, / fn+/ for left/right). Kept well short of IMG_MAX_W: a much
    // wider render is a much bigger/slower GIF, and on this board's
    // Wi-Fi that occasionally arrives truncated — see the decode-failure
    // fallback in WolframClient.cpp, which always has 240px to fall back
    // on if this size fails.
    static constexpr int IMG_REQUEST_W = 320;
    static constexpr int IMG_MAX_W     = 480; // hard cap for the raw/stored buffer width

    static constexpr int SD_SCK  = 40;
    static constexpr int SD_MISO = 39;
    static constexpr int SD_MOSI = 14;
    static constexpr int SD_CS   = 12;

    static constexpr uint32_t SD_SPI_HZ = 25000000;

    static constexpr int STATUS_H = 16;
    static constexpr int INPUT_PAD = 4;

    static constexpr size_t MAX_GIF_BYTES = 300 * 1024;
    static constexpr int    MAX_GIF_H     = 4000;

    // Ceiling for the *SD-streamed* GIF download (WolframClient's
    // httpGetToFile), as opposed to MAX_GIF_BYTES above which bounds the
    // in-RAM fallback buffer. This path writes straight to the SD card in
    // small 512B chunks, so — unlike the RAM buffer — the real limit is SD
    // card space (plentiful) and download time, not device memory. It was
    // previously reusing MAX_GIF_BYTES's 300KB, which is comfortably big
    // enough for a typical pods GIF but too small for a busy multi-pod
    // result (e.g. a 3D surface plot combined with a contour plot and
    // step-by-step pods) — those gradient-heavy images compress far worse
    // than flat line-art plots and can exceed 300KB even at a modest
    // render width. Silently truncating one of those produced a corrupt
    // GIF that failed to decode ("Image decode failed") even though the
    // request itself succeeded. Raised well past what any realistic
    // Simple API result should need.
    static constexpr size_t MAX_GIF_BYTES_SD = 3 * 1024 * 1024;

    // Cardputer ADV (Stamp-S3A / ESP32-S3FN8) has no PSRAM at all — only
    // ~320KB of internal SRAM shared with Wi-Fi/BT, the UI sprite (~65KB),
    // and the rest of the app. These budgets keep the Wolfram GIF
    // download + RGB565 decode buffers small enough to actually fit,
    // rather than relying on the PSRAM-sized defaults above and always
    // falling through to the reduced retry.
    static constexpr size_t MAX_GIF_BYTES_NOPSRAM = 96 * 1024;
    static constexpr int    MAX_GIF_H_NOPSRAM     = 220;

    static constexpr int    HISTORY_MAX   = 24;
    static constexpr size_t QUERY_MAX     = 700;

    static constexpr int THEME_COUNT = 4;
    enum class Theme : uint8_t { Light = 0, Dark, Classic, Slate };

    enum class Screen : uint8_t {
        Boot,
        Home,
        Solving,
        Result,
        Settings,
        SettingsWifi,
        SettingsSound,
        SettingsTheme,
        SettingsHistory,
        SettingsAbout,
        Instructions,
        Onboarding,
        WifiPassword,
        ApiKeyEdit,
        Error
    };

    struct Defaults {
        static constexpr Theme   theme            = Theme::Slate;
        static constexpr uint8_t soundVolume      = 70;
        static constexpr bool    keyClicksEnabled = true;
        static constexpr bool    solveChimeEnabled = true;
        static constexpr uint8_t brightness       = 80;
        static constexpr uint16_t autoDimSeconds  = 30;
        static constexpr uint16_t sleepSeconds    = 180;
        static constexpr uint8_t animationSpeed   = 2;
    };

} // namespace App
