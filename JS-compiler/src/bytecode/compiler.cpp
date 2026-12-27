#include "bytecode/compiler.h"

#include "base/fault.h"
#include "base/numbers.h"
#include "base/unicode.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace jsteps {

namespace {

using Register = std::uint32_t;
using Carrier = std::uint32_t;
using Label = std::uint32_t;

constexpr std::uint32_t kNone = 0xFFFFFFFF;

// Something an instruction can read: a register or a constant.
struct Input {
    std::uint32_t code;
    bool isVariable = false;  // the register belongs to a variable, so its value can change

    bool isConstant() const { return (code & kConstantFlag) != 0; }
};

// What is known of a scope of the source once its code was entered.
struct ScopePlace {
    // Number of scope objects of the machine from the outermost one up to here.
    std::uint32_t level = 0;
    // Holds the scope object of this scope, if it has one, and the one around it.
    Carrier carrier = 0;
    Carrier outside = 0;
};

// What all functions of a program share.
struct Context {
    Context(const SyntaxTree& source, std::uint32_t most)
        : tree(source), limit(most), pool(program.constants, source.budget), places(source.variableCount, kNone) {}

    const SyntaxTree& tree;
    std::uint32_t limit;
    Program program;
    ConstantPool pool;
    std::vector<std::uint32_t> places;  // by variable: its register, or its slot if it is shared
    std::unordered_map<const Scope*, ScopePlace> scopes;
};

// Whether an expression may assign a variable that lives in a register. Looks at
// a few nodes only and assumes the worst for larger expressions.
bool mayAssign(const Expression* node, int& budget) {
    if (node == nullptr) {
        return false;
    }
    if (--budget < 0) {
        return true;
    }
    const auto any = [&](const Listed<const Expression*>& list) {
        for (const Expression* item : list) {
            if (mayAssign(item, budget)) {
                return true;
            }
        }
        return false;
    };
    const auto anyOperand = [&](const Listed<Operand>& list) {
        for (const Operand& item : list) {
            if (mayAssign(item.value, budget)) {
                return true;
            }
        }
        return false;
    };
    switch (node->kind) {
        case NodeKind::Number:
        case NodeKind::String:
        case NodeKind::Boolean:
        case NodeKind::Null:
        case NodeKind::Name:
        case NodeKind::This:
        case NodeKind::FunctionValue: return false;  // functions reach shared variables only
        case NodeKind::Template: return any(static_cast<const TemplateNode*>(node)->values);
        case NodeKind::Array: return any(static_cast<const ArrayNode*>(node)->elements);
        case NodeKind::Sequence: return any(static_cast<const SequenceNode*>(node)->items);
        case NodeKind::Spread: return mayAssign(static_cast<const SpreadNode*>(node)->list, budget);
        case NodeKind::Unary: return mayAssign(static_cast<const UnaryNode*>(node)->operand, budget);
        case NodeKind::Binary: {
            const auto* item = static_cast<const BinaryNode*>(node);
            return mayAssign(item->first, budget) || anyOperand(item->rest);
        }
        case NodeKind::Logical: {
            const auto* item = static_cast<const LogicalNode*>(node);
            return mayAssign(item->first, budget) || anyOperand(item->rest);
        }
        case NodeKind::Conditional: {
            const auto* item = static_cast<const ConditionalNode*>(node);
            return mayAssign(item->condition, budget) || mayAssign(item->yes, budget) || mayAssign(item->no, budget);
        }
        case NodeKind::New: {
            const auto* item = static_cast<const NewNode*>(node);
            return mayAssign(item->callee, budget) || any(item->arguments);
        }
        case NodeKind::Access: {
            const auto* item = static_cast<const AccessNode*>(node);
            if (mayAssign(item->base, budget)) {
                return true;
            }
            for (const Link& link : item->links) {
                if (--budget < 0 || mayAssign(link.item, budget) || any(link.arguments)) {
                    return true;
                }
            }
            return false;
        }
        case NodeKind::Object: {
            for (const Property& item : static_cast<const ObjectNode*>(node)->properties) {
                if (mayAssign(item.computed, budget) || mayAssign(item.value, budget)) {
                    return true;
                }
            }
            return false;
        }
        default: return true;
    }
}

bool mayAssign(const Expression& node) {
    int budget = 64;
    return mayAssign(&node, budget);
}

bool spreads(const Listed<const Expression*>& list) {
    for (const Expression* item : list) {
        if (item != nullptr && item->kind == NodeKind::Spread) {
            return true;
        }
    }
    return false;
}

Opcode opcodeOf(Operator op) {
    switch (op) {
        case Operator::Add: return Opcode::Add;
        case Operator::Subtract: return Opcode::Subtract;
        case Operator::Multiply: return Opcode::Multiply;
        case Operator::Divide: return Opcode::Divide;
        case Operator::Remainder: return Opcode::Remainder;
        case Operator::Power: return Opcode::Power;
        case Operator::ShiftLeft: return Opcode::ShiftLeft;
        case Operator::ShiftRight: return Opcode::ShiftRight;
        case Operator::ShiftRightUnsigned: return Opcode::ShiftRightUnsigned;
        case Operator::BitAnd: return Opcode::And;
        case Operator::BitOr: return Opcode::Or;
        case Operator::BitXor: return Opcode::Xor;
        case Operator::Less: return Opcode::Less;
        case Operator::LessEqual: return Opcode::LessEqual;
        case Operator::Greater: return Opcode::Greater;
        case Operator::GreaterEqual: return Opcode::GreaterEqual;
        case Operator::In: return Opcode::In;
        case Operator::InstanceOf: return Opcode::InstanceOf;
        case Operator::Equal: return Opcode::Equal;
        case Operator::NotEqual: return Opcode::NotEqual;
        case Operator::StrictEqual: return Opcode::Same;
        case Operator::StrictNotEqual: return Opcode::Differ;
        case Operator::Negate: return Opcode::Negate;
        case Operator::ToNumber: return Opcode::Number;
        case Operator::Not: return Opcode::Not;
        case Operator::BitNot: return Opcode::Invert;
        default: return Opcode::TypeOf;
    }
}

// The operator that gives the same result with exchanged operands if one of them
// is a number constant, or None.
Operator exchanged(Operator op) {
    switch (op) {
        case Operator::Multiply:
        case Operator::BitAnd:
        case Operator::BitOr:
        case Operator::BitXor:
        case Operator::Equal:
        case Operator::NotEqual:
        case Operator::StrictEqual:
        case Operator::StrictNotEqual: return op;
        case Operator::Less: return Operator::Greater;
        case Operator::LessEqual: return Operator::GreaterEqual;
        case Operator::Greater: return Operator::Less;
        case Operator::GreaterEqual: return Operator::LessEqual;
        default: return Operator::None;
    }
}

// Translates one function.
class FunctionCompiler {
public:
    FunctionCompiler(Context& shared, const Function& function) : shared_(shared), function_(function) {}

    FunctionCode run();

private:
    // Somewhere a break, continue or return can lead to or through.
    struct Exit {
        const Statement* target;  // null for a finally block
        Label onBreak;
        Label onContinue;
        std::size_t finalizer;  // index in finalizers_
    };
    // A finally block. It is there once, and `reason` says how it was entered.
    struct Finalizer {
        struct Way {
            const Statement* target;  // null for return
            bool isBreak;
        };
        Label start;
        Register reason;
        Register result;  // value of a return that waits
        std::vector<Way> ways;
    };
    static constexpr std::uint32_t kNormalEnd = 0;
    static constexpr std::uint32_t kException = 1;
    static constexpr std::uint32_t kFirstWay = 2;

    // Registers taken in a block of the compiler are free again at its end.
    class Temporaries {
    public:
        explicit Temporaries(FunctionCompiler& owner)
            : owner_(owner), registers_(owner.nextRegister_), carriers_(owner.nextCarrier_) {}
        ~Temporaries() {
            owner_.nextRegister_ = registers_;
            owner_.nextCarrier_ = carriers_;
        }
        Temporaries(const Temporaries&) = delete;
        Temporaries& operator=(const Temporaries&) = delete;

    private:
        FunctionCompiler& owner_;
        std::uint32_t registers_;
        std::uint32_t carriers_;
    };

    // ---------------------------------------------------- code and registers

    std::uint32_t here() const { return static_cast<std::uint32_t>(out_.code.size()); }

