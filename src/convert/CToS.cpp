#include "CToS.h"

#include <cctype>
#include <cstdio>

#include "../Diagnostics.h"
#include "../Source.h"
#include "../s/SBeyond.h"
#include "../s/vendor/Library.h"

namespace c2s {

namespace {

// As far as a double's decimal places go, and as far as this converter takes `prec`: C pads `%.30f` with digits that mean nothing, and Shalimar is not asked to.
const int kPrecisionLimit = 17;

bool isShalimarReserved(const std::string &name) {
    static const char *const words[] = {
        // Exactly the words Shalimar reserves, and no more: a name renamed here for no reason is a name the reader has to reconcile against its C original.
        // `elseif` is gone from the language and `prec` was never reserved - it is a directive recognised by position, and a program may call a variable `prec`.
        // Both were in this list and neither belonged.
        "if", "else", "while", "for", "to", "step", "fun", "uses", "return",
        "break", "continue", "int", "real", "char"
    };
    std::string lower;
    for (std::size_t i = 0; i < name.size(); ++i) {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
    }
    for (std::size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        if (lower == words[i]) return true;
    }
    return false;
}

// **What to call a type that has no Shalimar form.** Struct syntax says "no struct support" wherever it appears, so the reader meets one sentence about structs rather than three; a pointer says pointer.
// Anything else names itself, because this fires for `long long` and `float` too, and dropping the name there would leave the reader guessing which part of their declaration was refused.
std::string noSupportFor(const CType *type) {
    if (type == nullptr) return "no support for ?";
    switch (type->kind()) {
    case CType::Kind::Pointer: return "no pointer support";
    case CType::Kind::Struct:  return "no struct support";
    case CType::Kind::Union:   return "no union support";
    case CType::Kind::Enum:    return "no enum support";
    default:                   return "no support for " + type->describe();
    }
}

// Which Shalimar library function a C call becomes, or null - **asked of the vendored table rather than listed here**, because a hand-written copy drifted: it knew fourteen names and Shalimar had twenty.
// Shalimar borrowed the C names unchanged, so the mapping is identity wherever the table has a row; `fabs`, `max`, `min` and `len` are the exceptions (CLAUDE.md, "The library names").
const char *builtinFor(const std::string &name) {
    if (name == "fabs") return "abs";
    if (name == "max" || name == "min" || name == "len") return nullptr;
    // Shalimar's own functions for files have names that C gives to others.
    if (shalimar::isFiling(name) && name != "remove" && name != "rename") return nullptr;

    const int which = shalimar::findBuiltin(name);
    if (which < 0) return nullptr;
    return shalimar::builtin(which).name;
}

tree::ExprPtr sInt(long long value) {
    return tree::ExprPtr(new tree::IntLit(static_cast<int32_t>(value)));
}

bool isSpellable(const std::string &text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 32 && c != '\n' && c != '\t') return false;
    }
    return true;
}

bool containsCall(CExpr &node) {
    if (dynamic_cast<CCall *>(&node) != nullptr) return true;
    if (CUnary *unary = dynamic_cast<CUnary *>(&node)) {
        return containsCall(unary->operand());
    }
    if (CBinary *binary = dynamic_cast<CBinary *>(&node)) {
        return containsCall(binary->lhs()) || containsCall(binary->rhs());
    }
    if (CAssign *assign = dynamic_cast<CAssign *>(&node)) {
        return containsCall(assign->target()) || containsCall(assign->value());
    }
    if (CTernary *ternary = dynamic_cast<CTernary *>(&node)) {
        return containsCall(ternary->cond()) ||
               containsCall(ternary->thenArm()) ||
               containsCall(ternary->elseArm());
    }
    if (CIndex *index = dynamic_cast<CIndex *>(&node)) {
        return containsCall(index->base()) || containsCall(index->index());
    }
    if (CMember *member = dynamic_cast<CMember *>(&node)) {
        return containsCall(member->object());
    }
    if (CCast *cast = dynamic_cast<CCast *>(&node)) {
        return containsCall(cast->operand());
    }
    if (CComma *comma = dynamic_cast<CComma *>(&node)) {
        return containsCall(comma->left()) || containsCall(comma->right());
    }
    if (CSizeof *size = dynamic_cast<CSizeof *>(&node)) {
        return size->operand() != nullptr && containsCall(*size->operand());
    }
    return false;
}

class NameScan : public CVisitor {
public:
    explicit NameScan(std::string name) : name_(std::move(name)) {}

    void run(CStmt &node) { node.accept(*this); }
    void look(CExpr &node) { node.accept(*this); }

    std::size_t reach() const { return reach_; }
    const std::vector<std::size_t> &uses() const { return uses_; }

    void visit(CIntLit &n) override { note(n); }
    void visit(CFloatLit &n) override { note(n); }
    void visit(CCharLit &n) override { note(n); }
    void visit(CStringLit &n) override { note(n); }
    void visit(CIdent &n) override {
        note(n);
        if (n.name() == name_) uses_.push_back(n.offset());
    }
    void visit(CUnary &n) override { note(n); n.operand().accept(*this); }
    void visit(CBinary &n) override {
        note(n); n.lhs().accept(*this); n.rhs().accept(*this);
    }
    void visit(CAssign &n) override {
        note(n); n.target().accept(*this); n.value().accept(*this);
    }
    void visit(CTernary &n) override {
        note(n); n.cond().accept(*this);
        n.thenArm().accept(*this); n.elseArm().accept(*this);
    }
    void visit(CCall &n) override {
        note(n); n.callee().accept(*this);
        std::vector<CExprPtr> &args = n.args();
        for (std::size_t i = 0; i < args.size(); ++i) args[i]->accept(*this);
    }
    void visit(CIndex &n) override {
        note(n); n.base().accept(*this); n.index().accept(*this);
    }
    void visit(CMember &n) override { note(n); n.object().accept(*this); }
    void visit(CCast &n) override { note(n); n.operand().accept(*this); }
    void visit(CSizeof &n) override {
        note(n);
        if (n.operand() != nullptr) n.operand()->accept(*this);
    }
    void visit(CComma &n) override {
        note(n); n.left().accept(*this); n.right().accept(*this);
    }
    void visit(CExprStmt &n) override { note(n); n.expr().accept(*this); }
    void visit(CEmpty &n) override { note(n); }
    void visit(CCompound &n) override {
        note(n);
        std::vector<CStmtPtr> &body = n.body();
        for (std::size_t i = 0; i < body.size(); ++i) body[i]->accept(*this);
    }
    void visit(CIf &n) override {
        note(n); n.cond().accept(*this); n.thenArm().accept(*this);
        if (n.elseArm() != nullptr) n.elseArm()->accept(*this);
    }
    void visit(CWhile &n) override {
        note(n); n.cond().accept(*this); n.body().accept(*this);
    }
    void visit(CDoWhile &n) override {
        note(n); n.body().accept(*this); n.cond().accept(*this);
    }
    void visit(CFor &n) override {
        note(n);
        if (n.init() != nullptr) n.init()->accept(*this);
        if (n.cond() != nullptr) n.cond()->accept(*this);
        if (n.step() != nullptr) n.step()->accept(*this);
        n.body().accept(*this);
    }
    void visit(CSwitch &n) override {
        note(n); n.cond().accept(*this); n.body().accept(*this);
    }
    void visit(CCase &n) override {
        note(n);
        if (n.value() != nullptr) n.value()->accept(*this);
        n.body().accept(*this);
    }
    void visit(CBreak &n) override { note(n); }
    void visit(CContinue &n) override { note(n); }
    void visit(CReturn &n) override {
        note(n);
        if (n.value() != nullptr) n.value()->accept(*this);
    }
    void visit(CGoto &n) override { note(n); }
    void visit(CLabel &n) override { note(n); n.body().accept(*this); }
    void visit(CDeclStmt &n) override {
        note(n);
        std::vector<CDeclaration::Declarator> &declarators =
            n.decl().declarators();
        for (std::size_t i = 0; i < declarators.size(); ++i) {
            if (declarators[i].offset > reach_) reach_ = declarators[i].offset;
            if (declarators[i].init != nullptr) scanInit(*declarators[i].init);
        }
    }
    void visit(CBeyond &n) override { note(n); }

private:
    void note(CNode &n) { if (n.offset() > reach_) reach_ = n.offset(); }
    void scanInit(CInit &init) {
        if (!init.isList()) {
            if (init.expr() != nullptr) init.expr()->accept(*this);
            return;
        }
        std::vector<CInit> &items = init.items();
        for (std::size_t i = 0; i < items.size(); ++i) scanInit(items[i]);
    }

    std::string name_;
    std::size_t reach_ = 0;
    std::vector<std::size_t> uses_;
};

// Which library names this file will borrow, answered BEFORE a single name has been renamed: `uses` is per FILE and a C local is per function, so a `sqrt()` call anywhere takes the name from every variable.
// Renaming as we go got that wrong half the time, silently - valid C in, Shalimar refused with "'sqrt' is borrowed on line 1" (CLAUDE.md, "The borrows come first").
// It borrows NameScan's traversal rather than writing a second one: thirty-one visit methods copied is thirty-one chances to miss a node type, and the failure would be a call this never saw.
class BorrowScan : public NameScan {
public:
    BorrowScan() : NameScan(std::string()) {}

    const std::set<std::string> &names() const { return names_; }

    void visit(CCall &n) override {
        CIdent *callee = dynamic_cast<CIdent *>(&n.callee());
        if (callee != nullptr) {
            const std::string &name = callee->name();
            // `fmod(a, b)` becomes the `%` operator and borrows nothing. CToS::visit(CCall &) decides that too, and the two must agree:
            // if this said otherwise it would rename a variable for a borrow the output never makes.
            const bool isModulus = name == "fmod" && n.args().size() == 2;
            if (!isModulus) {
                const char *builtin = builtinFor(name);
                if (builtin != nullptr) names_.insert(builtin);
            }
        }
        NameScan::visit(n);
    }

    // main() answers a status through exit().
    void scanMain(bool isMain) { isMain_ = isMain; }
    void visit(CReturn &n) override {
        if (isMain_ && n.value() != nullptr && !isZero(*n.value())) names_.insert("exit");
        NameScan::visit(n);
    }

    static bool isZero(CExpr &value) {
        CIntLit *lit = dynamic_cast<CIntLit *>(&value);
        return lit != nullptr && lit->value() == 0;
    }

private:
    std::set<std::string> names_;
    bool isMain_ = false;
};

}

namespace {

// What a loop's body may change: the names it assigns, steps or hands to a function, and whether it calls one
// of the program's own.
class WriteScan : public NameScan {
public:
    WriteScan() : NameScan(std::string()) {}

    bool writes(const std::string &name) const { return written_.count(name) != 0; }
    // Given to a function, which can write into an array, and into nothing else.
    bool hands(const std::string &name) const { return handed_.count(name) != 0; }
    bool callsOwn() const { return callsOwn_; }

    void visit(CAssign &n) override { note(n.target(), written_); NameScan::visit(n); }
    void visit(CUnary &n) override {
        if (n.op() == "++" || n.op() == "--" || n.op() == "&") note(n.operand(), written_);
        NameScan::visit(n);
    }
    void visit(CCall &n) override {
        CIdent *callee = dynamic_cast<CIdent *>(&n.callee());
        if (callee == nullptr || builtinFor(callee->name()) == nullptr) {
            for (std::size_t i = 0; i < n.args().size(); ++i) note(*n.args()[i], handed_);
            if (callee == nullptr || callee->name() != "printf") callsOwn_ = true;
        }
        NameScan::visit(n);
    }

private:
    static void note(CExpr &target, std::set<std::string> &into) {
        CExpr *walk = &target;
        while (CIndex *index = dynamic_cast<CIndex *>(walk)) walk = &index->base();
        if (CIdent *name = dynamic_cast<CIdent *>(walk)) into.insert(name->name());
    }

    std::set<std::string> written_;
    std::set<std::string> handed_;
    bool callsOwn_ = false;
};

// The names an expression reads.
class ReadScan : public NameScan {
public:
    ReadScan() : NameScan(std::string()) {}

    const std::set<std::string> &names() const { return names_; }

    void visit(CIdent &n) override { names_.insert(n.name()); }

private:
    std::set<std::string> names_;
};

bool isPointerToText(const CType *type) {
    return type != nullptr && type->kind() == CType::Kind::Pointer && type->base() != nullptr &&
           type->base()->kind() == CType::Kind::Char;
}

// Whether every way through a block ends in a return, as Shalimar judges it.
bool alwaysReturns(tree::Block &body) {
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (dynamic_cast<tree::Return *>(body[i].get()) != nullptr) return true;
        tree::If *branch = dynamic_cast<tree::If *>(body[i].get());
        if (branch == nullptr || !branch->hasElse() || !alwaysReturns(branch->elseBody())) continue;
        bool all = true;
        for (std::size_t k = 0; k < branch->branches().size(); ++k) all = all && alwaysReturns(branch->branches()[k].body);
        if (all) return true;
    }
    return false;
}

}

CToS::CToS(const Source &source, Diagnostics &diagnostics,
           const Permissions &permissions)
    : diagnostics_(diagnostics), source_(source), permissions_(permissions) {}

int CToS::lineOf(std::size_t offset) const {
    return source_.locate(offset).line();
}

std::vector<std::string> CToS::sourceLinesAt(std::size_t offset) const {
    std::vector<std::string> lines;
    const int line = lineOf(offset);
    if (line > 0) {
        const std::string text = source_.line(line);
        if (!text.empty()) lines.push_back(text);
    }
    return lines;
}

