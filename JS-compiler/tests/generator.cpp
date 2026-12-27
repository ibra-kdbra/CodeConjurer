#include "generator.h"

namespace jsteps::testing {

namespace {

// Levels of binding, from the comma to literals.
enum Level {
    kComma, kAssign, kCondition, kNullish, kOr, kAnd, kBitOr, kBitXor, kBitAnd, kEqual, kRelation, kShift,
    kSum, kProduct, kPower, kUnary, kPostfix, kMember, kPrimary
};

struct Operator {
    const char* text;
    int level;
};

// Helpers of every program. `keep` stops texts and nested values from growing
// without end, `fuel` does the same for calls.
constexpr const char* kPrelude = R"js(let fuel = 300;
Object.getPrototypeOf(() => 0).toString = function () { return 'function'; };
Error.prototype.toString = function () { return this.name; };
function weigh(v, sum) {
  if (sum > 60 || typeof v !== 'object' || v === null) return sum + 1;
  for (const k in v) sum = weigh(v[k], sum + 1);
  return sum + 1;
}
function keep(v) {
  if (typeof v === 'string') return v.length > 200 ? v.slice(0, 40) : v;
  return weigh(v, 0) > 60 ? null : v;
}
const plain = v => v !== null && (typeof v === 'object' || typeof v === 'function') ? typeof v : keep(v);
function say(v, depth) {
  if (typeof v === 'function') return 'f';
  if (typeof v === 'string') return JSON.stringify(v.length > 60 ? v.slice(0, 60) + v.length : v);
  if (typeof v !== 'object' || v === null) return Object.is(v, -0) ? '-0' : String(v);
  if (depth > 3) return '...';
  if (v instanceof Error) return v.name;
  if (Array.isArray(v)) return '[' + v.length + ':' + v.slice(0, 12).map(x => say(x, depth + 1)).join() + ']';
  return '{' + Object.keys(v).slice(0, 12).map(k => k + ':' + say(v[k], depth + 1)).join() + '}';
}
function show(...all) { console.log(all.map(v => say(v, 0)).join(' ')); }
function look(v) {
  const t = JSON.stringify(v);
  // node breaks longer lists into several lines, which jsteps does not do.
  const isShort = t !== undefined && t.length < 40 && t.split(',').length < 7;
  if (isShort && !t.includes('null') && !t.includes('{}')) console.log(v);
}
const later = [];
)js";

}  // namespace

std::uint64_t Random::next() {
    state_ += 0x9E3779B97F4A7C15u;
    std::uint64_t value = state_;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9u;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBu;
    return value ^ (value >> 31);
}

void ProgramGenerator::declare(const std::string& name, Kind kind, bool ofFunction) {
    scopes_.back().push_back({name, kind, ofFunction, function_});
}

const ProgramGenerator::Variable* ProgramGenerator::pick(std::initializer_list<Kind> kinds) {
    const Variable* found = nullptr;
    std::uint32_t count = 0;
    for (const auto& scope : scopes_) {
        for (const Variable& variable : scope) {
            for (const Kind kind : kinds) {
                if (variable.kind == kind && random_.below(++count) == 0) {
                    found = &variable;
                }
            }
        }
    }
    return found;
}

std::string ProgramGenerator::visible(std::initializer_list<Kind> kinds, const std::string& otherwise) {
    const Variable* found = pick(kinds);
    return found == nullptr ? otherwise : found->name;
}

// ------------------------------------------------------------- expressions

std::string ProgramGenerator::number() {
    static const std::vector<std::string> kNumbers = {
        "0", "1", "2", "3", "7", "10", "255", "0.5", "1.25", ".1", "5.", "1e21", "1e-7", "2147483647", "2147483648",
        "4294967295", "4294967296", "0xff", "0b101", "0o17", "1_000", "9007199254740993", "123.456", "1e300", "5e-324",
    };
    return random_.chance(50) ? std::to_string(random_.below(12)) : random_.of(kNumbers);
}