    std::uint32_t emit(Opcode op, std::uint32_t a = 0, std::uint32_t b = 0, std::uint32_t c = 0) {
        if (out_.code.size() >= shared_.limit) {
            throw SyntaxFault("the function needs too many instructions", statement_);
        }
        shared_.tree.budget.append(out_.code, {op, {a, b, c}});
        return here() - 1;
    }
    // For instructions that can fail: `at` is where the error is reported and
    // `text` how its message names the operand.
    void emitAt(Position at, Opcode op, std::uint32_t a = 0, std::uint32_t b = 0, std::uint32_t c = 0,
                const std::string* text = nullptr) {
        const std::uint32_t place = emit(op, a, b, c);
        const bool known = !out_.spots.empty() && out_.spots.back().at.line == at.line &&
                           out_.spots.back().at.column == at.column;
        if (!known || text != nullptr) {
            const std::uint32_t name = text == nullptr ? kNoText : shared_.pool.text(toUtf16(*text));
            shared_.tree.budget.append(out_.spots, {place, at, name});
        }
    }

    Label makeLabel() {
        labels_.push_back(kNone);
        return static_cast<Label>(labels_.size() - 1);
    }
    void bind(Label label) {
        labels_[label] = here();
        lastBound_ = here();
    }
    Label labelHere() {
        const Label label = makeLabel();
        bind(label);
        return label;
    }

    Register take(std::uint32_t count = 1) {
        if (count > shared_.limit || nextRegister_ > shared_.limit - count) {
            throw SyntaxFault("the function needs too many registers", statement_);
        }
        const Register first = nextRegister_;
        nextRegister_ += count;
        out_.registers = std::max(out_.registers, nextRegister_);
        return first;
    }
    Carrier takeCarrier() {
        const Carrier carrier = nextCarrier_++;
        out_.carriers = std::max(out_.carriers, nextCarrier_);
        return carrier;
    }

    Input constant(std::uint32_t index) const { return {index | kConstantFlag}; }
    Input number(double value) { return constant(shared_.pool.number(value)); }
    Input special(Constant::Kind kind) { return constant(shared_.pool.special(kind)); }
    Input undefined() { return special(Constant::Kind::Undefined); }
    std::uint32_t text(const Text* text) { return shared_.pool.text(text->units); }

    void set(Register out, Input value) {
        if (value.code != out) {
            emit(Opcode::Set, out, value.code);
        }
    }
    Register inRegister(Input value) {
        if (!value.isConstant()) {
            return value.code;
        }
        const Register out = take();
        set(out, value);
        return out;
    }
    // A value that is still used after `next` has run.
    Input stable(Input value, const Expression* next) {
        if (!value.isVariable || next == nullptr || !mayAssign(*next)) {
            return value;
        }
        const Register copy = take();
        set(copy, value);
        return {copy};
    }

    // The registers of a scope of the source are free again at its end.
    class InScope {
    public:
        InScope(FunctionCompiler& owner, const Scope* scope, bool starts = true)
            : owner_(owner), temporaries_(owner), carrier_(owner.currentCarrier_) {
            if (scope != nullptr) {
                owner.openScope(*scope);
                if (starts) {
                    owner.startScope(*scope);
                    owner.declareFunctions(*scope);
                }
            }
        }
        ~InScope() { owner_.currentCarrier_ = carrier_; }

    private:
        FunctionCompiler& owner_;
        Temporaries temporaries_;
        Carrier carrier_;
    };

    // ------------------------------------------------- scopes and variables

    // Gives each variable of the scope its place.
    void openScope(const Scope& scope);
    // Code for the start of a scope; loops need it at the start of each round.
    void startScope(const Scope& scope);
    void declareFunctions(const Scope& scope);
    bool isRegister(const Variable& variable) const { return !variable.shared; }
    std::uint32_t placeOf(const Variable& variable) const { return shared_.places[variable.number]; }
    // Nobody can see the variable before its declaration has given it a value.
    bool isFresh(const Variable& variable) const {
        return isRegister(variable) && !variable.guarded &&
               (variable.startsUnset() || variable.kind == VariableKind::Caught);
    }
    std::uint32_t distanceTo(const Variable& variable) const;
    Input loadVariable(const Variable& variable, Register out);
    void storeVariable(const Variable& variable, Input value);
    // The variable of a name if it lives in a register and can be assigned here
    // without any check, otherwise null.
    const Variable* simpleTarget(const Expression& target) const;
    Input loadName(const NameNode& node, Register out);
    void storeName(const NameNode& node, Input value);

    // ------------------------------------------------------------ functions

    void bindParameters();
    void makeClosure(const Function& function, Register out) {
        emit(Opcode::Closure, out, function.index, currentCarrier_);
    }

    // ----------------------------------------------------------- statements

    void statement(const Statement& node);
    void statements(const Listed<const Statement*>& list) {
        for (const Statement* node : list) {
            statement(*node);
        }
    }
    void declaration(const DeclarationNode& node);
    void block(const BlockNode& node) {
        const InScope scope(*this, node.scope);
        statements(node.body);
    }
    void ifStatement(const IfNode& node);
    void whileStatement(const WhileNode& node);
    void forStatement(const ForNode& node);
    void forEachStatement(const ForEachNode& node);
    void switchStatement(const SwitchNode& node);
    void tryStatement(const TryNode& node);
    void jumpTo(const Statement* target, bool isBreak);
    void returnValue(Input value);
    void enterFinalizer(std::size_t index, const Statement* target, bool isBreak);
    void finalizer(const TryNode& node, Carrier pending);
    void addGuard(std::uint32_t from, Label handler, Carrier carrier) {
        if (from != here()) {
            shared_.tree.budget.append(out_.guards, {from, here(), handler, carrier});
        }
    }
    // Notes the line of the source for comments in the assembly text.
    void noteLine(Position at) {
        if (out_.lines.empty() || out_.lines.back().line != at.line) {
            shared_.tree.budget.append(out_.lines, {here(), at.line});
        }
        statement_ = at;
    }

    // ---------------------------------------------------------- expressions

    // The value of an expression, wherever it is. May take a register.
    Input value(const Expression& node);
    // Puts the value into `out`. Unless `free` is set, the register keeps its old
    // value until the expression is finished, even if it ends with an exception.
    void into(const Expression& node, Register out, bool free);
    // Runs an expression whose value nobody needs.
    void effect(const Expression& node);
    // Jumps if the value is true (or false, for `when` == false).
    void branch(const Expression& node, bool when, Label target);

    // Instructions read constants on the right side only, so a number on the left
    // changes places with a register if the operator allows it.
    Operator arrange(Operator op, Input& left, Input& right) const;
    void operate(Operator op, Input left, Input right, Register out, Position at);
    void binary(const BinaryNode& node, std::size_t count, Register out, bool free);
    void compareAndJump(const BinaryNode& node, bool when, Label target);
    // Jumps if `value` decides the result of && || ?? without the other side.
    void jumpIfDecided(Operator op, Register value, Label target);
    void logical(const LogicalNode& node, Register out);
    void unary(const UnaryNode& node, Register out);
    void deleteTarget(const AccessNode& node, Register out);
    // `out` is kNone if nobody needs the value.
    void update(const UpdateNode& node, Register out);
    void assignment(const AssignmentNode& node, Register out);
    void compound(const AssignmentNode& node, Register out);
    void templateText(const TemplateNode& node, Register out);
    void object(const ObjectNode& node, Register out);
    void list(const Listed<const Expression*>& items, Register out);
    void newObject(const NewNode& node, Register out);

    // The first `count` links of an access. The object in front of the last link
    // goes to `self` if this is wanted. Jumps to `skipped` where ?. ends the chain.
    void chain(const AccessNode& node, std::size_t count, Register out, bool free, Register self, Label skipped);
    Input chainValue(const AccessNode& node, std::size_t count, Label skipped);
    void access(const AccessNode& node, Register out, bool free, Register self);
    void arguments(const Listed<const Expression*>& items, Register group);
    std::uint32_t groupSize(const Listed<const Expression*>& items) const {
        return spreads(items) ? 3 : static_cast<std::uint32_t>(items.size()) + 2;
    }

    // ------------------------------------------------------------- patterns

