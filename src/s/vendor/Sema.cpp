// Sema.cpp - 2026-12-23 - G. R. Akhtar
// Semantic analysis of a whole program: function heads first, then every
// function and global in the order the file has them; and the name tables.
// ISO C++14.
#include "Sema.h"
#include "Library.h"
#include "Text.h"

namespace shalimar {

Sema::Sema(Diagnostics& diagnostics, Arena& arena, const Target& target)
    : diag_(diagnostics), arena_(arena), foreign_(diagnostics), isHosted_(target.isHosted) {}

std::vector<ForeignFunction> Sema::check(Program& program) {
    program_ = &program;
    checkHeads();
    markCalls();

    for (std::vector<Program::Entry>::size_type i = 0; i < program.order.size(); ++i) {
        const Program::Entry& entry = program.order[i];
        if (!entry.isFunction) checkGlobal(*program.globals[entry.index]);
        else if (isHosted_ || !program.functions[entry.index]->isPrelude) checkFunction(*program.functions[entry.index]);
    }
    foreign_.checkTables();
    return foreign_.functions();
}

void Sema::checkHeads() {
    Program& program = *program_;

    for (const Prototype& f : program.foreign) {
        if (f.outputs.size() > 1)
            diag_.error(f.line, "'" + f.name + "' is declared with " + decimal(static_cast<std::int64_t>(f.outputs.size())) +
                                " outputs; a library function may answer at most one");
    }
    foreign_.check(program);
    for (const Borrowed& borrow : program.borrowed) {
        if (findBuiltin(borrow.name) < 0 && !isFiling(borrow.name)) diag_.error(borrow.line, notBorrowable(borrow.name));
    }
    for (const Stmt* declaration : program.globals) {
        const Stmt& global = *declaration;
        if (!laterGlobals_.count(global.name)) laterGlobals_[global.name] = global.line;
    }

    for (std::vector<Function*>::size_type i = 0; i < program.functions.size(); ++i) {
        Function& f = *program.functions[i];
        f.id = static_cast<int>(i);
        const Prototype& proto = f.proto;
        if (proto.name == "main" && !proto.inputs.empty()) diag_.error(proto.line, "main() takes no inputs");

        const Function* first = program.find(proto.name);
        if (first != &f) {
            diag_.error(proto.line, "Function '" + proto.name + "' already defined (line " + diag_.place(first->proto.line) + ")");
            f.isRejected = true;
        } else if (proto.name == "prec") {
            diag_.error(proto.line, "'prec' is reserved for '? prec(n)'");
            f.isRejected = true;
        }
    }

    if (Function* entry = program.find("main")) entry->isCalled = true;
    else diag_.error(0, "No main() function defined");
}

void Sema::markCalls() {
    Program& program = *program_;
    std::vector<std::string> names;
    for (const Function* function : program.functions)
        collectCalls(function->body, names);
    collectCalls(program.globals, names);

    for (const std::string& name : names)
        if (Function* called = program.find(name)) called->isCalled = true;

    for (const Function* function : program.functions) {
        const Function& f = *function;
        if (!f.isCalled && !f.isRejected && !f.isPrelude && !diag_.isIncluded(f.proto.line))
            diag_.warning(f.proto.line, "'" + f.proto.name + "' is never called");
    }
}

void Sema::checkGlobal(Stmt& declaration) {
    function_ = nullptr;
    scopes_.clear();
    check(declaration);
}

void Sema::checkFunction(Function& function) {
    function_ = &function;
    scopes_.assign(1, Names());

    const Prototype& proto = function.proto;
    for (std::vector<Param>::size_type i = 0; i < proto.inputs.size(); ++i) {
        const Param& parameter = proto.inputs[i];
        refuseBorrowed(parameter.name, proto.line);
        Symbol* symbol = arena_.symbol(parameter.name, parameter.type);
        symbol->isReference = parameter.byReference;
        scopes_.back()[parameter.name] = symbol;
        function.params.push_back(symbol);
    }

    for (Stmt* statement : function.body) check(*statement);

    if (!proto.outputs.empty() && !alwaysReturns(function.body))
        diag_.error(proto.line, "'" + proto.name + "' can finish without a return");

    scopes_.clear();
    function_ = nullptr;
}

// The compiler's own functions have no line in the user's files, and nothing there for the user to mend.
void Sema::warning(const std::string& text) {
    if (!function_ || !function_->isPrelude) diag_.warning(line_, text);
}

// ---- names ----

const Symbol* Sema::local(const std::string& name) const {
    for (std::vector<Names>::size_type i = scopes_.size(); i-- > 0;) {
        auto found = scopes_[i].find(name);
        if (found != scopes_[i].end()) return found->second;
    }
    return nullptr;
}

const Symbol* Sema::lookup(const std::string& name) const {
    if (const Symbol* found = local(name)) return found;
    auto found = globals_.find(name);
    return found == globals_.end() ? 0 : found->second;
}

Symbol* Sema::declare(const std::string& name, const Type* type) {
    Symbol* symbol = arena_.symbol(name, type);
    if (function_) {
        scopes_.back()[name] = symbol;
    } else {
        symbol->isGlobal = true;
        symbol->slot = program_->globalCount++;
        globals_[name] = symbol;
        laterGlobals_.erase(name);
    }
    return symbol;
}

void Sema::reportUndefined(const std::string& name) {
    std::map<std::string, int>::const_iterator later = laterGlobals_.find(name);
    if (later != laterGlobals_.end())
        error("'" + name + "' is a global declared later, on line " + diag_.place(later->second));
    else
        error("Undefined variable '" + name + "'");
}

// pi and e may be replaced by a declaration, but not assigned as they stand.
bool Sema::refuseNamedConstant(const std::string& name) {
    if (!isNamedConstant(name) || lookup(name)) return false;
    error("'" + name + "' is a constant - declare it first if you want your own");
    return true;
}

bool Sema::refuseConst(const std::string& name, const char* what) {
    const Symbol* symbol = lookup(name);
    if (!symbol || !symbol->isConst) return false;
    error("'" + name + "' is a constant and cannot be " + what);
    return true;
}

bool Sema::refuseBorrowed(const std::string& name, int line) {
    const int borrowed = program_->borrowedOn(name);
    if (borrowed == 0) return false;
    diag_.error(line, "'" + name + "' is borrowed on line " + diag_.place(borrowed) + " - drop the borrow or use another name");
    return true;
}

// ---- conversions ----

// int and real convert to each other, a char to text; nothing else converts.
void Sema::coerce(Expr*& expr, const Type* to) {
    const Type* from = expr->type;
    if (!to || !from || from == to) return;

    const bool charToText = from == Type::charType() && to == Type::text();
    const bool numeric = (from == Type::intType() || from == Type::realType()) &&
                         (to == Type::intType() || to == Type::realType());
    if (!charToText && !numeric) {
        error("Cannot use " + from->spelling() + " where " + to->spelling() + " is required");
        return;
    }
    Expr* converted = arena_.expr(Expr::Convert, expr->line);
    converted->type = to;
    converted->left = expr;
    expr = converted;
}

const Type* Sema::common(const Type* first, const Type* second) const {
    if (!first || !second) return nullptr;
    if (first == second) return first;
    if (first == Type::intType() && second == Type::realType()) return second;
    return first;
}

bool Sema::constantNumber(const Expr& expr, double& value) const {
    if (expr.kind == Expr::IntLit)  { value = static_cast<double>(expr.intValue); return true; }
    if (expr.kind == Expr::RealLit) { value = expr.realValue; return true; }
    if (expr.kind == Expr::Convert) return constantNumber(*expr.left, value);
    if (expr.kind != Expr::Binary) return false;

    double left = 0.0;
    double right = 0.0;
    if (!constantNumber(*expr.left, left) || !constantNumber(*expr.right, right)) return false;
    switch (expr.op) {
    case Expr::Add:      value = left + right; return true;
    case Expr::Subtract: value = left - right; return true;
    case Expr::Multiply: value = left * right; return true;
    default:             return false;
    }
}

}
