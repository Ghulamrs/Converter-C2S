// Parser.h - 2026-12-23 - G. R. Akhtar
// Recursive descent from tokens to the syntax tree. The first error ends the
// parse: one message, and no tree.
// ISO C++14.
#pragma once

#include "Ast.h"
#include "Diag.h"
#include "Token.h"

namespace shalimar {

class Parser {
public:
    Parser(const std::vector<Token>& tokens, Diagnostics& diagnostics, Arena& arena);

    // False when the file does not parse; the reason is in the diagnostics.
    bool parse(Program& program);

private:
    using Pos = std::vector<Token>::size_type;

    const std::vector<Token>& tokens_;
    Diagnostics&              diag_;
    Arena&                    arena_;
    Pos                       at_ = 0;
    bool                      failed_ = false;
    int                       loopDepth_ = 0;
    int                       nesting_ = 0;    // brackets, blocks and signs open around the current token

    const Token& peek(Pos ahead = 0) const;
    bool         at(Token::Kind kind) const { return peek().kind == kind; }
    bool         atOperator(const char* spelling) const;
    const Token& advance();
    bool         match(Token::Kind kind);
    bool         startsLine(Pos at) const;

    std::string unexpected() const;
    void        fail(const std::string& text);
    void        fail(int line, const std::string& text);
    void        fail(int line, int col, const std::string& text);
    bool        expect(Token::Kind kind);
    bool        expectClose(Token::Kind kind, const Token& open);

    bool        atDeclaration() const;
    bool        atOldConstant() const;
    bool        atQualifiedCall() const;
    bool        atAssignment() const;
    bool        atMultiAssign(Pos start) const;
    bool        startsTerm() const;
    bool        startsStatement(Pos at) const;
    bool        groupHasComma(Pos start) const;
    Pos         afterIndexes(Pos at) const;
    static bool assigns(const Token& token);
    static bool assignsOrEquals(const Token& token);

    const Type* scalarType();
    bool        parseUses(Program& program);
    bool        parsePrototype(Prototype& proto);
    bool        parseForeignName(Prototype& proto);
    Function*   parseFunction();
    Block       parseBlock();
    Block       parseLoopBody();

    Stmt* parseStatement();
    Stmt* parseDeclaration();
    Stmt* parseAssignment();
    Stmt* parseMultiAssign();
    Stmt* parseCall();
    Stmt* parseReturn();
    Stmt* parsePrint();
    Stmt* parseIf();
    Stmt* parseWhile();
    Stmt* parseFor();
    Stmt* parseJump();

    Expr* parseInitializer();
    Expr* parseArrayLiteral();
    Expr* parseExpression();
    Expr* parseBinary(int level);
    Expr* parsePower();
    Expr* parsePrimary();
    Expr* parseNested();
    Expr* parsePostfix(Expr* base);
    Expr* parseIndexes(Expr* base);

    bool  nests();
    Expr* whole(Expr* node);
    Expr* binary(Expr::Op op, Expr* left, Expr* right);
    Expr* intLiteral(std::int64_t value, int line);
};

}
