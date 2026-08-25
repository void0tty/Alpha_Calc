#include "ExprEditor.h"

// The differential variable of an integral (the "x" in "dx") is a fixed
// marker, not an operand a real calculator lets you casually arrow into —
// stepping right past the integrand should exit the whole integral, not
// wander into "dx" first. Skip it during ordinary Left/Right tree walks;
// it stays reachable deliberately via Up/Down (see moveUp/moveDown) so it
// can still be edited when someone actually wants to change the variable.
static bool isNavSkipped(Kind parentKind, uint8_t idx) {
    if (parentKind == Kind::Integral && idx == 1) return true;
    if (parentKind == Kind::DefInt && idx == 1) return true;
    return false;
}

// Highest child index of p that Left/Right travel is allowed to land on,
// or -1 if p has no navigable children.
static int lastNavIdx(const Expr* p) {
    for (int i = (int)p->k.size() - 1; i >= 0; i--) {
        if (!isNavSkipped(p->kind, (uint8_t)i)) return i;
    }
    return -1;
}

// Lowest child index >= from that Left/Right travel may land on, or -1.
static int firstNavIdx(const Expr* p, int from = 0) {
    for (int i = from; i < (int)p->k.size(); i++) {
        if (!isNavSkipped(p->kind, (uint8_t)i)) return i;
    }
    return -1;
}

// A plain-juxtaposition Mul ("hx", "hgfsfgd", ...) draws its two children
// flush against each other with a 1px gap and no operator glyph of its
// own (see ExprRender's gap==1 case, used whenever the two sides aren't
// both plain numbers) -- so this node's own left/right edge sits at the
// exact same on-screen pixel as its first/last child's own edge. Left/
// Right must never treat that edge as a stop in its own right: doing so
// silently doubles the number of keypresses needed to walk across an
// implicit-multiplication run like a typed variable name, since every
// other press just re-labels the same on-screen position (bubbling
// into/out of this node) instead of actually moving the caret.
static bool isPlainMulJoin(const Expr* p) {
    if (!p) return false;
    return isImplicitMulJoin(*p);
}

// Standard arithmetic precedence for the chain-forming binary kinds, used
// by climbOpenTail below to decide how far a newly typed operator should
// climb before wrapping. Add/Sub bind loosest, Mul binds tighter; anything
// not part of this ladder (e.g. Rel, List) doesn't participate.
static int chainPrecedence(Kind k) {
    switch (k) {
        case Kind::Add:
        case Kind::Sub: return 1;
        case Kind::Mul: return 2;
        default:        return 0;
    }
}

// Every +/-/*/=/, wraps the *entire* existing tree one level deeper (see
// climbOpenTail below), and the textbook renderer recurses once per tree
// level for every redraw -- so nothing stops an equation typed long enough
// from nesting past whatever stack the render call happens to have. This
// is a last-ditch guard, independent of how big that stack is: once the
// left-hand side being wrapped is already this deep, further chaining
// operators are ignored instead of growing the tree further. Comfortably
// past any equation a person would type by hand on a physical keyboard.
static constexpr int kMaxExprDepth = 160;

static int treeDepth(const Expr& e) {
    int m = 0;
    for (const auto& c : e.k) {
        int d = treeDepth(c);
        if (d > m) m = d;
    }
    return m + 1;
}

Expr* ExprEditor::nodeAt(Expr& e, const std::vector<uint8_t>& path) {
    Expr* n = &e;
    for (uint8_t i : path) {
        if (i >= n->k.size()) break;
        n = &n->k[i];
    }
    return n;
}

Expr* ExprEditor::node() { return nodeAt(root, caret.path); }
const Expr* ExprEditor::node() const {
    return const_cast<ExprEditor*>(this)->nodeAt(const_cast<Expr&>(root), caret.path);
}

void ExprEditor::clear() {
    root = Expr::hole();
    caret.path.clear();
    caret.col = 0;
    openParenStack.clear();
}

void ExprEditor::replaceCurrent(Expr n) {
    *node() = std::move(n);
}

void ExprEditor::typeChar(char c) {
    Expr* n = node();
    if ((c >= '0' && c <= '9') || c == '.') {
        if (n->kind == Kind::Hole) {
            *n = Expr::num(String(c));
            caret.col = 1;
            return;
        }
        if (n->kind == Kind::Number) {
            if (c == '.' && n->s.indexOf('.') >= 0) return;
            if (caret.col > n->s.length()) caret.col = n->s.length();
            n->s = n->s.substring(0, caret.col) + c + n->s.substring(caret.col);
            caret.col++;
            return;
        }
        if (n->kind == Kind::Symbol) {
            Expr mul = Expr::bin(Kind::Mul, *n, Expr::num(String(c)));
            *n = mul;
            caret.path.push_back(1);
            caret.col = 1;
            return;
        }
        return;
    }

    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
        char lc = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
        String v(lc);
        if (n->kind == Kind::Hole) {
            *n = Expr::sym(v);
            caret.col = 1;
            return;
        }
        if (n->kind == Kind::Number || n->kind == Kind::Symbol) {
            Expr mul = Expr::bin(Kind::Mul, *n, Expr::sym(v));
            *n = mul;
            caret.path.push_back(1);
            caret.col = 1;
            return;
        }
        return;
    }

    if (c == '+') insertOp(Kind::Add);
    else if (c == '-') {
        if (n->isHole() || (n->kind == Kind::Number && n->s.length() == 0)) wrapNeg();
        else insertOp(Kind::Sub);
    } else if (c == '*' || c == ' ') insertOp(Kind::Mul);
    else if (c == '/') wrapFrac();
    else if (c == '^') wrapPow();
    else if (c == '(') wrapParen();
    else if (c == ')') closeNearestOpenParen();
    // Relations, for typing equations/inequalities directly ("x^2+3x=5",
    // "x<10") instead of only bare expressions.
    else if (c == '=') insertChainWrap(Kind::Rel, "=", false);
    else if (c == '<') insertChainWrap(Kind::Rel, "<", false);
    else if (c == '>') insertChainWrap(Kind::Rel, ">", false);
    // Comma/semicolon chain multiple expressions or equations together
    // ("x+y=5, x-y=1") the same way Wolfram|Alpha's own input reads a
    // list -- built by chaining just like +/-/* do, so no new navigation
    // logic was needed for it.
    else if (c == ',') insertChainWrap(Kind::List, ",", true);
    else if (c == ';') insertChainWrap(Kind::List, ";", true);
    // Postfix: apply to whatever's already at the caret ("5!", "20%"),
    // there's nothing to fill in afterward so the caret just lands right
    // after the result, same spot moveRight() would leave it.
    else if (c == '!') wrapPostfix(Kind::Factorial);
    else if (c == '%') wrapPostfix(Kind::Percent);
}

