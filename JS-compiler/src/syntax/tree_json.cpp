#include "base/numbers.h"
#include "base/quote.h"
#include "syntax/tree.h"

#include <cmath>

namespace jsteps {

namespace {

// Writes the tree in the shape of the ESTree description. That has one node for
// each operator and each step of an access, so long chains become deep there;
// they are written without recursion.
class JsonPrinter {
public:
    explicit JsonPrinter(Output& output) : output_(output) {}

    void run(const SyntaxTree& tree) {
        const Function& program = tree.program();
        open("Program", program.start, program.end);
        statements("body", program.body);
        word("sourceType", "script");
        close();
        out_ += '\n';
        output_.write(out_);
    }

private:
    // ------------------------------------------------------------- pieces

    static void append(std::string& out, Position at) {
        out += "{\"line\":" + std::to_string(at.line) + ",\"column\":" + std::to_string(at.column - 1) + "}";
    }
    void open(std::string_view type, Position start, Position end) {
        if (out_.size() > kPiece) {
            output_.write(out_);
            out_.clear();
        }
        out_ += "{\"type\":\"";
        out_ += type;
        out_ += "\",\"loc\":{\"start\":";
        append(out_, start);
        out_ += ",\"end\":";
        append(out_, end);
        out_ += "}";
    }
    void open(std::string_view type, const Node& node) { open(type, node.start, node.end); }
    void close() { out_ += "}"; }
    void field(std::string_view name) {
        out_ += ",\"";
        out_ += name;
        out_ += "\":";
    }
    void word(std::string_view name, std::string_view value) {
        field(name);
        out_ += "\"";
        out_ += value;
        out_ += "\"";
    }
    void flag(std::string_view name, bool value) {
        field(name);
        out_ += value ? "true" : "false";
    }
    void nothing(std::string_view name) {
        field(name);
        out_ += "null";
    }
    template <class List, class Write>
    void list(std::string_view name, const List& items, Write write) {
        field(name);
        out_ += "[";
        bool first = true;
        for (const auto& item : items) {
            out_ += first ? "" : ",";
            first = false;
            write(item);
        }
        out_ += "]";
    }
    void name(const Text& text, Position start, Position end) {
        open("Identifier", start, end);
        field("name");
        out_ += quoted(text.units);
        close();
    }

    // --------------------------------------------------------- statements

    void statements(std::string_view field, const Listed<const Statement*>& items) {
        list(field, items, [&](const Statement* item) { statement(*item); });
    }
    void statement(std::string_view name, const Statement& node) {
        field(name);
        statement(node);
    }