std::string ProgramGenerator::text() {
    static const std::vector<std::string> kTexts = {
        "''", "'a'", "'b'", "\"c\"", "'abc'", "'10'", "'0'", "' 12 '", "'0x1f'", "'1e3'", "'a,b,c'", "'\\n'",
        "'it\\'s'", "'\\u00e4\\u{1F600}'", "'length'", "'NaN'", "'xyzzy'", "'-5'",
    };
    return random_.of(kTexts);
}

ProgramGenerator::Expression ProgramGenerator::literal() {
    switch (random_.below(10)) {
        case 0: return {"true", kPrimary};
        case 1: return {"false", kPrimary};
        case 2: return {"null", kPrimary};
        case 3: return {"undefined", kPrimary};
        case 4: return {random_.chance(50) ? "NaN" : "-0", kUnary};
        case 5:
        case 6: return {text(), kPrimary};
        case 7: return {"-" + number(), kUnary};
        default: return {number(), kPrimary};
    }
}

std::string ProgramGenerator::at(int depth, int level) {
    const Expression made = expression(depth);
    return made.level < level || random_.chance(4) ? "(" + made.text + ")" : made.text;
}

std::string ProgramGenerator::base(int depth) {
    const std::string made = at(depth, kMember);
    return made[0] == '.' || (made[0] >= '0' && made[0] <= '9') ? "(" + made + ")" : made;
}

std::string ProgramGenerator::key(int depth) {
    switch (random_.below(4)) {
        case 0: return "." + std::string(1, static_cast<char>('a' + random_.below(4)));
        case 1: return "['" + std::string(1, static_cast<char>('a' + random_.below(4))) + "']";
        case 2: return "[" + std::to_string(random_.below(4)) + "]";
        default: return "[" + at(depth - 1, kShift) + " & 3]";
    }
}

std::string ProgramGenerator::target(int depth) {
    if (random_.chance(60)) {
        if (const Variable* variable = pick({Kind::Value})) {
            return variable->name;
        }
    }
    return visible({Kind::Object}, "later") + key(depth);
}

std::string ProgramGenerator::arguments(int depth) {
    std::string out;
    for (std::uint32_t i = 0, count = random_.below(4); i < count; ++i) {
        out += i > 0 ? ", " : "";
        out += random_.chance(10) ? "..." + collection(depth - 1).text : at(depth - 1, kAssign);
    }
    return out;
}

ProgramGenerator::Expression ProgramGenerator::operation(int depth) {
    static const std::vector<Operator> kOperators = {
        {"+", kSum}, {"+", kSum}, {"+", kSum}, {"-", kSum}, {"*", kProduct}, {"/", kProduct}, {"%", kProduct},
        {"<<", kShift}, {">>", kShift}, {">>>", kShift}, {"&", kBitAnd}, {"|", kBitOr}, {"^", kBitXor},
        {"<", kRelation}, {"<=", kRelation}, {">", kRelation}, {">=", kRelation}, {"==", kEqual}, {"!=", kEqual},
        {"===", kEqual}, {"!==", kEqual}, {"&&", kAnd}, {"||", kOr}, {"??", kNullish},
    };
    switch (random_.below(14)) {
        case 0: return {(random_.chance(50) ? "!" : "typeof ") + at(depth - 1, kUnary), kUnary};
        case 1: return {(random_.chance(50) ? "- " : "+ ") + at(depth - 1, kUnary), kUnary};
        case 2: return {(random_.chance(50) ? "~" : "void ") + at(depth - 1, kUnary), kUnary};
        case 3: {
            const std::string condition = at(depth - 1, kNullish);
            const std::string first = at(depth - 1, kAssign);
            return {condition + " ? " + first + " : " + at(depth - 1, kAssign), kCondition};
        }
        case 4: return {std::to_string(random_.below(5)) + " ** " + std::to_string(random_.below(7)), kPower};
        case 5:
            return {"'" + std::string(1, static_cast<char>('a' + random_.below(4))) + "' in " +
                        visible({Kind::Object, Kind::List}, "later"),
                    kRelation};
        case 6: return {at(depth - 1, kRelation) + " instanceof " + visible({Kind::Maker}, "Error"), kRelation};
        case 7: return {at(depth - 1, kComma) + ", " + at(depth - 1, kAssign), kComma};
        default: break;
    }
    const Operator& chosen = random_.of(kOperators);
    if (chosen.level == kNullish) {  // must not be mixed with || and &&
        const std::string left = at(depth - 1, kBitOr);
        return {left + " ?? " + at(depth - 1, kBitOr), kNullish};
    }
    const std::string left = at(depth - 1, chosen.level);
    return {left + " " + chosen.text + " " + at(depth - 1, chosen.level + 1), chosen.level};
}