void CToS::markBeyond(std::size_t offset, const std::string &reason) {
    ++beyondCount_;

    // **And a diagnostic, with a position.** The marker below goes into the OUTPUT, where a person reading the converted program wants it; an editor needs a line and a column instead.
    // Without this the only thing reaching a caller was a count, so the tool could say "1 construct has no expression in the target language" and not say where.
    diagnostics_.report(Severity::ConversionError, source_, source_.locate(offset),
                        "C2100", reason,
                        "there is no Shalimar form for this - the converted "
                        "program is marked where it stands, and will not run");
    tree::StmtPtr marker(new SBeyondStmt(reason, sourceLinesAt(offset),
                                             lineOf(offset)));

    if (block_ != nullptr) {
        block_->push_back(std::move(marker));
    } else if (program_ != nullptr) {
        program_->addGlobal(std::move(marker));
    }
}

const tree::Type *CToS::scalarS(const CType &type, bool *lossy) const {

    const bool forgive = permissions_.narrowing();
    *lossy = false;
    switch (type.kind()) {
        case CType::Kind::Int:
            if (!forgive && (type.isUnsigned() || type.isLong() || type.isShort())) {
                *lossy = true;
            }
            return tree::Type::intType();
        case CType::Kind::Double:
            if (!forgive && type.isLong()) *lossy = true;
            return tree::Type::realType();
        case CType::Kind::Float:
            return tree::Type::realType();
        case CType::Kind::Enum:
            return tree::Type::intType();
        case CType::Kind::Char:
            if (!forgive && (type.isUnsigned() || type.isSignedExplicit())) {
                *lossy = true;
            }
            return tree::Type::charType();
        default:
            *lossy = true;
            return nullptr;
    }
}

std::string CToS::rename(const std::string &name, bool asVariable) {
    std::string candidate = name;
    // A borrowed name is not available to a variable in the file that borrows it,
    // so a C local named `sqrt` in a file that calls sqrt() has to become
    // something else. Functions are exempt: a program's own wins at the call.
    const bool taken = isShalimarReserved(candidate) || (!asVariable && candidate == "prec") ||
                       (asVariable && willBorrow_.count(candidate) != 0);
    if (taken) candidate += "_v";
    while (usedNames_.count(candidate) != 0) candidate += "_2";
    usedNames_.insert(candidate);
    return candidate;
}

const CToS::Info *CToS::lookup(const std::string &name) const {
    for (std::size_t i = scopes_.size(); i > 0; --i) {
        std::map<std::string, Info>::const_iterator it = scopes_[i - 1].find(name);
        if (it != scopes_[i - 1].end()) return &it->second;
    }
    return nullptr;
}

bool CToS::isPure(CExpr &node) const {

    if (dynamic_cast<CIntLit *>(&node) != nullptr) return true;
    if (dynamic_cast<CFloatLit *>(&node) != nullptr) return true;
    if (dynamic_cast<CCharLit *>(&node) != nullptr) return true;
    if (dynamic_cast<CIdent *>(&node) != nullptr) return true;
    if (CUnary *unary = dynamic_cast<CUnary *>(&node)) {
        if (unary->op() == "-" || unary->op() == "+" || unary->op() == "!") {
            return isPure(unary->operand());
        }
        return false;
    }
    if (CBinary *binary = dynamic_cast<CBinary *>(&node)) {
        const std::string &op = binary->op();
        if (op == "/" || op == "%") return false;
        return isPure(binary->lhs()) && isPure(binary->rhs());
    }
    if (dynamic_cast<CIndex *>(&node) != nullptr) {
        // An element whose indexes are known to be within its array cannot stop the program.
        std::vector<long long> indexes;
        CExpr *walk = &node;
        while (CIndex *index = dynamic_cast<CIndex *>(walk)) {
            long long at = 0;
            if (!constantOf(index->index(), &at)) return false;
            indexes.insert(indexes.begin(), at);
            walk = &index->base();
        }
        CIdent *base = dynamic_cast<CIdent *>(walk);
        const Info *info = base != nullptr ? lookup(base->name()) : nullptr;
        if (info == nullptr || info->extents.size() != indexes.size()) return false;
        for (std::size_t i = 0; i < indexes.size(); ++i) {
            if (indexes[i] < 0 || indexes[i] >= info->extents[i]) return false;
        }
        return true;
    }
    return false;
}

// What an expression is worth, where C would work it out as it compiles.
bool CToS::constantOf(CExpr &node, long long *value) const {
    if (CIntLit *lit = dynamic_cast<CIntLit *>(&node)) { *value = lit->value(); return true; }
    if (CCharLit *lit = dynamic_cast<CCharLit *>(&node)) { *value = lit->value(); return true; }
    if (CIdent *name = dynamic_cast<CIdent *>(&node)) {
        const Info *info = lookup(name->name());
        if (info == nullptr || !info->hasValue) return false;
        *value = info->value;
        return true;
    }
    if (CUnary *unary = dynamic_cast<CUnary *>(&node)) {
        if ((unary->op() != "-" && unary->op() != "+") || !constantOf(unary->operand(), value)) return false;
        if (unary->op() == "-") *value = -*value;
        return true;
    }
    if (CBinary *binary = dynamic_cast<CBinary *>(&node)) {
        long long left = 0;
        long long right = 0;
        if (!constantOf(binary->lhs(), &left) || !constantOf(binary->rhs(), &right)) return false;
        const std::string &op = binary->op();
        if (op == "+") *value = left + right;
        else if (op == "-") *value = left - right;
        else if (op == "*") *value = left * right;
        else if (op == "/" && right != 0) *value = left / right;
        else if (op == "%" && right != 0) *value = left % right;
        else return false;
        return true;
    }
    return false;
}

bool CToS::isConstant(CExpr &node) const {
    long long value = 0;
    if (dynamic_cast<CFloatLit *>(&node) != nullptr || constantOf(node, &value)) return true;
    if (CIdent *name = dynamic_cast<CIdent *>(&node)) {
        const Info *info = lookup(name->name());
        return info != nullptr && info->isConst;
    }
    if (CUnary *unary = dynamic_cast<CUnary *>(&node)) return (unary->op() == "-" || unary->op() == "+") && isConstant(unary->operand());
    if (CBinary *binary = dynamic_cast<CBinary *>(&node)) {
        const std::string &op = binary->op();
        return (op == "+" || op == "-" || op == "*" || op == "/") && isConstant(binary->lhs()) && isConstant(binary->rhs());
    }
    return false;
}

// A value where a char, or a number, is wanted: C turns the one into the other by itself, Shalimar when told to.
tree::ExprPtr CToS::fitted(CExpr &node, bool toChar) {
    tree::ExprPtr value = expression(node);
    const bool isChar = isCharValued(node);
    if (toChar && !isChar) return charWrap(std::move(value));
    if (!toChar && isChar) return intWrap(std::move(value));
    return value;
}

bool CToS::isCharContext(CExpr &other) const {
    if (CIdent *identifier = dynamic_cast<CIdent *>(&other)) {
        const Info *info = lookup(identifier->name());
        return info != nullptr && info->isChar && info->rank == 0;
    }
    if (CIndex *index = dynamic_cast<CIndex *>(&other)) {
        int given = 1;
        CExpr *walk = &index->base();
        while (CIndex *deeper = dynamic_cast<CIndex *>(walk)) {
            walk = &deeper->base();
            ++given;
        }
        if (CIdent *base = dynamic_cast<CIdent *>(walk)) {
            const Info *info = lookup(base->name());
            return info != nullptr && info->isChar && info->rank == given;
        }
    }
    if (CCall *call = dynamic_cast<CCall *>(&other)) {
        CIdent *callee = dynamic_cast<CIdent *>(&call->callee());
        const std::map<std::string, Signature>::const_iterator found =
            callee != nullptr ? signatures_.find(callee->name()) : signatures_.end();
        return found != signatures_.end() && found->second.returnsChar;
    }
    return false;
}

bool CToS::isCharValued(CExpr &node) const {
    if (isCharContext(node)) return true;
    if (CCast *cast = dynamic_cast<CCast *>(&node)) {
        return cast->type().kind() == CType::Kind::Char;
    }
    return false;
}

bool CToS::isArrayValued(CExpr &node) const {
    if (dynamic_cast<CStringLit *>(&node) != nullptr) return true;
    if (CIdent *identifier = dynamic_cast<CIdent *>(&node)) {
        const Info *info = lookup(identifier->name());
        return info != nullptr && info->rank > 0;
    }
    if (CIndex *index = dynamic_cast<CIndex *>(&node)) {

        int given = 1;
        CExpr *walk = &index->base();
        while (CIndex *deeper = dynamic_cast<CIndex *>(walk)) {
            walk = &deeper->base();
            ++given;
        }
        if (CIdent *base = dynamic_cast<CIdent *>(walk)) {
            const Info *info = lookup(base->name());
            return info != nullptr && info->rank > given;
        }
    }
    return false;
}

// char(int('a')) is 'a'.
tree::ExprPtr CToS::charWrap(tree::ExprPtr value) {
    if (tree::Convert *code = dynamic_cast<tree::Convert *>(value.get())) {
        tree::Convert *letter = code->type() == tree::Type::intType() ? dynamic_cast<tree::Convert *>(&code->expr()) : nullptr;
        if (letter != nullptr && letter->type() == tree::Type::charType()) {
            if (tree::IntLit *lit = dynamic_cast<tree::IntLit *>(&letter->expr())) value = sInt(lit->value());
        }
    }
    // C keeps the low eight bits of a number too large for a char; where they are a plain character, so does this.
    if (tree::IntLit *lit = dynamic_cast<tree::IntLit *>(value.get())) {
        const int code = lit->value() & 255;
        if (code < 128) value = sInt(code);
    }
    return tree::ExprPtr(
        new tree::Convert(std::move(value), tree::Type::charType()));
}

tree::ExprPtr CToS::intWrap(tree::ExprPtr value) {
    return tree::ExprPtr(
        new tree::Convert(std::move(value), tree::Type::intType()));
}

tree::ExprPtr CToS::expression(CExpr &node) {
    tree::ExprPtr saved = std::move(expr_);
    expr_.reset();

    liftable_ = canLift_;
    canLift_ = false;
    node.accept(*this);
    tree::ExprPtr result = std::move(expr_);
    expr_ = std::move(saved);
    if (result == nullptr) result = sInt(0);
    return result;
}

void CToS::visit(CIntLit &node) {
    if (node.value() > 2147483647LL || node.value() < -2147483648LL ||
        node.isLong()) {
        markBeyond(node.offset(), "an integer beyond Shalimar's 32-bit int");
        expr_.reset();
        return;
    }
    if (node.isUnsigned() && !permissions_.narrowing()) {
        markBeyond(node.offset(), "an unsigned integer - Shalimar's int has a sign, and a comparison would come out otherwise");
        expr_.reset();
        return;
    }

    expr_ = sInt(node.value());
}

void CToS::visit(CFloatLit &node) {
    expr_.reset(new tree::RealLit(node.value()));
}

void CToS::visit(CCharLit &node) {

    // In C a character is its code, and int('a') says which one: a number would hide the letter.
    const long long code = node.value();
    expr_ = sInt(code);
    if ((code >= 32 && code < 127) || code == '\n' || code == '\t') expr_ = intWrap(charWrap(std::move(expr_)));
}

void CToS::visit(CStringLit &node) {
    if (!isSpellable(node.text())) {
        markBeyond(node.offset(), "a string with a control character - Shalimar has \\n and \\t and no others");
        expr_.reset();
        return;
    }
    expr_.reset(new tree::StrLit(node.text()));
}

void CToS::visit(CIdent &node) {
    const Info *info = lookup(node.name());
    expr_.reset(new tree::Var(info != nullptr ? info->sName : node.name()));
}

void CToS::visit(CUnary &node) {
    const std::string &op = node.op();

    if (op == "-" && node.prefix()) {

        if (CIntLit *lit = dynamic_cast<CIntLit *>(&node.operand())) {
            expr_ = sInt(-lit->value());
            return;
        }
        if (CFloatLit *lit = dynamic_cast<CFloatLit *>(&node.operand())) {
            expr_.reset(new tree::RealLit(-lit->value()));
            return;
        }
        expr_.reset(new tree::Binary(tree::Binary::Op::Subtract,
                                         sInt(0), expression(node.operand())));
        return;
    }
    if (op == "+" && node.prefix()) {
        expr_ = expression(node.operand());
        return;
    }
    if (op == "!" && node.prefix()) {

        tree::ExprPtr operand = expression(node.operand());
        if (isCharValued(node.operand())) operand = intWrap(std::move(operand));
        expr_.reset(new tree::Binary(tree::Binary::Op::Equal,
                                         std::move(operand), sInt(0)));
        return;
    }
    if (op == "++" || op == "--") {
        markBeyond(node.offset(),
                   std::string("'") + op + "' inside an expression - only the "
                   "statement forms become '+:' and '-:'");
        expr_.reset();
        return;
    }
    if (op == "~") {
        markBeyond(node.offset(), "'~' - no ~ support");
        expr_.reset();
        return;
    }
    if (op == "&" || op == "*") {
        markBeyond(node.offset(),
                   std::string("'") + op + "' - no pointer support");
        expr_.reset();
        return;
    }
    markBeyond(node.offset(), "'" + op + "'");
    expr_.reset();
}

void CToS::flushLifted() {
    for (std::size_t i = 0; i < lifted_.size(); ++i) {
        block_->push_back(std::move(lifted_[i]));
    }
    lifted_.clear();
}

std::string CToS::mintLiftTemp(const tree::Type *type) {
    char temp[24];
    std::snprintf(temp, sizeof temp, "sc_%d", ++tempCount_);
    const std::string name = rename(temp);
    liftTemps_.push_back(std::make_pair(name, type));
    return name;
}

