#ifndef C2S_S_SFRONTEND_H
#define C2S_S_SFRONTEND_H

#include <string>
#include <vector>

#include "vendor/Ast.h"
#include "vendor/Declarations.h"
#include "vendor/Source.h"

namespace c2s {

class Diagnostics;
class Source;
enum class Severity;

// A Shalimar program as the compiler reads it: its lines, those of every file it includes, and its tree.
struct Reading {
    shalimar::Source source;
    shalimar::Arena arena;
    shalimar::Program program;
    std::vector<shalimar::ForeignFunction> foreign;

    int fileOf(int line) const { return source.has(line) ? source.at(line).file : 0; }

    // "line 3", or "units.shm line 4" in an included file: what a run-time error names.
    std::string place(int line) const;
};

// The compiler's own front end (vendor), so that what c2s takes is what the compiler takes.
class SFrontEnd {
public:
    // The tree as written, for printing it again; false when it does not parse.
    bool parse(const Source &source, Diagnostics &diagnostics, Reading &reading);

    // Gives a parsed tree its types and symbols, and leaves out what the program never calls from a library.
    bool check(Diagnostics &diagnostics, Reading &reading);

    // Reports 'line' of the whole program as the line of the file that it stands in.
    static void report(const Reading &reading, Diagnostics &to, Severity severity, int line, int column,
                       const std::string &code, const std::string &text, const std::string &hint);
};

}

#endif
