#include "ExprRender.h"

static M5Canvas* C = nullptr;
void setDrawTarget(M5Canvas* canvas) { C = canvas; }

// Base GFX font is 6x8 px; we render everything at text-size 2 (12x16) so the
// display reads like an actual textbook instead of a debug console.
static constexpr int16_t CW = EXPR_CW;  // 12
static constexpr int16_t CH = EXPR_CH;  // 16

static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

static bool caretOn(const Caret* caret, const std::vector<uint8_t>& path) {
    if (!caret) return false;
    if (caret->path.size() != path.size()) return false;
    for (size_t i = 0; i < path.size(); i++) if (caret->path[i] != path[i]) return false;
    return true;
}

static Box measureLeaf(const String& s) {
    Box b;
    b.w = (int16_t)(s.length() * CW);
    if (b.w < 1) b.w = CW;
    b.h = CH;
    b.base = CH;
    return b;
}

Box measureExpr(const Expr& e) {
    Box b;
    switch (e.kind) {
        case Kind::Hole:
            b.w = 20; b.h = 24; b.base = 20;
            return b;
        case Kind::Number:
        case Kind::Symbol:
            return measureLeaf(e.s.length() ? e.s : String(" "));
        case Kind::Neg: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            b.w = CW + a.w; b.h = a.h; b.base = a.base;
            return b;
        }
        case Kind::Paren: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            // Only reserve the right-hand margin for a ")" glyph once the
            // bracket has actually been closed (see Expr::open) -- while
            // still open there's nothing drawn there to make room for.
            int rightMargin = e.open ? 0 : 8;
            b.w = 8 + a.w + rightMargin; b.h = a.h + 4; b.base = a.base + 2;
            return b;
        }
        case Kind::Abs: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            b.w = 8 + a.w + 8; b.h = a.h + 4; b.base = a.base + 2;
            return b;
        }
        case Kind::Add:
        case Kind::Sub:
        case Kind::Mul:
        case Kind::Rel:
        case Kind::List: {
            Box L = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box R = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            b.base = imax(L.base, R.base);
            b.h = b.base + imax(L.h - L.base, R.h - R.base);
            // Keep in sync with the draw-time gap below: a bare coefficient
            // join ("ax", "2x", "2xy") reserves only a 1px gap since it
            // draws no glyph; every other Mul (including anything touching
            // a compound factor -- sqrt(23)*24, (2+3)*4, sin(x)*2, ...)
            // reserves room for the dot like Add/Sub/Rel/List do for theirs.
            bool bareJoin = e.kind == Kind::Mul && isImplicitMulJoin(e);
            int gap = (e.kind == Kind::Mul && bareJoin) ? 1 : (CW + 4);
            b.w = L.w + gap + R.w;
            return b;
        }
        case Kind::Frac: {
            Box n = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box d = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            b.w = imax(n.w, d.w) + 10;
            b.h = n.h + 5 + d.h;
            b.base = n.h + 2;
            return b;
        }
        case Kind::Pow: {
            Box base = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box exp  = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            b.w = base.w + exp.w + 2;
            b.h = base.h + (exp.h > 8 ? exp.h - 8 : exp.h / 2);
            if (b.h < base.h + 8) b.h = base.h + 8;
            b.base = b.h - (base.h - base.base);
            return b;
        }
        case Kind::Sqrt: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            b.w = 16 + a.w + 4;
            b.h = a.h + 8;
            b.base = a.base + 6;
            return b;
        }
        case Kind::NthRoot: {
            Box idx = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box rad = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            b.w = 16 + imax(idx.w, (int16_t)8) + rad.w + 4;
            b.h = rad.h + 8 + 6;
            b.base = rad.base + 12;
            return b;
        }
        case Kind::Func: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            int lw = (int)strlen(funcLabel(e.s)) * CW;
            // "(" is always drawn right after the label; ")" only once the
            // call has actually been closed (see Expr::open) -- same
            // reserved-space convention as Kind::Paren just above.
            int rightMargin = e.open ? 0 : 8;
            b.w = lw + 8 + a.w + rightMargin;
            b.h = imax((int16_t)CH, a.h);
            b.base = imax((int16_t)CH, a.base);
            return b;
        }
        case Kind::Integral: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            int bodyH = imax(f.h, (int16_t)40);
            b.w = 22 + f.w + CW + v.w + 4;
            b.h = bodyH;
            b.base = bodyH * 2 / 3;
            return b;
        }
        case Kind::DefInt: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            Box lo = e.k.size() > 2 ? measureExpr(e.k[2]) : Box{};
            Box hi = e.k.size() > 3 ? measureExpr(e.k[3]) : Box{};
            int glyph = 40;
            b.w = 18 + imax(lo.w, hi.w) + 4 + f.w + CW + v.w + 4;
            b.h = hi.h + glyph + lo.h;
            b.base = hi.h + glyph * 2 / 3;
            return b;
        }
        case Kind::Deriv: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            int fracW = imax(CW, (int)(CW + v.w)) + 6;
            b.w = fracW + 6 + f.w;
            b.h = imax((int16_t)(CH + 5 + CH), f.h);
            b.base = imax((int16_t)(CH + 2), f.base);
            return b;
        }
        // Postfix operators: operand, then the glyph right after it -- the
        // mirror image of Kind::Neg's "glyph then operand".
        case Kind::Factorial:
        case Kind::Percent: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            b.w = a.w + CW; b.h = a.h; b.base = a.base;
            return b;
        }
        default:
            b.w = CW; b.h = CH; b.base = CH;
            return b;
    }
}