    void statement(const Statement& node) {
        switch (node.kind) {
            case NodeKind::Declaration: declaration(static_cast<const DeclarationNode&>(node)); return;
            case NodeKind::FunctionDeclaration:
                function("FunctionDeclaration", *static_cast<const FunctionDeclaration&>(node).function, node);
                return;
            case NodeKind::ExpressionStatement: {
                const auto& item = static_cast<const ExpressionStatement&>(node);
                open("ExpressionStatement", node);
                expression("expression", *item.expression);
                if (item.directive != nullptr) {
                    field("directive");
                    out_ += quoted(item.directive->units);
                }
                close();
                return;
            }
            case NodeKind::Block:
                open("BlockStatement", node);
                statements("body", static_cast<const BlockNode&>(node).body);
                close();
                return;
            case NodeKind::If: ifStatement(static_cast<const IfNode&>(node)); return;
            case NodeKind::While:
            case NodeKind::DoWhile: {
                const auto& item = static_cast<const WhileNode&>(node);
                open(node.kind == NodeKind::While ? "WhileStatement" : "DoWhileStatement", node);
                expression("test", *item.condition);
                statement("body", *item.body);
                close();
                return;
            }
            case NodeKind::For: {
                const auto& item = static_cast<const ForNode&>(node);
                open("ForStatement", node);
                if (item.first == nullptr) {
                    nothing("init");
                } else if (item.first->kind == NodeKind::ExpressionStatement) {
                    expression("init", *static_cast<const ExpressionStatement*>(item.first)->expression);
                } else {
                    statement("init", *item.first);
                }
                optional("test", item.condition);
                optional("update", item.update);
                statement("body", *item.body);
                close();
                return;
            }
            case NodeKind::ForOf:
            case NodeKind::ForIn: {
                const auto& item = static_cast<const ForEachNode&>(node);
                open(node.kind == NodeKind::ForOf ? "ForOfStatement" : "ForInStatement", node);
                if (node.kind == NodeKind::ForOf) {
                    flag("await", false);
                }
                if (item.declaration != nullptr) {
                    statement("left", *item.declaration);
                } else {
                    expression("left", *item.target);
                }
                expression("right", *item.list);
                statement("body", *item.body);
                close();
                return;
            }
            case NodeKind::Switch: {
                const auto& item = static_cast<const SwitchNode&>(node);
                open("SwitchStatement", node);
                expression("discriminant", *item.value);
                list("cases", item.cases, [&](const Case& entry) {
                    open("SwitchCase", entry.start, entry.end);
                    optional("test", entry.test);
                    statements("consequent", entry.body);
                    close();
                });
                close();
                return;
            }
            case NodeKind::Break:
            case NodeKind::Continue: {
                const auto& item = static_cast<const JumpNode&>(node);
                open(node.kind == NodeKind::Break ? "BreakStatement" : "ContinueStatement", node);
                if (item.label == nullptr) {
                    nothing("label");
                } else {
                    field("label");
                    name(*item.label, item.labelAt, item.labelEnd);
                }
                close();
                return;
            }
            case NodeKind::Labelled: {
                const auto& item = static_cast<const LabelledNode&>(node);
                open("LabeledStatement", node);
                field("label");
                name(*item.label, node.start, item.labelEnd);
                statement("body", *item.body);
                close();
                return;
            }
            case NodeKind::Return:
            case NodeKind::Throw:
                open(node.kind == NodeKind::Return ? "ReturnStatement" : "ThrowStatement", node);
                optional("argument", static_cast<const ValueStatement&>(node).value);
                close();
                return;
            case NodeKind::Try: {
                const auto& item = static_cast<const TryNode&>(node);
                open("TryStatement", node);
                statement("block", *item.block);
                if (item.handler == nullptr) {
                    nothing("handler");
                } else {
                    field("handler");
                    open("CatchClause", item.handlerStart, item.handler->end);
                    optional("param", item.caught);
                    statement("body", *item.handler);
                    close();
                }
                if (item.finalizer == nullptr) {
                    nothing("finalizer");
                } else {
                    statement("finalizer", *item.finalizer);
                }
                close();
                return;
            }
            default:
                open(node.kind == NodeKind::Debugger ? "DebuggerStatement" : "EmptyStatement", node);
                close();
                return;
        }
    }

    void ifStatement(const IfNode& node) {
        for (const Branch& branch : node.branches) {
            if (&branch != node.branches.begin()) {
                field("alternate");
            }
            open("IfStatement", branch.start, node.end);
            expression("test", *branch.condition);
            statement("consequent", *branch.body);
        }
        if (node.otherwise == nullptr) {
            nothing("alternate");
        } else {
            statement("alternate", *node.otherwise);
        }
        out_.append(node.branches.size(), '}');
    }

    void declaration(const DeclarationNode& node) {
        open("VariableDeclaration", node);
        word("kind", node.variables == VariableKind::Var     ? "var"
                     : node.variables == VariableKind::Const ? "const"
                                                             : "let");
        list("declarations", node.list, [&](const Declarator& item) {
            open("VariableDeclarator", item.start, item.end);
            expression("id", *item.target);
            optional("init", item.value);
            close();
        });
        close();
    }

    void function(std::string_view type, const Function& item, const Node& node) {
        open(type, node);
        if (item.writtenName == nullptr) {
            nothing("id");
        } else {
            field("id");
            name(*item.writtenName, item.nameStart, item.nameEnd);
        }
        flag("generator", false);
        flag("async", false);
        flag("expression", item.result != nullptr);
        list("params", item.parameters, [&](const Target& parameter) { place(parameter); });
        field("body");
        if (item.result != nullptr) {
            expression(*item.result);
        } else {
            open("BlockStatement", item.bodyStart, item.bodyEnd);
            statements("body", item.body);
            close();
        }
        close();
    }

