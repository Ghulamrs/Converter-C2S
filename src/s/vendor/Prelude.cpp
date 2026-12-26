// Prelude.cpp - 2026-12-24 - G. R. Akhtar
// The library functions written in Shalimar: writeall and readall. A program
// that borrows one has it compiled in.
// ISO C++14.
#include "Prelude.h"
#include "Parser.h"
#include "Token.h"

namespace shalimar {

namespace {

// writeall answers the lines written, or -1. readall gives each row a whole
// line, however long, and stops when the rows are full. Rows vary in width.
const char* const kPrelude = R"shalimar(
fun <int> = writeall(file: int, page[][]: char) {
  for i < page.row {
    int j : 0
    while j < page[i].row {
      if page[i][j] = char(0) { break }
      if c.write(file, int(page[i][j])) < 0 { return -1 }
      j +: 1
    }
    if c.write(file, 10) < 0 { return -1 }
  }
  return page.row
}

fun <> = readall(file: int, page[][]: char) {
  for i < page.row { page[i] : "" }
  char part[256]
  int n : 0
  int row : 0
  while row < page.row {
    int code : c.read(file)
    if code < 0 | code = 10 | n = 255 {
      part[n] : char(0)
      page[row] +: part
      n : 0
    }
    if code < 0 { return }
    if code = 10 {
      row +: 1
    } else if code != 13 {
      part[n] : char(code)
      n +: 1
    }
  }
}
)shalimar";

}

void addPrelude(Program& program, Diagnostics& diagnostics, Arena& arena) {
    Program prelude;
    const LexResult lexed = tokenize(kPrelude);
    Parser(lexed.tokens, diagnostics, arena).parse(prelude);

    for (Function* function : prelude.functions) {
        const std::string& name = function->proto.name;
        if (program.borrowedOn(name) == 0 || program.find(name)) continue;
        function->isPrelude = true;
        program.order.emplace_back(true, program.functions.size());
        program.functions.push_back(function);
    }
}

}
