#include "base/numbers.h"
#include "base/quote.h"
#include "syntax/tree.h"

namespace jsteps {

namespace {

// One line per node, children indented below their parent.
class TextPrinter {
public:
    explicit TextPrinter(Output& output) : output_(output) {}

    void run(const SyntaxTree& tree) {
        const Function& program = tree.program();
        line("", "Program", "", program.start);
        const Indent indent(*this);
        statements(program.body);
    }

private:
    class Indent {
    public:
        explicit Indent(TextPrinter& printer) : printer_(printer) { ++printer_.depth_; }
        ~Indent() { --printer_.depth_; }
        Indent(const Indent&) = delete;
        Indent& operator=(const Indent&) = delete;

    private:
        TextPrinter& printer_;
    };

    void line(std::string_view role, std::string_view kind, std::string_view detail, Position at) {
        out_.append(depth_ * 2, ' ');
        if (!role.empty()) {
            out_ += role;
            out_ += ": ";
        }
        out_ += kind;
        if (!detail.empty()) {
            out_ += ' ';
            out_ += detail;
        }
        out_ += "  @" + std::to_string(at.line) + ":" + std::to_string(at.column) + "\n";
        output_.write(out_);
        out_.clear();
    }

    void statements(const Listed<const Statement*>& list) {
        for (const Statement* item : list) {
            statement("", *item);
        }
    }

    void statement(std::string_view role, const Statement& node) {
        switch (node.kind) {
            case NodeKind::Declaration: declaration(role, static_cast<const DeclarationNode&>(node)); return;
            case NodeKind::FunctionDeclaration:
                function(role, "FunctionDeclaration", *static_cast<const FunctionDeclaration&>(node).function,
                         node.start);
                return;
            case NodeKind::ExpressionStatement: {
                const auto& item = static_cast<const ExpressionStatement&>(node);
                line(role, "ExpressionStatement", item.directive != nullptr ? "directive" : "", node.start);
                const Indent indent(*this);
                expression("", *item.expression);
                return;
            }
            case NodeKind::Block: {
                line(role, "Block", "", node.start);
                const Indent indent(*this);
                statements(static_cast<const BlockNode&>(node).body);
                return;
            }
            case NodeKind::Empty: line(role, "Empty", "", node.start); return;
            case NodeKind::Debugger: line(role, "Debugger", "", node.start); return;
            case NodeKind::If: {
                const auto& item = static_cast<const IfNode&>(node);
                line(role, "If", "", node.start);
                const Indent indent(*this);
                for (const Branch& branch : item.branches) {
                    expression("condition", *branch.condition);
                    statement("then", *branch.body);
                }
                if (item.otherwise != nullptr) {
                    statement("else", *item.otherwise);
                }
                return;
            }
            case NodeKind::While:
            case NodeKind::DoWhile: {
                const auto& item = static_cast<const WhileNode&>(node);
                const bool testFirst = node.kind == NodeKind::While;
                line(role, testFirst ? "While" : "DoWhile", "", node.start);
                const Indent indent(*this);
                if (testFirst) {
                    expression("condition", *item.condition);
                }
                statement("body", *item.body);
                if (!testFirst) {
                    expression("condition", *item.condition);
                }
                return;
            }
            case NodeKind::For: {
                const auto& item = static_cast<const ForNode&>(node);
                line(role, "For", "", node.start);
                const Indent indent(*this);
                if (item.first != nullptr) {
                    statement("first", *item.first);
                }
                optional("condition", item.condition);
                optional("update", item.update);
                statement("body", *item.body);
                return;
            }
            case NodeKind::ForOf:
            case NodeKind::ForIn: {
                const auto& item = static_cast<const ForEachNode&>(node);
                line(role, node.kind == NodeKind::ForOf ? "ForOf" : "ForIn", "", node.start);
                const Indent indent(*this);
                if (item.declaration != nullptr) {
                    declaration("variable", *item.declaration);
                } else {
                    expression("variable", *item.target);
                }
                expression(node.kind == NodeKind::ForOf ? "of" : "in", *item.list);
                statement("body", *item.body);
                return;
            }
            case NodeKind::Switch: {
                const auto& item = static_cast<const SwitchNode&>(node);
                line(role, "Switch", "", node.start);
                const Indent indent(*this);
                expression("value", *item.value);
                for (const Case& entry : item.cases) {
                    line("", entry.test != nullptr ? "Case" : "Default", "", entry.start);
                    const Indent inner(*this);
                    optional("test", entry.test);
                    statements(entry.body);
                }
                return;
            }
            case NodeKind::Break:
            case NodeKind::Continue: {
                const Text* label = static_cast<const JumpNode&>(node).label;
                line(role, node.kind == NodeKind::Break ? "Break" : "Continue",
                     label != nullptr ? quoted(label->units) : "", node.start);
                return;
            }
            case NodeKind::Labelled: {
                const auto& item = static_cast<const LabelledNode&>(node);
                line(role, "Labelled", quoted(item.label->units), node.start);
                const Indent indent(*this);
                statement("body", *item.body);
                return;
            }
            case NodeKind::Return:
            case NodeKind::Throw: {
                line(role, node.kind == NodeKind::Return ? "Return" : "Throw", "", node.start);
                const Indent indent(*this);
                optional("value", static_cast<const ValueStatement&>(node).value);
                return;
            }
            case NodeKind::Try: {
                const auto& item = static_cast<const TryNode&>(node);
                line(role, "Try", "", node.start);
                const Indent indent(*this);
                statement("block", *item.block);
                if (item.handler != nullptr) {
                    optional("caught", item.caught);
                    statement("catch", *item.handler);
                }
                if (item.finalizer != nullptr) {
                    statement("finally", *item.finalizer);
                }
                return;
            }
            default: return;
        }
    }

