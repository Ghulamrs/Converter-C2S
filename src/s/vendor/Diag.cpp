// Diag.cpp - 2026-12-23 - G. R. Akhtar
// Formats a message against the source: the line it names, and a caret under
// the column, found from the quoted name when the message carries no column.
// ISO C++14.
#include "Diag.h"
#include "Text.h"

namespace shalimar {

namespace {

bool isNameChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

int columnOfQuotedName(const std::string& text, const std::string& line) {
    std::string::size_type open = text.find('\'');
    if (open == std::string::npos) return 0;
    std::string::size_type close = text.find('\'', open + 1);
    if (close == std::string::npos || close == open + 1) return 0;
    const std::string name = text.substr(open + 1, close - open - 1);
    for (char c : name)
        if (!isNameChar(c)) return 0;
    for (std::string::size_type at = line.find(name); at != std::string::npos; at = line.find(name, at + 1)) {
        const bool before = at == 0 || !isNameChar(line[at - 1]);
        const bool after = at + name.size() >= line.size() || !isNameChar(line[at + name.size()]);
        if (before && after) return static_cast<int>(at) + 1;
    }
    return 0;
}

}

void Diagnostics::error(int line, int col, const std::string& text) {
    messages_.emplace_back(true, line, col, text);
    ++errors_;
}

void Diagnostics::warning(int line, const std::string& text) {
    messages_.emplace_back(false, line, 0, text);
}

std::string Diagnostics::format(const Message& message) const {
    const char* severity = message.isError ? "error: " : "warning: ";
    if (!source_ || !source_->has(message.line))
        return std::string(message.isError ? "Error: " : "Warning: ") + message.text + "\n";

    const SourceLine& origin = source_->at(message.line);
    std::string line = origin.text;
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    int col = message.col > 0 ? message.col : columnOfQuotedName(message.text, line);
    if (col <= 0) col = 1;

    std::string out = source_->files[origin.file] + ":" + decimal(origin.number) + ":" + decimal(col) + ": " +
                      severity + message.text + "\n";
    if (line.empty()) return out;

    out += "    " + line + "\n    ";
    for (int i = 0; i + 1 < col && static_cast<std::string::size_type>(i) < line.size(); ++i)
        out += line[i] == '\t' ? '\t' : ' ';
    out += "^\n";
    return out;
}

std::string Diagnostics::place(int line) const {
    if (!source_ || !source_->has(line)) return decimal(line);
    const SourceLine& origin = source_->at(line);
    return origin.file == 0 ? decimal(origin.number)
                            : decimal(origin.number) + " of " + Source::leaf(source_->files[origin.file]);
}

bool Diagnostics::isIncluded(int line) const {
    return source_ && source_->has(line) && source_->at(line).file != 0;
}

std::string Diagnostics::text() const {
    std::string out;
    for (const Message& message : messages_) out += format(message);
    return out;
}

}