    // ----------------------------------------------------------- patterns

    void place(const Target& item) {
        if (item.target == nullptr) {
            out_ += "null";
        } else if (item.rest) {
            open("RestElement", item.start, item.end);
            expression("argument", *item.target);
            close();
        } else if (item.fallback != nullptr) {
            open("AssignmentPattern", item.start, item.end);
            expression("left", *item.target);
            expression("right", *item.fallback);
            close();
        } else {
            expression(*item.target);
        }
    }

    void openProperty(Position start, Position end, bool method, bool shorthand, bool computed,
                      const Expression& key) {
        open("Property", start, end);
        word("kind", "init");
        flag("method", method);
        flag("shorthand", shorthand);
        flag("computed", computed);
        expression("key", key);
        field("value");
    }

    void objectPattern(const ObjectPatternNode& node) {
        open("ObjectPattern", node);
        field("properties");
        out_ += "[";
        for (const PropertyTarget& item : node.properties) {
            out_ += &item == node.properties.begin() ? "" : ",";
            openProperty(item.start, item.place.end, false, item.shorthand, item.computed != nullptr,
                         item.computed != nullptr ? *item.computed : *item.keyNode);
            place(item.place);
            close();
        }
        if (node.rest != nullptr) {
            out_ += node.properties.empty() ? "" : ",";
            open("RestElement", node.restStart, node.rest->end);
            expression("argument", *node.rest);
            close();
        }
        out_ += "]";
        close();
    }

    // -------------------------------------------------------- expressions

    void optional(std::string_view name, const Expression* node) {
        if (node == nullptr) {
            nothing(name);
        } else {
            expression(name, *node);
        }
    }
    void expression(std::string_view name, const Expression& node) {
        field(name);
        expression(node);
    }
    void expressions(std::string_view name, const Listed<const Expression*>& items) {
        list(name, items, [&](const Expression* item) {
            if (item == nullptr) {
                out_ += "null";
            } else {
                expression(*item);
            }
        });
    }
    void literal(const Expression& node, std::string_view value) {
        open("Literal", node);
        field("value");
        out_ += value;
        close();
    }