static void drawHole(int16_t x, int16_t y, uint16_t col, bool on, uint16_t cursor) {
    if (!C) return;
    C->drawRoundRect(x, y, 20, 22, 3, on ? cursor : col);
    C->drawRoundRect(x + 4, y + 4, 12, 14, 2, on ? cursor : col);
    if (on) C->fillRect(x + 6, y + 6, 8, 10, cursor);
}

static void drawStr(int16_t x, int16_t y, const String& s, uint16_t col) {
    if (!C) return;
    C->setTextSize(2);
    C->setTextColor(col);
    C->setCursor(x, y);
    C->print(s);
}

static void drawCaretBar(int16_t x, int16_t y, int16_t h, uint16_t cursor, bool blink) {
    if (!C || !blink) return;
    C->drawFastVLine(x, y, h, cursor);
    C->drawFastVLine(x + 1, y, h, cursor);
}

static void drawIntegralGlyph(int16_t x, int16_t y, int16_t h, uint16_t col) {
    if (!C) return;
    C->drawLine(x + 12, y + 2, x + 6, y + 10, col);
    C->drawLine(x + 13, y + 2, x + 7, y + 10, col);
    C->drawFastVLine(x + 8, y + 8, h - 16, col);
    C->drawFastVLine(x + 9, y + 8, h - 16, col);
    C->drawLine(x + 8, y + h - 10, x + 2, y + h - 4, col);
    C->drawLine(x + 9, y + h - 10, x + 3, y + h - 4, col);
}

// A gently curved "(" / ")" — a few short strokes standing in for a
// bezier curve — instead of a rounded-rectangle outline. The old
// drawRoundRect version read as a little pill/box on each side ("duidag
// wala" — two-legged) rather than a natural parenthesis.
static void drawParenGlyph(int16_t x, int16_t y, int16_t h, uint16_t col, bool right) {
    if (!C) return;
    int16_t xOuter = right ? x + 1 : x + 6;
    int16_t xUpper = right ? x + 5 : x + 2;
    int16_t xMid   = right ? x + 6 : x + 1;
    int16_t xLower = right ? x + 5 : x + 2;
    int16_t xBottom= right ? x + 1 : x + 6;
    int16_t y0 = y, y1 = y + h / 4, y2 = y + h / 2, y3 = y + h - h / 4, y4 = y + h;
    for (int16_t dx = 0; dx <= 1; dx++) {
        C->drawLine(xOuter + dx, y0, xUpper + dx, y1, col);
        C->drawLine(xUpper + dx, y1, xMid   + dx, y2, col);
        C->drawLine(xMid   + dx, y2, xLower + dx, y3, col);
        C->drawLine(xLower + dx, y3, xBottom+ dx, y4, col);
    }
}

