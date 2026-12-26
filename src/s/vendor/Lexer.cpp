// Lexer.cpp - 2026-12-23 - G. R. Akhtar
// Reads a source text into tokens: words and keywords, numbers, text and
// char literals with their escapes, punctuation, and '//' comments dropped.
// ISO C++14.
#include "Token.h"

#include <cfloat>
#include <cstdlib>

namespace shalimar {

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool startsWord(char c) { return isLetter(c) || c == '_'; }
bool continuesWord(char c) { return isLetter(c) || isDigit(c) || c == '_'; }

std::string lowercased(const std::string& s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

struct Keyword {
    const char* word;
    Token::Kind kind;
};

const Keyword kKeywords[] = {
    {"if", Token::If},         {"else", Token::Else},         {"while", Token::While},
    {"for", Token::For},       {"to", Token::To},             {"step", Token::Step},
    {"fun", Token::Fun},       {"uses", Token::Uses},
    {"return", Token::Return}, {"break", Token::Break},       {"continue", Token::Continue},
    {"int", Token::Int},       {"real", Token::Real},         {"char", Token::Char}
};

struct CodePoint {
    unsigned long          value;
    std::string::size_type length;
    CodePoint(unsigned long codePoint, std::string::size_type byteCount) : value(codePoint), length(byteCount) {}
};

CodePoint decodeUtf8(const std::string& s, std::string::size_type i) {
    const auto first = static_cast<unsigned char>(s[i]);
    std::string::size_type extra = 0;
    unsigned long value = 0;
    if (first < 0x80) return CodePoint(first, 1);
    else if ((first & 0xE0) == 0xC0) { extra = 1; value = first & 0x1Fu; }
    else if ((first & 0xF0) == 0xE0) { extra = 2; value = first & 0x0Fu; }
    else if ((first & 0xF8) == 0xF0) { extra = 3; value = first & 0x07u; }
    else return CodePoint(first, 1);

    if (i + extra >= s.size()) return CodePoint(first, 1);
    for (std::string::size_type k = 1; k <= extra; ++k) {
        const auto next = static_cast<unsigned char>(s[i + k]);
        if ((next & 0xC0) != 0x80) return CodePoint(first, 1);
        value = (value << 6) | (next & 0x3Fu);
    }
    return CodePoint(value, extra + 1);
}

std::string codePointName(unsigned long value) {
    static const char* hex = "0123456789ABCDEF";
    std::string digits;
    do {
        digits.insert(digits.begin(), hex[value & 0xFu]);
        value >>= 4;
    } while (value != 0);
    while (digits.size() < 4) digits.insert(digits.begin(), '0');
    return "U+" + digits;
}

class Lexer {
public:
    explicit Lexer(const std::string& source)
        : src_(source) {}

    LexResult run() {
        while (at_ < src_.size()) {
            tokenLine_ = line_;
            tokenCol_ = static_cast<int>(at_ - lineStart_) + 1;
            if (!step()) break;
        }
        return result_;
    }

private:
    using Pos = std::string::size_type;

    const std::string& src_;
    Pos                at_ = 0;
    int                line_ = 1;
    Pos                lineStart_ = 0;
    int                tokenLine_ = 1;
    int                tokenCol_ = 1;
    LexResult          result_;

    char charAt(Pos k) const { return k < src_.size() ? src_[k] : '\0'; }

    bool fail(const std::string& text) {
        result_.failed = true;
        result_.errorLine = tokenLine_;
        result_.errorCol = tokenCol_;
        result_.error = text;
        return false;
    }

    Token& push(Token::Kind kind) {
        Token t;
        t.kind = kind;
        t.line = tokenLine_;
        t.col = tokenCol_;
        result_.tokens.push_back(t);
        return result_.tokens.back();
    }

    bool take(Pos length, Token::Kind kind) {
        at_ += length;
        push(kind);
        return true;
    }

    bool takeOperator(Pos length) {
        push(Token::Operator).text = src_.substr(at_, length);
        at_ += length;
        return true;
    }

    bool step() {
        const char c = src_[at_];
        if (c == '/' && charAt(at_ + 1) == '/') {
            while (at_ < src_.size() && src_[at_] != '\n') ++at_;
            return true;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (c == '\n') { ++line_; lineStart_ = at_ + 1; }
            ++at_;
            return true;
        }
        if (src_.compare(at_, 3, "\"\"\"") == 0) return textBlock();
        if (c == '"') return text();
        if (c == '\'') return character();
        if (startsWord(c)) return word();
        if (isDigit(c)) return number();
        return punctuation();
    }

    bool escape(const std::string& from, Pos& j, char& c) {
        const char after = j < from.size() ? from[j] : '\0';
        switch (after) {
        case 'n':  c = '\n'; break;
        case 't':  c = '\t'; break;
        case '"':
        case '\'':
        case '\\': c = after; break;
        default:
            return fail(std::string("'\\") + (after == '\n' || after == '\0' ? std::string() : std::string(1, after)) +
                        "' is not an escape - use \\n \\t \\\" \\' or \\\\");
        }
        ++j;
        return true;
    }

    bool text() {
        std::string value;
        Pos j = at_ + 1;
        while (j < src_.size() && src_[j] != '"' && src_[j] != '\n') {
            char c = src_[j++];
            if (c == '\\' && !escape(src_, j, c)) return false;
            value += c;
        }
        if (j >= src_.size() || src_[j] != '"') return fail("Unclosed string - add '\"'");
        push(Token::StringLiteral).text = value;
        at_ = j + 1;
        return true;
    }

    // """ alone, lines of text, """ on a line of its own: the literal { "...", "..." },
    // a string for each line. The margin before the closing quotes is not text.
    bool textBlock() {
        const std::string quotes(3, '"');
        std::vector<std::string> rows;
        Pos start = src_.find('\n', at_);
        if (src_.find_first_not_of(" \t\r", at_ + 3) != start) return fail("The text begins on the line after " + quotes);

        Pos margin = 0;
        for (;;) {
            if (start == std::string::npos) return fail("Unclosed text - add " + quotes + " on a line of its own");
            const Pos end = src_.find('\n', ++start);
            const Pos first = src_.find_first_not_of(" \t", start);
            if (first != std::string::npos && src_.compare(first, 3, quotes) == 0) { margin = first - start; break; }
            rows.push_back(src_.substr(start, end == std::string::npos ? end : end - start));
            start = end;
        }

        push(Token::BraceOpen);
        for (std::string& row : rows) {
            ++line_;
            tokenLine_ = line_;
            if (!row.empty() && row[row.size() - 1] == '\r') row.erase(row.size() - 1);
            Pos from = row.find_first_not_of(" \t");
            from = from == std::string::npos ? row.size() : from;
            from = from < margin ? from : margin;
            tokenCol_ = static_cast<int>(from) + 1;
            if (!textRow(row.substr(from))) return false;
            push(Token::Comma);
        }
        if (rows.empty()) push(Token::StringLiteral);
        else result_.tokens.pop_back();
        ++line_;
        lineStart_ = start;
        at_ = start + margin + 3;
        push(Token::BraceClose);
        return true;
    }

    bool textRow(const std::string& row) {
        std::string value;
        for (Pos i = 0; i < row.size();) {
            char c = row[i++];
            if (c == '\\' && !escape(row, i, c)) return false;
            value += c;
        }
        push(Token::StringLiteral).text = value;
        return true;
    }

    bool character() {
        Pos j = at_ + 1;
        char c = j < src_.size() ? src_[j++] : '\n';
        const bool plain = c != '\\';
        if (!plain && !escape(src_, j, c)) return false;
        if ((plain && c == '\n') || j >= src_.size() || src_[j] != '\'')
            return fail("A char is one character between two ' - like 'a'");
        Token& t = push(Token::CharLiteral);
        t.text = src_.substr(at_, j + 1 - at_);
        t.intValue = static_cast<unsigned char>(c);
        at_ = j + 1;
        return true;
    }

    bool word() {
        Pos j = at_;
        while (j < src_.size() && continuesWord(src_[j])) ++j;
        const std::string raw = src_.substr(at_, j - at_);
        at_ = j;

        const std::string key = lowercased(raw);
        for (const Keyword& keyword : kKeywords) {
            if (key == keyword.word) { push(keyword.kind); return true; }
        }
        push(Token::Identifier).text = raw;
        return true;
    }

    bool number() {
        Pos j = at_;
        while (j < src_.size() && (isDigit(src_[j]) || src_[j] == '.')) ++j;
        bool exponent = false;
        if (j < src_.size() && (src_[j] == 'e' || src_[j] == 'E')) {
            ++j;
            if (j < src_.size() && (src_[j] == '+' || src_[j] == '-')) ++j;
            while (j < src_.size() && isDigit(src_[j])) ++j;
            exponent = true;
        }
        const std::string raw = src_.substr(at_, j - at_);
        at_ = j;

        if (exponent || raw.find('.') != std::string::npos) {
            const char* begin = raw.c_str();
            char* end = nullptr;
            const double value = std::strtod(begin, &end);
            const bool finite = value == value && value <= DBL_MAX && value >= -DBL_MAX;
            if (end != begin + raw.size() || end == begin || !finite) return fail("Malformed number '" + raw + "'");
            push(Token::RealLiteral).realValue = value;
            return true;
        }

        std::int64_t value = 0;
        for (Pos i = 0; i < raw.size(); ++i) {
            const std::int64_t digit = raw[i] - '0';
            if (value > (2147483647L - digit) / 10) return fail("'" + raw + "' is too big for int - add '.'");
            value = value * 10 + digit;
        }
        push(Token::IntLiteral).intValue = value;
        return true;
    }

    bool punctuation() {
        const char c = src_[at_];
        const char d = charAt(at_ + 1);
        if (c == ':' && d == ':') return take(2, Token::Define);
        if (c == '+' && d == ':') return take(2, Token::PlusAssign);
        if (c == '-' && d == ':') return take(2, Token::MinusAssign);
        if ((c == '!' || c == '<' || c == '>') && d == '=') return takeOperator(2);
        if (c == '?' && d == '?') return take(2, Token::PrintInline);
        if (c == '?') return take(1, Token::PrintLine);
        if (c == '!') return fail("'!' is not a command - use '?\?' or '!='");

        switch (c) {
        case '(': return take(1, Token::ParensOpen);
        case ')': return take(1, Token::ParensClose);
        case '{': return take(1, Token::BraceOpen);
        case '}': return take(1, Token::BraceClose);
        case '[': return take(1, Token::BracketOpen);
        case ']': return take(1, Token::BracketClose);
        case ',': return take(1, Token::Comma);
        case '.': return take(1, Token::Dot);
        case ':': return take(1, Token::Assign);
        case '-': case '+': case '*': case '/': case '%': case '^':
        case '=': case '<': case '>': case '&': case '|':
            return takeOperator(1);
        default:
            break;
        }

        const CodePoint s = decodeUtf8(src_, at_);
        return fail("Unexpected character '" + src_.substr(at_, s.length) + "' (" + codePointName(s.value) + ")");
    }
};

const char* const kSpellings[] = {
    "", "number", "", "", "", "",
    ":", "::", "+:", "-:", "?", "?\?",
    "(", ")", "{", "}", "[", "]", ",", ".",
    "if", "else", "while", "for", "to", "step", "fun", "return", "uses", "break", "continue",
    "int", "real", "char",
    ""
};

}

LexResult tokenize(const std::string& source) {
    return Lexer(source).run();
}

std::string Token::spelling() const {
    switch (kind) {
    case IntLiteral: {
        std::string digits;
        std::int64_t v = intValue;
        do { digits.insert(digits.begin(), static_cast<char>('0' + v % 10)); v /= 10; } while (v != 0);
        return digits;
    }
    case StringLiteral: return "\"" + text + "\"";
    case CharLiteral:
    case Identifier:
    case Operator:      return text;
    default:            return kSpellings[kind];
    }
}

}
