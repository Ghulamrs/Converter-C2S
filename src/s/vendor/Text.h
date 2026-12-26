// Text.h - 2026-12-23 - G. R. Akhtar
// Numbers as text, for messages and assembly: the spellings the compiler
// needs, each written once here.
// ISO C++14.
#pragma once

#include <cstdint>
#include <string>

namespace shalimar {

std::string decimal(std::int64_t value);

// A whole value without a fraction, any other with six places.
std::string number(double value);

// The 64 bits of a real as sixteen hexadecimal digits, the sign's first.
std::string bitsOf(double value);

}
