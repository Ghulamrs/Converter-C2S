// Target.h - 2026-12-26 - G. R. Akhtar
// What the compiler must know of each machine that it writes programs for. A new one is a row in
// Target.cpp, an emitter in backend, and its tools in Toolchain.cpp.
// ISO C++14.
#pragma once

#include <cstdint>
#include <string>

namespace shalimar {

struct Target {
    enum Machine { X64Windows, X64Linux, Arm64Darwin, Tms6747 };

    Machine      machine;
    const char*  name;
    const char*  assembly;   // the endings of the files written
    const char*  object;
    const char*  program;
    const char*  comment;    // begins a line that says nothing to the assembler
    std::int64_t stack;      // the bytes a program is linked with
    bool         isSystem;   // the system's own C and C++ compilers finish its programs, on that system
    bool         isHosted;   // it has files, and the whole of C's library under its own names
};

// Null for a name that is no target's.
const Target* findTarget(const std::string& name);

// The machine that the compiler itself runs on.
const Target& hostTarget();

// "x86_64-windows, x86_64-linux, arm64-darwin or tms6747"
std::string targetNames();

}