    void expression(const Expression& node) {
        switch (node.kind) {
            case NodeKind::Number: {
                // JSON has no infinity; 1e999 is read back as one.
                const double value = static_cast<const NumberNode&>(node).value;
                literal(node, std::isfinite(value) ? numberToText(value) : "1e999");
                return;
            }
            case NodeKind::String: literal(node, quoted(static_cast<const StringNode&>(node).value->units)); return;
            case NodeKind::Boolean:
                literal(node, static_cast<const BooleanNode&>(node).value ? "true" : "false");
                return;
            case NodeKind::Null: literal(node, "null"); return;
            case NodeKind::Name: name(*static_cast<const NameNode&>(node).name, node.start, node.end); return;
            case NodeKind::This:
                open("ThisExpression", node);
                close();
                return;
            case NodeKind::Template: {
                const auto& item = static_cast<const TemplateNode&>(node);
                open("TemplateLiteral", node);
                expressions("expressions", item.values);
                list("quasis", item.parts, [&](const TemplatePart& part) {
                    open("TemplateElement", part.start, part.end);
                    field("value");
                    out_ += "{\"raw\":" + quoted(part.raw->units) + ",\"cooked\":" + quoted(part.text->units) + "}";
                    flag("tail", &part == &item.parts.back());
                    close();
                });
                close();
                return;
            }
            case NodeKind::Array:
                open("ArrayExpression", node);
                expressions("elements", static_cast<const ArrayNode&>(node).elements);
                close();
                return;
            case NodeKind::Object:
                open("ObjectExpression", node);
                list("properties", static_cast<const ObjectNode&>(node).properties, [&](const Property& item) {
                    if (item.form == PropertyForm::Spread) {
                        open("SpreadElement", item.start, item.end);
                        expression("argument", *item.value);
                    } else {
                        openProperty(item.start, item.end, item.form == PropertyForm::Method,
                                     item.form == PropertyForm::Shorthand, item.computed != nullptr,
                                     item.computed != nullptr ? *item.computed : *item.keyNode);
                        expression(*item.value);
                    }
                    close();
                });
                close();
                return;
            case NodeKind::FunctionValue: {
                const Function& item = *static_cast<const FunctionNode&>(node).function;
                function(item.isArrow() ? "ArrowFunctionExpression" : "FunctionExpression", item, node);
                return;
            }
            case NodeKind::Unary: {
                const auto& item = static_cast<const UnaryNode&>(node);
                open("UnaryExpression", node);
                word("operator", spelling(item.op));
                flag("prefix", true);
                expression("argument", *item.operand);
                close();
                return;
            }
            case NodeKind::Update: {
                const auto& item = static_cast<const UpdateNode&>(node);
                open("UpdateExpression", node);
                word("operator", item.increment ? "++" : "--");
                flag("prefix", item.prefix);
                expression("argument", *item.target);
                close();
                return;
            }
            case NodeKind::Binary: operands("BinaryExpression", static_cast<const BinaryNode&>(node)); return;
            case NodeKind::Logical: operands("LogicalExpression", static_cast<const LogicalNode&>(node)); return;
            case NodeKind::Conditional: {
                const auto& item = static_cast<const ConditionalNode&>(node);
                open("ConditionalExpression", node);
                expression("test", *item.condition);
                expression("consequent", *item.yes);
                expression("alternate", *item.no);
                close();
                return;
            }
            case NodeKind::Assignment: {
                const auto& item = static_cast<const AssignmentNode&>(node);
                open("AssignmentExpression", node);
                word("operator", std::string(spelling(item.op)) + "=");
                expression("left", *item.target);
                expression("right", *item.value);
                close();
                return;
            }
            case NodeKind::Access: access(static_cast<const AccessNode&>(node)); return;
            case NodeKind::New: {
                const auto& item = static_cast<const NewNode&>(node);
                open("NewExpression", node);
                expression("callee", *item.callee);
                expressions("arguments", item.arguments);
                close();
                return;
            }
            case NodeKind::Sequence:
                open("SequenceExpression", node);
                expressions("expressions", static_cast<const SequenceNode&>(node).items);
                close();
                return;
            case NodeKind::Spread:
                open("SpreadElement", node);
                expression("argument", *static_cast<const SpreadNode&>(node).list);
                close();
                return;
            case NodeKind::ArrayPattern:
                open("ArrayPattern", node);
                list("elements", static_cast<const ArrayPatternNode&>(node).elements,
                     [&](const Target& element) { place(element); });
                close();
                return;
            default: objectPattern(static_cast<const ObjectPatternNode&>(node)); return;
        }
    }

    // Nodes for operators of the same precedence, the last one outside.
    template <class Chain>
    void operands(std::string_view type, const Chain& node) {
        for (std::size_t i = node.rest.size(); i-- > 0;) {
            open(type, node.start, node.rest[i].end);
            field("left");
        }
        expression(*node.first);
        for (const Operand& operand : node.rest) {
            word("operator", spelling(operand.op));
            expression("right", *operand.value);
            close();
        }
    }

    void access(const AccessNode& node) {
        if (node.hasOptional) {
            open("ChainExpression", node.start, node.links.back().end);
            field("expression");
        }
        for (std::size_t i = node.links.size(); i-- > 0;) {
            const bool isCall = node.links[i].kind == LinkKind::Call;
            open(isCall ? "CallExpression" : "MemberExpression", node.start, node.links[i].end);
            field(isCall ? "callee" : "object");
        }
        expression(*node.base);
        for (const Link& link : node.links) {
            if (link.kind == LinkKind::Call) {
                expressions("arguments", link.arguments);
            } else if (link.kind == LinkKind::Item) {
                expression("property", *link.item);
                flag("computed", true);
            } else {
                field("property");
                name(*link.key, link.at, link.end);
                flag("computed", false);
            }
            flag("optional", link.optional);
            close();
        }
        if (node.hasOptional) {
            close();
        }
    }

    static constexpr std::size_t kPiece = 4096;

    Output& output_;
    std::string out_;
};

}  // namespace

void printTreeAsJson(const SyntaxTree& tree, Output& out) { JsonPrinter(out).run(tree); }

}  // namespace jsteps
