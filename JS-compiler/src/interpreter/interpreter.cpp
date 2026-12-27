#include "interpreter/interpreter.h"

#include "base/quote.h"
#include "base/unicode.h"
#include "runtime/display.h"
#include "runtime/operations.h"

#include <utility>

namespace jsteps {

// ------------------------------------------------------------- calls, scopes

// One running call.
struct Interpreter::Activation {
    Activation* outer;
    const FunctionInfo* info;
    Closure* closure;  // null for the program itself
    ScopeCell* scope;
    Value self;
    const Value* arguments;
    std::uint32_t count;
    std::uint32_t level;  // number of calls around this one
    Position at;          // what an error is reported for
    Value result;
    const Statement* jumpTarget = nullptr;  // of the break or continue on its way
};

class Interpreter::ActiveCall {
public:
    ActiveCall(Interpreter& interpreter, Activation& call) : interpreter_(interpreter) { interpreter.active_ = &call; }
    ~ActiveCall() { interpreter_.active_ = interpreter_.active_->outer; }
    ActiveCall(const ActiveCall&) = delete;
    ActiveCall& operator=(const ActiveCall&) = delete;

private:
    Interpreter& interpreter_;
};

// Returns to the present scope at the end, also when an exception passes.
class Interpreter::ScopeGuard {
public:
    explicit ScopeGuard(Activation& call) : call_(call), scope_(call.scope) {}
    ~ScopeGuard() { call_.scope = scope_; }
    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;

    void leave() { call_.scope = scope_; }

private:
    Activation& call_;
    ScopeCell* scope_;
};

// A property that is about to be read or written: object and key.
struct Interpreter::Reference {
    explicit Reference(ValueStack& stack) : values(stack, 2) {}

    Places values;  // the object, and the value between brackets
    bool computed = false;
    Key key;
    Position at;
};

Interpreter::Interpreter(Runtime& runtime, const SyntaxTree& tree) : runtime_(runtime), tree_(tree) {
    const std::size_t count = tree.texts.size();
    atoms_.reserve(count);
    keys_.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        atoms_.push_back(runtime.heap.atom(tree.texts[i].units));
        keys_.push_back(toKey(runtime, Value::of(atoms_.back())));
    }
    infos_.reserve(tree.functions.size());
    for (const Function* function : tree.functions) {
        infos_.push_back({function->name == nullptr ? nullptr : atomOf(function->name), function->length,
                          function->canConstruct(), function->isArrow(), function});
    }
    runtime.engine = this;
}

Interpreter::~Interpreter() { runtime_.engine = nullptr; }

void Interpreter::markRoots(Marker& marker) {
    for (String* atom : atoms_) {
        marker.mark(atom);
    }
    for (Activation* call = active_; call != nullptr; call = call->outer) {
        marker.mark(call->closure);
        marker.mark(call->scope);
        marker.mark(call->self);
        marker.mark(call->result);
    }
}

void Interpreter::capture(Trace& trace) const {
    if (active_ == nullptr) {
        return;
    }
    const std::size_t total = std::size_t{active_->level} + 1;
    const std::size_t half = Trace::kShown / 2;
    trace.omitted = total > Trace::kShown ? total - Trace::kShown : 0;
    trace.calls.reserve(total - trace.omitted);
    std::size_t i = 0;
    for (const Activation* call = active_; call != nullptr; call = call->outer, ++i) {
        if (trace.omitted == 0 || i < half || i >= total - half) {
            trace.calls.push_back({call->info, call->at});
        }
    }
}

void Interpreter::openScope(const Scope& scope) {
    Activation& call = *active_;
    if (scope.ownsEnvironment) {
        call.scope = makeScope(runtime_.heap, call.scope, scope.slots);
    }
    if (scope.hasGuarded) {
        for (const Variable* variable : scope.variables) {
            if (variable->guarded) {
                call.scope->slots()[variable->slot] = Value::hole();
            }
        }
    }
}

void Interpreter::declareFunctions(const Scope& scope) {
    for (const FunctionDeclaration* item : scope.functions) {
        active_->scope->slots()[item->variable->slot] = Value::of(makeClosure(*item->function));
    }
}

Closure* Interpreter::makeClosure(const Function& function) {
    return runtime_.makeClosure(&infos_[function.index], active_->scope, active_->self);
}

void Interpreter::run() {
    const KeepScope scope(runtime_.heap, false);
    const Function& program = tree_.program();
    Activation call{nullptr, infos_.data(), nullptr, nullptr, Value(), nullptr, 0, 0, program.start, Value()};
    const ActiveCall active(*this, call);
    openScope(*program.scope);
    declareFunctions(*program.scope);
    executeList(program.body);
}

Value Interpreter::call(Closure& callee, Value self, const Value* arguments, std::uint32_t count, bool constructing) {
    const Runtime::Level level(runtime_);
    const KeepScope scope(runtime_.heap, false);
    runtime_.safePoint();
    runtime_.countSteps(1);
    const Function& function = *static_cast<const Function*>(callee.info->code);
    Activation call{active_,
                    callee.info,
                    &callee,
                    callee.scope,
                    function.isArrow() ? callee.self : self,
                    arguments,
                    count,
                    active_ == nullptr ? 0 : active_->level + 1,
                    function.start,
                    Value()};
    const ActiveCall active(*this, call);
    bindParameters(function);
    if (function.result != nullptr) {
        return evaluate(*function.result);
    }
    // A finally block that is left with break or continue takes a return back.
    const Value result = executeList(function.body) == Flow::Return ? call.result : Value();
    return constructing && !result.isObject() ? self : result;
}