    void declaration(std::string_view role, const DeclarationNode& node) {
        const char* word = node.variables == VariableKind::Var     ? "var"
                           : node.variables == VariableKind::Const ? "const"
                                                                   : "let";
        line(role, "Declaration", word, node.start);
        const Indent indent(*this);
        for (const Declarator& item : node.list) {
            expression("target", *item.target);
            optional("value", item.value);
        }
    }

    void function(std::string_view role, std::string_view kind, const Function& node, Position start) {
        line(role, kind, node.name != nullptr ? quoted(node.name->units) : "", start);
        const Indent indent(*this);
        for (const Target& parameter : node.parameters) {
            place("parameter", parameter);
        }
        if (node.result != nullptr) {
            expression("result", *node.result);
        }
        statements(node.body);
    }

    void place(std::string_view role, const Target& item) {
        if (item.target == nullptr) {
            line(role, "Hole", "", item.start);
            return;
        }
        expression(item.rest ? std::string("rest ") + std::string(role) : std::string(role), *item.target);
        if (item.fallback != nullptr) {
            const Indent indent(*this);
            expression("default", *item.fallback);
        }
    }

    void optional(std::string_view role, const Expression* node) {
        if (node != nullptr) {
            expression(role, *node);
        }
    }

    void arguments(const Listed<const Expression*>& list) {
        for (const Expression* argument : list) {
            expression("argument", *argument);
        }
    }

