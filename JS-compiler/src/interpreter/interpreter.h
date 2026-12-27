#pragma once

#include "runtime/runtime.h"
#include "syntax/tree.h"

namespace jsteps {

// Executes a program by walking through its syntax tree.
class Interpreter final : public Engine {
public:
    // The runtime and the tree must live longer than the interpreter.
    Interpreter(Runtime& runtime, const SyntaxTree& tree);
    ~Interpreter() override;

    // Runs the whole program. Throws ScriptThrow for an exception that the
    // program does not catch.
    void run();

    Value call(Closure& callee, Value self, const Value* arguments, std::uint32_t count, bool constructing) override;
    void capture(Trace& trace) const override;
    void markRoots(Marker& marker) override;

private:
    // How a statement ended.
    enum class Flow : std::uint8_t { Normal, Break, Continue, Return };
    struct Activation;
    class ActiveCall;
    class ScopeGuard;
    struct Reference;

    // statements
    Flow execute(const Statement& node);
    Flow executeList(const Listed<const Statement*>& list);
    Flow executeBlock(const BlockNode& node);
    Flow executeIf(const IfNode& node);
    Flow executeWhile(const WhileNode& node);
    Flow executeFor(const ForNode& node);
    Flow executeForEach(const ForEachNode& node);
    Flow executeSwitch(const SwitchNode& node);
    Flow executeTry(const TryNode& node);
    Flow executeHandler(const TryNode& node, Value caught);
    Flow executeValue(const ValueStatement& node);
    void executeDeclaration(const DeclarationNode& node);
    // Runs the body of a loop once. True if the loop has to end with `flow`.
    bool endsLoop(const Statement& loop, const Statement& body, Flow& flow);

    // expressions
    Value evaluate(const Expression& node);
    Value evaluateUnary(const UnaryNode& node);
    Value evaluateUpdate(const UpdateNode& node);
    Value evaluateBinary(const BinaryNode& node);
    Value evaluateLogical(const LogicalNode& node);
    Value evaluateAssignment(const AssignmentNode& node);
    Value evaluateCompound(const AssignmentNode& node);
    Value evaluateAccess(const AccessNode& node, Value* self);
    Value evaluateNew(const NewNode& node);
    Value evaluateTemplate(const TemplateNode& node);
    Value evaluateList(const Listed<const Expression*>& list);
    Value evaluateObject(const ObjectNode& node);
    bool followLinks(const AccessNode& node, std::size_t count, const Places& state);
    Value evaluateCall(const AccessNode& node, std::size_t link, const Places& state);
    template <class Use>
    Value withArguments(const Listed<const Expression*>& list, Use use);
    bool deleteTarget(const AccessNode& node);
    Value operate(Operator op, Value left, Value right, Position at);
    Closure* makeClosure(const Function& function);

    // names and places
    Value& placeOf(const NameNode& node);
    Value readName(const NameNode& node);
    void writeName(const NameNode& node, Value value);
    void initialize(const NameNode& node, Value value);
    void refer(const AccessNode& node, Reference& reference);
    Value readReference(Reference& reference);
    void writeReference(Reference& reference, Value value);
    void assign(const Expression& target, Value value, bool declares);
    void assignArray(const ArrayPatternNode& pattern, Value value, bool declares);
    void assignObject(const ObjectPatternNode& pattern, Value value, bool declares);
    template <class Source>
    void assignPlace(const Target& place, bool declares, Source source);

    // scopes and functions
    void openScope(const Scope& scope);
    void declareFunctions(const Scope& scope);
    void bindParameters(const Function& function);

    void step(const Statement& node);
    void traceWrite(const Text& name, Value value, Position at);
    Key keyOf(const Text* text) const { return keys_[text->id]; }
    String* atomOf(const Text* text) const { return atoms_[text->id]; }

    Runtime& runtime_;
    const SyntaxTree& tree_;
    std::vector<String*> atoms_;       // for each text of the program
    std::vector<Key> keys_;            // the same as keys of properties
    std::vector<FunctionInfo> infos_;  // for each function of the program
    Activation* active_ = nullptr;
};

}  // namespace jsteps
