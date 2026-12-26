// Diag.h - 2026-12-23 - G. R. Akhtar
// The messages of one compilation, kept in the order they were found and
// written as "path:line:col: error: text" with the source line and a caret.
// ISO C++14.
#pragma once

#include "Source.h"

#include <string>
#include <vector>

namespace shalimar {

struct Message {
    bool        isError;
    int         line;
    int         col;
    std::string text;
    Message(bool error, int sourceLine, int column, const std::string& message)
        : isError(error), line(sourceLine), col(column), text(message) {}
};

class Diagnostics {
public:

    // Lines are numbered through the whole Source; messages name the file and the line in it.
    void setSource(const Source& source) { source_ = &source; }

    void error(int line, const std::string& text) { error(line, 0, text); }
    void error(int line, int col, const std::string& text);
    void warning(int line, const std::string& text);

    bool        hasErrors() const { return errors_ > 0; }
    int         errorCount() const { return errors_; }
    std::string text() const;
    const std::vector<Message>& messages() const { return messages_; }   // for c2s, which reports them its own way

    // A line as a message names it: its number, and its file's name when that is an included one.
    std::string place(int line) const;
    bool        isIncluded(int line) const;

private:
    std::vector<Message> messages_;
    const Source*        source_ = nullptr;
    int                  errors_ = 0;

    std::string format(const Message& message) const;
};

}
