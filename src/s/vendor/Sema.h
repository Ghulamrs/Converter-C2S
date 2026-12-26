// Sema.h - 2026-12-23 - G. R. Akhtar
// Semantic analysis: resolves every name, gives every expression its type,
// inserts the conversions, and reports what the language refuses.
// ISO C++14.
#pragma once

#include "Ast.h"
#include "Declarations.h"
#include "Diag.h"
#include "Target.h"

#include <map>
#include <string>
#include <vector>

namespace shalimar {

class Sema {
public:
    // On a target that is not hosted, file calls are left out, and calls to the other library functions
    // that its runtime lacks are refused.
    Sema(Diagnostics& diagnostics, Arena& arena, const Target& target);

    // Answers the functions of C and C++ that the program declares, for their bridges.
    std::vector<ForeignFunction> check(Program& program);

private:
    using Names = std::map<std::string, const Symbol *>;

    Diagnostics&       diag_;
    Arena&             arena_;
    Declarations       foreign_;                // the functions of C and C++
    Program*           program_ = nullptr;
    Function*          function_ = nullptr;     // 0 while a global is checked
    std::vector<Names> scopes_;                 // the function's blocks, innermost last
    Names              globals_;
    std::map<std::string, int> laterGlobals_;   // declared further down: name -> line
    int                line_ = 0;               // of the statement being checked
    bool               isHosted_;
    bool               saidNoFiles_ = false;

    // Sema.cpp
    void checkHeads();
    void markCalls();
    void checkFunction(Function& function);
    void checkGlobal(Stmt& declaration);
    void error(const std::string& text) { diag_.error(line_, text); }
    void warning(const std::string& text);

    const Symbol* lookup(const std::string& name) const;
    const Symbol* local(const std::string& name) const;
    Symbol*       declare(const std::string& name, const Type* type);
    void          reportUndefined(const std::string& name);
    bool          refuseNamedConstant(const std::string& name);
    bool          refuseConst(const std::string& name, const char* what);
    bool          refuseBorrowed(const std::string& name, int line);

    void        coerce(Expr*& expr, const Type* to);
    const Type* common(const Type* first, const Type* second) const;
    bool        constantNumber(const Expr& expr, double& value) const;

    // SemaExpr.cpp
    const Type* typeOf(Expr* expr);
    const Type* literalType(Expr& literal);
    void        coerceLiteral(Expr& literal, const Type* type);
    std::vector<std::int64_t> extentsOf(const Expr& array) const;
    std::vector<std::int64_t> shapeOf(Expr& node);
    std::vector<std::int64_t> checkShape(Expr& value, const std::vector<std::int64_t>& extents);
    void        checkVar(Expr& node);
    void        checkIndex(Expr& node);
    void        checkDim(Expr& node);
    void        checkBinary(Expr& node);
    void        checkCall(Expr& node);
    void        checkLibraryCall(Expr& node, int which);
    void        checkArguments(Expr& node, const Prototype& proto);

    // SemaStmt.cpp
    void check(Stmt& statement);
    void checkStatementCall(Expr& call);
    void checkBlock(Block& body);
    void checkCondition(Expr* condition);
    void checkDeclare(Stmt& node);
    void sizeFromText(Stmt& node);
    bool isReadAll(const Expr* value) const;
    void checkReadAll(Stmt& node, const Symbol* table);
    void checkAssign(Stmt& node);
    void checkElementAssign(Stmt& node);
    void checkCompoundAssign(Stmt& node);
    void checkMultiAssign(Stmt& node);
    void checkReturn(Stmt& node);
    void checkIf(Stmt& node);
    void checkFor(Stmt& node);
    void warnIfLoopNeverRuns(Stmt& node);
    bool alwaysReturns(const Block& body) const;
};

}
