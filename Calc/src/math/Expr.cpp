#include "Expr.h"

Expr Expr::hole() { return Expr{}; }

Expr Expr::num(const String& n) {
    Expr e;
    e.kind = Kind::Number;
    e.s = n;
    return e;
}

Expr Expr::sym(const String& n) {
    Expr e;
    e.kind = Kind::Symbol;
    e.s = n;
    return e;
}

Expr Expr::bin(Kind knd, Expr a, Expr b) {
    Expr e;
    e.kind = knd;
    e.k.push_back(std::move(a));
    e.k.push_back(std::move(b));
    return e;
}

Expr Expr::unary(Kind knd, Expr a) {
    Expr e;
    e.kind = knd;
    e.k.push_back(std::move(a));
    return e;
}

Expr Expr::func(const String& name, Expr arg) {
    Expr e;
    e.kind = Kind::Func;
    e.s = name;
    e.k.push_back(std::move(arg));
    e.open = true; // real, backspaceable closing bracket -- see Expr.h
    return e;
}

Expr Expr::frac(Expr n, Expr d) { return bin(Kind::Frac, std::move(n), std::move(d)); }
Expr Expr::pow(Expr b, Expr e) { return bin(Kind::Pow, std::move(b), std::move(e)); }

Expr Expr::integral(Expr f, Expr v) {
    Expr e;
    e.kind = Kind::Integral;
    e.k.push_back(std::move(f));
    e.k.push_back(std::move(v));
    return e;
}

Expr Expr::defint(Expr f, Expr v, Expr a, Expr b) {
    Expr e;
    e.kind = Kind::DefInt;
    e.k.push_back(std::move(f));
    e.k.push_back(std::move(v));
    e.k.push_back(std::move(a));
    e.k.push_back(std::move(b));
    return e;
}

Expr Expr::deriv(Expr f, Expr v) {
    Expr e;
    e.kind = Kind::Deriv;
    e.k.push_back(std::move(f));
    e.k.push_back(std::move(v));
    return e;
}

bool Expr::isEmpty() const {
    if (kind == Kind::Hole) return true;
    if (kind == Kind::Number || kind == Kind::Symbol) return s.length() == 0;
    return false;
}

bool Expr::isPrimary() const {
    return kind == Kind::Hole || kind == Kind::Number || kind == Kind::Symbol
        || kind == Kind::Frac || kind == Kind::Pow || kind == Kind::Sqrt
        || kind == Kind::NthRoot || kind == Kind::Func || kind == Kind::Abs
        || kind == Kind::Paren || kind == Kind::Integral || kind == Kind::DefInt
        || kind == Kind::Deriv;
}

bool isOp(Kind k) {
    return k == Kind::Add || k == Kind::Sub || k == Kind::Mul
        || k == Kind::Rel || k == Kind::List;
}

int arity(Kind k) {
    switch (k) {
        case Kind::Hole:
        case Kind::Number:
        case Kind::Symbol:
            return 0;
        case Kind::Sqrt:
        case Kind::Abs:
        case Kind::Neg:
        case Kind::Paren:
        case Kind::Func:
        case Kind::Factorial:
        case Kind::Percent:
            return 1;
        case Kind::Add:
        case Kind::Sub:
        case Kind::Mul:
        case Kind::Frac:
        case Kind::Pow:
        case Kind::NthRoot:
        case Kind::Integral:
        case Kind::Deriv:
        case Kind::Rel:
        case Kind::List:
            return 2;
        case Kind::DefInt:
            return 4;
        default:
            return 0;
    }
}

// A factor reads as "bare" (no dot needed against a neighbor) only when
// it's a plain Number/Symbol, or itself a nested bare join -- e.g. the
// left side of "2xy"'s outer Mul is Mul(2,x), which is bare because *its*
// two factors are. Anything else (Sqrt, Frac, Pow, Paren, Func, Add
// wrapped for precedence, ...) is a compound factor, and multiplying by a
// compound factor always gets an explicit dot.
static bool isBareFactor(const Expr& e) {
    if (e.kind == Kind::Number || e.kind == Kind::Symbol) return true;
    // A Hole is "nothing typed yet", not a compound factor -- it shows up
    // here the instant backspace empties out a Number/Symbol leaf (see
    // ExprEditor::backspace), or right after typing an operator that's
    // still waiting on its next operand. Treating it as non-bare made every
    // OTHER join further up the same chain (e.g. all of "abcde" in
    // "abcdef" once the trailing "f" gets backspaced down to a hole) flip
    // from hidden to an explicit dot too, since isImplicitMulJoin requires
    // every factor all the way up to be bare -- a single empty slot at the
    // tail shouldn't make the whole run before it suddenly grow visible
    // multiplication signs, and shouldn't flicker them back off again the
    // moment that slot is deleted. Once the hole is actually filled with
    // something compound (e.g. a sqrt), *that* fill is what correctly
    // turns the dot on for its own join -- this only keeps an empty
    // placeholder from doing so pre-emptively.
    if (e.kind == Kind::Hole) return true;
    if (e.kind == Kind::Mul && e.k.size() >= 2) return isImplicitMulJoin(e);
    return false;
}

bool isImplicitMulJoin(const Expr& e) {
    if (e.kind != Kind::Mul || e.k.size() < 2) return false;
    return isBareFactor(e.k[0]) && isBareFactor(e.k[1]);
}

const char* funcLabel(const String& name) {
    if (name == "sin") return "sin";
    if (name == "cos") return "cos";
    if (name == "tan") return "tan";
    if (name == "asin") return "sin⁻¹";
    if (name == "acos") return "cos⁻¹";
    if (name == "atan") return "tan⁻¹";
    if (name == "ln") return "ln";
    if (name == "log") return "log";
    return name.c_str();
}
