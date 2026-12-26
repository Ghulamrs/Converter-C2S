// Prelude.h - 2026-12-24 - G. R. Akhtar
// The library functions written in Shalimar: writeall and readall. A program
// that borrows one has it compiled in.
// ISO C++14.
#pragma once

#include "Ast.h"
#include "Diag.h"

namespace shalimar {

void addPrelude(Program& program, Diagnostics& diagnostics, Arena& arena);

}