void Interpreter::bindParameters(const Function& function) {
    Activation& call = *active_;
    openScope(*function.scope);
    if (function.selfName != nullptr) {
        call.scope->slots()[function.selfName->slot] = Value::of(call.closure);
    }
    if (function.parameterScope != function.scope) {
        openScope(*function.parameterScope);
    }
    if (function.arguments != nullptr) {
        call.scope->slots()[function.arguments->slot] =
            Value::of(makeArguments(runtime_, call.arguments, call.count));
    }
    for (std::uint32_t i = 0; i < function.parameters.size(); ++i) {
        const Target& parameter = function.parameters[i];
        if (function.plainParameters) {
            initialize(*static_cast<const NameNode*>(parameter.target), i < call.count ? call.arguments[i] : Value());
        } else if (parameter.rest) {
            const std::uint32_t rest = call.count > i ? call.count - i : 0;
            assignPlace(parameter, true,
                        [&] { return Value::of(makeArray(runtime_, call.arguments + (call.count - rest), rest)); });
        } else {
            assignPlace(parameter, true, [&] { return i < call.count ? call.arguments[i] : Value(); });
        }
    }
    if (function.bodyScope != function.parameterScope) {
        ScopeCell* outside = call.scope;
        openScope(*function.bodyScope);
        for (const CopiedParameter& copied : function.copiedParameters) {
            call.scope->slots()[copied.variable->slot] = outside->slots()[copied.parameter->slot];
        }
    }
    declareFunctions(*function.bodyScope);
}

// ---------------------------------------------------------------- statements

void Interpreter::step(const Statement& node) {
    runtime_.countSteps(1);
    if (runtime_.nativeStack.nearlyFull()) {
        runtime_.raise(ErrorType::Range, "Maximum call stack size exceeded");
    }
    if (runtime_.options.trace) {
        runtime_.messages.write(std::to_string(node.start.line) + ":" + std::to_string(node.start.column) + "  " +
                                std::string(nodeName(node.kind)) + "\n");
    }
}

void Interpreter::traceWrite(const Text& name, Value value, Position at) {
    if (runtime_.options.trace) {
        runtime_.messages.write(std::to_string(at.line) + ":" + std::to_string(at.column) + "  " + name.utf8() + " = " +
                                displayed(runtime_, value) + "\n");
    }
}

Interpreter::Flow Interpreter::executeList(const Listed<const Statement*>& list) {
    for (const Statement* node : list) {
        const Flow flow = execute(*node);
        if (flow != Flow::Normal) {
            return flow;
        }
    }
    return Flow::Normal;
}

Interpreter::Flow Interpreter::execute(const Statement& node) {
    step(node);
    switch (node.kind) {
        case NodeKind::ExpressionStatement:
            evaluate(*static_cast<const ExpressionStatement&>(node).expression);
            return Flow::Normal;
        case NodeKind::Declaration: executeDeclaration(static_cast<const DeclarationNode&>(node)); return Flow::Normal;
        case NodeKind::Block: return executeBlock(static_cast<const BlockNode&>(node));
        case NodeKind::If: return executeIf(static_cast<const IfNode&>(node));
        case NodeKind::While:
        case NodeKind::DoWhile: return executeWhile(static_cast<const WhileNode&>(node));
        case NodeKind::For: return executeFor(static_cast<const ForNode&>(node));
        case NodeKind::ForOf:
        case NodeKind::ForIn: return executeForEach(static_cast<const ForEachNode&>(node));
        case NodeKind::Switch: return executeSwitch(static_cast<const SwitchNode&>(node));
        case NodeKind::Break:
        case NodeKind::Continue:
            active_->jumpTarget = static_cast<const JumpNode&>(node).target;
            return node.kind == NodeKind::Break ? Flow::Break : Flow::Continue;
        case NodeKind::Labelled: {
            const Flow flow = execute(*static_cast<const LabelledNode&>(node).body);
            return flow == Flow::Break && active_->jumpTarget == &node ? Flow::Normal : flow;
        }
        case NodeKind::Return:
        case NodeKind::Throw: return executeValue(static_cast<const ValueStatement&>(node));
        case NodeKind::Try: return executeTry(static_cast<const TryNode&>(node));
        default: return Flow::Normal;  // empty, debugger, and functions that are declared already
    }
}

void Interpreter::executeDeclaration(const DeclarationNode& node) {
    for (const Declarator& item : node.list) {
        if (item.value != nullptr) {
            assign(*item.target, evaluate(*item.value), true);
        } else if (node.variables != VariableKind::Var) {
            initialize(*static_cast<const NameNode*>(item.target), Value());
        }
    }
}

