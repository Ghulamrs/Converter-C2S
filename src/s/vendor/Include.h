// Include.h - 2026-12-23 - G. R. Akhtar
// Reads a program and the files it includes into one Source. include "file"
// stands on a line of its own outside every function; a file is taken once.
// ISO C++14.
#pragma once

#include "Diag.h"
#include "Source.h"

#include <string>
#include <vector>

namespace shalimar {

// Reads the files named, the program first and its library files after it. Answers the
// one that cannot be read, or nothing. What is wrong with an include line goes to the diagnostics.
std::string loadSource(const std::vector<std::string>& paths, Source& source, Diagnostics& diagnostics);

}
