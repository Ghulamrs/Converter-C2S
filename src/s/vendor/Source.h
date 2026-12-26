// Source.h - 2026-12-23 - G. R. Akhtar
// The text of a program: its files and every file they include, as one run
// of lines, each remembering the file it came from and its number there.
// ISO C++14.
#pragma once

#include <string>
#include <vector>

namespace shalimar {

struct SourceLine {
    int         file;        // among Source::files
    int         number;      // in that file, from 1
    std::string text;        // as written
    bool        isInclude;   // an include line: shown in messages, blank to the lexer
};

struct Source {
    std::vector<std::string> files;   // files[0] is the program's own
    std::vector<int>         units;   // for each file: 0 for the program and what it includes, n for the nth library file
    std::vector<SourceLine>  lines;   // lines[n - 1] is line n of the whole

    // Adds a line and answers its number in the whole.
    int add(int file, int number, const std::string& text, bool isInclude);

    bool              has(int line) const { return line >= 1 && line <= static_cast<int>(lines.size()); }
    const SourceLine& at(int line) const { return lines[line - 1]; }

    // What the lexer reads: every line, the include lines left empty.
    std::string text() const;

    // A file's name without its folders.
    static std::string leaf(const std::string& path);
};

}