// Walks up from a caret path while each step is leaving a position a
// following +/-/* (or "=" / ",") should *close* rather than nest inside:
//   - the right-hand (index 1) side of an Add/Sub/Mul link -- the
//     "still-open tail" of a running sum/product (see insertChainWrap's
//     original comment below for why this matters for "=" and ","). Which
//     links actually count as "still open" for the *incoming* operator
//     depends on precedence, via minPrec (see below) -- a lower-precedence
//     link should be closed by anything, but a higher-precedence link
//     should only be closed by an operator of that precedence or looser,
//     never by something that binds even tighter.
//   - crossRel additionally lets the walk continue out through an
//     existing "=" too (a whole equation is one comma-item).
//   - a Pow's exponent (index 1) -- a real calculator's exponent box is a
//     capped, single-slot field: once something has been typed there,
//     typing +/-/* should close the exponent and continue at the level
//     the whole power sits at ("sin(x)^2 + cos(x)"), not grow inside the
//     superscript itself ("sin(x)^(2+cos(x))"). Without this, finishing
//     an exponent and then typing "+" silently buries everything typed
//     afterward inside that exponent instead of adding a sibling term.
//
// minPrec is the incoming operator's own chainPrecedence(): the walk only
// climbs through an Add/Sub/Mul link whose precedence is >= minPrec. This
// is what keeps "*" from reaching past a looser "+/-" link it's sitting
// inside of -- typing "23+22+sqrt23*24" must attach the "*24" to "sqrt23"
// alone, not swap in and multiply the whole running sum by 24. "+"/"-"
// pass their own precedence (1), which is <= Mul's (2), so they still
// climb through a Mul tail same as before and correctly close a running
// product before adding the next term. Callers that always want to climb
// through every Add/Sub/Mul link regardless of precedence (insertChainWrap,
// for "=" and ",", which bind looser than all of them) pass minPrec 0.
std::vector<uint8_t> ExprEditor::climbOpenTail(const std::vector<uint8_t>& from, bool crossRel, int minPrec) {
    std::vector<uint8_t> p = from;
    while (!p.empty()) {
        uint8_t idx = p.back();
        std::vector<uint8_t> parentPath(p.begin(), p.end() - 1);
        Expr* parent = nodeAt(root, parentPath);
        bool isChainKind = parent->kind == Kind::Add || parent->kind == Kind::Sub
                         || parent->kind == Kind::Mul;
        bool chainTail = idx == 1 && (
            (isChainKind && chainPrecedence(parent->kind) >= minPrec)
            || (crossRel && parent->kind == Kind::Rel));
        bool powExponent = parent->kind == Kind::Pow && idx == 1;
        if (!chainTail && !powExponent) break;
        p = parentPath;
    }
    return p;
}

// Typing "(" (or any operator/template wrap) while the caret sits INSIDE
// an already-typed multi-character Number ("23" with the caret sitting
// between "2" and "3") used to always act on the *whole* token no matter
// where the caret actually was -- caret.col was only ever used for text
// editing within Number/Symbol, never consulted by insertOp/insertChainWrap
// or any of the wrap* functions, all of which just grab node() in full. So
// e.g. trying to retroactively bracket only part of a number typed earlier
// (turning "23" into "(2)3") instead always produced "(23)": there was no
// way to address "just the part before the caret" as its own thing.
//
// Splits *n (a Number/Symbol, at caret.col) into two sibling leaves glued
// by an implicit-multiplication Mul -- left keeping everything before the
// caret, right keeping everything from the caret onward -- and repoints n
// at the left piece, which is what an insertion should actually apply to
// (the caret was sitting right after it, the same "just finished typing
// this" position node() already handles correctly for a whole token).
// Returns false (no split needed/possible) when the caret is at either
// edge already, or n isn't a splittable leaf. Called at the top of every
// insertion point in this file so the same caret-anywhere flexibility
// applies uniformly, not just to "(".
static bool splitLeafAtCaret(Expr*& n, Caret& caret) {
    if ((n->kind != Kind::Number && n->kind != Kind::Symbol)) return false;
    if (caret.col <= 0 || caret.col >= (int)n->s.length()) return false;
    String left = n->s.substring(0, caret.col);
    String right = n->s.substring(caret.col);
    Expr leftExpr; leftExpr.kind = n->kind; leftExpr.s = left;
    Expr rightExpr; rightExpr.kind = n->kind; rightExpr.s = right;
    *n = Expr::bin(Kind::Mul, leftExpr, rightExpr);
    caret.path.push_back(0);
    n = &n->k[0];
    caret.col = (int)left.length();
    return true;
}

void ExprEditor::insertOp(Kind k, const String& sym) {
    Expr* n0 = node();
    splitLeafAtCaret(n0, caret);
    std::vector<uint8_t> p = climbOpenTail(caret.path, false, chainPrecedence(k));
    Expr* n = nodeAt(root, p);
    Expr left = *n;
    if (left.isHole() && k != Kind::Sub) return;
    if (treeDepth(left) >= kMaxExprDepth) return;
    Expr e = Expr::bin(k, left, Expr::hole());
    e.s = sym;
    *n = e;
    p.push_back(1);
    caret.path = p;
    caret.col = 0;
}

// "=" and "," bind *looser* than +, -, *, so typing straight through
// "x+y=24" needs to wrap the whole running sum ("x+y") in the new "="
// node, not just whatever the caret happens to be sitting on (the last
// term typed, "y" -- insertOp()'s plain "wrap the current node" behavior
// is correct for same-precedence chaining like +/-/*, but would otherwise
// produce "x + (y = 24)" here instead of "(x + y) = 24"). crossRel
// additionally lets "," walk out through an existing "=" too (a whole
// equation is one comma-item), while "=" itself stops at Add/Sub/Mul so
// it can't swallow an equation that was already closed off by an earlier
// ",". See climbOpenTail() above for the shared walk-up logic.
void ExprEditor::insertChainWrap(Kind k, const String& sym, bool crossRel) {
    Expr* n0 = node();
    splitLeafAtCaret(n0, caret);
    std::vector<uint8_t> p = climbOpenTail(caret.path, crossRel);
    Expr* n = nodeAt(root, p);
    if (n->isHole()) return;
    Expr left = *n;
    if (treeDepth(left) >= kMaxExprDepth) return;
    Expr e = Expr::bin(k, left, Expr::hole());
    e.s = sym;
    *n = e;
    p.push_back(1);
    caret.path = p;
    caret.col = 0;
}