Interpreter::Flow Interpreter::executeBlock(const BlockNode& node) {
    if (node.scope == nullptr || node.scope->variables.empty()) {
        return executeList(node.body);
    }
    const ScopeGuard guard(*active_);
    openScope(*node.scope);
    declareFunctions(*node.scope);
    return executeList(node.body);
}

Interpreter::Flow Interpreter::executeIf(const IfNode& node) {
    for (const Branch& branch : node.branches) {
        if (toBoolean(evaluate(*branch.condition))) {
            return execute(*branch.body);
        }
    }
    return node.otherwise == nullptr ? Flow::Normal : execute(*node.otherwise);
}

bool Interpreter::endsLoop(const Statement& loop, const Statement& body, Flow& flow) {
    flow = execute(body);
    runtime_.safePoint();
    if (flow == Flow::Normal) {
        return false;
    }
    if (flow != Flow::Return && active_->jumpTarget == &loop) {
        const bool ends = flow == Flow::Break;
        flow = Flow::Normal;
        return ends;
    }
    return true;
}

Interpreter::Flow Interpreter::executeWhile(const WhileNode& node) {
    Flow flow = Flow::Normal;
    if (node.kind == NodeKind::DoWhile && endsLoop(node, *node.body, flow)) {
        return flow;
    }
    while (toBoolean(evaluate(*node.condition))) {
        if (endsLoop(node, *node.body, flow)) {
            return flow;
        }
    }
    return Flow::Normal;
}

Interpreter::Flow Interpreter::executeFor(const ForNode& node) {
    const ScopeGuard guard(*active_);
    if (node.scope != nullptr) {
        openScope(*node.scope);
    }
    if (node.first != nullptr) {
        execute(*node.first);
    }
    // Functions made in one round keep the variables of this round.
    const bool copies = node.scope != nullptr && node.scope->ownsEnvironment;
    const auto nextRound = [&] {
        if (copies) {
            active_->scope = copyScope(runtime_.heap, active_->scope);
        }
    };
    Flow flow = Flow::Normal;
    nextRound();
    for (;;) {
        if (node.condition != nullptr && !toBoolean(evaluate(*node.condition))) {
            return Flow::Normal;
        }
        if (endsLoop(node, *node.body, flow)) {
            return flow;
        }
        nextRound();
        if (node.update != nullptr) {
            evaluate(*node.update);
        }
    }
}

Interpreter::Flow Interpreter::executeForEach(const ForEachNode& node) {
    const Places state(runtime_.stack, 2);  // the iterator, the current value
    {
        const ScopeGuard guard(*active_);
        if (node.scope != nullptr && node.scope->hasGuarded) {
            openScope(*node.scope);
        }
        state[1] = evaluate(*node.list);
    }
    active_->at = node.list->start;
    Iterator* iterator = node.kind == NodeKind::ForOf ? iterate(runtime_, state[1]) : iterateKeys(runtime_, state[1]);
    if (iterator == nullptr) {
        raiseMisuse(runtime_, Misuse::NotIterable, toUtf16(describe(*node.list)), state[1]);
    }
    state[0] = Value::internal(iterator);
    ScopeGuard guard(*active_);
    for (;;) {
        active_->at = node.list->start;
        if (!advance(runtime_, iterator, state[1])) {
            return Flow::Normal;
        }
        if (node.scope != nullptr) {
            openScope(*node.scope);
        }
        assign(*node.target, state[1], node.declaration != nullptr);
        Flow flow = Flow::Normal;
        if (endsLoop(node, *node.body, flow)) {
            return flow;
        }
        guard.leave();
    }
}

Interpreter::Flow Interpreter::executeSwitch(const SwitchNode& node) {
    const Places value(runtime_.stack, 1);
    value[0] = evaluate(*node.value);
    const ScopeGuard guard(*active_);
    openScope(*node.scope);
    declareFunctions(*node.scope);
    std::size_t start = node.cases.size();
    for (std::size_t i = 0; i < node.cases.size() && start == node.cases.size(); ++i) {
        const Expression* test = node.cases[i].test;
        if (test != nullptr && strictlyEqual(runtime_, value[0], evaluate(*test))) {
            start = i;
        }
    }
    for (std::size_t i = 0; i < node.cases.size() && start == node.cases.size(); ++i) {
        if (node.cases[i].test == nullptr) {
            start = i;
        }
    }
    for (std::size_t i = start; i < node.cases.size(); ++i) {
        const Flow flow = executeList(node.cases[i].body);
        if (flow == Flow::Break && active_->jumpTarget == &node) {
            return Flow::Normal;
        }
        if (flow != Flow::Normal) {
            return flow;
        }
    }
    return Flow::Normal;
}

Interpreter::Flow Interpreter::executeValue(const ValueStatement& node) {
    const Value value = node.value == nullptr ? Value() : evaluate(*node.value);
    if (node.kind == NodeKind::Return) {
        active_->result = value;
        return Flow::Return;
    }
    active_->at = node.start;
    runtime_.raiseValue(value);
}

