// SemaStmt.cpp - 2026-12-23 - G. R. Akhtar
// Semantic analysis of statements: declarations and the names assignments
// create, what may be assigned to what, returns, and the blocks' scopes.
// ISO C++14.
#include "Sema.h"
#include "Library.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace shalimar {

namespace {

// Numbers in rows have a shape to keep. Texts differ in length, and one row alone may be filled in part.
bool isMatrix(const Type* type) { return type->rank() > 1 && type->scalar() != Type::charType(); }

}

void Sema::check(Stmt& node) {
    line_ = node.line;
    switch (node.kind) {
    case Stmt::Declare:        checkDeclare(node);        break;
    case Stmt::Assign:         checkAssign(node);         break;
    case Stmt::CompoundAssign: checkCompoundAssign(node); break;
    case Stmt::MultiAssign:    checkMultiAssign(node);    break;
    case Stmt::Call:           checkStatementCall(*node.value); break;
    case Stmt::Return:         checkReturn(node);         break;
    case Stmt::Print:
        for (Expr* item : node.items) typeOf(item);
        break;
    case Stmt::If:             checkIf(node);             break;
    case Stmt::While:
        checkCondition(node.value);
        checkBlock(node.body);
        break;
    case Stmt::For:            checkFor(node);            break;
    case Stmt::Break:
    case Stmt::Continue:
        break;
    }
}

// A call that is a statement need not return anything; anywhere else it must.
void Sema::checkStatementCall(Expr& call) {
    if (call.kind == Expr::Call) checkCall(call);
    else typeOf(&call);
}

void Sema::checkBlock(Block& body) {
    scopes_.emplace_back();
    for (Stmt* statement : body) check(*statement);
    scopes_.pop_back();
}

void Sema::checkCondition(Expr* condition) {
    const Type* type = typeOf(condition);
    if (type && type->isArray()) error("Condition cannot be " + type->spelling());
}

// char page[][] : { "...", "..." }   a row for each string, wide enough for the longest and its end
void Sema::sizeFromText(Stmt& node) {
    const bool isTable = node.type == Type::charType() && node.items.size() == 2 && node.value && node.value->kind == Expr::ArrayLit;
    std::int64_t sizes[2] = {0, 1};
    if (isTable) {
        for (const Expr* row : node.value->items) {
            if (row->kind != Expr::StrLit) { sizes[0] = 0; break; }
            ++sizes[0];
            sizes[1] = std::max(sizes[1], static_cast<std::int64_t>(row->text.size()) + 1);
        }
    }
    bool isMissing = false;
    for (std::vector<Expr*>::size_type i = 0; i < node.items.size(); ++i) {
        if (node.items[i]->kind != Expr::Blank) continue;
        isMissing = sizes[0] == 0;
        node.items[i]->kind = Expr::IntLit;
        node.items[i]->intValue = isMissing ? 1 : sizes[i];
    }
    if (isMissing) error("'" + node.name + "': [] needs a size, unless rows of text give it");
}

// int n : 5     real v[3]     char day[7][10]     int MAX :: 3
void Sema::checkDeclare(Stmt& node) {
    const std::string name = "'" + node.name + "'";
    refuseBorrowed(node.name, line_);

    const bool taken = function_ ? local(node.name) != nullptr : globals_.count(node.name) != 0;
    if (taken) error("Variable " + name + " already defined");

    if (node.isConst && !node.items.empty()) error(name + ": a constant is a single value, not an array");

    sizeFromText(node);
    for (std::vector<Expr*>::size_type i = 0; i < node.items.size(); ++i) node.type = Type::arrayOf(node.type);

    std::vector<std::int64_t> extents;
    for (Expr* extent : node.items) {
        const Type* given = typeOf(extent);
        if (given && given != Type::intType()) error(name + ": size must be int, not " + given->spelling());
        double size = 0.0;
        const bool isConstant = constantNumber(*extent, size);
        const bool isTooLarge = isConstant && !(size <= std::numeric_limits<std::int32_t>::max());
        if (isConstant && size < 1) error(name + ": size must be 1 or more, got " + number(size));
        if (isTooLarge) error(name + ": size is past the range of int");
        extents.push_back(size < 1 || isTooLarge ? 0 : static_cast<std::int64_t>(size));
    }

    const bool isRead = isReadAll(node.value);
    if (!isRead && node.value && node.value->kind == Expr::ArrayLit) {
        if (!node.type->isArray()) error(name + " is " + node.type->spelling() + ", which a literal in braces cannot give");
        coerceLiteral(*node.value, node.type);
        if (isMatrix(node.type)) checkShape(*node.value, extents);
    } else if (!isRead && node.value) {
        const Type* given = typeOf(node.value);
        if (given && given->isArray() && given != node.type) error(name + " is " + node.type->spelling());
        coerce(node.value, node.type);
    }

    const bool hidesGlobal = function_ && globals_.count(node.name) != 0;
    Symbol* symbol = declare(node.name, node.type);
    symbol->isConst = node.isConst;
    symbol->extents = extents;
    node.symbol = symbol;
    if (isRead) checkReadAll(node, symbol);
    if (hidesGlobal) warning(name + " hides a global");
}

