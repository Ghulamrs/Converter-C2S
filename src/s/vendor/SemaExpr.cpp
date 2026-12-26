// SemaExpr.cpp - 2026-12-23 - G. R. Akhtar
// Semantic analysis of expressions: each node gets its type, operands are
// converted to a common one, and calls are matched to what they call.
// ISO C++14.
#include "Sema.h"
#include "Library.h"
#include "Text.h"

namespace shalimar {

namespace {

std::string sizes(const std::vector<std::int64_t>& extents) {
    std::string text;
    for (std::int64_t extent : extents) text += (text.empty() ? "" : " x ") + (extent ? decimal(extent) : "?");
    return text;
}

// Rows of numbers of which none is written, so that nothing in the list says how long they are.
bool hasBareRows(const Expr& list) {
    if (list.kind != Expr::ArrayLit || !list.type || !list.type->element->isArray()) return false;
    bool isBare = list.type->scalar() != Type::charType();
    for (const Expr* slot : list.items) {
        if (hasBareRows(*slot)) return true;
        isBare = isBare && slot->kind == Expr::Blank;
    }
    return isBare;
}

std::string count(std::vector<int>::size_type howMany) { return decimal(static_cast<std::int64_t>(howMany)); }

}

const Type* Sema::typeOf(Expr* expr) {
    Expr& node = *expr;
    switch (node.kind) {
    case Expr::IntLit:  node.type = Type::intType();  break;
    case Expr::RealLit: node.type = Type::realType(); break;
    case Expr::StrLit:  node.type = Type::text();     break;
    case Expr::Blank:   node.type = nullptr;                break;
    case Expr::ArrayLit:
        coerceLiteral(node, literalType(node));
        break;
    case Expr::Var:   checkVar(node);   break;
    case Expr::Index: checkIndex(node); break;
    case Expr::Dim:   checkDim(node);   break;
    case Expr::Precision: {
        const Type* places = typeOf(node.left);
        if (places && places != Type::intType()) error("prec() needs an int, not " + places->spelling());
        node.type = Type::intType();
        break;
    }
    case Expr::Convert: {
        const Type* from = typeOf(node.left);
        if (from && from->isArray()) error("Cannot convert an array");
        break;
    }
    case Expr::Binary: checkBinary(node); break;
    case Expr::Call:
        checkCall(node);
        if (node.callee && node.callee->outputs.empty()) error("'" + node.text + "' returns no value");
        break;
    }
    return node.type;
}

// The type an array literal has by itself: an array of its first written element,
// past any rows that are blank throughout. An element in error ends the search.
const Type* Sema::literalType(Expr& literal) {
    const int before = diag_.errorCount();
    for (Expr* slot : literal.items) {
        if (slot->kind == Expr::Blank) continue;
        const Type* inner = slot->kind == Expr::ArrayLit ? literalType(*slot) : typeOf(slot);
        if (inner) return Type::arrayOf(inner);
        if (diag_.errorCount() != before) return nullptr;
    }
    return nullptr;
}

void Sema::coerceLiteral(Expr& literal, const Type* type) {
    literal.type = type;
    if (!type || !type->isArray()) return;
    for (Expr*& slot : literal.items) {
        if (slot->kind == Expr::Blank) continue;
        if (slot->kind == Expr::ArrayLit && type->element->isArray()) {
            coerceLiteral(*slot, type->element);
        } else if (slot->kind == Expr::ArrayLit) {
            // A list where one value belongs: named on its own line, whatever it holds.
            const int before = diag_.errorCount();
            const Type* inner = typeOf(slot);
            if (!inner) inner = Type::arrayOf(type->element);
            if (diag_.errorCount() == before)
                diag_.error(slot->line, "Cannot use " + inner->spelling() + " where " + type->element->spelling() + " is required");
        } else {
            typeOf(slot);
            coerce(slot, type->element);
        }
    }
}

// The declared sizes of an array, or of a[i] as one: those of a without the dimensions indexed.
// 0 is a size that only the running program knows.
std::vector<std::int64_t> Sema::extentsOf(const Expr& array) const {
    std::vector<std::int64_t>::size_type indexed = 0;
    const Expr* base = &array;
    for (; base->kind == Expr::Index; base = base->left) ++indexed;
    const Symbol* symbol = base->kind == Expr::Var ? base->symbol : nullptr;
    std::vector<std::int64_t> extents(static_cast<std::vector<std::int64_t>::size_type>(array.type->rank()), 0);
    for (std::vector<std::int64_t>::size_type i = 0; symbol && indexed + i < symbol->extents.size(); ++i)
        extents[i] = symbol->extents[indexed + i];
    return extents;
}

// The size of a list in each dimension, 0 for one that no row written gives. Its rows must agree; a row
// that is an array of unknown size is left for the running program to compare. Empty after an error.
std::vector<std::int64_t> Sema::shapeOf(Expr& node) {
    if (node.kind != Expr::ArrayLit) {
        const std::vector<std::int64_t> extents = extentsOf(node);
        for (std::int64_t extent : extents) node.isUnproven = node.isUnproven || extent == 0;
        return extents;
    }
    std::vector<std::int64_t> lengths(1, static_cast<std::int64_t>(node.items.size()));
    for (Expr* slot : node.items) {
        const bool isText = slot->type && slot->type->scalar() == Type::charType() && slot->kind != Expr::ArrayLit;
        if (slot->kind == Expr::Blank || !slot->type || !slot->type->isArray() || isText) continue;
        const std::vector<std::int64_t> row = shapeOf(*slot);
        if (row.empty()) return row;
        node.isUnproven = node.isUnproven || slot->isUnproven;
        if (lengths.size() <= row.size()) lengths.resize(row.size() + 1, 0);
        for (std::vector<std::int64_t>::size_type i = 0; i < row.size(); ++i) {
            std::int64_t& known = lengths[i + 1];
            if (known && row[i] && known != row[i]) {
                diag_.error(slot->line, "The rows of a list must be equally long: one has " + decimal(known) + ", another " + decimal(row[i]));
                return std::vector<std::int64_t>();
            }
            if (!known) known = row[i];
        }
    }
    return lengths;
}

// What is put where numbers stand in rows has the size of what was there: a list is complete, with a
// comma for each entry left out, and an array is as large. 'extents' are the sizes there, none when the
// list makes the array.
std::vector<std::int64_t> Sema::checkShape(Expr& value, const std::vector<std::int64_t>& extents) {
    const std::vector<std::int64_t> lengths = shapeOf(value);
    bool isKnown = true, fits = true;
    for (std::vector<std::int64_t>::size_type i = 0; i < lengths.size() && i < extents.size(); ++i) {
        isKnown = isKnown && extents[i] != 0;
        fits = fits && (!extents[i] || !lengths[i] || extents[i] == lengths[i]);
    }
    const bool isList = value.kind == Expr::ArrayLit;
    if ((extents.empty() || value.isUnproven) && hasBareRows(value)) error("A row left out here has no length: write its commas");
    if (!fits && isList) error("A list of " + sizes(lengths) + " does not fill an array of " + sizes(extents) + ": write every entry, or its comma");
    else if (!fits) error("An array of " + sizes(lengths) + " cannot replace one of " + sizes(extents));
    if (isKnown) return lengths;
    if (isList) value.lengths = lengths;
    else value.isUnproven = true;
    return lengths;
}

void Sema::checkVar(Expr& node) {
    const Symbol* symbol = lookup(node.text);
    if (symbol) {
        node.symbol = symbol;
        node.type = symbol->type;
    } else if (isNamedConstant(node.text)) {
        node.isNamedConstant = true;
        node.realValue = namedConstant(node.text);
        node.type = Type::realType();
    } else {
        reportUndefined(node.text);
    }
}

void Sema::checkIndex(Expr& node) {
    const Type* base = typeOf(node.left);
    const Type* index = typeOf(node.right);
    if (!base) return;
    if (!base->isArray()) {
        error(base->spelling() + " cannot be indexed");
        return;
    }
    if (index && index != Type::intType()) error("An index must be int, not " + index->spelling());
    node.type = base->element;
}

void Sema::checkDim(Expr& node) {
    const Type* base = typeOf(node.left);
    const Type* axis = typeOf(node.right);
    if (base && !base->isArray()) error("'." + node.text + "' needs an array, not " + base->spelling());
    if (axis && axis != Type::intType()) error("Axis must be int, not " + axis->spelling());
    node.type = Type::intType();
}

void Sema::checkBinary(Expr& node) {
    const Type* left = typeOf(node.left);
    const Type* right = typeOf(node.right);
    if (!left || !right) return;

    const Type* const text = Type::text();
    const Type* const character = Type::charType();
    const std::string op = std::string("'") + Expr::spelling(node.op) + "'";

    if (node.op == Expr::Add && ((left == text && right == character) || (left == character && right == text))) {
        coerce(node.left, text);
        coerce(node.right, text);
        node.type = text;
        return;
    }
    if (left == text && right == text) {
        if (node.op == Expr::Add) { node.type = text; return; }
        node.type = Type::intType();
        if (node.op < Expr::Equal || node.op > Expr::GreaterEqual) error(op + " does not apply to strings");
        return;
    }

    const bool arrays = left->isArray() || right->isArray();
    const bool arithmetic = node.op <= Expr::Power;
    if (arrays || (arithmetic && (left == character || right == character))) {
        if (arrays) error(op + " needs scalars, got " + left->spelling() + " and " + right->spelling());
        else error(op + " does not apply to char");
        coerce(node.left, common(left, right));
        coerce(node.right, common(left, right));
        node.type = Type::intType();
        return;
    }

    const Type* operands = common(left, right);
    coerce(node.left, operands);
    coerce(node.right, operands);
    node.type = Expr::yieldsInt(node.op) ? Type::intType() : operands;
}

// A name is the program's own function first, then a borrowed library one,
// then a function declared with 'uses <...> = name(...)'.
void Sema::checkCall(Expr& node) {
    const Function* user = node.isQualified ? nullptr : program_->find(node.text);
    int which = -1;
    if (node.isQualified) which = findLibrary(node.text);
    else if (!user && program_->borrowedOn(node.text) != 0) which = findBuiltin(node.text);

    if (user && user->isPrelude && node.text == "readall" && node.items.size() < 2) {
        error("'readall' fills a table of text - page : readall(file)");
        return;
    }
    node.isOmitted = !isHosted_ && (user ? user->isPrelude : which >= 0 && isFiling(node.text));
    if (node.isOmitted && !saidNoFiles_) {
        warning("'" + node.text + "' and every other file call is left out: the C6747 has no files");
        saidNoFiles_ = true;
    }

    const char* refusal = nullptr;
    if (node.isQualified && which < 0) {
        error(notBorrowable(node.text));
        refusal = "";
    } else if (which >= 0 && !isHosted_ && !node.isOmitted && findLibrary(node.text) >= 0 && !builtin(which).c6xSymbol) {
        error("'" + node.text + "' is not in the C6747's runtime");
        refusal = "";
    }
    if (refusal) {
        for (Expr* argument : node.items) typeOf(argument);
        return;
    }

    if (which >= 0 && builtin(which).shape != Builtin::Typed) {
        checkLibraryCall(node, which);
        return;
    }

    const Prototype* proto = user ? &user->proto : nullptr;
    if (!proto && which >= 0) proto = &libraryPrototype(which);
    if (!proto) proto = program_->foreignNamed(node.text);
    if (!proto) {
        error("Unknown function '" + node.text + "'");
        for (Expr* argument : node.items) typeOf(argument);
        return;
    }
    node.callee = proto;
    checkArguments(node, *proto);
    node.type = proto->outputs.empty() ? nullptr : proto->outputs[0];
}

// sin(x), abs(n), len(a): the arguments decide between the int and the real form.
void Sema::checkLibraryCall(Expr& node, int which) {
    const Builtin& row = builtin(which);
    node.builtin = which;
    if (static_cast<int>(node.items.size()) != row.arity)
        error("'" + node.text + "' takes " + decimal(row.arity) + ", got " + count(node.items.size()));

    bool allInt = true;
    for (Expr* argument : node.items)
        if (typeOf(argument) != Type::intType()) allInt = false;

    if (row.shape == Builtin::Length) {
        const Type* given = node.items.empty() ? nullptr : node.items[0]->type;
        if (given && !given->isArray()) error("len() needs an array, got " + given->spelling());
        node.type = Type::intType();
        return;
    }
    node.type = row.shape == Builtin::IntOrReal && allInt ? Type::intType() : Type::realType();
    for (std::vector<Expr*>::size_type i = 0; i < node.items.size(); ++i) coerce(node.items[i], node.type);
}

void Sema::checkArguments(Expr& node, const Prototype& proto) {
    if (node.items.size() != proto.inputs.size())
        error("'" + node.text + "' takes " + count(proto.inputs.size()) + ", got " + count(node.items.size()));

    for (std::vector<Expr*>::size_type i = 0; i < node.items.size(); ++i) {
        const Type* given = typeOf(node.items[i]);
        if (i >= proto.inputs.size() || !given) continue;

        const Param& parameter = proto.inputs[i];
        if (!parameter.byReference && !parameter.type->isArray()) {
            if (proto.isBridged() && given == Type::realType() && parameter.type == Type::intType())
                error("Argument " + count(i + 1) + " of '" + node.text + "' is a real where an int crosses: int(...) says that it is cut");
            coerce(node.items[i], parameter.type);
            continue;
        }
        const Expr& argument = *node.items[i];
        const std::string which = "Argument " + count(i + 1) + " of '" + node.text + "'";
        if (parameter.byReference && argument.kind == Expr::Var) refuseConst(argument.text, "passed by reference");
        if (!argument.isAddressable() && !parameter.type->isArray()) error(which + " needs a variable");
        else if (given != parameter.type) error(which + " must be " + parameter.type->spelling());
        else if (proto.isBridged() && !argument.isAddressable()) foreign_.giveLiteral(proto, i);
        if (proto.isBridged()) foreign_.lend(line_, proto, parameter);
    }
}

}
