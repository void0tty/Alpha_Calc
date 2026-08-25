#pragma once
#include "Expr.h"
#include <M5GFX.h>

void setDrawTarget(M5Canvas* canvas);

struct Box {
    int16_t w = 0;
    int16_t h = 8;
    int16_t base = 8; // distance from top to baseline
};

struct Caret {
    std::vector<uint8_t> path;
    uint8_t col = 0;
};

// Cell metrics of the textbook renderer at its native scale (used for layout/scroll math).
static constexpr int16_t EXPR_CW = 12;
static constexpr int16_t EXPR_CH = 16;

Box measureExpr(const Expr& e);
void drawExpr(const Expr& e, int16_t x, int16_t y, const Caret* caret, bool blink,
              uint16_t text, uint16_t dim, uint16_t hole, uint16_t cursor);

// Returns top-left of the node at caret (for auto-scroll).
bool caretOrigin(const Expr& e, const Caret& c, int16_t originX, int16_t originY,
                 int16_t& outX, int16_t& outY, int16_t& outH);

String toWolfram(const Expr& e);
bool wolframReady(const Expr& e);