    void expression(std::string_view role, const Expression& node) {
        switch (node.kind) {
            case NodeKind::Number:
                line(role, "Number", numberToText(static_cast<const NumberNode&>(node).value), node.start);
                return;
            case NodeKind::String:
                line(role, "String", quoted(static_cast<const StringNode&>(node).value->units), node.start);
                return;
            case NodeKind::Boolean:
                line(role, "Boolean", static_cast<const BooleanNode&>(node).value ? "true" : "false", node.start);
                return;
            case NodeKind::Null: line(role, "Null", "", node.start); return;
            case NodeKind::This: line(role, "This", "", node.start); return;
            case NodeKind::Name:
                line(role, "Name", quoted(static_cast<const NameNode&>(node).name->units), node.start);
                return;
            case NodeKind::Template: {
                const auto& item = static_cast<const TemplateNode&>(node);
                line(role, "Template", "", node.start);
                const Indent indent(*this);
                for (std::size_t i = 0; i < item.parts.size(); ++i) {
                    line("", "Text", quoted(item.parts[i].text->units), item.parts[i].start);
                    if (i < item.values.size()) {
                        expression("", *item.values[i]);
                    }
                }
                return;
            }
            case NodeKind::Array: {
                line(role, "Array", "", node.start);
                const Indent indent(*this);
                for (const Expression* element : static_cast<const ArrayNode&>(node).elements) {
                    if (element == nullptr) {
                        line("", "Hole", "", node.start);
                    } else {
                        expression("", *element);
                    }
                }
                return;
            }
            case NodeKind::Object: {
                line(role, "Object", "", node.start);
                const Indent indent(*this);
                for (const Property& property : static_cast<const ObjectNode&>(node).properties) {
                    if (property.form == PropertyForm::Spread) {
                        line("", "Spread", "", property.start);
                        const Indent inner(*this);
                        expression("", *property.value);
                        continue;
                    }
                    key(property.key, property.computed, property.start,
                        property.form == PropertyForm::Method ? "Method" : "Property");
                    const Indent inner(*this);
                    optional("key", property.computed);
                    expression("value", *property.value);
                }
                return;
            }
            case NodeKind::FunctionValue: {
                const Function& item = *static_cast<const FunctionNode&>(node).function;
                function(role, item.isArrow() ? "Arrow" : "Function", item, node.start);
                return;
            }
            case NodeKind::Unary: {
                const auto& item = static_cast<const UnaryNode&>(node);
                line(role, "Unary", spelling(item.op), node.start);
                const Indent indent(*this);
                expression("", *item.operand);
                return;
            }
            case NodeKind::Update: {
                const auto& item = static_cast<const UpdateNode&>(node);
                const std::string word = item.increment ? "++" : "--";
                line(role, "Update", item.prefix ? word + " before" : word + " after", node.start);
                const Indent indent(*this);
                expression("", *item.target);
                return;
            }
            case NodeKind::Binary: operands(role, "Binary", static_cast<const BinaryNode&>(node)); return;
            case NodeKind::Logical: operands(role, "Logical", static_cast<const LogicalNode&>(node)); return;
            case NodeKind::Conditional: {
                const auto& item = static_cast<const ConditionalNode&>(node);
                line(role, "Conditional", "", node.start);
                const Indent indent(*this);
                expression("condition", *item.condition);
                expression("yes", *item.yes);
                expression("no", *item.no);
                return;
            }
            case NodeKind::Assignment: {
                const auto& item = static_cast<const AssignmentNode&>(node);
                line(role, "Assignment", std::string(spelling(item.op)) + "=", node.start);
                const Indent indent(*this);
                expression("target", *item.target);
                expression("value", *item.value);
                return;
            }
            case NodeKind::Access: {
                const auto& item = static_cast<const AccessNode&>(node);
                line(role, "Access", "", node.start);
                const Indent indent(*this);
                expression("base", *item.base);
                for (const Link& link : item.links) {
                    access(link);
                }
                return;
            }
            case NodeKind::New: {
                const auto& item = static_cast<const NewNode&>(node);
                line(role, "New", "", node.start);
                const Indent indent(*this);
                expression("constructor", *item.callee);
                arguments(item.arguments);
                return;
            }
            case NodeKind::Sequence: {
                line(role, "Sequence", "", node.start);
                const Indent indent(*this);
                for (const Expression* item : static_cast<const SequenceNode&>(node).items) {
                    expression("", *item);
                }
                return;
            }
            case NodeKind::Spread: {
                line(role, "Spread", "", node.start);
                const Indent indent(*this);
                expression("", *static_cast<const SpreadNode&>(node).list);
                return;
            }
            case NodeKind::ArrayPattern: {
                line(role, "ArrayPattern", "", node.start);
                const Indent indent(*this);
                for (const Target& element : static_cast<const ArrayPatternNode&>(node).elements) {
                    place("element", element);
                }
                return;
            }
            case NodeKind::ObjectPattern: {
                const auto& item = static_cast<const ObjectPatternNode&>(node);
                line(role, "ObjectPattern", "", node.start);
                const Indent indent(*this);
                for (const PropertyTarget& property : item.properties) {
                    key(property.key, property.computed, property.start, "Property");
                    const Indent inner(*this);
                    optional("key", property.computed);
                    place("target", property.place);
                }
                optional("rest", item.rest);
                return;
            }
            default: return;
        }
    }

    void key(const Text* text, const Expression* computed, Position at, std::string_view kind) {
        line("", kind, computed != nullptr ? "computed" : quoted(text->units), at);
    }

    void access(const Link& link) {
        const char* mark = link.optional ? "?. " : "";
        switch (link.kind) {
            case LinkKind::Property: line("", "Property", mark + quoted(link.key->units), link.at); return;
            case LinkKind::Item: {
                line("", "Item", link.optional ? "?." : "", link.at);
                const Indent indent(*this);
                expression("key", *link.item);
                return;
            }
            case LinkKind::Call: {
                line("", "Call", link.optional ? "?." : "", link.at);
                const Indent indent(*this);
                arguments(link.arguments);
                return;
            }
        }
    }

    template <class Chain>
    void operands(std::string_view role, std::string_view kind, const Chain& node) {
        line(role, kind, "", node.start);
        const Indent indent(*this);
        expression("first", *node.first);
        for (const Operand& operand : node.rest) {
            expression(spelling(operand.op), *operand.value);
        }
    }

    Output& output_;
    std::string out_;
    std::size_t depth_ = 0;
};

}  // namespace

void printTree(const SyntaxTree& tree, Output& out) { TextPrinter(out).run(tree); }

}  // namespace jsteps