void ExprEditor::wrapPostfix(Kind k) {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    if (n->isHole()) return; // nothing typed yet to factorial/percent-ify
    Expr inner = *n;
    *n = Expr::unary(k, inner);
    caret.col = 1; // "after" the whole wrapped expression, like moveRight() leaves it
}

// A real calculator's √/sin/cos/abs buttons always start a blank
// template ready for fresh input -- they never retroactively swallow
// whatever was just typed before them (unlike "/" and "^", where using
// the already-typed preceding value as the numerator/base genuinely IS
// how a real calculator's ÷ and ^ keys behave, so wrapFrac/wrapPow below
// are intentionally unchanged). Returns the Hole slot the caller should
// now overwrite with its template: either the caret's current position
// directly (already an empty Hole -- nothing to preserve), or a freshly
// inserted Mul(existing-content, HOLE)'s new second slot, with the caret
// already repointed at it. Splits a mid-token Number/Symbol at the caret
// first, same as every other insertion point in this file.
Expr* ExprEditor::freshFactorSlot() {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    n = node();
    if (n->isHole()) return n;
    std::vector<uint8_t> p = climbOpenTail(caret.path, false, chainPrecedence(Kind::Mul));
    Expr* left = nodeAt(root, p);
    if (left->isHole()) return left;
    Expr leftCopy = *left;
    *left = Expr::bin(Kind::Mul, leftCopy, Expr::hole());
    caret.path = p;
    caret.path.push_back(1);
    caret.col = 0;
    return &left->k[1];
}

void ExprEditor::wrapFrac() {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    Expr e = Expr::frac(*n, Expr::hole());
    *n = e;
    caret.path.push_back(1);
    caret.col = 0;
}

void ExprEditor::wrapPow() {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    Expr e = Expr::pow(*n, Expr::hole());
    *n = e;
    caret.path.push_back(1);
    caret.col = 0;
}

void ExprEditor::wrapSqrt() {
    Expr* n = freshFactorSlot();
    *n = Expr::unary(Kind::Sqrt, Expr::hole());
    caret.path.push_back(0);
    caret.col = 0;
}

void ExprEditor::wrapNthRoot() {
    Expr* n = freshFactorSlot();
    *n = Expr::bin(Kind::NthRoot, Expr::hole(), Expr::hole());
    caret.path.push_back(0);
    caret.col = 0;
}

void ExprEditor::wrapFunc(const String& name) {
    Expr* n = freshFactorSlot();
    *n = Expr::func(name, Expr::hole());
    caret.path.push_back(0);
    caret.col = 0;
}

void ExprEditor::wrapAbs() {
    Expr* n = freshFactorSlot();
    *n = Expr::unary(Kind::Abs, Expr::hole());
    caret.path.push_back(0);
    caret.col = 0;
}

// ---- Retroactive grouping: absorbing siblings the caret navigated across ----
//
// wrapParen() (below) only ever wraps whatever was already at the caret's
// exact position when "(" was pressed. That's correct for the common case
// (just finished typing something, wrap it) and for the mid-token split
// case above, but doesn't help re-parenthesizing something built earlier
// and to the RIGHT of where the bracket got opened -- e.g. typing the
// whole of "23+35+28+sqrt34*34" first, then moving the caret back before
// "23", opening "(", arrowing right across "+35+28+sqrt34", and only THEN
// typing ")" once positioned right after sqrt34 (before the "*34"). At
// ")" time the caret has visibly moved past several siblings that were
// never inside the Paren's own subtree -- exactly the case a real
// calculator's cursor-driven bracket insertion supports. closeNearestOpenParen
// (further below) detects this via openParenStack and, before sealing the
// bracket, splices everything the caret passed over INTO it here first.
//
// Handles the two arithmetic tiers a person actually mixes day to day:
// +/- and *, with the caret's final resting point up to one level deeper
// inside a single * chain (as in the sqrt34*34 example, where only
// "sqrt34" should end up inside the new group and "*34" should end up
// multiplying the whole group afterward). Anything past that -- deeper
// mixed nesting between start and end, or the Paren itself not sitting at
// a clean +/-/* item boundary -- isn't attempted; the caller just does a
// plain close in that case, same as before this feature existed, rather
// than risk mis-grouping something.
struct ChainItem { Kind opKind; String opSym; Expr node; };

static bool isArithChainKind(Kind k) { return k == Kind::Add || k == Kind::Sub || k == Kind::Mul; }
static int tierOf(Kind k) { return k == Kind::Mul ? 2 : ((k == Kind::Add || k == Kind::Sub) ? 1 : 0); }

static void flattenChain(const Expr& e, int tier, std::vector<ChainItem>& out) {
    if (isArithChainKind(e.kind) && tierOf(e.kind) == tier) {
        flattenChain(e.k[0], tier, out);
        out.push_back({e.kind, e.s, e.k[1]});
    } else {
        out.push_back({Kind::Hole, "", e});
    }
}

static Expr rebuildChain(const std::vector<ChainItem>& items) {
    Expr e = items[0].node;
    for (size_t i = 1; i < items.size(); i++) {
        Expr link; link.kind = items[i].opKind; link.s = items[i].opSym;
        link.k.push_back(std::move(e));
        link.k.push_back(items[i].node);
        e = std::move(link);
    }
    return e;
}

// Given chain root `e` at the given tier, and a path continuing into it
// (relPath), returns which flattened item index that path lands in, and
// fills outRel with whatever's left of the path once flattening had to
// stop (empty if the path lands exactly on an item boundary).
static size_t locateInChain(const Expr& e, int tier, const std::vector<uint8_t>& relPath,
                             std::vector<uint8_t>& outRel) {
    if (!(isArithChainKind(e.kind) && tierOf(e.kind) == tier) || relPath.empty()) {
        outRel = relPath;
        return 0;
    }
    std::vector<uint8_t> rest(relPath.begin() + 1, relPath.end());
    if (relPath[0] == 1) {
        outRel = rest;
        std::vector<ChainItem> left;
        flattenChain(e.k[0], tier, left); // e.k[1] is always the last item
        return left.size();
    }
    return locateInChain(e.k[0], tier, rest, outRel);
}

