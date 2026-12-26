#include "Converter.h"

#include "Source.h"
#include "c/CLexer.h"
#include "c/CMacro.h"
#include "c/CParser.h"
#include "c/CPreScan.h"
#include "c/CPrinter.h"
#include "convert/CToS.h"
#include "convert/SToC.h"
#include "s/SCanon.h"
#include "s/SFrontEnd.h"
#include "s/SPrinter.h"

namespace c2s {

Converter::Result Converter::convert(const std::string &sourceText,
                                     const std::string &name,
                                     Direction direction,
                                     const Permissions &permissions,
                                     bool emitIncludes) {
    Result result;
    Diagnostics diagnostics;
    Source source(name, sourceText);

    if (direction == Direction::CToShalimar) {
        CPreScan prescan;
        if (!prescan.run(source, diagnostics)) {
            result.questions = prescan.pending();
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        CLexResult lexed = CLexer(prescan.text()).tokenize();
        if (lexed.failed) {
            diagnostics.report(Severity::SyntaxError, source,
                               source.locate(lexed.errorOffset), "C1001",
                               lexed.error);
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        if (!expandMacros(prescan.macros(), lexed.tokens, source, diagnostics)) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        CParser parser(source, std::move(lexed.tokens), diagnostics);
        std::unique_ptr<CProgram> program = parser.parse();
        if (program == nullptr || diagnostics.hasErrors()) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        CToS converter(source, diagnostics, permissions);
        std::unique_ptr<tree::Program> converted = converter.convert(*program);

        // What was dropped, said in the file itself and not only on the console: a reader of the Shalimar has no other way to learn that a guard stood here.
        // The value is written out wherever the name was used, because Shalimar has nowhere to put a name outside a function
        // - `M_PI : 3.14` at the top of a file is "must be inside a function".
        std::string text;
        const std::vector<CPreScan::Guard> &guards = prescan.guards();
        for (std::size_t g = 0; g < guards.size(); ++g) {
            text += "// #ifndef " + guards[g].name + " and its #endif were dropped: "
                    "the guard held only its\n";
            text += "// own #define, and " + guards[g].name +
                    " is written out where it was used. If a header\n";
            text += "// defines " + guards[g].name +
                    " the C took that value instead of this one.\n";
        }
        if (!guards.empty()) text += "\n";

        // Whatever the guards wrote above belongs to no line of the C - it
        // describes something that was removed - so the map starts with an
        // entry per line of it, and the printer's own map follows.
        SPrinter printer;
        const std::string body = printer.print(*converted);
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\n') result.lineMap.push_back(0);
        }
        const std::vector<int> &printed = printer.lineMap();
        result.lineMap.insert(result.lineMap.end(), printed.begin(), printed.end());

        text += body;
        result.output = text;
        result.beyondCount = converter.beyondCount();
        result.ok = true;
        result.diagnostics = diagnostics.messages();
        result.summary = diagnostics.summary();
        return result;
    }

    if (direction == Direction::ShalimarToC) {
        SFrontEnd frontEnd;
        Reading reading;
        if (!frontEnd.parse(source, diagnostics, reading) || !frontEnd.check(diagnostics, reading)) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        SToC converter(reading, diagnostics);
        const std::string text = converter.convert(emitIncludes);

        result.output = text;
        result.beyondCount = converter.beyondCount();
        result.ok = true;
        result.diagnostics = diagnostics.messages();
        result.summary = diagnostics.summary();
        return result;
    }

    diagnostics.report(Severity::SyntaxError, "C0005",
                       "no direction to convert '" + name + "' in");
    result.diagnostics = diagnostics.messages();
    result.summary = diagnostics.summary();
    return result;
}

Converter::Result Converter::canonicalise(const std::string &sourceText,
                                          const std::string &name,
                                          Direction direction) {
    Result result;
    Diagnostics diagnostics;
    Source source(name, sourceText);

    if (direction == Direction::ShalimarToC) {

        SFrontEnd frontEnd;
        Reading reading;
        const bool isParsed = frontEnd.parse(source, diagnostics, reading);
        const std::string printed = isParsed ? SCanon(reading).print() : std::string();
        if (!isParsed || !frontEnd.check(diagnostics, reading)) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }
        result.output = printed;
        result.ok = true;
    } else {

        CPreScan prescan;
        if (!prescan.run(source, diagnostics)) {
            result.questions = prescan.pending();
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }
        CLexResult lexed = CLexer(prescan.text()).tokenize();
        if (lexed.failed) {
            diagnostics.report(Severity::SyntaxError, source,
                               source.locate(lexed.errorOffset), "C1001",
                               lexed.error);
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        if (!expandMacros(prescan.macros(), lexed.tokens, source, diagnostics)) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }

        CParser parser(source, std::move(lexed.tokens), diagnostics);
        std::unique_ptr<CProgram> program = parser.parse();
        if (program == nullptr || diagnostics.hasErrors()) {
            result.diagnostics = diagnostics.messages();
            result.summary = diagnostics.summary();
            return result;
        }
        std::string text;
        const std::vector<CPreScan::Include> &includes = prescan.includes();
        for (std::size_t i = 0; i < includes.size(); ++i) {
            text += includes[i].angled ? "#include <" + includes[i].header + ">\n"
                                       : "#include \"" + includes[i].header + "\"\n";
        }
        if (!text.empty()) text += "\n";
        CPrinter printer;
        text += printer.print(*program);
        result.output = text;
        result.ok = true;
    }

    result.diagnostics = diagnostics.messages();
    result.summary = diagnostics.summary();
    return result;
}

namespace {

bool endsWith(const std::string &text, const std::string &suffix) {
    if (text.size() < suffix.size()) return false;
    return text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}

Converter::Result Converter::convertFile(const std::string &sourceText,
                                         const std::string &name,
                                         const Permissions &permissions) {
    Direction direction = Direction::Infer;
    if (endsWith(name, ".c")) direction = Direction::CToShalimar;
    else if (endsWith(name, ".shm") || endsWith(name, ".shl")) {
        direction = Direction::ShalimarToC;
    }

    if (direction == Direction::Infer) {
        Result result;
        Diagnostics diagnostics;
        diagnostics.report(Severity::SyntaxError, "C0005",
                           "cannot tell which way to convert '" + name +
                           "' - name it .c, .shm or .shl");
        result.diagnostics = diagnostics.messages();
        result.summary = diagnostics.summary();
        return result;
    }
    return convert(sourceText, name, direction, permissions);
}

}
