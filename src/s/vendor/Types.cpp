// Types.cpp - 2026-12-23 - G. R. Akhtar
// Shalimar's types: int, real, char and arrays of them. Each type exists
// once, so two types are the same type exactly when their addresses are.
// ISO C++14.
#include "Types.h"

#include <map>

namespace shalimar {

const Type* Type::intType()  { static const Type t(Int, nullptr);  return &t; }
const Type* Type::realType() { static const Type t(Real, nullptr); return &t; }
const Type* Type::charType() { static const Type t(Char, nullptr); return &t; }

// A map keeps each of its entries where it first put it, so the address of an
// array type stays good for as long as the program runs.
const Type* Type::arrayOf(const Type* element) {
    static std::map<const Type*, Type> made;
    auto found = made.find(element);
    if (found == made.end()) found = made.insert(std::make_pair(element, Type(Array, element))).first;
    return &found->second;
}

std::string Type::spelling() const {
    switch (kind) {
    case Int:   return "int";
    case Real:  return "real";
    case Char:  return "char";
    case Array: return element->spelling() + "[]";
    }
    return "int";
}

}
