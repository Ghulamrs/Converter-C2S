#include "SToC.h"

#include <cmath>

#include "../Diagnostics.h"
#include "../s/SPrinter.h"
#include "../s/vendor/Library.h"
#include "Helpers.h"

namespace c2s {

using namespace shalimar;

namespace {

const double kIntMin = -2147483648.0;
const double kIntMax = 2147483647.0;

// Words of C, and names that its headers or the helpers have: a variable or function of the program moves aside.
bool isTaken(const std::string &name) {
    static const std::set<std::string> words = {
        "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern", "float", "for", "goto",
        "if", "inline", "int", "long", "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct", "switch", "typedef",
        "union", "unsigned", "void", "volatile", "while", "main", "printf", "sprintf", "malloc", "calloc", "realloc", "free", "memcpy",
        "memmove", "memset", "memchr", "memcmp", "strcpy", "strcat", "strncpy", "strncat", "strchr", "strrchr", "strstr", "strtod", "strtol",
        "fopen", "fclose", "fgetc", "fputc", "fputs", "fgets", "fread", "fwrite", "fprintf", "scanf", "stdin", "stdout", "stderr", "errno",
        "EOF", "NULL", "FILE", "size_t", "time_t", "div", "ldiv", "bsearch", "qsort", "signal", "index", "rindex", "gamma", "y0", "y1", "yn",
        "j0", "j1", "jn", "getc", "putc", "ungetc", "abort", "atexit", "getline", "link", "unlink", "pipe", "dup", "sleep", "access"};
    return words.count(name) != 0 || name.compare(0, 4, "c2s_") == 0 || (findLibrary(name) >= 0 && !isFiling(name)) ||
           name == "remove" || name == "rename";
}

const char *headerOf(const std::string &name) {
    static const std::map<std::string, const char *> headers = {
        {"_Exit", "stdlib"}, {"abort", "stdlib"}, {"atof", "stdlib"}, {"exit", "stdlib"}, {"getenv", "stdlib"}, {"mblen", "stdlib"},
        {"rand", "stdlib"}, {"srand", "stdlib"}, {"system", "stdlib"}, {"clock", "time"}, {"time", "time"}, {"difftime", "time"},
        {"getchar", "stdio"}, {"perror", "stdio"}, {"putchar", "stdio"}, {"puts", "stdio"}, {"remove", "stdio"}, {"rename", "stdio"},
        {"raise", "signal"}, {"setlocale", "locale"}, {"strcmp", "string"}, {"strcoll", "string"}, {"strcspn", "string"}, {"strerror", "string"},
        {"strlen", "string"}, {"strncmp", "string"}, {"strspn", "string"}, {"tolower", "ctype"}, {"toupper", "ctype"}};
    const std::map<std::string, const char *>::const_iterator found = headers.find(name);
    if (found != headers.end()) return found->second;
    return name.compare(0, 2, "is") == 0 ? "ctype" : "math";
}

const char *plainC(const Type *type) {
    const Type *const scalar = type ? type->scalar() : nullptr;
    return scalar == Type::realType() ? "double" : scalar == Type::charType() ? "char" : "int";
}

const char *kindOf(const Type *type) {
    const Type *const scalar = type->scalar();
    return scalar == Type::realType() ? "reals" : scalar == Type::charType() ? "chars" : "ints";
}

std::string escaped(unsigned char c, char quote) {
    switch (c) {
    case '\n': return "\\n";
    case '\t': return "\\t";
    case '\r': return "\\r";
    case '\\': return "\\\\";
    default: break;
    }
    if (c == static_cast<unsigned char>(quote)) return std::string("\\") + quote;
    if (c >= 32 && c != 127) return std::string(1, static_cast<char>(c));
    char octal[8];
    std::snprintf(octal, sizeof octal, "\\%03o", c);
    return octal;
}

// Two question marks could begin a trigraph.
std::string quoted(const std::string &text) {
    std::string out = "\"";
    for (std::string::size_type i = 0; i < text.size(); ++i) {
        const bool isSecond = text[i] == '?' && i > 0 && text[i - 1] == '?';
        out += isSecond ? "\\?" : escaped(static_cast<unsigned char>(text[i]), '"');
    }
    return out + "\"";
}

bool mentions(const Expr *expr, const std::string &name) {
    if (!expr) return false;
    if (expr->kind == Expr::Var && expr->text == name) return true;
    if (mentions(expr->left, name) || mentions(expr->right, name)) return true;
    for (const Expr *item : expr->items)
        if (mentions(item, name)) return true;
    return false;
}

bool uses(const Expr *expr, const Symbol *symbol) {
    if (!expr) return false;
    if (expr->kind == Expr::Var && expr->symbol == symbol) return true;
    if (uses(expr->left, symbol) || uses(expr->right, symbol)) return true;
    for (const Expr *item : expr->items)
        if (uses(item, symbol)) return true;
    return false;
}

bool isText(const Expr &expr) { return expr.type == Type::text(); }

// A text that the expression makes: joined, or one char as a text.
bool isMadeText(const Expr &expr) { return isText(expr) && (expr.kind == Expr::Binary || expr.kind == Expr::Convert); }

std::string joined(const std::vector<std::string> &parts, const char *between) {
    std::string out;
    for (const std::string &part : parts) out += (out.empty() ? "" : between) + part;
    return out;
}

const int kFewCells = 16;   // a list this short is stored value by value

}

SToC::SToC(const Reading &reading, Diagnostics &diagnostics) : reading_(reading), diagnostics_(diagnostics), facts_(reading.program) {}

const char *SToC::scalar(const Type *type) { return plainC(type); }

// ---- names ----

// A name is kept, unless C has it, a function has it, or the value it begins with means another of the same name.
std::string SToC::nameFor(const std::string &name, const Expr *initial) {
    const std::string plain = isTaken(name) ? name + "_v" : name;
    const bool readsItself = mentions(initial, name);
    std::string chosen = plain;
    for (int next = 2;; ++next) {
        bool isFree = !functionNames_.count(chosen) && !scopes_.front().count(chosen + "()");
        const std::vector<std::set<std::string>>::size_type innermost = scopes_.size() - 1;
        for (std::vector<std::set<std::string>>::size_type i = 0; i < scopes_.size(); ++i)
            if (scopes_[i].count(chosen) && (i == innermost || readsItself)) isFree = false;
        for (const std::set<std::string> &scope : scopes_)
            if (scope.count("." + chosen)) isFree = false;
        if (isFree) break;
        chosen = plain + "_" + std::to_string(next);
    }
    scopes_.back().insert(chosen);
    return chosen;
}

std::string SToC::fresh(const std::string &stem) { return "c2s_" + stem + std::to_string(++names_); }

std::string SToC::temporary(const char *type) {
    const std::string name = fresh("t");
    const std::string between = type[std::string(type).size() - 1] == '*' ? "" : " ";
    tops_.push_back(type + between + name + ";");
    return name;
}

std::string SToC::placeText() const { return "\"" + reading_.place(line_) + "\""; }

// ---- writing ----

void SToC::line(const std::string &text) {
    out_.append(static_cast<std::string::size_type>(depth_) * 4, ' ');
    out_ += text + "\n";
}

void SToC::open(const std::string &heading) {
    line(heading.empty() ? "{" : heading + " {");
    ++depth_;
    scopes_.emplace_back();
}

void SToC::close() {
    scopes_.pop_back();
    --depth_;
    line("}");
}

void SToC::flush() {
    std::vector<std::string> first;
    first.swap(before_);
    for (const std::string &each : first) line(each + ";");
}

void SToC::giveBack() {
    if (makesText_) line("c2s_let_go(c2s_mark);");
    functionMakesText_ = functionMakesText_ || makesText_;
    makesText_ = false;
}

void SToC::mark(int at) {
    std::string shown = reading_.source.has(at) ? reading_.source.at(at).text : "";
    if (!shown.empty() && shown.back() == '\r') shown.pop_back();
    std::string::size_type end = 0;
    while ((end = shown.find("*/", end)) != std::string::npos) shown.replace(end, 2, "* /");
    for (const std::string &why : beyond_) {
        ++beyondCount_;
        SFrontEnd::report(reading_, diagnostics_, Severity::ConversionError, at, 1, "C2100", why,
                          "there is no C form for this - the converted program is marked where it stands, and will not compile");
        line("/* #BEYOND SHALIMAR: " + why);
        if (!shown.empty()) line("   " + shown);
        line("*/");
    }
    beyond_.clear();
}

std::string SToC::within(const Text &text, Tier tier) { return text.tier < tier ? "(" + text.text + ")" : text.text; }

SToC::Text SToC::integer(long long value) {
    Text made = fixed(std::to_string(value));
    if (value < 0) made.tier = Prefix;
    if (value <= -2147483648LL) made = text("-2147483647 - 1", Sum);
    made.isFixed = true;
    return made;
}

SToC::Text SToC::helper(const std::string &name, const std::vector<std::string> &arguments) {
    helpers_.insert(name);
    if (name == "c2s_join" || name == "c2s_letter") makesText_ = true;
    return text(name + "(" + joined(arguments, ", ") + ")", Postfix);
}

// ---- the program ----

std::string SToC::convert(bool withIncludes) {
    const Program &program = reading_.program;
    scopes_.assign(1, std::set<std::string>());
    for (const ForeignFunction &foreign : reading_.foreign) scopes_.front().insert(foreign.name + "()");
    for (const Function *each : program.functions) {
        if (each->isPrelude) continue;
        const std::string &name = each->proto.name;
        std::string chosen = name == "main" ? name : isTaken(name) ? name + "_f" : name;
        functionNames_.insert(chosen);
    }

    for (const ForeignFunction &foreign : reading_.foreign) {
        if (foreign.language == Prototype::C90) {
            foreignHeaders_.push_back("#include \"" + foreign.name + ".h\"\n");
            continue;
        }
        line_ = foreign.line;
        refuse("'" + foreign.foreignName + "' is a function of C++, which C cannot call");
        mark(foreign.line);
    }
    const std::string marks = out_;
    out_.clear();

    const std::string made = globals();
    const std::string globalText = made + (made.empty() ? "" : "\n");
    std::string ahead, functions;
    std::set<const Prototype *> written;
    // A function called before it is written is declared first.
    const auto declareCalled = [&](const std::vector<std::string> &names) {
        for (const std::string &name : names) {
            const Function *called = program.find(name);
            if (!called || called->isPrelude || !written.insert(&called->proto).second) continue;
            ahead += prototype(*called) + ";\n";
        }
    };
    std::vector<std::string> names;
    collectCalls(program.globals, names);
    declareCalled(names);
    for (const Program::Entry &entry : program.order) {
        if (!entry.isFunction) continue;
        const Function &each = *program.functions[entry.index];
        if (each.isRejected || each.isPrelude) continue;
        written.insert(&each.proto);
        names.clear();
        collectCalls(each.body, names);
        declareCalled(names);
        out_.clear();
        function(each);
        functions += (functions.empty() ? "" : "\n") + out_;
    }

    const std::string code = helperCode(helpers_, includes_);
    std::string whole;
    if (withIncludes) {
        for (const std::string &include : includes_) whole += "#include <" + include + ".h>\n";
        for (const std::string &include : foreignHeaders_) whole += include;
        for (const std::string &extra : beyondC90_) whole += "extern " + extra + ";\n";
        if (!whole.empty()) whole += "\n";
    }
    if (!code.empty()) whole += code + "\n";
    whole += marks;
    if (!ahead.empty()) whole += ahead + "\n";
    whole += globalText;
    return whole + functions;
}

std::string SToC::prototype(const Function &each) {
    const Prototype &proto = each.proto;
    if (proto.name == "main") return "int main(void)";
    std::vector<std::string> inputs;
    for (const Param &input : proto.inputs) {
        const std::string name = isTaken(input.name) ? input.name + "_v" : input.name;
        const std::string type = plainC(input.type);
        inputs.push_back(type + (input.byReference || input.type->isArray() ? " *" : " ") + name);
        for (int axis = 0; axis < input.type->rank(); ++axis) inputs.push_back("int " + name + "_d" + std::to_string(axis));
    }
    if (proto.outputs.size() > 1) {
        for (std::vector<const Type *>::size_type i = 0; i < proto.outputs.size(); ++i)
            inputs.push_back(std::string(plainC(proto.outputs[i])) + " *c2s_out" + std::to_string(i + 1));
    }
    const std::string answer = proto.outputs.size() == 1 ? plainC(proto.outputs[0]) : "void";
    const std::string name = isTaken(proto.name) ? proto.name + "_f" : proto.name;
    return answer + " " + name + "(" + (inputs.empty() ? "void" : joined(inputs, ", ")) + ")";
}

std::string SToC::framed(const std::string &heading, const std::string &body) {
    std::string whole = heading + "\n{\n";
    for (const std::string &top : tops_) whole += "    " + top + "\n";
    if (functionMakesText_) whole += "    struct c2s_kept *const c2s_mark = c2s_last;\n";
    if (functionMakesText_) helpers_.insert("c2s_keep");
    if (!tops_.empty() || functionMakesText_) whole += "\n";
    return whole + body + "}\n";
}

void SToC::function(const Function &each) {
    function_ = &each;
    tops_.clear();
    functionMakesText_ = false;
    scopes_.resize(1);
    scopes_.emplace_back();
    for (std::vector<const Symbol *>::size_type i = 0; i < each.params.size(); ++i) {
        const Symbol &symbol = *each.params[i];
        Variable made;
        made.name = isTaken(symbol.name) ? symbol.name + "_v" : symbol.name;
        made.isPointer = symbol.isReference;
        scopes_.back().insert(made.name);
        for (int axis = 0; axis < symbol.type->rank(); ++axis) {
            made.sizes.push_back(made.name + "_d" + std::to_string(axis));
            scopes_.back().insert("." + made.sizes.back());
        }
        variables_[&symbol] = made;
    }

    depth_ = 1;
    const bool isMain = each.proto.name == "main";
    if (isMain && functionNames_.count("c2s_globals")) line("c2s_globals();");
    block(each.body);
    const bool returned = !each.body.empty() && each.body.back()->kind == Stmt::Return;
    if (isMain && !returned) line("return 0;");
    depth_ = 0;
    out_ = framed(prototype(each), out_);
    function_ = nullptr;
}

// The globals, and the function that gives them the values that C cannot give where it declares them.
std::string SToC::globals() {
    std::string declarations;
    std::string body;
    for (const Program::Entry &entry : reading_.program.order) {
        if (entry.isFunction) continue;
        const Stmt &global = *reading_.program.globals[entry.index];
        out_.clear();
        depth_ = 0;
        statement(global);
        // What is indented is work to be done; the rest is the declaration, or a mark.
        std::string::size_type at = 0;
        while (at < out_.size()) {
            const std::string::size_type end = out_.find('\n', at) + 1;
            const std::string each = out_.substr(at, end - at);
            (each[0] == '\1' ? body : declarations) += each[0] == '\1' ? "    " + each.substr(1) : each;
            at = end;
        }
    }
    out_.clear();
    if (body.empty()) return declarations;
    functionNames_.insert("c2s_globals");
    const std::string made = framed("static void c2s_globals(void)", body);
    return declarations + "\n" + made;
}

// ---- statements ----

void SToC::block(const Block &body) {
    for (const Stmt *each : body) statement(*each);
}

void SToC::statement(const Stmt &node) {
    const int enclosing = line_;
    const std::string::size_type start = out_.size();
    const Stmt *const outer = statement_;
    statement_ = &node;
    line_ = node.line;
    bool isWhole = true;
    switch (node.kind) {
    case Stmt::Declare:        declare(node);        break;
    case Stmt::Assign:         node.creates ? create(node) : assign(node); break;
    case Stmt::CompoundAssign: compoundAssign(node); break;
    case Stmt::MultiAssign:    multiAssign(node);    break;
    case Stmt::Call:           callStatement(node);  break;
    case Stmt::Return:         returns(node);        break;
    case Stmt::Print:          print(node);          break;
    case Stmt::If:             branches(node);  isWhole = false; break;
    case Stmt::While:          whileLoop(node); isWhole = false; break;
    case Stmt::For:            forLoop(node);   isWhole = false; break;
    case Stmt::Break:          line("break;");       break;
    case Stmt::Continue:       line("continue;");    break;
    }
    if (isWhole && !beyond_.empty()) {
        out_.resize(start);
        before_.clear();
        makesText_ = false;
        mark(node.line);
    }
    if (isWhole) giveBack();
    line_ = enclosing;
    statement_ = outer;
}

void SToC::act(const std::string &work) {
    if (isGathering_) {
        before_.push_back(work);
        return;
    }
    flush();
    line((function_ ? "" : "\1") + work + ";");
}

bool SToC::constant(const Expr &node, double &value) const {
    double left = 0, right = 0;
    switch (node.kind) {
    case Expr::IntLit:  value = static_cast<double>(node.intValue); return true;
    case Expr::RealLit: value = node.realValue; return true;
    case Expr::Var: {
        if (node.isNamedConstant) { value = node.realValue; return true; }
        const std::map<const Symbol *, double>::const_iterator found = constants_.find(node.symbol);
        if (found == constants_.end()) return false;
        value = found->second;
        return true;
    }
    case Expr::Convert:
        if (node.type->isArray() || !constant(*node.left, value)) return false;
        if (node.type == Type::realType()) return true;
        value = std::trunc(value);
        return node.type == Type::charType() ? value >= 0 && value <= 255 : value >= kIntMin && value <= kIntMax;
    case Expr::Binary:
        if (node.left->type->isArray() || !constant(*node.left, left) || !constant(*node.right, right)) return false;
        switch (node.op) {
        case Expr::Add:      value = left + right; break;
        case Expr::Subtract: value = left - right; break;
        case Expr::Multiply: value = left * right; break;
        case Expr::Divide:
            if (right == 0) return false;
            value = node.type == Type::intType() ? std::trunc(left / right) : left / right;
            break;
        default: return false;
        }
        return node.type != Type::intType() || (value >= kIntMin && value <= kIntMax);
    default: return false;
    }
}

SToC::Text SToC::constantText(double value, const Type *type) {
    if (type == Type::realType()) {
        Text made = fixed(SPrinter::spellReal(value));
        if (std::signbit(value)) made.tier = Prefix;
        return made;
    }
    if (type != Type::charType()) return integer(static_cast<long long>(value));
    const int c = static_cast<int>(value);
    Text made = fixed(c < 128 ? "'" + escaped(static_cast<unsigned char>(c), '\'') + "'" : "(char)" + std::to_string(c));
    if (c == 0) made.text = "'\\0'";
    if (c >= 128) made.tier = Prefix;
    return made;
}

void SToC::declare(const Stmt &node) {
    if (node.type->isArray()) {
        declareArray(node);
        return;
    }
    const Symbol *const symbol = node.symbol;
    Variable made;
    const std::string type = plainC(node.type);
    double known = 0;
    const bool isKnown = !node.value || constant(*node.value, known);
    if (isKnown || !function_) {
        made.name = nameFor(node.name, node.value);
        const bool isConst = symbol->isConst && isKnown;
        const bool isPlain = function_ && node.value && !symbol->isConst;   // as it was written, rather than worked out
        const Text initial = isPlain ? loose(*node.value) : constantText(known, node.type);
        flush();
        line((isConst ? "const " : "") + type + " " + made.name + " = " + initial.text + ";");
        variables_[symbol] = made;
        if (isConst) constants_[symbol] = known;
        if (!isKnown) act(made.name + " = " + within(loose(*node.value), Assigning));
        return;
    }
    const Text initial = loose(*node.value);
    flush();
    made.name = nameFor(node.name, node.value);
    line((symbol->isConst ? "const " : "") + type + " " + made.name + " = " + within(initial, Assigning) + ";");
    variables_[symbol] = made;
}

// ---- arrays ----

// The size a value has in each dimension, where it can be told here. A list of texts is as wide as the widest; the
// rows of Shalimar's own would each have their own width, which is what 'isUneven' says.
bool SToC::shapeOf(const Expr &value, std::vector<long long> &sizes, bool &isUneven) {
    sizes.clear();
    if (value.kind == Expr::StrLit) {
        sizes.push_back(static_cast<long long>(value.text.size()) + 1);
        return true;
    }
    if (value.kind == Expr::Convert) {
        sizes.push_back(2);
        return true;
    }
    if (value.kind == Expr::Binary) {
        std::vector<long long> left, right;
        if (!shapeOf(*value.left, left, isUneven) || !shapeOf(*value.right, right, isUneven)) return false;
        // An array of chars that is full has no end mark, and gives a text of all its size.
        const auto isArray = [](const Expr &side) { return side.kind == Expr::Var || side.kind == Expr::Index; };
        const long long marks = facts_.fillsTexts() ? isArray(*value.left) + isArray(*value.right) : 0;
        sizes.push_back(left[0] + right[0] - 1 + marks);
        return true;
    }
    if (value.kind != Expr::ArrayLit) {
        std::vector<std::string>::size_type indexed = 0;
        const Expr *base = &value;
        for (; base->kind == Expr::Index; base = base->left) ++indexed;
        if (base->kind != Expr::Var) return false;
        const std::vector<std::string> &known = variables_[base->symbol].sizes;
        for (; indexed < known.size(); ++indexed) {
            if (!isNumber(known[indexed])) return false;
            sizes.push_back(std::stoll(known[indexed]));
        }
        return true;
    }
    sizes.assign(static_cast<std::vector<long long>::size_type>(value.type->rank()), 0);
    sizes[0] = static_cast<long long>(value.items.size());
    std::vector<long long> first;
    for (const Expr *item : value.items) {
        if (item->kind == Expr::Blank || !value.type->element->isArray()) continue;
        std::vector<long long> row;
        if (!shapeOf(*item, row, isUneven)) return false;
        if (first.empty()) first = row;
        for (std::vector<long long>::size_type i = 0; i < row.size(); ++i) {
            if (i < first.size() && row[i] != first[i]) isUneven = true;
            if (row[i] > sizes[i + 1]) sizes[i + 1] = row[i];
        }
    }
    for (long long size : sizes)
        if (size < 1) return false;
    return true;
}

bool SToC::isConstantList(const Expr &list) const {
    for (const Expr *item : list.items) {
        double value = 0;
        if (item->kind == Expr::Blank || item->kind == Expr::StrLit) continue;
        if (item->kind == Expr::ArrayLit ? !isConstantList(*item) : item->type->isArray() || !constant(*item, value)) return false;
    }
    return true;
}

// A constant list as C begins an array with one.
std::string SToC::braces(const Expr *list, const Type *type, const std::vector<long long> &sizes, std::vector<long long>::size_type axis) {
    const std::vector<long long>::size_type room = static_cast<std::vector<long long>::size_type>(sizes[axis]);
    if (type == Type::text() && (!list || list->kind != Expr::ArrayLit)) return quoted(list ? list->text.substr(0, room - 1) : "");
    if (!list || list->kind == Expr::Blank || list->items.empty()) {
        if (!type->element->isArray()) return "{0}";
        return type->element == Type::text() ? "{\"\"}" : "{" + braces(nullptr, type->element, sizes, axis + 1) + "}";
    }
    std::vector<std::string> parts;
    for (std::vector<Expr *>::size_type i = 0; i < list->items.size() && i < room; ++i) {
        const Expr &item = *list->items[i];
        const bool isBlank = item.kind == Expr::Blank;
        double value = 0;
        if (type->element->isArray()) {
            parts.push_back(braces(isBlank ? nullptr : &item, type->element, sizes, axis + 1));
        } else {
            if (!isBlank) constant(item, value);
            parts.push_back(isBlank ? "0" : constantText(value, type->element).text);
        }
    }
    return "{" + joined(parts, ", ") + "}";
}

std::string SToC::product(const std::vector<std::string> &sizes, std::vector<std::string>::size_type from, std::vector<std::string>::size_type to) {
    long long known = 1;
    std::vector<std::string> parts;
    for (; from < to; ++from) {
        if (isNumber(sizes[from])) known *= std::stoll(sizes[from]);
        else parts.push_back(sizes[from].find(' ') == std::string::npos ? sizes[from] : "(" + sizes[from] + ")");
    }
    if (known != 1 || parts.empty()) parts.push_back(std::to_string(known));
    return joined(parts, " * ");
}

SToC::View SToC::rowOf(const Variable &variable, const Type *type, const std::vector<std::string> &indexes) {
    View made;
    made.type = type;
    made.sizes.assign(variable.sizes.begin() + static_cast<std::ptrdiff_t>(indexes.size()), variable.sizes.end());
    if (variable.isTable) {
        std::string name = variable.name;
        for (const std::string &index : indexes) name += "[" + index + "]";
        const std::vector<std::string>::size_type stars = made.sizes.empty() ? 0 : made.sizes.size() - 1;
        made.data = text(std::string(stars, '*') + name, stars ? Prefix : Postfix);
    } else {
        const std::string offset = offsetOf(variable, indexes);
        const std::string stride = product(made.sizes, 0, made.sizes.size());
        const bool isFirst = indexes.empty() || offset == "0";
        const std::string scaled = stride == "1" ? offset : (offset.find(' ') == std::string::npos ? offset : "(" + offset + ")") + " * " + stride;
        made.data = isFirst ? text(variable.name, Postfix) : text(variable.name + " + " + scaled, Sum);
    }
    made.row = [this, variable, type, indexes](const std::string &index) {
        std::vector<std::string> further = indexes;
        further.push_back(index);
        return rowOf(variable, type->element, further);
    };
    return made;
}

// a[i][j] of a table that arrived as a pointer: i * columns + j
std::string SToC::offsetOf(const Variable &variable, const std::vector<std::string> &indexes) {
    std::string offset;
    for (std::vector<std::string>::size_type i = 0; i < indexes.size(); ++i) {
        const bool isLoose = indexes[i].find(' ') != std::string::npos;
        const bool needsProduct = i + 1 < indexes.size();
        const std::string index = isLoose && (needsProduct || i > 0) ? "(" + indexes[i] + ")" : indexes[i];
        if (i == 0) offset = index;
        else if (offset == "0") offset = index;
        else offset = (offset.find(' ') == std::string::npos || i == 1 ? offset : "(" + offset + ")") + " * " + variable.sizes[i] + (index == "0" ? "" : " + " + index);
    }
    return offset;
}

// The indexes of a[i][j], outermost first, and what they index.
const Expr *SToC::unravel(const Expr &node, std::vector<const Expr *> &indexes) {
    const Expr *base = &node;
    for (; base->kind == Expr::Index; base = base->left) indexes.insert(indexes.begin(), base->right);
    return base;
}

std::vector<std::string> SToC::indexTexts(const std::vector<const Expr *> &nodes, bool isSaved) {
    std::vector<std::string> texts;
    for (std::vector<const Expr *>::size_type i = 0; i < nodes.size(); ++i) {
        bool mustKeep = isSaved;
        for (std::vector<const Expr *>::size_type j = i + 1; j < nodes.size(); ++j) mustKeep = mustKeep || facts_.hasEffects(nodes[j]);
        mustKeep = mustKeep || (facts_.hasEffects(nodes[i]) && (nodes.size() > 1 || isSaved));
        texts.push_back(settled(index(*nodes[i]), Type::intType(), mustKeep).text);
    }
    return texts;
}

// An index past int's range is past the array's as well, so its sums need no check of their own.
SToC::Text SToC::index(const Expr &node) {
    const bool isPlain = node.kind == Expr::Binary && node.type == Type::intType() && node.left->type == Type::intType() && !facts_.hasEffects(&node);
    if (!isPlain || (node.op != Expr::Add && node.op != Expr::Subtract && node.op != Expr::Multiply)) return value(node);
    const Tier tier = node.op == Expr::Multiply ? Product : Sum;
    const Text left = index(*node.left);
    const Text right = index(*node.right);
    const std::string sign = node.op == Expr::Add ? " + " : node.op == Expr::Subtract ? " - " : " * ";
    return text(within(left, tier) + sign + within(right, static_cast<Tier>(tier + 1)), tier);
}

SToC::View SToC::view(const Expr &node, bool isSaved) {
    if (node.kind == Expr::Var || node.kind == Expr::Index) {
        std::vector<const Expr *> indexes;
        const Expr *const base = unravel(node, indexes);
        if (base->kind == Expr::Var) {
            const std::vector<std::string> texts = indexTexts(indexes, isSaved);
            return rowOf(variables_[base->symbol], node.type, texts);
        }
    }
    if (node.kind == Expr::ArrayLit) return listView(node, true);

    View made;
    made.type = node.type;
    made.isEnded = true;
    if (node.kind == Expr::StrLit) {
        made.data = fixed(quoted(node.text));
        made.sizes.push_back(std::to_string(node.text.size() + 1));
        return made;
    }
    made.data = text(temporary("const char *"), Postfix);
    const std::string joinedText = ended(node);
    before_.push_back(made.data.text + " = " + joinedText);
    includes_.insert("string");
    made.sizes.push_back("(int)strlen(" + made.data.text + ") + 1");
    return made;
}

// A list where no variable takes it: an array of its own, made at the top of the function.
SToC::View SToC::listView(const Expr &list, bool isKept) {
    std::vector<long long> sizes;
    bool isUneven = false;
    Variable made;
    made.name = fresh("list");
    made.isTable = true;
    if (!shapeOf(list, sizes, isUneven)) {
        refuse("a list whose size only the running program knows");
        sizes.assign(static_cast<std::vector<long long>::size_type>(list.type->rank()), 1);
    }
    std::string heading = std::string(plainC(list.type)) + " " + made.name;
    for (long long size : sizes) {
        heading += "[" + std::to_string(size) + "]";
        made.sizes.push_back(std::to_string(size));
    }
    const View whole = rowOf(made, list.type, std::vector<std::string>());
    if (isKept && isConstantList(list)) {
        tops_.push_back("static " + heading + " = " + braces(&list, list.type, sizes, 0) + ";");
        return whole;
    }
    tops_.push_back(heading + ";");
    const bool wasGathering = isGathering_;
    isGathering_ = true;
    store(whole, &list);
    isGathering_ = wasGathering;
    return whole;
}

void SToC::clear(const View &into) {
    includes_.insert("string");
    act("memset(" + into.data.text + ", 0, " + product(into.sizes, 0, into.sizes.size()) + " * sizeof(" + plainC(into.type) + "))");
}

void SToC::copy(const View &into, const View &from) {
    const std::vector<std::string>::size_type rank = into.sizes.size();
    if (into.type == Type::text() && (from.isEnded || !facts_.fillsTexts())) {
        act(helper("c2s_set_text", {into.data.text, into.sizes[0], from.data.text}).text);
        return;
    }
    const bool isText = into.type->scalar() == Type::charType();
    if (!isText && into.sizes == from.sizes) {
        includes_.insert("string");
        act("memmove(" + into.data.text + ", " + from.data.text + ", " + product(into.sizes, 0, rank) + " * sizeof(" + plainC(into.type) + "))");
        return;
    }
    for (std::vector<std::string>::size_type axis = 1; axis + 1 < rank; ++axis)
        if (into.sizes[axis] != from.sizes[axis]) refuse("an array of three dimensions assigned to one of another size");
    act(helper(std::string("c2s_copy_") + kindOf(into.type),
               {into.data.text, product(into.sizes, 0, rank - 1), into.sizes[rank - 1], from.data.text, product(from.sizes, 0, rank - 1), from.sizes[rank - 1]}).text);
}

// Puts a value into an array whose sizes are known here: a list cell by cell, any other array by copying it.
void SToC::store(const View &into, const Expr *value) {
    if (!value || value->kind == Expr::Blank) {
        clear(into);
        return;
    }
    if (value->kind != Expr::ArrayLit) {
        const View from = view(*value, false);
        copy(into, from);
        return;
    }
    const std::vector<Expr *>::size_type room = static_cast<std::vector<Expr *>::size_type>(std::stoll(into.sizes[0]));
    const Type *const element = into.type->element;
    for (std::vector<Expr *>::size_type i = 0; i < room || i < value->items.size(); ++i) {
        const Expr *const item = i < value->items.size() && value->items[i]->kind != Expr::Blank ? value->items[i] : nullptr;
        if (i >= room) {
            if (item && facts_.hasEffects(item)) refuse("a list with more in it than its array takes, which still does something");
        } else if (element->isArray()) {
            store(into.row(std::to_string(i)), item);
        } else {
            const Text cell = item ? loose(*item) : constantText(0, element);
            act(within(into.data, Postfix) + "[" + std::to_string(i) + "] = " + within(cell, Assigning));
        }
    }
}

void SToC::declareArray(const Stmt &node) {
    const Symbol *const symbol = node.symbol;
    Variable made;
    std::vector<long long> sizes;
    for (std::int64_t extent : symbol->extents) {
        sizes.push_back(extent);
        double known = 0;
        if (sizes.back() == 0 && constant(*node.items[sizes.size() - 1], known) && known >= 1) sizes.back() = static_cast<long long>(known);
        if (sizes.back() != 0) continue;
        refuse("an array extent that is not a constant - C89 sizes arrays at compile time");
        sizes.back() = 1;
        break;
    }
    sizes.resize(symbol->extents.size(), 1);

    made.name = nameFor(node.name, node.value);
    made.isTable = true;
    std::string heading = std::string(plainC(node.type)) + " " + made.name;
    for (long long size : sizes) {
        made.sizes.push_back(std::to_string(size));
        heading += "[" + made.sizes.back() + "]";
    }
    variables_[symbol] = made;
    if (!beyond_.empty()) return;

    const Expr *const value = node.value;
    const bool isRead = value && value->kind == Expr::Call;
    const bool isList = value && value->kind == Expr::ArrayLit;
    const bool isInline = !isRead && (!value || value->kind == Expr::StrLit || (isList && isConstantList(*value)));
    line(heading + " = " + braces(isInline ? value : nullptr, node.type, sizes, 0) + ";");
    if (isInline) return;
    if (isRead) callStatement(node);
    else store(rowOf(made, node.type, std::vector<std::string>()), value);
}

// x : { ... }, or a text: the name is made here, with the room that the value takes.
void SToC::create(const Stmt &node) {
    const Symbol *const symbol = node.symbol;
    if (!symbol->type->isArray()) {
        const Text initial = loose(*node.value);
        flush();
        Variable made;
        made.name = nameFor(symbol->name, node.value);
        variables_[symbol] = made;
        line(std::string(plainC(symbol->type)) + " " + made.name + " = " + within(initial, Assigning) + ";");
        return;
    }

    std::vector<long long> sizes;
    bool isUneven = false;
    if (!shapeOf(*node.value, sizes, isUneven)) {
        refuse("an array whose size only the running program knows");
        sizes.assign(static_cast<std::vector<long long>::size_type>(symbol->type->rank()), 1);
    } else if (node.value->kind == Expr::Binary && facts_.isMeasuredAfter(node, symbol, 0)) {
        refuse("a text with exactly the room of what was joined, where that room is asked for or relied on");
    } else if (isUneven && facts_.isMeasuredAfter(node, symbol, 1)) {
        refuse("rows of text of different sizes, where a row's own size is asked for or relied on");
    } else if (facts_.showsSharing(node)) {
        refuse("a row that is one array under two names - in C it would be a copy");
    }

    Variable made;
    made.isTable = true;
    std::string heading;
    for (long long size : sizes) {
        made.sizes.push_back(std::to_string(size));
        heading += "[" + made.sizes.back() + "]";
    }
    const bool isInline = node.value->kind == Expr::StrLit || (node.value->kind == Expr::ArrayLit && isConstantList(*node.value));
    made.name = nameFor(symbol->name, node.value);
    line(std::string(plainC(symbol->type)) + " " + made.name + heading + " = " + braces(isInline ? node.value : nullptr, symbol->type, sizes, 0) + ";");
    variables_[symbol] = made;
    if (!isInline) store(rowOf(made, symbol->type, std::vector<std::string>()), node.value);
}

void SToC::assign(const Stmt &node) {
    const Expr &target = *node.target;
    const Expr &given = *node.value;
    if (!target.type->isArray()) {
        const Text into = place(target, facts_.hasEffects(&given) || facts_.hasEffects(&target));
        const Text value = loose(given);
        act(into.text + " = " + within(value, Assigning));
        return;
    }
    if (target.kind == Expr::Index && facts_.showsSharing(node)) refuse("a row that is one array under two names - in C it would be a copy");

    const View into = view(target, facts_.hasEffects(&given) || facts_.hasEffects(&target));
    if (given.kind != Expr::ArrayLit) {
        const View from = view(given, false);
        if (given.isUnproven && from.sizes != into.sizes) act(helper("c2s_match", {into.sizes[0], from.sizes[0], placeText()}).text);
        copy(into, from);
        return;
    }
    for (std::vector<std::int64_t>::size_type axis = 0; axis < given.lengths.size(); ++axis) {
        if (given.lengths[axis] == 0 || isNumber(into.sizes[axis])) continue;
        act(helper("c2s_expect", {into.sizes[axis], std::to_string(given.lengths[axis]), std::to_string(axis), placeText()}).text);
    }
    long long cells = 1;
    for (const std::string &size : into.sizes) cells = isNumber(size) && cells <= kFewCells ? cells * std::stoll(size) : kFewCells + 1;
    if (cells <= kFewCells && !uses(&given, Facts::baseOf(&target)) && !facts_.hasEffects(&given)) store(into, &given);
    else copy(into, listView(given, true));
}

void SToC::compoundAssign(const Stmt &node) {
    const Expr &target = *node.target;
    const Expr &given = *node.value;
    const bool isLate = facts_.hasEffects(&given);
    if (target.type->isArray()) {
        const View into = view(target, isLate);
        act(helper("c2s_append", {into.data.text, into.sizes[0], ended(given)}).text);
        return;
    }
    std::vector<const Expr *> indexes;
    unravel(target, indexes);
    bool isRepeated = isLate;
    for (const Expr *each : indexes) isRepeated = isRepeated || facts_.hasEffects(each);
    const Text into = place(target, isRepeated);
    const bool isReal = given.type == Type::realType();
    if (target.type == Type::realType() && !isLate) {
        act(into.text + (node.isAdd ? " += " : " -= ") + within(loose(given), Assigning));
        return;
    }
    const Text now = settled(into, target.type, isLate);
    const Text by = value(given);
    if (target.type == Type::intType() && !isReal) {
        act(into.text + " = " + helper(node.isAdd ? "c2s_add_int" : "c2s_sub_int", {now.text, by.text, placeText()}).text);
        return;
    }
    const std::string sum = within(now, Sum) + (node.isAdd ? " + " : " - ") + within(by, Product);
    act(into.text + " = " + (target.type == Type::intType() ? helper("c2s_to_int", {sum, placeText()}).text : sum));
}

void SToC::multiAssign(const Stmt &node) {
    const Expr &called = *node.value;
    std::vector<const Type *> outputs;
    if (called.builtin >= 0) outputs.push_back(called.type);
    else outputs = called.callee->outputs;

    // A name is written straight by the function only where nothing else that it is given could be the same variable.
    std::vector<std::string> targets, addresses, after;
    std::vector<Variable> made;
    for (std::vector<const Symbol *>::size_type i = 0; i < node.symbols.size(); ++i) {
        const Symbol *const symbol = node.symbols[i];
        bool isNew = !variables_.count(symbol);
        if (isNew) {
            Variable each;
            each.name = nameFor(symbol->name, &called);
            line(std::string(plainC(symbol->type)) + " " + each.name + " = 0;");
            variables_[symbol] = each;
        }
        const Variable &variable = variables_[symbol];
        const std::string name = (variable.isPointer ? "*" : "") + variable.name;
        const bool isDirect = symbol->type == outputs[i] && !variable.isPointer && !symbol->isGlobal && (isNew || !uses(&called, symbol));
        if (outputs.size() == 1) {
            targets.push_back(name);
        } else if (isDirect) {
            addresses.push_back("&" + name);
            targets.push_back(name);
        } else {
            const std::string kept = temporary(plainC(outputs[i]));
            addresses.push_back("&" + kept);
            targets.push_back(kept);
            after.push_back(name + " = " + narrowed(text(kept, Postfix), outputs[i], symbol->type).text);
        }
    }
    const Text answer = call(called, &addresses);
    if (outputs.size() == 1) act(targets[0] + " = " + narrowed(answer, outputs[0], node.symbols[0]->type).text);
    else if (called.callee->isForeign) act(targets[0] + " = " + answer.text);
    else act(answer.text);
    for (const std::string &each : after) act(each);
}

SToC::Text SToC::narrowed(const Text &given, const Type *from, const Type *to) {
    if (from == Type::realType() && to == Type::intType()) return helper("c2s_to_int", {given.text, placeText()});
    return given;
}

void SToC::callStatement(const Stmt &node) {
    const Expr &called = *node.value;
    if (called.kind != Expr::Call) {
        act("(void)" + within(value(called), Prefix));
        return;
    }
    const Text answer = call(called, nullptr);
    if (answer.text.empty()) return;
    const bool isAnswerOnly = called.callee && called.callee->outputs.size() > 1;
    if (isAnswerOnly) flush();
    else act(answer.text);
}

void SToC::print(const Stmt &node) {
    for (const Expr *item : node.items) {
        if (item->kind == Expr::Precision) {
            act(helper("c2s_print_places", {value(*item->left).text}).text);
        } else if (isText(*item)) {
            const bool isWhole = item->kind == Expr::Var || item->kind == Expr::Index;
            if (isWhole && facts_.fillsTexts()) {
                const View given = view(*item, false);
                act(helper(given.isEnded ? "c2s_print_string" : "c2s_print_text",
                           given.isEnded ? std::vector<std::string>{given.data.text} : std::vector<std::string>{given.data.text, given.sizes[0]}).text);
            } else {
                act(helper("c2s_print_string", {ended(*item)}).text);
            }
        } else if (item->type->isArray()) {
            const View given = view(*item, false);
            const std::vector<std::string>::size_type rank = given.sizes.size();
            act(helper(std::string("c2s_print_") + kindOf(item->type), {given.data.text, product(given.sizes, 0, rank - 1), given.sizes[rank - 1]}).text);
        } else {
            const char *const printer = item->type == Type::realType() ? "c2s_print_real" : item->type == Type::charType() ? "c2s_print_char" : "c2s_print_int";
            act(helper(printer, {value(*item).text}).text);
        }
    }
    if (node.newline) act(helper("c2s_line_end", {}).text);
}

// What must be done before a condition is done inside it, where the condition stands.
std::string SToC::conditionHere(const Expr &node) {
    const std::vector<std::string>::size_type earlier = before_.size();
    Text tested = value(node);
    if (node.type == Type::realType()) tested = text(within(tested, Relation) + " != 0", Equality);
    if (before_.size() == earlier) return tested.text;
    std::vector<std::string> parts(before_.begin() + static_cast<std::ptrdiff_t>(earlier), before_.end());
    before_.resize(earlier);
    parts.push_back(within(tested, Assigning));
    return joined(parts, ", ");
}

void SToC::branches(const Stmt &node) {
    std::vector<std::string> tested;
    for (const Branch &arm : node.branches) {
        line_ = arm.line;
        tested.push_back(conditionHere(*arm.condition));
        if (!beyond_.empty()) mark(arm.line);
    }
    const bool givesBack = makesText_;
    makesText_ = false;
    for (std::vector<Branch>::size_type i = 0; i < node.branches.size(); ++i) {
        line((i ? "} else if (" : "if (") + tested[i] + ") {");
        inner(node.branches[i].body);
    }
    if (node.hasElse) {
        line("} else {");
        inner(node.body);
    }
    line("}");
    makesText_ = givesBack;
    giveBack();
}

void SToC::inner(const Block &body) {
    ++depth_;
    scopes_.emplace_back();
    block(body);
    scopes_.pop_back();
    --depth_;
}

void SToC::whileLoop(const Stmt &node) {
    const std::string tested = conditionHere(*node.value);
    if (!beyond_.empty()) mark(node.line);
    const bool givesBack = makesText_;
    open("while (" + tested + ")");
    giveBack();
    block(node.body);
    close();
    makesText_ = givesBack;
    giveBack();
}

// Whether a loop's bound can be read again in every pass, because nothing in the loop can change it.
bool SToC::isSteady(const Expr &expr, const Stmt &loop) const {
    double known = 0;
    if (constant(expr, known)) return true;
    if (expr.kind == Expr::Dim) return expr.left->kind == Expr::Var && expr.right->kind == Expr::IntLit;
    if (expr.kind != Expr::Var || !expr.symbol) return false;
    return !expr.symbol->isGlobal && !expr.symbol->isReference && !facts_.isWrittenIn(loop, expr.symbol);
}

void SToC::forLoop(const Stmt &node) {
    if (node.symbol->type == Type::realType()) {
        realLoop(node);
        return;
    }
    const auto isInt = [](const Expr &expr, long long value) { return expr.kind == Expr::IntLit && expr.intValue == value; };
    const Expr &end = *node.end;
    const bool isCount = isInt(*node.start, 0) && end.kind == Expr::Binary && end.op == Expr::Subtract && isInt(*end.right, 1);
    const Expr &bound = isCount ? *end.left : end;

    double step = 1, last = 0;
    const bool isKnownStep = (!node.step || constant(*node.step, step)) && step != 0;
    const bool isKnownEnd = constant(bound, last);
    const bool mayPassInt = !isKnownStep || std::fabs(step) > 1e6 || (isKnownEnd && std::fabs(last) + std::fabs(step) > kIntMax);

    open("");
    const std::string name = nameFor(node.name, node.start->kind == Expr::IntLit && isSteady(bound, node) && !mentions(&bound, node.name) ? nullptr : &end);
    line("int " + name + ";");
    std::string to;
    if (isSteady(bound, node) && !mentions(&bound, node.name)) {
        to = within(value(bound), Sum);
    } else {
        const Text worked = value(bound);
        flush();
        to = fresh("to");
        line("const int " + to + " = " + worked.text + ";");
    }
    std::string by;
    if (isKnownStep) {
        by = constantText(std::fabs(step), Type::intType()).text;
    } else {
        const Text worked = helper("c2s_step", {value(*node.step).text, placeText()});
        flush();
        by = fresh("by");
        line("const int " + by + " = " + worked.text + ";");
    }
    const Text from = value(*node.start);
    flush();
    if (!beyond_.empty()) mark(node.line);

    Variable made;
    made.name = name;
    variables_[node.symbol] = made;
    const bool isOwn = !mayPassInt && !facts_.isWrittenIn(node, node.symbol);
    const std::string pass = isOwn ? name : fresh("pass");
    if (!isOwn) line((mayPassInt ? "double " : "int ") + pass + ";");
    const std::string up = pass + (isCount ? " < " : " <= ") + to;
    const std::string down = pass + (isCount ? " > " : " >= ") + to;
    // Counting down from 0 to n - 1, the bound itself is one less.
    const std::string downTo = isCount ? pass + " >= " + to + " - 1" : down;
    const std::string upTo = isCount && !isKnownStep ? pass + " <= " + to + " - 1" : up;
    const std::string runs = !isKnownStep ? by + " > 0 ? " + upTo + " : " + downTo : step > 0 ? up : downTo;
    const std::string goes = isKnownStep && std::fabs(step) == 1 && !mayPassInt ? (step > 0 ? "++" : "--") + pass
                                                                               : pass + (isKnownStep && step < 0 ? " -= " : " += ") + by;
    open("for (" + pass + " = " + within(from, Assigning) + "; " + runs + "; " + goes + ")");
    if (!isOwn) line(name + " = " + (mayPassInt ? "(int)" : "") + pass + ";");
    if (makesText_) giveBack();
    block(node.body);
    close();
    close();
}

// The counter is start + pass * step, worked out afresh in each pass, and may stand past the end by its rounding.
void SToC::realLoop(const Stmt &node) {
    open("");
    const std::string from = fresh("from"), to = fresh("to"), by = fresh("by"), pass = fresh("pass");
    double step = 1, first = 0, last = 0;
    const bool isKnown = constant(*node.start, first) && constant(*node.end, last) && (!node.step || constant(*node.step, step)) && step != 0;
    const auto keep = [this](const std::string &name, const Text &worked) {
        flush();
        line("const double " + name + " = " + worked.text + ";");
    };
    keep(from, loose(*node.start));
    keep(to, loose(*node.end));
    keep(by, node.step ? loose(*node.step) : fixed("1.0"));
    if (!beyond_.empty()) mark(node.line);
    const std::string name = nameFor(node.name, nullptr);
    Variable made;
    made.name = name;
    variables_[node.symbol] = made;
    line("double " + name + ";");
    line("int " + pass + ";");
    if (!isKnown) line(helper("c2s_check_loop", {from, to, by, placeText()}).text + ";");
    if (makesText_) giveBack();
    open("for (" + pass + " = 0; ; ++" + pass + ")");
    line(name + " = " + from + " + " + pass + " * " + by + ";");
    line("if ((" + name + " - " + to + ") / " + by + " > 1e-9) break;");
    block(node.body);
    close();
    close();
}

void SToC::returns(const Stmt &node) {
    if (node.items.size() > 1) {
        for (std::vector<Expr *>::size_type i = 0; i < node.items.size(); ++i)
            act("*c2s_out" + std::to_string(i + 1) + " = " + within(loose(*node.items[i]), Assigning));
        giveBack();
        line("return;");
        return;
    }
    if (node.items.empty()) {
        line(function_->proto.name == "main" ? "return 0;" : "return;");
        return;
    }
    const Text answer = loose(*node.items[0]);
    flush();
    if (!makesText_) {
        line("return " + answer.text + ";");
        return;
    }
    const std::string kept = temporary(plainC(node.items[0]->type));
    line(kept + " = " + within(answer, Assigning) + ";");
    giveBack();
    line("return " + kept + ";");
}

// ---- values ----

// A value that something later in the statement could change, or that does something itself, is worked out in its turn.
SToC::Text SToC::settled(Text given, const Type *type, bool isSaved) {
    if (!isSaved || given.isFixed) return given;
    const std::string kept = temporary(plainC(type));
    before_.push_back(kept + " = " + within(given, Assigning));
    return text(kept, Postfix);
}

std::vector<SToC::Text> SToC::operands(const std::vector<const Expr *> &nodes, bool areLoose) {
    std::vector<Text> made;
    for (std::vector<const Expr *>::size_type i = 0; i < nodes.size(); ++i) {
        bool isSaved = false, isFollowed = false;
        for (std::vector<const Expr *>::size_type j = i + 1; j < nodes.size(); ++j) {
            double known = 0;
            isSaved = isSaved || facts_.hasEffects(nodes[j]);
            isFollowed = isFollowed || !constant(*nodes[j], known);
        }
        isSaved = isSaved || (isFollowed && facts_.hasEffects(nodes[i]));
        made.push_back(settled(areLoose ? loose(*nodes[i]) : value(*nodes[i]), nodes[i]->type, isSaved));
    }
    return made;
}

// An int where C makes a real of it by itself.
SToC::Text SToC::loose(const Expr &node) {
    double known = 0;
    const bool widens = node.kind == Expr::Convert && node.type == Type::realType() && node.left->type == Type::intType();
    return widens && !constant(node, known) ? value(*node.left) : value(node);
}

SToC::Text SToC::value(const Expr &node) {
    switch (node.kind) {
    case Expr::IntLit:  return integer(node.intValue);
    case Expr::RealLit: return constantText(node.realValue, Type::realType());
    case Expr::Var:
        if (node.isNamedConstant) return constantText(node.realValue, Type::realType());
        return place(node, false);
    case Expr::Index:   return place(node, false);
    case Expr::Dim:     return dimension(node);
    case Expr::Convert: return convert(node);
    case Expr::Binary:  return binary(node);
    case Expr::Call:    return call(node, nullptr);
    default:            return fixed("0");
    }
}

// A scalar where it is kept: a variable, or an element.
SToC::Text SToC::place(const Expr &node, bool isSaved) {
    std::vector<const Expr *> indexes;
    const Expr *const base = unravel(node, indexes);
    if (base->kind == Expr::Var && indexes.empty()) {
        const Variable &variable = variables_[base->symbol];
        Text made = variable.isPointer ? text("*" + variable.name, Prefix) : text(variable.name, Postfix);
        made.isFixed = constants_.count(base->symbol) != 0;
        return made;
    }
    if (base->kind != Expr::Var) {
        const View whole = view(*base, false);
        return text(within(whole.data, Postfix) + "[" + index(*indexes[0]).text + "]", Postfix);
    }
    const Variable &variable = variables_[base->symbol];
    const std::vector<std::string> texts = indexTexts(indexes, isSaved);
    if (!variable.isTable) return text(variable.name + "[" + offsetOf(variable, texts) + "]", Postfix);
    std::string name = variable.name;
    for (const std::string &each : texts) name += "[" + each + "]";
    return text(name, Postfix);
}

SToC::Text SToC::dimension(const Expr &node) {
    const Expr &array = *node.left;
    std::vector<std::string> sizes;
    if (array.kind == Expr::Var || array.kind == Expr::Index) {
        std::vector<const Expr *> indexes;
        const Expr *const base = unravel(array, indexes);
        const std::vector<std::string> &whole = variables_[base->symbol].sizes;
        sizes.assign(whole.begin() + static_cast<std::ptrdiff_t>(indexes.size()), whole.end());
        for (const Expr *each : indexes)
            if (facts_.hasEffects(each)) settled(value(*each), Type::intType(), true);
    } else {
        sizes = view(array, false).sizes;
    }
    double axis = 0;
    if (constant(*node.right, axis)) {
        const bool isThere = axis >= 0 && axis < static_cast<double>(sizes.size());
        const std::string size = isThere ? sizes[static_cast<std::vector<std::string>::size_type>(axis)] : "-1";
        Text made = text(size, size.find(' ') != std::string::npos ? Sum : isThere ? Postfix : Prefix);
        made.isFixed = true;
        return made;
    }
    const Text asked = settled(value(*node.right), Type::intType(), true);
    std::string choice;
    for (std::vector<std::string>::size_type i = 0; i < sizes.size(); ++i) choice += asked.text + " == " + std::to_string(i) + " ? " + sizes[i] + " : ";
    return text(choice + "-1", Choice);
}

SToC::Text SToC::convert(const Expr &node) {
    double known = 0;
    if (!node.type->isArray() && constant(node, known)) return constantText(known, node.type);
    const Type *const from = node.left->type;
    const Text given = value(*node.left);
    if (node.type == from) return given;
    if (node.type == Type::text()) return helper("c2s_letter", {given.text});
    if (from == Type::charType()) {
        const std::string code = "(unsigned char)" + within(given, Prefix);
        return text(node.type == Type::realType() ? "(double)" + code : code, Prefix);
    }
    if (node.type == Type::realType()) return text("(double)" + within(given, Prefix), Prefix);
    if (node.type == Type::intType()) return helper("c2s_to_int", {given.text, placeText()});
    return helper(from == Type::realType() ? "c2s_real_to_char" : "c2s_int_to_char", {given.text, placeText()});
}

// The text as C reads one, with its end mark.
std::string SToC::ended(const Expr &node) {
    if (node.kind == Expr::StrLit) return quoted(node.text);
    if (node.kind == Expr::Convert) return convert(node).text;
    if (node.kind == Expr::Binary) {
        const bool isLate = facts_.hasEffects(node.left) || facts_.hasEffects(node.right);
        std::string left = ended(*node.left);
        if (isLate) {
            const std::string kept = temporary("const char *");
            before_.push_back(kept + " = " + left);
            left = kept;
        }
        return helper("c2s_join", {left, ended(*node.right)}).text;
    }
    return endedView(view(node, false));
}

std::string SToC::endedView(const View &given) {
    if (given.isEnded || !facts_.fillsTexts()) return given.data.text;
    return helper("c2s_text", {given.data.text, given.sizes[0]}).text;
}

SToC::Text SToC::binary(const Expr &node) {
    if (node.left->type->isArray()) {
        includes_.insert("string");
        const std::string left = ended(*node.left);
        const std::string right = ended(*node.right);
        const bool isOrder = node.op != Expr::Equal && node.op != Expr::NotEqual;
        const std::string sign = node.op == Expr::Equal ? "==" : Expr::spelling(node.op);
        return text("strcmp(" + left + ", " + right + ") " + sign + " 0", isOrder ? Relation : Equality);
    }
    const Type *const type = node.left->type;
    const bool isInt = type == Type::intType();
    const bool isReal = type == Type::realType();

    // One operand of a sum in reals is enough to make a real of the other.
    const auto widens = [](const Expr &side) { return side.kind == Expr::Convert && side.left->type == Type::intType(); };
    const bool areLoose = isReal && (node.op == Expr::Power || !(widens(*node.left) && widens(*node.right)));
    std::vector<Text> sides = operands({node.left, node.right}, areLoose);
    const Text &left = sides[0];
    const Text &right = sides[1];

    double divisor = 0;
    const bool isSafe = constant(*node.right, divisor) && divisor != 0 && divisor != -1;
    // An array has at least one of everything, so its size less a little is an int.
    const bool isSize = node.left->kind == Expr::Dim && constant(*node.right, divisor) && divisor >= 0 && divisor < 1e6;
    if (isInt && isSize && node.op == Expr::Subtract) return text(within(left, Sum) + " - " + within(right, Product), Sum);
    const char *checked = nullptr;
    switch (node.op) {
    case Expr::Add:      checked = "c2s_add_int"; break;
    case Expr::Subtract: checked = "c2s_sub_int"; break;
    case Expr::Multiply: checked = "c2s_mul_int"; break;
    case Expr::Divide:   checked = isSafe ? nullptr : "c2s_div_int"; break;
    case Expr::Modulus:  checked = isSafe ? nullptr : "c2s_mod_int"; break;
    case Expr::Power:    checked = "c2s_pow_int"; break;
    default: break;
    }
    if (isInt && checked) return helper(checked, {left.text, right.text, placeText()});
    if (node.op == Expr::Power || node.op == Expr::Modulus) {
        if (isReal) {
            includes_.insert("math");
            return text((node.op == Expr::Power ? "pow(" : "fmod(") + left.text + ", " + right.text + ")", Postfix);
        }
    }
    if (node.op == Expr::And || node.op == Expr::Or) {
        // Both sides are always worked out.
        const auto truth = [](const Text &side, const Expr &from) {
            const bool isTest = from.kind == Expr::Binary && from.op >= Expr::Equal && from.type == Type::intType();
            return isTest ? "(" + side.text + ")" : "(" + within(side, Relation) + " != 0)";
        };
        const std::string sign = node.op == Expr::And ? " & " : " | ";
        return text(truth(left, *node.left) + sign + truth(right, *node.right), node.op == Expr::And ? BitAnd : BitOr);
    }

    static const std::map<Expr::Op, std::pair<const char *, Tier>> signs = {
        {Expr::Add, {" + ", Sum}}, {Expr::Subtract, {" - ", Sum}}, {Expr::Multiply, {" * ", Product}}, {Expr::Divide, {" / ", Product}},
        {Expr::Modulus, {" % ", Product}}, {Expr::Equal, {" == ", Equality}}, {Expr::NotEqual, {" != ", Equality}}, {Expr::Less, {" < ", Relation}},
        {Expr::Greater, {" > ", Relation}}, {Expr::LessEqual, {" <= ", Relation}}, {Expr::GreaterEqual, {" >= ", Relation}}};
    const std::pair<const char *, Tier> &sign = signs.at(node.op);
    std::string first = within(left, sign.second), second = within(right, static_cast<Tier>(sign.second + 1));
    if (sign.second == Equality || sign.second == Relation) {
        first = within(left, Sum);
        second = within(right, Sum);
        if (type == Type::charType() && sign.second == Relation) {
            first = "(unsigned char)" + within(left, Prefix);
            second = "(unsigned char)" + within(right, Prefix);
        }
    }
    return text(first + sign.first + second, sign.second);
}

// ---- calls ----

SToC::Text SToC::call(const Expr &node, const std::vector<std::string> *outputs) {
    if (node.builtin >= 0) return libraryCall(node);
    const Prototype &callee = *node.callee;
    if (callee.isBridged()) return foreignCall(node);
    if (callee.isForeign) return typedCall(node, outputs);
    const Function *called = reading_.program.find(callee.name);
    refuseRows(node);
    if (called->isPrelude) return preludeCall(node);

    std::vector<std::string> arguments = argumentsOf(node);
    std::vector<std::string> kept;
    if (callee.outputs.size() > 1) {
        for (std::vector<const Type *>::size_type i = 0; !outputs && i < callee.outputs.size(); ++i) kept.push_back(temporary(plainC(callee.outputs[i])));
        for (const std::string &each : kept) arguments.push_back("&" + each);
        if (outputs) arguments.insert(arguments.end(), outputs->begin(), outputs->end());
    }
    const std::string name = isTaken(callee.name) ? callee.name + "_f" : callee.name;
    const Text made = text(name + "(" + joined(arguments, ", ") + ")", Postfix);
    if (kept.empty()) return made;
    before_.push_back(made.text);
    return text(kept[0], Postfix);
}

// A row that readall gives has the room of its line. A row of C keeps its own.
void SToC::refuseRows(const Expr &node) {
    for (std::vector<Expr *>::size_type i = 0; i < node.items.size(); ++i) {
        const Symbol *const table = facts_.fillsRows(*node.callee, i) ? Facts::baseOf(node.items[i]) : nullptr;
        if (table && statement_ && facts_.isMeasuredAfter(*statement_, table, 1))
            refuse("rows as long as the lines read, where a row's own size is asked for or relied on");
    }
}

// An array goes as its first value and its sizes, a variable by reference as its address.
std::vector<std::string> SToC::argumentsOf(const Expr &node) {
    const Prototype &callee = *node.callee;
    std::vector<std::string> arguments;
    for (std::vector<Expr *>::size_type i = 0; i < node.items.size(); ++i) {
        const Expr &item = *node.items[i];
        const Param &input = callee.inputs[i];
        bool isLate = false, isFollowed = false;
        for (std::vector<Expr *>::size_type j = i + 1; j < node.items.size(); ++j) {
            double known = 0;
            isLate = isLate || facts_.hasEffects(node.items[j]);
            isFollowed = isFollowed || !constant(*node.items[j], known);
        }
        isLate = isLate || (isFollowed && facts_.hasEffects(&item));
        if (input.type->isArray()) {
            const View given = argumentView(item, isLate, facts_.writes(callee, i));
            arguments.push_back(given.data.text);
            for (const std::string &size : given.sizes) arguments.push_back(size);
        } else if (input.byReference) {
            const Text target = place(item, isLate);
            arguments.push_back(target.tier == Prefix ? target.text.substr(1) : "&" + target.text);
        } else {
            arguments.push_back(within(settled(loose(item), input.type, isLate), Assigning));
        }
    }
    return arguments;
}

// A text or a list that no variable holds is the function's own when it writes into it.
SToC::View SToC::argumentView(const Expr &item, bool isLate, bool isWritten) {
    if (item.kind == Expr::ArrayLit) return listView(item, !isWritten);
    if (isWritten && (item.kind == Expr::StrLit || isMadeText(item))) {
        View made;
        made.type = item.type;
        made.isEnded = true;
        made.data = text(temporary("char *"), Postfix);
        const std::string whole = item.kind == Expr::StrLit ? helper("c2s_join", {quoted(item.text), "\"\""}).text : ended(item);
        before_.push_back(made.data.text + " = " + whole);
        includes_.insert("string");
        made.sizes.push_back("(int)strlen(" + made.data.text + ") + 1");
        return made;
    }
    View given = view(item, isLate);
    if (isMadeText(item)) given.data = text("(char *)" + given.data.text, Prefix);
    return given;
}

// sin, max, len: the functions whose arguments decide between int and real.
SToC::Text SToC::libraryCall(const Expr &node) {
    const Builtin &row = builtin(node.builtin);
    const std::string name = row.name;
    if (row.shape == Builtin::Length) {
        const std::string size = view(*node.items[0], false).sizes[0];
        Text made = text(size, size.find(' ') == std::string::npos ? Postfix : Sum);
        made.isFixed = true;
        return made;
    }
    std::vector<const Expr *> items(node.items.begin(), node.items.end());
    std::vector<std::string> arguments;
    for (const Text &each : operands(items, true)) arguments.push_back(within(each, Assigning));
    const bool isInt = node.type == Type::intType();
    if (name == "max" || name == "min") return helper("c2s_" + name + (isInt ? "_int" : "_real"), arguments);
    if (name == "abs" && isInt) {
        arguments.push_back(placeText());
        return helper("c2s_abs_int", arguments);
    }
    borrow(name);
    return text((name == "abs" ? "fabs" : name) + "(" + joined(arguments, ", ") + ")", Postfix);
}

// A function of the library: from its header, or declared here where C90's headers do not have it.
void SToC::borrow(const std::string &name) {
    static const std::map<std::string, const char *> later = {
        {"acosh", "double acosh(double)"}, {"asinh", "double asinh(double)"}, {"atanh", "double atanh(double)"}, {"cbrt", "double cbrt(double)"},
        {"copysign", "double copysign(double, double)"}, {"erf", "double erf(double)"}, {"erfc", "double erfc(double)"}, {"exp2", "double exp2(double)"},
        {"expm1", "double expm1(double)"}, {"fdim", "double fdim(double, double)"}, {"fma", "double fma(double, double, double)"},
        {"fmax", "double fmax(double, double)"}, {"fmin", "double fmin(double, double)"}, {"hypot", "double hypot(double, double)"},
        {"ilogb", "int ilogb(double)"}, {"lgamma", "double lgamma(double)"}, {"log1p", "double log1p(double)"}, {"log2", "double log2(double)"},
        {"logb", "double logb(double)"}, {"nan", "double nan(const char *)"}, {"nearbyint", "double nearbyint(double)"},
        {"nextafter", "double nextafter(double, double)"}, {"remainder", "double remainder(double, double)"},
        {"remquo", "double remquo(double, double, int *)"}, {"rint", "double rint(double)"}, {"round", "double round(double)"},
        {"scalbln", "double scalbln(double, long)"}, {"scalbn", "double scalbn(double, int)"}, {"tgamma", "double tgamma(double)"},
        {"trunc", "double trunc(double)"}, {"isblank", "int (isblank)(int)"}, {"_Exit", "void _Exit(int)"}, {"feclearexcept", "int feclearexcept(int)"},
        {"fegetround", "int fegetround(void)"}, {"fesetround", "int fesetround(int)"}, {"fetestexcept", "int fetestexcept(int)"}};
    const std::map<std::string, const char *>::const_iterator found = later.find(name);
    if (found != later.end()) beyondC90_.insert(found->second);
    else includes_.insert(headerOf(name));
}
// The rest of the library, where C's own types stand between: a size is an int here, and a long answer must fit one.
SToC::Text SToC::typedCall(const Expr &node, const std::vector<std::string> *outputs) {
    const std::string &name = node.text;
    const Prototype &callee = *node.callee;
    std::vector<std::string> arguments;
    View into;
    for (std::vector<Expr *>::size_type i = 0; i < node.items.size(); ++i) {
        const Expr &item = *node.items[i];
        bool isLate = false, isFollowed = false;
        for (std::vector<Expr *>::size_type j = i + 1; j < node.items.size(); ++j) {
            isLate = isLate || facts_.hasEffects(node.items[j]);
            isFollowed = true;
        }
        isLate = isLate || (isFollowed && facts_.hasEffects(&item));
        if (facts_.writes(callee, i)) into = argumentView(item, isLate, true);
        else if (callee.inputs[i].type->isArray()) arguments.push_back(ended(item));
        else arguments.push_back(within(settled(loose(item), callee.inputs[i].type, isLate), Assigning));
    }

    if (name == "open" || name == "create") return helper("c2s_open", {arguments[0], name == "open" ? "\"rb\"" : "\"wb\""});
    if (name == "read" || name == "write" || name == "close") return helper("c2s_" + name, arguments);

    const std::string at = placeText();
    const std::string label = "\"" + name + "\"";
    if (name == "atoi" || name == "atol" || name == "atoll") return helper("c2s_whole", {label, arguments[0], at});
    borrow(name == "lround" || name == "llround" ? "round" : name == "lrint" || name == "llrint" ? "rint" : name == "labs" ? "fabs" : name);
    if (name == "lround" || name == "llround") return helper("c2s_in_range", {label, "round(" + arguments[0] + ")", at});
    if (name == "lrint" || name == "llrint") return helper("c2s_in_range", {label, "rint(" + arguments[0] + ")", at});
    if (name == "labs") return helper("c2s_in_range", {label, "fabs(" + arguments[0] + ")", at});
    if (name == "clock") return text("(int)clock()", Prefix);
    if (name == "time") return text("(int)time(0)", Prefix);
    if (name == "difftime") return text("difftime((time_t)(" + arguments[0] + "), (time_t)(" + arguments[1] + "))", Postfix);
    if (name == "scalbln") arguments[1] = "(long)(" + arguments[1] + ")";
    if (name == "strncmp" || name == "mblen") arguments.back() = "(size_t)(" + arguments.back() + ")";
    if (name == "srand") arguments[0] = "(unsigned int)(" + arguments[0] + ")";
    if (name == "strcspn" || name == "strspn" || name == "strlen") return text("(int)" + name + "(" + joined(arguments, ", ") + ")", Prefix);
    if (name == "frexp" || name == "modf" || name == "remquo") {
        // The first answer is the function's, the second comes back through an address.
        const std::string second = outputs && outputs->size() == 2 ? (*outputs)[1] : "&" + temporary(plainC(callee.outputs[1]));
        arguments.push_back(second);
        const Text made = text(name + "(" + joined(arguments, ", ") + ")", Postfix);
        if (outputs) return made;
        const std::string first = temporary(plainC(callee.outputs[0]));
        before_.push_back(first + " = " + made.text);
        return text(first, Postfix);
    }

    const std::string whole = name + "(" + joined(arguments, ", ") + ")";
    if (name == "getenv" || name == "strerror" || name == "setlocale") {
        std::string answer = whole;
        if (name != "strerror") {
            answer = temporary("const char *");
            before_.push_back(answer + " = " + whole);
            if (name == "setlocale") before_.push_back(helper("c2s_done", {label, answer + " != 0", "0", at}).text);
            else answer = answer + " != 0 ? " + answer + " : \"\"";
        }
        return helper("c2s_set_text", {into.data.text, into.sizes[0], answer});
    }
    if (name == "remove" || name == "rename" || name == "puts" || name == "putchar") {
        const std::string kept = temporary("int");
        before_.push_back(kept + " = " + whole);
        return helper("c2s_done", {label, kept + (name[0] == 'r' ? " == 0" : " >= 0"), kept, at});
    }
    return text(whole, Postfix);
}

// readall and writeall
SToC::Text SToC::preludeCall(const Expr &node) {
    const bool isLate = facts_.hasEffects(node.items[1]);
    const Text file = settled(value(*node.items[0]), Type::intType(), isLate);
    const View page = argumentView(*node.items[1], false, node.text == "readall");
    if (node.text == "writeall") return helper("c2s_write_rows", {file.text, page.data.text, page.sizes[0], page.sizes[1]});
    return helper("c2s_read_rows", {file.text, page.data.text, page.sizes[0], page.sizes[1], placeText()});
}

// A function of C that the program declares: the counts of its arrays are put where it takes them.
SToC::Text SToC::foreignCall(const Expr &node) {
    const ForeignFunction *foreign = nullptr;
    for (const ForeignFunction &each : reading_.foreign)
        if (each.name == node.callee->name) foreign = &each;
    if (!foreign || foreign->language != Prototype::C90) {
        refuse("a call of '" + node.callee->foreignName + "', a function of C++");
        return fixed("0");
    }
    std::map<std::string, std::string> counts;
    std::vector<std::string> given;
    for (std::vector<Expr *>::size_type i = 0; i < node.items.size(); ++i) {
        const Expr &item = *node.items[i];
        const Param &input = node.callee->inputs[i];
        bool isLate = false;
        for (std::vector<Expr *>::size_type j = i + 1; j < node.items.size(); ++j) isLate = isLate || facts_.hasEffects(node.items[j]);
        if (!input.type->isArray()) {
            const Text target = input.byReference ? place(item, isLate) : settled(loose(item), input.type, isLate || (i + 1 < node.items.size() && facts_.hasEffects(&item)));
            given.push_back(!input.byReference ? within(target, Assigning) : target.tier == Prefix ? target.text.substr(1) : "&" + target.text);
            continue;
        }
        const View array = argumentView(item, isLate, item.kind != Expr::StrLit);
        for (std::vector<std::string>::size_type axis = 0; axis < input.counts.size(); ++axis)
            if (!input.counts[axis].empty()) counts[input.counts[axis]] = array.sizes[axis];
        if (array.sizes.size() == 1) {
            given.push_back(array.data.text);
            continue;
        }
        // C takes a table as the addresses of its rows.
        if (!isNumber(array.sizes[0]) || std::stoll(array.sizes[0]) > 64) {
            refuse("a table given to a function of C, with rows that cannot be counted here");
            continue;
        }
        const std::string rows = fresh("rows");
        tops_.push_back(std::string(plainC(item.type)) + " *" + rows + "[" + array.sizes[0] + "];");
        for (long long row = 0; row < std::stoll(array.sizes[0]); ++row)
            before_.push_back(rows + "[" + std::to_string(row) + "] = " + array.row(std::to_string(row)).data.text);
        given.push_back("(void *)" + rows);
    }
    std::vector<std::string> arguments;
    std::vector<std::string>::size_type next = 0;
    for (const Taken &taken : foreign->taken) arguments.push_back(taken.isCount ? counts[taken.name] : next < given.size() ? given[next++] : "0");
    return text(foreign->foreignName + "(" + joined(arguments, ", ") + ")", Postfix);
}

}
