// Source.cpp - 2026-12-23 - G. R. Akhtar
// The text of a program: its files and every file they include, as one run
// of lines, each remembering the file it came from and its number there.
// ISO C++14.
#include "Source.h"

namespace shalimar {

int Source::add(int file, int number, const std::string& text, bool isInclude) {
    SourceLine line;
    line.file = file;
    line.number = number;
    line.text = text;
    line.isInclude = isInclude;
    lines.push_back(line);
    return static_cast<int>(lines.size());
}

std::string Source::text() const {
    std::string out;
    for (const SourceLine& line : lines) {
        if (!line.isInclude) out += line.text;
        out += '\n';
    }
    return out;
}

std::string Source::leaf(const std::string& path) {
    const std::string::size_type slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

}