// Absolute-length-independent relative path of flattened item `i` of `N`
// within its chain root, matching the left-leaning spine flattenChain
// walks: item N-1 is e.k[1], item N-2 is e.k[0].k[1], ..., item 0 is
// e.k[0].k[0]....k[0] (N-1 times, no trailing 1).
static std::vector<uint8_t> itemRelPath(size_t i, size_t N) {
    std::vector<uint8_t> r;
    if (i == 0) { r.assign(N - 1, (uint8_t)0); return r; }
    r.assign(N - 1 - i, (uint8_t)0);
    r.push_back(1);
    return r;
}

bool ExprEditor::absorbIntoParen(const std::vector<uint8_t>& parenPath) {
    const std::vector<uint8_t>& endPath = caret.path;
    size_t common = 0;
    while (common < parenPath.size() && common < endPath.size()
           && parenPath[common] == endPath[common]) common++;
    if (common == parenPath.size() || common == endPath.size()) return false;
    std::vector<uint8_t> lcaPath(parenPath.begin(), parenPath.begin() + common);
    Expr* lca = nodeAt(root, lcaPath);
    if (!isArithChainKind(lca->kind)) return false;
    int tier = tierOf(lca->kind);

    std::vector<uint8_t> startRel(parenPath.begin() + common, parenPath.end());
    std::vector<uint8_t> endRel(endPath.begin() + common, endPath.end());
    std::vector<uint8_t> startUnused, endInnerRel;
    size_t startIdx = locateInChain(*lca, tier, startRel, startUnused);
    size_t endIdx = locateInChain(*lca, tier, endRel, endInnerRel);
    if (!startUnused.empty()) return false; // paren wasn't at a clean item boundary
    if (startIdx > endIdx) return false;

    std::vector<ChainItem> items;
    flattenChain(*lca, tier, items);
    if (startIdx >= items.size() || endIdx >= items.size()) return false;

    Expr endItem = items[endIdx].node;
    Expr leftover; bool hasLeftover = false;
    if (!endInnerRel.empty()) {
        if (!isArithChainKind(endItem.kind)) return false; // one tier deeper than supported
        int innerTier = tierOf(endItem.kind);
        std::vector<uint8_t> innerUnused;
        size_t innerIdx = locateInChain(endItem, innerTier, endInnerRel, innerUnused);
        if (!innerUnused.empty()) return false; // caret landed mid-token inside the sub-chain
        std::vector<ChainItem> innerItems;
        flattenChain(endItem, innerTier, innerItems);
        if (innerIdx + 1 < innerItems.size()) {
            std::vector<ChainItem> insideInner(innerItems.begin(), innerItems.begin() + innerIdx + 1);
            std::vector<ChainItem> afterInner(innerItems.begin() + innerIdx + 1, innerItems.end());
            endItem = rebuildChain(insideInner);
            leftover = rebuildChain(afterInner);
            hasLeftover = true;
        }
    }

    std::vector<ChainItem> grouped(items.begin() + startIdx, items.begin() + endIdx);
    grouped.push_back({items[endIdx].opKind, items[endIdx].opSym, endItem});
    grouped[0].opKind = Kind::Hole; grouped[0].opSym = ""; // meaningless once first-in-group
    // grouped[0].node is the ORIGINAL open Paren wrapParen() created around
    // just this one item when "(" was first typed -- unwrap it back to its
    // plain inner content now that a new, larger Paren is about to be
    // built around the whole absorbed span (otherwise the old single-item
    // bracket would end up nested uselessly inside the new one).
    if (grouped[0].node.kind == Kind::Paren && grouped[0].node.k.size() == 1) {
        grouped[0].node = grouped[0].node.k[0];
    }
    Expr insideExpr = rebuildChain(grouped);

    Expr parenExpr = Expr::unary(Kind::Paren, insideExpr);
    parenExpr.open = false; // sealed right now

    Expr replacement = hasLeftover ? Expr::bin(Kind::Mul, parenExpr, leftover) : parenExpr;

    std::vector<ChainItem> rebuilt(items.begin(), items.begin() + startIdx);
    rebuilt.push_back({items[startIdx].opKind, items[startIdx].opSym, replacement});
    rebuilt.insert(rebuilt.end(), items.begin() + endIdx + 1, items.end());

    *lca = rebuildChain(rebuilt);

    caret.path = lcaPath;
    std::vector<uint8_t> parenRel = itemRelPath(startIdx, rebuilt.size());
    caret.path.insert(caret.path.end(), parenRel.begin(), parenRel.end());
    if (hasLeftover) caret.path.push_back(0); // into the wrapping Mul's paren slot
    caret.col = 1; // right after the now-closed bracket
    return true;
}

// Typing "(" while the caret sits INSIDE an already-typed multi-character
// Number is handled by splitLeafAtCaret above (see its comment).
void ExprEditor::wrapParen() {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    Expr inner = n->isHole() ? Expr::hole() : *n;
    *n = Expr::unary(Kind::Paren, inner);
    n->open = true; // stays open (no ")" drawn) until the person types one
    openParenStack.push_back(caret.path); // caret.path currently addresses
                                           // exactly this new Paren node
    caret.path.push_back(0);
    caret.col = 0;
}

// ")" no longer just navigates -- it closes whichever bracket the person
// most recently opened and hasn't closed yet (see openParenStack, and
// absorbIntoParen()'s comment above for why "most recent, not merely an
// ancestor of the caret" matters). Lands the caret right after the
// now-closed bracket, same spot moveRight() would leave it at. A stray
// ")" with no open bracket anywhere is simply ignored -- same as most
// calculators, since there's nothing sensible to close.
void ExprEditor::closeNearestOpenParen() {
    while (!openParenStack.empty()) {
        std::vector<uint8_t> target = openParenStack.back();
        Expr* t = &root;
        bool valid = true;
        for (uint8_t i : target) {
            if (i >= t->k.size()) { valid = false; break; }
            t = &t->k[i];
        }
        if (!valid || t->kind != Kind::Paren || !t->open) {
            openParenStack.pop_back(); // stale (unwrapped away, etc.)
            continue;
        }
        bool isDescendant = caret.path.size() >= target.size();
        for (size_t i = 0; isDescendant && i < target.size(); i++)
            if (caret.path[i] != target[i]) isDescendant = false;
        if (!isDescendant) {
            openParenStack.pop_back();
            if (absorbIntoParen(target)) return;
            // Shape unsupported by absorbIntoParen -- close it as-is
            // rather than silently doing nothing.
            t->open = false;
            caret.path = target;
            caret.col = 1;
            return;
        }
        break; // caret is still inside the most recent open paren --
               // handle it with the plain ancestry-based close below.
    }

    std::vector<uint8_t> p = caret.path;
    bool first = true;
    while (true) {
        Expr* n = nodeAt(root, p);
        // Kind::Func (sin/cos/tan/ln/log/...) has the same open/closing-
        // bracket state as Paren now (see Expr.h) -- its ")" is a real,
        // backspaceable character too, closed the same way.
        if (!first && (n->kind == Kind::Paren || n->kind == Kind::Func) && n->open) {
            n->open = false;
            if (n->kind == Kind::Paren && !openParenStack.empty() && openParenStack.back() == p)
                openParenStack.pop_back();
            caret.path = p;
            caret.col = 1; // "after" the whole bracket, like moveRight() leaves it
            return;
        }
        if (p.empty()) return; // no open bracket anywhere in the ancestry
        p.pop_back();
        first = false;
    }
}