// name : value creates the name where it is new; a[i] : value never does.
bool Sema::isReadAll(const Expr* value) const {
    if (!value || value->kind != Expr::Call || value->isQualified || value->text != "readall") return false;
    const Function* called = program_->find("readall");
    return called && called->isPrelude;
}

// page : readall(file) is the call readall(file, page).
void Sema::checkReadAll(Stmt& node, const Symbol* table) {
    if (!table || table->type != Type::arrayOf(Type::text())) {
        error("'" + node.value->text + "' fills a table of text - declare one first, like char page[20][80]");
        return;
    }
    if (node.value->items.size() != 1) {
        error("'readall' takes 1, got " + decimal(static_cast<std::int64_t>(node.value->items.size())));
        return;
    }
    Expr* argument = arena_.expr(Expr::Var, node.line);
    argument->text = table->name;
    node.value->items.push_back(argument);
    checkCall(*node.value);
}

void Sema::checkAssign(Stmt& node) {
    if (node.target->kind == Expr::Index) {
        checkElementAssign(node);
        return;
    }
    Expr& target = *node.target;
    const std::string& name = target.text;
    if (refuseNamedConstant(name) || refuseConst(name, "assigned")) return;
    refuseBorrowed(name, line_);

    const Symbol* existing = lookup(name);
    if (isReadAll(node.value)) {
        checkReadAll(node, existing);
        node.kind = Stmt::Call;
        return;
    }
    const bool literal = node.value->kind == Expr::ArrayLit;
    const Type* value = nullptr;
    std::vector<std::int64_t> made;
    if (literal && existing && existing->type->isArray()) {
        value = existing->type;
        coerceLiteral(*node.value, value);
        if (isMatrix(value)) {
            const bool isKnown = !existing->extents.empty();
            checkShape(*node.value, isKnown ? existing->extents : std::vector<std::int64_t>(static_cast<std::vector<std::int64_t>::size_type>(value->rank()), 0));
        }
    } else if (literal) {
        const int before = diag_.errorCount();
        value = literalType(*node.value);
        if (!value) {
            if (diag_.errorCount() == before) error("An all-blank literal cannot create '" + name + "'");
            return;
        }
        coerceLiteral(*node.value, value);
        made = checkShape(*node.value, made);
        foreign_.madeFrom(line_, *node.value);
    } else {
        value = typeOf(node.value);
    }
    if (!value) return;

    if (!existing) {
        if (value->isArray() && !literal && value != Type::text()) {
            error("Declare the array '" + name + "' first");
            return;
        }
        Symbol* created = declare(name, value);
        created->extents = made;
        existing = created;
        node.creates = true;
    }
    target.symbol = existing;
    target.type = existing->type;
    node.symbol = existing;

    if (!existing->type->isArray()) coerce(node.value, existing->type);
    else if (value != existing->type) error("'" + name + "' is " + existing->type->spelling());
}

// An element takes a value of its type; a row takes a whole row of the same shape.
void Sema::checkElementAssign(Stmt& node) {
    const Type* target = typeOf(node.target);
    if (!target) return;
    if (!target->isArray()) {
        if (typeOf(node.value)) coerce(node.value, target);
        return;
    }
    if (target == Type::text() && function_ && function_->isPrelude && function_->isCalled) foreign_.unevenText(0);
    if (node.value->kind == Expr::ArrayLit) {
        coerceLiteral(*node.value, target);
        if (target->scalar() != Type::charType()) checkShape(*node.value, extentsOf(*node.target));
        return;
    }
    const Type* value = typeOf(node.value);
    if (!value) return;
    if (!value->isArray() || value->rank() != target->rank() || value->scalar() != target->scalar())
        error("Cannot use " + value->spelling() + " where " + target->spelling() + " is required");
    else if (target->scalar() != Type::charType())
        checkShape(*node.value, extentsOf(*node.target));
}