ProgramGenerator::Expression ProgramGenerator::assignment(int depth) {
    static const std::vector<std::string> kCompound = {"-=", "*=", "/=", "%=", "<<=", ">>=", ">>>=",
                                                       "&=", "|=", "^=", "&&=", "||=", "?\?="};
    const std::string where = target(depth);
    switch (random_.below(7)) {
        case 0: return {random_.chance(50) ? "++" + where : "--" + where, kUnary};
        case 1: return {where + (random_.chance(50) ? "++" : "--"), kPostfix};
        case 2: return {where + " += " + (random_.chance(50) ? number() : text()), kAssign};
        case 3: return {where + " " + random_.of(kCompound) + " keep(" + at(depth - 1, kAssign) + ")", kAssign};
        case 4: {
            const std::string other = target(depth);
            const std::string value = collection(depth - 1).text;
            // Some versions of node refuse this in a list of arguments unless it
            // stands in parentheses.
            return {"([" + where + ", " + other + " = " + literal().text + "] = " + value + ")", kPrimary};
        }
        default: return {where + " = keep(" + at(depth - 1, kAssign) + ")", kAssign};
    }
}

ProgramGenerator::Expression ProgramGenerator::collection(int depth) {
    std::string out;
    const std::uint32_t count = random_.below(5);
    const bool list = random_.chance(55);
    // node 22 puts the properties of { ...x, a: 1, b: 2, a: 3 } into another order
    // than the standard, so names behind a spread do not repeat.
    bool distinct = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        out += i > 0 ? ", " : "";
        if (random_.chance(8)) {
            // Without the limit a recursive function could double its arguments.
            out += list ? "..." + visible({Kind::List}, "later") + ".slice(0, 5)" : "..." + visible({Kind::Object}, "{}");
            distinct = true;
        } else if (list) {
            out += at(depth - 1, kAssign);
        } else {
            const std::string name(1, static_cast<char>('a' + (distinct ? i : random_.below(4))));
            const Variable* same = !distinct && random_.chance(15) ? pick({Kind::Value, Kind::Fixed}) : nullptr;
            out += same != nullptr            ? same->name
                   : random_.chance(15) ? "[" + at(depth - 1, kAssign) + "]: " + at(depth - 1, kAssign)
                   : random_.chance(10) ? std::to_string(random_.below(20)) + ": " + at(depth - 1, kAssign)
                                        : name + ": " + at(depth - 1, kAssign);
        }
    }
    return {list ? "[" + out + "]" : "({" + out + "})", kPrimary};
}

// A function value; its parameters can be seen in its body.
std::string ProgramGenerator::callback(int depth) {
    const std::string first = name('p');
    const std::string second = name('p');
    scopes_.emplace_back();
    declare(first, Kind::Value);
    declare(second, Kind::Value);
    std::string value = at(depth - 1, kAssign);
    scopes_.pop_back();
    if (random_.chance(20)) {
        return "function (" + first + ", " + second + " = " + literal().text + ") { return " + value + "; }";
    }
    if (value[0] == '{') {
        value = "(" + value + ")";
    }
    return "(" + first + ", " + second + ") => " + value;
}