bool CToS::lowerShortCircuit(CBinary &node) {
    const bool isAnd = node.op() == "&&";

    std::vector<tree::StmtPtr> outer;
    outer.swap(lifted_);
    canLift_ = true;
    tree::ExprPtr lhs = expression(node.lhs());
    std::vector<tree::StmtPtr> beforeUs;
    beforeUs.swap(lifted_);
    lifted_.swap(outer);
    for (std::size_t i = 0; i < beforeUs.size(); ++i) {
        lifted_.push_back(std::move(beforeUs[i]));
    }

    const std::string temp = mintLiftTemp(tree::Type::intType());
    const int line = lineOf(node.offset());

    lifted_.push_back(tree::StmtPtr(new tree::Assign(
        tree::ExprPtr(new tree::Var(temp)), sInt(0), line)));

    std::vector<tree::StmtPtr> around;
    around.swap(lifted_);
    canLift_ = true;
    tree::ExprPtr rhs = expression(node.rhs());
    tree::Block guarded;
    guarded.swap(lifted_);
    lifted_.swap(around);

    tree::Block setTrue;
    setTrue.push_back(tree::StmtPtr(new tree::Assign(
        tree::ExprPtr(new tree::Var(temp)), sInt(1), line)));
    std::unique_ptr<tree::If> takeRight(new tree::If(line));
    takeRight->addBranch(std::move(rhs), std::move(setTrue));
    guarded.push_back(tree::StmtPtr(takeRight.release()));

    if (isAnd) {
        std::unique_ptr<tree::If> gate(new tree::If(line));
        gate->addBranch(std::move(lhs), std::move(guarded));
        lifted_.push_back(tree::StmtPtr(gate.release()));
    } else {
        tree::Block setTrueLeft;
        setTrueLeft.push_back(tree::StmtPtr(new tree::Assign(
            tree::ExprPtr(new tree::Var(temp)), sInt(1), line)));
        std::unique_ptr<tree::If> left(new tree::If(line));
        left->addBranch(std::move(lhs), std::move(setTrueLeft));
        lifted_.push_back(tree::StmtPtr(left.release()));

        std::unique_ptr<tree::If> gate(new tree::If(line));
        gate->addBranch(tree::ExprPtr(new tree::Binary(
                            tree::Binary::Op::Equal,
                            tree::ExprPtr(new tree::Var(temp)),
                            sInt(0))),
                        std::move(guarded));
        lifted_.push_back(tree::StmtPtr(gate.release()));
    }

    expr_.reset(new tree::Var(temp));
    return true;
}

void CToS::visit(CBinary &node) {
    using Op = tree::Binary::Op;
    const std::string &op = node.op();
    const bool liftable = liftable_;

    if (op == "&&" || op == "||") {

        if (!isPure(node.rhs())) {
            if (permissions_.shortCircuit() && liftable) {
                lowerShortCircuit(node);
                return;
            }
            markBeyond(node.offset(),
                       std::string("'") + op + "' whose right side is not pure - "
                       "Shalimar's form evaluates both sides" +
                       (permissions_.shortCircuit()
                            ? " - and here there is no statement to expand"
                              " the rewrite into"
                            : " - or pass --allow-short-circuit"));
            expr_.reset();
            return;
        }
        expr_.reset(new tree::Binary(op == "&&" ? Op::And : Op::Or,
                                         expression(node.lhs()),
                                         expression(node.rhs())));
        return;
    }

    if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>") {
        markBeyond(node.offset(),
                   "'" + op + "' - no " + op + " support");
        expr_.reset();
        return;
    }

    if ((op == "==" || op == "!=") &&
        (isArrayValued(node.lhs()) || isArrayValued(node.rhs()))) {
        markBeyond(node.offset(),
                   "'" + op + "' on a whole array - C89 compares the addresses "
                   "and Shalimar compares the contents; compare elements, or "
                   "walk them");
        expr_.reset();
        return;
    }

    if (isArrayValued(node.lhs()) || isArrayValued(node.rhs())) {
        markBeyond(node.offset(), "'" + op + "' on an array or a text - in C it is about addresses, and Shalimar has none");
        expr_.reset();
        return;
    }

    Op mapped;
    if (op == "+") mapped = Op::Add;
    else if (op == "-") mapped = Op::Subtract;
    else if (op == "*") mapped = Op::Multiply;
    else if (op == "/") mapped = Op::Divide;
    else if (op == "%") mapped = Op::Modulus;
    else if (op == "==") mapped = Op::Equal;
    else if (op == "!=") mapped = Op::NotEqual;
    else if (op == "<") mapped = Op::Less;
    else if (op == ">") mapped = Op::Greater;
    else if (op == "<=") mapped = Op::LessEqual;
    else if (op == ">=") mapped = Op::GreaterEqual;
    else {
        markBeyond(node.offset(), "'" + op + "'");
        expr_.reset();
        return;
    }

    tree::ExprPtr lhs = expression(node.lhs());
    tree::ExprPtr rhs = expression(node.rhs());

    const bool comparison = mapped == Op::Equal || mapped == Op::NotEqual ||
                            mapped == Op::Less || mapped == Op::Greater ||
                            mapped == Op::LessEqual || mapped == Op::GreaterEqual;
    const bool lhsChar = isCharValued(node.lhs());
    const bool rhsChar = isCharValued(node.rhs());
    if (comparison) {

        if (dynamic_cast<CCharLit *>(&node.rhs()) != nullptr && lhsChar) {
            rhs = charWrap(std::move(rhs));
        } else if (dynamic_cast<CCharLit *>(&node.lhs()) != nullptr && rhsChar) {
            lhs = charWrap(std::move(lhs));
        } else if (lhsChar != rhsChar) {

            if (lhsChar) lhs = intWrap(std::move(lhs));
            else rhs = intWrap(std::move(rhs));
        }
    } else {

        if ((lhsChar || rhsChar) && !permissions_.charArithmetic()) {
            markBeyond(node.offset(),
                       "'" + op + "' on a char - C promotes the char to its "
                       "code and says nothing; pass --allow-char-arithmetic "
                       "to write that promotion out as int()");
            expr_.reset();
            return;
        }
        if (lhsChar) lhs = intWrap(std::move(lhs));
        if (rhsChar) rhs = intWrap(std::move(rhs));
    }

    expr_.reset(new tree::Binary(mapped, std::move(lhs), std::move(rhs)));
}

void CToS::visit(CAssign &node) {

    markBeyond(node.offset(), "assignment used as a value");
    expr_.reset();
}

void CToS::visit(CTernary &node) {
    markBeyond(node.offset(),
               "'?:' inside an expression - it becomes if / else only where "
               "there is a statement to expand into, which is 'x = c ? a : b' "
               "and 'return c ? a : b'");
    expr_.reset();
}

void CToS::visit(CCall &node) {
    CIdent *callee = dynamic_cast<CIdent *>(&node.callee());
    if (callee == nullptr) {
        markBeyond(node.offset(), "a call through something not a plain name");
        expr_.reset();
        return;
    }
    const std::string &name = callee->name();

    if (name == "fmod" && node.args().size() == 2) {
        expr_.reset(new tree::Binary(tree::Binary::Op::Modulus,
                                         expression(*node.args()[0]),
                                         expression(*node.args()[1])));
        return;
    }

    const char *builtin = builtinFor(name);
    std::string sName;
    if (builtin != nullptr) {
        sName = builtin;
        // Shalimar borrows a library function rather than having it, so the output has to say what it uses: recorded here, at the one place a C call is recognised as one, and printed as a `uses` clause by SPrinter.
        // Program::borrow keeps no duplicates out and does not need to: an unused or repeated borrow is ignored by design, and the printer folds them into one line.
        program_->borrow(sName, lineOf(node.offset()));
    } else if (knownFunctions_.count(name) != 0) {
        const Info *info = lookup(name);
        sName = info != nullptr ? info->sName : name;
    } else {
        markBeyond(node.offset(),
                   "'" + name + "' - not defined in this file, and not one of "
                   "the library functions Shalimar can borrow");
        expr_.reset();
        return;
    }

    std::unique_ptr<tree::Call> call(
        new tree::Call(sName, lineOf(node.offset())));
    std::vector<CExprPtr> &args = node.args();
    const std::map<std::string, Signature>::const_iterator own = signatures_.find(name);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const bool isKnown = builtin == nullptr && own != signatures_.end() && i < own->second.takesChar.size();
        if (isArrayValued(*args[i])) call->add(expression(*args[i]));
        else call->add(fitted(*args[i], isKnown && own->second.takesChar[i]));
    }
    expr_.reset(call.release());
}

void CToS::visit(CIndex &node) {
    // 2[a] is a[2].
    const bool isTurned = isArrayValued(node.index()) && !isArrayValued(node.base());
    CExpr &array = isTurned ? node.index() : node.base();
    CExpr &index = isTurned ? node.base() : node.index();
    expr_.reset(new tree::Index(expression(array), fitted(index, false)));
}

void CToS::visit(CMember &node) {
    markBeyond(node.offset(),
               std::string("'") + (node.arrow() ? "->" : ".") + node.name() +
               "' - no struct or union support");
    expr_.reset();
}

void CToS::visit(CCast &node) {
    bool lossy = false;
    const tree::Type *to = scalarS(node.type(), &lossy);
    if (to == nullptr || lossy) {
        markBeyond(node.offset(),
                   "a cast to " + node.type().describe() +
                   " - only int, real and char exist");
        expr_.reset();
        return;
    }
    tree::ExprPtr operand = expression(node.operand());
    if (to->kind() == tree::Type::Kind::Char) expr_ = charWrap(std::move(operand));
    else expr_.reset(new tree::Convert(std::move(operand), to));
}

void CToS::visit(CSizeof &node) {
    markBeyond(node.offset(), "'sizeof' - no sizeof support; arrays answer "
                              ".row, .col and .dim(n)");
    expr_.reset();
}

void CToS::visit(CComma &node) {
    markBeyond(node.offset(), "the ',' operator");
    expr_.reset();
}

void CToS::visit(CBeyond &) {}

void CToS::statement(CStmt &node) {
    node.accept(*this);
}

void CToS::block(CStmt &node, tree::Block *into) {
    tree::Block *saved = block_;
    block_ = into;
    if (CCompound *compound = dynamic_cast<CCompound *>(&node)) {
        scopes_.push_back(std::map<std::string, Info>());
        std::vector<CStmtPtr> &body = compound->body();
        for (std::size_t i = 0; i < body.size(); ++i) statement(*body[i]);
        scopes_.pop_back();
    } else {
        statement(node);
    }
    block_ = saved;
}

void CToS::visit(CEmpty &) {}

void CToS::visit(CExprStmt &node) {
    CExpr &e = node.expr();

    if (CUnary *unary = dynamic_cast<CUnary *>(&e)) {
        if (unary->op() == "++" || unary->op() == "--") {
            if (isArrayValued(unary->operand())) {
                markBeyond(node.offset(), "'" + unary->op() + "' on a pointer to a text - only the text itself is there in Shalimar");
                return;
            }
            if (isCharContext(unary->operand())) {
                CIntLit one(1, "1");
                stepChar(unary->operand(), unary->op() == "++", one, node.offset());
                return;
            }
            tree::ExprPtr target = expression(unary->operand());
            block_->push_back(tree::StmtPtr(new tree::CompoundAssign(
                std::move(target), unary->op() == "++", sInt(1),
                lineOf(node.offset()))));
            return;
        }
    }

    if (CAssign *assign = dynamic_cast<CAssign *>(&e)) {
        const std::string &op = assign->op();

        if (isArrayValued(assign->target())) {
            markBeyond(node.offset(), "a pointer to a text that is given another - in Shalimar the text itself would change");
            return;
        }
        if (op == "=") {
            if (CTernary *ternary = dynamic_cast<CTernary *>(&assign->value())) {
                const bool charTarget = isCharContext(assign->target());
                std::unique_ptr<tree::If> branch(
                    new tree::If(lineOf(node.offset())));
                tree::ExprPtr thenValue = fitted(ternary->thenArm(), charTarget);
                tree::Block thenBody;
                thenBody.push_back(tree::StmtPtr(new tree::Assign(
                    expression(assign->target()), std::move(thenValue),
                    lineOf(node.offset()))));
                tree::ExprPtr elseValue = fitted(ternary->elseArm(), charTarget);
                tree::Block elseBody;
                elseBody.push_back(tree::StmtPtr(new tree::Assign(
                    expression(assign->target()), std::move(elseValue),
                    lineOf(node.offset()))));
                branch->addBranch(expression(ternary->cond()), std::move(thenBody));
                branch->setElse(std::move(elseBody));
                block_->push_back(tree::StmtPtr(branch.release()));
                return;
            }

            if (CAssign *inner = dynamic_cast<CAssign *>(&assign->value())) {
                if (inner->op() == "=") {

                    if (containsCall(inner->target())) {
                        markBeyond(node.offset(),
                                   "a chained assignment whose inner target "
                                   "calls a function - reading it back would "
                                   "run the call twice; write the two "
                                   "assignments out, indexing once into a "
                                   "variable");
                        return;
                    }

                    tree::ExprPtr innerTarget = expression(inner->target());
                    tree::ExprPtr innerValue = fitted(inner->value(), isCharContext(inner->target()));
                    block_->push_back(tree::StmtPtr(new tree::Assign(
                        std::move(innerTarget), std::move(innerValue),
                        lineOf(node.offset()))));
                    block_->push_back(tree::StmtPtr(new tree::Assign(
                        expression(assign->target()), fitted(inner->target(), isCharContext(assign->target())),
                        lineOf(node.offset()))));
                    return;
                }
            }

            const int before = beyondCount_;

            canLift_ = true;
            tree::ExprPtr value = fitted(assign->value(), isCharContext(assign->target()));
            tree::ExprPtr target = expression(assign->target());

            if (beyondCount_ != before) { lifted_.clear(); return; }
            flushLifted();
            block_->push_back(tree::StmtPtr(new tree::Assign(
                std::move(target), std::move(value), lineOf(node.offset()))));
            return;
        }

        if ((op == "+=" || op == "-=") && isCharContext(assign->target())) {
            stepChar(assign->target(), op == "+=", assign->value(), node.offset());
            return;
        }
        if (op == "+=" || op == "-=") {
            const int before = beyondCount_;
            tree::ExprPtr target = expression(assign->target());
            tree::ExprPtr value = fitted(assign->value(), false);
            if (beyondCount_ != before) return;
            block_->push_back(tree::StmtPtr(new tree::CompoundAssign(
                std::move(target), op == "+=", std::move(value),
                lineOf(node.offset()))));
            return;
        }
        if (op == "*=" || op == "/=" || op == "%=") {

            if (containsCall(assign->target())) {
                markBeyond(node.offset(),
                           "'" + op + "' on a target that calls a function - "
                           "the spelled-out form reads the target twice and "
                           "would run the call twice; index once into a "
                           "variable first");
                return;
            }
            const tree::Binary::Op mapped =
                op == "*=" ? tree::Binary::Op::Multiply
                           : op == "/=" ? tree::Binary::Op::Divide
                                        : tree::Binary::Op::Modulus;
            const int before = beyondCount_;
            tree::ExprPtr rhs(new tree::Binary(
                mapped, fitted(assign->target(), false), fitted(assign->value(), false)));
            if (isCharContext(assign->target())) rhs = charWrap(std::move(rhs));
            tree::ExprPtr target = expression(assign->target());
            if (beyondCount_ != before) return;
            block_->push_back(tree::StmtPtr(new tree::Assign(
                std::move(target), std::move(rhs), lineOf(node.offset()))));
            return;
        }
        markBeyond(node.offset(),
                   "'" + op + "' - no " + op + " support");
        return;
    }

    if (CCall *call = dynamic_cast<CCall *>(&e)) {
        CIdent *callee = dynamic_cast<CIdent *>(&call->callee());
        if (callee != nullptr) {
            const std::string &name = callee->name();
            const bool isCopy = name == "strcpy" || name == "strcat";
            if (isCopy && knownFunctions_.count(name) == 0 && call->args().size() == 2 && isArrayValued(*call->args()[0]) &&
                dynamic_cast<CStringLit *>(call->args()[0].get()) == nullptr) {
                // Shalimar assigns a text whole, and cuts it where C would write past the array.
                tree::ExprPtr into = expression(*call->args()[0]);
                tree::ExprPtr from = expression(*call->args()[1]);
                if (name == "strcpy") block_->push_back(tree::StmtPtr(new tree::Assign(std::move(into), std::move(from), lineOf(node.offset()))));
                else block_->push_back(tree::StmtPtr(new tree::CompoundAssign(std::move(into), true, std::move(from), lineOf(node.offset()))));
                return;
            }
            if (name == "printf" || name == "puts" || name == "putchar") {
                lowerPrintf(*call);
                return;
            }
        }
        tree::ExprPtr converted = expression(e);
        if (dynamic_cast<tree::Call *>(converted.get()) != nullptr) {
            block_->push_back(tree::StmtPtr(new tree::CallStmt(
                std::move(converted), lineOf(node.offset()))));
        }
        return;
    }

    markBeyond(node.offset(), "an expression statement with no effect Shalimar "
                              "can express");
}

