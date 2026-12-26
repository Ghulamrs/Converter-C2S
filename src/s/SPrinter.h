#ifndef C2S_S_SPRINTER_H
#define C2S_S_SPRINTER_H

#include <string>
#include <vector>

#include "Tree.h"

namespace c2s {

class SPrinter : public tree::NodeVisitor {
public:
    SPrinter();

    std::string print(tree::Program &program);

    std::string printExpr(tree::Expr &expr);

    /// The source line each printed line came from, indexed by printed line minus one; valid after `print`, 0 where no statement owns the line, and the numbers are the input's (CLAUDE.md, "The line map").
    const std::vector<int> &lineMap() const { return map_; }

    static std::string spellReal(double value);

    void visit(tree::IntLit &) override;
    void visit(tree::RealLit &) override;
    void visit(tree::Var &) override;
    void visit(tree::Convert &) override;
    void visit(tree::Binary &) override;
    void visit(tree::Declare &) override;
    void visit(tree::Assign &) override;
    void visit(tree::CompoundAssign &) override;
    void visit(tree::Print &) override;
    void visit(tree::If &) override;
    void visit(tree::While &) override;
    void visit(tree::For &) override;
    void visit(tree::Break &) override;
    void visit(tree::Continue &) override;
    void visit(tree::Call &) override;
    void visit(tree::Return &) override;
    void visit(tree::MultiAssign &) override;
    void visit(tree::CallStmt &) override;
    void visit(tree::StrLit &) override;
    void visit(tree::ArrayLit &) override;
    void visit(tree::Blank &) override;
    void visit(tree::Index &) override;
    void visit(tree::Dim &) override;
    void visit(tree::Precision &) override;

private:

    enum Tier {
        TierOr = 1,
        TierAnd = 2,
        TierComparison = 3,
        TierAdditive = 4,
        TierMultiplicative = 5,
        TierPower = 6,
        TierPrimary = 7
    };

    static Tier tierOf(tree::Binary::Op op);

    void expr(tree::Expr &node, int floor);
    void statement(tree::Stmt &node);
    void block(tree::Block &body);
    void functionBody(tree::Block &body);
    void functionHeader(const tree::Prototype &proto);
    void declare(tree::Declare &node);

    void indent();
    void line(const std::string &text);

    void sync();

    std::string out_;
    int depth_;

    // The map, and the two pieces of bookkeeping that fill it: how far into
    // out_ the newlines have been counted, and which source line the text
    // being written now belongs to.
    std::vector<int> map_;
    std::size_t scanned_;
    int mapLine_;

    int floor_;
};

}

#endif
