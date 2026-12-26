// Ast.h - 2026-12-23 - G. R. Akhtar
// The syntax tree of one source file, as written. Semantic analysis fills in
// the types and symbols; every node lives as long as the Arena that made it.
// ISO C++14.
#pragma once

#include "Types.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace shalimar {

struct Prototype;

struct Symbol {
    std::string name;
    const Type* type;
    bool        isGlobal = false;
    int         slot = 0;   // a global's place among the globals
    bool        isReference = false;
    bool        isConst = false;
    std::vector<std::int64_t> extents;   // an array's declared sizes, 0 for one only the running program knows
    Symbol(const std::string& symbolName, const Type* symbolType)
        : name(symbolName), type(symbolType) {}
};

struct Expr {
    enum Kind { IntLit, RealLit, StrLit, Blank, ArrayLit, Var, Index, Dim, Precision, Convert, Binary, Call };
    enum Op { Add, Subtract, Multiply, Divide, Modulus, Power,
              Equal, NotEqual, Less, Greater, LessEqual, GreaterEqual, And, Or };

    Kind               kind;
    int                line;
    const Type*        type = nullptr;    // set by the parser on a Convert, by Sema elsewhere; 0 for no value
    std::int64_t       intValue = 0;
    double             realValue = 0.0;
    int                depth = 1;         // of the tree that it is the root of
    std::string        text;              // a literal's text, a variable's or callee's name, "row" "col" "dim"
    Op                 op = Add;
    Expr*              left = nullptr;    // also: the base of Index and Dim, the operand of Convert and Precision
    Expr*              right = nullptr;   // also: the index of Index, the axis of Dim
    std::vector<Expr*> items;             // the elements of an ArrayLit, the arguments of a Call
    std::vector<std::int64_t> lengths;    // ArrayLit: its size in each dimension, where the array's own is not known here
    bool               isUnproven = false;    // an array whose size is compared with another's as the program runs

    const Symbol*      symbol = nullptr;      // Var: the variable, unless it is one of pi and e
    bool               isNamedConstant = false;
    bool               isQualified = false;   // Call: written c.name(...)
    bool               isOmitted = false;     // Call: a file function where the target has no files; it answers -1
    int                builtin = -1;          // Call: the library row of a Real, IntOrReal or Length function, or -1
    const Prototype*   callee = nullptr;      // Call: any other function

    Expr(Kind nodeKind, int sourceLine)
        : kind(nodeKind), line(sourceLine) {}

    bool isAddressable() const { return (kind == Var && !isNamedConstant) || kind == Index; }

    static const char* spelling(Op op);
    static bool        yieldsInt(Op op);
};

struct Stmt;
using Block = std::vector<Stmt *>;

struct Branch {
    int   line = 0;
    Expr* condition = nullptr;
    Block body;
};

struct Stmt {
    enum Kind { Declare, Assign, CompoundAssign, MultiAssign, Call, Return, Print, If, While, For, Break, Continue };

    Kind                     kind;
    int                      line;
    std::string              name;               // Declare: the variable; For: the counter
    const Type*              type = nullptr;     // Declare: the scalar as written, then the whole type
    bool                     isConst = false;    // Declare
    bool                     isAdd = false;      // CompoundAssign: +: rather than -:
    bool                     newline = false;    // Print: ? rather than ??
    bool                     creates = false;    // Assign: the name is first made here
    Expr*                    target = nullptr;   // Assign, CompoundAssign
    Expr*                    value = nullptr;    // Declare's initial value, the assigned value, the call, While's condition
    Expr*                    start = nullptr;    // For
    Expr*                    end = nullptr;
    Expr*                    step = nullptr;
    std::vector<Expr*>       items;              // Declare's extents, Return's values, Print's items
    std::vector<std::string> names;              // MultiAssign
    std::vector<Branch>      branches;           // If
    bool                     hasElse = false;
    Block                    body;               // While, For, and If's else
    const Symbol*            symbol = nullptr;   // Declare, Assign to a name, For
    std::vector<const Symbol*> symbols;          // MultiAssign

    Stmt(Kind nodeKind, int sourceLine)
        : kind(nodeKind), line(sourceLine) {}
};

struct Param {
    std::string name;
    const Type* type = nullptr;
    bool        byReference = false;
    std::vector<std::string> counts;   // v[n]: real - what counts each dimension, or empty
};

struct Prototype {
    enum Language { None, C90, Cpp11 };

    std::string              name;
    int                      line = 0;
    std::vector<const Type*> outputs;
    std::vector<Param>       inputs;            // what a call gives
    bool                     isForeign = false;
    Language                 language = None;   // None: the runtime's own library
    std::string              foreignName;       // geo::area, which the program calls area

    bool isBridged() const { return language != None; }
};

struct Function {
    Prototype                  proto;
    Block                      body;
    std::vector<const Symbol*> params;   // one for each input, set by Sema
    int                        id = 0;   // its place in the program
    int                        end = 0;  // the line its last brace is on
    bool                       isCalled = false;
    bool                       isRejected = false;
    bool                       isPrelude = false;   // the compiler's own, and for files: left out where there are none
};

struct Borrowed {
    std::string name;
    int         line;
    Borrowed(const std::string& borrowedName, int sourceLine) : name(borrowedName), line(sourceLine) {}
};

struct Program {
    struct Entry {
        bool                   isFunction;
        std::vector<int>::size_type index;
        Entry(bool function, std::vector<int>::size_type position) : isFunction(function), index(position) {}
    };

    std::vector<Function*> functions;
    std::vector<Stmt*>     globals;
    std::vector<Entry>     order;      // functions and globals as the file has them
    std::vector<Borrowed>  borrowed;   // uses sin, cos
    std::vector<Prototype> foreign;    // uses <real> = mean(v[n]: real)
    int                    globalCount = 0;

    Function*        find(const std::string& name) const;
    const Prototype* foreignNamed(const std::string& name) const;
    int              borrowedOn(const std::string& name) const;   // the line, or 0
};

// The names of the functions called, as written; c.name(...) calls are left out.
void collectCalls(const Expr* expr, std::vector<std::string>& names);
void collectCalls(const Stmt& statement, std::vector<std::string>& names);
void collectCalls(const Block& body, std::vector<std::string>& names);

// Holds every node by value. A deque never moves what it holds when more is
// added at its end, so a node's address stays good for the Arena's life.
class Arena {
public:
    Arena() = default;
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    Expr*     expr(Expr::Kind kind, int line);
    Stmt*     stmt(Stmt::Kind kind, int line);
    Symbol*   symbol(const std::string& name, const Type* type);
    Function* function();

private:
    std::deque<Expr>     exprs_;
    std::deque<Stmt>     stmts_;
    std::deque<Symbol>   symbols_;
    std::deque<Function> functions_;
};

}
