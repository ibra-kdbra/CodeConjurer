#pragma once

#include <cstdint>
#include <string_view>

namespace jsteps {

// The instruction set. Each function works on its own registers:
//   r  hold values of the script,
//   c  ("carriers") hold things of the machine: scopes, iterators and caught
//      exceptions. c0 is the scope in which the function was made.
//
// The letters after the name say what the operands are:
//   d  register that receives the result
//   r  register that is read
//   v  register that is read, or a constant
//   c  carrier
//   k  constant text
//   n  number
//   l  place in the same function
//   f  function
// docs/bytecode.md explains every instruction.
//
// clang-format off
#define JSTEPS_INSTRUCTIONS(X)                                                                     \
    /* values and variables */                                                                     \
    X(Set, "set", "dv") X(Unset, "unset", "d") X(Need, "need", "rk")                               \
    X(Scope, "scope", "ccn") X(Renew, "renew", "c") X(UnsetIn, "unset.in", "cn")                   \
    X(Fetch, "fetch", "dcn") X(Store, "store", "cnv")                                              \
    X(FetchOut, "fetch.out", "dnn") X(StoreOut, "store.out", "nnv")                                \
    X(Global, "global", "dk") X(Probe, "probe", "dk") X(PutGlobal, "global.put", "kv")             \
    X(Locked, "locked", "")                                                                        \
    /* operators */                                                                                \
    X(Add, "add", "drv") X(Subtract, "sub", "drv") X(Multiply, "mul", "drv")                       \
    X(Divide, "div", "drv") X(Remainder, "rem", "drv") X(Power, "pow", "drv")                      \
    X(ShiftLeft, "shl", "drv") X(ShiftRight, "shr", "drv")                                         \
    X(ShiftRightUnsigned, "shr.zero", "drv")                                                       \
    X(And, "and", "drv") X(Or, "or", "drv") X(Xor, "xor", "drv")                                   \
    X(Less, "lt", "drv") X(LessEqual, "le", "drv")                                                 \
    X(Greater, "gt", "drv") X(GreaterEqual, "ge", "drv")                                           \
    X(Equal, "eq", "drv") X(NotEqual, "ne", "drv")                                                 \
    X(Same, "same", "drv") X(Differ, "differ", "drv")                                              \
    X(In, "in", "drv") X(InstanceOf, "instanceof", "drv")                                          \
    X(Negate, "neg", "dr") X(Number, "number", "dr") X(Not, "not", "dr") X(Invert, "invert", "dr") \
    X(TypeOf, "typeof", "dr") X(Text, "text", "dr")                                                \
    X(Increase, "inc", "dr") X(Decrease, "dec", "dr")                                              \
    /* jumps */                                                                                    \
    X(Jump, "jump", "l") X(If, "if", "rl") X(Unless, "unless", "rl")                               \
    X(IfNullish, "if.nullish", "rl") X(UnlessNullish, "unless.nullish", "rl")                      \
    X(IfLess, "if.lt", "rvl") X(IfLessEqual, "if.le", "rvl")                                       \
    X(IfGreater, "if.gt", "rvl") X(IfGreaterEqual, "if.ge", "rvl")                                 \
    X(UnlessLess, "unless.lt", "rvl") X(UnlessLessEqual, "unless.le", "rvl")                       \
    X(UnlessGreater, "unless.gt", "rvl") X(UnlessGreaterEqual, "unless.ge", "rvl")                 \
    X(IfEqual, "if.eq", "rvl") X(IfNotEqual, "if.ne", "rvl")                                       \
    X(IfSame, "if.same", "rvl") X(IfDiffer, "if.differ", "rvl")                                    \
    X(When, "when", "rnl")                                                                         \
    /* objects and arrays */                                                                       \
    X(Object, "object", "d") X(Array, "array", "d") X(Append, "append", "rv")                     \
    X(Gap, "gap", "r") X(Spread, "spread", "rr")                                                   \
    X(Field, "field", "rkv") X(FieldAt, "field.at", "rrv") X(Fields, "fields", "rr")               \
    X(Get, "get", "drk") X(GetAt, "get.at", "drv") X(Put, "put", "rkv") X(PutAt, "put.at", "rvv")  \
    X(Delete, "delete", "drk") X(DeleteAt, "delete.at", "drv")                                     \
    X(Key, "key", "drr") X(NeedObject, "need.object", "r") X(Others, "others", "drr")              \
    /* functions */                                                                                \
    X(Closure, "closure", "dfc") X(Name, "name", "rr") X(This, "this", "d") X(Self, "self", "d")   \
    X(Arguments, "arguments", "d") X(Surplus, "surplus", "dn")                                     \
    X(Call, "call", "drn") X(CallList, "call.list", "dr")                                          \
    X(New, "new", "drn") X(NewList, "new.list", "dr") X(Return, "return", "v")                     \
    /* exceptions and iteration */                                                                 \
    X(Throw, "throw", "v") X(Rethrow, "rethrow", "c") X(Caught, "caught", "dc")                    \
    X(Iterate, "iterate", "cr") X(IterateKeys, "iterate.keys", "cr")                               \
    X(Next, "next", "dcl") X(Take, "take", "dc") X(Drain, "drain", "dc")
// clang-format on

enum class Opcode : std::uint8_t {
#define X(name, text, operands) name,
    JSTEPS_INSTRUCTIONS(X)
#undef X
};

constexpr std::uint32_t kOpcodeCount = static_cast<std::uint32_t>(Opcode::Drain) + 1;
constexpr std::size_t kMaxOperands = 3;

struct OpcodeInfo {
    std::string_view name;
    std::string_view operands;
};
const OpcodeInfo& infoOf(Opcode op);

// Instructions after which the next one is not reached.
inline bool endsPath(Opcode op) {
    return op == Opcode::Jump || op == Opcode::Return || op == Opcode::Throw || op == Opcode::Rethrow ||
           op == Opcode::Locked;
}

}  // namespace jsteps
