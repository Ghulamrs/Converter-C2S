// Library.h - 2026-12-23 - G. R. Akhtar
// What a program may borrow with 'uses': the runtime's C library rows, the
// filing functions, and Shalimar's own max, min and len; and the constants.
// ISO C++14.
#pragma once

#include "Ast.h"

#include <string>

namespace shalimar {

struct Builtin {
    enum Shape { Real, IntOrReal, Length, Typed };

    const char* name;
    int         arity;
    Shape       shape;
    const char* realSymbol;
    const char* intSymbol;
    const char* c6xSymbol;   // 0 where the C6747's runtime has none
    const char* outputs;     // a Typed row: a letter each, r real, i int, t text
    const char* inputs;
};

int              findBuiltin(const std::string& name);
int              findLibrary(const std::string& name);   // the C library's rows only
bool             answersInText(const Builtin& row);      // getenv, strerror, setlocale: into the last argument
bool             isFiling(const std::string& name);      // the functions that need files
const Builtin&   builtin(int index);
const Prototype& libraryPrototype(int index);            // of a Typed row
std::string      notBorrowable(const std::string& name);

// The C6747's runtime spells a few C functions otherwise; this is its name for one.
std::string c6747Symbol(const std::string& cName);

bool   isNamedConstant(const std::string& name);
double namedConstant(const std::string& name);

}
