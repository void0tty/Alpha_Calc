#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include "App.h"
#include "ExprRender.h"
#include "GifView.h"

AppRuntime app;

static SolveResult gSolve;
static volatile bool gBusy = false;
static volatile bool gDone = false;
static char gQuery[App::QUERY_MAX];
static bool gPlot = false;
static WolframClient gWolf;

// Menus/lists use text-size 1 (6x8) with generous row spacing; headings,
// the "Computing..." screen and the expression editor itself use size 2,
// so the whole UI reads clearly on the 1.14" panel without feeling cramped.
static constexpr int UI_ROW = 20;

// The root Settings list and the Theme picker are the screens people read
// most often, so they get text-size 2 (12x16) instead of size 1 -- twice
// the glyph size of every other list, with a taller row to match. Every
// label in SETTINGS_ITEMS/the theme names is short enough to fit the
// 240px panel at this size, so no truncation is needed here.
static constexpr int UI_ROW2 = 24;

static const char* SETTINGS_ITEMS[] = {
    "Theme",
    "Sound",
    "Brightness",
    "Auto-dim",
    "Sleep",
    "Wi-Fi",
    "Wolfram API key",
    "History",
    "Instructions",
    "How to Use",
    "About",
    "Restart device"
};
static constexpr int SETTINGS_N = 12;

static const char* INSTR[] = {
    "TEXTBOOK INPUT",
    "Letters/digits type in.",
    "/ fraction   ^ power",
    "( group   TAB next hole",
    "= < >  equations/",
    "  inequalities",
    ", or ;  multiple eqns",
    "! factorial  % percent",
    "fn+, fn+' fn+; fn+.",
    "  = left/right/up/down",
    "",
    "FN TEMPLATES",
    "fn+Q sqrt   fn+R n-root",
    "fn+F fraction",
    "fn+S/C/T sin cos tan",
    "fn+L ln   fn+G log",
    "fn+A abs  fn+D d/dx",
    "fn+I integral",
    "fn+O definite integral",
    "fn+P pi   fn+E e",
    "fn+8 infinity",
    "",
    "NATURAL INPUT",
    "fn+N toggles plain-text",
    "mode: type any math or a",
    "question, any variable",
    "names, multiple equations",
    "separated by , or ; --",
    "Wolfram's own parser reads",
    "it, no templates needed.",
    "",
    "SOLVE",
    "Enter  send to Wolfram",
    "fn+Enter  plot expression",
    "` (backtick)  settings",
    "DEL backspace fn+DEL clear",
    "",
    "RESULTS",
    "Full result page: steps,",
    "answer and graph in one.",
    "Hold ; , . /  (no fn)",
    "  to scroll/pan smoothly",
    "- zoom out, = zoom in",
    "",
    "Free AppID at",
    "developer.wolframalpha.com"
};
static constexpr int INSTR_N = 46;

// First-boot tutorial content. Each step is one screen's worth of text
// (title + up to 7 short lines) so nothing needs its own scrolling on top
// of the [ / ] step-to-step navigation. Kept in plain, beginner-friendly
// language on purpose -- this is the very first thing a new owner sees.
struct OnboardStep {
    const char* title;
    const char* lines[7];
};
static const OnboardStep ONBOARD_STEPS[] = {
    { "WELCOME", {
        "This is a scientific calculator",
        "that solves equations using",
        "Wolfram|Alpha over Wi-Fi.",
        "",
        "Quick tour: press ] to move to",
        "the next step, [ to go back, or",
        "Enter (Go) any time to skip it."
    }},
    { "TEXTBOOK INPUT", {
        "Type math the way you'd write",
        "it: 2+3*x^2",
        "",
        "^ power    / fraction",
        "( group terms",
        "TAB jumps to the next blank slot",
        "in a template, e.g. a fraction"
    }},
    { "FN SHORTCUTS", {
        "Hold Fn + a letter for a",
        "ready-made template:",
        "fn+S/C/T = sin/cos/tan",
        "fn+Q = sqrt   fn+F = fraction",
        "fn+I = integral  fn+D = d/dx",
        "Full list any time in Settings",
        "under Instructions.",
    }},
    { "STICKY FN & SHIFT", {
        "Tap Fn or Shift ONCE (don't hold)",
        "and it arms for just your next",
        "keystroke -- a small FN/SH badge",
        "shows top-right while armed.",
        "Tap it again to cancel instead.",
        "Arrows still just need Fn held",
        "down, the old way -- no locking.",
    }},
    { "NAVIGATION", {
        "Hold fn + ; , . / to move the",
        "cursor up/left/down/right.",
        "",
        "Keep holding to glide all the",
        "way through an expression, just",
        "like a real calculator's arrow",
        "keys -- no need to tap repeatedly."
    }},
    { "NATURAL vs TEXTBOOK", {
        "fn+N switches input mode.",
        "",
        "Textbook: guided templates built",
        "step by step (what you just saw).",
        "Natural: type anything freely --",
        "any variable name, plain-English",
        "questions, or several equations"
    }},
    { "SOLVE & RESULTS", {
        "Enter        solve",
        "fn+Enter     solve and plot",
        "",
        "The result page shows the steps,",
        "the answer, and a graph together.",
        "Hold ; , . / (no fn needed there)",
        "to pan and zoom around it."
    }},
    { "SETTINGS", {
        "Press ` (backtick) any time to",
        "open Settings -- theme, sound,",
        "Wi-Fi, and your Wolfram API key",
        "all live there.",
        "",
        "Replay this tour any time from",
        "Settings > How to Use."
    }},
    { "YOU'RE READY", {
        "That's everything to get",
        "started.",
        "",
        "Press Go to start calculating!"
    }},
};
static constexpr int ONBOARD_N = sizeof(ONBOARD_STEPS) / sizeof(ONBOARD_STEPS[0]);

// Set the instant Settings > How to Use switches app.screen to Onboarding
// (see handleSettingsKeys' case 9 below). The Enter keypress that triggered
// that switch is still physically held down in this exact same frame, and
// handleOnboardingContinuous() re-reads the keyboard fresh every frame with
// its own independent press-edge detector -- so without this flag, that
// still-down Enter is immediately seen there as "a tap on the tutorial
// screen" and instantly finishes the tour (jumping straight back to Home)
// before a single frame of it ever gets drawn. That's why opening "How to
// Use" appeared to do nothing at all. Consumed the first time
// handleOnboardingContinuous runs after being set.
static bool sOnboardSuppressNextEnter = false;

struct ArrowFlags { bool up = false, down = false, left = false, right = false; };

static void render(); // forward declaration; defined further down, used by
                       // the "Restart device" action to force one last
                       // draw (with the toast) before esp_restart().

// Physical legend on the Cardputer keyboard prints arrows on the ; , . /
// keys, active while fn is held: fn+; UP, fn+, LEFT, fn+. DOWN, fn+/ RIGHT.
// Everything in this firmware routes navigation through this one helper so
// the mapping only has to be right in one place.
//
// requireFn controls whether fn actually has to be held for these to
// count as arrows. It stays true on the two typing screens (textbook and
// natural-language input) because ; , . / are real characters there and
// fn is what tells "type a slash" apart from "move right". Everywhere
// else in the UI -- Settings and its sub-screens, and the Result page --
// nothing on screen ever consumes a literal "/", so requiring fn first
// just adds an extra key to hold for no reason; those call sites pass
// requireFn=false so bare ; , . / already scroll/navigate.
static ArrowFlags getArrows(const Keyboard_Class::KeysState& st, bool requireFn = true) {
    ArrowFlags a;
    if (requireFn && !st.fn) return a;
    for (auto c : st.word) {
        if (c == ';') a.up = true;
        else if (c == ',') a.left = true;
        else if (c == '.') a.down = true;
        else if (c == '/') a.right = true;
    }
    return a;
}

static void applyListNav(const ArrowFlags& ar, int& index, int count) {
    if (count <= 0) return;
    if (ar.up && index > 0) index--;
    if (ar.down && index < count - 1) index++;
}

