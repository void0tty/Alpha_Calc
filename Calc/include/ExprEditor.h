#pragma once
#include "Expr.h"
#include "ExprRender.h"

class ExprEditor {
public:
    Expr root = Expr::hole();
    Caret caret;

    void clear();
    void typeChar(char c);
    void backspace();
    void moveLeft();
    void moveRight();
    void moveUp();   // numerator / exponent / upper bound
    void moveDown(); // denominator / base / lower bound
    void nextHole();
    void prevHole();

    void wrapFrac();
    void wrapPow();
    void wrapSqrt();
    void wrapNthRoot();
    void wrapFunc(const String& name);
    void wrapAbs();
    void wrapParen();
    void wrapNeg();
    void insertIntegral(bool definite);
    void insertDeriv();
    void insertPi();
    void insertInf();
    void insertE();

    Expr* node();
    const Expr* node() const;

private:
    // Paths (recorded at the moment "(" was typed) of every currently-open
    // Kind::Paren, most recently opened last -- see wrapParen() and
    // closeNearestOpenParen()/absorbIntoParen() in ExprEditor.cpp for how
    // this enables retroactively grouping already-typed content the caret
    // has since navigated across (real-calculator "type (, arrow across
    // what you want inside, type )" editing).
    std::vector<std::vector<uint8_t>> openParenStack;

    Expr* nodeAt(Expr& e, const std::vector<uint8_t>& path);
    void replaceCurrent(Expr n);
    void insertOp(Kind k, const String& sym = "");
    void insertChainWrap(Kind k, const String& sym, bool crossRel);
    std::vector<uint8_t> climbOpenTail(const std::vector<uint8_t>& from, bool crossRel, int minPrec = 0);
    void wrapPostfix(Kind k);
    Expr* freshFactorSlot();
    void closeNearestOpenParen();
    bool absorbIntoParen(const std::vector<uint8_t>& parenPath);
    bool reopenTarget(std::vector<uint8_t>& out);
    void collectHoles(Expr& e, std::vector<uint8_t>& path, std::vector<std::vector<uint8_t>>& out);
    void landOn(const std::vector<uint8_t>& path);
};