static void drawExprRec(const Expr& e, int16_t x, int16_t y, std::vector<uint8_t>& path,
                        const Caret* caret, bool blink,
                        uint16_t text, uint16_t dim, uint16_t hole, uint16_t cursor) {
    if (!C) return;
    Box b = measureExpr(e);
    bool here = caretOn(caret, path);

    auto child = [&](uint8_t i, int16_t cx, int16_t cy) {
        path.push_back(i);
        if (i < e.k.size()) drawExprRec(e.k[i], cx, cy, path, caret, blink, text, dim, hole, cursor);
        path.pop_back();
    };

    switch (e.kind) {
        case Kind::Hole:
            drawHole(x, y + (b.h - 22) / 2, hole, here, cursor);
            return;
        case Kind::Number:
        case Kind::Symbol: {
            String s = e.s.length() ? e.s : String(" ");
            drawStr(x, y + b.base - CH, s, text);
            if (here) {
                int col = caret ? caret->col : s.length();
                if (col > (int)s.length()) col = s.length();
                drawCaretBar(x + col * CW, y + b.base - CH, CH, cursor, true);
            }
            return;
        }
        case Kind::Neg:
            drawStr(x, y + b.base - CH, "-", text);
            if (!e.k.empty()) child(0, x + CW, y + b.base - measureExpr(e.k[0]).base);
            break;
        case Kind::Paren: {
            drawParenGlyph(x, y, b.h, text, false);
            // The closing glyph only gets drawn -- and only once b.w
            // reserved room for it above -- after the bracket has
            // actually been closed with a typed ")".
            if (!e.open) drawParenGlyph(x + b.w - 7, y, b.h, text, true);
            if (!e.k.empty()) {
                Box a = measureExpr(e.k[0]);
                child(0, x + 8, y + b.base - a.base);
            }
            break;
        }
        case Kind::Abs:
            C->drawFastVLine(x + 2, y, b.h, text);
            C->drawFastVLine(x + 3, y, b.h, text);
            C->drawFastVLine(x + b.w - 4, y, b.h, text);
            C->drawFastVLine(x + b.w - 5, y, b.h, text);
            if (!e.k.empty()) {
                Box a = measureExpr(e.k[0]);
                child(0, x + 8, y + b.base - a.base);
            }
            break;
        case Kind::Add:
        case Kind::Sub:
        case Kind::Mul:
        case Kind::Rel:
        case Kind::List: {
            Box L = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box R = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            if (e.k.size() > 0) child(0, x, y + b.base - L.base);
            // Natural notation: juxtaposition already means multiplication
            // when every factor involved is a bare Number/Symbol ("ax",
            // "2x", "x2", "2xy"), so the dot only drops in that specific
            // case. The moment either side is a compound expression --
            // sqrt(23)*24, (2+3)*4, sin(x)*2, x^2*y -- the operator is
            // drawn explicitly, same as an ordinary 2*3, so multiplication
            // never silently vanishes from the display.
            bool bareJoin = e.kind == Kind::Mul && isImplicitMulJoin(e);
            int gap = CW + 4;
            if (e.kind == Kind::Mul && bareJoin) {
                gap = 1; // plain juxtaposition, e.g. "ax" or "2x"
            } else if (e.kind == Kind::Mul) {
                // A small "x" cross rather than a centered dot -- at this
                // pixel size a filled square dot sits low and small enough
                // to read as a decimal point at a glance (easy to confuse
                // "2\xC3\x972" with "2.2" next to real digits). A diagonal cross is
                // unambiguous and matches the "x" people write by hand for
                // multiplication.
                int mx = x + L.w + 2 + (CW - 8) / 2;
                int my = y + b.base - CH / 2 - 4;
                for (int16_t dxp = 0; dxp <= 1; dxp++) {
                    C->drawLine(mx + dxp, my, mx + dxp + 6, my + 8, dim);
                    C->drawLine(mx + dxp, my + 8, mx + dxp + 6, my, dim);
                }
            } else if (e.kind == Kind::Add || e.kind == Kind::Sub) {
                const char* op = e.kind == Kind::Add ? "+" : "-";
                drawStr(x + L.w + 2, y + b.base - CH, op, dim);
            } else if (e.kind == Kind::Rel || e.kind == Kind::List) {
                // e.s holds whichever glyph was actually typed (=, <, >
                // for Rel; , or ; for List) so it renders and round-trips
                // to Wolfram exactly as entered.
                drawStr(x + L.w + 2, y + b.base - CH, e.s.length() ? e.s : String("="), dim);
            }
            if (e.k.size() > 1) child(1, x + L.w + gap, y + b.base - R.base);
            break;
        }
        case Kind::Frac: {
            Box n = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box d = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            int nx = x + (b.w - n.w) / 2;
            int dx = x + (b.w - d.w) / 2;
            if (e.k.size() > 0) child(0, nx, y);
            C->drawFastHLine(x + 1, y + n.h + 2, b.w - 2, text);
            C->drawFastHLine(x + 1, y + n.h + 3, b.w - 2, text);
            if (e.k.size() > 1) child(1, dx, y + n.h + 5);
            break;
        }
        case Kind::Pow: {
            Box base = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box exp  = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            if (e.k.size() > 0) child(0, x, y + b.h - base.h);
            if (e.k.size() > 1) child(1, x + base.w + 2, y);
            break;
        }
        case Kind::Sqrt: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            int gx = x;
            C->drawLine(gx, y + b.h - 8, gx + 5, y + b.h - 3, text);
            C->drawLine(gx + 5, y + b.h - 3, gx + 12, y + 2, text);
            C->drawFastHLine(gx + 12, y + 2, a.w + 6, text);
            C->drawFastHLine(gx + 12, y + 3, a.w + 6, text);
            if (!e.k.empty()) child(0, x + 16, y + 6);
            break;
        }
        case Kind::NthRoot: {
            Box idx = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box rad = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            if (e.k.size() > 0) child(0, x, y);
            int gx = x + idx.w;
            C->drawLine(gx, y + b.h - 8, gx + 5, y + b.h - 3, text);
            C->drawLine(gx + 5, y + b.h - 3, gx + 12, y + 7, text);
            C->drawFastHLine(gx + 12, y + 7, rad.w + 6, text);
            if (e.k.size() > 1) child(1, gx + 16, y + 11);
            break;
        }
        case Kind::Func: {
            const char* lab = funcLabel(e.s);
            drawStr(x, y + b.base - CH, lab, text);
            int lw = (int)strlen(lab) * CW;
            drawParenGlyph(x + lw, y, b.h, text, false);
            // Same convention as Kind::Paren: the closing glyph only gets
            // drawn -- and only once b.w reserved room for it above --
            // once the call has actually been closed with a typed ")".
            if (!e.open) drawParenGlyph(x + b.w - 7, y, b.h, text, true);
            if (!e.k.empty()) {
                Box a = measureExpr(e.k[0]);
                child(0, x + lw + 8, y + b.base - a.base);
            }
            break;
        }
        case Kind::Integral: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            drawIntegralGlyph(x, y, b.h, text);
            if (e.k.size() > 0) child(0, x + 22, y + (b.h - f.h) / 2);
            drawStr(x + 22 + f.w + 2, y + b.base - CH, "d", dim);
            if (e.k.size() > 1) child(1, x + 22 + f.w + 2 + CW, y + b.base - v.base);
            break;
        }
        case Kind::DefInt: {
            Box f  = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v  = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            Box lo = e.k.size() > 2 ? measureExpr(e.k[2]) : Box{};
            Box hi = e.k.size() > 3 ? measureExpr(e.k[3]) : Box{};
            int glyphH = 40;
            int gx = x + imax(lo.w, hi.w) + 2;
            if (e.k.size() > 3) child(3, x, y);
            drawIntegralGlyph(gx, y + hi.h, glyphH, text);
            if (e.k.size() > 2) child(2, x, y + hi.h + glyphH - lo.h);
            int bx = gx + 22;
            int by = y + hi.h + (glyphH - f.h) / 2;
            if (e.k.size() > 0) child(0, bx, by);
            drawStr(bx + f.w + 2, y + b.base - CH, "d", dim);
            if (e.k.size() > 1) child(1, bx + f.w + 2 + CW, y + b.base - v.base);
            break;
        }
        case Kind::Deriv: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            int fracW = imax(CW, (int)(CW + v.w)) + 6;
            drawStr(x + (fracW - CW) / 2, y, "d", text);
            C->drawFastHLine(x, y + CH + 2, fracW, text);
            C->drawFastHLine(x, y + CH + 3, fracW, text);
            drawStr(x + 1, y + CH + 5, "d", dim);
            if (e.k.size() > 1) child(1, x + 1 + CW, y + CH + 5);
            if (e.k.size() > 0) child(0, x + fracW + 6, y + b.base - f.base);
            break;
        }
        case Kind::Factorial:
        case Kind::Percent: {
            Box a = e.k.empty() ? Box{} : measureExpr(e.k[0]);
            if (!e.k.empty()) child(0, x, y + b.base - a.base);
            drawStr(x + a.w, y + b.base - CH, e.kind == Kind::Factorial ? "!" : "%", text);
            break;
        }
        default:
            break;
    }

    // Container kinds (everything except Hole/Number/Symbol, which handle
    // their own caret above) never used to render any caret indicator for
    // "caret.path points exactly at this node" — so once navigation ran
    // out of room to descend into a child, the cursor would just vanish
    // instead of showing where it actually is. col==0 means "before this
    // whole sub-expression" (left edge); col>=1 (set by moveRight() when
    // it can't move further right) means "after" it (right edge).
    if (here && e.kind != Kind::Hole && e.kind != Kind::Number && e.kind != Kind::Symbol) {
        int16_t cx = (caret && caret->col > 0) ? (x + b.w) : x;
        drawCaretBar(cx, y + b.base - CH, CH, cursor, true);
    }
}

