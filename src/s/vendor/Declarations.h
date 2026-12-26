// Declarations.h - 2026-12-25 - G. R. Akhtar
// What the Shalimar side can tell of a function declared with uses <...> = name(...):
// its names, what counts its arrays, and whether one count is true for all rows of a table lent to it.
// ISO C++14.
#pragma once

#include "Ast.h"
#include "Diag.h"

#include <string>
#include <vector>

namespace shalimar {

struct Taken : Param {
    bool isLiteral = false;   // some call gives a text that no variable holds, to be read only
    bool isCount = false;     // the n of v[n]: the bridge gives it, not the program

    explicit Taken(const Param& parameter) : Param(parameter) {}
};

// A declaration, and what the function itself takes: the inputs of a call and their counts.
struct ForeignFunction : Prototype {
    std::vector<Taken> taken;

    explicit ForeignFunction(const Prototype& declared) : Prototype(declared) {}
};

class Declarations {
public:
    explicit Declarations(Diagnostics& diagnostics) : diag_(diagnostics) {}

    // Every declaration, before any call. The counts leave 'inputs': a call does not give them.
    void check(Program& program);

    // A call of 'f' gives a table for 'parameter'.
    void lend(int line, const Prototype& f, const Param& parameter);

    // A call of 'f' gives its input 'which' a text that no variable holds.
    void giveLiteral(const Prototype& f, std::vector<Param>::size_type which);

    // Rows of numbers are always equally long. Rows of text come to differ where a list makes the table,
    // unless each is written out as long as the others, and where readall gives a row its line (line 0).
    void madeFrom(int line, const Expr& list);
    void unevenText(int line);

    // After the whole program: one count for all rows is sound only where none of that happens.
    void checkTables();

    const std::vector<ForeignFunction>& functions() const { return functions_; }

private:
    struct Lent {
        int         line;
        std::string function;
    };

    Diagnostics&      diag_;
    std::vector<Lent> lent_;
    bool              isUneven_ = false;
    int               unevenLine_ = 0;

    std::vector<ForeignFunction> functions_;

    void checkCounts(Prototype& f, std::vector<Taken>& taken);
};

}