    // A property that is about to be read or written.
    struct Reference {
        Register base = 0;
        const Text* key = nullptr;  // null for a computed key
        Input item{0};
        bool isLiteral = false;
        Position at;
    };
    Reference refer(const AccessNode& node, const Expression* next);
    void readReference(Reference& reference, Register out);
    void writeReference(const Reference& reference, Input value);

    void assign(const Expression& target, Input value, bool declares);
    void assignArray(const ArrayPatternNode& pattern, Input value, bool declares);
    void assignObject(const ObjectPatternNode& pattern, Input value, bool declares);
    template <class Emit>
    void assignPlace(const Target& place, bool declares, Emit source);
    void fallback(const Expression* node, Register out);

    Context& shared_;
    const Function& function_;
    FunctionCode out_;
    std::uint32_t nextRegister_ = 0;
    std::uint32_t nextCarrier_ = 1;
    Carrier currentCarrier_ = 0;
    std::vector<std::uint32_t> labels_;  // positions
    std::uint32_t lastBound_ = kNone;
    std::vector<Exit> exits_;
    std::vector<Finalizer> finalizers_;
    Position statement_;
};

// ---------------------------------------------------------------- functions

FunctionCode FunctionCompiler::run() {
    const Function& function = function_;
    out_.name = function.name == nullptr ? kNoText : text(function.name);
    out_.length = function.length;
    out_.constructs = function.canConstruct();
    out_.isArrow = function.isArrow();
    statement_ = function.start;
    if (function.form == FunctionForm::Program) {
        openScope(*function.scope);
        startScope(*function.scope);
    } else {
        bindParameters();
    }
    declareFunctions(*function.bodyScope);
    if (function.result != nullptr) {
        noteLine(function.result->start);
        emit(Opcode::Return, value(*function.result).code);
    } else {
        statements(function.body);
    }
    if (out_.code.empty() || !endsPath(out_.code.back().op) || lastBound_ == here()) {
        emit(Opcode::Return, undefined().code);
    }
    for (Instruction& instruction : out_.code) {
        const std::string_view kinds = infoOf(instruction.op).operands;
        for (std::size_t o = 0; o < kinds.size(); ++o) {
            if (kinds[o] == 'l') {
                instruction.operands[o] = labels_[instruction.operands[o]];
            }
        }
    }
    for (Guard& guard : out_.guards) {
        guard.handler = labels_[guard.handler];
    }
    return std::move(out_);
}

// The machine puts the arguments into the first registers. Where possible these
// are the registers of the parameters, too.
void FunctionCompiler::bindParameters() {
    const Listed<Target>& parameters = function_.parameters;
    std::uint32_t count = static_cast<std::uint32_t>(parameters.size());
    if (count > 0 && parameters.back().rest) {
        --count;
    }
    out_.parameters = count;
    take(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        if (parameters[i].target->kind == NodeKind::Name) {
            const Variable& variable = *static_cast<const NameNode*>(parameters[i].target)->variable;
            if (isRegister(variable) && !variable.guarded) {
                shared_.places[variable.number] = i;
            }
        }
    }
    openScope(*function_.scope);
    startScope(*function_.scope);
    if (function_.selfName != nullptr && function_.selfName->used) {
        const Temporaries temporaries(*this);
        const Register self = take();
        emit(Opcode::Self, self);
        storeVariable(*function_.selfName, {self});
    }
    if (function_.parameterScope != function_.scope) {
        openScope(*function_.parameterScope);
        startScope(*function_.parameterScope);
    }
    if (function_.arguments != nullptr) {
        const Temporaries temporaries(*this);
        const Register arguments = take();
        emit(Opcode::Arguments, arguments);
        storeVariable(*function_.arguments, {arguments});
    }
    for (std::uint32_t i = 0; i < parameters.size(); ++i) {
        if (i < count && parameters[i].target->kind == NodeKind::Name) {
            const Variable& variable = *static_cast<const NameNode*>(parameters[i].target)->variable;
            if (isRegister(variable) && !variable.guarded && placeOf(variable) == i) {
                fallback(parameters[i].fallback, i);  // the argument is there already
                continue;
            }
        }
        assignPlace(parameters[i], true, [&](Register out) {
            if (parameters[i].rest) {
                emit(Opcode::Surplus, out, i);
            } else {
                set(out, {i});
            }
        });
    }
    if (function_.bodyScope != function_.parameterScope) {
        openScope(*function_.bodyScope);
        startScope(*function_.bodyScope);
        for (const CopiedParameter& copied : function_.copiedParameters) {
            const Temporaries temporaries(*this);
            storeVariable(*copied.variable, loadVariable(*copied.parameter, take()));
        }
    }
}

// --------------------------------------------------------- scopes, variables

void FunctionCompiler::openScope(const Scope& scope) {
    ScopePlace place;
    if (scope.parent != nullptr) {
        place.level = shared_.scopes.at(scope.parent).level;
    }
    if (scope.hasShared) {
        ++place.level;
        place.carrier = takeCarrier();
        place.outside = currentCarrier_;
    }
    shared_.scopes[&scope] = place;
    std::uint32_t slots = 0;
    for (const Variable* variable : scope.variables) {
        std::uint32_t& to = shared_.places[variable->number];
        const bool isParameter = variable->kind == VariableKind::Parameter || variable->kind == VariableKind::Guarded;
        if (!isRegister(*variable)) {
            to = slots++;
        } else if (!isParameter || to == kNone) {
            // A register that was never used before is undefined.
            const bool wasUsed = nextRegister_ != out_.registers;
            to = take();
            if (variable->kind == VariableKind::Var && wasUsed) {
                set(to, undefined());
            }
        }
        out_.variables += (out_.variables.empty() ? "" : ", ") + variable->name->utf8() + "=" +
                          (isRegister(*variable) ? "r" + std::to_string(to)
                                                 : "c" + std::to_string(place.carrier) + "." + std::to_string(to));
    }
}

void FunctionCompiler::startScope(const Scope& scope) {
    const ScopePlace& place = shared_.scopes.at(&scope);
    if (scope.hasShared) {
        std::uint32_t slots = 0;
        for (const Variable* variable : scope.variables) {
            slots += variable->shared ? 1 : 0;
        }
        emit(Opcode::Scope, place.carrier, place.outside, slots);
        currentCarrier_ = place.carrier;
    }
    for (const Variable* variable : scope.variables) {
        if (variable->guarded) {
            if (isRegister(*variable)) {
                emit(Opcode::Unset, placeOf(*variable));
            } else {
                emit(Opcode::UnsetIn, place.carrier, placeOf(*variable));
            }
        }
    }
}

void FunctionCompiler::declareFunctions(const Scope& scope) {
    for (const FunctionDeclaration* item : scope.functions) {
        const Temporaries temporaries(*this);
        const Register out = isRegister(*item->variable) ? placeOf(*item->variable) : take();
        makeClosure(*item->function, out);
        storeVariable(*item->variable, {out});
    }
}

// Number of scope objects between c0 and the one with a variable of an outer function.
std::uint32_t FunctionCompiler::distanceTo(const Variable& variable) const {
    return shared_.scopes.at(function_.scope->parent).level - shared_.scopes.at(variable.scope).level;
}

Input FunctionCompiler::loadVariable(const Variable& variable, Register out) {
    if (isRegister(variable)) {
        return {placeOf(variable), true};
    }
    if (variable.scope->function == &function_) {
        emit(Opcode::Fetch, out, shared_.scopes.at(variable.scope).carrier, placeOf(variable));
    } else {
        emit(Opcode::FetchOut, out, distanceTo(variable), placeOf(variable));
    }
    return {out};
}

void FunctionCompiler::storeVariable(const Variable& variable, Input value) {
    if (isRegister(variable)) {
        set(placeOf(variable), value);
    } else if (variable.scope->function == &function_) {
        emit(Opcode::Store, shared_.scopes.at(variable.scope).carrier, placeOf(variable), value.code);
    } else {
        emit(Opcode::StoreOut, distanceTo(variable), placeOf(variable), value.code);
    }
}

const Variable* FunctionCompiler::simpleTarget(const Expression& target) const {
    if (target.kind != NodeKind::Name) {
        return nullptr;
    }
    const auto& name = static_cast<const NameNode&>(target);
    const bool simple = name.variable != nullptr && isRegister(*name.variable) && !name.variable->isConstant() &&
                        !name.mayBeUnset;
    return simple ? name.variable : nullptr;
}

// Reads a variable. `out` is used if it is not in a register already; without it
// a register is taken.
Input FunctionCompiler::loadName(const NameNode& node, Register out) {
    if (node.variable == nullptr) {
        // These three cannot be changed.
        if (node.name->units == u"undefined") {
            return undefined();
        }
        if (node.name->units == u"NaN") {
            return number(std::numeric_limits<double>::quiet_NaN());
        }
        if (node.name->units == u"Infinity") {
            return number(std::numeric_limits<double>::infinity());
        }
    }
    const bool needsRegister = node.variable == nullptr || !isRegister(*node.variable);
    const Register to = needsRegister && out == kNone ? take() : out;
    if (node.variable == nullptr) {
        emitAt(node.start, Opcode::Global, to, text(node.name));
        return {to};
    }
    const Input value = loadVariable(*node.variable, to);
    if (node.mayBeUnset) {
        emitAt(node.start, Opcode::Need, value.code, text(node.name));
    }
    return value;
}

void FunctionCompiler::storeName(const NameNode& node, Input value) {
    if (node.variable == nullptr) {
        emitAt(node.start, Opcode::PutGlobal, text(node.name), value.code);
        return;
    }
    if (node.mayBeUnset) {
        const Temporaries temporaries(*this);
        loadName(node, kNone);
    }
    if (node.variable->isConstant()) {
        emitAt(node.start, Opcode::Locked);
    } else {
        storeVariable(*node.variable, value);
    }
}

// --------------------------------------------------------------- statements

void FunctionCompiler::statement(const Statement& node) {
    const Temporaries temporaries(*this);
    if (node.kind != NodeKind::Block && node.kind != NodeKind::Empty && node.kind != NodeKind::FunctionDeclaration) {
        noteLine(node.start);
    }
    switch (node.kind) {
        case NodeKind::ExpressionStatement: effect(*static_cast<const ExpressionStatement&>(node).expression); break;
        case NodeKind::Declaration: declaration(static_cast<const DeclarationNode&>(node)); break;
        case NodeKind::Block: block(static_cast<const BlockNode&>(node)); break;
        case NodeKind::If: ifStatement(static_cast<const IfNode&>(node)); break;
        case NodeKind::While:
        case NodeKind::DoWhile: whileStatement(static_cast<const WhileNode&>(node)); break;
        case NodeKind::For: forStatement(static_cast<const ForNode&>(node)); break;
        case NodeKind::ForOf:
        case NodeKind::ForIn: forEachStatement(static_cast<const ForEachNode&>(node)); break;
        case NodeKind::Switch: switchStatement(static_cast<const SwitchNode&>(node)); break;
        case NodeKind::Break:
        case NodeKind::Continue:
            jumpTo(static_cast<const JumpNode&>(node).target, node.kind == NodeKind::Break);
            break;
        case NodeKind::Labelled: {
            const Label end = makeLabel();
            exits_.push_back({&node, end, end, 0});
            statement(*static_cast<const LabelledNode&>(node).body);
            exits_.pop_back();
            bind(end);
            break;
        }
        case NodeKind::Return: {
            const Expression* result = static_cast<const ValueStatement&>(node).value;
            returnValue(result == nullptr ? undefined() : value(*result));
            break;
        }
        case NodeKind::Throw:
            emitAt(node.start, Opcode::Throw, value(*static_cast<const ValueStatement&>(node).value).code);
            break;
        case NodeKind::Try: tryStatement(static_cast<const TryNode&>(node)); break;
        default: break;
    }
}

void FunctionCompiler::declaration(const DeclarationNode& node) {
    for (const Declarator& item : node.list) {
        const Temporaries temporaries(*this);
        if (item.target->kind != NodeKind::Name) {
            assign(*item.target, value(*item.value), true);
            continue;
        }
        const Variable& variable = *static_cast<const NameNode*>(item.target)->variable;
        if (item.value == nullptr) {
            if (node.variables != VariableKind::Var) {
                storeVariable(variable, undefined());
            }
        } else if (isRegister(variable)) {
            into(*item.value, placeOf(variable), isFresh(variable));
        } else {
            storeVariable(variable, value(*item.value));
        }
    }
}

void FunctionCompiler::ifStatement(const IfNode& node) {
    const Label end = makeLabel();
    for (std::size_t i = 0; i < node.branches.size(); ++i) {
        const Branch& item = node.branches[i];
        const Label next = makeLabel();
        noteLine(item.condition->start);
        branch(*item.condition, false, next);
        statement(*item.body);
        if (i + 1 < node.branches.size() || node.otherwise != nullptr) {
            emit(Opcode::Jump, end);
        }
        bind(next);
    }
    if (node.otherwise != nullptr) {
        statement(*node.otherwise);
    }
    bind(end);
}

void FunctionCompiler::whileStatement(const WhileNode& node) {
    // The condition stands behind the body, which saves one jump in each round.
    const Label test = makeLabel();
    const Label end = makeLabel();
    if (node.kind == NodeKind::While) {
        emit(Opcode::Jump, test);
    }
    const Label body = labelHere();
    exits_.push_back({&node, end, test, 0});
    statement(*node.body);
    exits_.pop_back();
    bind(test);
    noteLine(node.condition->start);
    branch(*node.condition, true, body);
    bind(end);
}

void FunctionCompiler::forStatement(const ForNode& node) {
    const InScope scope(*this, node.scope);
    if (node.first != nullptr) {
        statement(*node.first);
    }
    // Functions made in one round keep the variables of this round.
    const auto nextRound = [&] {
        if (node.scope != nullptr && node.scope->hasShared) {
            emit(Opcode::Renew, currentCarrier_);
        }
    };
    const Label next = makeLabel();
    const Label test = makeLabel();
    const Label end = makeLabel();
    nextRound();
    if (node.condition != nullptr) {
        emit(Opcode::Jump, test);
    }
    const Label body = labelHere();
    exits_.push_back({&node, end, next, 0});
    statement(*node.body);
    exits_.pop_back();
    bind(next);
    noteLine(node.start);
    nextRound();
    if (node.update != nullptr) {
        effect(*node.update);
    }
    bind(test);
    if (node.condition != nullptr) {
        branch(*node.condition, true, body);
    } else {
        emit(Opcode::Jump, body);
    }
    bind(end);
}

void FunctionCompiler::forEachStatement(const ForEachNode& node) {
    const Register source = take();
    {
        const bool guarded = node.scope != nullptr && node.scope->hasGuarded;
        const InScope scope(*this, guarded ? node.scope : nullptr);
        into(*node.list, source, true);
    }
    const Carrier iterator = takeCarrier();
    const std::string text = describe(*node.list);
    emitAt(node.list->start, node.kind == NodeKind::ForOf ? Opcode::Iterate : Opcode::IterateKeys, iterator, source, 0,
           &text);
    const InScope scope(*this, node.scope, false);
    const Label next = labelHere();
    const Label end = makeLabel();
    const bool declares = node.declaration != nullptr;
    // The next value goes to the variable directly if nothing can come between.
    const Variable* direct = simpleTarget(*node.target);
    if (declares && node.target->kind == NodeKind::Name) {
        const Variable* variable = static_cast<const NameNode*>(node.target)->variable;
        direct = isRegister(*variable) && !variable->guarded ? variable : nullptr;
    }
    const Register item = direct != nullptr ? placeOf(*direct) : take();
    emit(Opcode::Next, item, iterator, end);
    if (node.scope != nullptr) {
        startScope(*node.scope);
    }
    if (direct == nullptr) {
        assign(*node.target, {item}, declares);
    }
    exits_.push_back({&node, end, next, 0});
    statement(*node.body);
    exits_.pop_back();
    emit(Opcode::Jump, next);
    bind(end);
}

void FunctionCompiler::switchStatement(const SwitchNode& node) {
    const Register chosen = take();
    into(*node.value, chosen, true);
    const InScope scope(*this, node.scope);
    const Label end = makeLabel();
    Label otherwise = end;
    std::vector<Label> starts;
    for (const Case& item : node.cases) {
        starts.push_back(makeLabel());
        if (item.test == nullptr) {
            otherwise = starts.back();
            continue;
        }
        const Temporaries temporaries(*this);
        noteLine(item.start);
        const Input test = value(*item.test);
        emit(Opcode::IfSame, chosen, test.code, starts.back());
    }
    emit(Opcode::Jump, otherwise);
    exits_.push_back({&node, end, kNone, 0});
    for (std::size_t i = 0; i < node.cases.size(); ++i) {
        bind(starts[i]);
        statements(node.cases[i].body);
    }
    exits_.pop_back();
    bind(end);
}

void FunctionCompiler::enterFinalizer(std::size_t index, const Statement* target, bool isBreak) {
    Finalizer& through = finalizers_[index];
    std::uint32_t way = 0;
    while (way < through.ways.size() && (through.ways[way].target != target || through.ways[way].isBreak != isBreak)) {
        ++way;
    }
    if (way == through.ways.size()) {
        through.ways.push_back({target, isBreak});
    }
    set(through.reason, number(way + kFirstWay));
    emit(Opcode::Jump, through.start);
}

void FunctionCompiler::jumpTo(const Statement* target, bool isBreak) {
    for (std::size_t i = exits_.size(); i-- > 0;) {
        const Exit& exit = exits_[i];
        if (exit.target == nullptr) {
            enterFinalizer(exit.finalizer, target, isBreak);
            return;
        }
        if (exit.target == target) {
            emit(Opcode::Jump, isBreak ? exit.onBreak : exit.onContinue);
            return;
        }
    }
}

void FunctionCompiler::returnValue(Input value) {
    for (std::size_t i = exits_.size(); i-- > 0;) {
        if (exits_[i].target == nullptr) {
            set(finalizers_[exits_[i].finalizer].result, value);
            enterFinalizer(exits_[i].finalizer, nullptr, false);
            return;
        }
    }
    emit(Opcode::Return, value.code);
}

void FunctionCompiler::tryStatement(const TryNode& node) {
    const Carrier pending = takeCarrier();
    const bool hasFinalizer = node.finalizer != nullptr;
    if (hasFinalizer) {
        const Label start = makeLabel();
        const Register reason = take();
        finalizers_.push_back({start, reason, take(), {}});
        exits_.push_back({nullptr, 0, 0, finalizers_.size() - 1});
    }
    const std::uint32_t begin = here();
    block(*node.block);
    if (node.handler != nullptr) {
        const Label handler = makeLabel();
        const Label done = makeLabel();
        addGuard(begin, handler, pending);
        emit(Opcode::Jump, done);
        bind(handler);
        const InScope scope(*this, node.caughtScope);
        if (node.caught != nullptr) {
            Target place{};
            place.target = node.caught;
            assignPlace(place, true, [&](Register out) { emit(Opcode::Caught, out, pending); });
        }
        block(*node.handler);
        bind(done);
    }
    if (hasFinalizer) {
        const Label interrupted = makeLabel();
        addGuard(begin, interrupted, pending);
        set(finalizers_.back().reason, number(kNormalEnd));
        emit(Opcode::Jump, finalizers_.back().start);
        bind(interrupted);
        finalizer(node, pending);
    }
}

void FunctionCompiler::finalizer(const TryNode& node, Carrier pending) {
    exits_.pop_back();
    const Finalizer own = std::move(finalizers_.back());
    finalizers_.pop_back();
    set(own.reason, number(kException));
    bind(own.start);
    block(*node.finalizer);
    // Goes on as it was planned before the block.
    const Label done = makeLabel();
    const Label exception = makeLabel();
    std::vector<Label> ways;
    emit(Opcode::When, own.reason, kException, exception);
    for (std::uint32_t i = 0; i < own.ways.size(); ++i) {
        ways.push_back(makeLabel());
        emit(Opcode::When, own.reason, i + kFirstWay, ways.back());
    }
    emit(Opcode::Jump, done);
    bind(exception);
    emit(Opcode::Rethrow, pending);
    for (std::size_t i = 0; i < ways.size(); ++i) {
        bind(ways[i]);
        if (own.ways[i].target == nullptr) {
            returnValue({own.result});
        } else {
            jumpTo(own.ways[i].target, own.ways[i].isBreak);
        }
    }
    bind(done);
}

// -------------------------------------------------------------- expressions

Input FunctionCompiler::value(const Expression& node) {
    switch (node.kind) {
        case NodeKind::Number: return number(static_cast<const NumberNode&>(node).value);
        case NodeKind::String: return constant(text(static_cast<const StringNode&>(node).value));
        case NodeKind::Boolean:
            return special(static_cast<const BooleanNode&>(node).value ? Constant::Kind::True : Constant::Kind::False);
        case NodeKind::Null: return special(Constant::Kind::Null);
        case NodeKind::Name: return loadName(static_cast<const NameNode&>(node), kNone);
        case NodeKind::Unary: {
            const auto& item = static_cast<const UnaryNode&>(node);
            if (item.op == Operator::Negate && item.operand->kind == NodeKind::Number) {
                return number(-static_cast<const NumberNode*>(item.operand)->value);
            }
            break;
        }
        case NodeKind::Assignment:
            if (const Variable* variable = simpleTarget(*static_cast<const AssignmentNode&>(node).target)) {
                effect(node);
                return {placeOf(*variable), true};
            }
            break;
        case NodeKind::Update: {
            const auto& item = static_cast<const UpdateNode&>(node);
            const Variable* variable = simpleTarget(*item.target);
            if (item.prefix && variable != nullptr) {
                effect(node);
                return {placeOf(*variable), true};
            }
            break;
        }
        default: break;
    }
    const Register out = take();
    into(node, out, true);
    return {out};
}

void FunctionCompiler::into(const Expression& node, Register out, bool free) {
    const Temporaries temporaries(*this);
    switch (node.kind) {
        case NodeKind::Name: {
            const auto& name = static_cast<const NameNode&>(node);
            set(out, loadName(name, free || !name.mayBeUnset ? out : kNone));
            return;
        }
        case NodeKind::This: emit(Opcode::This, out); return;
        case NodeKind::FunctionValue: makeClosure(*static_cast<const FunctionNode&>(node).function, out); return;
        case NodeKind::Unary: unary(static_cast<const UnaryNode&>(node), out); return;
        case NodeKind::Update: update(static_cast<const UpdateNode&>(node), out); return;
        case NodeKind::Binary: {
            const auto& item = static_cast<const BinaryNode&>(node);
            binary(item, item.rest.size(), out, free);
            return;
        }
        case NodeKind::Conditional: {
            const auto& item = static_cast<const ConditionalNode&>(node);
            const Label no = makeLabel();
            const Label end = makeLabel();
            branch(*item.condition, false, no);
            into(*item.yes, out, free);
            emit(Opcode::Jump, end);
            bind(no);
            into(*item.no, out, free);
            bind(end);
            return;
        }
        case NodeKind::Assignment: assignment(static_cast<const AssignmentNode&>(node), out); return;
        case NodeKind::Access: access(static_cast<const AccessNode&>(node), out, free, kNone); return;
        case NodeKind::New: newObject(static_cast<const NewNode&>(node), out); return;
        case NodeKind::Sequence: {
            const auto& items = static_cast<const SequenceNode&>(node).items;
            for (std::size_t i = 0; i + 1 < items.size(); ++i) {
                effect(*items[i]);
            }
            into(*items.back(), out, free);
            return;
        }
        case NodeKind::Template:
        case NodeKind::Array:
        case NodeKind::Object:
        case NodeKind::Logical: break;
        default: set(out, value(node)); return;
    }
    // These are built up step by step.
    const Register result = free ? out : take();
    if (node.kind == NodeKind::Template) {
        templateText(static_cast<const TemplateNode&>(node), result);
    } else if (node.kind == NodeKind::Array) {
        list(static_cast<const ArrayNode&>(node).elements, result);
    } else if (node.kind == NodeKind::Object) {
        object(static_cast<const ObjectNode&>(node), result);
    } else {
        logical(static_cast<const LogicalNode&>(node), result);
    }
    set(out, {result});
}

void FunctionCompiler::effect(const Expression& node) {
    const Temporaries temporaries(*this);
    switch (node.kind) {
        case NodeKind::Number:
        case NodeKind::String:
        case NodeKind::Boolean:
        case NodeKind::Null:
        case NodeKind::This:
        case NodeKind::FunctionValue: return;
        case NodeKind::Name: {
            const auto& name = static_cast<const NameNode&>(node);
            if (name.variable == nullptr || name.mayBeUnset) {
                loadName(name, kNone);
            }
            return;
        }
        case NodeKind::Assignment: assignment(static_cast<const AssignmentNode&>(node), kNone); return;
        case NodeKind::Update: update(static_cast<const UpdateNode&>(node), kNone); return;
        case NodeKind::Sequence:
            for (const Expression* item : static_cast<const SequenceNode&>(node).items) {
                effect(*item);
            }
            return;
        case NodeKind::Conditional: {
            const auto& item = static_cast<const ConditionalNode&>(node);
            const Label no = makeLabel();
            const Label end = makeLabel();
            branch(*item.condition, false, no);
            effect(*item.yes);
            emit(Opcode::Jump, end);
            bind(no);
            effect(*item.no);
            bind(end);
            return;
        }
        case NodeKind::Logical: {
            const auto& item = static_cast<const LogicalNode&>(node);
            const Label end = makeLabel();
            const Expression* operand = item.first;
            for (const Operand& next : item.rest) {
                const Temporaries inner(*this);
                if (item.op == Operator::Coalesce) {
                    jumpIfDecided(item.op, inRegister(value(*operand)), end);
                } else {
                    branch(*operand, item.op == Operator::Or, end);
                }
                operand = next.value;
            }
            effect(*operand);
            bind(end);
            return;
        }
        default: into(node, take(), true); return;
    }
}

namespace {

bool isComparison(Operator op) {
    switch (op) {
        case Operator::Less:
        case Operator::LessEqual:
        case Operator::Greater:
        case Operator::GreaterEqual:
        case Operator::Equal:
        case Operator::NotEqual:
        case Operator::StrictEqual:
        case Operator::StrictNotEqual: return true;
        default: return false;
    }
}

// "unless less" is not the same as "if greater or equal", because of NaN.
Opcode jumpOf(Operator op, bool when) {
    switch (op) {
        case Operator::Less: return when ? Opcode::IfLess : Opcode::UnlessLess;
        case Operator::LessEqual: return when ? Opcode::IfLessEqual : Opcode::UnlessLessEqual;
        case Operator::Greater: return when ? Opcode::IfGreater : Opcode::UnlessGreater;
        case Operator::GreaterEqual: return when ? Opcode::IfGreaterEqual : Opcode::UnlessGreaterEqual;
        case Operator::Equal: return when ? Opcode::IfEqual : Opcode::IfNotEqual;
        case Operator::NotEqual: return when ? Opcode::IfNotEqual : Opcode::IfEqual;
        case Operator::StrictEqual: return when ? Opcode::IfSame : Opcode::IfDiffer;
        default: return when ? Opcode::IfDiffer : Opcode::IfSame;
    }
}

}  // namespace

void FunctionCompiler::branch(const Expression& node, bool when, Label target) {
    const Temporaries temporaries(*this);
    if (node.kind == NodeKind::Boolean) {
        if (static_cast<const BooleanNode&>(node).value == when) {
            emit(Opcode::Jump, target);
        }
        return;
    }
    if (node.kind == NodeKind::Unary && static_cast<const UnaryNode&>(node).op == Operator::Not) {
        branch(*static_cast<const UnaryNode&>(node).operand, !when, target);
        return;
    }
    if (node.kind == NodeKind::Logical && static_cast<const LogicalNode&>(node).op != Operator::Coalesce) {
        const auto& item = static_cast<const LogicalNode&>(node);
        // The value that ends the evaluation: false for &&, true for ||.
        const bool decisive = item.op == Operator::Or;
        const Label end = makeLabel();
        const Expression* operand = item.first;
        for (const Operand& next : item.rest) {
            branch(*operand, decisive, when == decisive ? target : end);
            operand = next.value;
        }
        branch(*operand, when, target);
        bind(end);
        return;
    }
    if (node.kind == NodeKind::Binary) {
        const auto& item = static_cast<const BinaryNode&>(node);
        if (isComparison(item.rest.back().op)) {
            compareAndJump(item, when, target);
            return;
        }
    }
    emit(when ? Opcode::If : Opcode::Unless, inRegister(value(node)), target);
}

void FunctionCompiler::compareAndJump(const BinaryNode& node, bool when, Label target) {
    const Operand& last = node.rest.back();
    Input left{0};
    if (node.rest.size() == 1) {
        left = value(*node.first);
    } else {
        left = {take()};
        binary(node, node.rest.size() - 1, left.code, true);
    }
    left = stable(left, last.value);
    Input right = value(*last.value);
    const Operator op = arrange(last.op, left, right);
    emitAt(last.at, jumpOf(op, when), inRegister(left), right.code, target);
}

Operator FunctionCompiler::arrange(Operator op, Input& left, Input& right) const {
    if (!left.isConstant() || right.isConstant() || exchanged(op) == Operator::None ||
        shared_.program.constants[left.code & ~kConstantFlag].kind != Constant::Kind::Number) {
        return op;
    }
    std::swap(left, right);
    return exchanged(op);
}

void FunctionCompiler::operate(Operator op, Input left, Input right, Register out, Position at) {
    op = arrange(op, left, right);
    emitAt(at, opcodeOf(op), out, inRegister(left), right.code);
}

void FunctionCompiler::binary(const BinaryNode& node, std::size_t count, Register out, bool free) {
    Input left = value(*node.first);
    const Register between = free || count == 1 ? out : take();
    for (std::size_t i = 0; i < count; ++i) {
        const Temporaries temporaries(*this);
        const Operand& operand = node.rest[i];
        left = stable(left, operand.value);
        const Input right = value(*operand.value);
        const Register to = i + 1 == count ? out : between;
        operate(operand.op, left, right, to, operand.at);
        left = {to};
    }
}

void FunctionCompiler::jumpIfDecided(Operator op, Register value, Label target) {
    emit(op == Operator::And ? Opcode::Unless : op == Operator::Or ? Opcode::If : Opcode::UnlessNullish, value, target);
}

void FunctionCompiler::logical(const LogicalNode& node, Register out) {
    const Label end = makeLabel();
    into(*node.first, out, true);
    for (const Operand& operand : node.rest) {
        jumpIfDecided(node.op, out, end);
        into(*operand.value, out, true);
    }
    bind(end);
}

void FunctionCompiler::unary(const UnaryNode& node, Register out) {
    const Expression& operand = *node.operand;
    switch (node.op) {
        case Operator::Delete:
            if (operand.kind == NodeKind::Access) {
                deleteTarget(static_cast<const AccessNode&>(operand), out);
            } else {
                effect(operand);
                set(out, special(Constant::Kind::True));
            }
            return;
        case Operator::Void:
            effect(operand);
            set(out, undefined());
            return;
        case Operator::TypeOf:
            if (operand.kind == NodeKind::Name && static_cast<const NameNode&>(operand).variable == nullptr) {
                const Register found = take();
                emit(Opcode::Probe, found, text(static_cast<const NameNode&>(operand).name));
                emit(Opcode::TypeOf, out, found);
                return;
            }
            break;
        case Operator::Negate:
            if (operand.kind == NodeKind::Number) {
                set(out, value(node));
                return;
            }
            break;
        default: break;
    }
    const Register from = inRegister(value(operand));
    if (node.op == Operator::Not || node.op == Operator::TypeOf) {
        emit(opcodeOf(node.op), out, from);
    } else {
        emitAt(node.start, opcodeOf(node.op), out, from);
    }
}

void FunctionCompiler::deleteTarget(const AccessNode& node, Register out) {
    const Link& link = node.links.back();
    if (link.kind == LinkKind::Call) {
        access(node, take(), true, kNone);
        set(out, special(Constant::Kind::True));
        return;
    }
    const Label skipped = makeLabel();
    Input base = chainValue(node, node.links.size() - 1, skipped);
    base = {inRegister(stable(base, link.item))};
    if (link.optional) {
        emit(Opcode::IfNullish, base.code, skipped);
    }
    if (link.kind == LinkKind::Property) {
        emitAt(link.at, Opcode::Delete, out, base.code, text(link.key));
    } else {
        const Input item = value(*link.item);
        emitAt(link.at, Opcode::DeleteAt, out, base.code, item.code);
    }
    bind(skipped);
    if (node.hasOptional) {
        set(out, special(Constant::Kind::True));
    }
}

void FunctionCompiler::update(const UpdateNode& node, Register out) {
    const Opcode op = node.increment ? Opcode::Increase : Opcode::Decrease;
    const bool needsOld = !node.prefix && out != kNone;
    if (const Variable* variable = simpleTarget(*node.target)) {
        const Register place = placeOf(*variable);
        if (needsOld) {
            const Register old = out == place ? take() : out;
            emitAt(node.at, Opcode::Number, old, place);
            emit(op, place, old);
            set(out, {old});
        } else {
            emitAt(node.at, op, place, place);
            if (out != kNone) {
                set(out, {place});
            }
        }
        return;
    }
    const auto change = [&](Register old, auto store) {
        if (needsOld) {
            const Register number = take();
            emitAt(node.at, Opcode::Number, number, old);
            old = number;
        }
        const Register changed = take();
        emitAt(node.at, op, changed, old);
        store(Input{changed});
        if (out != kNone) {
            set(out, {needsOld ? old : changed});
        }
    };
    if (node.target->kind == NodeKind::Name) {
        const auto& name = static_cast<const NameNode&>(*node.target);
        change(inRegister(loadName(name, kNone)), [&](Input value) { storeName(name, value); });
    } else {
        Reference reference = refer(static_cast<const AccessNode&>(*node.target), nullptr);
        const Register old = take();
        readReference(reference, old);
        change(old, [&](Input value) { writeReference(reference, value); });
    }
}

void FunctionCompiler::assignment(const AssignmentNode& node, Register out) {
    if (node.op != Operator::None) {
        compound(node, out);
        return;
    }
    Input result{0};
    if (const Variable* variable = simpleTarget(*node.target)) {
        into(*node.value, placeOf(*variable), false);
        result = {placeOf(*variable)};
    } else if (node.target->kind == NodeKind::Name) {
        result = value(*node.value);
        storeName(static_cast<const NameNode&>(*node.target), result);
    } else if (node.target->kind == NodeKind::Access) {
        const Reference reference = refer(static_cast<const AccessNode&>(*node.target), node.value);
        result = value(*node.value);
        writeReference(reference, result);
    } else {
        result = value(*node.value);
        if (result.isVariable) {
            const Register copy = take();  // the pattern may assign this variable
            set(copy, result);
            result = {copy};
        }
        assign(*node.target, result, false);
    }
    if (out != kNone) {
        set(out, result);
    }
}

// target op= value
void FunctionCompiler::compound(const AssignmentNode& node, Register out) {
    const bool isLogical = node.op == Operator::And || node.op == Operator::Or || node.op == Operator::Coalesce;
    if (const Variable* variable = simpleTarget(*node.target)) {
        const Register place = placeOf(*variable);
        if (isLogical) {
            const Label end = makeLabel();
            jumpIfDecided(node.op, place, end);
            into(*node.value, place, false);
            bind(end);
        } else {
            const Input left = stable({place, true}, node.value);
            operate(node.op, left, value(*node.value), place, node.at);
        }
        if (out != kNone) {
            set(out, {place});
        }
        return;
    }
    const Register current = take();
    const Label end = makeLabel();
    const auto change = [&](auto store) {
        if (isLogical) {
            jumpIfDecided(node.op, current, end);
            into(*node.value, current, true);
        } else {
            operate(node.op, {current}, value(*node.value), current, node.at);
        }
        store();
        bind(end);
    };
    if (node.target->kind == NodeKind::Name) {
        const auto& name = static_cast<const NameNode&>(*node.target);
        set(current, loadName(name, current));
        change([&] { storeName(name, {current}); });
    } else {
        Reference reference = refer(static_cast<const AccessNode&>(*node.target), node.value);
        readReference(reference, current);
        change([&] { writeReference(reference, {current}); });
    }
    if (out != kNone) {
        set(out, {current});
    }
}

void FunctionCompiler::templateText(const TemplateNode& node, Register out) {
    // Empty pieces are left out. The first value makes `out` a text in any case.
    bool started = !node.parts[0].text->units.empty() || node.values.empty();
    if (started) {
        set(out, constant(text(node.parts[0].text)));
    }
    for (std::size_t i = 0; i < node.values.size(); ++i) {
        const Temporaries temporaries(*this);
        const Expression& item = *node.values[i];
        const Register from = inRegister(value(item));
        const Register piece = started ? take() : out;
        emitAt(item.start, Opcode::Text, piece, from);
        if (started) {
            emitAt(item.start, Opcode::Add, out, out, piece);
        }
        started = true;
        if (const Text* next = node.parts[i + 1].text; !next->units.empty()) {
            emitAt(item.start, Opcode::Add, out, out, constant(text(next)).code);
        }
    }
}

void FunctionCompiler::object(const ObjectNode& node, Register out) {
    emit(Opcode::Object, out);
    for (const Property& property : node.properties) {
        const Temporaries temporaries(*this);
        if (property.form == PropertyForm::Spread) {
            emit(Opcode::Fields, out, inRegister(value(*property.value)));
        } else if (property.computed == nullptr) {
            const Input item = value(*property.value);
            emit(Opcode::Field, out, text(property.key), item.code);
        } else {
            const Register key = take();
            {
                const Temporaries inner(*this);
                emitAt(property.computed->start, Opcode::Key, key, out, inRegister(value(*property.computed)));
            }
            const Input item = value(*property.value);
            if (property.value->kind == NodeKind::FunctionValue &&
                static_cast<const FunctionNode*>(property.value)->function->name == nullptr) {
                emit(Opcode::Name, item.code, key);
            }
            emit(Opcode::FieldAt, out, key, item.code);
        }
    }
}

// Elements of an array literal, or arguments with `...` between them.
void FunctionCompiler::list(const Listed<const Expression*>& items, Register out) {
    emit(Opcode::Array, out);
    for (const Expression* item : items) {
        const Temporaries temporaries(*this);
        if (item == nullptr) {
            emit(Opcode::Gap, out);
        } else if (item->kind == NodeKind::Spread) {
            const Expression& source = *static_cast<const SpreadNode*>(item)->list;
            const Register from = inRegister(value(source));
            const std::string text = describe(source);
            emitAt(source.start, Opcode::Spread, out, from, 0, &text);
        } else {
            emit(Opcode::Append, out, value(*item).code);
        }
    }
}

// ------------------------------------------------------------- access, calls

// A call uses a group of registers next to each other: the function, `this` and
// the arguments, or one array of arguments if some of them are spread.
void FunctionCompiler::arguments(const Listed<const Expression*>& items, Register group) {
    if (spreads(items)) {
        list(items, group + 2);
        return;
    }
    for (std::uint32_t i = 0; i < items.size(); ++i) {
        into(*items[i], group + 2 + i, true);
    }
}

void FunctionCompiler::newObject(const NewNode& node, Register out) {
    const Register group = take(groupSize(node.arguments));
    into(*node.callee, group, true);
    arguments(node.arguments, group);
    const std::string text = describe(*node.callee);
    emitAt(node.start, spreads(node.arguments) ? Opcode::NewList : Opcode::New, out, group,
           spreads(node.arguments) ? 0 : static_cast<std::uint32_t>(node.arguments.size()), &text);
}

void FunctionCompiler::access(const AccessNode& node, Register out, bool free, Register self) {
    const Label skipped = makeLabel();
    chain(node, node.links.size(), out, free, self, skipped);
    if (!node.hasOptional) {
        bind(skipped);
        return;
    }
    const Label end = makeLabel();
    emit(Opcode::Jump, end);
    bind(skipped);
    set(out, undefined());
    if (self != kNone) {
        set(self, undefined());
    }
    bind(end);
}

Input FunctionCompiler::chainValue(const AccessNode& node, std::size_t count, Label skipped) {
    if (count == 0) {
        return value(*node.base);
    }
    const Register out = take();
    chain(node, count, out, true, kNone, skipped);
    return {out};
}

void FunctionCompiler::chain(const AccessNode& node, std::size_t count, Register out, bool free, Register self,
                             Label skipped) {
    const Temporaries temporaries(*this);
    const Register between = free || count == 1 ? out : take();
    Register group = kNone;  // registers of the next call
    Input now{0};
    // For base.method(...) the base goes where the call expects `this`.
    const bool startsMethod = count > 1 && node.links[0].kind != LinkKind::Call && node.links[1].kind == LinkKind::Call;
    if (node.links[0].kind != LinkKind::Call && !startsMethod) {
        now = value(*node.base);
    }
    const std::uint32_t kept = nextRegister_;
    if (startsMethod) {
        group = take(groupSize(node.links[1].arguments));
        into(*node.base, group + 1, true);
        now = {group + 1};
    } else if (node.links[0].kind == LinkKind::Call) {
        group = take(groupSize(node.links[0].arguments));
        if (node.base->kind == NodeKind::Access) {  // (a.b)()
            access(static_cast<const AccessNode&>(*node.base), group, true, group + 1);
        } else {
            into(*node.base, group, true);
            set(group + 1, undefined());
        }
        now = {group};
    }
    for (std::size_t i = 0; i < count; ++i) {
        const Link& link = node.links[i];
        const bool isLast = i + 1 == count;
        if (link.optional) {
            now = {inRegister(now), now.isVariable};
            emit(Opcode::IfNullish, now.code, skipped);
        }
        Register to = isLast ? out : between;
        const bool beforeCall = !isLast && node.links[i + 1].kind == LinkKind::Call;
        if (link.kind == LinkKind::Call) {
            arguments(link.arguments, group);
            const Register from = group;
            nextRegister_ = kept;
            if (beforeCall) {
                group = take(groupSize(node.links[i + 1].arguments));
                to = group;
            }
            const std::string text = describe(node, i);
            const bool isList = spreads(link.arguments);
            emitAt(link.at, isList ? Opcode::CallList : Opcode::Call, to, from,
                   isList ? 0 : static_cast<std::uint32_t>(link.arguments.size()), &text);
            if (beforeCall) {
                set(group + 1, undefined());
            } else if (isLast && self != kNone) {
                set(self, undefined());
            }
            now = {to};
            continue;
        }
        if (beforeCall) {
            if (i > 0) {
                group = take(groupSize(node.links[i + 1].arguments));
                set(group + 1, now);
            }
            to = group;
            now = {group + 1};
        } else if (isLast && self != kNone) {
            set(self, now);
            now = {self};
        }
        const std::uint32_t mark = nextRegister_;
        if (link.kind == LinkKind::Property) {
            emitAt(link.at, Opcode::Get, to, inRegister(now), text(link.key));
        } else {
            const Register base = inRegister(stable(now, link.item));
            const Input item = value(*link.item);
            emitAt(link.at, Opcode::GetAt, to, base, item.code);
        }
        nextRegister_ = mark;
        now = {to};
    }
}

// ----------------------------------------------------------------- patterns

// Evaluates object and key of an assigned property. They stay as they are while
// `next` is evaluated.
FunctionCompiler::Reference FunctionCompiler::refer(const AccessNode& node, const Expression* next) {
    const Link& link = node.links.back();
    Reference reference;
    reference.at = link.at;
    reference.key = link.key;
    Input base = chainValue(node, node.links.size() - 1, makeLabel());
    base = stable(stable(base, link.item), next);
    reference.base = inRegister(base);
    if (link.kind == LinkKind::Item) {
        reference.isLiteral = link.item->kind == NodeKind::Number || link.item->kind == NodeKind::String;
        reference.item = stable(value(*link.item), next);
    }
    return reference;
}

void FunctionCompiler::readReference(Reference& reference, Register out) {
    if (reference.key != nullptr) {
        emitAt(reference.at, Opcode::Get, out, reference.base, text(reference.key));
        return;
    }
    if (!reference.isLiteral) {
        // Converted once, although it is used for reading and for writing.
        const Register key = take();
        emitAt(reference.at, Opcode::Key, key, reference.base, inRegister(reference.item));
        reference.item = {key};
    }
    emitAt(reference.at, Opcode::GetAt, out, reference.base, reference.item.code);
}

void FunctionCompiler::writeReference(const Reference& reference, Input value) {
    if (reference.key != nullptr) {
        emitAt(reference.at, Opcode::Put, reference.base, text(reference.key), value.code);
    } else {
        emitAt(reference.at, Opcode::PutAt, reference.base, reference.item.code, value.code);
    }
}

void FunctionCompiler::assign(const Expression& target, Input value, bool declares) {
    const Temporaries temporaries(*this);
    switch (target.kind) {
        case NodeKind::Name: {
            const auto& name = static_cast<const NameNode&>(target);
            if (declares) {
                storeVariable(*name.variable, value);
            } else {
                storeName(name, value);
            }
            return;
        }
        case NodeKind::Access:
            writeReference(refer(static_cast<const AccessNode&>(target), nullptr), value);
            return;
        case NodeKind::ArrayPattern: assignArray(static_cast<const ArrayPatternNode&>(target), value, declares); return;
        default: assignObject(static_cast<const ObjectPatternNode&>(target), value, declares); return;
    }
}

// Assigns what `source` puts into a register. The target is evaluated before.
template <class Emit>
void FunctionCompiler::assignPlace(const Target& place, bool declares, Emit source) {
    const Temporaries temporaries(*this);
    if (place.target->kind == NodeKind::Access) {
        const Reference reference = refer(static_cast<const AccessNode&>(*place.target), place.fallback);
        const Register item = take();
        source(item);
        fallback(place.fallback, item);
        writeReference(reference, {item});
        return;
    }
    const bool isName = place.target->kind == NodeKind::Name;
    const bool direct = isName && declares && isFresh(*static_cast<const NameNode*>(place.target)->variable);
    const Register item = direct ? placeOf(*static_cast<const NameNode*>(place.target)->variable) : take();
    source(item);
    fallback(place.fallback, item);
    if (!direct) {
        assign(*place.target, {item}, declares);
    }
}

void FunctionCompiler::fallback(const Expression* node, Register out) {
    if (node != nullptr) {
        const Label present = makeLabel();
        emit(Opcode::IfDiffer, out, undefined().code, present);
        into(*node, out, true);
        bind(present);
    }
}

void FunctionCompiler::assignArray(const ArrayPatternNode& pattern, Input value, bool declares) {
    const Carrier iterator = takeCarrier();
    emitAt(pattern.start, Opcode::Iterate, iterator, inRegister(value));
    for (const Target& element : pattern.elements) {
        const Temporaries temporaries(*this);
        if (element.target == nullptr) {
            emit(Opcode::Take, take(), iterator);
        } else {
            const Opcode op = element.rest ? Opcode::Drain : Opcode::Take;
            assignPlace(element, declares, [&](Register out) { emit(op, out, iterator); });
        }
    }
}

void FunctionCompiler::assignObject(const ObjectPatternNode& pattern, Input value, bool declares) {
    Register from = inRegister(value);
    if (value.isVariable) {
        from = take();  // the pattern may assign this variable
        set(from, value);
    }
    emitAt(pattern.start, Opcode::NeedObject, from);
    Register used = kNone;  // array of the keys that do not belong to the rest
    if (pattern.rest != nullptr) {
        used = take();
        emit(Opcode::Array, used);
    }
    for (const PropertyTarget& property : pattern.properties) {
        const Temporaries temporaries(*this);
        Register key = kNone;
        if (property.computed != nullptr) {
            key = take();
            emitAt(property.computed->start, Opcode::Key, key, from, inRegister(this->value(*property.computed)));
        }
        if (used != kNone) {
            std::uint32_t index = 0;
            const Input name = key != kNone                                       ? Input{key}
                               : readArrayIndex(property.key->units, index) ? number(index)
                                                                                  : constant(text(property.key));
            emit(Opcode::Append, used, name.code);
        }
        assignPlace(property.place, declares, [&](Register out) {
            if (key != kNone) {
                emitAt(property.start, Opcode::GetAt, out, from, key);
            } else {
                emitAt(property.start, Opcode::Get, out, from, text(property.key));
            }
        });
    }
    if (pattern.rest != nullptr) {
        Target rest{};
        rest.target = pattern.rest;
        assignPlace(rest, declares, [&](Register out) { emitAt(pattern.restStart, Opcode::Others, out, from, used); });
    }
}

}  // namespace

Program compileProgram(const SyntaxTree& tree, std::uint32_t limit) {
    Context context(tree, limit);
    context.program.sourceName = tree.source->name();
    for (const Function* function : tree.functions) {
        tree.budget.append(context.program.functions, FunctionCompiler(context, *function).run());
    }
    normalize(context.program);
    return std::move(context.program);
}

}  // namespace jsteps