void drawExpr(const Expr& e, int16_t x, int16_t y, const Caret* caret, bool blink,
              uint16_t text, uint16_t dim, uint16_t hole, uint16_t cursor) {
    std::vector<uint8_t> path;
    drawExprRec(e, x, y, path, caret, blink, text, dim, hole, cursor);
}

static bool originRec(const Expr& e, const Caret& c, std::vector<uint8_t>& path,
                      int16_t x, int16_t y, int16_t& outX, int16_t& outY, int16_t& outH) {
    Box b = measureExpr(e);
    if (caretOn(&c, path)) {
        outX = x; outY = y; outH = b.h;
        // Number/Symbol leaves hold their own multi-character text and the
        // caret can sit anywhere inside it (c.col), not just at the left
        // edge -- without this, typing more digits/letters into the same
        // token never advances the reported caret x, so the auto-scroll
        // logic in drawHome() never triggers and the token just grows off
        // the right edge of the clipped box while staying visually stuck.
        if (e.kind == Kind::Number || e.kind == Kind::Symbol) {
            int len = (int)e.s.length();
            int col = c.col;
            if (col > len) col = len;
            if (col < 0) col = 0;
            outX = x + col * CW;
        }
        return true;
    }
    auto go = [&](uint8_t i, int16_t cx, int16_t cy) -> bool {
        path.push_back(i);
        bool hit = (i < e.k.size()) && originRec(e.k[i], c, path, cx, cy, outX, outY, outH);
        path.pop_back();
        return hit;
    };

    switch (e.kind) {
        case Kind::Neg:
            return !e.k.empty() && go(0, x + CW, y + b.base - measureExpr(e.k[0]).base);
        case Kind::Paren:
            return !e.k.empty() && go(0, x + 8, y + b.base - measureExpr(e.k[0]).base);
        case Kind::Abs:
            return !e.k.empty() && go(0, x + 8, y + b.base - measureExpr(e.k[0]).base);
        case Kind::Add: case Kind::Sub: case Kind::Mul: case Kind::Rel: case Kind::List: {
            Box L = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box R = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            bool bareJoin = e.kind == Kind::Mul && isImplicitMulJoin(e);
            int gap = (e.kind == Kind::Mul && bareJoin) ? 1 : (CW + 4);
            if (e.k.size() > 0 && go(0, x, y + b.base - L.base)) return true;
            if (e.k.size() > 1 && go(1, x + L.w + gap, y + b.base - R.base)) return true;
            return false;
        }
        case Kind::Frac: {
            Box n = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box d = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            if (e.k.size() > 0 && go(0, x + (b.w - n.w) / 2, y)) return true;
            if (e.k.size() > 1 && go(1, x + (b.w - d.w) / 2, y + n.h + 5)) return true;
            return false;
        }
        case Kind::Pow: {
            Box base = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            if (e.k.size() > 0 && go(0, x, y + b.h - base.h)) return true;
            if (e.k.size() > 1 && go(1, x + base.w + 2, y)) return true;
            return false;
        }
        case Kind::Sqrt:
            return !e.k.empty() && go(0, x + 16, y + 6);
        case Kind::NthRoot: {
            Box idx = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            if (e.k.size() > 0 && go(0, x, y)) return true;
            if (e.k.size() > 1 && go(1, x + idx.w + 16, y + 11)) return true;
            return false;
        }
        case Kind::Func: {
            int lw = (int)strlen(funcLabel(e.s)) * CW;
            if (!e.k.empty()) {
                Box a = measureExpr(e.k[0]);
                return go(0, x + lw + 8, y + b.base - a.base);
            }
            return false;
        }
        case Kind::Integral: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            if (e.k.size() > 0 && go(0, x + 22, y + (b.h - f.h) / 2)) return true;
            if (e.k.size() > 1 && go(1, x + 22 + f.w + 2 + CW, y + b.base - v.base)) return true;
            return false;
        }
        case Kind::DefInt: {
            Box f  = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v  = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            Box lo = e.k.size() > 2 ? measureExpr(e.k[2]) : Box{};
            Box hi = e.k.size() > 3 ? measureExpr(e.k[3]) : Box{};
            int glyphH = 40;
            int gx = x + imax(lo.w, hi.w) + 2;
            if (e.k.size() > 3 && go(3, x, y)) return true;
            if (e.k.size() > 2 && go(2, x, y + hi.h + glyphH - lo.h)) return true;
            int bx = gx + 22;
            if (e.k.size() > 0 && go(0, bx, y + hi.h + (glyphH - f.h) / 2)) return true;
            if (e.k.size() > 1 && go(1, bx + f.w + 2 + CW, y + b.base - v.base)) return true;
            return false;
        }
        case Kind::Deriv: {
            Box f = e.k.size() > 0 ? measureExpr(e.k[0]) : Box{};
            Box v = e.k.size() > 1 ? measureExpr(e.k[1]) : Box{};
            int fracW = imax(CW, (int)(CW + v.w)) + 6;
            if (e.k.size() > 1 && go(1, x + 1 + CW, y + CH + 5)) return true;
            if (e.k.size() > 0 && go(0, x + fracW + 6, y + b.base - f.base)) return true;
            return false;
        }
        case Kind::Factorial:
        case Kind::Percent:
            return !e.k.empty() && go(0, x, y + b.base - measureExpr(e.k[0]).base);
        default:
            return false;
    }
}