void ExprEditor::wrapNeg() {
    Expr* n = node();
    splitLeafAtCaret(n, caret);
    *n = Expr::unary(Kind::Neg, Expr::hole());
    caret.path.push_back(0);
    caret.col = 0;
}

void ExprEditor::insertIntegral(bool definite) {
    Expr* n = node();
    if (definite) {
        *n = Expr::defint(Expr::hole(), Expr::sym("x"), Expr::hole(), Expr::hole());
        caret.path.push_back(0);
    } else {
        *n = Expr::integral(Expr::hole(), Expr::sym("x"));
        caret.path.push_back(0);
    }
    caret.col = 0;
}

void ExprEditor::insertDeriv() {
    Expr* n = node();
    Expr inner = n->isHole() ? Expr::hole() : *n;
    *n = Expr::deriv(inner, Expr::sym("x"));
    caret.path.push_back(0);
    caret.col = 0;
}

void ExprEditor::insertPi() {
    replaceCurrent(Expr::sym("pi"));
    caret.col = 2;
}

void ExprEditor::insertE() {
    replaceCurrent(Expr::sym("e"));
    caret.col = 1;
}

void ExprEditor::insertInf() {
    replaceCurrent(Expr::sym("inf"));
    caret.col = 3;
}

// Index of the child slot holding a template node's pre-existing "main"
// content — whatever was already there before the most recent wrap /
// operator insertion built the rest of the structure around it (see
// insertOp/insertChainWrap/wrapFrac/wrapPow/... above). The other slot(s)
// are auxiliary: freshly-created holes (or, for Deriv/Integral/DefInt, a
// default-filled placeholder like "x") that exist only because of that
// wrap.
//
// This is exactly the boundary backspace() needs: sitting at the very
// start of the main slot means there's genuinely nothing earlier at this
// level to delete — like being at column zero of the whole node — so the
// caret should climb to the parent instead of destroying anything.
// Sitting at the start of an auxiliary slot means the wrap itself is what
// backspace is now backing out of, so it collapses away, leaving just the
// main content. Together this makes multi-step backspacing retrace the
// exact reverse of however the expression was built, one wrap/operator at
// a time, instead of jumping around or eating the wrong side.
//
// NthRoot is the one kind built in the opposite order: wrapNthRoot() hands
// the caret the new (empty) degree first (index 0) and carries the
// pre-existing radicand into index 1, so its main slot is 1, not 0.
static int mainSlot(Kind k) {
    switch (k) {
        case Kind::Add: case Kind::Sub: case Kind::Mul:
        case Kind::Rel: case Kind::List:
        case Kind::Frac: case Kind::Pow:
        case Kind::Deriv: case Kind::Integral: case Kind::DefInt:
            return 0;
        case Kind::NthRoot:
            return 1;
        default:
            return -1;
    }
}

// Whether backing out of slot `idx` (empty, caret at its start) should
// collapse the whole node down to just its main slot. True for every
// auxiliary slot *except* DefInt's lower/upper bounds — those are reached
// independently via Tab/Up/Down rather than as a continuation of typing
// the integrand, so backspacing out of one shouldn't also wipe out the
// integrand and the other bound. They just climb to the parent instead,
// same as the main slot does.
static bool collapsesAway(Kind k, uint8_t idx) {
    if (k == Kind::DefInt) return idx == 1; // only the "dx" variable
    return true;
}

// See backspace()'s comment below for why this exists. Returns the path
// to the innermost CLOSED Paren/Func ancestor such that the caret's
// current position sits at its absolute tail end -- every step climbed
// from the caret up to that ancestor is the last navigable child of its
// own parent, i.e. there is genuinely nothing else, anywhere, still to
// the right inside that bracket. Empty path if there's no such bracket
// "ready to reopen" from here (including: caret isn't at its own tail
// position at all, so this Backspace is going to actually delete
// something regardless of any bracket).
bool ExprEditor::reopenTarget(std::vector<uint8_t>& out) {
    Expr* n = node();
    // Caret sits "after" a closed bracket directly -- e.g. right after
    // typing its ")" itself, or after moveRight() bubbled all the way out
    // to it -- that IS the bracket to reopen, no ancestor-climbing needed.
    // (The bracket may be the root itself, an empty path -- so "found" is
    // returned explicitly rather than signaled by a non-empty path.)
    if ((n->kind == Kind::Paren || n->kind == Kind::Func) && !n->open && caret.col > 0) {
        out = caret.path;
        return true;
    }
    bool atOwnTail =
        ((n->kind == Kind::Number || n->kind == Kind::Symbol)
            && n->s.length() > 0 && caret.col == (int)n->s.length())
        || (n->kind != Kind::Hole && n->kind != Kind::Number && n->kind != Kind::Symbol
            && caret.col > 0);
    if (!atOwnTail) return false;
    std::vector<uint8_t> p = caret.path;
    while (!p.empty()) {
        uint8_t idx = p.back();
        std::vector<uint8_t> parentPath(p.begin(), p.end() - 1);
        Expr* parent = nodeAt(root, parentPath);
        if ((int)idx != lastNavIdx(parent)) return false;
        p = parentPath;
        if ((parent->kind == Kind::Paren || parent->kind == Kind::Func) && !parent->open) {
            out = p;
            return true;
        }
    }
    return false;
}

