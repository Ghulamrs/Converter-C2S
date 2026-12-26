#include "SFrontEnd.h"

#include "../Diagnostics.h"
#include "../Source.h"
#include "vendor/Include.h"
#include "vendor/Libraries.h"
#include "vendor/Parser.h"
#include "vendor/Prelude.h"
#include "vendor/Sema.h"
#include "vendor/Target.h"
#include "vendor/Token.h"
#include "vendor/Tools.h"

namespace c2s {

namespace {

// A text that is no file is read by itself: there is no folder to look for an included file in.
void loadText(const Source &source, shalimar::Source &into) {
    into.files.push_back(source.name());
    into.units.push_back(0);
    for (int line = 1; line <= source.lineCount(); ++line) into.add(0, line, source.line(line), false);
}

void carryOver(const Reading &reading, const shalimar::Diagnostics &from, Diagnostics &to) {
    for (const shalimar::Message &message : from.messages()) {
        const Severity severity = message.isError ? Severity::SyntaxError : Severity::Warning;
        SFrontEnd::report(reading, to, severity, message.line, message.col, "S1000", message.text, "");
    }
}

}

std::string Reading::place(int line) const {
    if (!source.has(line)) return "line " + std::to_string(line);
    const shalimar::SourceLine &origin = source.at(line);
    const std::string number = "line " + std::to_string(origin.number);
    return origin.file == 0 ? number : shalimar::Source::leaf(source.files[origin.file]) + " " + number;
}

void SFrontEnd::report(const Reading &reading, Diagnostics &to, Severity severity, int line, int column,
                       const std::string &code, const std::string &text, const std::string &hint) {
    const int file = reading.fileOf(line);
    std::string whole;
    for (const shalimar::SourceLine &each : reading.source.lines)
        if (each.file == file) whole += each.text + "\n";
    const Source shown(reading.source.files.empty() ? "" : reading.source.files[file], whole);
    const int number = reading.source.has(line) ? reading.source.at(line).number : line;
    to.report(severity, shown, Location(shown.name(), number, column), code, text, hint);
}

bool SFrontEnd::parse(const Source &source, Diagnostics &diagnostics, Reading &reading) {
    shalimar::Diagnostics collected;
    collected.setSource(reading.source);
    if (shalimar::isFile(source.name())) shalimar::loadSource({source.name()}, reading.source, collected);
    else loadText(source, reading.source);

    if (!collected.hasErrors()) {
        const shalimar::LexResult lexed = shalimar::tokenize(reading.source.text());
        if (lexed.failed) {
            report(reading, diagnostics, Severity::SyntaxError, lexed.errorLine, lexed.errorCol, "S1001", lexed.error, "");
            return false;
        }
        shalimar::Parser(lexed.tokens, collected, reading.arena).parse(reading.program);
    }
    carryOver(reading, collected, diagnostics);
    return !collected.hasErrors();
}

bool SFrontEnd::check(Diagnostics &diagnostics, Reading &reading) {
    shalimar::Diagnostics collected;
    collected.setSource(reading.source);
    shalimar::leaveOutUncalled(reading.program, reading.source);
    shalimar::addPrelude(reading.program, collected, reading.arena);
    reading.foreign = shalimar::Sema(collected, reading.arena, shalimar::hostTarget()).check(reading.program);
    carryOver(reading, collected, diagnostics);
    return !collected.hasErrors();
}

}
