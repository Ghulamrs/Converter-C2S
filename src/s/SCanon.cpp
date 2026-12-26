#include "SCanon.h"

#include <cctype>
#include <cstdio>
#include <map>

#include "SPrinter.h"

namespace c2s {

using namespace shalimar;

namespace {

enum { Loosest = 0, Power = 6, Primary = 7 };

int tierOf(Expr::Op op) {
    switch (op) {
    case Expr::Or: return 1;
    case Expr::And: return 2;
    case Expr::Add: case Expr::Subtract: return 4;
    case Expr::Multiply: case Expr::Divide: case Expr::Modulus: return 5;
    case Expr::Power: return Power;
    default: return 3;
    }
}

std::string escaped(unsigned char c, char quote) {
    switch (c) {
    case '\n': return "\\n";
    case '\t': return "\\t";
    case '\\': return "\\\\";
    default: return c == static_cast<unsigned char>(quote) ? std::string("\\") + quote : std::string(1, static_cast<char>(c));
    }
}

}

std::string SCanon::quoted(const std::string &text) {
    std::string out = "\"";
    for (char c : text) out += escaped(static_cast<unsigned char>(c), '"');
    return out + "\"";
}

std::string SCanon::quoted(unsigned char c) { return "'" + escaped(c, '\'') + "'"; }

void SCanon::line(const std::string &text) { out_ += std::string(static_cast<std::string::size_type>(depth_) * 2, ' ') + text + "\n"; }

// The includes, the borrowings and the declarations stand where they stood among the functions and globals.
std::string SCanon::print() {
    const Program &program = reading_.program;
    std::multimap<int, std::string> heads;
    std::map<int, std::string> borrowed;
    for (std::vector<SourceLine>::size_type i = 0; i < reading_.source.lines.size(); ++i) {
        const SourceLine &each = reading_.source.lines[i];
        if (!each.isInclude || each.file != 0) continue;
        std::string text = each.text;
        while (!text.empty() && (text.back() == '\r' || text.back() == ' ')) text.pop_back();
        heads.emplace(static_cast<int>(i) + 1, text.substr(text.find("include")));
    }
    for (const Borrowed &each : program.borrowed) {
        std::string &names = borrowed[each.line];
        names += (names.empty() ? "uses " : ", ") + each.name;
    }
    for (const std::pair<const int, std::string> &each : borrowed)
        if (reading_.fileOf(each.first) == 0) heads.insert(each);
    for (const Prototype &each : program.foreign) {
        if (reading_.fileOf(each.line) != 0) continue;
        std::string::size_type before = out_.size();
        head(each);
        std::string text = out_.substr(before);
        out_.resize(before);
        text.pop_back();
        heads.emplace(each.line, text);
    }

    std::multimap<int, std::string>::const_iterator next = heads.begin();
    bool wasFunction = false;
    const auto gap = [&](bool isFunction) {
        if (!out_.empty() && (isFunction || wasFunction)) out_ += "\n";
        wasFunction = isFunction;
    };
    const auto headsBefore = [&](int at) {
        for (; next != heads.end() && next->first < at; ++next) {
            gap(false);
            line(next->second);
        }
    };
    for (const Program::Entry &entry : program.order) {
        const int at = entry.isFunction ? program.functions[entry.index]->proto.line : program.globals[entry.index]->line;
        if (reading_.fileOf(at) != 0) continue;
        headsBefore(at);
        gap(entry.isFunction);
        if (!entry.isFunction) {
            statement(*program.globals[entry.index]);
            continue;
        }
        const Function &function = *program.functions[entry.index];
        head(function.proto);
        block(function.body);
        line("}");
    }
    headsBefore(static_cast<int>(reading_.source.lines.size()) + 1);
    return out_;
}

// fun <int> = name(a: int, &b: real, v[]: char) {     uses <real> = mean(v[n]: real)
void SCanon::head(const Prototype &proto) {
    std::string text = proto.isForeign ? "uses <" : "fun <";
    for (std::vector<const Type *>::size_type i = 0; i < proto.outputs.size(); ++i) text += (i ? ", " : "") + proto.outputs[i]->spelling();
    text += "> = " + (!proto.isForeign ? proto.name : proto.foreignName == proto.name && proto.language == Prototype::Cpp11 ? "::" + proto.name : proto.foreignName) + "(";
    for (std::vector<Param>::size_type i = 0; i < proto.inputs.size(); ++i) {
        const Param &input = proto.inputs[i];
        text += (i ? ", " : "") + std::string(input.byReference ? "&" : "") + input.name;
        for (int axis = 0; axis < input.type->rank(); ++axis)
            text += "[" + (static_cast<std::vector<std::string>::size_type>(axis) < input.counts.size() ? input.counts[static_cast<std::vector<std::string>::size_type>(axis)] : "") + "]";
        text += ": " + input.type->scalar()->spelling();
    }
    line(text + (proto.isForeign ? ")" : ") {"));
}

void SCanon::block(const Block &body) {
    ++depth_;
    for (const Stmt *each : body) statement(*each);
    --depth_;
}

void SCanon::statement(const Stmt &node) {
    std::string text;
    switch (node.kind) {
    case Stmt::Declare:
        text = node.type->spelling() + " " + node.name;
        for (const Expr *size : node.items) text += "[" + expr(*size) + "]";
        line(text + (node.value ? (node.isConst ? " :: " : " : ") + expr(*node.value) : ""));
        break;
    case Stmt::Assign:
        line(expr(*node.target) + " : " + expr(*node.value));
        break;
    case Stmt::CompoundAssign:
        line(expr(*node.target) + (node.isAdd ? " +: " : " -: ") + expr(*node.value));
        break;
    case Stmt::MultiAssign:
        for (const std::string &name : node.names) text += (text.empty() ? "" : ", ") + name;
        line("<" + text + "> : " + expr(*node.value));
        break;
    case Stmt::Call:
        line(expr(*node.value));
        break;
    case Stmt::Return:
        if (node.items.size() == 1) text = " " + expr(*node.items[0]);
        else if (!node.items.empty()) text = " (" + list(node.items) + ")";
        line("return" + text);
        break;
    case Stmt::Print:
        for (std::vector<Expr *>::size_type i = node.items.size(); i-- > 0;) {
            // One item must not read on into the next: a name before '(' would be a call, and '-' a subtraction.
            std::string each = expr(*node.items[i], 4);
            const bool endsInName = std::isalnum(static_cast<unsigned char>(each.back())) != 0 || each.back() == '_';
            if ((endsInName && text.compare(0, 2, " (") == 0) || (each[0] == '-' && i > 0)) each = "(" + each + ")";
            text = " " + each + text;
        }
        line((node.newline ? "?" : "?\?") + text);
        break;
    case Stmt::If:
        for (std::vector<Branch>::size_type i = 0; i < node.branches.size(); ++i) {
            line((i ? "} else if " : "if ") + expr(*node.branches[i].condition) + " {");
            block(node.branches[i].body);
        }
        if (node.hasElse) {
            line("} else {");
            block(node.body);
        }
        line("}");
        break;
    case Stmt::While:
        line("while " + expr(*node.value) + " {");
        block(node.body);
        line("}");
        break;
    case Stmt::For:
        line("for " + node.name + " : " + expr(*node.start) + " to " + expr(*node.end) + (node.step ? " step " + expr(*node.step) : "") + " {");
        block(node.body);
        line("}");
        break;
    case Stmt::Break:    line("break");    break;
    case Stmt::Continue: line("continue"); break;
    }
}

std::string SCanon::list(const std::vector<Expr *> &items) const {
    std::string text;
    for (std::vector<Expr *>::size_type i = 0; i < items.size(); ++i) text += (i ? ", " : "") + expr(*items[i]);
    return text;
}

std::string SCanon::expr(const Expr &node, int floor) const {
    switch (node.kind) {
    case Expr::IntLit:  return std::to_string(node.intValue);
    case Expr::RealLit: return SPrinter::spellReal(node.realValue);
    case Expr::StrLit:  return quoted(node.text);
    case Expr::Blank:   return "";
    case Expr::ArrayLit: return "{" + list(node.items) + "}";
    case Expr::Var:     return node.text;
    case Expr::Index:   return expr(*node.left, Primary) + "[" + expr(*node.right) + "]";
    case Expr::Dim:     return expr(*node.left, Primary) + "." + (node.text == "dim" ? "dim(" + expr(*node.right) + ")" : node.text);
    case Expr::Precision: return "prec(" + expr(*node.left) + ")";
    case Expr::Convert:
        if (node.type == Type::charType() && node.left->kind == Expr::IntLit && node.left->intValue >= 32 && node.left->intValue < 127)
            return quoted(static_cast<unsigned char>(node.left->intValue));
        return node.type->spelling() + "(" + expr(*node.left) + ")";
    case Expr::Binary: {
        const int tier = tierOf(node.op);
        const bool isPower = node.op == Expr::Power;
        const std::string text = expr(*node.left, isPower ? Primary : tier) + " " + Expr::spelling(node.op) + " " + expr(*node.right, isPower ? tier : tier + 1);
        return tier < floor ? "(" + text + ")" : text;
    }
    case Expr::Call:    return (node.isQualified ? "c." : "") + node.text + "(" + list(node.items) + ")";
    }
    return "";
}

}