Interpreter::Flow Interpreter::executeTry(const TryNode& node) {
    Flow flow = Flow::Normal;
    Thrown* thrown = nullptr;
    try {
        flow = executeBlock(*node.block);
    } catch (const ScriptThrow& caught) {
        // The handler runs outside of this block, so that exceptions do not pile up.
        thrown = caught.thrown;
    }
    if (thrown != nullptr && node.handler != nullptr) {
        const Value value = std::exchange(thrown, nullptr)->value;
        if (node.finalizer == nullptr) {
            return executeHandler(node, value);
        }
        try {
            flow = executeHandler(node, value);
        } catch (const ScriptThrow& caught) {
            thrown = caught.thrown;
        }
    }
    if (node.finalizer != nullptr) {
        // Only if this block ends in the normal way does the earlier end count.
        const Places saved(runtime_.stack, 2);
        saved[0] = active_->result;
        saved[1] = thrown == nullptr ? Value() : Value::internal(thrown);
        const Statement* target = active_->jumpTarget;
        const Flow last = executeBlock(*node.finalizer);
        if (last != Flow::Normal) {
            return last;
        }
        active_->result = saved[0];
        active_->jumpTarget = target;
    }
    if (thrown != nullptr) {
        throw ScriptThrow(thrown);
    }
    return flow;
}

Interpreter::Flow Interpreter::executeHandler(const TryNode& node, Value caught) {
    const ScopeGuard guard(*active_);
    openScope(*node.caughtScope);
    declareFunctions(*node.caughtScope);
    if (node.caught != nullptr) {
        assign(*node.caught, caught, true);
    }
    return executeBlock(*node.handler);
}

// ------------------------------------------------------------ names, places

Value& Interpreter::placeOf(const NameNode& node) {
    ScopeCell* scope = active_->scope;
    for (std::uint32_t i = node.outwards; i > 0; --i) {
        scope = scope->outer;
    }
    return scope->slots()[node.variable->slot];
}

Value Interpreter::readName(const NameNode& node) {
    if (node.variable != nullptr) {
        const Value value = placeOf(node);
        if (value.isHole()) {
            active_->at = node.start;
            raiseUnset(runtime_, atomOf(node.name));
        }
        return value;
    }
    const NamedValue* found = runtime_.globals->named.find(atomOf(node.name));
    if (found == nullptr) {
        active_->at = node.start;
        raiseUndeclared(runtime_, atomOf(node.name));
    }
    return found->value;
}

void Interpreter::writeName(const NameNode& node, Value value) {
    active_->at = node.start;
    if (node.variable != nullptr) {
        Value& place = placeOf(node);
        if (place.isHole()) {
            raiseUnset(runtime_, atomOf(node.name));
        }
        if (node.variable->isConstant()) {
            raiseConstant(runtime_);
        }
        place = value;
    } else {
        NamedValue* found = runtime_.globals->named.find(atomOf(node.name));
        if (found == nullptr) {
            raiseUndeclared(runtime_, atomOf(node.name));
        }
        if ((found->limits() & kReadOnly) != 0) {
            raiseFixedGlobal(runtime_, atomOf(node.name));
        }
        found->value = value;
    }
    traceWrite(*node.name, value, node.start);
}

// The first value of a variable, given by its declaration.
void Interpreter::initialize(const NameNode& node, Value value) {
    placeOf(node) = value;
    traceWrite(*node.name, value, node.start);
}

// Evaluates the parts of `object.key` or `object[key]` in front of an assignment.
void Interpreter::refer(const AccessNode& node, Reference& reference) {
    {
        const Places state(runtime_.stack, 2);
        followLinks(node, node.links.size() - 1, state);
        reference.values[0] = state[1];
    }
    const Link& link = node.links.back();
    reference.at = link.at;
    if (link.kind == LinkKind::Property) {
        reference.key = keyOf(link.key);
    } else {
        reference.computed = true;
        reference.values[1] = evaluate(*link.item);
    }
}

Value Interpreter::readReference(Reference& reference) {
    active_->at = reference.at;
    if (reference.computed) {
        // Converted once, however often the property is used.
        reference.key = toKeyOf(runtime_, reference.values[0], reference.values[1]);
        reference.values[1] = keyValue(reference.key);
        reference.computed = false;
    }
    return getProperty(runtime_, reference.values[0], reference.key);
}

void Interpreter::writeReference(Reference& reference, Value value) {
    active_->at = reference.at;
    if (reference.computed) {
        const Places held(runtime_.stack, 1);
        held[0] = value;
        putComputed(runtime_, reference.values[0], reference.values[1], value);
        return;
    }
    putProperty(runtime_, reference.values[0], reference.key, value);
}

void Interpreter::assign(const Expression& target, Value value, bool declares) {
    switch (target.kind) {
        case NodeKind::Name:
            if (declares) {
                initialize(static_cast<const NameNode&>(target), value);
            } else {
                writeName(static_cast<const NameNode&>(target), value);
            }
            return;
        case NodeKind::Access: {
            const Places held(runtime_.stack, 1);
            held[0] = value;
            Reference reference(runtime_.stack);
            refer(static_cast<const AccessNode&>(target), reference);
            writeReference(reference, value);
            return;
        }
        case NodeKind::ArrayPattern: assignArray(static_cast<const ArrayPatternNode&>(target), value, declares); return;
        default: assignObject(static_cast<const ObjectPatternNode&>(target), value, declares); return;
    }
}