// Detects a plain tap of Fn or Shift (pressed and released with nothing
// else held at the same time) and arms the corresponding sticky flag for
// exactly one keystroke, tap-to-arm/tap-again-to-cancel -- like a real
// calculator's SHIFT key. A key held together with Fn/Shift (a normal
// combo) never arms anything; only a clean, isolated tap does. Called
// once per appLoop() iteration, independent of handleKeys()'s isChange()
// gate, since a bare modifier press produces an empty word/del/enter/tab
// and would otherwise never be seen at all.
//
// NOTE: this assumes Keyboard_Class::KeysState exposes a `.shift` bool
// the same way it already exposes `.fn` everywhere else in this file. If
// that field has a different name on this board, the compiler error here
// will point exactly at the two lines below that reference st.shift.
static void updateStickyModifiers() {
    auto st = M5Cardputer.Keyboard.keysState();
    bool nothingElse = st.word.empty() && !st.del && !st.enter && !st.tab;

    // A modifier held together with something else (fn+arrow navigation,
    // fn+letter shortcuts, holding shift while typing) must never arm the
    // sticky toggle, no matter how briefly the modifier ends up "alone"
    // again before it's finally released -- e.g. releasing the arrow key
    // a beat before releasing fn itself used to leave a short window where
    // fn looked like a fresh, isolated tap, arming the toggle and locking
    // fn right back on the moment it was released. fnCombinedThisHold (and
    // its shift counterpart) remembers that this hold was already a combo,
    // so release never re-arms/toggles for it, however things line up.
    static bool fnAloneDown = false;
    static bool fnCombinedThisHold = false;
    if (st.fn) {
        if (!nothingElse) {
            fnCombinedThisHold = true;
            fnAloneDown = false;
        } else if (!fnCombinedThisHold) {
            fnAloneDown = true;
        }
    } else {
        if (fnAloneDown && !fnCombinedThisHold) {
            app.fnSticky = !app.fnSticky;
            app.dirty = true;
        }
        fnAloneDown = false;
        fnCombinedThisHold = false;
    }

    static bool shiftAloneDown = false;
    static bool shiftCombinedThisHold = false;
    if (st.shift) {
        if (!nothingElse) {
            shiftCombinedThisHold = true;
            shiftAloneDown = false;
        } else if (!shiftCombinedThisHold) {
            shiftAloneDown = true;
        }
    } else {
        if (shiftAloneDown && !shiftCombinedThisHold) {
            app.shiftSticky = !app.shiftSticky;
            app.dirty = true;
        }
        shiftAloneDown = false;
        shiftCombinedThisHold = false;
    }
}

// Shift-remapped symbols for the textbook/natural editors -- a full
// standard-keyboard shift layer (shift+number row and the usual
// punctuation pairs), not just one symbol, so shift works uniformly for
// every key the same way Fn does for its own shortcuts.
static bool shiftRemap(char c, char& out) {
    switch (c) {
        case '1': out = '!'; return true;
        case '2': out = '@'; return true;
        case '3': out = '#'; return true;
        case '4': out = '$'; return true;
        case '5': out = '%'; return true;
        case '6': out = '^'; return true;
        case '7': out = '&'; return true;
        case '8': out = '*'; return true;
        case '9': out = '('; return true;
        case '0': out = ')'; return true;
        case '-': out = '_'; return true;
        case '=': out = '+'; return true;
        case '[': out = '{'; return true;
        case ']': out = '}'; return true;
        case '\\': out = '|'; return true;
        case ';': out = ':'; return true;
        case '\'': out = '"'; return true;
        case ',': out = '<'; return true;
        case '.': out = '>'; return true;
        case '/': out = '?'; return true;
        default: return false;
    }
}

static void solveTask(void*) {
    Palette pal = themePalette(app.config.get().theme);
    String key = app.config.get().wolframApiKey;
    gWolf.solve(key, String(gQuery), pal, gPlot, gSolve);
    gDone = true;
    gBusy = false;
    vTaskDelete(nullptr);
}

void appShowToast(const String& msg, uint32_t ms) {
    app.toast = msg;
    app.toastUntil = millis() + ms;
    app.dirty = true;
}

void appApplyTheme() {
    app.pal = themePalette(app.config.get().theme);
    M5Cardputer.Display.setBrightness(app.config.get().brightness);
    app.sound.applyVolume();
    app.dirty = true;
}

static bool sdBegin() {
    SPI.begin(App::SD_SCK, App::SD_MISO, App::SD_MOSI, App::SD_CS);
    return SD.begin(App::SD_CS, SPI, App::SD_SPI_HZ);
}

static void drawBattery() {
    int pct = M5Cardputer.Power.getBatteryLevel();
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int x = App::SCREEN_W - 30;
    int y = 3;
    app.gfx->drawRect(x, y, 24, 10, app.pal.dim);
    app.gfx->fillRect(x + 24, y + 3, 2, 4, app.pal.dim);
    int w = (pct * 20) / 100;
    uint16_t c = pct < 20 ? app.pal.warn : app.pal.good;
    if (w > 0) app.gfx->fillRect(x + 2, y + 2, w, 6, c);
}

static void drawStatus(const char* title = nullptr) {
    app.gfx->fillRect(0, 0, App::SCREEN_W, App::STATUS_H, app.pal.bar);
    if (title) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.accent);
        app.gfx->setCursor(4, 4);
        app.gfx->print(title);
    }
    // Sticky Fn/Shift badges, top-right, just left of the battery icon --
    // this is the only visual cue that the next keystroke is armed, so it
    // has to be visible on every screen that draws a status bar.
    int bx = App::SCREEN_W - 30;
    if (app.shiftSticky) {
        bx -= 18;
        app.gfx->fillRoundRect(bx, 2, 16, 10, 2, app.pal.accent);
        app.gfx->setTextColor(app.pal.bg);
        app.gfx->setCursor(bx + 2, 4);
        app.gfx->print("SH");
    }
    if (app.fnSticky) {
        bx -= 18;
        app.gfx->fillRoundRect(bx, 2, 16, 10, 2, app.pal.accent);
        app.gfx->setTextColor(app.pal.bg);
        app.gfx->setCursor(bx + 2, 4);
        app.gfx->print("FN");
    }
    drawBattery();
}

static void flush() {
    app.gfx->pushSprite(0, 0);
    app.dirty = false;
}

static void drawToastIfAny() {
    if (app.toast.length() == 0 || millis() > app.toastUntil) return;
    app.gfx->setTextSize(1);
    int w = (int)app.toast.length() * 6 + 10;
    if (w > App::SCREEN_W - 8) w = App::SCREEN_W - 8;
    int x = (App::SCREEN_W - w) / 2;
    app.gfx->fillRoundRect(x, App::SCREEN_H - 16, w, 14, 3, app.pal.panel2);
    app.gfx->drawRoundRect(x, App::SCREEN_H - 16, w, 14, 3, app.pal.accent);
    app.gfx->setTextColor(app.pal.accent);
    app.gfx->setCursor(x + 5, App::SCREEN_H - 12);
    app.gfx->print(app.toast);
}

static void drawHome() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus();
    setDrawTarget(app.gfx);

    int boxX = App::INPUT_PAD;
    int boxY = App::STATUS_H + 2;
    int boxW = App::SCREEN_W - App::INPUT_PAD * 2;
    int boxH = App::SCREEN_H - boxY - App::INPUT_PAD;
    app.gfx->drawRoundRect(boxX, boxY, boxW, boxH, 4, app.pal.panel2);

    bool blink = ((millis() / 400) % 2) == 0;
    int originX = boxX + 8 - app.scrollX;
    int originY = boxY + 6 - app.scrollY;

    int16_t cx, cy, ch;
    if (caretOrigin(app.editor.root, app.editor.caret, originX, originY, cx, cy, ch)) {
        if (cx < boxX + 6) app.scrollX -= (boxX + 6 - cx);
        if (cx > boxX + boxW - 24) app.scrollX += (cx - (boxX + boxW - 24));
        if (cy < boxY + 4) app.scrollY -= (boxY + 4 - cy);
        if (cy + ch > boxY + boxH - 4) app.scrollY += (cy + ch - (boxY + boxH - 4));
        if (app.scrollX < 0) app.scrollX = 0;
        if (app.scrollY < 0) app.scrollY = 0;
        originX = boxX + 8 - app.scrollX;
        originY = boxY + 6 - app.scrollY;
    }

    app.gfx->setClipRect(boxX + 3, boxY + 3, boxW - 6, boxH - 6);
    // drawExpr() already draws the caret itself (blinking, at the exact
    // caret position) via drawExprRec -- a second, unconditional
    // (non-blinking) vertical bar used to be drawn here right after, on
    // top of it, which is what produced the "two cursors" glitch: a solid
    // always-on bar sitting next to the real blinking one. The scrolling
    // math above still needs its own caretOrigin() call, but the redraw
    // does not.
    drawExpr(app.editor.root, originX, originY, &app.editor.caret, blink,
             app.pal.text, app.pal.dim, app.pal.hole, app.pal.cursor);
    app.gfx->clearClipRect();

    if (!app.config.hasApiKey()) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.dim);
        app.gfx->setCursor(boxX + 4, App::SCREEN_H - 10);
        app.gfx->print("` settings: set Wolfram API key");
    }
    drawToastIfAny();
    flush();
}