void ExprEditor::backspace() {
    // Backspace must mirror typing exactly, one visible glyph at a time --
    // including a bracket's own closing glyph. Right after finishing
    // e.g. "cos(x^2+y^2)", the caret sits deep inside at the last thing
    // actually typed (the "2" of y^2), NOT on the Func/Paren node itself,
    // so the ordinary per-Kind logic below would delete that "2" first
    // and the ")" would never get a backspace of its own. reopenTarget()
    // detects "the caret is at the absolute tail end of a CLOSED bracket,
    // nothing else after it anywhere in that bracket's subtree" and, when
    // so, this first Backspace only reopens that bracket (removing its
    // ")") -- a second Backspace is then needed to actually delete the
    // "2", matching a real calculator's cursor-follows-the-glyphs model.
    {
        std::vector<uint8_t> target;
        if (reopenTarget(target)) {
            Expr* br = nodeAt(root, target);
            br->open = true;
            if (br->kind == Kind::Paren) openParenStack.push_back(target);
            caret.path = target;
            caret.col = 1;
            return;
        }
    }

    Expr* n = node();
    if (n->kind == Kind::Number || n->kind == Kind::Symbol) {
        if (caret.col > 0 && n->s.length() > 0) {
            n->s.remove(caret.col - 1, 1);
            caret.col--;
            if (n->s.length() == 0) {
                *n = Expr::hole();
                caret.col = 0;
            }
            return;
        }
    }

    // "After this (sub)expression" (col>0 sitting on a container — the
    // state moveRight()/Tab leave the caret in at the end of something
    // already typed, e.g. right after "sin(x)") should delete the last
    // atomic piece actually inside it, same as pressing Backspace normally
    // would from there — not jump straight to the parent-collapse/unwrap
    // fallback further below, which is only right when the field being
    // backed out of is still empty. Descend to the real rightmost content
    // and delete from there instead.
    if (caret.col > 0 && n->kind != Kind::Hole) {
        int last = lastNavIdx(n);
        if (last >= 0) {
            caret.path.push_back((uint8_t)last);
            Expr* sib = node();
            for (int deep = lastNavIdx(sib); deep >= 0; deep = lastNavIdx(sib)) {
                caret.path.push_back((uint8_t)deep);
                sib = node();
            }
            if (sib->kind == Kind::Number || sib->kind == Kind::Symbol) caret.col = sib->s.length();
            else if (sib->kind == Kind::Hole) caret.col = 0;
            else caret.col = 1;
            backspace();
            return;
        }
        caret.col = 0;
    }

    // At the very front of the whole expression — nothing precedes this
    // position, so Backspace is a no-op (a real calculator doesn't wipe
    // your input just because the caret happens to be parked at column
    // zero; that's what a separate Clear/AC key is for).
    if (caret.path.empty()) {
        return;
    }

    uint8_t idx = caret.path.back();
    caret.path.pop_back();
    Expr* p = node();
    // Lands the caret "after" the surviving content once a wrap/operator
    // collapses away, matching the state landOn()/moveRight() leave the
    // caret in at the end of something already typed — so the very next
    // Backspace continues eating into that content instead of stalling.
    auto sitOn = [&](Expr* leaf) {
        if (leaf->kind == Kind::Number || leaf->kind == Kind::Symbol) caret.col = leaf->s.length();
        else if (leaf->kind == Kind::Hole) caret.col = 0;
        else caret.col = 1;
    };

    // Sole-child wrappers (Sqrt, Abs, Paren, Neg, Func, Factorial, Percent)
    // never had a sibling to lose — unwrapping is always safe. The caret
    // was sitting at that single child's own start, so it stays there
    // (col 0), preserving position instead of jumping to "after".
    if (p->k.size() == 1) {
        // p->k[0] lives inside the vector owned by *p, so it must be
        // copied out to an independent object before *p is overwritten.
        // Assigning `*p = p->k[0]` directly aliases the assignment's
        // source into the very storage the assignment is about to
        // destroy/reuse (p->k's own buffer), so once p->k[0] is itself
        // a multi-child node (e.g. unwrapping sqrt(x+y)), the vector
        // assignment can destroy that source mid-copy and go on to copy
        // from already-freed memory -- silent tree corruption rather
        // than a crash. Copying to a local first breaks the aliasing.
        Expr child = p->k[0];
        *p = std::move(child);
        caret.col = 0;
        return;
    }

    int main = mainSlot(p->kind);
    if (main >= 0 && (size_t)main < p->k.size()) {
        if (idx == (uint8_t)main) {
            // Insert-style templates (integral, derivative) hand the
            // caret straight to their still-empty main slot on creation
            // -- unlike Frac/Pow, which land the caret in the *auxiliary*
            // slot they just created, leaving the main slot holding real
            // carried-over content. So when idx==main and that slot is
            // genuinely empty, there's no aux-slot backspace this template
            // will ever pass through to unwrap it (the "dx"/variable slot
            // is reached only via Up/Down, never plain Left/Right), which
            // otherwise left the ∫ / d/dx marker permanently stuck once
            // inserted. Remove the whole template here instead of just
            // climbing past it.
            if (p->k[(size_t)main].isHole() &&
                (p->kind == Kind::Integral || p->kind == Kind::DefInt || p->kind == Kind::Deriv)) {
                *p = Expr::hole();
                caret.col = 0;
                return;
            }
            // Otherwise (Add/Sub/Mul/Frac/Pow/... or a template whose main
            // slot still holds real content): nothing earlier at this
            // level to delete — climb to the parent and let *it* decide,
            // exactly like moveLeft() walking out of a position with
            // nothing before it.
            caret.col = 0;
            backspace();
            return;
        }
        if (!collapsesAway(p->kind, idx)) {
            caret.col = 0;
            backspace();
            return;
        }
        // Backing out of an auxiliary slot: collapse the wrap/operator
        // away and keep the main content. Same aliasing hazard as above
        // -- copy the surviving child out before overwriting *p.
        Expr child = p->k[(size_t)main];
        *p = std::move(child);
        sitOn(p);
        return;
    }

    // Shouldn't normally be reached — fall back to clearing just this
    // node rather than leaving an inconsistent tree.
    *p = Expr::hole();
    caret.col = 0;
}

