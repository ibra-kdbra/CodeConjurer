#include "vm/machine.h"

#include "runtime/display.h"
#include "runtime/operations.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace jsteps {

// ------------------------------------------------------------------ loading

Machine::Machine(Runtime& runtime, const Program& program) : runtime_(runtime), program_(program) {
    constants_.reserve(program.constants.size());
    for (const Constant& constant : program.constants) {
        switch (constant.kind) {
            case Constant::Kind::Undefined: constants_.push_back(Value()); break;
            case Constant::Kind::Null: constants_.push_back(Value::null()); break;
            case Constant::Kind::False: constants_.push_back(Value::boolean(false)); break;
            case Constant::Kind::True: constants_.push_back(Value::boolean(true)); break;
            case Constant::Kind::Number: constants_.push_back(Value::number(constant.number)); break;
            case Constant::Kind::Text: constants_.push_back(Value::of(runtime.heap.atom(constant.text))); break;
        }
    }
    codes_.resize(program.functions.size());
    infos_.reserve(program.functions.size());
    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        const FunctionCode& source = program.functions[i];
        load(source, codes_[i]);
        infos_.push_back({source.name == kNoText ? nullptr : constants_[source.name].string(), source.length,
                          source.constructs, source.isArrow, &codes_[i]});
    }
    runtime.engine = this;
}

Machine::~Machine() { runtime_.engine = nullptr; }

void Machine::load(const FunctionCode& source, Code& code) {
    code.source = &source;
    runtime_.heap.check(source.code.size() * sizeof(Step));
    runtime_.heap.charge(source.code.size() * sizeof(Step));
    code.steps.reserve(source.code.size());
    const auto isIndex = [&](std::uint32_t constant) { return toKey(runtime_, constants_[constant]).isIndex(); };
    for (const Instruction& instruction : source.code) {
        Step step{instruction.op, 0, instruction.operands[0], instruction.operands[1], instruction.operands[2]};
        // Fixed names that are indexes go the way of computed ones, so that the
        // other instructions only have to look at named properties.
        switch (step.op) {
            case Opcode::Get:
            case Opcode::Delete:
                if (isIndex(step.c)) {
                    step.op = step.op == Opcode::Get ? Opcode::GetAt : Opcode::DeleteAt;
                    step.c |= kConstantFlag;
                }
                break;
            case Opcode::Put:
            case Opcode::Field:
                if (isIndex(step.b)) {
                    step.op = step.op == Opcode::Put ? Opcode::PutAt : Opcode::FieldAt;
                    step.b |= kConstantFlag;
                }
                break;
            // The built-in names never change their place while a script runs.
            case Opcode::Global:
            case Opcode::Probe:
            case Opcode::PutGlobal: {
                const PropertyTable& globals = runtime_.globals->named;
                const std::uint32_t name = step.op == Opcode::PutGlobal ? step.a : step.b;
                const NamedValue* found = globals.find(constants_[name].string());
                step.c = found == nullptr ? kNoText : static_cast<std::uint32_t>(found - &globals.at(0));
                break;
            }
            default: break;
        }
        code.steps.push_back(step);
    }
    code.guarded = partsOf(source.guards);
}

// Works out once which guard counts where, so that an exception does not have to
// look through all guards of a long function.
std::vector<Machine::GuardedPart> Machine::partsOf(const std::vector<Guard>& guards) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> borders;  // instruction, number of the guard
    for (std::uint32_t i = 0; i < guards.size(); ++i) {
        borders.emplace_back(guards[i].from, i);
        borders.emplace_back(guards[i].to, i);
    }
    std::sort(borders.begin(), borders.end());
    std::vector<GuardedPart> parts;
    std::set<std::uint32_t> open;  // the first one of these counts
    for (std::size_t i = 0; i < borders.size();) {
        const std::uint32_t place = borders[i].first;
        for (; i < borders.size() && borders[i].first == place; ++i) {
            const std::uint32_t number = borders[i].second;
            if (guards[number].from == place) {
                open.insert(number);
            } else {
                open.erase(number);
            }
        }
        parts.push_back({place, open.empty() ? nullptr : &guards[*open.begin()]});
    }
    return parts;
}

void Machine::markRoots(Marker& marker) {
    for (const Value value : constants_) {
        marker.mark(value);
    }
    for (const Frame* frame = top_; frame != nullptr; frame = frame->below) {
        // Whoever makes a call holds these as well, but nothing here relies on it.
        marker.mark(frame->closure);
        marker.mark(frame->self);
        marker.mark(frame->instance);
    }
}