// Natural-language Home screen: a plain wrapped text box instead of the
// textbook expression tree. app.scrollY is reused here as a *line* offset
// (not pixels) purely for this screen, and is reset to 0 whenever the mode
// is switched, so it never collides with the textbook screen's meaning.
static void drawHomeNatural() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("NATURAL");
    setDrawTarget(app.gfx);

    int boxX = App::INPUT_PAD;
    int boxY = App::STATUS_H + 2;
    int boxW = App::SCREEN_W - App::INPUT_PAD * 2;
    int boxH = App::SCREEN_H - boxY - App::INPUT_PAD;
    app.gfx->drawRoundRect(boxX, boxY, boxW, boxH, 4, app.pal.panel2);

    // Text-size 2 (12x16 glyphs) here to match the textbook editor's
    // glyph size — this used to be size 1 (6x8), noticeably smaller than
    // textbook mode for no real reason. Every pixel offset below (6px
    // char width, 12px line height) is scaled up to match.
    app.gfx->setTextSize(2);
    int charsPerLine = (boxW - 12) / 12;
    if (charsPerLine < 6) charsPerLine = 6;
    const String& s = app.naturalBuf;
    int n = (int)s.length();

    std::vector<int> lineStarts;
    lineStarts.push_back(0);
    for (int i = 0; i < n; i++) {
        int col = i - lineStarts.back();
        if (col >= charsPerLine) lineStarts.push_back(i);
    }

    int caretLine = (int)lineStarts.size() - 1;
    for (size_t li = 0; li < lineStarts.size(); li++) {
        int start = lineStarts[li];
        int end = (li + 1 < lineStarts.size()) ? lineStarts[li + 1] : n + 1;
        if (app.naturalCol >= start && app.naturalCol < end) { caretLine = (int)li; break; }
    }
    int caretLineCol = app.naturalCol - lineStarts[caretLine];

    int lineH = 20;
    int visibleLines = (boxH - 10) / lineH;
    if (visibleLines < 1) visibleLines = 1;

    if (caretLine < app.scrollY) app.scrollY = caretLine;
    if (caretLine >= app.scrollY + visibleLines) app.scrollY = caretLine - visibleLines + 1;
    if (app.scrollY < 0) app.scrollY = 0;

    app.gfx->setClipRect(boxX + 3, boxY + 3, boxW - 6, boxH - 6);
    for (int li = 0; li < (int)lineStarts.size(); li++) {
        if (li < app.scrollY || li > app.scrollY + visibleLines) continue;
        int start = lineStarts[li];
        int end = (li + 1 < (int)lineStarts.size()) ? lineStarts[li + 1] : n;
        String part = s.substring(start, end);
        int ly = boxY + 6 + (li - app.scrollY) * lineH;
        app.gfx->setTextColor(app.pal.text);
        app.gfx->setCursor(boxX + 6, ly);
        app.gfx->print(part);
    }
    app.gfx->clearClipRect();

    if (n == 0) {
        // Placeholder hint stays at the smaller size on purpose -- it's
        // not user-entered content, and the full sentence would overflow
        // the box at size 2. What you actually type is what got bigger.
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.dim);
        app.gfx->setCursor(boxX + 6, boxY + 8);
        app.gfx->print("Type any expression or question...");
        app.gfx->setTextSize(2);
    }

    bool blink = ((millis() / 400) % 2) == 0;
    if (blink) {
        int cx = boxX + 6 + caretLineCol * 12;
        int cy = boxY + 6 + (caretLine - app.scrollY) * lineH;
        if (cy >= boxY + 2 && cy < boxY + boxH - 6) {
            app.gfx->drawFastVLine(cx, cy, 16, app.pal.cursor);
            app.gfx->drawFastVLine(cx + 1, cy, 16, app.pal.cursor);
        }
    }

    // Bottom hint line stays at size 1 -- "` settings: set Wolfram API
    // key" would overflow the panel width at size 2.
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(boxX + 4, App::SCREEN_H - 10);
    if (!app.config.hasApiKey()) app.gfx->print("` settings: set Wolfram API key");
    else app.gfx->print("fn+N textbook mode");
    drawToastIfAny();
    flush();
}

static void drawCentered(const String& a, const String& b) {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus();
    app.gfx->setTextSize(2);
    app.gfx->setTextColor(app.pal.text);
    app.gfx->setCursor(14, 46);
    app.gfx->print(a);
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(14, 70);
    app.gfx->print(b);
    drawToastIfAny();
    flush();
}

static void drawSolving() {
    static int dots = 0;
    dots = (millis() / 350) % 4;
    String s = "Computing";
    for (int i = 0; i < dots; i++) s += '.';
    drawCentered(s, gPlot ? "Plotting via Wolfram|Alpha" : "Solving via Wolfram|Alpha");
}

static void drawResult() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("RESULT");
    int y = App::STATUS_H + 2;

    if (gSolve.shortAnswer.length()) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.accent);
        String line = gSolve.shortAnswer;
        int maxChars = (App::SCREEN_W - 8) / 6;
        if ((int)line.length() > maxChars * 2) line = line.substring(0, maxChars * 2 - 1) + "...";
        int cursorY = y - app.scrollY;
        for (int off = 0; off < (int)line.length(); off += maxChars) {
            String part = line.substring(off, min((int)line.length(), off + maxChars));
            if (cursorY > App::STATUS_H - 8 && cursorY < App::SCREEN_H) {
                app.gfx->setCursor(4, cursorY);
                app.gfx->print(part);
            }
            cursorY += 10;
        }
        int lines = (line.length() + maxChars - 1) / maxChars;
        if (lines < 1) lines = 1;
        y += lines * 10 + 2;
    }

    if (gSolve.hasImage && gSolve.w > 0 && gSolve.h > 0) {
        int destY = y;
        int viewH = App::SCREEN_H - destY;
        if (viewH < 8) viewH = 8;
        int imgScroll = app.scrollY;
        if (gSolve.shortAnswer.length()) {
            // short answer already applied via y; scroll image with page
            imgScroll = app.scrollY;
            if (destY - App::STATUS_H - 2 < app.scrollY) {
                destY = App::STATUS_H;
                viewH = App::SCREEN_H - destY;
            }
        }
        blitRawToCanvas(app.gfx, App::LAST_RAW_PATH, gSolve.w, gSolve.h,
                        app.scrollX, app.scrollY, destY, viewH, App::SCREEN_W, app.pal.bg,
                        app.imgZoom);
        app.imgTotalH = y + (int)(gSolve.h * app.imgZoom);
        app.imgTotalW = (int)(gSolve.w * app.imgZoom);
    } else if (gSolve.pixels && gSolve.w > 0 && gSolve.h > 0) {
        int drawY = y - app.scrollY;
        int skip = 0;
        if (drawY < App::STATUS_H) {
            skip = App::STATUS_H - drawY;
            drawY = App::STATUS_H;
        }
        int rows = gSolve.h - skip;
        int roomBelow = App::SCREEN_H - drawY;
        if (rows > roomBelow) rows = roomBelow;
        if (rows > 0 && skip < gSolve.h) {
            app.gfx->pushImage(0, drawY, gSolve.w, rows, gSolve.pixels + (size_t)skip * gSolve.w);
        }
        app.imgTotalH = y + gSolve.h;
        app.imgTotalW = gSolve.w;
    } else if (gSolve.error.length()) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.warn);
        app.gfx->setCursor(6, y + 10 - app.scrollY);
        app.gfx->print(gSolve.error);
        app.imgTotalH = y + 40;
        app.imgTotalW = 0;
    } else if (gSolve.shortAnswer.length()) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.dim);
        app.gfx->setCursor(6, y + 10 - app.scrollY);
        app.gfx->print("(no graph/steps image this time)");
        app.imgTotalH = y + 30;
        app.imgTotalW = 0;
    } else {
        app.imgTotalH = y;
        app.imgTotalW = 0;
    }
    drawToastIfAny();
    flush();
}

static void drawList(const char* title, const char* const* items, int n, int sel) {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus(title);

    int top = App::STATUS_H + 4;
    int visible = (App::SCREEN_H - top - 2) / UI_ROW2;
    int start = 0;
    if (sel >= visible) start = sel - visible + 1;
    for (int i = 0; i < visible && start + i < n; i++) {
        int idx = start + i;
        int yy = top + i * UI_ROW2;
        if (idx == sel) app.gfx->fillRoundRect(2, yy - 1, App::SCREEN_W - 4, UI_ROW2 - 2, 4, app.pal.panel2);
        app.gfx->setTextSize(2);
        app.gfx->setTextColor(idx == sel ? app.pal.accent : app.pal.text);
        app.gfx->setCursor(8, yy + 4);
        app.gfx->print(items[idx]);
    }
    drawToastIfAny();
    flush();
}

static void drawSettings() {
    drawList("SETTINGS", SETTINGS_ITEMS, SETTINGS_N, app.listIndex);
}

