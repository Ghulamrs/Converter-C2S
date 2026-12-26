// Text.cpp - 2026-12-23 - G. R. Akhtar
// Numbers as text, for messages and assembly: the spellings the compiler
// needs, each written once here.
// ISO C++14.
#include "Text.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace shalimar {

std::string decimal(std::int64_t value) {
    return std::to_string(value);
}

std::string number(double value) {
    char text[340];
    const bool whole = value == std::floor(value) && value >= -9.2e18 && value <= 9.2e18;
    std::snprintf(text, sizeof text, whole ? "%.0f" : "%f", value);
    return text;
}

std::string bitsOf(double value) {
    static const char* const hex = "0123456789ABCDEF";
    unsigned char bytes[sizeof value];
    std::memcpy(bytes, &value, sizeof value);

    const double one = 1.0;
    const bool lowFirst = *reinterpret_cast<const unsigned char*>(&one) == 0;
    std::string out;
    for (unsigned i = 0; i < sizeof value; ++i) {
        const unsigned char byte = bytes[lowFirst ? sizeof value - 1 - i : i];
        out += hex[byte >> 4];
        out += hex[byte & 15];
    }
    return out;
}

}