// c += n: a char has no arithmetic of its own in Shalimar.
void CToS::stepChar(CExpr &target, bool isAdd, CExpr &by, std::size_t offset) {
    if (!permissions_.charArithmetic()) {
        markBeyond(offset, std::string("'") + (isAdd ? "+=" : "-=") + "' on a char - C promotes the char to its code and says nothing; "
                           "pass --allow-char-arithmetic to write that promotion out as int()");
        return;
    }
    if (containsCall(target)) {
        markBeyond(offset, "a char element that is stepped, whose index calls a function - index once into a variable first");
        return;
    }
    const int before = beyondCount_;
    tree::ExprPtr sum(new tree::Binary(isAdd ? tree::Binary::Op::Add : tree::Binary::Op::Subtract, fitted(target, false), fitted(by, false)));
    tree::ExprPtr into = expression(target);
    if (beyondCount_ != before) return;
    block_->push_back(tree::StmtPtr(new tree::Assign(std::move(into), charWrap(std::move(sum)), lineOf(offset))));
}

void CToS::visit(CDeclStmt &node) {

    CDeclaration &decl = node.decl();
    std::vector<CDeclaration::Declarator> &declarators = decl.declarators();
    for (std::size_t i = 0; i < declarators.size(); ++i) {
        CDeclaration::Declarator &declarator = declarators[i];

        std::map<std::size_t, Info>::const_iterator found =
            hoisted_.find(declarator.offset);
        if (found == hoisted_.end()) continue;

        scopes_.back()[declarator.name] = found->second;
        const Info &info = found->second;

        if (declarator.init == nullptr || info.isGiven) continue;
        if (info.rank != 0) {
            tree::ExprPtr whole = listFor(*declarator.init, info, false);
            if (whole != nullptr) {
                block_->push_back(tree::StmtPtr(new tree::Assign(
                    tree::ExprPtr(new tree::Var(info.sName)), std::move(whole), lineOf(declarator.offset))));
            }
            continue;
        }
        if (declarator.init->isList()) continue;

        tree::ExprPtr value = fitted(*declarator.init->expr(), info.isChar);
        // The declarator's position, not the statement's: a CDeclStmt is never given an offset of its own, so `node.offset()` is 0 and every hoisted initialiser would claim to come from line 1.
        // The declarator knows where it was written, and for `int a = f(), b = g();` split over two lines it is also the more exact answer of the two.
        block_->push_back(tree::StmtPtr(new tree::Assign(
            tree::ExprPtr(new tree::Var(info.sName)), std::move(value),
            lineOf(declarator.offset))));
    }
}

void CToS::visit(CIf &node) {

    std::unique_ptr<tree::If> branch(new tree::If(lineOf(node.offset())));

    CIf *walk = &node;
    bool firstCondition = true;
    for (;;) {

        canLift_ = firstCondition;
        tree::ExprPtr cond = expression(walk->cond());
        if (firstCondition) flushLifted();
        firstCondition = false;
        tree::Block body;
        block(walk->thenArm(), &body);
        branch->addBranch(std::move(cond), std::move(body));

        CStmt *elseArm = walk->elseArm();
        if (elseArm == nullptr) break;
        if (CIf *chained = dynamic_cast<CIf *>(elseArm)) {
            walk = chained;
            continue;
        }
        tree::Block elseBody;
        block(*elseArm, &elseBody);
        branch->setElse(std::move(elseBody));
        break;
    }
    block_->push_back(tree::StmtPtr(branch.release()));
}

void CToS::visit(CWhile &node) {
    canLift_ = true;
    tree::ExprPtr cond = expression(node.cond());

    if (lifted_.empty()) {
        tree::Block body;
        ++loopDepth_;
        block(node.body(), &body);
        --loopDepth_;
        block_->push_back(tree::StmtPtr(new tree::While(
            std::move(cond), std::move(body), lineOf(node.offset()))));
        return;
    }

    const int line = lineOf(node.offset());
    tree::Block body;
    for (std::size_t i = 0; i < lifted_.size(); ++i) {
        body.push_back(std::move(lifted_[i]));
    }
    lifted_.clear();

    tree::Block leave;
    leave.push_back(tree::StmtPtr(new tree::Break(line)));
    std::unique_ptr<tree::If> test(new tree::If(line));
    test->addBranch(tree::ExprPtr(new tree::Binary(
                        tree::Binary::Op::Equal, std::move(cond), sInt(0))),
                    std::move(leave));
    body.push_back(tree::StmtPtr(test.release()));

    ++loopDepth_;
    block(node.body(), &body);
    --loopDepth_;
    block_->push_back(tree::StmtPtr(new tree::While(
        sInt(1), std::move(body), line)));
}

namespace {

class FindsLoopJump : public CVisitor {
public:
    bool found = false;
    bool findContinueOnly = false;
    bool findBreakOnly = false;

    void visit(CBreak &) override { if (!findContinueOnly) found = true; }
    void visit(CContinue &) override { if (!findBreakOnly) found = true; }
    void visit(CWhile &) override {}
    void visit(CDoWhile &) override {}
    void visit(CFor &) override {}
    void visit(CSwitch &node) override {

        if (findContinueOnly) {
            node.body().accept(*this);
            return;
        }
        FindsLoopJump inner;
        inner.findContinueOnly = true;
        node.body().accept(inner);
        if (inner.found) found = true;
    }
    void visit(CCompound &node) override {
        std::vector<CStmtPtr> &body = node.body();
        for (std::size_t i = 0; i < body.size(); ++i) body[i]->accept(*this);
    }
    void visit(CIf &node) override {
        node.thenArm().accept(*this);
        if (node.elseArm() != nullptr) node.elseArm()->accept(*this);
    }
    void visit(CCase &node) override { node.body().accept(*this); }
    void visit(CLabel &node) override { node.body().accept(*this); }
    void visit(CExprStmt &) override {}
    void visit(CEmpty &) override {}
    void visit(CReturn &) override {}
    void visit(CGoto &) override {}
    void visit(CDeclStmt &) override {}
    void visit(CBeyond &) override {}
    void visit(CIntLit &) override {}
    void visit(CFloatLit &) override {}
    void visit(CCharLit &) override {}
    void visit(CStringLit &) override {}
    void visit(CIdent &) override {}
    void visit(CUnary &) override {}
    void visit(CBinary &) override {}
    void visit(CAssign &) override {}
    void visit(CTernary &) override {}
    void visit(CCall &) override {}
    void visit(CIndex &) override {}
    void visit(CMember &) override {}
    void visit(CCast &) override {}
    void visit(CSizeof &) override {}
    void visit(CComma &) override {}
};

bool containsLoopJump(CStmt &node, bool continueOnly) {
    FindsLoopJump finder;
    finder.findContinueOnly = continueOnly;
    node.accept(finder);
    return finder.found;
}

// Does any case of this switch run on into the next? Asked twice, and it has to give the same answer both times: by the hoist walk, which mints the two temporaries the falling lowering needs, and by the lowering itself.
// The arms are read here exactly as lowerSwitch reads them - grouped labels collapse into one arm, and a case ends itself with break, return or continue.
bool switchFallsThrough(CSwitch &node) {
    CCompound *body = dynamic_cast<CCompound *>(&node.body());
    if (body == nullptr) return false;

    std::vector<std::vector<CStmt *> > arms;
    std::vector<CStmtPtr> &items = body->body();
    for (std::size_t i = 0; i < items.size(); ++i) {
        CStmt *item = items[i].get();
        if (CCase *label = dynamic_cast<CCase *>(item)) {
            CStmt *inner = &label->body();
            while (CCase *grouped = dynamic_cast<CCase *>(inner)) inner = &grouped->body();
            arms.push_back(std::vector<CStmt *>());
            if (dynamic_cast<CEmpty *>(inner) == nullptr) arms.back().push_back(inner);
            continue;
        }
        if (arms.empty()) continue;
        arms.back().push_back(item);
    }

    for (std::size_t i = 0; i + 1 < arms.size(); ++i) {
        const std::vector<CStmt *> &arm = arms[i];
        if (arm.empty()) return true;
        CStmt *last = arm.back();
        if (dynamic_cast<CBreak *>(last) == nullptr &&
            dynamic_cast<CReturn *>(last) == nullptr &&
            dynamic_cast<CContinue *>(last) == nullptr) {
            return true;
        }
    }
    return false;
}

bool containsSwitchBreak(CStmt &node) {
    FindsLoopJump finder;
    finder.findBreakOnly = true;
    node.accept(finder);
    return finder.found;
}

}

void CToS::visit(CDoWhile &node) {

    if (containsLoopJump(node.body(), false)) {
        markBeyond(node.offset(),
                   "a do-while whose body breaks or continues - the peeled "
                   "first pass would put them outside a loop");
        return;
    }
    block(node.body(), block_);
    tree::ExprPtr cond = expression(node.cond());
    tree::Block body;
    ++loopDepth_;
    block(node.body(), &body);
    --loopDepth_;
    block_->push_back(tree::StmtPtr(new tree::While(
        std::move(cond), std::move(body), lineOf(node.offset()))));
}

bool CToS::counterEscapes(CFor &node, const std::string &name) const {

    if (currentFn_ == nullptr) return true;

    if (isFileScope(name)) return true;

    NameScan loop(name);
    loop.run(node);
    NameScan whole(name);
    whole.run(currentFn_->body());
    const std::vector<std::size_t> &uses = whole.uses();
    for (std::size_t i = 0; i < uses.size(); ++i) {
        if (uses[i] > loop.reach()) return true;

        if (loopDepth_ > 0 && uses[i] < node.offset()) return true;
    }
    return false;
}

bool CToS::isFileScope(const std::string &name) const {

    for (std::size_t i = scopes_.size(); i > 1; --i) {
        if (scopes_[i - 1].count(name) != 0) return false;
    }
    return !scopes_.empty() && scopes_[0].count(name) != 0;
}

