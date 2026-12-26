// Library.cpp - 2026-12-23 - G. R. Akhtar
// The table behind 'uses'. Library.inc holds the C library's rows, converted
// from Compiler-Six's by 'make library'; the rows after it are Shalimar's own.
// ISO C++14.
#include "Library.h"

#include <map>

namespace shalimar {

namespace {

const Builtin kTable[] = {
#include "Library.inc"
    {"open",   1, Builtin::Typed, "shm_file_open",   nullptr, nullptr, "i", "t"},
    {"create", 1, Builtin::Typed, "shm_file_create", nullptr, nullptr, "i", "t"},
    {"read",   1, Builtin::Typed, "shm_file_getch",  nullptr, nullptr, "i", "i"},
    {"write",  2, Builtin::Typed, "shm_file_putch",  nullptr, nullptr, "i", "ii"},
    {"close",  1, Builtin::Typed, "shm_file_close",  nullptr, nullptr, "i", "i"},
    {"max",    2, Builtin::IntOrReal, "shm_fn_max_real", "shm_fn_max_int", nullptr, nullptr, nullptr},
    {"min",    2, Builtin::IntOrReal, "shm_fn_min_real", "shm_fn_min_int", nullptr, nullptr, nullptr},
    {"len",    1, Builtin::Length,    nullptr,                 nullptr,                nullptr, nullptr, nullptr}
};

const int kCount = static_cast<int>(sizeof kTable / sizeof kTable[0]);
const int kLibraryCount = kCount - 3;

struct Unborrowable {
    const char* name;
    const char* why;
};

const Unborrowable kUnborrowable[] = {
    {"getch",  "is now 'read'"},
    {"putch",  "is now 'write'"},
    {"memset", "takes a pointer, which Shalimar has no type for"},
    {"memcpy", "takes a pointer, which Shalimar has no type for"},
    {"strcpy", "writes through a pointer, which Shalimar has no type for"},
    {"strcat", "writes through a pointer, which Shalimar has no type for"},
    {"strchr", "returns a pointer into its argument, which Shalimar has no type for"},
    {"strstr", "returns a pointer into its argument, which Shalimar has no type for"},
    {"malloc", "returns a pointer, which Shalimar has no type for"},
    {"free",   "takes a pointer, which Shalimar has no type for"},
    {"fopen",  "returns a pointer, which Shalimar has no type for"},
    {"qsort",  "takes a function pointer, which Shalimar has no type for"},
    {"printf", "takes a variable number of arguments, which Shalimar has no form for"},
    {"scanf",  "takes a variable number of arguments, which Shalimar has no form for"}
};

const Type* typeOfLetter(char letter) {
    if (letter == 'r') return Type::realType();
    if (letter == 'i') return Type::intType();
    return Type::text();
}

}

int findBuiltin(const std::string& name) {
    for (int i = 0; i < kCount; ++i)
        if (name == kTable[i].name) return i;
    return -1;
}

int findLibrary(const std::string& name) {
    const int which = findBuiltin(name);
    return which < kLibraryCount ? which : -1;
}

bool answersInText(const Builtin& row) {
    for (const char* each : {"getenv", "strerror", "setlocale"})
        if (std::string(row.name) == each) return true;
    return false;
}

bool isFiling(const std::string& name) {
    for (const char* each : {"open", "create", "read", "write", "close", "remove", "rename", "writeall", "readall"})
        if (name == each) return true;
    return false;
}

const Builtin& builtin(int index) { return kTable[index]; }

const Prototype& libraryPrototype(int index) {
    static std::map<int, Prototype> made;
    auto found = made.find(index);
    if (found != made.end()) return found->second;

    const Builtin& row = kTable[index];
    Prototype proto;
    proto.name = row.realSymbol;
    proto.isForeign = true;
    for (const char* letter = row.outputs; *letter; ++letter) proto.outputs.push_back(typeOfLetter(*letter));
    for (const char* letter = row.inputs; *letter; ++letter) {
        Param parameter;
        parameter.type = typeOfLetter(*letter);
        proto.inputs.push_back(parameter);
    }
    return made[index] = proto;
}

std::string notBorrowable(const std::string& name) {
    for (const Unborrowable& refused : kUnborrowable)
        if (name == refused.name) return "'" + name + "' " + refused.why;
    if (findBuiltin(name) >= 0) return "'" + name + "' is Shalimar's own, not the runtime's";
    return "'" + name + "' is not a library function this compiler knows";
}

std::string c6747Symbol(const std::string& cName) {
    for (int i = 0; i < kLibraryCount; ++i)
        if (kTable[i].realSymbol && kTable[i].c6xSymbol && cName == kTable[i].realSymbol) return kTable[i].c6xSymbol;
    return cName;
}

bool isNamedConstant(const std::string& name) { return name == "pi" || name == "e"; }

double namedConstant(const std::string& name) {
    return name == "pi" ? 3.141592653589793 : 2.718281828459045;
}

}
