#ifndef C2S_CONVERT_STOC_H
#define C2S_CONVERT_STOC_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../s/SFrontEnd.h"
#include "Facts.h"

namespace c2s {

class Diagnostics;

// Writes a checked Shalimar program as C. An array keeps its shape: a table is a C table where it is declared, and
// a pointer to its first value with its sizes beside it where a function takes it. What C has no form for is marked
// where it stands and counted.
class SToC {
public:
    SToC(const Reading &reading, Diagnostics &diagnostics);

    std::string convert(bool withIncludes);

    int beyondCount() const { return beyondCount_; }

private:
    // C text, and how tightly it holds together: an operand looser than its place wants parentheses.
    enum Tier { Comma, Assigning, Choice, BitOr, BitAnd, Equality, Relation, Sum, Product, Prefix, Postfix };

    struct Text {
        std::string text;
        Tier tier = Postfix;
        bool isFixed = false;   // a literal, a constant or a size: the same whenever it is read
    };

    struct Variable {
        std::string name;
        std::vector<std::string> sizes;
        bool isTable = false;      // a C array of its own, rather than a pointer to one
        bool isPointer = false;    // a scalar taken by reference
    };

    // An array, or a row of one, as C hands it on: where its values begin, and its sizes.
    struct View {
        Text data;
        std::vector<std::string> sizes;
        const shalimar::Type *type = nullptr;
        bool isEnded = false;      // a text known to have its end mark
        std::function<View(const std::string &)> row;
    };

    const Reading &reading_;
    Diagnostics &diagnostics_;
    Facts facts_;

    std::string out_;
    int depth_ = 0;
    int beyondCount_ = 0;
    int names_ = 0;
    int line_ = 0;
    const shalimar::Stmt *statement_ = nullptr;

    std::map<const shalimar::Symbol *, Variable> variables_;
    std::map<const shalimar::Symbol *, double> constants_;
    std::vector<std::set<std::string>> scopes_;
    std::set<std::string> functionNames_;

    const shalimar::Function *function_ = nullptr;
    std::vector<std::string> tops_;      // declarations for the top of the function being written
    std::vector<std::string> before_;    // what must be done before the statement or value being written
    std::vector<std::string> beyond_;    // why the statement being written has no C form
    bool makesText_ = false;             // the statement being written makes a text that is given back after it
    bool functionMakesText_ = false;
    bool isGathering_ = false;           // what is done goes to before_, to stand inside an expression

    std::set<std::string> helpers_;
    std::set<std::string> includes_;
    std::vector<std::string> foreignHeaders_;
    std::set<std::string> beyondC90_;    // declarations of library functions that C90's headers do not have

    // Program
    std::string prototype(const shalimar::Function &function);
    void function(const shalimar::Function &function);
    std::string globals();
    std::string framed(const std::string &heading, const std::string &body);
    static const char *scalar(const shalimar::Type *type);
    std::string nameFor(const std::string &name, const shalimar::Expr *initial);
    std::string fresh(const std::string &stem);
    std::string temporary(const char *type);

    // Statements
    void line(const std::string &text);
    void act(const std::string &work);
    void open(const std::string &heading);
    void close();
    void flush();
    void giveBack();
    void mark(int line);
    void refuse(const std::string &why) { beyond_.push_back(why); }
    void block(const shalimar::Block &body);
    void statement(const shalimar::Stmt &node);
    void declare(const shalimar::Stmt &node);
    void declareArray(const shalimar::Stmt &node);
    void create(const shalimar::Stmt &node);
    void assign(const shalimar::Stmt &node);
    void compoundAssign(const shalimar::Stmt &node);
    void multiAssign(const shalimar::Stmt &node);
    void callStatement(const shalimar::Stmt &node);
    void print(const shalimar::Stmt &node);
    void branches(const shalimar::Stmt &node);
    void inner(const shalimar::Block &body);
    void whileLoop(const shalimar::Stmt &node);
    void forLoop(const shalimar::Stmt &node);
    void realLoop(const shalimar::Stmt &node);
    void returns(const shalimar::Stmt &node);
    std::string conditionHere(const shalimar::Expr &node);
    bool isSteady(const shalimar::Expr &expr, const shalimar::Stmt &loop) const;

    // Values
    Text value(const shalimar::Expr &node);
    Text loose(const shalimar::Expr &node);
    Text place(const shalimar::Expr &node, bool isSaved);
    Text index(const shalimar::Expr &node);
    Text binary(const shalimar::Expr &node);
    Text convert(const shalimar::Expr &node);
    Text dimension(const shalimar::Expr &node);
    Text settled(Text given, const shalimar::Type *type, bool isSaved);
    Text narrowed(const Text &given, const shalimar::Type *from, const shalimar::Type *to);
    std::vector<Text> operands(const std::vector<const shalimar::Expr *> &nodes, bool areLoose);
    Text helper(const std::string &name, const std::vector<std::string> &arguments);
    std::string placeText() const;
    bool constant(const shalimar::Expr &node, double &value) const;
    static Text constantText(double value, const shalimar::Type *type);
    static Text integer(long long value);
    static std::string within(const Text &text, Tier tier);
    static Text fixed(const std::string &text) { Text t; t.text = text; t.isFixed = true; return t; }
    static Text text(const std::string &text, Tier tier) { Text t; t.text = text; t.tier = tier; return t; }

    // Calls
    Text call(const shalimar::Expr &node, const std::vector<std::string> *outputs);
    void borrow(const std::string &name);
    Text libraryCall(const shalimar::Expr &node);
    Text typedCall(const shalimar::Expr &node, const std::vector<std::string> *outputs);
    Text preludeCall(const shalimar::Expr &node);
    Text foreignCall(const shalimar::Expr &node);
    std::vector<std::string> argumentsOf(const shalimar::Expr &node);
    void refuseRows(const shalimar::Expr &node);
    View argumentView(const shalimar::Expr &item, bool isLate, bool isWritten);

    // Arrays and texts
    View view(const shalimar::Expr &node, bool isSaved);
    View listView(const shalimar::Expr &list, bool isKept);
    View rowOf(const Variable &variable, const shalimar::Type *type, const std::vector<std::string> &indexes);
    static std::string offsetOf(const Variable &variable, const std::vector<std::string> &indexes);
    static const shalimar::Expr *unravel(const shalimar::Expr &node, std::vector<const shalimar::Expr *> &indexes);
    std::vector<std::string> indexTexts(const std::vector<const shalimar::Expr *> &nodes, bool isSaved);
    std::string ended(const shalimar::Expr &node);
    std::string endedView(const View &given);
    bool shapeOf(const shalimar::Expr &value, std::vector<long long> &sizes, bool &isUneven);
    bool isConstantList(const shalimar::Expr &list) const;
    std::string braces(const shalimar::Expr *list, const shalimar::Type *type, const std::vector<long long> &sizes, std::vector<long long>::size_type axis);
    void store(const View &into, const shalimar::Expr *value);
    void copy(const View &into, const View &from);
    void clear(const View &into);
    static std::string product(const std::vector<std::string> &sizes, std::vector<std::string>::size_type from, std::vector<std::string>::size_type to);
    static bool isNumber(const std::string &size) { return !size.empty() && size.find_first_not_of("0123456789") == std::string::npos; }
};

}

#endif