bool CToS::lowerCountingFor(CFor &node, std::string *escapedCounter) {

    CExprStmt *initStmt = dynamic_cast<CExprStmt *>(node.init());
    if (initStmt == nullptr || node.cond() == nullptr || node.step() == nullptr) {
        return false;
    }
    CAssign *init = dynamic_cast<CAssign *>(&initStmt->expr());
    if (init == nullptr || init->op() != "=") return false;
    CIdent *counter = dynamic_cast<CIdent *>(&init->target());
    if (counter == nullptr) return false;
    const std::string &name = counter->name();

    CBinary *cond = dynamic_cast<CBinary *>(node.cond());
    if (cond == nullptr) return false;
    CIdent *condVar = dynamic_cast<CIdent *>(&cond->lhs());
    if (condVar == nullptr || condVar->name() != name) return false;
    const std::string &relation = cond->op();
    if (relation != "<" && relation != "<=" && relation != ">" && relation != ">=") {
        return false;
    }

    long long sign = 0;
    CExpr *stepAmount = nullptr;
    if (CUnary *unary = dynamic_cast<CUnary *>(node.step())) {
        CIdent *stepVar = dynamic_cast<CIdent *>(&unary->operand());
        if (stepVar == nullptr || stepVar->name() != name) return false;
        if (unary->op() == "++") sign = 1;
        else if (unary->op() == "--") sign = -1;
        else return false;
    } else if (CAssign *compound = dynamic_cast<CAssign *>(node.step())) {
        CIdent *stepVar = dynamic_cast<CIdent *>(&compound->target());
        if (stepVar == nullptr || stepVar->name() != name) return false;
        if (compound->op() == "+=") sign = 1;
        else if (compound->op() == "-=") sign = -1;
        else return false;
        stepAmount = &compound->value();
    } else {
        return false;
    }

    if ((sign > 0 && (relation == ">" || relation == ">=")) ||
        (sign < 0 && (relation == "<" || relation == "<="))) {
        return false;
    }

    if (counterEscapes(node, name)) {
        if (escapedCounter != nullptr) *escapedCounter = name;
        return false;
    }

    // Shalimar works its bound and step out once, and steps by itself whatever the body does to the counter.
    WriteScan inside;
    inside.run(node.body());
    ReadScan read;
    read.look(cond->rhs());
    if (stepAmount != nullptr) read.look(*stepAmount);
    WriteScan bound;
    bound.look(cond->rhs());
    if (inside.writes(name) || bound.callsOwn()) return false;
    for (std::set<std::string>::const_iterator it = read.names().begin(); it != read.names().end(); ++it) {
        const Info *used = lookup(*it);
        const bool isArray = used != nullptr && used->rank > 0;
        if (inside.writes(*it) || (isArray && inside.hands(*it)) || (isFileScope(*it) && !used->isConst && inside.callsOwn())) return false;
    }

    const Info *info = lookup(name);
    const std::string sName = info != nullptr ? info->sName : name;

    tree::ExprPtr start = expression(init->value());
    tree::ExprPtr end = expression(cond->rhs());
    if (relation == "<") {
        end.reset(new tree::Binary(tree::Binary::Op::Subtract,
                                       std::move(end), sInt(1)));
    } else if (relation == ">") {
        end.reset(new tree::Binary(tree::Binary::Op::Add,
                                       std::move(end), sInt(1)));
    }

    tree::ExprPtr step;
    if (stepAmount != nullptr) {
        step = expression(*stepAmount);
        if (sign < 0) {
            step.reset(new tree::Binary(tree::Binary::Op::Subtract,
                                            sInt(0), std::move(step)));
        }
    } else if (sign < 0) {
        step = sInt(-1);
    }

    tree::Block body;
    ++loopDepth_;
    block(node.body(), &body);
    --loopDepth_;

    block_->push_back(tree::StmtPtr(new tree::For(
        sName, std::move(start), std::move(end), std::move(step),
        std::move(body), lineOf(node.offset()))));
    return true;
}

void CToS::visit(CFor &node) {
    std::string escaped;
    if (lowerCountingFor(node, &escaped)) return;

    if (containsLoopJump(node.body(), true)) {
        markBeyond(node.offset(),
                   escaped.empty()
                       ? std::string(
                             "a for loop that does not count and whose body "
                             "continues - the lowered while would skip the step")
                       : "a for loop whose counter '" + escaped + "' is read "
                         "after the loop and whose body continues - reading it "
                         "afterwards rules out Shalimar's counting for, which "
                         "binds its own counter, and the while left to lower "
                         "to would skip its step at the continue");
        return;
    }

    if (node.init() != nullptr) statement(*node.init());

    tree::ExprPtr cond;
    if (node.cond() != nullptr) {
        cond = expression(*node.cond());
    } else {
        cond = sInt(1);
    }

    tree::Block body;
    ++loopDepth_;
    block(node.body(), &body);
    if (node.step() != nullptr) {
        tree::Block *saved = block_;
        block_ = &body;
        CExpr &step = *node.step();
        if (CUnary *bump = dynamic_cast<CUnary *>(&step)) {
            if (bump->op() == "++" || bump->op() == "--") {
                block_->push_back(tree::StmtPtr(new tree::CompoundAssign(
                    expression(bump->operand()), bump->op() == "++", sInt(1),
                    lineOf(node.offset()))));
            } else {
                markBeyond(node.offset(), "a for step this converter cannot carry");
            }
        } else if (CAssign *assign = dynamic_cast<CAssign *>(&step)) {
            if (assign->op() == "+=" || assign->op() == "-=") {
                block_->push_back(tree::StmtPtr(new tree::CompoundAssign(
                    expression(assign->target()), assign->op() == "+=",
                    expression(assign->value()), lineOf(node.offset()))));
            } else if (assign->op() == "=") {
                block_->push_back(tree::StmtPtr(new tree::Assign(
                    expression(assign->target()), expression(assign->value()),
                    lineOf(node.offset()))));
            } else {
                markBeyond(node.offset(), "a for step this converter cannot carry");
            }
        } else {
            markBeyond(node.offset(), "a for step this converter cannot carry");
        }
        block_ = saved;
    }
    --loopDepth_;

    block_->push_back(tree::StmtPtr(new tree::While(
        std::move(cond), std::move(body), lineOf(node.offset()))));
}

void CToS::lowerFallingSwitchArms(CSwitch &node, const SwitchTemps &names,
                                  std::vector<SwitchArm> &arms,
                                  const std::vector<bool> &terminates,
                                  bool wrapped) {
    const int line = lineOf(node.offset());

    const int count = static_cast<int>(arms.size());

    block_->push_back(tree::StmtPtr(new tree::Assign(
        tree::ExprPtr(new tree::Var(names.entry)), sInt(count), line)));

    struct Unmatched {
        const std::string &entry;
        int count;
        tree::ExprPtr operator()() const {
            return tree::ExprPtr(new tree::Binary(
                tree::Binary::Op::Equal,
                tree::ExprPtr(new tree::Var(entry)), sInt(count)));
        }
    } unmatched = {names.entry, count};

    std::size_t defaultIndex = arms.size();
    for (std::size_t i = 0; i < arms.size(); ++i) {
        SwitchArm &arm = arms[i];
        if (arm.isDefault && arm.values.empty()) {
            defaultIndex = i;
            continue;
        }

        tree::ExprPtr match;
        for (std::size_t v = 0; v < arm.values.size(); ++v) {
            tree::ExprPtr test(new tree::Binary(
                tree::Binary::Op::Equal,
                tree::ExprPtr(new tree::Var(names.selector)),
                std::move(arm.values[v])));
            if (match == nullptr) match = std::move(test);
            else match.reset(new tree::Binary(tree::Binary::Op::Or,
                                                  std::move(match),
                                                  std::move(test)));
        }

        if (arm.isDefault) defaultIndex = i;
        if (match == nullptr) continue;

        tree::Block set;
        set.push_back(tree::StmtPtr(new tree::Assign(
            tree::ExprPtr(new tree::Var(names.entry)),
            sInt(static_cast<int>(i)), line)));
        std::unique_ptr<tree::If> pick(new tree::If(line));
        pick->addBranch(tree::ExprPtr(new tree::Binary(
                            tree::Binary::Op::And, unmatched(),
                            std::move(match))),
                        std::move(set));
        block_->push_back(tree::StmtPtr(pick.release()));
    }

    if (defaultIndex < arms.size()) {
        tree::Block set;
        set.push_back(tree::StmtPtr(new tree::Assign(
            tree::ExprPtr(new tree::Var(names.entry)),
            sInt(static_cast<int>(defaultIndex)), line)));
        std::unique_ptr<tree::If> fallback(new tree::If(line));
        fallback->addBranch(unmatched(), std::move(set));
        block_->push_back(tree::StmtPtr(fallback.release()));
    }

    block_->push_back(tree::StmtPtr(new tree::Assign(
        tree::ExprPtr(new tree::Var(names.done)), sInt(0), line)));

    for (std::size_t i = 0; i < arms.size(); ++i) {
        SwitchArm &arm = arms[i];

        tree::Block armBody;
        tree::Block *saved = block_;
        block_ = &armBody;
        for (std::size_t k = 0; k < arm.body.size(); ++k) {

            if (!wrapped && dynamic_cast<CBreak *>(arm.body[k]) != nullptr) {
                markBeyond(arm.body[k]->offset(),
                           "a break inside the case but not at its end");
                continue;
            }
            statement(*arm.body[k]);
        }

        if (terminates[i] && i + 1 < arms.size()) {
            armBody.push_back(tree::StmtPtr(new tree::Assign(
                tree::ExprPtr(new tree::Var(names.done)), sInt(1),
                line)));
        }
        block_ = saved;

        if (armBody.empty()) continue;

        tree::ExprPtr reached(new tree::Binary(
            tree::Binary::Op::LessEqual,
            tree::ExprPtr(new tree::Var(names.entry)),
            sInt(static_cast<int>(i))));
        tree::ExprPtr running(new tree::Binary(
            tree::Binary::Op::Equal,
            tree::ExprPtr(new tree::Var(names.done)), sInt(0)));
        std::unique_ptr<tree::If> guard(new tree::If(line));
        guard->addBranch(tree::ExprPtr(new tree::Binary(
                             tree::Binary::Op::And, std::move(reached),
                             std::move(running))),
                         std::move(armBody));
        block_->push_back(tree::StmtPtr(guard.release()));
    }

}

void CToS::lowerSwitch(CSwitch &node) {

    CCompound *body = dynamic_cast<CCompound *>(&node.body());
    if (body == nullptr) {
        markBeyond(node.offset(), "a switch whose body is not a block");
        return;
    }

    std::map<std::size_t, SwitchTemps>::const_iterator minted =
        switchTemps_.find(node.offset());
    if (minted == switchTemps_.end()) {
        markBeyond(node.offset(), "a switch the hoist walk never reached");
        return;
    }
    const SwitchTemps names = minted->second;
    const std::string selector = names.selector;

    block_->push_back(tree::StmtPtr(new tree::Assign(
        tree::ExprPtr(new tree::Var(selector)),
        intWrap(expression(node.cond())), lineOf(node.offset()))));

    std::vector<SwitchArm> arms;

    std::vector<CStmtPtr> &items = body->body();
    for (std::size_t i = 0; i < items.size(); ++i) {
        CStmt *item = items[i].get();
        while (CCase *label = dynamic_cast<CCase *>(item)) {
            SwitchArm arm;
            arm.offset = label->offset();
            if (label->isDefault()) {
                arm.isDefault = true;
            } else {
                arm.values.push_back(fitted(*label->value(), false));
            }

            CStmt *inner = &label->body();
            while (CCase *grouped = dynamic_cast<CCase *>(inner)) {
                if (grouped->isDefault()) arm.isDefault = true;
                else arm.values.push_back(fitted(*grouped->value(), false));
                inner = &grouped->body();
            }
            arms.push_back(std::move(arm));
            if (dynamic_cast<CEmpty *>(inner) == nullptr) {
                arms.back().body.push_back(inner);
            }
            item = nullptr;
            break;
        }
        if (item == nullptr) continue;
        if (arms.empty()) {
            markBeyond(node.offset(), "a statement before the first case");
            return;
        }
        arms.back().body.push_back(item);
    }

    std::vector<bool> terminates(arms.size(), false);
    bool anyFallsThrough = false;
    for (std::size_t i = 0; i < arms.size(); ++i) {
        SwitchArm &arm = arms[i];
        if (!arm.body.empty() &&
            dynamic_cast<CBreak *>(arm.body.back()) != nullptr) {
            terminates[i] = true;
            arm.body.pop_back();
        }
        if (!arm.body.empty() &&
            (dynamic_cast<CReturn *>(arm.body.back()) != nullptr ||
             dynamic_cast<CContinue *>(arm.body.back()) != nullptr)) {

            terminates[i] = true;
        }
        if (!terminates[i] && i + 1 < arms.size()) anyFallsThrough = true;
    }

    bool needsWrapper = false;
    for (std::size_t i = 0; i < arms.size() && !needsWrapper; ++i) {
        for (std::size_t k = 0; k < arms[i].body.size(); ++k) {
            if (containsSwitchBreak(*arms[i].body[k])) { needsWrapper = true; break; }
        }
    }

    if (needsWrapper) {
        for (std::size_t i = 0; i < arms.size(); ++i) {
            for (std::size_t k = 0; k < arms[i].body.size(); ++k) {
                if (containsLoopJump(*arms[i].body[k], true)) {
                    markBeyond(arms[i].body[k]->offset(),
                               "a continue in a case that also breaks out of "
                               "the switch - the two want different loops");
                    needsWrapper = false;
                }
            }
        }
    }

    const int outerLoopDepth = loopDepth_;
    loopDepth_ = needsWrapper ? 1 : 0;

    tree::Block *outerBlock = block_;
    tree::Block wrapped;
    if (needsWrapper) block_ = &wrapped;

    // A case running on into the next is lowered, not refused: the entry index and the done flag reproduce C's rule exactly, so it costs readability and not meaning, and is not asked about (CLAUDE.md, "A falling switch").
    if (anyFallsThrough && names.entry.empty()) {
        // The hoist walk decides whether to mint the two temporaries, using switchFallsThrough.
        // If it said no and the arms say yes the two have drifted apart, and the honest answer is a refusal rather than a reference to a name that was never declared.
        markBeyond(node.offset(),
                   "a switch this converter read two different ways - report it");
        loopDepth_ = outerLoopDepth;
        block_ = outerBlock;
        return;
    }

    if (anyFallsThrough) {
        lowerFallingSwitchArms(node, names, arms, terminates, needsWrapper);
        loopDepth_ = outerLoopDepth;
        closeSwitchWrapper(node, needsWrapper, outerBlock, wrapped);
        return;
    }

    std::unique_ptr<tree::If> chain(new tree::If(lineOf(node.offset())));
    tree::Block defaultBody;
    bool haveDefault = false;
    bool haveBranch = false;

    for (std::size_t i = 0; i < arms.size(); ++i) {
        SwitchArm &arm = arms[i];

        if (!terminates[i] && i + 1 < arms.size()) {
            markBeyond(arm.offset,
                       "a case that falls through into the next - materialise "
                       "it by hand");
            continue;
        }

        tree::Block armBody;
        tree::Block *saved = block_;
        block_ = &armBody;
        for (std::size_t k = 0; k < arm.body.size(); ++k) {

            if (!needsWrapper && dynamic_cast<CBreak *>(arm.body[k]) != nullptr) {
                markBeyond(arm.body[k]->offset(),
                           "a break inside the case but not at its end");
                continue;
            }
            statement(*arm.body[k]);
        }
        block_ = saved;

        if (arm.isDefault) {
            haveDefault = true;
            defaultBody = std::move(armBody);
            continue;
        }

        tree::ExprPtr cond;
        for (std::size_t v = 0; v < arm.values.size(); ++v) {
            tree::ExprPtr test(new tree::Binary(
                tree::Binary::Op::Equal,
                tree::ExprPtr(new tree::Var(selector)),
                std::move(arm.values[v])));
            if (cond == nullptr) cond = std::move(test);
            else cond.reset(new tree::Binary(tree::Binary::Op::Or,
                                                 std::move(cond), std::move(test)));
        }
        chain->addBranch(std::move(cond), std::move(armBody));
        haveBranch = true;
    }

    loopDepth_ = outerLoopDepth;

    if (haveDefault) chain->setElse(std::move(defaultBody));
    if (haveBranch) {
        block_->push_back(tree::StmtPtr(chain.release()));
    }
    closeSwitchWrapper(node, needsWrapper, outerBlock, wrapped);
}

