// Ast.cpp - 2026-12-23 - G. R. Akhtar
// The syntax tree's few functions: operator spellings, lookups in a program,
// and the Arena that owns every node.
// ISO C++14.
#include "Ast.h"

namespace shalimar {

const char* Expr::spelling(Op op) {
    static const char* const names[] = {"+", "-", "*", "/", "%", "^", "=", "!=", "<", ">", "<=", ">=", "&", "|"};
    return names[op];
}

bool Expr::yieldsInt(Op op) { return op >= Equal; }

Function* Program::find(const std::string& name) const {
    for (Function* function : functions)
        if (function->proto.name == name) return function;
    return nullptr;
}

const Prototype* Program::foreignNamed(const std::string& name) const {
    for (const Prototype& declared : foreign)
        if (declared.name == name) return &declared;
    return nullptr;
}

int Program::borrowedOn(const std::string& name) const {
    for (const Borrowed& borrow : borrowed)
        if (borrow.name == name) return borrow.line;
    return 0;
}

void collectCalls(const Stmt& statement, std::vector<std::string>& names) {
    collectCalls(statement.target, names);
    collectCalls(statement.value, names);
    collectCalls(statement.start, names);
    collectCalls(statement.end, names);
    collectCalls(statement.step, names);
    for (const Expr* item : statement.items) collectCalls(item, names);
    for (const Branch& branch : statement.branches) {
        collectCalls(branch.condition, names);
        collectCalls(branch.body, names);
    }
    collectCalls(statement.body, names);
}

void collectCalls(const Block& body, std::vector<std::string>& names) {
    for (const Stmt* statement : body) collectCalls(*statement, names);
}

void collectCalls(const Expr* expr, std::vector<std::string>& names) {
    if (!expr) return;
    if (expr->kind == Expr::Call && !expr->isQualified) names.push_back(expr->text);
    collectCalls(expr->left, names);
    collectCalls(expr->right, names);
    for (const Expr* argument : expr->items) collectCalls(argument, names);
}

Expr* Arena::expr(Expr::Kind kind, int line) {
    exprs_.emplace_back(kind, line);
    return &exprs_.back();
}

Stmt* Arena::stmt(Stmt::Kind kind, int line) {
    stmts_.emplace_back(kind, line);
    return &stmts_.back();
}

Symbol* Arena::symbol(const std::string& name, const Type* type) {
    symbols_.emplace_back(name, type);
    return &symbols_.back();
}

Function* Arena::function() {
    functions_.emplace_back();
    return &functions_.back();
}

}
