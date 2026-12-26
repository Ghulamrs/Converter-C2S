// Token.h - 2026-12-23 - G. R. Akhtar
// The tokens of Shalimar and the result of reading a source text into them.
// A lexical error stops the reading: one message, with its line and column.
// ISO C++14.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace shalimar {

struct Token {
    enum Kind {
        IntLiteral, RealLiteral, StringLiteral, CharLiteral, Identifier, Operator,
        Assign, Define, PlusAssign, MinusAssign, PrintLine, PrintInline,
        ParensOpen, ParensClose, BraceOpen, BraceClose, BracketOpen, BracketClose, Comma, Dot,
        If, Else, While, For, To, Step, Fun, Return, Uses, Break, Continue,
        Int, Real, Char,
        EndOfInput
    };

    Kind        kind = EndOfInput;
    int         line = 0;
    int         col = 0;
    std::string text;
    std::int64_t intValue = 0;
    double      realValue = 0.0;

    std::string spelling() const;
};

struct LexResult {
    std::vector<Token> tokens;
    bool               failed = false;
    int                errorLine = 0;
    int                errorCol = 0;
    std::string        error;
};

LexResult tokenize(const std::string& source);

}
