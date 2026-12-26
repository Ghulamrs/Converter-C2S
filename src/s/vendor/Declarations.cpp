// Declarations.cpp - 2026-12-25 - G. R. Akhtar
// The checks of foreign declarations that need no C or C++ compiler. The rest is the bridge's.
// ISO C++14.
#include "Declarations.h"
#include "Text.h"

#include <set>

namespace shalimar {

namespace {

// Whether every row of a braced table of text is written out, and as long as the others.
bool hasEvenRows(const Expr& table, std::vector<Expr*>::size_type& length) {
    for (const Expr* row : table.items) {
        if (row->kind == Expr::Blank) continue;
        const bool isList = row->kind == Expr::ArrayLit;
        if (!isList && row->kind != Expr::StrLit) return false;
        if (isList && row->type && row->type->rank() > 1) {
            if (!hasEvenRows(*row, length)) return false;
            continue;
        }
        const std::vector<Expr*>::size_type here = isList ? row->items.size() : row->text.size() + 1;
        if (length && here != length) return false;
        length = here;
    }
    return true;
}

}

void Declarations::check(Program& program) {
    std::set<std::string> declared;
    for (Prototype& f : program.foreign) {
        if (program.find(f.name) || !declared.insert(f.name).second)
            diag_.error(f.line, "'" + f.name + "' is already a function of this program; wrap the foreign one in a function of another name");
        if (program.borrowedOn(f.name))
            diag_.error(f.line, "'" + f.name + "' is borrowed from the library already; wrap the foreign one in a function of another name");
        std::vector<Taken> taken;
        checkCounts(f, taken);
        functions_.emplace_back(f);
        functions_.back().taken = taken;
        for (const Taken& input : taken)
            if (input.type->rank() > 2)
                diag_.error(f.line, "'" + input.name + "' has " + decimal(input.type->rank()) + " dimensions; C and C++ are given at most two");
    }
}

// v[n]: real - after v the function takes n, the count of v; or elsewhere, where n: int is written. A call
// leaves it out: only the array knows its true length.
void Declarations::checkCounts(Prototype& f, std::vector<Taken>& taken) {
    std::set<std::string> names;
    for (const Param& input : f.inputs)
        if (!names.insert(input.name).second)
            diag_.error(f.line, "'" + input.name + "' names two parameters of '" + f.name + "'");
    for (const Param& input : f.inputs) {
        taken.emplace_back(input);
        for (const std::string& count : input.counts) {
            if (count.empty() || !names.insert(count).second) continue;
            Param counter;
            counter.name = count;
            counter.type = Type::intType();
            taken.emplace_back(counter);
        }
    }
    for (const Param& input : f.inputs)
        for (const std::string& count : input.counts) {
            if (count.empty()) continue;
            const std::string which = "'" + input.name + "[" + count + "]'";
            Taken* counter = nullptr;
            for (Taken& other : taken)
                if (other.name == count && other.type == Type::intType() && !other.byReference) counter = &other;
            if (!counter) diag_.error(f.line, which + ": '" + count + "' is not an int parameter of '" + f.name + "'");
            else if (counter->isCount) diag_.error(f.line, which + ": '" + count + "' counts another dimension already, and the two may differ");
            else counter->isCount = true;
        }
    f.inputs.clear();
    for (const Taken& input : taken)
        if (!input.isCount) f.inputs.push_back(input);
}

void Declarations::lend(int line, const Prototype& f, const Param& parameter) {
    if (parameter.type == Type::arrayOf(Type::text()) && !parameter.counts[1].empty()) lent_.push_back(Lent{line, f.name});
}

void Declarations::giveLiteral(const Prototype& f, std::vector<Param>::size_type which) {
    const std::string name = f.inputs[which].name;
    for (ForeignFunction& declared : functions_)
        for (Taken& taken : declared.taken)
            if (declared.name == f.name && taken.name == name) taken.isLiteral = true;
}

void Declarations::madeFrom(int line, const Expr& list) {
    std::vector<Expr*>::size_type length = 0;
    if (list.type->rank() > 1 && list.type->scalar() == Type::charType() && !hasEvenRows(list, length)) unevenText(line);
}

void Declarations::unevenText(int line) {
    if (!isUneven_) unevenLine_ = line;
    isUneven_ = true;
}

void Declarations::checkTables() {
    if (!isUneven_) return;
    const std::string where = unevenLine_ ? "line " + diag_.place(unevenLine_) : "readall";
    for (const Lent& lent : lent_)
        diag_.error(lent.line, "'" + lent.function + "' is given one count for all rows, and " + where +
                                   " may leave rows of text with different lengths");
}

}