// Assigns what `source` delivers. The target is evaluated before that.
template <class Source>
void Interpreter::assignPlace(const Target& place, bool declares, Source source) {
    Reference reference(runtime_.stack);
    const bool isProperty = place.target->kind == NodeKind::Access;
    if (isProperty) {
        refer(static_cast<const AccessNode&>(*place.target), reference);
    }
    Value value = source();
    if (value.isUndefined() && place.fallback != nullptr) {
        value = evaluate(*place.fallback);
    }
    if (isProperty) {
        writeReference(reference, value);
    } else {
        assign(*place.target, value, declares);
    }
}

void Interpreter::assignArray(const ArrayPatternNode& pattern, Value value, bool declares) {
    const Places state(runtime_.stack, 2);
    state[0] = value;
    active_->at = pattern.start;
    Iterator* iterator = iterate(runtime_, value);
    if (iterator == nullptr) {
        raiseMisuse(runtime_, Misuse::NotIterable, describeValue(runtime_, value), value);
    }
    state[1] = Value::internal(iterator);
    const auto next = [&] {
        active_->at = pattern.start;
        Value item;
        return advance(runtime_, iterator, item) ? item : Value();
    };
    for (const Target& element : pattern.elements) {
        if (element.target == nullptr) {
            next();
        } else if (element.rest) {
            assignPlace(element, declares, [&] {
                active_->at = pattern.start;
                const Places rest(runtime_.stack, 1);
                ArrayObject* array = runtime_.makeArray();
                rest[0] = Value::of(array);
                appendRest(runtime_, array, iterator);
                return rest[0];
            });
        } else {
            assignPlace(element, declares, next);
        }
    }
}

void Interpreter::assignObject(const ObjectPatternNode& pattern, Value value, bool declares) {
    active_->at = pattern.start;
    if (value.isNullish()) {
        raiseMisuse(runtime_, Misuse::NoPattern, describeValue(runtime_, value), value);
    }
    const Places state(runtime_.stack, 2);
    state[0] = value;
    ArrayObject* used = nullptr;  // keys that do not belong to the rest
    if (pattern.rest != nullptr) {
        used = runtime_.makeArray();
        state[1] = Value::of(used);
    }
    for (const PropertyTarget& property : pattern.properties) {
        const Places name(runtime_.stack, 1);
        Key key{};
        if (property.computed != nullptr) {
            name[0] = evaluate(*property.computed);
            active_->at = property.computed->start;
            key = toKey(runtime_, name[0]);
        } else {
            key = keyOf(property.key);
        }
        name[0] = keyValue(key);
        if (used != nullptr) {
            used->append(runtime_.heap, name[0]);
        }
        assignPlace(property.place, declares, [&] {
            active_->at = property.start;
            return getProperty(runtime_, value, key);
        });
    }
    if (pattern.rest != nullptr) {
        Target rest{};
        rest.target = pattern.rest;
        assignPlace(rest, declares, [&] {
            active_->at = pattern.restStart;
            Object* object = runtime_.makeObject();
            copyProperties(runtime_, object, value, used);
            return Value::of(object);
        });
    }
}

// --------------------------------------------------------------- expressions

namespace {

// Expressions that cannot run other code of the script.
bool isQuiet(const Expression& node) {
    switch (node.kind) {
        case NodeKind::Number:
        case NodeKind::String:
        case NodeKind::Boolean:
        case NodeKind::Null:
        case NodeKind::Name:
        case NodeKind::This: return true;
        default: return false;
    }
}

}  // namespace

Value Interpreter::evaluate(const Expression& node) {
    switch (node.kind) {
        case NodeKind::Number: return Value::number(static_cast<const NumberNode&>(node).value);
        case NodeKind::Name: return readName(static_cast<const NameNode&>(node));
        case NodeKind::String: return Value::of(atomOf(static_cast<const StringNode&>(node).value));
        case NodeKind::Boolean: return Value::boolean(static_cast<const BooleanNode&>(node).value);
        case NodeKind::Null: return Value::null();
        case NodeKind::This: return active_->self;
        default: break;
    }
    if (runtime_.nativeStack.nearlyFull()) {
        runtime_.raise(ErrorType::Range, "Maximum call stack size exceeded");
    }
    switch (node.kind) {
        case NodeKind::Template: return evaluateTemplate(static_cast<const TemplateNode&>(node));
        case NodeKind::Array: return evaluateList(static_cast<const ArrayNode&>(node).elements);
        case NodeKind::Object: return evaluateObject(static_cast<const ObjectNode&>(node));
        case NodeKind::FunctionValue: return Value::of(makeClosure(*static_cast<const FunctionNode&>(node).function));
        case NodeKind::Unary: return evaluateUnary(static_cast<const UnaryNode&>(node));
        case NodeKind::Update: return evaluateUpdate(static_cast<const UpdateNode&>(node));
        case NodeKind::Binary: return evaluateBinary(static_cast<const BinaryNode&>(node));
        case NodeKind::Logical: return evaluateLogical(static_cast<const LogicalNode&>(node));
        case NodeKind::Conditional: {
            const auto& item = static_cast<const ConditionalNode&>(node);
            return evaluate(toBoolean(evaluate(*item.condition)) ? *item.yes : *item.no);
        }
        case NodeKind::Assignment: return evaluateAssignment(static_cast<const AssignmentNode&>(node));
        case NodeKind::Access: return evaluateAccess(static_cast<const AccessNode&>(node), nullptr);
        case NodeKind::New: return evaluateNew(static_cast<const NewNode&>(node));
        case NodeKind::Sequence: {
            const auto& items = static_cast<const SequenceNode&>(node).items;
            for (std::size_t i = 0; i + 1 < items.size(); ++i) {
                evaluate(*items[i]);
            }
            return evaluate(*items.back());
        }
        default: return Value();
    }
}

