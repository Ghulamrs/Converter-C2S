// Target.cpp - 2026-12-26 - G. R. Akhtar
// The table of targets. Linux and macOS give a program eight megabytes of stack unless the user's limit
// says otherwise; the other two have what Toolchain.cpp asks their linkers for. A program asks what it really has.
// ISO C++14.
#include "Target.h"

namespace shalimar {

namespace {

const Target kTargets[] = {
    {Target::X64Windows, "x86_64-windows", ".asm", ".obj", ".exe", "; ", 0x800000, false, true},
    {Target::X64Linux, "x86_64-linux", ".s", ".o", "", "# ", 0x800000, true, true},
    {Target::Arm64Darwin, "arm64-darwin", ".s", ".o", "", "// ", 0x800000, true, true},
    {Target::Tms6747, "tms6747", ".s", ".obj", ".out", "; ", 0x100000, false, false}
};
const int kTargetCount = static_cast<int>(sizeof kTargets / sizeof kTargets[0]);

#ifdef _WIN32
const char* const kHost = "x86_64-windows";
#elif defined(__APPLE__)
const char* const kHost = "arm64-darwin";
#else
const char* const kHost = "x86_64-linux";
#endif

}

const Target* findTarget(const std::string& name) {
    for (const Target& target : kTargets)
        if (name == target.name) return &target;
    return nullptr;
}

const Target& hostTarget() { return *findTarget(kHost); }

std::string targetNames() {
    std::string names;
    for (int i = 0; i < kTargetCount; ++i) names += (i == 0 ? "" : i + 1 < kTargetCount ? ", " : " or ") + std::string(kTargets[i].name);
    return names;
}

}