ProgramGenerator::Expression ProgramGenerator::methodOfList(int depth) {
    const std::string list = visible({Kind::List}, "[3, 1, 2]");
    const std::string small = std::to_string(static_cast<int>(random_.below(7)) - 2);
    switch (random_.below(20)) {
        case 0: return {list + ".map(" + callback(depth) + ")", kMember};
        case 1: return {list + ".filter(" + callback(depth) + ")", kMember};
        case 2: return {list + ".reduce(" + callback(depth) + ", " + literal().text + ")", kMember};
        case 3: return {list + ".some(" + callback(depth) + ")", kMember};
        case 4: return {list + ".every(" + callback(depth) + ")", kMember};
        case 5: return {list + ".find(" + callback(depth) + ")", kMember};
        case 6: return {list + ".forEach(" + callback(depth) + ")", kMember};
        case 7: return {list + ".slice(" + small + ")", kMember};
        case 8: return {list + ".concat(" + at(depth - 1, kAssign) + ").length", kMember};
        case 9: return {list + ".join(" + text() + ")", kMember};
        case 10: return {list + ".indexOf(" + at(depth - 1, kAssign) + ")", kMember};
        case 11: return {list + ".includes(" + at(depth - 1, kAssign) + ")", kMember};
        case 12: return {list + ".slice().reverse()", kMember};
        case 13: return {list + ".slice().sort()", kMember};
        case 14: return {list + ".splice(" + small + ", 1, plain(" + at(depth - 1, kAssign) + "))", kMember};
        case 15: return {list + ".pop()", kMember};
        case 16: return {list + ".shift()", kMember};
        case 17: return {list + ".unshift(plain(" + at(depth - 1, kAssign) + "))", kMember};
        case 18: return {list + "[" + at(depth - 1, kShift) + " & 7]", kMember};
        default: return {list + ".push(plain(" + at(depth - 1, kAssign) + "))", kMember};
    }
}

ProgramGenerator::Expression ProgramGenerator::methodOfText(int depth) {
    const std::string value = random_.chance(40) ? text() : "String(" + at(depth - 1, kAssign) + ")";
    const std::string small = std::to_string(static_cast<int>(random_.below(7)) - 2);
    switch (random_.below(16)) {
        case 0: return {value + ".length", kMember};
        case 1: return {value + ".charAt(" + small + ")", kMember};
        case 2: return {value + ".charCodeAt(" + small + ")", kMember};
        case 3: return {value + ".indexOf(" + text() + ")", kMember};
        case 4: return {value + ".slice(" + small + ")", kMember};
        case 5: return {value + ".substring(" + small + ", " + std::to_string(random_.below(5)) + ")", kMember};
        case 6: return {value + ".split(" + text() + ")", kMember};
        case 7: return {value + ".toUpperCase()", kMember};
        case 8: return {value + ".trim()", kMember};
        case 9: return {value + ".padStart(" + std::to_string(random_.below(9)) + ", " + text() + ")", kMember};
        case 10: return {value + ".replaceAll(" + text() + ", " + text() + ")", kMember};
        case 11: return {value + ".repeat(" + std::to_string(random_.below(4)) + ")", kMember};
        case 12: return {value + "[" + std::to_string(random_.below(4)) + "]", kMember};
        case 13: return {"parseInt(" + value + ")", kMember};
        case 14: return {"Number(" + value + ")", kMember};
        default: return {value + ".startsWith(" + text() + ")", kMember};
    }
}

ProgramGenerator::Expression ProgramGenerator::call(int depth) {
    static const std::vector<std::string> kMath = {"floor", "abs", "round", "trunc", "sign", "sqrt", "max", "min", "ceil"};
    switch (random_.below(8)) {
        case 0: return {"Math." + random_.of(kMath) + "(" + arguments(depth) + ")", kMember};
        case 1: return methodOfList(depth);
        case 2: return methodOfText(depth);
        case 3:
            if (const Variable* maker = pick({Kind::Maker})) {
                return {"new " + maker->name + "(" + arguments(depth) + ")", kMember};
            }
            [[fallthrough]];
        case 4: return {"(" + callback(depth) + ")(" + arguments(depth) + ")", kMember};
        case 5: {
            const std::string object = visible({Kind::Object}, "later");
            return {object + (random_.chance(50) ? ".m?.(" : "?.m(") + arguments(depth) + ")", kMember};
        }
        default:
            if (const Variable* function = pick({Kind::Function})) {
                return {function->name + "(" + arguments(depth) + ")", kMember};
            }
            return methodOfList(depth);
    }
}