// ---------------------------------------------------------- frames, reports

// Takes over the arguments and makes the call the current one. The registers of
// the call, and what was taken since `mark`, are given back by pop().
void Machine::push(const FunctionInfo& info, Closure* closure, Value self, const Value* arguments,
                   std::uint32_t count, ValueStack::Mark mark) {
    runtime_.safePoint();
    Frame*& next = top_ == nullptr ? unused_ : top_->above;
    if (next == nullptr) {
        runtime_.heap.charge(kFramesPerBlock * sizeof(Frame));
        blocks_.push_back(std::make_unique<Frame[]>(kFramesPerBlock));
        Frame* block = blocks_.back().get();
        for (std::size_t i = 0; i + 1 < kFramesPerBlock; ++i) {
            block[i].above = &block[i + 1];
        }
        next = block;
    }
    Frame& frame = *next;
    const auto& code = *static_cast<const Code*>(info.code);
    const FunctionCode& source = *code.source;
    Value* registers = runtime_.stack.take(std::size_t{source.registers} + source.carriers);
    std::copy_n(arguments, std::min(count, source.parameters), registers);
    frame.below = top_;
    frame.code = &code;
    frame.at = code.steps.data();
    frame.registers = registers;
    frame.carriers = registers + source.registers;
    if (closure != nullptr && closure->scope != nullptr) {
        frame.carriers[0] = Value::internal(closure->scope);
    }
    frame.info = &info;
    frame.closure = closure;
    frame.self = info.isArrow && closure != nullptr ? closure->self : self;
    frame.instance = Value();
    frame.arguments = arguments;
    frame.count = count;
    frame.level = top_ == nullptr ? 0 : top_->level + 1;
    frame.mark = mark;
    top_ = &frame;
}

void Machine::pop() {
    runtime_.stack.release(top_->mark);
    if (top_->closure != nullptr) {
        runtime_.leaveCall();
    }
    top_ = top_->below;
}

namespace {

// The entry for an instruction, or the closest one before it.
const Spot* spotFor(const FunctionCode& function, std::uint32_t instruction) {
    const auto after = std::upper_bound(function.spots.begin(), function.spots.end(), instruction,
                                        [](std::uint32_t i, const Spot& spot) { return i < spot.instruction; });
    return after == function.spots.begin() ? nullptr : &*(after - 1);
}

}  // namespace

void Machine::capture(Trace& trace) const {
    if (top_ == nullptr) {
        return;
    }
    const std::size_t total = std::size_t{top_->level} + 1;
    const std::size_t half = Trace::kShown / 2;
    trace.omitted = total > Trace::kShown ? total - Trace::kShown : 0;
    trace.calls.reserve(total - trace.omitted);
    std::size_t i = 0;
    for (const Frame* frame = top_; frame != nullptr; frame = frame->below, ++i) {
        if (trace.omitted == 0 || i < half || i >= total - half) {
            const auto at = static_cast<std::uint32_t>(frame->at - frame->code->steps.data());
            const Spot* spot = spotFor(*frame->code->source, at);
            trace.calls.push_back({frame->info, spot == nullptr ? Position{} : spot->at});
        }
    }
}

// How a message names the operand of the current instruction.
std::u16string Machine::textAt(const Frame& frame, Value value) const {
    const auto at = static_cast<std::uint32_t>(frame.at - frame.code->steps.data());
    const Spot* spot = spotFor(*frame.code->source, at);
    if (spot != nullptr && spot->instruction == at && spot->text != kNoText) {
        return program_.constants[spot->text].text;
    }
    return describeValue(runtime_, value);
}

// Bytecode of the compiler never gets here, but a file can contain anything.
void Machine::misused(const char* what) const {
    runtime_.raise(ErrorType::Type, std::string("faulty bytecode: ") + what);
}

ScopeCell* Machine::scopeIn(Value carrier) const {
    if (carrier.isInternal() && carrier.cell()->kind == CellKind::Scope) {
        return static_cast<ScopeCell*>(carrier.cell());
    }
    if (!carrier.isUndefined()) {
        misused("the carrier holds no scope");
    }
    return nullptr;
}

ScopeCell* Machine::outerScope(const Frame& frame, std::uint32_t distance) const {
    ScopeCell* scope = scopeIn(frame.carriers[0]);
    for (; distance > 0 && scope != nullptr; --distance) {
        scope = scope->outer;
    }
    return scope;
}