static void drawTheme() {
    static const char* items[] = { "Light", "Dark", "Classic", "Slate (premium)" };
    int sel = (int)app.config.get().theme;
    drawList("THEME", items, App::THEME_COUNT, sel);
}

static void drawSound() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("SOUND");
    auto d = app.config.get();
    // The three actual settings read at size 2 now; the two-line key
    // legend at the bottom stays size 1 (it's reference text, not a
    // value, and wouldn't fit the panel width at size 2 anyway).
    app.gfx->setTextSize(2);
    app.gfx->setTextColor(app.pal.text);
    app.gfx->setCursor(8, 22);
    app.gfx->printf("Volume  %d%%", d.soundVolume);
    app.gfx->drawRoundRect(8, 42, 180, 14, 3, app.pal.dim);
    app.gfx->fillRoundRect(9, 43, (180 - 2) * d.soundVolume / 100, 12, 2, app.pal.accent);
    app.gfx->setCursor(8, 64);
    app.gfx->printf("Key click    %s", d.keyClicksEnabled ? "ON" : "OFF");
    app.gfx->setCursor(8, 86);
    app.gfx->printf("Solve chime  %s", d.solveChimeEnabled ? "ON" : "OFF");
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(8, 108);
    app.gfx->print(", / /  vol (no fn)   Enter click");
    app.gfx->setCursor(8, 120);
    app.gfx->print("c  chime toggle   ` back");
    drawToastIfAny();
    flush();
}

static void drawWifi() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("WI-FI");
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.text);
    app.gfx->setCursor(8, 26);
    if (app.wifi.status() == WiFiStatus::Connected) {
        app.gfx->printf("On: %s (%ddB)", app.wifi.currentSSID().c_str(), app.wifi.rssi());
    } else {
        app.gfx->print("Disconnected");
    }

    std::vector<String> rows;
    rows.push_back("[ Scan networks ]");
    rows.push_back("[ Wi-Fi reset ]");
    for (const auto& s : app.wifiScan) rows.push_back(s);
    app.listCount = (int)rows.size();
    if (app.listIndex >= app.listCount) app.listIndex = (app.listCount > 0) ? (app.listCount - 1) : 0;

    int top = 42;
    int vis = (App::SCREEN_H - top - 2) / UI_ROW;
    int start = 0;
    if (app.listIndex >= vis) start = app.listIndex - vis + 1;
    for (int i = 0; i < vis && start + i < (int)rows.size(); i++) {
        int idx = start + i;
        int yy = top + i * UI_ROW;
        if (idx == app.listIndex) app.gfx->fillRoundRect(2, yy - 1, App::SCREEN_W - 4, UI_ROW - 2, 3, app.pal.panel2);
        app.gfx->setTextColor(idx == app.listIndex ? app.pal.accent : app.pal.text);
        app.gfx->setCursor(8, yy + 3);
        app.gfx->print(rows[idx]);
    }
    drawToastIfAny();
    flush();
}

static void drawTextEdit(const char* title) {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus(title);
    app.gfx->drawRoundRect(6, 40, App::SCREEN_W - 12, 22, 3, app.pal.panel2);
    String shown = app.textBuf;
    if (app.textSecret) {
        shown = "";
        for (size_t i = 0; i < app.textBuf.length(); i++) shown += '*';
    }
    app.gfx->setTextSize(1);
    int maxChars = (App::SCREEN_W - 24) / 6;
    if ((int)shown.length() > maxChars) shown = shown.substring(shown.length() - maxChars);
    app.gfx->setTextColor(app.pal.text);
    app.gfx->setCursor(10, 48);
    app.gfx->print(shown);
    if ((millis() / 400) % 2) {
        int cx = 10 + (int)shown.length() * 6;
        app.gfx->drawFastVLine(cx, 44, 14, app.pal.cursor);
    }
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(8, 84);
    app.gfx->print("Enter save   ` cancel");
    flush();
}

static void drawHistory() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("HISTORY");
    const auto& items = app.history.items();
    if (items.empty()) {
        app.gfx->setTextSize(1);
        app.gfx->setTextColor(app.pal.dim);
        app.gfx->setCursor(8, 40);
        app.gfx->print("No calculations yet");
    } else {
        int n = (int)items.size();
        if (app.listIndex >= n) app.listIndex = n - 1;
        int top = App::STATUS_H + 6;
        int vis = (App::SCREEN_H - top - 14) / UI_ROW;
        int start = 0;
        if (app.listIndex >= vis) start = app.listIndex - vis + 1;
        for (int i = 0; i < vis && start + i < n; i++) {
            int idx = start + i;
            int yy = top + i * UI_ROW;
            if (idx == app.listIndex) app.gfx->fillRoundRect(2, yy - 1, App::SCREEN_W - 4, UI_ROW - 2, 3, app.pal.panel2);
            app.gfx->setTextSize(1);
            app.gfx->setTextColor(idx == app.listIndex ? app.pal.accent : app.pal.text);
            app.gfx->setCursor(6, yy + 3);
            String q = items[idx].query;
            int maxChars = (App::SCREEN_W - 12) / 6;
            if ((int)q.length() > maxChars) q = q.substring(0, maxChars - 1) + "...";
            app.gfx->print(q);
        }
    }
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(6, App::SCREEN_H - 11);
    app.gfx->print("Enter retry  fn+DEL clear  ` back");
    flush();
}

static void drawAbout() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("ABOUT");
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.text);
    app.gfx->setCursor(8, 28);
    app.gfx->print(App::FIRMWARE_NAME);
    app.gfx->setCursor(8, 42);
    app.gfx->printf("v%s", App::FIRMWARE_VER);
    app.gfx->setCursor(8, 58);
    app.gfx->print("M5Stack Cardputer ADV");
    app.gfx->setCursor(8, 74);
    app.gfx->printf("SD    %s", app.sdOk ? "OK" : "missing");
    app.gfx->setCursor(8, 88);
    app.gfx->printf("PSRAM %s", app.psramOk ? "OK" : "NOT FOUND");
    app.gfx->setCursor(8, 102);
    app.gfx->printf("API   %s", app.config.hasApiKey() ? "set" : "not set");
    int bat = M5Cardputer.Power.getBatteryLevel();
    app.gfx->setCursor(8, 116);
    app.gfx->printf("Battery %d%%", bat);
    flush();
}

static void drawInstructions() {
    app.gfx->fillSprite(app.pal.bg);
    drawStatus("INSTRUCTIONS");
    app.gfx->setTextSize(1);
    int y = App::STATUS_H + 4 - app.scrollY;
    for (int i = 0; i < INSTR_N; i++) {
        String line(INSTR[i]);
        bool head = line == "TEXTBOOK INPUT" || line == "FN TEMPLATES"
                 || line == "NATURAL INPUT" || line == "SOLVE" || line == "RESULTS";
        app.gfx->setTextColor(head ? app.pal.accent : app.pal.text);
        if (y > App::STATUS_H && y < App::SCREEN_H - 2) {
            app.gfx->setCursor(6, y);
            app.gfx->print(line);
        }
        y += 12;
    }
    flush();
}

static void drawOnboarding() {
    int step = app.onboardStep;
    if (step < 0) step = 0;
    if (step >= ONBOARD_N) step = ONBOARD_N - 1;
    const OnboardStep& s = ONBOARD_STEPS[step];

    app.gfx->fillSprite(app.pal.bg);
    drawStatus("GETTING STARTED");

    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.accent);
    app.gfx->setCursor(6, App::STATUS_H + 6);
    app.gfx->print(s.title);

    app.gfx->setTextColor(app.pal.text);
    int y = App::STATUS_H + 22;
    for (int i = 0; i < 7 && s.lines[i]; i++) {
        app.gfx->setCursor(6, y);
        app.gfx->print(s.lines[i]);
        y += 12;
    }

    // Step counter, bottom-left.
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(6, App::SCREEN_H - 12);
    app.gfx->printf("%d/%d", step + 1, ONBOARD_N);

    // Hint, bottom-right: [ / ] step back and forth through the tour,
    // Enter/Go skips it entirely.
    String hint = "[ ]: Step  Enter: Skip";
    int hw = (int)hint.length() * 6;
    app.gfx->setCursor(App::SCREEN_W - hw - 6, App::SCREEN_H - 12);
    app.gfx->print(hint);

    flush();
}

