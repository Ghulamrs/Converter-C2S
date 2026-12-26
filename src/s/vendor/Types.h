// Types.h - 2026-12-23 - G. R. Akhtar
// Shalimar's types: int, real, char and arrays of them. Each type exists
// once, so two types are the same type exactly when their addresses are.
// ISO C++14.
#pragma once

#include <string>

namespace shalimar {

struct Type {
    enum Kind { Int, Real, Char, Array };

    Kind        kind;
    const Type* element;

    static const Type* intType();
    static const Type* realType();
    static const Type* charType();
    static const Type* arrayOf(const Type* element);
    static const Type* text() { return arrayOf(charType()); }

    bool        isArray() const { return kind == Array; }
    int         rank() const { return isArray() ? 1 + element->rank() : 0; }
    const Type* scalar() const { return isArray() ? element->scalar() : this; }
    std::string spelling() const;

private:
    Type(Kind typeKind, const Type* elementType) : kind(typeKind), element(elementType) {}
};

}