void CToS::closeSwitchWrapper(CSwitch &node, bool needsWrapper,
                              tree::Block *outerBlock,
                              tree::Block &wrapped) {
    if (!needsWrapper) return;
    const int line = lineOf(node.offset());
    block_ = outerBlock;
    wrapped.push_back(tree::StmtPtr(new tree::Break(line)));
    block_->push_back(tree::StmtPtr(
        new tree::While(sInt(1), std::move(wrapped), line)));
}

void CToS::visit(CSwitch &node) {
    lowerSwitch(node);
}

void CToS::visit(CCase &node) {

    markBeyond(node.offset(), "a case label outside a switch this converter read");
}

void CToS::visit(CBreak &node) {
    if (loopDepth_ == 0) {
        markBeyond(node.offset(), "a break bound to a switch, not a loop");
        return;
    }
    block_->push_back(tree::StmtPtr(
        new tree::Break(lineOf(node.offset()))));
}

void CToS::visit(CContinue &node) {
    block_->push_back(tree::StmtPtr(
        new tree::Continue(lineOf(node.offset()))));
}

bool CToS::lowerTernaryReturn(CTernary &top, std::size_t offset,
                             tree::Block *into) {

    const int before = beyondCount_;
    std::unique_ptr<tree::If> branch(new tree::If(lineOf(offset)));

    CTernary *walk = &top;
    for (;;) {
        tree::ExprPtr cond = expression(walk->cond());
        tree::Block thenBody;
        if (!returnArm(walk->thenArm(), offset, &thenBody)) return false;
        branch->addBranch(std::move(cond), std::move(thenBody));

        if (CTernary *chained = dynamic_cast<CTernary *>(&walk->elseArm())) {
            walk = chained;
            continue;
        }
        tree::Block elseBody;
        if (!returnArm(walk->elseArm(), offset, &elseBody)) return false;
        branch->setElse(std::move(elseBody));
        break;
    }

    if (beyondCount_ != before) return false;
    into->push_back(tree::StmtPtr(branch.release()));
    return true;
}

bool CToS::returnArm(CExpr &value, std::size_t offset, tree::Block *into) {

    if (CTernary *nested = dynamic_cast<CTernary *>(&value)) {
        return lowerTernaryReturn(*nested, offset, into);
    }
    if (currentIsMain_) {
        program_->borrow("exit", lineOf(offset));
        std::unique_ptr<tree::Call> leave(new tree::Call("exit", lineOf(offset)));
        leave->add(fitted(value, false));
        into->push_back(tree::StmtPtr(new tree::CallStmt(tree::ExprPtr(leave.release()), lineOf(offset))));
        return true;
    }
    std::unique_ptr<tree::Return> ret(new tree::Return(lineOf(offset)));
    ret->add(fitted(value, currentReturnsChar_));
    into->push_back(tree::StmtPtr(ret.release()));
    return true;
}

void CToS::visit(CReturn &node) {

    if (node.value() != nullptr) {
        if (CTernary *ternary = dynamic_cast<CTernary *>(node.value())) {
            lowerTernaryReturn(*ternary, node.offset(), block_);
            return;
        }
    }

    const int before = beyondCount_;
    std::unique_ptr<tree::Return> ret(
        new tree::Return(lineOf(node.offset())));
    if (node.value() != nullptr) {

        if (currentIsMain_) {
            if (!BorrowScan::isZero(*node.value())) {
                canLift_ = true;
                tree::ExprPtr status = fitted(*node.value(), false);
                flushLifted();
                if (beyondCount_ != before) return;
                program_->borrow("exit", lineOf(node.offset()));
                std::unique_ptr<tree::Call> leave(new tree::Call("exit", lineOf(node.offset())));
                leave->add(std::move(status));
                block_->push_back(tree::StmtPtr(new tree::CallStmt(tree::ExprPtr(leave.release()), lineOf(node.offset()))));
                return;
            }
        } else {
            canLift_ = true;
            tree::ExprPtr value = fitted(*node.value(), currentReturnsChar_);
            flushLifted();
            ret->add(std::move(value));
        }
    }
    if (beyondCount_ != before) {

        return;
    }
    block_->push_back(tree::StmtPtr(ret.release()));
}

void CToS::visit(CGoto &node) {
    markBeyond(node.offset(), "'goto' - no goto support");
}

void CToS::visit(CLabel &node) {
    markBeyond(node.offset(), "a label - no goto support");
    statement(node.body());
}

void CToS::visit(CCompound &node) {

    block(node, block_);
}

void CToS::lowerPrintf(CCall &call) {
    CIdent *callee = static_cast<CIdent *>(&call.callee());
    const std::string &name = callee->name();
    const int line = lineOf(call.offset());

    if (name == "putchar") {
        if (call.args().size() != 1) {
            markBeyond(call.offset(), "putchar without its one argument");
            return;
        }
        CCharLit *lit = dynamic_cast<CCharLit *>(call.args()[0].get());
        if (lit != nullptr && lit->value() == '\n') {
            block_->push_back(tree::StmtPtr(new tree::Print(true, line)));
            return;
        }
        std::unique_ptr<tree::Print> print(new tree::Print(false, line));
        print->add(fitted(*call.args()[0], true));
        block_->push_back(tree::StmtPtr(print.release()));
        return;
    }

    if (name == "puts") {
        if (call.args().size() != 1) {
            markBeyond(call.offset(), "puts without its one argument");
            return;
        }
        std::unique_ptr<tree::Print> print(new tree::Print(true, line));
        print->add(expression(*call.args()[0]));
        block_->push_back(tree::StmtPtr(print.release()));
        return;
    }

    std::vector<CExprPtr> &args = call.args();
    if (args.empty()) {
        markBeyond(call.offset(), "printf with no format");
        return;
    }
    CStringLit *format = dynamic_cast<CStringLit *>(args[0].get());
    if (format == nullptr) {
        markBeyond(call.offset(), "printf whose format is not a literal");
        return;
    }

    // A line is cut at its holes. '?' writes a space after every item, so a space beside a hole is that space, and
    // what stands with no space between is one item: texts and chars are joined, and a number cannot be.
    struct Piece {
        enum Kind { Literal, Text, Letter, Number };

        Kind kind = Literal;
        std::string literal;
        std::string parameter;
        int precision = -1;
        bool isApart = false;   // a space stands before it
    };
    std::vector<std::vector<Piece>> lines(1);
    std::vector<bool> isEnded;
    std::vector<tree::Param> params;
    std::vector<tree::ExprPtr> callArgs;
    std::string pending;
    bool isApart = false;

    const auto takeLiteral = [&]() {
        std::vector<Piece> &here = lines.back();
        if (!here.empty() && !pending.empty() && pending[0] == ' ') {
            pending.erase(0, 1);
            isApart = true;
        }
        const bool endsApart = !pending.empty() && pending[pending.size() - 1] == ' ';
        if (endsApart) pending.erase(pending.size() - 1);
        if (!pending.empty() || (endsApart && here.empty())) {
            Piece piece;
            piece.literal = pending;
            piece.isApart = isApart;
            here.push_back(piece);
            isApart = false;
        }
        if (endsApart) isApart = true;
        pending.clear();
    };

    const std::string &text = format->text();
    if (!isSpellable(text)) {
        markBeyond(call.offset(), "a format with a control character - Shalimar has \\n and \\t and no others");
        return;
    }
    std::size_t nextArg = 1;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') {
            takeLiteral();
            isEnded.push_back(true);
            lines.push_back(std::vector<Piece>());
            isApart = false;
            continue;
        }
        if (text[i] != '%') {
            pending += text[i];
            continue;
        }

        // '%.5f' is 'prec(5)': a fixed number of decimal places in both. A width or a flag has no form here.
        ++i;
        int precision = 6;
        bool isPrecise = false;
        if (i < text.size() && text[i] == '.') {
            ++i;
            isPrecise = true;
            precision = 0;
            while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
                if (precision <= kPrecisionLimit) precision = precision * 10 + (text[i] - '0');
                ++i;
            }
        }
        while (permissions_.narrowing() && i < text.size() && (text[i] == 'l' || text[i] == 'h' || text[i] == 'L')) ++i;
        if (i >= text.size()) {
            markBeyond(call.offset(), "a format ending in '%'");
            return;
        }
        const char spec = text[i];
        if (spec == '%') {
            pending += '%';
            continue;
        }
        if (nextArg >= args.size()) {
            markBeyond(call.offset(), "more format holes than arguments");
            return;
        }
        if (spec == 'f' && precision > kPrecisionLimit) {
            markBeyond(call.offset(), "a precision past 17 places, which is further than a double carries and further than 'prec' is asked to go");
            return;
        }
        if (spec != 'f' && isPrecise) {
            markBeyond(call.offset(), std::string("a precision on '%") + spec + "' - only '%.Nf' carries, being the fixed places 'prec' also means");
            return;
        }

        CExpr &argument = *args[nextArg++];
        Piece piece;
        tree::Param param;
        param.byReference = false;
        param.name = "a" + std::to_string(params.size() + 1);
        piece.parameter = param.name;
        if (spec == 'f') {
            piece.kind = Piece::Number;
            piece.precision = precision;
            param.type = tree::Type::realType();
        } else if (spec == 'd' || spec == 'i' || (spec == 'u' && permissions_.narrowing())) {
            piece.kind = Piece::Number;
            param.type = tree::Type::intType();
        } else if (spec == 'c') {
            piece.kind = Piece::Letter;
            param.type = tree::Type::charType();
        } else if (spec == 's') {
            piece.kind = Piece::Text;
            param.type = tree::Type::arrayOf(tree::Type::charType());
        } else {
            markBeyond(call.offset(), std::string("the '%") + spec + "' format - only %d %i %f %.Nf %s %c carry, and '?' writes a real in fixed notation");
            return;
        }
        callArgs.push_back(spec == 's' ? expression(argument) : fitted(argument, spec == 'c'));
        params.push_back(param);

        const bool isFirst = lines.back().empty() && pending.empty();
        takeLiteral();
        piece.isApart = isApart && !isFirst;
        isApart = false;
        lines.back().push_back(piece);
    }
    if (nextArg < args.size()) {
        markBeyond(call.offset(), "printf with more arguments than the format has holes - C evaluates the extras; give each one a hole, or drop it");
        return;
    }
    takeLiteral();
    isEnded.push_back(false);

    bool isSpaced = false;
    tree::Block prints;
    for (std::size_t at = 0; at < lines.size(); ++at) {
        const std::vector<Piece> &pieces = lines[at];
        if (pieces.empty() && !isEnded[at]) continue;
        std::unique_ptr<tree::Print> print(new tree::Print(isEnded[at], line));
        for (std::size_t i = 0; i < pieces.size();) {
            const Piece &first = pieces[i];
            isSpaced = isSpaced || (i > 0 && !first.isApart);
            if (first.kind == Piece::Number) {
                if (first.precision >= 0) print->add(tree::ExprPtr(new tree::Precision(sInt(first.precision))));
                print->add(tree::ExprPtr(new tree::Var(first.parameter)));
                ++i;
                continue;
            }
            const auto itemOf = [](const Piece &piece) {
                return tree::ExprPtr(piece.kind == Piece::Literal ? static_cast<tree::Expr *>(new tree::StrLit(piece.literal))
                                                                  : new tree::Var(piece.parameter));
            };
            tree::ExprPtr joined = itemOf(first);
            std::size_t next = i + 1;
            const auto goesOn = [&](std::size_t k) { return k < pieces.size() && !pieces[k].isApart && pieces[k].kind != Piece::Number; };
            // Two chars do not add up to a text, and a text before them does.
            if (first.kind == Piece::Letter && goesOn(next) && pieces[next].kind == Piece::Letter)
                joined.reset(new tree::Binary(tree::Binary::Op::Add, tree::ExprPtr(new tree::StrLit("")), std::move(joined)));
            for (; goesOn(next); ++next) joined.reset(new tree::Binary(tree::Binary::Op::Add, std::move(joined), itemOf(pieces[next])));
            print->add(std::move(joined));
            i = next;
        }
        prints.push_back(tree::StmtPtr(print.release()));
    }
    if (isSpaced) {
        diagnostics_.report(Severity::Warning, source_, source_.locate(call.offset()), "C2010",
                            "a number stands here with no space beside it, and '?' writes a space after every item",
                            "the C wrote no space there and this writes one - 'value 5.' becomes 'value 5 .'");
    }

    if (params.empty()) {
        for (std::size_t i = 0; i < prints.size(); ++i) block_->push_back(std::move(prints[i]));
        return;
    }
    const std::string fn = printFunction(text, params, std::move(prints), line);
    std::unique_ptr<tree::Call> made(new tree::Call(fn, line));
    for (std::size_t i = 0; i < callArgs.size(); ++i) made->add(std::move(callArgs[i]));
    block_->push_back(tree::StmtPtr(new tree::CallStmt(tree::ExprPtr(made.release()), line)));
}