ProgramGenerator::Expression ProgramGenerator::expression(int depth) {
    if (depth <= 0 || --budget_ < 0) {
        const Variable* variable = random_.chance(65) ? pick({Kind::Value, Kind::Value, Kind::Fixed}) : nullptr;
        return variable == nullptr ? literal() : Expression{variable->name, kPrimary};
    }
    if (random_.chance(12)) {
        if (const Variable* function = pick({Kind::Function})) {
            return {function->name + "(" + arguments(depth) + ")", kMember};
        }
    }
    switch (random_.below(20)) {
        case 0:
        case 1: return expression(0);
        case 2:
        case 3: return assignment(depth);
        case 4:
        case 5:
        case 6: return call(depth);
        case 7: return collection(depth);
        case 8: return {"`" + std::string(random_.chance(50) ? "t " : "") + "${" + at(depth - 1, kComma) + "}\\n${" +
                            at(depth - 1, kComma) + "}`", kPrimary};
        case 9: return {base(depth - 1) + "?." + static_cast<char>('a' + random_.below(4)) + key(depth), kMember};
        case 10: return {visible({Kind::Object, Kind::List}, "later") + key(depth), kMember};
        case 11: return {"delete " + visible({Kind::Object}, "later") + key(depth), kUnary};
        case 12:
            if (hasArguments_) {
                return {random_.chance(40) ? "arguments.length" : "arguments[" + std::to_string(random_.below(3)) + "]",
                        kMember};
            }
            return {"typeof nowhere", kUnary};
        default: return operation(depth);
    }
}

// -------------------------------------------------------------- statements

std::string ProgramGenerator::statements(int depth, int count) {
    // Some functions are called above the place where they stand.
    std::vector<std::string> promised;
    if (depth > 1 && random_.chance(25)) {
        promised.push_back(name('f'));
        declare(promised.back(), Kind::Function);
    }
    std::string out;
    for (int i = 0; i < count; ++i) {
        out += statement(depth);
    }
    for (const std::string& each : promised) {
        out = line("show(" + each + "(" + arguments(1) + "));") + out + function(each, depth - 1);
    }
    return out;
}

std::string ProgramGenerator::body(int depth) {
    scopes_.emplace_back();
    ++indent_;
    std::string out = statements(depth, 1 + static_cast<int>(random_.below(3)));
    --indent_;
    scopes_.pop_back();
    return out;
}

std::string ProgramGenerator::block(int depth) { return "{\n" + body(depth) + std::string(indent_ * 2, ' ') + "}"; }

std::string ProgramGenerator::functionBody(int depth) {
    const int outer = function_;
    function_ = ++functions_;
    ++indent_;
    std::string out = line("if (--fuel < 0) return 'spent';");
    out += statements(depth, 1 + static_cast<int>(random_.below(4)));
    if (random_.chance(70)) {
        out += line("return keep(" + at(2, kAssign) + ");");
    }
    --indent_;
    function_ = outer;
    return "{\n" + out + std::string(indent_ * 2, ' ') + "}";
}

