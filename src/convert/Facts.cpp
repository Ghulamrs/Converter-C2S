#include "Facts.h"

#include <algorithm>
#include <string>

#include "../s/vendor/Library.h"

namespace c2s {

using namespace shalimar;

namespace {

// The library functions that do something, or answer differently from call to call.
bool isActive(const std::string &name) {
    for (const char *each : {"_Exit", "abort", "clock", "exit", "feclearexcept", "fegetround", "fesetround", "fetestexcept", "getchar", "getenv",
                             "mblen", "perror", "putchar", "puts", "raise", "rand", "remove", "rename", "setlocale", "srand", "strerror", "system",
                             "time", "open", "create", "read", "write", "close"})
        if (name == each) return true;
    return false;
}

int indexesOf(const Expr *expr) {
    int count = 0;
    for (; expr->kind == Expr::Index; expr = expr->left) ++count;
    return count;
}

bool isWithin(const std::vector<const Stmt *> &loops, const Stmt *loop) {
    return std::find(loops.begin(), loops.end(), loop) != loops.end();
}

}

const Symbol *Facts::baseOf(const Expr *expr) {
    while (expr->kind == Expr::Index) expr = expr->left;
    return expr->kind == Expr::Var ? expr->symbol : nullptr;
}

// Each round learns from what the last one found of the functions called; what is known only grows.
Facts::Facts(const Program &program) {
    for (const Function *function : program.functions) {
        Story &story = stories_[&function->proto];
        story.function = function;
        story.writes.assign(function->proto.inputs.size(), false);
        story.fills.assign(function->proto.inputs.size(), false);
        story.measures.assign(function->proto.inputs.size(), -1);
    }
    for (std::vector<Function *>::size_type round = 0; round <= program.functions.size() + 1; ++round) {
        for (const Function *function : program.functions) {
            story_ = &stories_[&function->proto];
            story_->events.clear();
            at_ = 0;
            for (const Symbol *parameter : function->params) add(Event::Make, parameter);
            visit(function->body);
            summarise();
        }
    }
    story_ = nullptr;
}

void Facts::summarise() {
    const std::vector<const Symbol *> &params = story_->function->params;
    for (const Event &event : story_->events) {
        if (event.kind == Event::Make) continue;
        if (event.symbol->isGlobal && event.kind != Event::Measure && event.kind != Event::Fill) story_->hasEffects = true;
        for (std::vector<const Symbol *>::size_type i = 0; i < params.size(); ++i) {
            if (params[i] != event.symbol) continue;
            const bool isShared = params[i]->isReference || params[i]->type->isArray();
            if (event.kind == Event::Fill) {
                story_->fills[i] = true;
            } else if (event.kind == Event::Measure) {
                if (story_->measures[i] < 0 || event.axis < story_->measures[i]) story_->measures[i] = event.axis;
            } else if (isShared) {
                story_->writes[i] = true;
                story_->hasEffects = true;
            }
        }
    }
}

void Facts::add(Event::Kind kind, const Symbol *symbol, int axis, const Symbol *source) {
    if (!symbol || !story_) return;
    Event event;
    event.kind = kind;
    event.symbol = symbol;
    event.axis = axis;
    event.source = source;
    event.at = ++at_;
    event.statement = statement_;
    event.loops = loops_;
    story_->events.push_back(event);
}

void Facts::measure(const Expr *array, int axis) { add(Event::Measure, baseOf(array), indexesOf(array) + axis); }

void Facts::visit(const Expr *expr) {
    if (!expr) return;
    visit(expr->left);
    visit(expr->right);
    for (const Expr *item : expr->items) visit(item);
    if (expr->kind == Expr::Dim) measure(expr->left, expr->right->kind == Expr::IntLit ? static_cast<int>(expr->right->intValue) : 0);
    if (expr->kind == Expr::Call) visitCall(*expr);
}

void Facts::visitCall(const Expr &call) {
    if (call.builtin >= 0) {
        if (builtin(call.builtin).shape == Builtin::Length) measure(call.items[0], 0);
        return;
    }
    if (!call.callee) return;
    const std::map<const Prototype *, Story>::const_iterator found = stories_.find(call.callee);
    if (found == stories_.end()) {
        if (hasEffects(&call) && story_) story_->hasEffects = true;
    } else if (found->second.hasEffects) {
        story_->hasEffects = true;
    }
    for (std::vector<Expr *>::size_type i = 0; i < call.items.size(); ++i) {
        const Expr *argument = call.items[i];
        if (!baseOf(argument)) continue;
        const Param &input = call.callee->inputs[i];
        if (!input.byReference && !input.type->isArray()) continue;
        if (fillsRows(*call.callee, i)) add(Event::Fill, baseOf(argument));
        if (writes(*call.callee, i)) add(Event::Write, baseOf(argument));
        if (input.type->isArray() && call.callee->isBridged()) measure(argument, 0);
        if (found != stories_.end() && !found->second.function->isPrelude && found->second.measures[i] >= 0) measure(argument, found->second.measures[i]);
        if (argument->kind == Expr::Index && argument->type == Type::charType()) fillsTexts_ = true;
        if (call.callee->isBridged() && input.type->scalar() == Type::charType()) fillsTexts_ = true;
    }
}

void Facts::visit(const Block &body) {
    for (const Stmt *statement : body) visit(*statement);
}

// The rows of 'value' that are arrays with names become rows of 'target' itself.
void Facts::shareRows(const Symbol *target, const Expr &value) {
    if (value.kind == Expr::ArrayLit) {
        for (const Expr *item : value.items) shareRows(target, *item);
    } else if (value.type && value.type->isArray() && value.type->scalar() != Type::charType() && baseOf(&value)) {
        add(Event::Share, target, 0, baseOf(&value));
    }
}

void Facts::visit(const Stmt &statement) {
    statement_ = &statement;
    for (const Expr *each : {statement.start, statement.end, statement.step, statement.target, statement.value}) visit(each);
    for (const Expr *each : statement.items) visit(each);
    for (const Branch &branch : statement.branches) visit(branch.condition);

    switch (statement.kind) {
    case Stmt::Declare:
        add(Event::Make, statement.symbol);
        if (statement.type == Type::text() && statement.value && statement.value->kind == Expr::ArrayLit) fillsTexts_ = true;
        break;
    case Stmt::Assign: {
        const Expr &target = *statement.target;
        const Symbol *base = baseOf(&target);
        if (statement.creates) add(Event::Make, base);
        const bool isRow = target.kind == Expr::Index && target.type->isArray();
        const bool isText = target.type->scalar() == Type::charType();
        if (target.kind == Expr::Index && target.type == Type::charType()) fillsTexts_ = true;
        if ((isRow || statement.creates) && !isText) shareRows(base, *statement.value);
        if (!isRow || isText) {
            if (!statement.creates || !target.type->isArray()) add(Event::Write, base);
            if (target.type->isArray() && !statement.creates) measure(&target, target.type->rank() - 1);
        }
        break;
    }
    case Stmt::CompoundAssign:
        add(Event::Write, baseOf(statement.target));
        if (statement.target->type->isArray()) measure(statement.target, 0);
        break;
    case Stmt::MultiAssign:
        for (const Symbol *symbol : statement.symbols) add(Event::Write, symbol);
        break;
    default:
        break;
    }
    if (statement.kind == Stmt::Print) story_->hasEffects = true;

    const bool isLoop = statement.kind == Stmt::For || statement.kind == Stmt::While;
    if (isLoop) {
        loops_.push_back(&statement);
        visit(statement.value);   // a condition is worked out in every pass
    }
    if (statement.kind == Stmt::For) add(Event::Make, statement.symbol);
    for (const Branch &branch : statement.branches) visit(branch.body);
    visit(statement.body);
    if (isLoop) loops_.pop_back();
}

bool Facts::hasEffects(const Expr *expr) const {
    if (!expr) return false;
    if (hasEffects(expr->left) || hasEffects(expr->right)) return true;
    for (const Expr *item : expr->items)
        if (hasEffects(item)) return true;
    if (expr->kind != Expr::Call || expr->builtin >= 0 || !expr->callee) return false;
    const std::map<const Prototype *, Story>::const_iterator found = stories_.find(expr->callee);
    if (found != stories_.end()) return found->second.hasEffects;
    return expr->callee->isBridged() || isActive(expr->text);
}

bool Facts::writes(const Prototype &callee, std::vector<Param>::size_type which) const {
    const std::map<const Prototype *, Story>::const_iterator found = stories_.find(&callee);
    if (found != stories_.end()) return found->second.writes[which];
    if (callee.isBridged()) return true;
    return which + 1 == callee.inputs.size() && (callee.name == "shm_c_getenv" || callee.name == "shm_c_strerror" || callee.name == "shm_c_setlocale");
}

bool Facts::fillsRows(const Prototype &callee, std::vector<Param>::size_type which) const {
    const std::map<const Prototype *, Story>::const_iterator found = stories_.find(&callee);
    if (found == stories_.end()) return false;
    return found->second.fills[which] || (found->second.function->isPrelude && callee.name == "readall" && which == 1);
}

bool Facts::isWrittenIn(const Stmt &loop, const Symbol *symbol) const {
    for (const std::pair<const Prototype *const, Story> &each : stories_) {
        for (const Event &event : each.second.events)
            if (event.kind == Event::Write && event.symbol == symbol && isWithin(event.loops, &loop)) return true;
    }
    return false;
}

const Facts::Story *Facts::storyOf(const Stmt &statement, const Event **event, Event::Kind kind) const {
    for (const std::pair<const Prototype *const, Story> &each : stories_) {
        for (const Event &candidate : each.second.events) {
            if (candidate.statement != &statement || candidate.kind != kind) continue;
            *event = &candidate;
            return &each.second;
        }
    }
    return nullptr;
}

// Later in the text, or in a loop that comes round to it again - unless the loop makes the array anew.
bool Facts::follows(const Event &later, const Event &earlier, const Story &story) {
    if (later.at > earlier.at) return true;
    const std::vector<const Stmt *> *made = nullptr;
    for (const Event &event : story.events)
        if (event.kind == Event::Make && event.symbol == later.symbol) made = &event.loops;
    for (const Stmt *loop : earlier.loops)
        if (isWithin(later.loops, loop) && !(made && isWithin(*made, loop))) return true;
    return false;
}

bool Facts::isMeasuredAfter(const Stmt &statement, const Symbol *symbol, int axis) const {
    for (const std::pair<const Prototype *const, Story> &each : stories_) {
        const Story &story = each.second;
        const Event *here = nullptr;
        for (const Event &event : story.events)
            if (event.statement == &statement) here = &event;
        for (const Event &event : story.events) {
            if (event.kind != Event::Measure || event.symbol != symbol || event.axis < axis) continue;
            if (event.statement != &statement && (!here || follows(event, *here, story))) return true;
        }
    }
    return false;
}

bool Facts::showsSharing(const Stmt &statement) const {
    const Event *shared = nullptr;
    const Story *story = storyOf(statement, &shared, Event::Share);
    if (!story) return false;

    std::set<const Symbol *> group = {shared->symbol, shared->source};
    for (bool isGrowing = true; isGrowing;) {
        const std::set<const Symbol *>::size_type before = group.size();
        for (const Event &event : story->events) {
            if (event.kind != Event::Share || (!group.count(event.symbol) && !group.count(event.source))) continue;
            group.insert(event.symbol);
            group.insert(event.source);
        }
        isGrowing = group.size() != before;
    }

    const std::vector<const Symbol *> &params = story->function->params;
    const bool isMain = story->function->proto.name == "main";
    const auto outlives = [&](const Symbol *symbol) {
        return (symbol->isGlobal && !isMain) || std::find(params.begin(), params.end(), symbol) != params.end();
    };
    if (outlives(shared->symbol) && outlives(shared->source)) return true;

    for (const Symbol *symbol : group) {
        for (const std::pair<const Prototype *const, Story> &each : stories_) {
            for (const Event &event : each.second.events) {
                if (event.kind != Event::Write || event.symbol != symbol) continue;
                if (&each.second != story || follows(event, *shared, *story)) return true;
            }
        }
    }
    return false;
}

}