void ExprEditor::moveLeft() {
    Expr* n = node();
    if ((n->kind == Kind::Number || n->kind == Kind::Symbol) && caret.col > 0) {
        caret.col--;
        return;
    }
    // Stepping left out of the "after this whole (sub)expression" state
    // (col>0 on a container — see moveRight) should walk back into its
    // last (navigable) child, not jump straight past it to "before" the
    // whole node, and not land on a skipped child like an integral's dx.
    if (caret.col > 0 && n->kind != Kind::Number && n->kind != Kind::Symbol && n->kind != Kind::Hole) {
        int last = lastNavIdx(n);
        if (last >= 0) {
            caret.path.push_back((uint8_t)last);
            Expr* sib = node();
            for (int deep = lastNavIdx(sib); deep >= 0; deep = lastNavIdx(sib)) {
                caret.path.push_back((uint8_t)deep);
                sib = node();
            }
            caret.col = (sib->kind == Kind::Number || sib->kind == Kind::Symbol) ? sib->s.length() : 0;
            // n's own right edge is pixel-identical to the last child's --
            // landing here made no real visual progress, so take the actual
            // step now instead of leaving the user to press Left again for
            // what looks like a no-op (see isPlainMulJoin above).
            if (isPlainMulJoin(n)) moveLeft();
            return;
        }
        caret.col = 0;
        return;
    }
    if (caret.path.empty()) {
        caret.col = 0;
        return;
    }

    // Bubble out of the immediate parent ONLY -- one nesting level per
    // Left press. The old version kept popping ancestor after ancestor
    // in a single call whenever the current level had no earlier
    // sibling, so finishing e.g. the "x" inside "cos(x)" and pressing
    // Left would silently blow past the Paren *and* the Func in one
    // keypress instead of first landing just before "x", then before
    // "cos(", etc. one press at a time like a real calculator.
    uint8_t idx = caret.path.back();
    std::vector<uint8_t> parentPath(caret.path.begin(), caret.path.end() - 1);
    Expr* p = nodeAt(root, parentPath);
    int prev = -1;
    for (int i = (int)idx - 1; i >= 0; i--) {
        if (!isNavSkipped(p->kind, (uint8_t)i)) { prev = i; break; }
    }
    if (prev >= 0) {
        caret.path = parentPath;
        caret.path.push_back((uint8_t)prev);
        Expr* sib = node();
        for (int deep = lastNavIdx(sib); deep >= 0; deep = lastNavIdx(sib)) {
            caret.path.push_back((uint8_t)deep);
            sib = node();
        }
        caret.col = (sib->kind == Kind::Number || sib->kind == Kind::Symbol) ? sib->s.length() : 0;
        // Same pixel-duplicate hazard as above: p's plain-juxtaposition
        // join means "prev"'s trailing edge coincides with where we just
        // were, so finish the actual step in this same keypress.
        if (isPlainMulJoin(p)) moveLeft();
        return;
    }
    // No earlier sibling in the immediate parent: stop right before that
    // parent itself. A further Left press bubbles out one more level.
    caret.path = parentPath;
    caret.col = 0;
    // p's own left edge is pixel-identical to this (its first) child's
    // left edge for a plain-juxtaposition Mul -- there is nothing visually
    // distinct to pause on here, so keep bubbling in the same keypress
    // instead of leaving a second, silently-redundant stop.
    if (isPlainMulJoin(p)) moveLeft();
}

void ExprEditor::moveRight() {
    Expr* n = node();
    if ((n->kind == Kind::Number || n->kind == Kind::Symbol) && caret.col < n->s.length()) {
        caret.col++;
        return;
    }
    // Entering a container from its left side: caret.col==0 while node()
    // is itself a compound node (not a leaf) means the caret is sitting
    // "before" that whole (sub)expression -- e.g. right after moveLeft()
    // bubbled out of it via the "no earlier sibling" case below. Right
    // should walk back INTO it (its first navigable child), mirroring how
    // moveLeft()'s first branch above already re-enters a container from
    // its right side (caret.col>0). Without this, Right from here instead
    // fell straight through to the generic bubble-to-sibling logic further
    // down, which skipped over this node's entire content and jumped to
    // whatever comes after its *parent* -- the "can't get back into it"
    // bug.
    if (caret.col == 0 && n->kind != Kind::Number && n->kind != Kind::Symbol && n->kind != Kind::Hole) {
        int first = firstNavIdx(n);
        if (first >= 0) {
            caret.path.push_back((uint8_t)first);
            Expr* sib = node();
            for (int f = firstNavIdx(sib); f >= 0; f = firstNavIdx(sib)) {
                caret.path.push_back((uint8_t)f);
                sib = node();
            }
            caret.col = 0;
            // Same pixel-duplicate hazard as moveLeft(): n's own left edge
            // coincides with this first child's left edge for a plain-
            // juxtaposition Mul, so finish the actual step now.
            if (isPlainMulJoin(n)) moveRight();
            return;
        }
        // No navigable children -- fall through to the ordinary
        // bubble-to-sibling handling below.
    }
    if (caret.path.empty()) {
        // Nothing further right anywhere in the tree, and this isn't a
        // Number/Symbol (handled above) -- col==1 on a container root is
        // the "after this whole expression" marker (see drawExprRec), so
        // the caret lands to the right of e.g. sin(x), ready for whatever
        // gets typed next (e.g. "+5"), instead of just vanishing.
        if (n->kind != Kind::Number && n->kind != Kind::Symbol) caret.col = 1;
        return;
    }

    // Bubble out of the immediate parent ONLY -- one nesting level per
    // Right press. The old version kept popping ancestor after ancestor
    // in a single call whenever the current level had no next sibling,
    // so finishing "x^2" inside "cos(x^2+...)" and pressing Right would
    // silently blow past the Paren *and* the Func in one keypress
    // instead of landing just after "x^2", ready to type "+y^2" — the
    // "jumps outside the bracket" bug.
    uint8_t idx = caret.path.back();
    std::vector<uint8_t> parentPath(caret.path.begin(), caret.path.end() - 1);
    Expr* p = nodeAt(root, parentPath);

    // Leaving the integrand (index 0) of an integral this way must not
    // spill into the differential variable or the limits — those are
    // fixed, short template slots reached deliberately via Up/Down (or
    // Tab), not something Right should wander into while the person is
    // still building up the integrand itself. Stay parked right after
    // the integrand instead, the same "after this (sub)expression"
    // state the caret ends up in at the very end of the whole input —
    // so typing more (e.g. "+cos(x)") just extends the integrand, and
    // wraps in an Add right where the integrand already lives.
    if ((p->kind == Kind::Integral || p->kind == Kind::DefInt) && idx == 0) {
        caret.path = parentPath;
        caret.path.push_back(idx);
        Expr* here = node();
        caret.col = (here->kind == Kind::Number || here->kind == Kind::Symbol)
                    ? here->s.length() : 1;
        return;
    }

    int next = firstNavIdx(p, (int)idx + 1);
    if (next >= 0) {
        caret.path = parentPath;
        caret.path.push_back((uint8_t)next);
        Expr* sib = node();
        for (int first = firstNavIdx(sib); first >= 0; first = firstNavIdx(sib)) {
            caret.path.push_back((uint8_t)first);
            sib = node();
        }
        caret.col = 0;
        // p's plain-juxtaposition join means "next"'s leading edge
        // coincides with where we just were -- finish the actual step now
        // instead of leaving a silently-redundant stop (see
        // isPlainMulJoin above).
        if (isPlainMulJoin(p)) moveRight();
        return;
    }

    // No sibling to the right in the immediate parent: stop right after
    // that parent itself. A further Right press bubbles out one more
    // level from here.
    caret.path = parentPath;
    caret.col = 1;
    // p's own right edge is pixel-identical to this (its last) child's
    // right edge for a plain-juxtaposition Mul -- keep bubbling in the
    // same keypress rather than leaving a redundant extra stop.
    if (isPlainMulJoin(p)) moveRight();
}