Value Interpreter::operate(Operator op, Value left, Value right, Position at) {
    if (left.isNumber() && right.isNumber()) {
        const double a = left.number();
        const double b = right.number();
        switch (op) {
            case Operator::Add: return Value::number(a + b);
            case Operator::Subtract: return Value::number(a - b);
            case Operator::Multiply: return Value::number(a * b);
            case Operator::Less: return Value::boolean(a < b);
            case Operator::LessEqual: return Value::boolean(a <= b);
            case Operator::Greater: return Value::boolean(a > b);
            case Operator::GreaterEqual: return Value::boolean(a >= b);
            case Operator::StrictEqual: return Value::boolean(a == b);
            case Operator::StrictNotEqual: return Value::boolean(a != b);
            default: break;
        }
    }
    active_->at = at;
    const Places held(runtime_.stack, 2);
    held[0] = left;
    held[1] = right;
    const auto arithmetic = [&](Arithmetic kind) { return calculate(runtime_, kind, left, right); };
    const auto order = [&](Order kind) { return Value::boolean(compare(runtime_, kind, left, right)); };
    switch (op) {
        case Operator::Add: return addValues(runtime_, left, right);
        case Operator::Subtract: return arithmetic(Arithmetic::Subtract);
        case Operator::Multiply: return arithmetic(Arithmetic::Multiply);
        case Operator::Divide: return arithmetic(Arithmetic::Divide);
        case Operator::Remainder: return arithmetic(Arithmetic::Remainder);
        case Operator::Power: return arithmetic(Arithmetic::Power);
        case Operator::ShiftLeft: return arithmetic(Arithmetic::ShiftLeft);
        case Operator::ShiftRight: return arithmetic(Arithmetic::ShiftRight);
        case Operator::ShiftRightUnsigned: return arithmetic(Arithmetic::ShiftRightUnsigned);
        case Operator::BitAnd: return arithmetic(Arithmetic::And);
        case Operator::BitOr: return arithmetic(Arithmetic::Or);
        case Operator::BitXor: return arithmetic(Arithmetic::Xor);
        case Operator::Less: return order(Order::Less);
        case Operator::LessEqual: return order(Order::LessEqual);
        case Operator::Greater: return order(Order::Greater);
        case Operator::GreaterEqual: return order(Order::GreaterEqual);
        case Operator::In: return Value::boolean(hasProperty(runtime_, left, right));
        case Operator::InstanceOf: return Value::boolean(isInstance(runtime_, left, right));
        case Operator::Equal: return Value::boolean(looselyEqual(runtime_, left, right));
        case Operator::NotEqual: return Value::boolean(!looselyEqual(runtime_, left, right));
        case Operator::StrictEqual: return Value::boolean(strictlyEqual(runtime_, left, right));
        case Operator::StrictNotEqual: return Value::boolean(!strictlyEqual(runtime_, left, right));
        default: return Value();
    }
}

Value Interpreter::evaluateBinary(const BinaryNode& node) {
    Value left = evaluate(*node.first);
    for (const Operand& operand : node.rest) {
        Value right;
        if (!left.isCell() || isQuiet(*operand.value)) {
            right = evaluate(*operand.value);
        } else {
            const Places held(runtime_.stack, 1);
            held[0] = left;
            right = evaluate(*operand.value);
        }
        left = operate(operand.op, left, right, operand.at);
    }
    return left;
}

namespace {

// Whether the value left of && || ?? is the result.
bool decides(Operator op, Value value) {
    return op == Operator::Coalesce ? !value.isNullish() : toBoolean(value) == (op == Operator::Or);
}

}  // namespace

Value Interpreter::evaluateLogical(const LogicalNode& node) {
    Value value = evaluate(*node.first);
    for (const Operand& operand : node.rest) {
        if (decides(node.op, value)) {
            return value;
        }
        value = evaluate(*operand.value);
    }
    return value;
}

Value Interpreter::evaluateUnary(const UnaryNode& node) {
    const Expression& operand = *node.operand;
    if (node.op == Operator::Delete) {
        if (operand.kind == NodeKind::Access) {
            return Value::boolean(deleteTarget(static_cast<const AccessNode&>(operand)));
        }
        evaluate(operand);
        return Value::boolean(true);
    }
    if (node.op == Operator::TypeOf && operand.kind == NodeKind::Name) {
        const auto& name = static_cast<const NameNode&>(operand);
        if (name.variable == nullptr && runtime_.globals->named.find(atomOf(name.name)) == nullptr) {
            return Value::of(runtime_.names.undefined);
        }
    }
    const Value value = evaluate(operand);
    switch (node.op) {
        case Operator::Not: return Value::boolean(!toBoolean(value));
        case Operator::TypeOf: return Value::of(typeName(runtime_, value));
        case Operator::Void: return Value();
        default: break;
    }
    double number = value.isNumber() ? value.number() : 0;
    if (!value.isNumber()) {
        active_->at = node.start;
        const Places held(runtime_.stack, 1);
        held[0] = value;
        number = toNumber(runtime_, value);
    }
    if (node.op == Operator::BitNot) {
        number = calculate(Arithmetic::Xor, number, -1);
    } else if (node.op == Operator::Negate) {
        number = -number;
    }
    return Value::number(number);
}

