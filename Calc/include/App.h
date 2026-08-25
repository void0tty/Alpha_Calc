#pragma once
#include <M5Cardputer.h>
#include "AppConfig.h"
#include "Theme.h"
#include "ExprEditor.h"
#include "WolframClient.h"
#include "managers/ConfigManager.h"
#include "managers/WiFiManager.h"
#include "managers/SoundManager.h"
#include "managers/HistoryManager.h"
#include "managers/PowerManager.h"

struct AppRuntime {
    ConfigManager   config;
    WifiMgr         wifi;
    SoundManager    sound;
    HistoryManager  history;
    PowerManager    power;
    ExprEditor      editor;
    M5Canvas*       gfx = nullptr;
    Palette         pal{};
    App::Screen     screen = App::Screen::Boot;

    bool sdOk = false;
    bool psramOk = false;
    bool dirty = true;
    int  scrollX = 0;
    int  scrollY = 0;
    int  listIndex = 0;
    int  listCount = 0;
    int  imgTotalH = 0;
    int  imgTotalW = 0;
    float imgZoom = 1.0f;   // result-image zoom; "-" zooms out, "=" zooms in

    std::vector<String> wifiScan;
    String pendingSsid;
    String textBuf;
    bool   textSecret = false;
    String toast;
    uint32_t toastUntil = 0;

    bool wantPlot = false;

    // Natural-language input: a second Home-screen mode that types into a
    // plain text buffer instead of the textbook expression tree, so any
    // free-form question/expression (any variable name, multiple
    // equations separated by commas/semicolons, plain English like
    // "solve x^2+3x=5 for x") goes straight to Wolfram|Alpha's own parser
    // to interpret, rather than being limited to what the structured
    // editor's templates can build. Toggled with fn+N; the textbook editor
    // above is untouched and still the default.
    bool   naturalMode = false;
    String naturalBuf;
    int    naturalCol = 0;

    // Sticky (tap-to-arm) Fn/Shift for the two typing screens (Home's
    // textbook editor and natural-language input). Tapping Fn or Shift
    // alone (nothing else pressed at the same time) arms it for exactly
    // the next keystroke, shown as a small "FN"/"SH" badge in the status
    // bar, and it auto-clears once that next key is used -- like a real
    // calculator's SHIFT key, not a held modifier. Navigation (Fn+arrows)
    // is deliberately untouched by this and keeps the old hold-to-use
    // behavior with no locking, since sticky-locking a key someone is
    // about to hold to move a cursor would fight the person's hand.
    bool fnSticky = false;
    bool shiftSticky = false;

    // First-boot tutorial (or a manual replay from Settings > How to Use).
    int onboardStep = 0;
};

extern AppRuntime app;

void appSetup();
void appLoop();
void appShowToast(const String& msg, uint32_t ms = 900);
void appApplyTheme();