Iterator* Machine::iteratorIn(Value carrier) const {
    if (!carrier.isInternal() || carrier.cell()->kind != CellKind::Iterator) {
        misused("the carrier holds no iterator");
    }
    return static_cast<Iterator*>(carrier.cell());
}

ArrayObject* Machine::arrayIn(Value value) const {
    if (!value.isObject() || !value.object()->isArray()) {
        misused("the register holds no array");
    }
    auto* array = static_cast<ArrayObject*>(value.object());
    if (array->length == Elements::kNone) {
        runtime_.raise(ErrorType::Range, "Invalid array length");
    }
    return array;
}

// ------------------------------------------------------------------ running

void Machine::run() {
    const KeepScope scope(runtime_.heap, false);
    push(infos_[0], nullptr, Value(), nullptr, 0, runtime_.stack.mark());
    execute(top_);
}

Value Machine::call(Closure& callee, Value self, const Value* arguments, std::uint32_t count, bool constructing) {
    if (runtime_.nativeStack.nearlyFull()) {
        runtime_.raise(ErrorType::Range, "Maximum call stack size exceeded");
    }
    const KeepScope scope(runtime_.heap, false);
    runtime_.enterCall();
    push(*callee.info, &callee, self, arguments, count, runtime_.stack.mark());
    if (constructing) {
        top_->instance = self;
    }
    return execute(top_);
}

// Runs until the call `first` has returned.
Value Machine::execute(Frame* first) {
    const bool watched = runtime_.options.trace || runtime_.options.maxSteps != 0;
    for (;;) {
        Thrown* thrown = nullptr;
        try {
            return watched ? loop<true>(first) : loop<false>(first);
        } catch (const ScriptThrow& caught) {
            thrown = caught.thrown;
        }
        if (!unwind(first, thrown)) {
            throw ScriptThrow(thrown);
        }
    }
}

// Goes to the closest handler for an exception. Ends calls that have none; if
// `first` is one of them the result is false.
bool Machine::unwind(const Frame* first, Thrown* thrown) {
    while (top_ != first->below) {
        Frame& frame = *top_;
        const auto at = static_cast<std::uint32_t>(frame.at - frame.code->steps.data());
        const std::vector<GuardedPart>& parts = frame.code->guarded;
        const auto behind = std::upper_bound(parts.begin(), parts.end(), at,
                                             [](std::uint32_t i, const GuardedPart& part) { return i < part.start; });
        const Guard* guard = behind == parts.begin() ? nullptr : (behind - 1)->guard;
        if (guard != nullptr) {
            frame.carriers[guard->carrier] = Value::internal(thrown);
            frame.at = frame.code->steps.data() + guard->handler;
            return true;
        }
        pop();
    }
    return false;
}

// Calls a function with the elements of an array as arguments.
void Machine::callList(Frame& frame, const Step& step, bool constructing) {
    Value* group = frame.registers + step.b;
    const Value callee = group[0];
    const Value list = group[2];
    if (!list.isObject() || !list.object()->isArray()) {
        misused("the register holds no array");
    }
    if (constructing ? !isConstructor(callee) : !isCallable(callee)) {
        raiseMisuse(runtime_, constructing ? Misuse::NoConstructor : Misuse::NoFunction, textAt(frame, callee), callee);
    }
    const auto& array = *static_cast<const ArrayObject*>(list.object());
    const std::uint32_t count = array.length;
    const auto collect = [&] {
        Value* arguments = runtime_.stack.take(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            const Value item = array.elements.get(i);
            arguments[i] = item.isHole() ? Value() : item;
        }
        return arguments;
    };
    if (callee.object()->kind == CellKind::Closure) {
        runtime_.enterCall();
        auto* closure = static_cast<Closure*>(callee.object());
        const ValueStack::Mark mark = runtime_.stack.mark();
        if (constructing) {
            group[1] = runtime_.makeInstance(callee);
        }
        push(*closure->info, closure, group[1], collect(), count, mark);
        top_->result = step.a;
        if (constructing) {
            top_->instance = group[1];
        }
        return;
    }
    const Places places(runtime_.stack, 0);  // gives the arguments back
    const Value* arguments = collect();
    frame.registers[step.a] = constructing ? runtime_.construct(callee, arguments, count)
                                           : runtime_.call(callee, group[1], arguments, count);
}