std::string CToS::printFunction(const std::string &format,
                                const std::vector<tree::Param> &params,
                                tree::Block body, int line) {
    std::string key = format;
    for (std::size_t i = 0; i < params.size(); ++i) {
        key += '\x01';
        key += params[i].type->spelling();
    }
    std::map<std::string, std::string>::const_iterator known =
        printFunctions_.find(key);
    if (known != printFunctions_.end()) return known->second;

    char stem[24];
    std::snprintf(stem, sizeof stem, "print_%d", ++printCount_);
    const std::string name = rename(stem);

    tree::Prototype proto(name, line);
    proto.inputs = params;

    body.push_back(tree::StmtPtr(new tree::Return(line)));
    program_->add(std::unique_ptr<tree::Function>(
        new tree::Function(std::move(proto), std::move(body))));

    printFunctions_[key] = name;
    return name;
}

// The values of an enumeration are constants of int.
void CToS::declareEnum(const CType &type, std::size_t offset) {
    long long next = 0;
    for (std::size_t i = 0; i < type.enumerators().size(); ++i) {
        const CType::Enumerator &each = type.enumerators()[i];
        if (each.value != nullptr && !constantOf(static_cast<CExpr &>(*each.value), &next)) {
            markBeyond(offset, "'" + each.name + "' - an enumerator whose value cannot be worked out here");
            continue;
        }
        Info info;
        info.sName = rename(each.name);
        info.type = tree::Type::intType();
        info.isConst = info.hasValue = info.isGiven = true;
        info.value = next;
        scopes_.back()[each.name] = info;
        std::unique_ptr<tree::Declare> made(new tree::Declare(tree::Type::intType(), info.sName, sInt(next), lineOf(offset)));
        made->setConst();
        block_->push_back(tree::StmtPtr(made.release()));
        ++next;
    }
}

namespace {

bool isTextLiteral(CInit &init) { return !init.isList() && dynamic_cast<CStringLit *>(init.expr()) != nullptr; }

std::size_t textSize(CInit &init) { return static_cast<CStringLit *>(init.expr())->text().size(); }

// The longest text of a list, or -1 when the list is not all texts.
long long widestText(CInit &init) {
    long long widest = -1;
    if (isTextLiteral(init)) return static_cast<long long>(textSize(init));
    if (!init.isList()) return -1;
    for (std::size_t i = 0; i < init.items().size(); ++i) {
        const long long here = widestText(init.items()[i]);
        if (here < 0) return -1;
        if (here > widest) widest = here;
    }
    return widest;
}

}

// A list as Shalimar takes one. C fills what is left out with zeros, and lets a table be written as one run of
// numbers; Shalimar wants every row whole, a comma standing for each value left out. Null where there is no form.
tree::ExprPtr CToS::listFor(CInit &init, const Info &info, bool mayLeaveOut) {
    if (isTextLiteral(init)) return expression(*init.expr());
    if (!init.isList()) {
        markBeyond(init.expr()->offset(), "an array initialised from an expression");
        return nullptr;
    }
    struct Builder {
        CToS &self;
        const Info &info;
        bool isZero;

        tree::ExprPtr scalar(CInit &item) {
            CInit *value = &item;
            while (value->isList() && !value->items().empty()) value = &value->items()[0];
            if (value->isList()) return tree::ExprPtr(new tree::Blank());
            long long known = 1;
            CFloatLit *real = dynamic_cast<CFloatLit *>(value->expr());
            const bool isNothing = real != nullptr ? real->value() == 0.0 : self.constantOf(*value->expr(), &known) && known == 0;
            if (!isNothing) isZero = false;
            return self.fitted(*value->expr(), info.isChar);
        }

        tree::ExprPtr rows(std::vector<CInit> &items, std::size_t &next, std::size_t axis) {
            std::unique_ptr<tree::ArrayLit> list(new tree::ArrayLit());
            const bool isLast = axis + 1 == info.extents.size();
            for (long long i = 0; i < info.extents[axis]; ++i) {
                if (next >= items.size()) {
                    if (info.extents.size() == 1) break;
                    if (isLast && info.extents[axis] == 1) list->add(sInt(0));
                    else list->add(tree::ExprPtr(new tree::Blank()));
                    continue;
                }
                CInit &item = items[next];
                if (isLast) {
                    ++next;
                    list->add(scalar(item));
                } else if (isTextLiteral(item)) {
                    ++next;
                    isZero = false;
                    list->add(self.expression(*item.expr()));
                } else if (item.isList()) {
                    ++next;
                    std::size_t inner = 0;
                    list->add(rows(item.items(), inner, axis + 1));
                } else {
                    list->add(rows(items, next, axis + 1));
                }
            }
            return tree::ExprPtr(list.release());
        }
    } builder{*this, info, true};
    // char s[] = {"text"} is the text.
    if (info.extents.size() == 1 && init.items().size() == 1 && isTextLiteral(init.items()[0])) return expression(*init.items()[0].expr());
    std::size_t next = 0;
    tree::ExprPtr list = builder.rows(init.items(), next, 0);
    return builder.isZero && mayLeaveOut ? nullptr : std::move(list);
}

void CToS::declareLocal(CDeclaration &decl, Place place) {

    if (decl.bareType() != nullptr && decl.bareType()->kind() == CType::Kind::Enum) declareEnum(*decl.bareType(), declOffset(decl));

    std::vector<CDeclaration::Declarator> &declarators = decl.declarators();
    for (std::size_t i = 0; i < declarators.size(); ++i) {
        CDeclaration::Declarator &declarator = declarators[i];
        CType *type = declarator.type.get();
        CInit *init = declarator.init.get();
        const std::string quoted = "'" + declarator.name + "'";

        Info info;
        CType *walk = type;
        std::vector<CNode *> bounds;
        while (walk != nullptr && walk->kind() == CType::Kind::Array) {
            bounds.push_back(walk->length());
            walk = walk->base();
        }
        info.rank = static_cast<int>(bounds.size());
        if (i == 0 && walk != nullptr && walk->kind() == CType::Kind::Enum && walk->hasMemberList()) declareEnum(*walk, declarator.offset);

        // A pointer that only ever names a text written out here is that text; a list of them, a table.
        const long long widest = init != nullptr && isPointerToText(walk) ? widestText(*init) : -1;
        const bool isPointer = widest >= 0 && info.rank <= 1;
        if (isPointer) {
            walk = walk->base();
            ++info.rank;
        }

        if (walk == nullptr ||
            (walk->kind() != CType::Kind::Int && walk->kind() != CType::Kind::Char && walk->kind() != CType::Kind::Enum &&
             walk->kind() != CType::Kind::Float && walk->kind() != CType::Kind::Double)) {
            markBeyond(declarator.offset, quoted + " - " + noSupportFor(type));
            continue;
        }
        bool lossy = false;
        const tree::Type *scalar = scalarS(*walk, &lossy);
        if (scalar == nullptr || lossy) {
            markBeyond(declarator.offset, quoted + " - " + noSupportFor(walk));
            continue;
        }
        info.isChar = scalar->kind() == tree::Type::Kind::Char;
        info.type = scalar;

        bool isBounded = true;
        for (std::size_t k = 0; k < bounds.size(); ++k) {
            long long size = 0;
            if (bounds[k] != nullptr && !constantOf(static_cast<CExpr &>(*bounds[k]), &size)) isBounded = false;
            info.extents.push_back(size);
        }
        if (isPointer) info.extents.push_back(widest + 1);
        if (isBounded && !info.extents.empty() && info.extents[0] == 0) {
            if (init == nullptr) {
                markBeyond(declarator.offset, quoted + ": an array without a bound");
                continue;
            }
            info.extents[0] = countOf(*init, info.extents, info.isChar);
        }
        // A text may fill its array in C, which leaves the end mark out. Shalimar keeps room for one.
        const long long longest = init != nullptr && info.isChar && !info.extents.empty() ? longestText(*init) : -1;
        if (isBounded && longest >= 0 && longest >= info.extents.back()) info.extents.back() = longest + 1;

        const bool isConst = walk->isConst() && info.rank == 0 && init != nullptr && !init->isList() && isConstant(*init->expr());
        if (isConst) {
            info.isConst = true;
            info.hasValue = scalar->kind() != tree::Type::Kind::Real && constantOf(*init->expr(), &info.value);
        }
        const bool isWorkedOut = init == nullptr || isConst || (info.rank > 0 ? isConstantList(*init) : place != Place::Top);
        info.isGiven = isConst || place != Place::Top || (info.rank > 0 && isWorkedOut && blockDepth_ <= 1);
        info.sName = rename(declarator.name);
        if (place == Place::Static) lastingNames_.insert(info.sName);
        if (place == Place::File) scopes_.back()[declarator.name] = info;
        else hoisted_[declarator.offset] = info;

        std::unique_ptr<tree::Declare> made(new tree::Declare(scalar, info.sName, nullptr, lineOf(declarator.offset)));
        if (isConst) made->setConst();
        for (std::size_t k = 0; k < info.extents.size(); ++k) {
            if (isBounded) made->addExtent(sInt(info.extents[k]));
            else made->addExtent(expression(static_cast<CExpr &>(*bounds[k])));
        }
        if (init != nullptr && info.isGiven) {
            if (info.rank == 0) made->initial() = fitted(init->isList() ? *init->items()[0].expr() : *init->expr(), info.isChar);
            else if (isBounded) made->initial() = listFor(*init, info, true);
            else markBeyond(declarator.offset, quoted + ": a list for an array whose size cannot be worked out here");
        }
        block_->push_back(tree::StmtPtr(made.release()));
    }
}

bool CToS::isConstantList(CInit &init) const {
    if (!init.isList()) return isTextLiteral(init) || isConstant(*init.expr());
    for (std::size_t i = 0; i < init.items().size(); ++i) {
        if (!isConstantList(init.items()[i])) return false;
    }
    return true;
}

// The longest text anywhere in a list, or -1.
long long CToS::longestText(CInit &init) const {
    if (isTextLiteral(init)) return static_cast<long long>(textSize(init));
    long long longest = -1;
    if (!init.isList()) return longest;
    for (std::size_t i = 0; i < init.items().size(); ++i) {
        const long long here = longestText(init.items()[i]);
        if (here > longest) longest = here;
    }
    return longest;
}

// How many a list gives an array written with '[]'.
long long CToS::countOf(CInit &init, const std::vector<long long> &extents, bool isChar) const {
    if (isTextLiteral(init)) return static_cast<long long>(textSize(init)) + 1;
    if (!init.isList()) return 1;
    std::vector<CInit> &items = init.items();
    if (isChar && extents.size() == 1 && items.size() == 1 && isTextLiteral(items[0])) return static_cast<long long>(textSize(items[0])) + 1;
    long long each = 1;
    for (std::size_t i = 1; i < extents.size(); ++i) each *= extents[i];
    long long whole = 0;
    long long loose = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].isList() || isTextLiteral(items[i]) || extents.size() == 1) ++whole;
        else ++loose;
    }
    return whole + (loose + each - 1) / each;
}

void CToS::hoistDeclarations(CStmt &node, tree::Block *top) {

    if (CDeclStmt *decl = dynamic_cast<CDeclStmt *>(&node)) {
        tree::Block *saved = block_;
        block_ = top;

        if (decl->decl().storage() == CDeclaration::Storage::Static) {
            // It keeps its value from call to call, which is what a global does.
            tree::Block holder;
            block_ = &holder;
            declareLocal(decl->decl(), Place::Static);
            for (std::size_t i = 0; i < holder.size(); ++i) program_->addGlobal(std::move(holder[i]));
        } else {
            declareLocal(decl->decl(), Place::Top);
        }
        block_ = saved;
        return;
    }
    if (CCompound *compound = dynamic_cast<CCompound *>(&node)) {
        std::vector<CStmtPtr> &body = compound->body();
        ++blockDepth_;
        for (std::size_t i = 0; i < body.size(); ++i) {
            hoistDeclarations(*body[i], top);
        }
        --blockDepth_;
        return;
    }
    if (CIf *branch = dynamic_cast<CIf *>(&node)) {
        hoistDeclarations(branch->thenArm(), top);
        if (branch->elseArm() != nullptr) hoistDeclarations(*branch->elseArm(), top);
        return;
    }
    if (CWhile *loop = dynamic_cast<CWhile *>(&node)) {
        hoistDeclarations(loop->body(), top);
        return;
    }
    if (CDoWhile *loop = dynamic_cast<CDoWhile *>(&node)) {
        hoistDeclarations(loop->body(), top);
        return;
    }
    if (CFor *loop = dynamic_cast<CFor *>(&node)) {
        if (loop->init() != nullptr) hoistDeclarations(*loop->init(), top);
        hoistDeclarations(loop->body(), top);
        return;
    }
    if (CSwitch *sw = dynamic_cast<CSwitch *>(&node)) {

        char temp[24];
        std::snprintf(temp, sizeof temp, "sw_%d", ++tempCount_);
        SwitchTemps names;
        names.selector = rename(temp);
        top->push_back(tree::StmtPtr(new tree::Declare(
            tree::Type::intType(), names.selector, nullptr,
            lineOf(sw->offset()))));
        if (switchFallsThrough(*sw)) {
            std::snprintf(temp, sizeof temp, "sw_%d_entry", tempCount_);
            names.entry = rename(temp);
            std::snprintf(temp, sizeof temp, "sw_%d_done", tempCount_);
            names.done = rename(temp);
            top->push_back(tree::StmtPtr(new tree::Declare(
                tree::Type::intType(), names.entry, nullptr,
                lineOf(sw->offset()))));
            top->push_back(tree::StmtPtr(new tree::Declare(
                tree::Type::intType(), names.done, nullptr,
                lineOf(sw->offset()))));
        }
        switchTemps_[sw->offset()] = names;
        hoistDeclarations(sw->body(), top);
        return;
    }
    if (CCase *label = dynamic_cast<CCase *>(&node)) {
        hoistDeclarations(label->body(), top);
        return;
    }
    if (CLabel *label = dynamic_cast<CLabel *>(&node)) {
        hoistDeclarations(label->body(), top);
        return;
    }
}

