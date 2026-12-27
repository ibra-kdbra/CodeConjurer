#include "base/numbers.h"
#include "base/quote.h"
#include "base/unicode.h"
#include "syntax/tree.h"

namespace jsteps {

std::string_view spelling(Operator op) {
    switch (op) {
        case Operator::None: return "";
        case Operator::Add:
        case Operator::ToNumber: return "+";
        case Operator::Subtract:
        case Operator::Negate: return "-";
        case Operator::Multiply: return "*";
        case Operator::Divide: return "/";
        case Operator::Remainder: return "%";
        case Operator::Power: return "**";
        case Operator::ShiftLeft: return "<<";
        case Operator::ShiftRight: return ">>";
        case Operator::ShiftRightUnsigned: return ">>>";
        case Operator::BitAnd: return "&";
        case Operator::BitOr: return "|";
        case Operator::BitXor: return "^";
        case Operator::Less: return "<";
        case Operator::LessEqual: return "<=";
        case Operator::Greater: return ">";
        case Operator::GreaterEqual: return ">=";
        case Operator::In: return "in";
        case Operator::InstanceOf: return "instanceof";
        case Operator::Equal: return "==";
        case Operator::NotEqual: return "!=";
        case Operator::StrictEqual: return "===";
        case Operator::StrictNotEqual: return "!==";
        case Operator::And: return "&&";
        case Operator::Or: return "||";
        case Operator::Coalesce: return "??";
        case Operator::Not: return "!";
        case Operator::BitNot: return "~";
        case Operator::TypeOf: return "typeof";
        case Operator::Void: return "void";
        case Operator::Delete: return "delete";
    }
    return "";
}

std::string_view nodeName(NodeKind kind) {
    static constexpr std::string_view kNames[] = {
        "Number",      "String",        "Template",    "Boolean",
        "Null",        "Name",          "This",        "Array",
        "Object",      "FunctionValue", "Unary",       "Update",
        "Binary",      "Logical",       "Conditional", "Assignment",
        "Access",      "New",           "Sequence",    "Spread",
        "ArrayPattern", "ObjectPattern", "Declaration", "FunctionDeclaration",
        "ExpressionStatement", "Block", "Empty",       "If",
        "While",       "DoWhile",       "For",         "ForOf",
        "ForIn",       "Switch",        "Break",       "Continue",
        "Labelled",    "Return",        "Throw",       "Try",
        "Debugger"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<std::size_t>(NodeKind::Debugger) + 1);
    return kNames[static_cast<std::size_t>(kind)];
}

namespace {

constexpr const char* kUnnamed = "(intermediate value)";

// Messages should stay readable, so only short pieces are repeated in them.
bool isShort(const Text& text) { return text.units.size() <= 60; }

// Whether a key could be written behind a dot.
bool isName(const Text& text) {
    if (!isShort(text) || text.units.empty()) {
        return false;
    }
    for (std::size_t at = 0; at < text.units.size();) {
        const bool first = at == 0;
        const char32_t c = nextCodePoint(text.units, at);
        if (first ? !isNameStart(c) : !isNamePart(c)) {
            return false;
        }
    }
    return true;
}

std::string describeSimple(const Expression& expression) {
    switch (expression.kind) {
        case NodeKind::Name: {
            const Text& name = *static_cast<const NameNode&>(expression).name;
            return isShort(name) ? name.utf8() : kUnnamed;
        }
        case NodeKind::Number: return numberToText(static_cast<const NumberNode&>(expression).value);
        case NodeKind::String: {
            const Text& text = *static_cast<const StringNode&>(expression).value;
            return isShort(text) ? quoted(text.units) : kUnnamed;
        }
        case NodeKind::Boolean: return static_cast<const BooleanNode&>(expression).value ? "true" : "false";
        case NodeKind::Null: return "null";
        case NodeKind::This: return "this";
        default: return kUnnamed;
    }
}

}  // namespace

std::string describe(const AccessNode& access, std::size_t links) {
    // Looking at the last links only keeps the work small for long chains.
    constexpr std::size_t kShown = 5;
    std::string out = links > kShown ? kUnnamed : describeSimple(*access.base);
    for (std::size_t i = links > kShown ? links - kShown : 0; i < links; ++i) {
        const Link& link = access.links[i];
        const char* mark = link.optional ? "?." : "";
        switch (link.kind) {
            case LinkKind::Property:
                out += link.optional ? "?." : ".";
                out += isShort(*link.key) ? link.key->utf8() : "...";
                break;
            case LinkKind::Item: {
                if (link.item->kind == NodeKind::String && isName(*static_cast<const StringNode*>(link.item)->value)) {
                    out += "." + static_cast<const StringNode*>(link.item)->value->utf8();
                    break;
                }
                const std::string item = describeSimple(*link.item);
                out += mark + ("[" + (item == kUnnamed ? "..." : item) + "]");
                break;
            }
            case LinkKind::Call: out += mark + std::string("(...)"); break;
        }
    }
    return out;
}

std::string describe(const Expression& expression) {
    if (expression.kind == NodeKind::Access) {
        const auto& access = static_cast<const AccessNode&>(expression);
        return describe(access, access.links.size());
    }
    return describeSimple(expression);
}

}  // namespace jsteps