static void startSolve(bool plot) {
    if (gBusy) return;
    String q;
    if (app.naturalMode) {
        // Natural-language mode: the typed text goes to Wolfram as-is, no
        // tree/template involved, so any variable name, multiple
        // comma/semicolon-separated equations, or a plain-English question
        // all just pass straight through to Wolfram's own free-form parser.
        q = app.naturalBuf;
        q.trim();
        if (q.length() == 0) {
            appShowToast("Type an expression");
            app.sound.errorBlip();
            return;
        }
    } else if (!wolframReady(app.editor.root)) {
        appShowToast("Incomplete expression");
        app.sound.errorBlip();
        return;
    }
    if (!app.config.hasApiKey()) {
        appShowToast("Set API key");
        app.screen = App::Screen::ApiKeyEdit;
        app.textBuf = app.config.get().wolframApiKey;
        app.textSecret = false;
        app.dirty = true;
        return;
    }
    if (!app.naturalMode) q = toWolfram(app.editor.root);
    if (q.length() == 0) {
        appShowToast("Incomplete expression");
        return;
    }
    if (q.length() >= App::QUERY_MAX - 8) {
        appShowToast("Expression too long");
        return;
    }
    memset(gQuery, 0, sizeof(gQuery));
    strncpy(gQuery, q.c_str(), App::QUERY_MAX - 1);
    gPlot = plot;
    app.wantPlot = plot;
    gDone = false;
    gBusy = true;
    app.wifi.pauseReconnect(true);
    app.screen = App::Screen::Solving;
    app.scrollY = 0;
    app.scrollX = 0;
    app.imgZoom = 1.0f;
    app.dirty = true;
    freeSolveResult(gSolve);
    xTaskCreatePinnedToCore(solveTask, "solve", 28672, nullptr, 1, nullptr, 1);
}

static void finishSolve() {
    app.wifi.pauseReconnect(false);
    if (gSolve.ok) {
        app.sound.solveChime();
        app.history.add(String(gQuery), gSolve.shortAnswer.length() ? gSolve.shortAnswer : "(graph)");
        app.scrollY = 0;
        app.scrollX = 0;
        app.imgZoom = 1.0f;
        app.screen = App::Screen::Result;
    } else {
        app.sound.errorBlip();
        appShowToast(gSolve.error.length() ? gSolve.error : "Solve failed", 2200);
        app.screen = App::Screen::Home;
    }
    app.dirty = true;
}

static void retryHistory(const HistoryItem& it) {
    memset(gQuery, 0, sizeof(gQuery));
    strncpy(gQuery, it.query.c_str(), App::QUERY_MAX - 1);
    gPlot = false;
    gDone = false;
    gBusy = true;
    app.wifi.pauseReconnect(true);
    app.screen = App::Screen::Solving;
    app.scrollY = 0;
    app.scrollX = 0;
    app.imgZoom = 1.0f;
    freeSolveResult(gSolve);
    xTaskCreatePinnedToCore(solveTask, "solve", 28672, nullptr, 1, nullptr, 1);
    app.dirty = true;
}

static void handleFnHome(char c) {
    char lc = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    switch (lc) {
        case 'q': app.editor.wrapSqrt(); break;
        case 'r': app.editor.wrapNthRoot(); break;
        case 'f': app.editor.wrapFrac(); break;
        case 's': app.editor.wrapFunc("sin"); break;
        case 'c': app.editor.wrapFunc("cos"); break;
        case 't': app.editor.wrapFunc("tan"); break;
        case 'l': app.editor.wrapFunc("ln"); break;
        case 'g': app.editor.wrapFunc("log"); break;
        case 'a': app.editor.wrapAbs(); break;
        case 'd': app.editor.insertDeriv(); break;
        case 'i': app.editor.insertIntegral(false); break;
        case 'o': app.editor.insertIntegral(true); break;
        case 'p': app.editor.insertPi(); break;
        case 'e': app.editor.insertE(); break;
        case '8': app.editor.insertInf(); break;
        case ')': app.editor.wrapParen(); break;
        default: return;
    }
    app.dirty = true;
}

// Plain-text entry for the natural-language Home screen: any printable
// character is accepted verbatim (this is the "full button access" mode —
// no template restrictions, arbitrary/multi-letter variable names, commas
// and semicolons for multiple equations, etc.), with a real cursor so
// mid-string edits work too.
static void handleHomeKeysNatural(const Keyboard_Class::KeysState& st) {
    if (st.fn) {
        ArrowFlags ar = getArrows(st);
        if (ar.left)  { if (app.naturalCol > 0) app.naturalCol--; app.dirty = true; }
        if (ar.right) { if (app.naturalCol < (int)app.naturalBuf.length()) app.naturalCol++; app.dirty = true; }
        if (ar.up)    { app.scrollY = (app.scrollY > 0) ? app.scrollY - 1 : 0; app.dirty = true; }
        if (ar.down)  { app.scrollY++; app.dirty = true; }
        if (ar.left || ar.right || ar.up || ar.down) return;
    }
    if (st.del) {
        if (st.fn) {
            app.naturalBuf = "";
            app.naturalCol = 0;
        } else if (app.naturalCol > 0) {
            app.naturalBuf.remove(app.naturalCol - 1, 1);
            app.naturalCol--;
        }
        app.dirty = true;
        return;
    }
    if (st.enter) {
        startSolve(st.fn);
        return;
    }
    if (st.tab) {
        app.naturalCol = (int)app.naturalBuf.length();
        app.dirty = true;
        return;
    }
    for (auto c : st.word) {
        if (c == '`' || c == '~') {
            app.screen = App::Screen::Settings;
            app.listIndex = 0;
            app.dirty = true;
            return;
        }
        if (st.fn) continue; // fn is reserved for navigation/mode toggle here, not typing
        char typed = c;
        if (app.shiftSticky || st.shift) {
            char mapped;
            if (shiftRemap(c, mapped)) typed = mapped;
            if (app.shiftSticky && !st.shift) app.shiftSticky = false;
        }
        if ((uint8_t)typed >= 32 && (uint8_t)typed < 127 && app.naturalBuf.length() < App::QUERY_MAX - 8) {
            if (app.naturalCol >= (int)app.naturalBuf.length()) {
                app.naturalBuf += typed;
            } else {
                app.naturalBuf = app.naturalBuf.substring(0, app.naturalCol) + typed
                                + app.naturalBuf.substring(app.naturalCol);
            }
            app.naturalCol++;
            app.dirty = true;
        }
    }
}

static void handleHomeKeys(const Keyboard_Class::KeysState& st) {
    // fn+N toggles between the textbook editor and free-form natural-
    // language input, from either mode.
    if (st.fn) {
        for (auto c : st.word) {
            if (c == 'n' || c == 'N') {
                app.naturalMode = !app.naturalMode;
                app.config.setNaturalInputMode(app.naturalMode);
                app.scrollX = 0;
                app.scrollY = 0;
                appShowToast(app.naturalMode ? "Natural input" : "Textbook input");
                app.dirty = true;
                return;
            }
        }
    }
    if (app.naturalMode) { handleHomeKeysNatural(st); return; }
    if (st.fn) {
        ArrowFlags ar = getArrows(st);
        if (ar.left)  { app.editor.moveLeft();  app.dirty = true; }
        if (ar.right) { app.editor.moveRight(); app.dirty = true; }
        if (ar.up)    { app.editor.moveUp();    app.dirty = true; }
        if (ar.down)  { app.editor.moveDown();  app.dirty = true; }
        if (ar.left || ar.right || ar.up || ar.down) return;
    }
    if (st.del) {
        if (st.fn) app.editor.clear();
        else app.editor.backspace();
        app.dirty = true;
        return;
    }
    if (st.enter) {
        startSolve(st.fn);
        return;
    }
    if (st.tab) {
        if (st.fn) app.editor.prevHole();
        else app.editor.nextHole();
        app.dirty = true;
        return;
    }
    for (auto c : st.word) {
        if (c == '`' || c == '~') {
            app.screen = App::Screen::Settings;
            app.listIndex = 0;
            app.dirty = true;
            return;
        }
        bool fnActive = st.fn || app.fnSticky;
        bool shiftActive = !fnActive && (st.shift || app.shiftSticky);
        if (fnActive) {
            handleFnHome(c);
        } else if (shiftActive) {
            char mapped;
            app.editor.typeChar(shiftRemap(c, mapped) ? mapped : c);
        } else {
            app.editor.typeChar(c);
        }
        // A sticky (tap-armed, not physically held) modifier is consumed
        // by exactly one keystroke, then auto-clears -- the whole point
        // of "sticky" being different from "held".
        if (app.fnSticky && !st.fn) app.fnSticky = false;
        if (app.shiftSticky && !st.shift) app.shiftSticky = false;
        app.dirty = true;
    }
}