void CToS::convertFunction(CFunctionDef &fn) {
    const CType &type = fn.type();
    currentIsMain_ = fn.name() == "main";
    currentReturnsChar_ = false;

    const Info *registered = lookup(fn.name());
    tree::Prototype proto(
        registered != nullptr ? registered->sName
                              : (currentIsMain_ ? std::string("main")
                                                : rename(fn.name(), false)),
        lineOf(fn.offset()));

    const CType *returns = type.base();
    if (returns != nullptr && returns->kind() != CType::Kind::Void &&
        !currentIsMain_) {
        bool lossy = false;
        const tree::Type *scalar = scalarS(*returns, &lossy);
        if (scalar == nullptr || lossy) {
            markBeyond(fn.offset(),
                       "the whole function '" + fn.name() + "' - it returns " +
                       returns->describe());

            return;
        }
        proto.outputs.push_back(scalar);
        currentReturnsChar_ = scalar->kind() == tree::Type::Kind::Char;
    }

    scopes_.push_back(std::map<std::string, Info>());

    // **Local names are minted per function, not per file**, and the file scope this set holds on entry is restored rather than cleared afterwards (CLAUDE.md, "Local names are per function").
    const std::set<std::string> fileScopeNames = usedNames_;

    currentFn_ = &fn;

    bool signatureOk = true;
    const std::vector<CType::Param> &params = type.params();
    for (std::size_t i = 0; i < params.size(); ++i) {
        const CType::Param &param = params[i];
        const CType *ptype = param.type.get();

        int rank = 0;
        const CType *walk = ptype;
        while (walk != nullptr && walk->kind() == CType::Kind::Array) {

            ++rank;
            walk = walk->base();
        }
        // A pointer to a text is the text, as long as the function only reads and writes its chars.
        if (isPointerToText(walk) && rank <= 1 && !currentIsMain_) {
            ++rank;
            walk = walk->base();
        }
        if (walk != nullptr && walk->kind() == CType::Kind::Pointer) {
            markBeyond(fn.offset(),
                       "parameter '" + param.name + "' of '" + fn.name() +
                       "' is a pointer");
            signatureOk = false;
            continue;
        }
        bool lossy = false;
        const tree::Type *scalar =
            walk != nullptr ? scalarS(*walk, &lossy) : nullptr;
        if (scalar == nullptr || lossy) {
            markBeyond(fn.offset(),
                       "parameter '" + param.name + "' of '" + fn.name() + "' - " +
                       (ptype != nullptr ? ptype->describe() : std::string("?")));
            signatureOk = false;
            continue;
        }

        Info info;
        info.sName = rename(param.name);
        info.rank = rank;
        info.isChar = scalar->kind() == tree::Type::Kind::Char;
        info.type = scalar;
        scopes_.back()[param.name] = info;

        tree::Param sParam;
        sParam.name = info.sName;
        const tree::Type *full = scalar;
        for (int r = 0; r < rank; ++r) full = tree::Type::arrayOf(full);
        sParam.type = full;
        sParam.byReference = false;
        proto.inputs.push_back(sParam);
    }

    tree::Block body;
    liftTemps_.clear();
    lifted_.clear();
    if (signatureOk) {
        tree::Block *saved = block_;
        block_ = &body;
        hoistDeclarations(fn.body(), &body);
        block_ = saved;
        block(fn.body(), &body);

        for (std::size_t i = liftTemps_.size(); i > 0; --i) {
            body.insert(body.begin(),
                        tree::StmtPtr(new tree::Declare(
                            liftTemps_[i - 1].second, liftTemps_[i - 1].first,
                            nullptr, lineOf(fn.offset()))));
        }
    } else {

    }

    foldOpeningAssignments(body);

    // C lets a function end without its answer where the program never gets there.
    if (signatureOk && !proto.outputs.empty() && !alwaysReturns(body)) {
        std::unique_ptr<tree::Return> last(new tree::Return(lineOf(fn.offset())));
        tree::ExprPtr nothing = sInt(0);
        if (currentReturnsChar_) nothing = charWrap(std::move(nothing));
        last->add(std::move(nothing));
        body.push_back(tree::StmtPtr(last.release()));
    }

    scopes_.pop_back();
    usedNames_ = fileScopeNames;
    usedNames_.insert(lastingNames_.begin(), lastingNames_.end());

    std::unique_ptr<tree::Function> made(
        new tree::Function(std::move(proto), std::move(body)));
    program_->add(std::move(made));
    currentIsMain_ = false;
    currentReturnsChar_ = false;
    currentFn_ = nullptr;
}

// ---- folding an opening assignment back into its declaration ---------------
// C says `double r = 0.0;` and Shalimar can say `real r : 0.0`, but the converter said `real r` and then `r : 0.0`, because declarations are HOISTED to the top of the function and an initialiser usually cannot follow.
// So the fold is only safe for an assignment that already runs exactly once, unconditionally, at function entry: one of the leading statements of the body, before anything branches or repeats.
// Three conditions, and the third - the order among the folds - is the one that is easy to miss (CLAUDE.md, "Folding an opening assignment").

// Does this expression read any of `pending`? Used to refuse folding an
// initialiser that would then run BEFORE the thing it reads was given a value.
static bool readsAnyOf(tree::Expr &e, const std::set<std::string> &pending) {
    if (pending.empty()) return false;
    if (tree::Var *v = dynamic_cast<tree::Var *>(&e))
        return pending.count(v->name()) != 0;
    if (tree::Binary *b = dynamic_cast<tree::Binary *>(&e))
        return readsAnyOf(b->lhs(), pending) || readsAnyOf(b->rhs(), pending);
    if (tree::Convert *c = dynamic_cast<tree::Convert *>(&e))
        return readsAnyOf(c->expr(), pending);
    if (tree::Index *ix = dynamic_cast<tree::Index *>(&e))
        return readsAnyOf(ix->base(), pending) || readsAnyOf(ix->index(), pending);
    if (tree::Call *call = dynamic_cast<tree::Call *>(&e)) {
        std::vector<tree::ExprPtr> &args = call->arguments();
        for (std::size_t i = 0; i < args.size(); ++i)
            if (readsAnyOf(*args[i], pending)) return true;
        return false;
    }
    if (tree::ArrayLit *lit = dynamic_cast<tree::ArrayLit *>(&e)) {
        std::vector<tree::ExprPtr> &els = lit->elements();
        for (std::size_t i = 0; i < els.size(); ++i)
            if (readsAnyOf(*els[i], pending)) return true;
        return false;
    }
    if (tree::Dim *d = dynamic_cast<tree::Dim *>(&e)) {
        bool hit = readsAnyOf(*d->base(), pending);
        if (!hit && d->axis() != nullptr) hit = readsAnyOf(*d->axis(), pending);
        return hit;
    }
    // Literals and Blank read nothing. Anything unrecognised is treated as if
    // it might read anything, which refuses the fold rather than risking it.
    if (dynamic_cast<tree::IntLit *>(&e) != nullptr) return false;
    if (dynamic_cast<tree::RealLit *>(&e) != nullptr) return false;
    if (dynamic_cast<tree::StrLit *>(&e) != nullptr) return false;
    if (dynamic_cast<tree::Blank *>(&e) != nullptr) return false;
    return true;
}

void CToS::foldOpeningAssignments(tree::Block &body) {
    // The leading declarations. hoistDeclarations put them here and the lift
    // temporaries were pushed in front of them, so the run starts at 0.
    std::size_t firstStatement = 0;
    while (firstStatement < body.size() &&
           dynamic_cast<tree::Declare *>(body[firstStatement].get()) != nullptr) {
        ++firstStatement;
    }

    // Every local declared here and not yet given a value. An initialiser that
    // reads one of these cannot be folded, because folding moves it above the
    // statement that would have set it.
    std::set<std::string> pending;
    for (std::size_t i = 0; i < firstStatement; ++i) {
        tree::Declare *d = static_cast<tree::Declare *>(body[i].get());
        if (d->initial() == nullptr) pending.insert(d->name());
    }

    // **Folds must keep their order among themselves.** Two initialisers that both move end up in DECLARATION order, so folding `b : f()` and then `a : g()` would run g() before f() when the program ran f() first.
    // Only ever folding into a later declaration than the last one folded keeps the two orders the same; a declaration with no initialiser does nothing at all.
    std::size_t lastFolded = 0;
    bool haveFolded = false;

    std::size_t at = firstStatement;
    while (at < body.size()) {
        tree::Assign *assign = dynamic_cast<tree::Assign *>(body[at].get());
        if (assign == nullptr) break;
        tree::Var *target = dynamic_cast<tree::Var *>(assign->target().get());
        if (target == nullptr) break;

        // Which declaration does it name?
        std::size_t k = firstStatement;
        for (std::size_t i = 0; i < firstStatement; ++i) {
            tree::Declare *d = static_cast<tree::Declare *>(body[i].get());
            if (d->name() == target->name()) { k = i; break; }
        }
        if (k == firstStatement) break;

        tree::Declare *decl = static_cast<tree::Declare *>(body[k].get());

        // Already initialised, an array, out of order, or reading something not
        // set yet - leave this one and everything after it alone.
        if (decl->initial() != nullptr) break;
        if (!decl->extents().empty()) break;
        if (haveFolded && k <= lastFolded) break;
        if (readsAnyOf(*assign->expr(), pending)) break;

        decl->initial() = std::move(assign->expr());
        pending.erase(decl->name());
        body.erase(body.begin() + static_cast<std::ptrdiff_t>(at));
        lastFolded = k;
        haveFolded = true;
    }
}

std::unique_ptr<tree::Program> CToS::convert(CProgram &program) {
    program_.reset(new tree::Program());
    scopes_.clear();
    scopes_.push_back(std::map<std::string, Info>());

    std::vector<std::unique_ptr<CFunctionDef>> &functions = program.functions();

    // Before a single name is decided. See BorrowScan.
    willBorrow_.clear();
    {
        BorrowScan scan;
        for (std::size_t i = 0; i < functions.size(); ++i) {
            scan.scanMain(functions[i]->name() == "main");
            scan.run(functions[i]->body());
        }
        willBorrow_ = scan.names();
    }

    for (std::size_t i = 0; i < functions.size(); ++i) {
        const CType &type = functions[i]->type();
        Signature &signature = signatures_[functions[i]->name()];
        signature.returnsChar = type.base() != nullptr && type.base()->kind() == CType::Kind::Char;
        for (std::size_t k = 0; k < type.params().size(); ++k) {
            const CType *each = type.params()[k].type.get();
            signature.takesChar.push_back(each != nullptr && each->kind() == CType::Kind::Char);
        }
        knownFunctions_.insert(functions[i]->name());
        Info info;
        info.sName = functions[i]->name() == "main"
                         ? "main" : rename(functions[i]->name(), false);
        scopes_.back()[functions[i]->name()] = info;
        usedNames_.insert(info.sName);
    }

    const std::vector<CProgram::Entry> &order = program.order();
    for (std::size_t i = 0; i < order.size(); ++i) {
        const CProgram::Entry &entry = order[i];
        if (entry.isFunction) {
            convertFunction(*functions[entry.index]);
        } else {
            CDeclaration &decl = *program.declarations()[entry.index];
            convertTopDeclaration(decl);
        }
    }

    return std::move(program_);
}

void CToS::convertTopDeclaration(CDeclaration &decl) {

    if (decl.storage() == CDeclaration::Storage::Typedef) {
        markBeyond(declOffset(decl), "a typedef - no typedef support");
        return;
    }
    if (decl.bareType() != nullptr && decl.bareType()->kind() != CType::Kind::Enum) {
        markBeyond(declOffset(decl),
                   decl.bareType()->describe() + " - " + noSupportFor(decl.bareType()));
        return;
    }
    if (decl.storage() == CDeclaration::Storage::Extern) {
        markBeyond(declOffset(decl),
                   "an extern declaration - a Shalimar program is whole");
        return;
    }

    std::vector<CDeclaration::Declarator> &declarators = decl.declarators();
    bool anyPrototypes = false;
    for (std::size_t i = 0; i < declarators.size(); ++i) {
        if (declarators[i].type != nullptr &&
            declarators[i].type->kind() == CType::Kind::Function) {
            anyPrototypes = true;
        }
    }
    if (anyPrototypes) return;

    tree::Block holder;
    tree::Block *saved = block_;
    block_ = &holder;
    declareLocal(decl, Place::File);
    block_ = saved;
    for (std::size_t i = 0; i < holder.size(); ++i) {

        program_->addGlobal(std::move(holder[i]));
    }
}

std::size_t CToS::declOffset(CDeclaration &decl) const {
    if (!decl.declarators().empty()) return decl.declarators()[0].offset;
    return decl.offset();
}

}
