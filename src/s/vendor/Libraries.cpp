// Libraries.cpp - 2026-12-26 - G. R. Akhtar
// Follows the calls from the program's own file. A name means the function of the file that calls it, then
// the program's, then any library's; two libraries that both have it are left for Sema to refuse.
// ISO C++14.
#include "Libraries.h"

#include <algorithm>
#include <set>

namespace shalimar {

namespace {

class Reach {
public:
    Reach(Program& program, const Source& source) : program_(program), source_(source) { enter(0); }

    void follow() {
        while (!calls_.empty()) {
            const Call call = calls_.back();
            calls_.pop_back();
            if (!answeredBy(call, call.unit) && !(call.unit != 0 && answeredBy(call, 0)))
                for (int unit : units_) answeredBy(call, unit);
        }
    }

    void leaveOutTheRest() {
        std::vector<Function*> functions;
        std::vector<Stmt*> globals;
        std::vector<Program::Entry> order;
        for (const Program::Entry& entry : program_.order) {
            if (entry.isFunction) {
                Function* const function = program_.functions[entry.index];
                if (!kept_.count(function)) continue;
                order.emplace_back(true, functions.size());
                functions.push_back(function);
            } else {
                Stmt* const global = program_.globals[entry.index];
                if (!isEntered(global->line)) continue;
                order.emplace_back(false, globals.size());
                globals.push_back(global);
            }
        }
        program_.functions.swap(functions);
        program_.globals.swap(globals);
        program_.order.swap(order);
        keepEntered(program_.borrowed);
        keepEntered(program_.foreign);
    }

    std::vector<std::string> libraries() const {
        std::vector<std::string> names;
        for (std::vector<int>::size_type i = 0; i < source_.files.size(); ++i)
            if (source_.units[i] != 0 && entered_.count(source_.units[i])) names.push_back(Source::leaf(source_.files[i]));
        return names;
    }

private:
    struct Call {
        std::string name;
        int         unit;
    };

    Program&                  program_;
    const Source&             source_;
    std::vector<Call>         calls_;
    std::set<const Function*> kept_;
    std::set<int>             entered_;
    std::set<int>             units_ = {source_.units.begin(), source_.units.end()};

    int  unitOf(int line) const { return source_.units[source_.at(line).file]; }
    bool isEntered(int line) const { return entered_.count(unitOf(line)) != 0; }

    template <typename Declared> void keepEntered(std::vector<Declared>& declared) {
        declared.erase(std::remove_if(declared.begin(), declared.end(), [this](const Declared& each) { return !isEntered(each.line); }),
                       declared.end());
    }

    void add(const std::vector<std::string>& names, int unit) {
        for (const std::string& name : names) calls_.push_back({name, unit});
    }

    // The program's own file is there whole; a library's globals come with the first function taken from it.
    void enter(int unit) {
        if (!entered_.insert(unit).second) return;
        std::vector<std::string> names;
        for (const Stmt* global : program_.globals)
            if (unitOf(global->line) == unit) collectCalls(*global, names);
        add(names, unit);
        if (unit != 0) return;
        for (const Function* function : program_.functions)
            if (unitOf(function->proto.line) == 0) keep(*function, 0);
    }

    void keep(const Function& function, int unit) {
        if (!kept_.insert(&function).second) return;
        enter(unit);
        std::vector<std::string> names;
        collectCalls(function.body, names);
        add(names, unit);
    }

    template <typename Declared> bool declares(const std::vector<Declared>& all, const Call& call, int unit) const {
        return std::any_of(all.begin(), all.end(),
                           [&](const Declared& each) { return each.name == call.name && unitOf(each.line) == unit; });
    }

    bool answeredBy(const Call& call, int unit) {
        if (unit == call.unit && (declares(program_.borrowed, call, unit) || declares(program_.foreign, call, unit))) return true;
        bool isFound = false;
        for (const Function* function : program_.functions) {
            if (function->proto.name != call.name || unitOf(function->proto.line) != unit) continue;
            if (unit != 0 && call.name == "main") continue;
            keep(*function, unit);
            isFound = true;
        }
        return isFound;
    }
};

}

std::vector<std::string> leaveOutUncalled(Program& program, const Source& source) {
    Reach reach(program, source);
    reach.follow();
    reach.leaveOutTheRest();
    return reach.libraries();
}

}