// One line of the trace: the instruction and the values that it reads.
void Machine::watch(const Frame& frame, const Step& step) {
    const auto at = static_cast<std::size_t>(&step - frame.code->steps.data());
    const Instruction& instruction = frame.code->source->code[at];
    std::string line = "f" + std::to_string(frame.info - infos_.data()) + ":" + std::to_string(at) + "  " +
                       instructionToText(program_, instruction);
    const std::string_view kinds = infoOf(instruction.op).operands;
    std::string values;
    const auto note = [&](std::uint32_t place) {
        const Value value = frame.registers[place];
        values += (values.empty() ? "r" : ", r") + std::to_string(place) + "=" +
                  (value.isHole() ? "(unset)" : displayed(runtime_, value));
    };
    for (std::size_t o = 0; o < kinds.size(); ++o) {
        const std::uint32_t operand = instruction.operands[o];
        if (kinds[o] == 'r' || (kinds[o] == 'v' && (operand & kConstantFlag) == 0)) {
            note(operand);
        }
    }
    if (instruction.op == Opcode::Call || instruction.op == Opcode::New) {
        for (std::uint32_t i = 1; i < instruction.operands[2] + 2 && i < 10; ++i) {
            note(instruction.operands[1] + i);
        }
    }
    line.resize(std::max<std::size_t>(line.size() + 2, 40), ' ');
    runtime_.messages.write((values.empty() ? line.substr(0, line.find_last_not_of(' ') + 1) : line + values) + "\n");
}

namespace {

// Whole numbers that fit into 32 bits, the usual case for bit operations.
inline bool isInt32(double value) { return value >= -2147483648.0 && value <= 2147483647.0; }

double remainder(double left, double right) {
    // Not for -0, whose remainder is -0.
    if (left > 0 && right >= 1 && left <= 4294967295.0 && right <= 4294967295.0) {
        const auto first = static_cast<std::uint32_t>(left);
        const auto second = static_cast<std::uint32_t>(right);
        if (first == left && second == right) {
            return first % second;
        }
    }
    return calculate(Arithmetic::Remainder, left, right);
}

}  // namespace

