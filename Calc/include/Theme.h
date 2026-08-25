#pragma once
#include <Arduino.h>
#include "AppConfig.h"

struct Palette {
    uint16_t bg;
    uint16_t panel;
    uint16_t panel2;   // slightly lighter/darker than panel, for list selection etc.
    uint16_t text;
    uint16_t accent;
    uint16_t dim;
    uint16_t hole;
    uint16_t cursor;
    uint16_t bar;
    uint16_t warn;
    uint16_t good;
    const char* wolframBg;   // Simple API background hex (no '#')
    const char* wolframFg;   // Simple API foreground hex (no '#')
};

// Exact RGB565 packing so palette colors are precise, not eyeballed hex.
static constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline Palette themePalette(App::Theme t) {
    switch (t) {
        case App::Theme::Light:
            // Clean paper theme — near-white, ink-blue text, cobalt accent.
            // Unchanged: this is the one theme meant to have a light
            // background, so it isn't part of the "make it pure black"
            // rework below.
            return {
                rgb565(247, 247, 250),  // bg
                rgb565(230, 231, 238),  // panel
                rgb565(214, 216, 227),  // panel2
                rgb565(24, 26, 46),     // text
                rgb565(37, 99, 235),    // accent (cobalt)
                rgb565(120, 124, 140),  // dim
                rgb565(150, 154, 170),  // hole
                rgb565(214, 64, 64),    // cursor
                rgb565(224, 226, 235),  // bar
                rgb565(200, 40, 40),    // warn
                rgb565(30, 150, 90),    // good
                "F7F7FA", "181A2E"
            };
        case App::Theme::Dark:
            // True black (0,0,0) panel background instead of the old
            // near-black (13,15,20) — the old value had a faint blue-grey
            // cast that read as "whitish"/washed out next to a real black
            // bezel. Text bumped to pure white for max contrast; the
            // panel/panel2 tiers stay a soft dark grey (not pure black)
            // so list selection and boxes still read as separate surfaces
            // instead of just vanishing into the background. Cursor moved
            // to a refined vivid pink/magenta (not a raw neon #ff00ff,
            // which is what makes accent colors look cheap on a display
            // like this).
            return {
                rgb565(0, 0, 0),        // bg — pure black
                rgb565(17, 17, 21),     // panel
                rgb565(30, 30, 36),     // panel2 (selection highlight)
                rgb565(255, 255, 255),  // text — pure white, max contrast
                rgb565(64, 200, 255),   // accent (vivid blue/cyan)
                rgb565(150, 158, 170),
                rgb565(100, 108, 122),
                rgb565(255, 60, 140),   // cursor (vivid pink)
                rgb565(0, 0, 0),        // bar — pure black, matches bg
                rgb565(255, 66, 66),    // warn (vivid red)
                rgb565(56, 224, 128),   // good (vivid green)
                "000000", "FFFFFF"
            };
        case App::Theme::Slate:
            // Premium default — was a deep slate-blue background; now
            // true black to match, keeping its signature warm amber
            // accent but with the same brightness/contrast pass as Dark:
            // pure white body text, a vivid red/green/pink set for
            // warn/good/cursor so status colors actually pop against
            // black instead of blending into a dark panel.
            return {
                rgb565(0, 0, 0),        // bg — pure black
                rgb565(16, 16, 20),     // panel
                rgb565(28, 28, 34),     // panel2
                rgb565(245, 247, 252),  // text — near-pure white
                rgb565(255, 179, 71),   // accent (refined amber/gold)
                rgb565(140, 148, 162),
                rgb565(90, 98, 114),
                rgb565(255, 64, 150),   // cursor (vivid pink)
                rgb565(0, 0, 0),        // bar — pure black
                rgb565(255, 72, 72),    // warn (vivid red)
                rgb565(64, 224, 140),   // good (vivid green)
                "000000", "F5F8FF"
            };
        default: // Classic — phosphor-green LCD calculator, now on true black
            return {
                rgb565(0, 0, 0),        // bg — pure black (was a dark green tint)
                rgb565(15, 22, 17),     // panel — faint green-black, keeps the phosphor identity
                rgb565(26, 38, 29),     // panel2
                rgb565(255, 224, 120),  // text — warm phosphor amber, boosted for contrast
                rgb565(255, 184, 64),   // accent
                rgb565(130, 158, 136),
                rgb565(95, 130, 102),
                rgb565(255, 255, 255),  // cursor — white
                rgb565(0, 0, 0),        // bar — pure black
                rgb565(255, 96, 80),    // warn (vivid red)
                rgb565(140, 235, 140),  // good (vivid green)
                "000000", "FFE078"
            };
    }
}

inline const char* themeName(App::Theme t) {
    switch (t) {
        case App::Theme::Light:  return "Light";
        case App::Theme::Dark:   return "Dark";
        case App::Theme::Slate:  return "Slate";
        default:                 return "Classic";
    }
}
