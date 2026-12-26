// Include.cpp - 2026-12-23 - G. R. Akhtar
// Reads a program and the files it includes into one Source. include "file"
// stands on a line of its own outside every function; a file is taken once.
// ISO C++14.
#include "Include.h"
#include "Token.h"
#include "Tools.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace shalimar {

namespace {

struct Directive {
    std::string name;
    int         col;
    bool        inFunction;
};

class Loader {
public:
    Loader(Source& source, Diagnostics& diagnostics) : source_(source), diag_(diagnostics) {}

    std::string load(const std::vector<std::string>& paths) {
        for (const std::string& path : paths) {
            if (!isFile(path)) return path;
            named_.emplace(identityOf(path), static_cast<int>(named_.size()));
        }
        for (const std::string& path : paths)
            if (!load(path, 0)) return path;
        return "";
    }

private:
    Source&                    source_;
    Diagnostics&               diag_;
    std::map<std::string, int> named_;   // the files of the command line, and their units
    std::set<std::string>      taken_;

    // A file named on the command line is a unit of its own, even where another includes it.
    bool load(const std::string& path, int unit) {
        std::string text;
        if (!isFile(path)) return false;
        const std::string identity = identityOf(path);
        if (taken_.count(identity)) return true;
        if (!read(path, text)) return false;
        taken_.insert(identity);
        const std::map<std::string, int>::const_iterator named = named_.find(identity);
        if (named != named_.end()) unit = named->second;

        const int file = static_cast<int>(source_.files.size());
        source_.files.push_back(path);
        source_.units.push_back(unit);
        const std::map<int, Directive> directives = find(text);

        int number = 0;
        std::string::size_type at = 0;
        while (at < text.size()) {
            std::string::size_type end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            ++number;

            const std::map<int, Directive>::const_iterator found = directives.find(number);
            const int whole = source_.add(file, number, line, found != directives.end());
            if (found != directives.end()) include(found->second, path, unit, whole);
        }
        return true;
    }

    static bool read(const std::string& path, std::string& into) {
        std::ifstream in(path.c_str(), std::ios::binary);
        if (!in) return false;
        std::ostringstream buffer;
        buffer << in.rdbuf();
        into = buffer.str();
        return true;
    }

    // The include lines of a text: the word include starting a line, then a
    // text literal that ends it. Whatever else the word does is the parser's to judge.
    static std::map<int, Directive> find(const std::string& text) {
        std::map<int, Directive> directives;
        const std::vector<Token> tokens = tokenize(text).tokens;
        int depth = 0;
        for (std::vector<Token>::size_type i = 0; i < tokens.size(); ++i) {
            const Token& word = tokens[i];
            if (word.kind == Token::BraceOpen) ++depth;
            if (word.kind == Token::BraceClose) --depth;

            const bool startsLine = i == 0 || tokens[i - 1].line != word.line;
            if (!startsLine || word.kind != Token::Identifier || word.text != "include") continue;
            if (i + 1 >= tokens.size() || tokens[i + 1].kind != Token::StringLiteral || tokens[i + 1].line != word.line) continue;
            if (i + 2 < tokens.size() && tokens[i + 2].line == word.line) continue;

            Directive directive;
            directive.name = tokens[i + 1].text;
            directive.col = tokens[i + 1].col;
            directive.inFunction = depth > 0;
            directives[word.line] = directive;
        }
        return directives;
    }

    void include(const Directive& directive, const std::string& from, int unit, int line) {
        if (directive.inFunction) {
            diag_.error(line, "'include' belongs outside every function");
            return;
        }
        const std::string::size_type slash = from.find_last_of("/\\");
        std::string name = directive.name;
        std::replace(name.begin(), name.end(), '\\', '/');   // written on Windows, and read anywhere
        const std::string path = slash == std::string::npos || isRooted(name) ? name : from.substr(0, slash + 1) + name;
        if (!load(path, unit)) diag_.error(line, directive.col, "cannot read \"" + directive.name + "\"");
    }
};

}

std::string loadSource(const std::vector<std::string>& paths, Source& source, Diagnostics& diagnostics) {
    return Loader(source, diagnostics).load(paths);
}

}
