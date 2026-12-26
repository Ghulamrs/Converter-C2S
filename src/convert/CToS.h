#ifndef C2S_CONVERT_CTOS_H
#define C2S_CONVERT_CTOS_H

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../Options.h"
#include "../c/CAst.h"
#include "../s/Tree.h"

namespace c2s {

class Source;
class Diagnostics;

class CToS : public CVisitor {
public:
    CToS(const Source &source, Diagnostics &diagnostics,
         const Permissions &permissions = Permissions());

    std::unique_ptr<tree::Program> convert(CProgram &program);

    int beyondCount() const { return beyondCount_; }

    void visit(CIntLit &) override;
    void visit(CFloatLit &) override;
    void visit(CCharLit &) override;
    void visit(CStringLit &) override;
    void visit(CIdent &) override;
    void visit(CUnary &) override;
    void visit(CBinary &) override;
    void visit(CAssign &) override;
    void visit(CTernary &) override;
    void visit(CCall &) override;
    void visit(CIndex &) override;
    void visit(CMember &) override;
    void visit(CCast &) override;
    void visit(CSizeof &) override;
    void visit(CComma &) override;
    void visit(CExprStmt &) override;
    void visit(CEmpty &) override;
    void visit(CCompound &) override;
    void visit(CIf &) override;
    void visit(CWhile &) override;
    void visit(CDoWhile &) override;
    void visit(CFor &) override;
    void visit(CSwitch &) override;
    void visit(CCase &) override;
    void visit(CBreak &) override;
    void visit(CContinue &) override;
    void visit(CReturn &) override;
    void visit(CGoto &) override;
    void visit(CLabel &) override;
    void visit(CDeclStmt &) override;
    void visit(CBeyond &) override;

private:

    // Kept, where it used to be taken and dropped: what this class cannot express goes into the file as a #BEYOND marker, but what it *can* express with a difference has to be said out loud, and that is a diagnostic.
    Diagnostics &diagnostics_;

    struct Info {
        std::string sName;
        const tree::Type *type = nullptr;
        int rank = 0;
        bool isChar = false;
        std::vector<long long> extents;   // an array's sizes, where C gives them as numbers
        bool isConst = false;
        bool hasValue = false;            // a constant of int or char, worth 'value'
        long long value = 0;
        bool isGiven = false;             // its first value stands in its declaration
    };

    // What a function of the program takes and answers, for the chars that C passes as ints.
    struct Signature {
        bool returnsChar = false;
        std::vector<bool> takesChar;
    };

    enum class Place { File, Top, Static };   // where a declaration goes: a static local becomes a global

    void convertFunction(CFunctionDef &fn);
    void statement(CStmt &node);
    tree::ExprPtr expression(CExpr &node);
    void block(CStmt &node, tree::Block *into);
    void markBeyond(std::size_t offset, const std::string &reason);

    const tree::Type *scalarS(const CType &type, bool *lossy) const;
    // `asVariable` false for a function name: Shalimar 7.5.1 rule 3 takes a borrowed name away from a VARIABLE only - a program's own function may share the name and wins at the call.
    // So renaming a function for a borrow would be churn the reader has to reconcile against the C original.
    std::string rename(const std::string &name, bool asVariable = true);
    const Info *lookup(const std::string &name) const;
    void declareLocal(CDeclaration &decl, Place place);
    void declareEnum(const CType &type, std::size_t offset);
    tree::ExprPtr listFor(CInit &init, const Info &info, bool mayLeaveOut);
    bool isConstantList(CInit &init) const;
    long long longestText(CInit &init) const;
    long long countOf(CInit &init, const std::vector<long long> &extents, bool isChar) const;
    bool constantOf(CExpr &node, long long *value) const;
    bool isConstant(CExpr &node) const;
    tree::ExprPtr fitted(CExpr &node, bool toChar);
    void stepChar(CExpr &target, bool isAdd, CExpr &by, std::size_t offset);
    bool isPure(CExpr &node) const;

    void flushLifted();
    std::string mintLiftTemp(const tree::Type *type);
    bool lowerShortCircuit(CBinary &node);
    bool canLift_ = false;
    bool liftable_ = false;
    std::vector<tree::StmtPtr> lifted_;

    std::vector<std::pair<std::string, const tree::Type *> > liftTemps_;
    bool isCharContext(CExpr &other) const;

    bool isArrayValued(CExpr &node) const;
    bool isCharValued(CExpr &node) const;
    tree::ExprPtr charWrap(tree::ExprPtr value);
    tree::ExprPtr intWrap(tree::ExprPtr value);
    void lowerPrintf(CCall &call);

    std::string printFunction(const std::string &format,
                              const std::vector<tree::Param> &params,
                              tree::Block body, int line);

    bool lowerCountingFor(CFor &node, std::string *escapedCounter);
    bool counterEscapes(CFor &node, const std::string &name) const;

    bool isFileScope(const std::string &name) const;

    struct SwitchTemps {
        std::string selector;
        std::string entry;
        std::string done;
    };

    struct SwitchArm {
        std::vector<tree::ExprPtr> values;
        bool isDefault = false;
        std::vector<CStmt *> body;
        std::size_t offset = 0;
    };
    void lowerSwitch(CSwitch &node);

    void lowerFallingSwitchArms(CSwitch &node, const SwitchTemps &names,
                                std::vector<SwitchArm> &arms,
                                const std::vector<bool> &terminates,
                                bool wrapped);

    void closeSwitchWrapper(CSwitch &node, bool needsWrapper,
                            tree::Block *outerBlock,
                            tree::Block &wrapped);
    bool lowerTernaryReturn(CTernary &top, std::size_t offset,
                            tree::Block *into);
    bool returnArm(CExpr &value, std::size_t offset, tree::Block *into);
    void hoistDeclarations(CStmt &node, tree::Block *top);
    void convertTopDeclaration(CDeclaration &decl);
    std::size_t declOffset(CDeclaration &decl) const;
    int lineOf(std::size_t offset) const;
    std::vector<std::string> sourceLinesAt(std::size_t offset) const;

    const Source &source_;

    Permissions permissions_;

    std::unique_ptr<tree::Program> program_;
    tree::Block *block_ = nullptr;
    tree::ExprPtr expr_;
    bool currentIsMain_ = false;

    bool currentReturnsChar_ = false;
    CFunctionDef *currentFn_ = nullptr;
    int loopDepth_ = 0;

    std::vector<std::map<std::string, Info>> scopes_;

    std::map<std::size_t, Info> hoisted_;

    std::map<std::size_t, SwitchTemps> switchTemps_;
    // Folds `int r` + `r : 0` back into `int r : 0`, but only for the leading statements of a function, the only ones that run exactly once at entry the way a declaration's initialiser does.
    void foldOpeningAssignments(tree::Block &body);

    std::set<std::string> usedNames_;
    std::set<std::string> knownFunctions_;
    std::set<std::string> lastingNames_;   // of static locals, which are globals in Shalimar
    std::map<std::string, Signature> signatures_;
    int blockDepth_ = 0;

    // The library names this file will borrow, collected BEFORE anything is renamed: `uses` is per FILE and a C local is per function, so a `sqrt()` call anywhere takes the name from every variable (BorrowScan in CToS.cpp).
    std::set<std::string> willBorrow_;

    std::map<std::string, std::string> printFunctions_;
    int printCount_ = 0;
    int beyondCount_ = 0;
    int tempCount_ = 0;
};

}

#endif