std::string ProgramGenerator::function(const std::string& given, int depth) {
    const std::string first = name('p');
    const std::string second = name('p');
    const std::string rest = name('l');
    const bool hadArguments = hasArguments_;
    hasArguments_ = true;
    scopes_.emplace_back();
    const int own = function_;
    function_ = functions_ + 1;
    declare(first, Kind::Value, true);
    declare(second, Kind::Value, true);
    std::string parameters = first + ", " + second;
    if (random_.chance(30)) {
        parameters += " = " + at(1, kAssign);
    }
    if (random_.chance(30)) {
        parameters += ", ..." + rest;
        declare(rest, Kind::List, true);
    }
    function_ = own;
    std::string out = line("function " + given + "(" + parameters + ") " + functionBody(depth));
    scopes_.pop_back();
    hasArguments_ = hadArguments;
    return out;
}

std::string ProgramGenerator::declaration(int depth) {
    switch (random_.below(9)) {
        case 0: {
            const std::string made = name('o');
            std::string value = "{ a: " + at(1, kAssign) + ", b: " + at(1, kAssign);
            if (random_.chance(40)) {
                const bool hadArguments = hasArguments_;
                hasArguments_ = true;
                value += ", m(...all) { return this.a === undefined ? all : arguments.length + " + at(1, kPrimary) + "; }";
                hasArguments_ = hadArguments;
            }
            declare(made, Kind::Object);
            return line("const " + made + " = " + value + " };");
        }
        case 1: {
            const std::string made = name('l');
            std::string value;
            for (std::uint32_t i = 0, count = random_.below(6); i < count; ++i) {
                value += (i > 0 ? ", " : "") + literal().text;
            }
            declare(made, Kind::List);
            return line("const " + made + " = [" + value + "];");
        }
        case 2: {
            const std::string made = name('v');
            const std::string value = at(depth, kAssign);
            const Variable* again = random_.chance(25) ? pick({Kind::Value}) : nullptr;
            if (again != nullptr && again->ofFunction && again->function == function_) {
                return line("var " + again->name + (random_.chance(50) ? ";" : " = keep(" + value + ");"));
            }
            // Belongs to the function, but may be read only from here on; the name
            // is not known to the generator outside of this block.
            declare(made, Kind::Value, true);
            return line("var " + made + " = keep(" + value + ");");
        }
        case 3: {
            const std::string first = name('v');
            const std::string second = name('v');
            const std::string rest = name('v');
            const bool list = random_.chance(50);
            const std::string value = random_.chance(80) ? collection(depth).text : at(depth, kAssign);
            const std::string usual = at(1, kAssign);
            declare(first, Kind::Value);
            declare(second, Kind::Value);
            declare(rest, Kind::Value);
            return line(list ? "let [" + first + ", " + second + " = " + usual + ", ..." + rest + "] = " + value + ";"
                             : "let { a: " + first + ", b: " + second + " = " + usual + ", ..." + rest + " } = " + value + ";");
        }
        case 4: {
            const std::string made = name('K');
            const std::string out = line("function " + made + "(x) { this.a = x; this.b = arguments.length; }") +
                                    line(made + ".prototype.m = function (y) { return this.a + y; };");
            declare(made, Kind::Maker);
            return out;
        }
        default: {
            // Sometimes the name hides a variable from outside, whose value then
            // cannot be read any more in this block before the declaration.
            const std::string value = at(depth, kAssign);
            const Variable* hidden = random_.chance(15) ? pick({Kind::Value, Kind::Fixed}) : nullptr;
            bool usable = hidden != nullptr && !(hidden->ofFunction && hidden->function == function_);
            const std::string made = usable ? hidden->name : name('v');
            for (const Variable& other : scopes_.back()) {
                usable = usable && other.name != made;
            }
            const std::string final = hidden != nullptr && !usable ? name('v') : made;
            const bool fixed = random_.chance(30);
            declare(final, fixed ? Kind::Fixed : Kind::Value);
            return line((fixed ? "const " : "let ") + final + " = keep(" + value + ");");
        }
    }
}