bool Interpreter::deleteTarget(const AccessNode& node) {
    if (node.links.back().kind == LinkKind::Call) {
        evaluateAccess(node, nullptr);
        return true;
    }
    const Places state(runtime_.stack, 2);
    const Link& link = node.links.back();
    if (!followLinks(node, node.links.size() - 1, state) || (link.optional && state[1].isNullish())) {
        return true;
    }
    if (link.kind == LinkKind::Property) {
        active_->at = link.at;
        deleteProperty(runtime_, state[1], keyOf(link.key));
    } else {
        state[0] = evaluate(*link.item);
        active_->at = link.at;
        deleteComputed(runtime_, state[1], state[0]);
    }
    return true;
}

Value Interpreter::evaluateUpdate(const UpdateNode& node) {
    Reference reference(runtime_.stack);
    const bool isName = node.target->kind == NodeKind::Name;
    if (!isName) {
        refer(static_cast<const AccessNode&>(*node.target), reference);
    }
    const Value old =
        isName ? readName(static_cast<const NameNode&>(*node.target)) : readReference(reference);
    double before = old.isNumber() ? old.number() : 0;
    if (!old.isNumber()) {
        active_->at = node.at;
        const Places held(runtime_.stack, 1);
        held[0] = old;
        before = toNumber(runtime_, old);
    }
    const Value after = Value::number(node.increment ? before + 1 : before - 1);
    if (isName) {
        writeName(static_cast<const NameNode&>(*node.target), after);
    } else {
        writeReference(reference, after);
    }
    return node.prefix ? after : Value::number(before);
}

Value Interpreter::evaluateAssignment(const AssignmentNode& node) {
    if (node.op != Operator::None) {
        return evaluateCompound(node);
    }
    if (node.target->kind == NodeKind::Access) {
        Reference reference(runtime_.stack);
        refer(static_cast<const AccessNode&>(*node.target), reference);
        const Places value(runtime_.stack, 1);
        value[0] = evaluate(*node.value);
        writeReference(reference, value[0]);
        return value[0];
    }
    if (node.target->kind == NodeKind::Name) {
        const Value value = evaluate(*node.value);
        writeName(static_cast<const NameNode&>(*node.target), value);
        return value;
    }
    const Places value(runtime_.stack, 1);
    value[0] = evaluate(*node.value);
    assign(*node.target, value[0], false);
    return value[0];
}

// target op= value
Value Interpreter::evaluateCompound(const AssignmentNode& node) {
    Reference reference(runtime_.stack);
    const bool isName = node.target->kind == NodeKind::Name;
    if (!isName) {
        refer(static_cast<const AccessNode&>(*node.target), reference);
    }
    const Places value(runtime_.stack, 1);
    value[0] = isName ? readName(static_cast<const NameNode&>(*node.target)) : readReference(reference);
    const bool isLogical = node.op == Operator::And || node.op == Operator::Or || node.op == Operator::Coalesce;
    if (isLogical && decides(node.op, value[0])) {
        return value[0];
    }
    const Value right = evaluate(*node.value);
    value[0] = isLogical ? right : operate(node.op, value[0], right, node.at);
    if (isName) {
        writeName(static_cast<const NameNode&>(*node.target), value[0]);
    } else {
        writeReference(reference, value[0]);
    }
    return value[0];
}

// ------------------------------------------------------------- access, calls

Value Interpreter::evaluateAccess(const AccessNode& node, Value* self) {
    const Places state(runtime_.stack, 2);
    if (!followLinks(node, node.links.size(), state)) {
        return Value();
    }
    if (self != nullptr) {
        *self = state[0];
    }
    return state[1];
}

// Follows the first `count` links. state[1] is the value so far and state[0] the
// object it was read from, which a call passes on as `this`. False if a link
// with ?. ended the chain.
bool Interpreter::followLinks(const AccessNode& node, std::size_t count, const Places& state) {
    if (node.base->kind == NodeKind::Access && node.links[0].kind == LinkKind::Call) {
        state[1] = evaluateAccess(static_cast<const AccessNode&>(*node.base), state.data());  // (a.b)()
    } else {
        state[1] = evaluate(*node.base);
    }
    for (std::size_t i = 0; i < count; ++i) {
        const Link& link = node.links[i];
        if (link.optional && state[1].isNullish()) {
            return false;
        }
        switch (link.kind) {
            case LinkKind::Property:
                active_->at = link.at;
                state[0] = state[1];
                state[1] = getProperty(runtime_, state[0], keyOf(link.key));
                break;
            case LinkKind::Item: {
                state[0] = state[1];
                state[1] = evaluate(*link.item);
                active_->at = link.at;
                state[1] = getComputed(runtime_, state[0], state[1]);
                break;
            }
            case LinkKind::Call:
                state[1] = evaluateCall(node, i, state);
                state[0] = Value();
                break;
        }
    }
    return true;
}