template <bool kWatched>
Value Machine::loop(Frame* first) {
    Runtime& runtime = runtime_;
    Frame* frame = nullptr;
    Value* r = nullptr;            // registers
    Value* carriers = nullptr;
    const Step* start = nullptr;   // first instruction of the function
    const Step* at = nullptr;      // current instruction
    // The highest bit of an operand chooses between register and constant.
    const Value* readable[2] = {nullptr, constants_.data()};

    const auto resume = [&] {
        frame = top_;
        r = frame->registers;
        carriers = frame->carriers;
        start = frame->code->steps.data();
        at = frame->at;
        readable[0] = r;
    };
    const auto value = [&](std::uint32_t operand) {
        return readable[operand >> 31][operand & ~kConstantFlag];
    };
    // Has to be done before anything that can fail or run other code.
    const auto save = [&] { frame->at = at; };
    const auto jump = [&](std::uint32_t target) {
        const Step* to = start + target;
        if (to <= at) {
            runtime.safePoint();
        }
        at = to;
    };
    resume();

// The number operands are the usual case; anything else is left to the runtime.
#define JSTEPS_ARITHMETIC(name, fast)                                                \
    case Opcode::name: {                                                             \
        const Value left = r[at->b];                                                 \
        const Value right = value(at->c);                                            \
        if (left.isNumber() && right.isNumber()) {                                   \
            const double x = left.number();                                          \
            const double y = right.number();                                         \
            r[at->a] = Value::number(fast);                                          \
        } else {                                                                     \
            save();                                                                  \
            r[at->a] = calculate(runtime, Arithmetic::name, left, right);            \
        }                                                                            \
        ++at;                                                                        \
        break;                                                                       \
    }
#define JSTEPS_COMPARE(name, op)                                                     \
    case Opcode::name: {                                                             \
        const Value left = r[at->b];                                                 \
        const Value right = value(at->c);                                            \
        if (left.isNumber() && right.isNumber()) {                                   \
            r[at->a] = Value::boolean(left.number() op right.number());              \
        } else {                                                                     \
            save();                                                                  \
            r[at->a] = Value::boolean(compare(runtime, Order::name, left, right));   \
        }                                                                            \
        ++at;                                                                        \
        break;                                                                       \
    }
#define JSTEPS_COMPARE_JUMP(name, op, expected)                                      \
    {                                                                                \
        const Value left = r[at->a];                                                 \
        const Value right = value(at->b);                                            \
        bool result;                                                                 \
        if (left.isNumber() && right.isNumber()) {                                   \
            result = left.number() op right.number();                                \
        } else {                                                                     \
            save();                                                                  \
            result = compare(runtime, Order::name, left, right);                     \
        }                                                                            \
        if (result == (expected)) {                                                  \
            jump(at->c);                                                             \
        } else {                                                                     \
            ++at;                                                                    \
        }                                                                            \
        break;                                                                       \
    }

    const auto same = [&](Value left, Value right) {
        return left.isNumber() && right.isNumber() ? left.number() == right.number()
                                                   : strictlyEqual(runtime, left, right);
    };
    const auto jumpIf = [&](bool condition, std::uint32_t target) {
        if (condition) {
            jump(target);
        } else {
            ++at;
        }
    };

    for (;;) {
        if constexpr (kWatched) {
            runtime.countSteps(1);
            if (runtime.options.trace) {
                watch(*frame, *at);
            }
        }
        switch (at->op) {
            // ---------------------------------------------- values, variables
            case Opcode::Set: r[at->a] = value(at->b); ++at; break;
            case Opcode::Unset: r[at->a] = Value::hole(); ++at; break;
            case Opcode::Need:
                if (r[at->a].isHole()) {
                    save();
                    raiseUnset(runtime, constants_[at->b].string());
                }
                ++at;
                break;
            case Opcode::Scope:
                save();
                carriers[at->a] = Value::internal(makeScope(runtime.heap, scopeIn(carriers[at->b]), at->c));
                ++at;
                break;
            case Opcode::Renew: {
                save();
                ScopeCell* scope = scopeIn(carriers[at->a]);
                if (scope != nullptr) {
                    carriers[at->a] = Value::internal(copyScope(runtime.heap, scope));
                }
                ++at;
                break;
            }
            case Opcode::UnsetIn:
            case Opcode::Store: {
                const Value carrier = carriers[at->a];
                save();
                ScopeCell* scope = scopeIn(carrier);
                if (scope == nullptr || at->b >= scope->count) {
                    misused("there is no such variable");
                }
                scope->slots()[at->b] = at->op == Opcode::Store ? value(at->c) : Value::hole();
                ++at;
                break;
            }
            case Opcode::Fetch: {
                save();
                ScopeCell* scope = scopeIn(carriers[at->b]);
                if (scope == nullptr || at->c >= scope->count) {
                    misused("there is no such variable");
                }
                r[at->a] = scope->slots()[at->c];
                ++at;
                break;
            }
            case Opcode::FetchOut: {
                save();
                ScopeCell* scope = outerScope(*frame, at->b);
                if (scope == nullptr || at->c >= scope->count) {
                    misused("there is no such variable");
                }
                r[at->a] = scope->slots()[at->c];
                ++at;
                break;
            }
            case Opcode::StoreOut: {
                save();
                ScopeCell* scope = outerScope(*frame, at->a);
                if (scope == nullptr || at->b >= scope->count) {
                    misused("there is no such variable");
                }
                scope->slots()[at->b] = value(at->c);
                ++at;
                break;
            }
            case Opcode::Global:
                if (at->c == kNoText) {
                    save();
                    raiseUndeclared(runtime, constants_[at->b].string());
                }
                r[at->a] = runtime.globals->named.at(at->c).value;
                ++at;
                break;
            case Opcode::Probe:
                r[at->a] = at->c == kNoText ? Value() : runtime.globals->named.at(at->c).value;
                ++at;
                break;
            case Opcode::PutGlobal: {
                save();
                const String* name = constants_[at->a].string();
                if (at->c == kNoText) {
                    raiseUndeclared(runtime, name);
                }
                NamedValue& place = runtime.globals->named.at(at->c);
                if ((place.limits() & kReadOnly) != 0) {
                    raiseFixedGlobal(runtime, name);
                }
                place.value = value(at->b);
                ++at;
                break;
            }
            case Opcode::Locked: save(); raiseConstant(runtime);

            // ----------------------------------------------------- operators
            case Opcode::Add: {
                const Value left = r[at->b];
                const Value right = value(at->c);
                if (left.isNumber() && right.isNumber()) {
                    r[at->a] = Value::number(left.number() + right.number());
                } else {
                    save();
                    r[at->a] = addValues(runtime, left, right);
                }
                ++at;
                break;
            }
            JSTEPS_ARITHMETIC(Subtract, x - y)
            JSTEPS_ARITHMETIC(Multiply, x* y)
            JSTEPS_ARITHMETIC(Divide, y != 0 ? x / y : calculate(Arithmetic::Divide, x, y))
            JSTEPS_ARITHMETIC(Remainder, remainder(x, y))
            JSTEPS_ARITHMETIC(Power, calculate(Arithmetic::Power, x, y))
            JSTEPS_ARITHMETIC(ShiftLeft, calculate(Arithmetic::ShiftLeft, x, y))
            JSTEPS_ARITHMETIC(ShiftRight, calculate(Arithmetic::ShiftRight, x, y))
            JSTEPS_ARITHMETIC(ShiftRightUnsigned, calculate(Arithmetic::ShiftRightUnsigned, x, y))
            JSTEPS_ARITHMETIC(And, isInt32(x) && isInt32(y) ? static_cast<std::int32_t>(x) & static_cast<std::int32_t>(y)
                                                            : calculate(Arithmetic::And, x, y))
            JSTEPS_ARITHMETIC(Or, isInt32(x) && isInt32(y) ? static_cast<std::int32_t>(x) | static_cast<std::int32_t>(y)
                                                           : calculate(Arithmetic::Or, x, y))
            JSTEPS_ARITHMETIC(Xor, isInt32(x) && isInt32(y) ? static_cast<std::int32_t>(x) ^ static_cast<std::int32_t>(y)
                                                            : calculate(Arithmetic::Xor, x, y))
            JSTEPS_COMPARE(Less, <)
            JSTEPS_COMPARE(LessEqual, <=)
            JSTEPS_COMPARE(Greater, >)
            JSTEPS_COMPARE(GreaterEqual, >=)
            case Opcode::Equal:
            case Opcode::NotEqual:
                save();
                r[at->a] = Value::boolean(looselyEqual(runtime, r[at->b], value(at->c)) == (at->op == Opcode::Equal));
                ++at;
                break;
            case Opcode::Same:
            case Opcode::Differ:
                r[at->a] = Value::boolean(same(r[at->b], value(at->c)) == (at->op == Opcode::Same));
                ++at;
                break;
            case Opcode::In:
                save();
                r[at->a] = Value::boolean(hasProperty(runtime, r[at->b], value(at->c)));
                ++at;
                break;
            case Opcode::InstanceOf:
                save();
                r[at->a] = Value::boolean(isInstance(runtime, r[at->b], value(at->c)));
                ++at;
                break;
            case Opcode::Negate:
            case Opcode::Number:
            case Opcode::Invert:
            case Opcode::Increase:
            case Opcode::Decrease: {
                const Value operand = r[at->b];
                double number;
                if (operand.isNumber()) {
                    number = operand.number();
                } else {
                    save();
                    number = toNumber(runtime, operand);
                }
                switch (at->op) {
                    case Opcode::Negate: number = -number; break;
                    case Opcode::Invert: number = calculate(Arithmetic::Xor, number, -1); break;
                    case Opcode::Increase: number += 1; break;
                    case Opcode::Decrease: number -= 1; break;
                    default: break;
                }
                r[at->a] = Value::number(number);
                ++at;
                break;
            }
            case Opcode::Not: r[at->a] = Value::boolean(!toBoolean(r[at->b])); ++at; break;
            case Opcode::TypeOf: r[at->a] = Value::of(typeName(runtime, r[at->b])); ++at; break;
            case Opcode::Text:
                save();
                r[at->a] = Value::of(toText(runtime, r[at->b]));
                ++at;
                break;

            // --------------------------------------------------------- jumps
            case Opcode::Jump: jump(at->a); break;
            case Opcode::If: jumpIf(toBoolean(r[at->a]), at->b); break;
            case Opcode::Unless: jumpIf(!toBoolean(r[at->a]), at->b); break;
            case Opcode::IfNullish: jumpIf(r[at->a].isNullish(), at->b); break;
            case Opcode::UnlessNullish: jumpIf(!r[at->a].isNullish(), at->b); break;
            case Opcode::IfLess: JSTEPS_COMPARE_JUMP(Less, <, true)
            case Opcode::IfLessEqual: JSTEPS_COMPARE_JUMP(LessEqual, <=, true)
            case Opcode::IfGreater: JSTEPS_COMPARE_JUMP(Greater, >, true)
            case Opcode::IfGreaterEqual: JSTEPS_COMPARE_JUMP(GreaterEqual, >=, true)
            case Opcode::UnlessLess: JSTEPS_COMPARE_JUMP(Less, <, false)
            case Opcode::UnlessLessEqual: JSTEPS_COMPARE_JUMP(LessEqual, <=, false)
            case Opcode::UnlessGreater: JSTEPS_COMPARE_JUMP(Greater, >, false)
            case Opcode::UnlessGreaterEqual: JSTEPS_COMPARE_JUMP(GreaterEqual, >=, false)
            case Opcode::IfEqual:
            case Opcode::IfNotEqual:
                save();
                jumpIf(looselyEqual(runtime, r[at->a], value(at->b)) == (at->op == Opcode::IfEqual), at->c);
                break;
            case Opcode::IfSame: jumpIf(same(r[at->a], value(at->b)), at->c); break;
            case Opcode::IfDiffer: jumpIf(!same(r[at->a], value(at->b)), at->c); break;
            case Opcode::When: jumpIf(r[at->a].isNumber() && r[at->a].number() == at->b, at->c); break;

            // ----------------------------------------------- objects, arrays
            case Opcode::Object: r[at->a] = Value::of(runtime.makeObject()); ++at; break;
            case Opcode::Array: r[at->a] = Value::of(runtime.makeArray()); ++at; break;
            case Opcode::Append:
                save();
                arrayIn(r[at->a])->append(runtime.heap, value(at->b));
                ++at;
                break;
            case Opcode::Gap:
                save();
                ++arrayIn(r[at->a])->length;
                ++at;
                break;
            case Opcode::Spread: {
                save();
                ArrayObject* array = arrayIn(r[at->a]);
                const Value source = r[at->b];
                Iterator* iterator = iterate(runtime, source);
                if (iterator == nullptr) {
                    raiseMisuse(runtime, Misuse::NotIterable, textAt(*frame, source), source);
                }
                appendRest(runtime, array, iterator);
                ++at;
                break;
            }
            case Opcode::Field:
            case Opcode::FieldAt: {
                save();
                const Value object = r[at->a];
                if (!object.isObject()) {
                    misused("the register holds no object");
                }
                const Value key = at->op == Opcode::Field ? constants_[at->b] : value(at->b);
                defineProperty(runtime, object.object(), toKey(runtime, key), value(at->c));
                ++at;
                break;
            }
            case Opcode::Fields:
                save();
                if (!r[at->a].isObject()) {
                    misused("the register holds no object");
                }
                copyProperties(runtime, r[at->a].object(), r[at->b], nullptr);
                ++at;
                break;
            case Opcode::Get:
                save();
                r[at->a] =
                    getNamed(runtime, r[at->b], constants_[at->c].string(), const_cast<Step*>(at)->hint);
                ++at;
                break;
            case Opcode::GetAt:
                save();
                r[at->a] = getComputed(runtime, r[at->b], value(at->c));
                ++at;
                break;
            case Opcode::Put:
                save();
                putNamed(runtime, r[at->a], constants_[at->b].string(), value(at->c), const_cast<Step*>(at)->hint);
                ++at;
                break;
            case Opcode::PutAt:
                save();
                putComputed(runtime, r[at->a], value(at->b), value(at->c));
                ++at;
                break;
            case Opcode::Delete:
            case Opcode::DeleteAt:
                save();
                deleteComputed(runtime, r[at->b], at->op == Opcode::Delete ? constants_[at->c] : value(at->c));
                r[at->a] = Value::boolean(true);
                ++at;
                break;
            case Opcode::Key:
                save();
                r[at->a] = keyValue(toKeyOf(runtime, r[at->b], r[at->c]));
                ++at;
                break;
            case Opcode::NeedObject:
                if (r[at->a].isNullish()) {
                    save();
                    raiseMisuse(runtime, Misuse::NoPattern, textAt(*frame, r[at->a]), r[at->a]);
                }
                ++at;
                break;
            case Opcode::Others: {
                save();
                const Value source = r[at->b];
                const ArrayObject* used = arrayIn(r[at->c]);
                Object* rest = runtime.makeObject();
                r[at->a] = Value::of(rest);
                copyProperties(runtime, rest, source, used);
                ++at;
                break;
            }

            // ----------------------------------------------------- functions
            case Opcode::Closure:
                save();
                r[at->a] = Value::of(runtime.makeClosure(&infos_[at->b], scopeIn(carriers[at->c]), frame->self));
                ++at;
                break;
            case Opcode::Name: {
                save();
                if (!r[at->a].isObject() || r[at->a].object()->kind != CellKind::Closure) {
                    misused("the register holds no function");
                }
                String* name = keyText(runtime, toKey(runtime, r[at->b]));
                static_cast<Closure*>(r[at->a].object())->name = name;
                ++at;
                break;
            }
            case Opcode::This: r[at->a] = frame->self; ++at; break;
            case Opcode::Self:
                r[at->a] = frame->closure == nullptr ? Value() : Value::of(frame->closure);
                ++at;
                break;
            case Opcode::Arguments:
                r[at->a] = Value::of(makeArguments(runtime, frame->arguments, frame->count));
                ++at;
                break;
            case Opcode::Surplus: {
                const std::uint32_t from = std::min(at->b, frame->count);
                r[at->a] = Value::of(makeArray(runtime, frame->arguments + from, frame->count - from));
                ++at;
                break;
            }
            case Opcode::Call:
            case Opcode::New: {
                save();
                Value* group = r + at->b;
                const Value callee = group[0];
                const bool constructing = at->op == Opcode::New;
                if (constructing ? !isConstructor(callee) : !isCallable(callee)) {
                    raiseMisuse(runtime, constructing ? Misuse::NoConstructor : Misuse::NoFunction,
                                textAt(*frame, callee), callee);
                }
                if (callee.object()->kind == CellKind::Closure) {
                    runtime.enterCall();
                    auto* closure = static_cast<Closure*>(callee.object());
                    if (constructing) {
                        group[1] = runtime.makeInstance(callee);
                    }
                    push(*closure->info, closure, group[1], group + 2, at->c, runtime.stack.mark());
                    top_->result = at->a;
                    if (constructing) {
                        top_->instance = group[1];
                    }
                    resume();
                    break;
                }
                if (constructing) {
                    r[at->a] = runtime.construct(callee, group + 2, at->c);
                } else if (callee.object()->kind == CellKind::Native) {
                    r[at->a] = runtime.callNative(*static_cast<NativeFunction*>(callee.object()), group[1], group + 2,
                                                  at->c, false);
                } else {
                    r[at->a] = runtime.call(callee, group[1], group + 2, at->c);
                }
                ++at;
                break;
            }
            case Opcode::CallList:
            case Opcode::NewList:
                save();
                callList(*frame, *at, at->op == Opcode::NewList);
                if (top_ != frame) {
                    resume();
                } else {
                    ++at;
                }
                break;
            case Opcode::Return: {
                Value result = value(at->a);
                if (frame->instance.isObject() && !result.isObject()) {
                    result = frame->instance;
                }
                const std::uint32_t to = frame->result;
                const bool isLast = frame == first;
                pop();
                if (isLast) {
                    return result;
                }
                resume();
                r[to] = result;
                ++at;
                break;
            }

            // ----------------------------------------- exceptions, iteration
            case Opcode::Throw:
            case Opcode::Rethrow: {
                save();
                Thrown* thrown = nullptr;
                if (at->op == Opcode::Throw) {
                    thrown = runtime.makeThrown(value(at->a));
                } else if (const Value held = carriers[at->a]; held.isInternal() && held.cell()->kind == CellKind::Thrown) {
                    thrown = static_cast<Thrown*>(held.cell());
                } else {
                    misused("the carrier holds no exception");
                }
                if (!unwind(first, thrown)) {
                    throw ScriptThrow(thrown);
                }
                resume();
                break;
            }
            case Opcode::Caught: {
                const Value held = carriers[at->b];
                if (!held.isInternal() || held.cell()->kind != CellKind::Thrown) {
                    save();
                    misused("the carrier holds no exception");
                }
                r[at->a] = static_cast<const Thrown*>(held.cell())->value;
                ++at;
                break;
            }
            case Opcode::Iterate:
            case Opcode::IterateKeys: {
                save();
                const Value source = r[at->b];
                Iterator* iterator = at->op == Opcode::Iterate ? iterate(runtime, source) : iterateKeys(runtime, source);
                if (iterator == nullptr) {
                    raiseMisuse(runtime, Misuse::NotIterable, textAt(*frame, source), source);
                }
                carriers[at->a] = Value::internal(iterator);
                ++at;
                break;
            }
            case Opcode::Next:
            case Opcode::Take: {
                save();
                Value item;
                const bool found = advance(runtime, iteratorIn(carriers[at->b]), item);
                if (at->op == Opcode::Take) {
                    r[at->a] = found ? item : Value();
                    ++at;
                } else if (found) {
                    r[at->a] = item;
                    ++at;
                } else {
                    jump(at->c);
                }
                break;
            }
            case Opcode::Drain: {
                save();
                ArrayObject* rest = runtime.makeArray();
                r[at->a] = Value::of(rest);
                appendRest(runtime, rest, iteratorIn(carriers[at->b]));
                ++at;
                break;
            }
        }
    }
#undef JSTEPS_ARITHMETIC
#undef JSTEPS_COMPARE
#undef JSTEPS_COMPARE_JUMP
}

}  // namespace jsteps
