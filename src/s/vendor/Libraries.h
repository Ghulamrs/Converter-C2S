// Libraries.h - 2026-12-26 - G. R. Akhtar
// A program given as several files: the first is the program, and from each of the others comes only what
// the program calls. Such a file can keep a main() of its own, with which it runs alone.
// ISO C++14.
#pragma once

#include "Ast.h"
#include "Source.h"

#include <string>
#include <vector>

namespace shalimar {

// Takes out of the program the functions of the library files that it does not reach, their main() always,
// and the globals and uses lines of the files it reaches nothing in. Answers the library files it reaches.
std::vector<std::string> leaveOutUncalled(Program& program, const Source& source);

}