std::string ProgramGenerator::loop(int depth) {
    const std::string label = random_.chance(40) ? name('L') : "";
    const std::string counter = name('i');
    const std::string count = std::to_string(1 + random_.below(4));
    const std::string start = label.empty() ? "" : label + ": ";
    jumps_.push_back({label, true, false, function_});
    scopes_.emplace_back();
    std::string out;
    switch (random_.below(6)) {
        case 0:
        case 1: {
            declare(counter, Kind::Fixed);
            const std::string condition = random_.chance(20) ? " && " + at(1, kBitOr) : "";
            out = line(start + "for (let " + counter + " = 0; " + counter + " < " + count + condition + "; " + counter +
                       (random_.chance(80) ? "++" : " += 2") + ") " + block(depth - 1));
            break;
        }
        case 2: {
            const std::string element = name('v');
            const std::string over = random_.chance(50) ? collection(1).text : visible({Kind::List}, "'aXb'") + ".slice()";
            declare(element, Kind::Value);
            out = line(start + "for (" + (random_.chance(60) ? "let " : "var ") + element + " of " + over + ") " +
                       block(depth - 1));
            break;
        }
        case 3: {
            const std::string element = name('v');
            const std::string over = visible({Kind::Object}, "{ z: 1, 5: 2 }");
            declare(element, Kind::Value);
            out = line(start + "for (let " + element + " in Object.assign({}, " + over + ")) " + block(depth - 1));
            break;
        }
        case 4: {
            const std::string condition = random_.chance(30) ? " && " + at(1, kBitOr) : "";
            out = line("let " + counter + " = " + count + ";") +
                  line(start + "while (" + counter + "-- > 0" + condition + ") " + block(depth - 1));
            break;
        }
        default:
            out = line("let " + counter + " = " + count + ";") +
                  line(start + "do " + block(depth - 1) + " while (--" + counter + " > 0);");
            break;
    }
    scopes_.pop_back();
    jumps_.pop_back();
    return out;
}

std::string ProgramGenerator::choice(int depth) {
    if (random_.chance(65)) {
        std::string out = "if (" + at(2, kComma) + ") " + block(depth - 1);
        while (random_.chance(30)) {
            out += " else if (" + at(1, kComma) + ") " + block(depth - 1);
        }
        return line(out + (random_.chance(50) ? " else " + block(depth - 1) : ""));
    }
    std::string out = "switch (" + at(2, kComma) + ") {\n";
    jumps_.push_back({"", false, false, function_});
    scopes_.emplace_back();
    const std::uint32_t count = random_.below(4);
    const std::uint32_t usual = random_.below(6);
    for (std::uint32_t i = 0; i <= count; ++i) {
        ++indent_;
        out += line(i == usual ? "default:" : "case " + at(1, kComma) + ":");
        ++indent_;
        out += statements(depth - 1, static_cast<int>(random_.below(3)));
        out += random_.chance(50) ? line("break;") : "";
        indent_ -= 2;
    }
    scopes_.pop_back();
    jumps_.pop_back();
    return line(out + std::string(indent_ * 2, ' ') + "}");
}

std::string ProgramGenerator::trial(int depth) {
    std::string out = "try " + block(depth - 1);
    const bool catches = random_.chance(80);
    if (catches) {
        const std::string caught = name('e');
        scopes_.emplace_back();
        // Counts like a var, because the block must not declare the name again.
        declare(caught, Kind::Value, true);
        out += " catch (" + caught + ") " + block(depth - 1);
        scopes_.pop_back();
    }
    return line(out + (!catches || random_.chance(40) ? " finally " + block(depth - 1) : ""));
}

std::string ProgramGenerator::jump(int depth) {
    std::vector<std::string> possible;
    for (std::size_t i = jumps_.size(); i-- > 0 && jumps_[i].function == function_;) {
        const Jump& around = jumps_[i];
        if (!around.label.empty()) {
            possible.push_back("break " + around.label + ";");
            if (around.isLoop) {
                possible.push_back("continue " + around.label + ";");
            }
        }
        if (!around.needsLabel) {
            possible.emplace_back("break;");
            if (around.isLoop) {
                possible.emplace_back("continue;");
            }
        }
        if (!around.needsLabel && !around.isLoop) {
            break;  // a switch hides the unnamed jumps to the outside
        }
    }
    if (function_ != 0) {
        possible.push_back("return keep(" + at(depth, kAssign) + ");");
    }
    possible.push_back("throw " + (random_.chance(50) ? "new RangeError(" + text() + ")" : at(1, kAssign)) + ";");
    const std::string chosen = random_.of(possible);
    return line(random_.chance(60) ? "if (" + at(1, kComma) + ") " + chosen : chosen);
}