void ExprEditor::moveUp() {
    // Prefer exponent, numerator, upper bound
    Expr* n = node();
    (void)n;
    if (caret.path.empty()) return;
    uint8_t idx = caret.path.back();
    caret.path.pop_back();
    Expr* p = node();
    if (p->kind == Kind::Frac && idx == 1) {
        caret.path.push_back(0);
        caret.col = 0;
        return;
    }
    if (p->kind == Kind::Pow && idx == 0) {
        caret.path.push_back(1);
        caret.col = 0;
        return;
    }
    // NthRoot: index/degree (idx0) sits above-left, radicand (idx1) is the
    // main content under the root — Up from the radicand reaches the degree,
    // mirroring Pow's base->exponent.
    if (p->kind == Kind::NthRoot && idx == 1) {
        caret.path.push_back(0);
        caret.col = 0;
        return;
    }
    if (p->kind == Kind::DefInt && idx == 2) {
        caret.path.push_back(3);
        caret.col = 0;
        return;
    }
    // Up from the differential variable ("x" in "dx") returns to the
    // integrand — the matching Down case below is the one deliberate way
    // to reach that variable now that Left/Right no longer tabs through it.
    if ((p->kind == Kind::Integral || p->kind == Kind::DefInt) && idx == 1) {
        caret.path.push_back(0);
        caret.col = 0;
        return;
    }
    // Deriv: the variable (idx1, the "x" in d/dx) sits below the function
    // (idx0) — Up from the variable goes back to the function, mirroring
    // Frac's denominator->numerator.
    if (p->kind == Kind::Deriv && idx == 1) {
        caret.path.push_back(0);
        caret.col = 0;
        return;
    }
    caret.path.push_back(idx);
}

void ExprEditor::moveDown() {
    if (caret.path.empty()) return;
    uint8_t idx = caret.path.back();
    caret.path.pop_back();
    Expr* p = node();
    if (p->kind == Kind::Frac && idx == 0) {
        caret.path.push_back(1);
        caret.col = 0;
        return;
    }
    if (p->kind == Kind::Pow && idx == 1) {
        caret.path.push_back(0);
        caret.col = 0;
        return;
    }
    // Mirror of the Up case: Down from the degree (idx0) goes to the
    // radicand (idx1), the main content under the root.
    if (p->kind == Kind::NthRoot && idx == 0) {
        caret.path.push_back(1);
        caret.col = 0;
        return;
    }
    if (p->kind == Kind::DefInt && idx == 3) {
        caret.path.push_back(2);
        caret.col = 0;
        return;
    }
    // Down from the integrand reaches the differential variable — see the
    // matching Up case above.
    if ((p->kind == Kind::Integral || p->kind == Kind::DefInt) && idx == 0) {
        caret.path.push_back(1);
        caret.col = 0;
        return;
    }
    // Mirror of the Up case: Down from the function (idx0) reaches the
    // variable (idx1, the "x" in d/dx).
    if (p->kind == Kind::Deriv && idx == 0) {
        caret.path.push_back(1);
        caret.col = 0;
        return;
    }
    caret.path.push_back(idx);
}

// Kinds whose children are fixed, named template slots (numerator/
// denominator, base/exponent, function argument, integrand/variable/
// limits, ...) rather than an open-ended operator chain. Tab should be
// able to land directly on any of these — even ones already filled in —
// since they're "actual input" positions in the sense the person means:
// a specific box in the template, not just wherever a Hole happens to be.
static bool isFieldContainer(Kind k) {
    switch (k) {
        case Kind::Frac: case Kind::Pow: case Kind::Sqrt: case Kind::NthRoot:
        case Kind::Func: case Kind::Abs: case Kind::Paren: case Kind::Neg:
        case Kind::Integral: case Kind::DefInt: case Kind::Deriv:
            return true;
        default:
            return false;
    }
}

void ExprEditor::collectHoles(Expr& e, std::vector<uint8_t>& path,
                             std::vector<std::vector<uint8_t>>& out) {
    if (e.kind == Kind::Hole) {
        out.push_back(path);
        return;
    }
    if (isFieldContainer(e.kind)) {
        for (uint8_t i = 0; i < e.k.size(); i++) {
            // Already-empty slots are picked up by the Hole check above as
            // we recurse into them below — only add the ones with content,
            // so each slot appears in the list exactly once.
            if (e.k[i].kind != Kind::Hole) {
                path.push_back(i);
                out.push_back(path);
                path.pop_back();
            }
        }
    }
    for (uint8_t i = 0; i < e.k.size(); i++) {
        path.push_back(i);
        collectHoles(e.k[i], path, out);
        path.pop_back();
    }
}

// Lands the caret on the given field and picks a sensible position within
// it: the end of any text already there (ready to keep typing), "after"
// for a filled sub-expression (same state moveRight() stops at), or the
// start of a genuinely empty slot.
void ExprEditor::landOn(const std::vector<uint8_t>& path) {
    caret.path = path;
    Expr* n = node();
    if (n->kind == Kind::Number || n->kind == Kind::Symbol) caret.col = n->s.length();
    else if (n->kind == Kind::Hole) caret.col = 0;
    else caret.col = 1;
}

void ExprEditor::nextHole() {
    std::vector<uint8_t> p;
    std::vector<std::vector<uint8_t>> holes;
    collectHoles(root, p, holes);
    if (holes.empty()) return;
    int found = -1;
    for (size_t i = 0; i < holes.size(); i++) {
        if (holes[i] == caret.path) { found = (int)i; break; }
    }
    int nxt = (found + 1) % (int)holes.size();
    landOn(holes[nxt]);
}

void ExprEditor::prevHole() {
    std::vector<uint8_t> p;
    std::vector<std::vector<uint8_t>> holes;
    collectHoles(root, p, holes);
    if (holes.empty()) return;
    int found = 0;
    for (size_t i = 0; i < holes.size(); i++) {
        if (holes[i] == caret.path) { found = (int)i; break; }
    }
    int prv = (found - 1 + (int)holes.size()) % (int)holes.size();
    landOn(holes[prv]);
}
