#ifndef C2S_CONVERT_FACTS_H
#define C2S_CONVERT_FACTS_H

#include <map>
#include <set>
#include <vector>

#include "../s/vendor/Ast.h"

namespace c2s {

// What a program does to its variables, found before any C is written: which functions change what they are
// given, which calls must keep their place among others, and where an array is written or measured.
class Facts {
public:
    explicit Facts(const shalimar::Program &program);

    // Whether working out 'expr' changes anything, or reads or writes anything outside the program.
    bool hasEffects(const shalimar::Expr *expr) const;

    // Whether 'callee' may write into its array or reference input 'which'.
    bool writes(const shalimar::Prototype &callee, std::vector<shalimar::Param>::size_type which) const;

    // Whether 'callee' hands its input 'which' to readall, whose rows are each as long as the line read.
    bool fillsRows(const shalimar::Prototype &callee, std::vector<shalimar::Param>::size_type which) const;

    // Whether 'symbol' is given a value, whole or in part, inside 'loop'.
    bool isWrittenIn(const shalimar::Stmt &loop, const shalimar::Symbol *symbol) const;

    // Whether, once 'statement' has run, the size of some dimension of 'symbol' from 'axis' on is asked for or relied on.
    bool isMeasuredAfter(const shalimar::Stmt &statement, const shalimar::Symbol *symbol, int axis) const;

    // A row of numbers assigned to a row is one row under two names. Whether the program could tell it from a copy.
    bool showsSharing(const shalimar::Stmt &statement) const;

    // Whether some char is put into a text by itself, so that a text may be full, without an end mark.
    bool fillsTexts() const { return fillsTexts_; }

    static const shalimar::Symbol *baseOf(const shalimar::Expr *expr);

private:
    struct Event {
        enum Kind { Write, Measure, Share, Make, Fill };

        Kind kind;
        const shalimar::Symbol *symbol;
        int axis = 0;                         // Measure: the first dimension relied on
        int at = 0;
        const shalimar::Stmt *statement = nullptr;
        const shalimar::Symbol *source = nullptr;   // Share: whose row it was
        std::vector<const shalimar::Stmt *> loops;
    };

    struct Story {
        const shalimar::Function *function = nullptr;
        bool hasEffects = false;
        std::vector<Event> events;
        std::vector<bool> writes;             // by input
        std::vector<bool> fills;              // by input: a table whose rows readall makes
        std::vector<int> measures;            // by input: the first dimension relied on, or -1
    };

    std::map<const shalimar::Prototype *, Story> stories_;
    Story *story_ = nullptr;
    const shalimar::Stmt *statement_ = nullptr;
    std::vector<const shalimar::Stmt *> loops_;
    int at_ = 0;
    bool fillsTexts_ = false;

    void add(Event::Kind kind, const shalimar::Symbol *symbol, int axis = 0, const shalimar::Symbol *source = nullptr);
    void measure(const shalimar::Expr *array, int axis);
    void visit(const shalimar::Expr *expr);
    void visit(const shalimar::Block &body);
    void visit(const shalimar::Stmt &statement);
    void visitCall(const shalimar::Expr &call);
    void shareRows(const shalimar::Symbol *target, const shalimar::Expr &value);
    void summarise();

    const Story *storyOf(const shalimar::Stmt &statement, const Event **event, Event::Kind kind) const;
    static bool follows(const Event &later, const Event &earlier, const Story &story);
};

}

#endif