bool caretOrigin(const Expr& e, const Caret& c, int16_t originX, int16_t originY,
                 int16_t& outX, int16_t& outY, int16_t& outH) {
    std::vector<uint8_t> path;
    return originRec(e, c, path, originX, originY, outX, outY, outH);
}

// ---- Wolfram|Alpha query text -------------------------------------------
// Kept as plain, unambiguous natural-language-ish math so the free-text
// parser resolves it the same way every time (no stray parens it has to
// silently discard, no "d(x)" forms it may misread).

static bool isAtom(const Expr& e) {
    return e.kind == Kind::Number || e.kind == Kind::Symbol || e.kind == Kind::Hole
        || e.kind == Kind::Paren || e.kind == Kind::Func || e.kind == Kind::Abs
        || e.kind == Kind::Sqrt || e.kind == Kind::NthRoot;
}

static String wrapIfNeeded(const Expr& e, const String& s) {
    return isAtom(e) ? s : ("(" + s + ")");
}

String toWolfram(const Expr& e) {
    auto kid = [&](size_t i) -> String {
        if (i >= e.k.size()) return String("1");
        return toWolfram(e.k[i]);
    };
    auto kidW = [&](size_t i) -> String {
        if (i >= e.k.size()) return String("1");
        return wrapIfNeeded(e.k[i], toWolfram(e.k[i]));
    };
    switch (e.kind) {
        case Kind::Hole: return "";
        case Kind::Number: return e.s.length() ? e.s : "0";
        case Kind::Symbol: {
            if (e.s == "p" || e.s == "pi" || e.s == "\xCF\x80") return "pi";
            if (e.s == "e") return "e";
            if (e.s == "oo" || e.s == "inf") return "infinity";
            return e.s;
        }
        case Kind::Add: return kidW(0) + " + " + kidW(1);
        case Kind::Sub: return kidW(0) + " - " + kidW(1);
        // Space-separated implicit multiplication ("a x", "2 x") instead of
        // "a*x" — this is Wolfram|Alpha's own natural notation, and it's
        // what avoids the extra grouping parens the "*" form sometimes
        // triggers in typeset result pods (e.g. ln(a*x+x) coming back
        // wrapped as ln((a x)+x) instead of the plain ln(a x + x) you'd get
        // from typing it the natural way).
        //
        // BUT: "symbol (...)" — a bare letter immediately followed by a
        // space and an open paren — is exactly the shape Wolfram's
        // free-form parser reads as a *function call*, not multiplication
        // (e.g. typing "l", "n", "(", "a", "x", "+", "c", ")" naturally,
        // one key at a time — no fn+L shortcut — builds the tree
        // Mul(l, Paren(Mul(n, Mul(a, Add(x,c))))), and rendering every
        // implicit-multiplication boundary with a space produced
        // "l (n (a (x + c)))", which Wolfram silently reinterprets as the
        // nested calls l(n(a(x+c))) instead of the intended l*n*(a*x+c)).
        // Whenever the right-hand factor's own text opens with "(" —
        // Paren, Frac, or NthRoot all render that way — switch to an
        // explicit "*" for just that boundary. "*" is always valid
        // multiplication syntax, so this never changes meaning; it only
        // removes the ambiguity, and every other "a x" / "2 x" spacing
        // elsewhere is untouched.
        case Kind::Mul: {
            String ls = kidW(0);
            String rs = kidW(1);
            if (rs.length() && rs[0] == '(') return ls + "*" + rs;
            return ls + " " + rs;
        }
        case Kind::Frac: return "(" + kid(0) + ")/(" + kid(1) + ")";
        case Kind::Pow: return kidW(0) + "^(" + kid(1) + ")";
        case Kind::Sqrt: return "sqrt(" + kid(0) + ")";
        case Kind::NthRoot: return "(" + kid(1) + ")^(1/(" + kid(0) + "))";
        case Kind::Func: {
            String n = e.s;
            if (n == "log") n = "log10";
            return n + "(" + kid(0) + ")";
        }
        case Kind::Abs: return "abs(" + kid(0) + ")";
        case Kind::Neg: return "-" + kidW(0);
        case Kind::Paren: return "(" + kid(0) + ")";
        case Kind::Integral: {
            String v = kid(1);
            return "integrate (" + kid(0) + ") d" + v;
        }
        case Kind::DefInt: {
            String v = kid(1);
            return "integrate (" + kid(0) + ") d" + v + " from (" + kid(2) + ") to (" + kid(3) + ")";
        }
        case Kind::Deriv:
            return "d/d" + kid(1) + " (" + kid(0) + ")";
        case Kind::Rel:
            // Unwrapped: "=" (and "<"/">") are unambiguous relative to
            // anything that can sit on either side, so no defensive parens
            // are needed the way Mul/Pow's kidW() needs them.
            return kid(0) + " " + (e.s.length() ? e.s : String("=")) + " " + kid(1);
        // Chains flatten naturally since List(List(a,b),c) just recurses --
        // same trick Add/Sub already rely on for "a+b+c".
        case Kind::List:
            return kid(0) + (e.s == ";" ? "; " : ", ") + kid(1);
        case Kind::Factorial:
            return kidW(0) + "!";
        case Kind::Percent:
            return kidW(0) + "%";
        default:
            return "";
    }
}

static bool readyRec(const Expr& e) {
    if (e.kind == Kind::Hole) return false;
    if ((e.kind == Kind::Number || e.kind == Kind::Symbol) && e.s.length() == 0) return false;
    for (const auto& c : e.k) if (!readyRec(c)) return false;
    return true;
}

bool wolframReady(const Expr& e) {
    if (e.kind == Kind::Hole) return false;
    return readyRec(e);
}