static void handleTextKeys(const Keyboard_Class::KeysState& st, bool apiKey) {
    if (st.del) {
        if (app.textBuf.length()) app.textBuf.remove(app.textBuf.length() - 1);
        app.dirty = true;
        return;
    }
    if (st.enter) {
        if (apiKey) {
            app.config.setWolframApiKey(app.textBuf);
            appShowToast("API key saved");
            app.screen = App::Screen::Settings;
        } else {
            drawCentered("Connecting...", app.pendingSsid);
            bool ok = app.wifi.connect(app.pendingSsid, app.textBuf, 15000);
            appShowToast(ok ? "Connected" : "Connection failed");
            app.screen = App::Screen::SettingsWifi;
        }
        app.dirty = true;
        return;
    }
    for (auto c : st.word) {
        if (c == '`') {
            app.screen = apiKey ? App::Screen::Settings : App::Screen::SettingsWifi;
            app.dirty = true;
            return;
        }
        if (c >= 32 && c < 127) {
            if (app.textBuf.length() < 80) app.textBuf += c;
            app.dirty = true;
        }
    }
}

static void handleSettingsKeys(const Keyboard_Class::KeysState& st) {
    if (st.del || (!st.word.empty() && st.word[0] == '`')) {
        app.screen = App::Screen::Home;
        app.dirty = true;
        return;
    }
    if (st.enter) {
        switch (app.listIndex) {
            case 0: app.screen = App::Screen::SettingsTheme; break;
            case 1: app.screen = App::Screen::SettingsSound; break;
            case 2: {
                uint8_t b = app.config.get().brightness;
                b = (b >= 90) ? 20 : (uint8_t)(b + 20);
                app.config.setBrightness(b);
                M5Cardputer.Display.setBrightness(b);
                appShowToast(String("Brightness ") + b + "%");
                break;
            }
            case 3: {
                uint16_t s = app.config.get().autoDimSeconds;
                static const uint16_t opts[] = {10, 20, 30, 60, 0};
                int i = 0;
                for (; i < 5; i++) if (opts[i] == s) break;
                s = opts[(i + 1) % 5];
                app.config.setAutoDimSeconds(s);
                appShowToast(s ? String("Auto-dim ") + s + "s" : "Auto-dim off");
                break;
            }
            case 4: {
                uint16_t s = app.config.get().sleepSeconds;
                static const uint16_t opts[] = {60, 120, 180, 300, 0};
                int i = 0;
                for (; i < 5; i++) if (opts[i] == s) break;
                s = opts[(i + 1) % 5];
                app.config.setSleepSeconds(s);
                appShowToast(s ? String("Sleep ") + s + "s" : "Sleep off");
                break;
            }
            case 5:
                app.screen = App::Screen::SettingsWifi;
                app.listIndex = 0;
                app.wifiScan.clear();
                break;
            case 6:
                app.screen = App::Screen::ApiKeyEdit;
                app.textBuf = app.config.get().wolframApiKey;
                app.textSecret = false;
                break;
            case 7:
                app.screen = App::Screen::SettingsHistory;
                app.listIndex = 0;
                break;
            case 8:
                app.screen = App::Screen::Instructions;
                app.scrollY = 0;
                break;
            case 9:
                app.onboardStep = 0;
                app.screen = App::Screen::Onboarding;
                sOnboardSuppressNextEnter = true;
                break;
            case 10:
                app.screen = App::Screen::SettingsAbout;
                break;
            case 11:
                appShowToast("Restarting...", 800);
                app.dirty = true;
                render();
                delay(400);
                ESP.restart();
                break;
        }
        app.dirty = true;
        return;
    }
    ArrowFlags ar = getArrows(st, false);
    if (ar.up || ar.down) {
        applyListNav(ar, app.listIndex, SETTINGS_N);
        app.dirty = true;
    }
}

// Smooth, hold-to-scroll panning for the Result screen's image. This runs
// every appLoop() iteration (not gated by the keyboard's isChange() edge,
// which only fires the frame a key is first pressed) so it can see the
// arrow keys as *held down*, not just tapped, and move the view a little
// further each frame for as long as they stay held — real continuous
// scroll instead of one fixed-size jump per keypress. Speed ramps up
// gently the longer a direction is held, and is scaled by wall-clock time
// (not just "pixels per frame") so it stays a steady, frame-rate
// independent speed instead of speeding up/slowing down with render load.
static float sScrollCarryX = 0.0f, sScrollCarryY = 0.0f;
static uint32_t sScrollLastMs = 0;
static uint32_t sScrollHoldMs = 0;
// Read by appLoop() to shorten its per-iteration delay() while a scroll is
// actively being held, so the hold-to-scroll loop above gets called (and
// the image redrawn) at a noticeably higher rate -- this is what actually
// removes the "stuck"/steppy feel, on top of the SD-read caching in
// GifView.cpp. Idle screens stay at the normal, more power-friendly delay.
static volatile bool sScrollActive = false;

// Continuous hold-to-move for the Home screen's caret (fn+arrows). The
// very first press already moves one step via the normal edge-triggered
// handleHomeKeys() path; this handles the *repeat* while the key stays
// held, the same key-repeat feel a real keyboard/calculator has, instead
// of needing to release and re-press the arrow for every single
// character -- that repeated-tapping is what "blocking" navigation felt
// like. A short initial delay avoids a single tap being misread as the
// start of a repeat, then it steps at a steady rate for as long as fn+
// arrow stays held.
static uint32_t sNavHoldMs = 0;
static uint32_t sNavLastMs = 0;
static uint32_t sNavSinceStep = 0;
static volatile bool sNavActive = false;

static void handleHomeContinuousNav() {
    bool onHome = (app.screen == App::Screen::Home) && !gBusy;
    if (!onHome) {
        sNavHoldMs = 0; sNavLastMs = 0; sNavSinceStep = 0; sNavActive = false;
        return;
    }
    auto st = M5Cardputer.Keyboard.keysState();
    if (!st.fn) {
        sNavHoldMs = 0; sNavLastMs = 0; sNavSinceStep = 0; sNavActive = false;
        return;
    }
    ArrowFlags ar = getArrows(st);
    bool holding = ar.up || ar.down || ar.left || ar.right;
    sNavActive = holding;
    uint32_t now = millis();
    if (!holding) {
        sNavHoldMs = 0; sNavLastMs = 0; sNavSinceStep = 0;
        return;
    }
    if (sNavLastMs == 0) {
        // Hold just started this frame -- the initial step already
        // happened via the edge-triggered handler, so just start timing.
        sNavLastMs = now;
        return;
    }
    uint32_t dt = now - sNavLastMs;
    if (dt > 60) dt = 60; // clamp a stall/lag spike
    sNavLastMs = now;
    sNavHoldMs += dt;

    const uint32_t kInitialDelay = 380; // ms held before auto-repeat starts
    const uint32_t kRepeatEvery  = 70;  // ms between repeated steps once ramped
    if (sNavHoldMs < kInitialDelay) return;

    sNavSinceStep += dt;
    if (sNavSinceStep < kRepeatEvery) return;
    sNavSinceStep = 0;

    if (app.naturalMode) {
        if (ar.left)  { if (app.naturalCol > 0) app.naturalCol--; }
        if (ar.right) { if (app.naturalCol < (int)app.naturalBuf.length()) app.naturalCol++; }
        if (ar.up)    { app.scrollY = (app.scrollY > 0) ? app.scrollY - 1 : 0; }
        if (ar.down)  { app.scrollY++; }
    } else {
        if (ar.left)  app.editor.moveLeft();
        if (ar.right) app.editor.moveRight();
        if (ar.up)    app.editor.moveUp();
        if (ar.down)  app.editor.moveDown();
    }
    app.dirty = true;
}

// Advances the first-boot tutorial by one step, or finishes it once the
// last step is passed.
static void advanceOnboardStep() {
    app.onboardStep++;
    if (app.onboardStep >= ONBOARD_N) {
        app.config.setOnboardingDone(true);
        app.screen = App::Screen::Home;
    }
    app.dirty = true;
}

// Steps back to the previous tutorial screen. Clamped at the first step --
// stepping back doesn't skip out of the tutorial.
static void previousOnboardStep() {
    if (app.onboardStep > 0) {
        app.onboardStep--;
        app.dirty = true;
    }
}

static void finishOnboardingNow() {
    app.config.setOnboardingDone(true);
    app.screen = App::Screen::Home;
    app.dirty = true;
}

// The tutorial's controls: Enter/Go skips the whole tour immediately (no
// need to hold it down -- a plain tap is enough), while [ steps back to the
// previous screen and ] steps forward to the next one. Each key is
// press-edge debounced here (rather than relying on handleKeys()'s own
// edge dispatch) since this screen isn't wired into that switch at all --
// keeping the tutorial's input handling self-contained in one place.
static bool sOnboardEnterWasDown = false;
static bool sOnboardPrevWasDown = false;
static bool sOnboardNextWasDown = false;

