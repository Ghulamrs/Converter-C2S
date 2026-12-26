// Parser.cpp - 2026-12-23 - G. R. Akhtar
// Recursive descent from tokens to the syntax tree. The first error ends the
// parse: one message, and no tree.
// ISO C++14.
#include "Parser.h"
#include "Text.h"

#include <algorithm>

namespace shalimar {

namespace {

// Every phase after this one goes down the tree by recursion, so how deep it may be is settled here.
const int kMostNested = 256;
const int kDeepestTree = 2000;

}

Parser::Parser(const std::vector<Token>& tokens, Diagnostics& diagnostics, Arena& arena)
    : tokens_(tokens), diag_(diagnostics), arena_(arena) {}

// ---- tokens ----

const Token& Parser::peek(Pos ahead) const {
    static const Token endOfInput;
    return at_ + ahead < tokens_.size() ? tokens_[at_ + ahead] : endOfInput;
}

bool Parser::atOperator(const char* spelling) const {
    return at(Token::Operator) && peek().text == spelling;
}

const Token& Parser::advance() {
    const Token& t = peek();
    if (at_ < tokens_.size()) ++at_;
    return t;
}

bool Parser::match(Token::Kind kind) {
    if (!at(kind)) return false;
    advance();
    return true;
}

bool Parser::startsLine(Pos at) const {
    if (at == 0) return true;
    if (at >= tokens_.size()) return false;
    return tokens_[at].line != tokens_[at - 1].line;
}

// ---- errors ----

std::string Parser::unexpected() const {
    if (at(Token::EndOfInput)) return "Program ends unfinished";
    if (atOperator("=")) return "Unexpected '=' use ':'";
    if (atOldConstant()) return "A constant is written with '::' - like int N :: 5";
    return "Unexpected '" + peek().spelling() + "'";
}

void Parser::fail(const std::string& text) {
    if (at(Token::EndOfInput)) fail(0, text);
    else fail(peek().line, peek().col, text);
}

void Parser::fail(int line, const std::string& text) {
    if (line <= 0) line = tokens_.empty() ? 1 : tokens_.back().line;
    fail(line, 0, text);
}

void Parser::fail(int line, int col, const std::string& text) {
    if (failed_) return;
    diag_.error(line, col, text);
    failed_ = true;
}

bool Parser::expect(Token::Kind kind) {
    if (match(kind)) return true;
    fail(unexpected());
    return false;
}

bool Parser::expectClose(Token::Kind kind, const Token& open) {
    if (match(kind)) return true;
    const std::string closing = kind == Token::BracketClose ? "]" : ")";
    const std::string opening = kind == Token::BracketClose ? "[" : "(";
    const std::string where = diag_.place(open.line) + ":" + decimal(open.col);
    if (at_ > 0 && (at(Token::EndOfInput) || startsLine(at_))) {
        const Token& before = tokens_[at_ - 1];
        const int width = static_cast<int>(before.spelling().size());
        fail(before.line, before.col + (width > 0 ? width : 1),
             "missing '" + closing + "' to close the '" + opening + "' at " + where);
    } else {
        fail("expected '" + closing + "' to close the '" + opening + "' at " + where +
             ", found '" + peek().spelling() + "'");
    }
    return false;
}

bool Parser::nests() {
    if (++nesting_ <= kMostNested) return true;
    fail("Nested more than " + decimal(kMostNested) + " deep");
    return false;
}

// ---- the file ----

bool Parser::parse(Program& program) {
    while (at_ < tokens_.size() && !failed_) {
        if (at(Token::Fun)) {
            Function* function = parseFunction();
            if (failed_) break;
            program.order.emplace_back(true, program.functions.size());
            program.functions.push_back(function);
        } else if (at(Token::Uses)) {
            parseUses(program);
        } else if (atDeclaration()) {
            Stmt* global = parseDeclaration();
            if (failed_) break;
            program.order.emplace_back(false, program.globals.size());
            program.globals.push_back(global);
        } else {
            fail(atOldConstant() ? unexpected() : "'" + peek().spelling() + "' must be inside a function");
        }
    }
    return !failed_;
}

bool Parser::parseUses(Program& program) {
    const int line = advance().line;
    if (atOperator("<")) {
        Prototype proto;
        proto.line = line;
        proto.isForeign = true;
        proto.language = Prototype::C90;
        if (!parsePrototype(proto)) return false;
        program.foreign.push_back(proto);
        return true;
    }
    if (!at(Token::Identifier)) {
        fail(line, "'uses' needs a library function's name, or a declaration");
        return false;
    }
    for (;;) {
        program.borrowed.emplace_back(peek().text, peek().line);
        advance();
        if (!at(Token::Comma)) return true;
        const int comma = advance().line;
        if (!at(Token::Identifier)) {
            fail(comma, "a library function's name must follow the comma");
            return false;
        }
    }
}

// stats::spread, or ::multiply. '::' says that the function is C++; the last part is what the program calls.
bool Parser::parseForeignName(Prototype& proto) {
    if (match(Token::Define)) proto.language = Prototype::Cpp11;
    for (;;) {
        if (!at(Token::Identifier)) { fail(unexpected()); return false; }
        proto.name = advance().text;
        proto.foreignName += proto.name;
        if (!match(Token::Define)) return true;
        proto.language = Prototype::Cpp11;
        proto.foreignName += "::";
    }
}

const Type* Parser::scalarType() {
    if (match(Token::Int))  return Type::intType();
    if (match(Token::Real)) return Type::realType();
    if (match(Token::Char)) return Type::charType();
    fail(unexpected());
    return nullptr;
}

// <int, real> = name(a: int, &b: real, v[]: real)
bool Parser::parsePrototype(Prototype& proto) {
    if (!atOperator("<")) { fail(unexpected()); return false; }
    advance();
    while (!atOperator(">") && !atOperator(">=")) {
        const Type* type = scalarType();
        if (!type) return false;
        proto.outputs.push_back(type);
        if (!match(Token::Comma)) break;
    }
    if (atOperator(">=")) {
        advance();
    } else {
        if (!atOperator(">")) { fail(unexpected()); return false; }
        advance();
        if (!atOperator("=")) { fail(unexpected()); return false; }
        advance();
    }

    if (proto.isForeign) {
        if (!parseForeignName(proto)) return false;
    } else {
        if (!at(Token::Identifier)) { fail(unexpected()); return false; }
        proto.name = advance().text;
    }

    const Token open = peek();
    if (!expect(Token::ParensOpen)) return false;
    while (!at(Token::ParensClose)) {
        Param parameter;
        if (atOperator("&")) { advance(); parameter.byReference = true; }
        if (!at(Token::Identifier)) { fail(unexpected()); return false; }
        parameter.name = advance().text;

        int rank = 0;
        while (match(Token::BracketOpen)) {
            parameter.counts.emplace_back();
            if (proto.isForeign && at(Token::Identifier)) parameter.counts.back() = advance().text;
            if (!expect(Token::BracketClose)) return false;
            ++rank;
        }
        if (!expect(Token::Assign)) return false;
        parameter.type = scalarType();
        if (!parameter.type) return false;
        for (int i = 0; i < rank; ++i) parameter.type = Type::arrayOf(parameter.type);
        if (rank > 0) parameter.byReference = false;

        proto.inputs.push_back(parameter);
        if (!match(Token::Comma)) break;
    }
    return expectClose(Token::ParensClose, open);
}

Function* Parser::parseFunction() {
    Function* function = arena_.function();
    function->proto.line = advance().line;
    if (!parsePrototype(function->proto)) return function;
    function->body = parseBlock();
    function->end = tokens_[at_ - 1].line;
    return function;
}

Block Parser::parseBlock() {
    Block body;
    if (!match(Token::BraceOpen)) { fail("Missing '{' to start block"); return body; }
    if (!nests()) return body;
    while (at_ < tokens_.size() && !at(Token::BraceClose)) {
        Stmt* statement = parseStatement();
        if (failed_) return body;
        body.push_back(statement);
    }
    --nesting_;
    if (!match(Token::BraceClose)) fail("Missing '}' to close block");
    return body;
}

Block Parser::parseLoopBody() {
    ++loopDepth_;
    Block body = parseBlock();
    --loopDepth_;
    return body;
}

// ---- statements ----

bool Parser::assigns(const Token& token) {
    return token.kind == Token::Assign || token.kind == Token::PlusAssign || token.kind == Token::MinusAssign;
}

// '=' compares; where a statement begins it is the usual slip for ':' and is reported as that.
bool Parser::assignsOrEquals(const Token& token) {
    return assigns(token) || (token.kind == Token::Operator && token.text == "=");
}

bool Parser::atDeclaration() const {
    if (!at(Token::Int) && !at(Token::Real) && !at(Token::Char)) return false;
    return peek(1).kind != Token::ParensOpen;
}

// const int N : 5, as a constant was once written.
bool Parser::atOldConstant() const {
    const Token::Kind next = peek(1).kind;
    return at(Token::Identifier) && peek().text == "const" &&
           (next == Token::Int || next == Token::Real || next == Token::Char);
}

bool Parser::atQualifiedCall() const {
    return at(Token::Identifier) && peek().text == "c" && peek(1).kind == Token::Dot &&
           peek(2).kind == Token::Identifier && peek(2).text != "dim" && peek(3).kind == Token::ParensOpen;
}

// The token after every [ ... ] group that starts at 'at'.
Parser::Pos Parser::afterIndexes(Pos at) const {
    while (at < tokens_.size() && tokens_[at].kind == Token::BracketOpen) {
        int depth = 0;
        while (at < tokens_.size()) {
            const Token::Kind kind = tokens_[at++].kind;
            if (kind == Token::BracketOpen) ++depth;
            else if (kind == Token::BracketClose && --depth == 0) break;
        }
    }
    return at;
}

bool Parser::atAssignment() const {
    if (!at(Token::Identifier)) return false;
    if (assignsOrEquals(peek(1))) return true;
    const Pos after = afterIndexes(at_ + 1);
    return after > at_ + 1 && after < tokens_.size() && assignsOrEquals(tokens_[after]);
}

// <a, b> : call(...)
bool Parser::atMultiAssign(Pos start) const {
    Pos i = start + 1;
    for (;;) {
        if (i >= tokens_.size() || tokens_[i].kind != Token::Identifier) return false;
        ++i;
        if (i >= tokens_.size() || tokens_[i].kind != Token::Comma) break;
        ++i;
    }
    if (i >= tokens_.size() || tokens_[i].kind != Token::Operator || tokens_[i].text != ">") return false;
    ++i;
    return i < tokens_.size() && tokens_[i].kind == Token::Assign;
}

bool Parser::startsTerm() const {
    switch (peek().kind) {
    case Token::IntLiteral:
    case Token::RealLiteral:
    case Token::StringLiteral:
    case Token::CharLiteral:
    case Token::Identifier:
    case Token::ParensOpen:
        return true;
    case Token::Operator:
        return peek().text == "-";
    case Token::Int:
    case Token::Real:
    case Token::Char:
        return peek(1).kind == Token::ParensOpen;
    default:
        return false;
    }
}

// A name followed by an assignment begins the next statement on the same line.
bool Parser::startsStatement(Pos at) const {
    return at + 1 < tokens_.size() && tokens_[at].kind == Token::Identifier && assigns(tokens_[at + 1]);
}

Stmt* Parser::parseStatement() {
    if (at(Token::PrintLine) || at(Token::PrintInline)) return parsePrint();
    if (atDeclaration()) return parseDeclaration();
    if (at(Token::If))    return parseIf();
    if (at(Token::While)) return parseWhile();
    if (at(Token::For))   return parseFor();
    if (at(Token::Break) || at(Token::Continue)) return parseJump();
    if (at(Token::Return)) return parseReturn();
    if (atOperator("<") && atMultiAssign(at_)) return parseMultiAssign();
    if (atQualifiedCall()) return parseCall();
    if (atAssignment()) return parseAssignment();
    if (at(Token::Identifier) && peek(1).kind == Token::ParensOpen) return parseCall();
    fail(unexpected());
    return nullptr;
}

Stmt* Parser::parseJump() {
    const bool isBreak = at(Token::Break);
    const int line = advance().line;
    if (loopDepth_ == 0) {
        fail(line, std::string("'") + (isBreak ? "break" : "continue") + "' outside a loop");
        return nullptr;
    }
    return arena_.stmt(isBreak ? Stmt::Break : Stmt::Continue, line);
}

Stmt* Parser::parseCall() {
    Stmt* node = arena_.stmt(Stmt::Call, peek().line);
    node->value = parsePrimary();
    return node;
}

Stmt* Parser::parseDeclaration() {
    Stmt* node = arena_.stmt(Stmt::Declare, peek().line);
    node->type = scalarType();
    if (!node->type) return nullptr;
    if (!at(Token::Identifier)) { fail(unexpected()); return nullptr; }
    node->name = advance().text;

    while (match(Token::BracketOpen)) {
        node->items.push_back(at(Token::BracketClose) ? arena_.expr(Expr::Blank, peek().line) : parseExpression());
        if (failed_ || !expect(Token::BracketClose)) return nullptr;
    }
    node->isConst = match(Token::Define);
    if (node->isConst || match(Token::Assign)) node->value = parseInitializer();
    return node;
}

Stmt* Parser::parseAssignment() {
    const int line = peek().line;
    Expr* target = arena_.expr(Expr::Var, line);
    target->text = advance().text;
    target = parseIndexes(target);
    if (failed_) return nullptr;
    if (atOperator("=")) { fail(unexpected()); return nullptr; }

    const Token::Kind how = advance().kind;
    Stmt* node = arena_.stmt(how == Token::PlusAssign || how == Token::MinusAssign ? Stmt::CompoundAssign : Stmt::Assign, line);
    node->isAdd = how == Token::PlusAssign;
    node->target = target;
    node->value = parseInitializer();
    return node;
}

Stmt* Parser::parseMultiAssign() {
    Stmt* node = arena_.stmt(Stmt::MultiAssign, advance().line);
    do node->names.push_back(advance().text); while (match(Token::Comma));
    advance();
    advance();
    if (!atQualifiedCall() && (!at(Token::Identifier) || peek(1).kind != Token::ParensOpen)) {
        fail(unexpected());
        return nullptr;
    }
    node->value = parsePrimary();
    return node;
}

Stmt* Parser::parseReturn() {
    Stmt* node = arena_.stmt(Stmt::Return, advance().line);
    if (!startsTerm() || startsLine(at_) || startsStatement(at_)) return node;

    if (at(Token::ParensOpen) && groupHasComma(at_)) {
        const Token open = advance();
        do {
            node->items.push_back(parseExpression());
            if (failed_) return nullptr;
        } while (match(Token::Comma));
        expectClose(Token::ParensClose, open);
        return node;
    }
    node->items.push_back(parseExpression());
    return node;
}

// Whether the ( ... ) group at 'start' holds a comma of its own: return (a, b).
bool Parser::groupHasComma(Pos start) const {
    int depth = 0;
    for (Pos i = start; i < tokens_.size(); ++i) {
        switch (tokens_[i].kind) {
        case Token::ParensOpen:
        case Token::BracketOpen:
            ++depth;
            break;
        case Token::ParensClose:
        case Token::BracketClose:
            if (--depth == 0) return false;
            break;
        case Token::Comma:
            if (depth == 1) return true;
            break;
        default:
            break;
        }
    }
    return false;
}

Stmt* Parser::parsePrint() {
    const bool newline = at(Token::PrintLine);
    if (!startsLine(at_)) {
        fail(std::string(newline ? "'?'" : "'?\?'") + " must start its line");
        return nullptr;
    }
    Stmt* node = arena_.stmt(Stmt::Print, advance().line);
    node->newline = newline;

    while (startsTerm() && !startsLine(at_) && !startsStatement(at_)) {
        Expr* item;
        if (at(Token::Identifier) && peek().text == "prec" && peek(1).kind == Token::ParensOpen) {
            item = arena_.expr(Expr::Precision, advance().line);
            advance();
            item->left = parseExpression();
            if (failed_ || !expect(Token::ParensClose)) return nullptr;
        } else {
            item = parseExpression();
            if (failed_) return nullptr;
        }
        node->items.push_back(item);
    }
    return node;
}

Stmt* Parser::parseIf() {
    Stmt* node = arena_.stmt(Stmt::If, advance().line);
    for (;;) {
        Branch branch;
        branch.line = peek().line;
        branch.condition = parseExpression();
        if (failed_) return nullptr;
        branch.body = parseBlock();
        if (failed_) return nullptr;
        node->branches.push_back(branch);

        if (!at(Token::Else)) return node;
        advance();
        if (!match(Token::If)) break;
    }
    node->hasElse = true;
    node->body = parseBlock();
    return node;
}

Stmt* Parser::parseWhile() {
    Stmt* node = arena_.stmt(Stmt::While, advance().line);
    node->value = parseExpression();
    if (failed_) return nullptr;
    node->body = parseLoopBody();
    return node;
}

// for i < n          for i : first to last          either with: step s
Stmt* Parser::parseFor() {
    Stmt* node = arena_.stmt(Stmt::For, advance().line);
    if (!at(Token::Identifier)) { fail(unexpected()); return nullptr; }
    node->name = advance().text;

    if (atOperator("<")) {
        advance();
        Expr* count = parseExpression();
        if (failed_) return nullptr;
        node->start = intLiteral(0, node->line);
        node->end = binary(Expr::Subtract, count, intLiteral(1, node->line));
    } else {
        if (!expect(Token::Assign)) return nullptr;
        node->start = parseExpression();
        if (failed_ || !expect(Token::To)) return nullptr;
        node->end = parseExpression();
        if (failed_) return nullptr;
    }
    if (match(Token::Step)) {
        node->step = parseExpression();
        if (failed_) return nullptr;
    }
    node->body = parseLoopBody();
    return node;
}

// ---- expressions ----

// A node with all its parts in place.
Expr* Parser::whole(Expr* node) {
    int below = 0;
    for (const Expr* part : node->items) below = std::max(below, part->depth);
    if (node->left) below = std::max(below, node->left->depth);
    if (node->right) below = std::max(below, node->right->depth);
    node->depth = below + 1;
    if (node->depth <= kDeepestTree) return node;
    fail(node->line, "An expression of more than " + decimal(kDeepestTree) + " operations - divide it");
    return nullptr;
}

Expr* Parser::binary(Expr::Op op, Expr* left, Expr* right) {
    Expr* node = arena_.expr(Expr::Binary, left->line);
    node->op = op;
    node->left = left;
    node->right = right;
    return whole(node);
}

Expr* Parser::intLiteral(std::int64_t value, int line) {
    Expr* node = arena_.expr(Expr::IntLit, line);
    node->intValue = value;
    return node;
}

Expr* Parser::parseInitializer() {
    return at(Token::BraceOpen) ? parseArrayLiteral() : parseExpression();
}

// { 1, 2, 3 }     { {1, 2}, {3, 4} }     { 1, , 3 } leaves the middle as it is
Expr* Parser::parseArrayLiteral() {
    if (!nests()) return nullptr;
    Expr* node = arena_.expr(Expr::ArrayLit, advance().line);
    if (match(Token::BraceClose)) { --nesting_; return node; }
    do {
        if (at(Token::Comma) || at(Token::BraceClose)) {
            node->items.push_back(arena_.expr(Expr::Blank, peek().line));
        } else {
            node->items.push_back(parseInitializer());
            if (failed_) return nullptr;
        }
    } while (match(Token::Comma));
    if (!expect(Token::BraceClose)) return nullptr;
    --nesting_;
    return whole(node);
}

namespace {

struct Level {
    const char* spelling;
    Expr::Op    op;
    int         level;
};

// Loosest first: | then & then comparisons then + - then * / %.
const Level kLevels[] = {
    {"|", Expr::Or, 0},
    {"&", Expr::And, 1},
    {"=", Expr::Equal, 2},       {"!=", Expr::NotEqual, 2},  {"<", Expr::Less, 2},
    {">", Expr::Greater, 2},     {"<=", Expr::LessEqual, 2}, {">=", Expr::GreaterEqual, 2},
    {"+", Expr::Add, 3},         {"-", Expr::Subtract, 3},
    {"*", Expr::Multiply, 4},    {"/", Expr::Divide, 4},     {"%", Expr::Modulus, 4}
};
const int kTightest = 4;

}

Expr* Parser::parseExpression() {
    return parseBinary(0);
}

Expr* Parser::parseBinary(int level) {
    if (level > kTightest) return parsePower();
    Expr* left = parseBinary(level + 1);
    while (!failed_ && at(Token::Operator)) {
        const Level* found = nullptr;
        for (const Level& candidate : kLevels)
            if (candidate.level == level && peek().text == candidate.spelling) found = &candidate;
        if (!found) break;
        if (found->op == Expr::Less && atMultiAssign(at_)) break;
        advance();
        Expr* right = parseBinary(level + 1);
        if (failed_) return nullptr;
        left = binary(found->op, left, right);
    }
    return left;
}

Expr* Parser::parsePower() {
    Expr* base = parsePrimary();
    if (failed_ || !atOperator("^")) return base;
    advance();
    if (!nests()) return nullptr;
    Expr* exponent = parsePower();
    --nesting_;
    if (failed_) return nullptr;
    return binary(Expr::Power, base, exponent);
}

Expr* Parser::parsePrimary() {
    if (!nests()) return nullptr;
    Expr* node = parseNested();
    --nesting_;
    return node;
}

Expr* Parser::parseNested() {
    const int line = peek().line;

    if (atOperator("-")) {
        advance();
        Expr* operand = parsePrimary();
        if (failed_) return nullptr;
        if (operand->kind == Expr::IntLit)  { operand->intValue = -operand->intValue;   return operand; }
        if (operand->kind == Expr::RealLit) { operand->realValue = -operand->realValue; return operand; }
        return binary(Expr::Subtract, intLiteral(0, line), operand);
    }
    if (at(Token::IntLiteral)) return intLiteral(advance().intValue, line);
    if (at(Token::RealLiteral)) {
        Expr* node = arena_.expr(Expr::RealLit, line);
        node->realValue = advance().realValue;
        return node;
    }
    if (at(Token::StringLiteral)) {
        Expr* node = arena_.expr(Expr::StrLit, line);
        node->text = advance().text;
        return parsePostfix(node);
    }
    if (at(Token::CharLiteral)) {
        Expr* node = arena_.expr(Expr::Convert, line);
        node->type = Type::charType();
        node->left = intLiteral(advance().intValue, line);
        return node;
    }
    if ((at(Token::Int) || at(Token::Real) || at(Token::Char)) && peek(1).kind == Token::ParensOpen) {
        Expr* node = arena_.expr(Expr::Convert, line);
        node->type = scalarType();
        advance();
        const Token inner = peek();
        node->left = parseExpression();
        if (failed_ || !expectClose(Token::ParensClose, inner)) return nullptr;
        return parsePostfix(whole(node));
    }
    if (at(Token::Identifier)) {
        const bool qualified = atQualifiedCall();
        if (qualified) { advance(); advance(); }
        const std::string name = advance().text;
        if (!at(Token::ParensOpen)) {
            Expr* node = arena_.expr(Expr::Var, line);
            node->text = name;
            return parsePostfix(node);
        }
        const Token open = advance();
        Expr* node = arena_.expr(Expr::Call, line);
        node->text = name;
        node->isQualified = qualified;
        while (!at(Token::ParensClose)) {
            node->items.push_back(parseExpression());
            if (failed_) return nullptr;
            if (!match(Token::Comma)) break;
        }
        if (!expectClose(Token::ParensClose, open)) return nullptr;
        return parsePostfix(whole(node));
    }
    if (at(Token::ParensOpen)) {
        const Token open = advance();
        Expr* inner = parseExpression();
        if (failed_ || !expectClose(Token::ParensClose, open)) return nullptr;
        return parsePostfix(inner);
    }
    fail(unexpected());
    return nullptr;
}

Expr* Parser::parseIndexes(Expr* base) {
    while (!failed_ && match(Token::BracketOpen)) {
        Expr* node = arena_.expr(Expr::Index, base->line);
        node->left = base;
        node->right = parseExpression();
        if (failed_ || !expect(Token::BracketClose)) return nullptr;
        base = whole(node);
    }
    return base;
}

// a[i][j]     a.row     a.col     a.dim(n)
Expr* Parser::parsePostfix(Expr* base) {
    for (;;) {
        base = parseIndexes(base);
        if (failed_) return nullptr;
        if (!match(Token::Dot)) return base;

        if (!at(Token::Identifier)) { fail(unexpected()); return nullptr; }
        const std::string what = advance().text;
        Expr* node = arena_.expr(Expr::Dim, base->line);
        node->text = what;
        node->left = base;
        if (what == "row" || what == "col") {
            node->right = intLiteral(what == "row" ? 0 : 1, base->line);
        } else if (what == "dim") {
            if (!match(Token::ParensOpen)) { fail("'.dim' needs an axis, as .dim(0)"); return nullptr; }
            node->right = parseExpression();
            if (failed_ || !expect(Token::ParensClose)) return nullptr;
        } else {
            fail("No '." + what + "' - use .row, .col or .dim(n)");
            return nullptr;
        }
        if (at(Token::Assign) || at(Token::PlusAssign) || at(Token::MinusAssign)) {
            fail("'." + what + "' is read-only");
            return nullptr;
        }
        base = whole(node);
    }
}

}