// A try block and a finally block that both may jump. The second jump takes the
// first one back, together with its value or exception.
std::string ProgramGenerator::rivalJumps(int depth) {
    const std::string label = name('L');
    jumps_.push_back({label, false, true, function_});
    const auto part = [&](const std::string& usual) {
        scopes_.emplace_back();
        ++indent_;
        std::string out = statements(depth - 1, static_cast<int>(random_.below(2)));
        out += random_.chance(50) ? line(usual) : jump(1);
        --indent_;
        scopes_.pop_back();
        return "{\n" + out + std::string(indent_ * 2, ' ') + "}";
    };
    std::string out = label + ": try " + part(function_ == 0 ? "throw 1;" : "return 'taken back';");
    out += " finally " + part("break " + label + ";");
    jumps_.pop_back();
    return line(out);
}

std::string ProgramGenerator::statement(int depth) {
    --budget_;
    const std::uint32_t kind = random_.below(depth <= 0 || budget_ < 0 ? 60 : 115);
    if (kind < 25) {
        return line("show(" + at(2, kAssign) + ", " + at(1, kAssign) + ");");
    }
    if (kind < 28) {
        return line("look(" + at(1, kAssign) + ");");
    }
    if (kind < 48) {
        return declaration(2);
    }
    if (kind < 56) {
        const std::string made = at(3, kComma);
        return line((made[0] == '{' || made.compare(0, 8, "function") == 0 ? "(" + made + ")" : made) + ";");
    }
    if (kind < 58) {
        return line("later.push(() => " + at(2, kUnary) + ");");
    }
    if (kind < 60) {
        return line(";");
    }
    if (kind < 75) {
        return loop(depth);
    }
    if (kind < 88) {
        return choice(depth);
    }
    if (kind < 96) {
        return trial(depth);
    }
    if (kind < 101) {
        return jump(1);
    }
    if (kind < 106) {
        return rivalJumps(depth);
    }
    if (kind < 110) {
        const std::string label = name('L');
        jumps_.push_back({label, false, true, function_});
        std::string out = line(label + ": " + block(depth - 1));
        jumps_.pop_back();
        return out;
    }
    const std::string made = name('f');
    const std::string out = function(made, depth - 1);
    declare(made, Kind::Function);
    return out + line("show(" + made + "(" + arguments(1) + "));");
}

std::string ProgramGenerator::make() {
    std::string out = kPrelude;
    budget_ = 250;
    scopes_.assign(1, {});
    for (int i = 0; i < 3; ++i) {
        const std::string made = name('v');
        out += line("let " + made + " = " + literal().text + ";");
        declare(made, Kind::Value);
    }
    out += declaration(1);
    // Every part goes on after an exception in the one before.
    const std::uint32_t parts = 3 + random_.below(5);
    for (std::uint32_t i = 0; i < parts; ++i) {
        out += line("try " + block(3) + " catch (e) { show('caught', e); }");
        if (random_.chance(50)) {
            const std::string made = name('f');
            declare(made, Kind::Function);
            out += function(made, 2);
            out += line("try { show(" + made + "(" + arguments(1) + ")); } catch (e) { show('caught', e); }");
        }
    }
    out += "for (const f of later.slice(0, 40)) try { show(typeof f === 'function' ? f() : f); } catch (e) { show(e); }\n";
    out += "show(fuel";
    for (const Variable& variable : scopes_[0]) {
        out += variable.kind == Kind::Value || variable.kind == Kind::Fixed ? ", " + variable.name : "";
    }
    return out + ");\n";
}

}  // namespace jsteps::testing