static void handleOnboardingContinuous() {
    if (app.screen != App::Screen::Onboarding) {
        sOnboardEnterWasDown = false;
        sOnboardPrevWasDown = false;
        sOnboardNextWasDown = false;
        return;
    }
    if (sOnboardSuppressNextEnter) {
        sOnboardSuppressNextEnter = false;
        // Mark Enter as already "seen" so the edge-detect below can't fire
        // off the same still-down keypress that opened this screen -- it
        // now has to see a real release before a fresh tap can finish the
        // tour.
        sOnboardEnterWasDown = true;
        return;
    }
    auto st = M5Cardputer.Keyboard.keysState();

    if (st.enter) {
        if (!sOnboardEnterWasDown) {
            sOnboardEnterWasDown = true;
            finishOnboardingNow();
        }
    } else {
        sOnboardEnterWasDown = false;
    }

    bool prevDown = false, nextDown = false;
    for (auto c : st.word) {
        if (c == '[') prevDown = true;
        else if (c == ']') nextDown = true;
    }

    if (prevDown) {
        if (!sOnboardPrevWasDown) {
            sOnboardPrevWasDown = true;
            previousOnboardStep();
        }
    } else {
        sOnboardPrevWasDown = false;
    }

    if (nextDown) {
        if (!sOnboardNextWasDown) {
            sOnboardNextWasDown = true;
            advanceOnboardStep();
        }
    } else {
        sOnboardNextWasDown = false;
    }
}

static void handleResultContinuousScroll() {
    if (app.screen != App::Screen::Result || gBusy) {
        sScrollHoldMs = 0;
        sScrollLastMs = 0;
        sScrollCarryX = sScrollCarryY = 0.0f;
        sScrollActive = false;
        return;
    }
    auto st = M5Cardputer.Keyboard.keysState();
    // Result page doesn't need fn held to scroll -- see getArrows()'s
    // comment above for why.
    ArrowFlags ar = getArrows(st, false);
    bool holding = ar.up || ar.down || ar.left || ar.right;
    sScrollActive = holding;
    uint32_t now = millis();
    if (!holding) {
        sScrollHoldMs = 0;
        sScrollLastMs = now;
        sScrollCarryX = sScrollCarryY = 0.0f;
        return;
    }

    uint32_t dt = (sScrollLastMs == 0) ? 16 : (now - sScrollLastMs);
    if (dt > 60) dt = 60; // clamp a stall/lag spike so it doesn't jump far
    sScrollLastMs = now;
    sScrollHoldMs += dt;

    // Ramp from a gentle starting speed up to a brisk one over ~550ms of
    // continuous hold -- quick taps stay small and precise, a sustained
    // hold glides at a slightly faster reading speed than before (per
    // feedback that the old top speed felt sluggish), matching how
    // touchscreen momentum-scroll feels to use.
    float t = sScrollHoldMs / 550.0f;
    if (t > 1.0f) t = 1.0f;
    float speed = 140.0f + (340.0f - 140.0f) * t; // pixels/second
    float delta = speed * ((float)dt / 1000.0f);

    int maxScrollX = app.imgTotalW - App::SCREEN_W;
    if (maxScrollX < 0) maxScrollX = 0;
    int maxScrollY = app.imgTotalH - (App::SCREEN_H - App::STATUS_H);
    if (maxScrollY < 0) maxScrollY = 0;

    if (ar.up || ar.down) {
        sScrollCarryY += delta;
        int step = (int)sScrollCarryY;
        sScrollCarryY -= step;
        if (step > 0) {
            if (ar.up)   { app.scrollY -= step; if (app.scrollY < 0) app.scrollY = 0; }
            if (ar.down) { app.scrollY += step; if (app.scrollY > maxScrollY) app.scrollY = maxScrollY; }
            app.dirty = true;
        }
    }
    if (ar.left || ar.right) {
        sScrollCarryX += delta;
        int step = (int)sScrollCarryX;
        sScrollCarryX -= step;
        if (step > 0) {
            if (ar.left)  { app.scrollX -= step; if (app.scrollX < 0) app.scrollX = 0; }
            if (ar.right) { app.scrollX += step; if (app.scrollX > maxScrollX) app.scrollX = maxScrollX; }
            app.dirty = true;
        }
    }
}

static void handleKeys() {
    if (M5Cardputer.BtnA.wasPressed()) {
        app.power.poke();
        app.sound.navTick();
        if (app.screen == App::Screen::Home) {
            if (app.naturalMode) { app.naturalBuf = ""; app.naturalCol = 0; }
            else app.editor.clear();
            app.scrollX = 0;
            app.scrollY = 0;
            appShowToast("Cleared");
        } else if (app.screen == App::Screen::Settings) {
            app.screen = App::Screen::Home;
        } else if (app.screen == App::Screen::Result || app.screen == App::Screen::Solving) {
            if (app.screen == App::Screen::Result) invalidateRawViewCache();
            app.screen = App::Screen::Home;
        } else if (app.screen == App::Screen::Onboarding) {
            app.config.setOnboardingDone(true);
            app.screen = App::Screen::Home;
        } else {
            app.screen = App::Screen::Settings;
        }
        app.dirty = true;
        return;
    }
    if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed()) return;
    app.power.poke();
    auto st = M5Cardputer.Keyboard.keysState();
    if (!(st.del || st.enter || st.tab || !st.word.empty())) return;
    app.sound.keyClick();

    switch (app.screen) {
        case App::Screen::Home:
            handleHomeKeys(st);
            break;
        case App::Screen::Result: {
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                invalidateRawViewCache();
                app.screen = App::Screen::Home;
                app.dirty = true;
                break;
            }
            // "-" zooms the result image out, "=" zooms it in.
            for (auto ch : st.word) {
                if (ch == '-' || ch == '=') {
                    float step = 0.25f;
                    app.imgZoom += (ch == '=') ? step : -step;
                    if (app.imgZoom < 0.5f) app.imgZoom = 0.5f;
                    if (app.imgZoom > 3.0f) app.imgZoom = 3.0f;
                    // Re-clamp scroll to the new zoomed image size so the
                    // view doesn't sit past its (now different) edge.
                    int totW = (int)(gSolve.w * app.imgZoom);
                    int totH = (int)(gSolve.h * app.imgZoom);
                    int maxX = totW - App::SCREEN_W;
                    if (maxX < 0) maxX = 0;
                    if (app.scrollX > maxX) app.scrollX = maxX;
                    int maxY = totH - (App::SCREEN_H - App::STATUS_H);
                    if (maxY < 0) maxY = 0;
                    if (app.scrollY > maxY) app.scrollY = maxY;
                    appShowToast(String("Zoom ") + (int)(app.imgZoom * 100) + "%", 700);
                    app.dirty = true;
                }
            }
            // Panning/scrolling itself is handled every frame in
            // handleResultContinuousScroll() (called from appLoop) so that
            // holding an arrow key scrolls smoothly instead of jumping in
            // fixed steps only on each new keypress — see that function.
            break;
        }
        case App::Screen::Settings:
            handleSettingsKeys(st);
            break;
        case App::Screen::SettingsTheme: {
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
                break;
            }
            ArrowFlags ar = getArrows(st, false);
            int t = (int)app.config.get().theme;
            if (ar.left || ar.up) {
                t = (t - 1 + App::THEME_COUNT) % App::THEME_COUNT;
                app.config.setTheme((App::Theme)t);
                appApplyTheme();
            } else if (ar.right || ar.down) {
                t = (t + 1) % App::THEME_COUNT;
                app.config.setTheme((App::Theme)t);
                appApplyTheme();
            } else if (st.enter) {
                t = (t + 1) % App::THEME_COUNT;
                app.config.setTheme((App::Theme)t);
                appApplyTheme();
                app.screen = App::Screen::Settings;
            }
            app.dirty = true;
            break;
        }
        case App::Screen::SettingsSound: {
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
                break;
            }
            if (st.enter) {
                app.config.setKeyClicksEnabled(!app.config.get().keyClicksEnabled);
                appShowToast(app.config.get().keyClicksEnabled ? "Clicks on" : "Clicks off");
            }
            ArrowFlags ar = getArrows(st, false);
            if (ar.left) {
                int v = (int)app.config.get().soundVolume - 10;
                if (v < 0) v = 0;
                app.config.setSoundVolume((uint8_t)v);
                app.sound.applyVolume();
                app.dirty = true;
            } else if (ar.right) {
                int v = (int)app.config.get().soundVolume + 10;
                if (v > 100) v = 100;
                app.config.setSoundVolume((uint8_t)v);
                app.sound.applyVolume();
                app.dirty = true;
            }
            for (auto c : st.word) {
                if (c == 'c' || c == 'C') {
                    app.config.setSolveChimeEnabled(!app.config.get().solveChimeEnabled);
                    app.dirty = true;
                } else if (c == '0') {
                    app.config.setSoundVolume(0);
                    app.sound.applyVolume();
                    appShowToast("Silent");
                    app.dirty = true;
                }
            }
            break;
        }
        case App::Screen::SettingsWifi: {
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
                break;
            }
            if (st.enter) {
                if (app.listIndex == 0) {
                    appShowToast("Scanning...");
                    drawCentered("Scanning...", "");
                    app.wifiScan = app.wifi.scan();
                    appShowToast(String(app.wifiScan.size()) + " networks found");
                    app.listIndex = app.wifiScan.empty() ? 0 : 2;
                } else if (app.listIndex == 1) {
                    app.wifi.resetAll();
                    appShowToast("Wi-Fi reset");
                } else {
                    int si = app.listIndex - 2;
                    if (si >= 0 && si < (int)app.wifiScan.size()) {
                        app.pendingSsid = app.wifiScan[si];
                        app.textBuf = "";
                        app.textSecret = false;
                        app.screen = App::Screen::WifiPassword;
                    }
                }
                app.dirty = true;
            }
            ArrowFlags ar = getArrows(st, false);
            if (ar.up || ar.down) {
                int maxI = 1 + (int)app.wifiScan.size();
                applyListNav(ar, app.listIndex, maxI + 1);
                app.dirty = true;
            }
            break;
        }
        case App::Screen::WifiPassword:
            handleTextKeys(st, false);
            break;
        case App::Screen::ApiKeyEdit:
            handleTextKeys(st, true);
            break;
        case App::Screen::SettingsHistory: {
            if (st.fn && st.del) {
                app.history.clear();
                appShowToast("History cleared");
                app.dirty = true;
                break;
            }
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
                break;
            }
            if (st.enter && !app.history.items().empty()) {
                retryHistory(app.history.items()[app.listIndex]);
                break;
            }
            ArrowFlags ar = getArrows(st, false);
            int n = (int)app.history.items().size();
            if ((ar.up || ar.down) && n > 0) {
                applyListNav(ar, app.listIndex, n);
                app.dirty = true;
            }
            break;
        }
        case App::Screen::Instructions: {
            if (st.del || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
                break;
            }
            ArrowFlags ar = getArrows(st, false);
            if (ar.up)   { app.scrollY = (app.scrollY > 24) ? (app.scrollY - 24) : 0; app.dirty = true; }
            if (ar.down) { app.scrollY += 24; app.dirty = true; }
            break;
        }
        case App::Screen::SettingsAbout:
            if (st.del || st.enter || (!st.word.empty() && st.word[0] == '`')) {
                app.screen = App::Screen::Settings;
                app.dirty = true;
            }
            break;
        default:
            break;
    }
}

