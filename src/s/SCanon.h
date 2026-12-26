#ifndef C2S_S_SCANON_H
#define C2S_S_SCANON_H

#include <string>

#include "SFrontEnd.h"

namespace c2s {

// Writes a program again from its tree as it was parsed: the same program, laid out one way, without its comments.
class SCanon {
public:
    explicit SCanon(const Reading &reading) : reading_(reading) {}

    std::string print();

    static std::string quoted(const std::string &text);
    static std::string quoted(unsigned char c);

private:
    const Reading &reading_;
    std::string out_;
    int depth_ = 0;

    void line(const std::string &text);
    void head(const shalimar::Prototype &proto);
    void block(const shalimar::Block &body);
    void statement(const shalimar::Stmt &node);
    std::string expr(const shalimar::Expr &node, int floor = 0) const;
    std::string list(const std::vector<shalimar::Expr *> &items) const;
};

}

#endif