void Sema::checkCompoundAssign(Stmt& node) {
    if (node.target->kind == Expr::Var && refuseNamedConstant(node.target->text)) return;
    const Type* target = typeOf(node.target);
    const Type* value = typeOf(node.value);
    if (!target || !value) return;
    if (node.target->kind == Expr::Var && refuseConst(node.target->text, "assigned")) return;

    if (target == Type::text()) {
        if (node.isAdd) coerce(node.value, target);
        else error("'-:' does not apply to strings");
    } else if (target->isArray()) {
        error(std::string("'") + (node.isAdd ? "+:" : "-:") + "' needs a single value");
    } else if (target == Type::charType()) {
        error(std::string("'") + (node.isAdd ? "+:" : "-:") + "' does not apply to char");
    } else if (value != Type::intType() && value != Type::realType()) {
        coerce(node.value, target);
    }
    // A number keeps its own type: n +: x is n : n + x, worked out in the wider of the two.
    double given = 0;
    const bool isWhole = constantNumber(*node.value, given) && given == std::floor(given);
    if (target == Type::intType() && value == Type::realType() && !isWhole)
        warning(std::string("'") + (node.isAdd ? "+:" : "-:") + "' works in real here, and the int keeps only the whole part of the result");
}

// <q, r> : divide(a, b) - each name takes one output, and is created where it is new.
void Sema::checkMultiAssign(Stmt& node) {
    checkStatementCall(*node.value);
    const Expr& call = *node.value;

    std::vector<const Type*> outputs;
    if (call.builtin >= 0) outputs.push_back(call.type);
    else if (call.callee) outputs = call.callee->outputs;
    else return;

    if (node.names.size() != outputs.size()) {
        error("'" + call.text + "' returns " + decimal(static_cast<long>(outputs.size())) + ", not " +
              decimal(static_cast<std::int64_t>(node.names.size())));
        return;
    }
    for (std::vector<std::string>::size_type i = 0; i < node.names.size(); ++i) {
        const std::string& name = node.names[i];
        if (refuseNamedConstant(name) || refuseConst(name, "assigned")) return;
        refuseBorrowed(name, line_);

        const Symbol* target = lookup(name);
        if (!target) {
            target = declare(name, outputs[i]);
        } else if (target->type != outputs[i] && (target->type->isArray() || outputs[i]->isArray())) {
            error("'" + name + "' is " + target->type->spelling() + ", and '" + call.text + "' gives " +
                  outputs[i]->spelling() + " - which do not convert");
            return;
        }
        node.symbols.push_back(target);
    }
}

void Sema::checkReturn(Stmt& node) {
    const Prototype& proto = function_->proto;
    if (node.items.size() != proto.outputs.size())
        error("'" + proto.name + "' returns " + decimal(static_cast<long>(proto.outputs.size())) + " values, not " +
              decimal(static_cast<std::int64_t>(node.items.size())));

    for (std::vector<Expr*>::size_type i = 0; i < node.items.size(); ++i) {
        typeOf(node.items[i]);
        if (i < proto.outputs.size()) coerce(node.items[i], proto.outputs[i]);
    }
}

void Sema::checkIf(Stmt& node) {
    for (Branch& branch : node.branches) {
        line_ = branch.line;
        checkCondition(branch.condition);
        checkBlock(branch.body);
    }
    if (node.hasElse) checkBlock(node.body);
}

// The counter is int unless a bound or the step is real; it lives for the loop only.
void Sema::checkFor(Stmt& node) {
    const Type* counter = common(typeOf(node.start), typeOf(node.end));
    if (node.step) counter = common(counter, typeOf(node.step));
    if (!counter || counter->isArray()) {
        if (counter) error("Loop counter cannot be " + counter->spelling());
        counter = Type::intType();
    }
    coerce(node.start, counter);
    coerce(node.end, counter);
    if (node.step) coerce(node.step, counter);

    warnIfLoopNeverRuns(node);
    refuseNamedConstant(node.name);
    refuseConst(node.name, "used as a loop counter");
    refuseBorrowed(node.name, line_);

    scopes_.emplace_back();
    node.symbol = declare(node.name, counter);
    checkBlock(node.body);
    scopes_.pop_back();
}

void Sema::warnIfLoopNeverRuns(Stmt& node) {
    double start = 0.0;
    double end = 0.0;
    double step = 1.0;
    if (!constantNumber(*node.start, start) || !constantNumber(*node.end, end)) return;
    if (node.step && !constantNumber(*node.step, step)) return;
    if (step == 0 || (step > 0 ? start <= end : start >= end)) return;
    warning("Loop never runs: '" + node.name + "' starts at " + number(start) + " and step " +
                         number(step) + " moves away from " + number(end));
}

bool Sema::alwaysReturns(const Block& body) const {
    for (const Stmt* statement : body) {
        const Stmt& s = *statement;
        if (s.kind == Stmt::Return) return true;
        if (s.kind != Stmt::If || !s.hasElse) continue;

        bool all = alwaysReturns(s.body);
        for (std::vector<Branch>::size_type k = 0; all && k < s.branches.size(); ++k)
            all = alwaysReturns(s.branches[k].body);
        if (all) return true;
    }
    return false;
}

}