static void render() {
    switch (app.screen) {
        case App::Screen::Home: (app.naturalMode ? drawHomeNatural() : drawHome()); break;
        case App::Screen::Solving: drawSolving(); break;
        case App::Screen::Result: drawResult(); break;
        case App::Screen::Settings: drawSettings(); break;
        case App::Screen::SettingsTheme: drawTheme(); break;
        case App::Screen::SettingsSound: drawSound(); break;
        case App::Screen::SettingsWifi: drawWifi(); break;
        case App::Screen::SettingsHistory: drawHistory(); break;
        case App::Screen::SettingsAbout: drawAbout(); break;
        case App::Screen::Instructions: drawInstructions(); break;
        case App::Screen::Onboarding: drawOnboarding(); break;
        case App::Screen::WifiPassword: drawTextEdit("WI-FI PASSWORD"); break;
        case App::Screen::ApiKeyEdit: drawTextEdit("WOLFRAM APP ID"); break;
        default: drawHome(); break;
    }
}

void appSetup() {
    auto cfg = M5.config();
    cfg.internal_mic = false;
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.setBrightness(App::Defaults::brightness);

    app.gfx = new M5Canvas(&M5Cardputer.Display);
    // Cardputer ADV (Stamp-S3A / ESP32-S3FN8) never has PSRAM — always
    // allocate the UI sprite from internal SRAM.
    app.gfx->setPsram(false);
    app.gfx->setColorDepth(16);
    app.gfx->createSprite(App::SCREEN_W, App::SCREEN_H);
    // Every Wolfram pod/graph pixel reaches the screen through
    // pushImage(x,y,w,h,uint16_t*) — the raw scanlines the GIF decoder
    // writes to /graphs/last.raw and blitRawToCanvas() reads back
    // (GifView.cpp). Those scanlines are plain, non-swapped RGB565 (each
    // uint16_t = rrrrrggggggbbbbb, native ESP32 byte order — the same
    // format the SD-cached raw file stores and the same bytes you'd see
    // comparing that file to the source GIF). M5GFX/LovyanGFX's pushImage,
    // however, only treats a raw uint16_t* buffer as plain RGB565 when
    // setSwapBytes(true) is active; the library default (false) instead
    // reads it as the *byte-swapped* 565 layout used by some other bitmap
    // tools. With the default left alone, every pixel's R/G/B bits land in
    // the wrong positions — not just a tint shift but a full scramble —
    // which is exactly the "colors totally different from the original,
    // SD-saved image looks nothing like the Cardputer screen" symptom.
    // This is a canvas-wide setting that only affects raw pushImage/
    // pushPixels buffers; fillRect/setTextColor/theme colors go through a
    // separate, unaffected path, so nothing else on screen changes.
    app.gfx->setSwapBytes(true);
    app.pal = themePalette(App::Defaults::theme);

    app.gfx->fillSprite(app.pal.bg);
    app.gfx->setTextSize(2);
    app.gfx->setTextColor(app.pal.accent);
    app.gfx->setCursor(10, 40);
    app.gfx->print("Cardputer Calc");
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(10, 66);
    app.gfx->print("Initializing...");
    app.gfx->pushSprite(0, 0);

    app.sdOk = sdBegin();
    // Cardputer ADV's Stamp-S3A module is an ESP32-S3FN8 — the "N8" suffix
    // means 8MB flash and NO PSRAM (an "R8" part would have 8MB octal
    // PSRAM). So psramOk is expected to be false on this hardware; there's
    // nothing to retry or recover from, it's just how the board is built.
    app.psramOk = psramFound();
    Serial.printf("PSRAM: %s (%u bytes free heap)\n",
                   app.psramOk ? "present" : "not present (expected on Cardputer ADV)",
                   (unsigned)ESP.getFreeHeap());

    app.config.begin();
    app.naturalMode = app.config.get().naturalInputMode;
    app.history.begin();
    app.sound.begin(&app.config);
    app.power.begin(&app.config);
    appApplyTheme();

    // This hardware (Cardputer ADV / ESP32-S3FN8) never has PSRAM — see the
    // comment above appSetup() — so psramOk being false here is normal, not
    // a fault to warn about on every boot. Only the SD-card case (an actual
    // runtime difference) still gets a toast.
    if (!app.sdOk) {
        appShowToast("No SD card - RAM only", 1800);
    }

    app.gfx->fillSprite(app.pal.bg);
    app.gfx->setTextSize(1);
    app.gfx->setTextColor(app.pal.dim);
    app.gfx->setCursor(10, 60);
    app.gfx->print("Connecting Wi-Fi...");
    app.gfx->pushSprite(0, 0);
    app.wifi.begin();

    app.editor.clear();
    // First boot (or onboarding hasn't been completed/skipped yet) opens
    // straight into the tutorial instead of Home.
    if (!app.config.get().onboardingDone) {
        app.onboardStep = 0;
        app.screen = App::Screen::Onboarding;
    } else {
        app.screen = App::Screen::Home;
    }
    app.dirty = true;
    render();
}

void appLoop() {
    M5Cardputer.update();
    if (!gBusy) app.wifi.loop();
    app.power.loop();

    if (gDone) {
        gDone = false;
        finishSolve();
    }

    updateStickyModifiers();
    handleKeys();
    handleResultContinuousScroll();
    handleHomeContinuousNav();
    handleOnboardingContinuous();

    bool blink = (app.screen == App::Screen::Home || app.screen == App::Screen::ApiKeyEdit
                  || app.screen == App::Screen::WifiPassword || app.screen == App::Screen::Solving);
    static uint32_t lastBlink = 0;
    if (blink && millis() - lastBlink > 200) {
        lastBlink = millis();
        app.dirty = true;
    }
    if (app.toast.length() && millis() > app.toastUntil) {
        app.toast = "";
        app.dirty = true;
    }
    if (app.dirty) render();
    // Shorter delay while a Result-page scroll or Home-screen caret hold
    // is actively happening, for a higher effective frame rate and
    // smoother movement; normal delay the rest of the time so idle
    // battery draw doesn't change.
    delay((sScrollActive || sNavActive) ? 3 : 8);
}