// Evaluates arguments and calls use(first, count) with them.
template <class Use>
Value Interpreter::withArguments(const Listed<const Expression*>& list, Use use) {
    bool spreads = false;
    for (const Expression* item : list) {
        spreads = spreads || item->kind == NodeKind::Spread;
    }
    if (!spreads) {
        const Places values(runtime_.stack, list.size());
        for (std::size_t i = 0; i < list.size(); ++i) {
            values[i] = evaluate(*list[i]);
        }
        return use(values.data(), static_cast<std::uint32_t>(list.size()));
    }
    const Places array(runtime_.stack, 1);
    array[0] = evaluateList(list);
    const auto* all = static_cast<const ArrayObject*>(array[0].object());
    return use(all->elements.dense(), all->length);
}

Value Interpreter::evaluateCall(const AccessNode& node, std::size_t link, const Places& state) {
    return withArguments(node.links[link].arguments, [&](const Value* arguments, std::uint32_t count) {
        const Value callee = state[1];
        active_->at = node.links[link].at;
        if (!isCallable(callee)) {
            raiseMisuse(runtime_, Misuse::NoFunction, toUtf16(describe(node, link)), callee);
        }
        switch (callee.object()->kind) {
            case CellKind::Closure:
                return call(*static_cast<Closure*>(callee.object()), state[0], arguments, count, false);
            case CellKind::Native:
                return runtime_.callNative(*static_cast<NativeFunction*>(callee.object()), state[0], arguments, count,
                                           false);
            default: return runtime_.call(callee, state[0], arguments, count);
        }
    });
}

Value Interpreter::evaluateNew(const NewNode& node) {
    const Places callee(runtime_.stack, 1);
    callee[0] = evaluate(*node.callee);
    return withArguments(node.arguments, [&](const Value* arguments, std::uint32_t count) {
        active_->at = node.start;
        if (!isConstructor(callee[0])) {
            raiseMisuse(runtime_, Misuse::NoConstructor, toUtf16(describe(*node.callee)), callee[0]);
        }
        return runtime_.construct(callee[0], arguments, count);
    });
}

// ----------------------------------------------------------------- literals

Value Interpreter::evaluateTemplate(const TemplateNode& node) {
    const Places state(runtime_.stack, 2);  // the text so far, the next value
    state[0] = Value::of(atomOf(node.parts[0].text));
    for (std::size_t i = 0; i < node.values.size(); ++i) {
        state[1] = evaluate(*node.values[i]);
        active_->at = node.values[i]->start;
        String* text = toText(runtime_, state[1]);
        state[0] = Value::of(concatenate(runtime_, state[0].string(), text));
        state[0] = Value::of(concatenate(runtime_, state[0].string(), atomOf(node.parts[i + 1].text)));
    }
    return state[0];
}

// Elements of an array literal, or arguments with `...` between them.
Value Interpreter::evaluateList(const Listed<const Expression*>& list) {
    const Places state(runtime_.stack, 3);  // the array, a value to spread, its iterator
    ArrayObject* array = runtime_.makeArray();
    state[0] = Value::of(array);
    for (const Expression* element : list) {
        if (element == nullptr) {
            ++array->length;
        } else if (element->kind != NodeKind::Spread) {
            array->append(runtime_.heap, evaluate(*element));
        } else {
            const Expression& source = *static_cast<const SpreadNode*>(element)->list;
            state[1] = evaluate(source);
            active_->at = source.start;
            Iterator* iterator = iterate(runtime_, state[1]);
            if (iterator == nullptr) {
                raiseMisuse(runtime_, Misuse::NotIterable, toUtf16(describe(source)), state[1]);
            }
            state[2] = Value::internal(iterator);
            appendRest(runtime_, array, iterator);
        }
    }
    return state[0];
}

Value Interpreter::evaluateObject(const ObjectNode& node) {
    const Places state(runtime_.stack, 2);  // the object, a computed key
    Object* object = runtime_.makeObject();
    state[0] = Value::of(object);
    for (const Property& property : node.properties) {
        if (property.form == PropertyForm::Spread) {
            copyProperties(runtime_, object, evaluate(*property.value), nullptr);
            continue;
        }
        Key key{};
        if (property.computed != nullptr) {
            state[1] = evaluate(*property.computed);
            active_->at = property.computed->start;
            key = toKey(runtime_, state[1]);
            state[1] = keyValue(key);
        } else {
            key = keyOf(property.key);
        }
        const Value value = evaluate(*property.value);
        if (property.computed != nullptr && property.value->kind == NodeKind::FunctionValue &&
            static_cast<const FunctionNode*>(property.value)->function->name == nullptr) {
            static_cast<Closure*>(value.object())->name = keyText(runtime_, key);
        }
        defineProperty(runtime_, object, key, value);
    }
    return state[0];
}

}  // namespace jsteps
