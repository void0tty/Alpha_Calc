#pragma once
#include <Arduino.h>
#include <vector>

enum class Kind : uint8_t {
    Hole,
    Number,
    Symbol,   // x, y, n, a... or pi/e/inf via flags in s
    Add,
    Sub,
    Mul,
    Frac,
    Pow,
    Sqrt,
    NthRoot,
    Func,     // s holds sin/cos/tan/asin/acos/atan/ln/log
    Abs,
    Neg,
    Paren,
    Integral, // k[0] integrand, k[1] var
    DefInt,   // k[0] integrand, k[1] var, k[2] lo, k[3] hi
    Deriv,    // k[0] expr, k[1] var
    Rel,      // k[0] lhs, k[1] rhs; s holds "=" / "<" / ">"
    List,     // k[0] item, k[1] item; s holds "," or ";" -- chains just
              // like Add/Sub do, so "a, b, c" is List(List(a,b),c)
    Factorial,// k[0] operand -- postfix "!"
    Percent   // k[0] operand -- postfix "%"
};

struct Expr {
    Kind kind = Kind::Hole;
    String s;
    std::vector<Expr> k;
    // Kind::Paren and Kind::Func: true while the closing ")" hasn't been
    // typed yet, so the renderer draws just the opening glyph ("(" for
    // Paren, "name(" for Func) and measureExpr/drawExpr don't reserve
    // space for a ")" that isn't there -- brackets (typed "(" or a
    // function template like "cos(") are opened automatically but only
    // visually CLOSED by actually typing ")" (see ExprEditor::typeChar
    // and closeNearestOpenParen), never auto-paired the instant they're
    // created. Irrelevant for every other Kind. Structurally the node
    // always has its child(ren) regardless of this flag, so
    // solving/toWolfram output is unaffected either way.
    bool open = false;

    static Expr hole();
    static Expr num(const String& n);
    static Expr sym(const String& n);
    static Expr bin(Kind knd, Expr a, Expr b);
    static Expr unary(Kind knd, Expr a);
    static Expr func(const String& name, Expr arg);
    static Expr frac(Expr n, Expr d);
    static Expr pow(Expr b, Expr e);
    static Expr integral(Expr f, Expr v);
    static Expr defint(Expr f, Expr v, Expr a, Expr b);
    static Expr deriv(Expr f, Expr v);

    bool isHole() const { return kind == Kind::Hole; }
    bool isEmpty() const;
    bool isPrimary() const;
};

bool isOp(Kind k);
int arity(Kind k);
const char* funcLabel(const String& name);

// True when a Mul node is a bare coefficient-style juxtaposition ("2x",
// "xy", "2xy") that should render with no visible operator between its
// factors, natural-notation style. False for anything else multiplication
// touches -- sqrt(23)*24, (2+3)*4, sin(x)*2, x^2*y, and so on -- which all
// get an explicit multiplication dot so the operator never silently
// disappears. A single factor only reads as "bare" when it's a plain
// Number or Symbol, or itself a nested bare join ("2xy" is
// Mul(Mul(2,x), y)); shared by the editor (caret navigation/insertion) and
// the renderer so they always agree on which joins are dot-less.
bool isImplicitMulJoin(const Expr& e);
