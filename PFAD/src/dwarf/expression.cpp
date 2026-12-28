#include "dwarf/expression.h"

#include "dwarf/constants.h"
#include "dwarf/debug_file.h"

namespace calltrace {

namespace {

constexpr int mostSteps = 10000;
constexpr std::size_t deepestStack = 256;

// Signals that the value cannot be determined. Never leaves this file.
struct Undetermined {};

class Machine {
public:
    Machine(ByteView expression, const ExpressionContext& context, std::optional<std::uint64_t> start, int nesting)
        : code_(expression), size_(expression.size), context_(context), nesting_(nesting) {
        if (start) push(*start);
    }

    // The state after the last operation.
    std::vector<LocationPiece> run() {
        for (int step = 0; !code_.atEnd(); ++step) {
            if (step > mostSteps) throw Undetermined{};
            execute(code_.u8());
        }
        if (!pieces_.empty()) return std::move(pieces_);
        pieces_.push_back(currentPiece());
        return std::move(pieces_);
    }

    std::uint64_t result() {
        for (int step = 0; !code_.atEnd(); ++step) {
            if (step > mostSteps) throw Undetermined{};
            execute(code_.u8());
        }
        if (!pieces_.empty() || current_.kind != LocationPiece::Kind::Memory) throw Undetermined{};
        return pop();
    }

private:
    void push(std::uint64_t value) {
        if (stack_.size() >= deepestStack) throw Undetermined{};
        stack_.push_back(value);
    }

    std::uint64_t pop() {
        if (stack_.empty()) throw Undetermined{};
        const std::uint64_t value = stack_.back();
        stack_.pop_back();
        return value;
    }

    std::uint64_t general(std::uint64_t number) const {
        if (!context_.registers || number >= context_.registers->general.size()) throw Undetermined{};
        return context_.registers->general[number];
    }

    LocationPiece currentPiece() {
        LocationPiece piece = std::move(current_);
        current_ = {};
        current_.kind = LocationPiece::Kind::Memory;
        if (piece.kind == LocationPiece::Kind::Memory) {
            if (stack_.empty()) {
                piece.kind = LocationPiece::Kind::Lost;  // an empty description: the value does not exist here
            } else {
                piece.place = pop();
            }
        }
        return piece;
    }

    void setRegister(std::uint64_t number) {
        current_.kind = LocationPiece::Kind::Register;
        current_.place = number;
    }

    std::uint64_t loadBytes(std::uint64_t address, std::size_t size) const {
        std::uint64_t value = 0;
        if (!context_.memory || size > 8 || !context_.memory->readAll(address, &value, size)) throw Undetermined{};
        return value;
    }

    template <typename Function>
    void binary(Function&& function) {
        const std::uint64_t second = pop();
        const std::uint64_t first = pop();
        push(function(first, second));
    }

    void jump() {
        const auto distance = static_cast<std::int16_t>(code_.u16());
        const std::int64_t target = static_cast<std::int64_t>(code_.position()) + distance;
        if (target < 0 || static_cast<std::uint64_t>(target) > size_) throw Undetermined{};
        code_.seek(static_cast<std::uint64_t>(target));
    }

    void execute(std::uint8_t operation) {
        using Signed = std::int64_t;
        if (operation >= dw::opLit0 && operation < dw::opLit0 + 32) return push(operation - dw::opLit0);
        if (operation >= dw::opReg0 && operation < dw::opReg0 + 32) return setRegister(operation - dw::opReg0);
        if (operation >= dw::opBreg0 && operation < dw::opBreg0 + 32)
            return push(general(operation - dw::opBreg0) + static_cast<std::uint64_t>(code_.sleb()));
        switch (operation) {
            case dw::opAddr: push(code_.u64() + context_.loadBias); break;
            case dw::opAddrx:
            case dw::opGnuAddrIndex:
                if (!context_.unit) throw Undetermined{};
                push(context_.unit->addressByIndex(code_.uleb()) + context_.loadBias);
                break;
            case dw::opConstx:
            case dw::opGnuConstIndex:
                if (!context_.unit) throw Undetermined{};
                push(context_.unit->addressByIndex(code_.uleb()));
                break;
            case dw::opConst1u: push(code_.u8()); break;
            case dw::opConst1s: push(static_cast<std::uint64_t>(static_cast<std::int8_t>(code_.u8()))); break;
            case dw::opConst2u: push(code_.u16()); break;
            case dw::opConst2s: push(static_cast<std::uint64_t>(static_cast<std::int16_t>(code_.u16()))); break;
            case dw::opConst4u: push(code_.u32()); break;
            case dw::opConst4s: push(static_cast<std::uint64_t>(static_cast<std::int32_t>(code_.u32()))); break;
            case dw::opConst8u:
            case dw::opConst8s: push(code_.u64()); break;
            case dw::opConstu: push(code_.uleb()); break;
            case dw::opConsts: push(static_cast<std::uint64_t>(code_.sleb())); break;
            case dw::opDup: {
                const std::uint64_t value = pop();
                push(value);
                push(value);
                break;
            }
            case dw::opDrop: pop(); break;
            case dw::opOver: pick(1); break;
            case dw::opPick: pick(code_.u8()); break;
            case dw::opSwap: {
                const std::uint64_t first = pop();
                const std::uint64_t second = pop();
                push(first);
                push(second);
                break;
            }
            case dw::opRot: {
                const std::uint64_t first = pop();
                const std::uint64_t second = pop();
                const std::uint64_t third = pop();
                push(first);
                push(third);
                push(second);
                break;
            }
            case dw::opDeref: push(loadBytes(pop(), 8)); break;
            case dw::opDerefSize: {
                const std::size_t size = code_.u8();
                push(loadBytes(pop(), size));
                break;
            }
            case dw::opAbs: {
                const std::uint64_t value = pop();
                push(static_cast<Signed>(value) < 0 ? 0 - value : value);
                break;
            }
            case dw::opNeg: push(0 - pop()); break;
            case dw::opNot: push(~pop()); break;
            case dw::opAnd: binary([](std::uint64_t a, std::uint64_t b) { return a & b; }); break;
            case dw::opOr: binary([](std::uint64_t a, std::uint64_t b) { return a | b; }); break;
            case dw::opXor: binary([](std::uint64_t a, std::uint64_t b) { return a ^ b; }); break;
            case dw::opPlus: binary([](std::uint64_t a, std::uint64_t b) { return a + b; }); break;
            case dw::opMinus: binary([](std::uint64_t a, std::uint64_t b) { return a - b; }); break;
            case dw::opMul: binary([](std::uint64_t a, std::uint64_t b) { return a * b; }); break;
            case dw::opDiv:
                binary([](std::uint64_t a, std::uint64_t b) {
                    if (b == 0) throw Undetermined{};
                    if (b == ~std::uint64_t{0}) return 0 - a;
                    return static_cast<std::uint64_t>(static_cast<Signed>(a) / static_cast<Signed>(b));
                });
                break;
            case dw::opMod:
                binary([](std::uint64_t a, std::uint64_t b) {
                    if (b == 0) throw Undetermined{};
                    return a % b;
                });
                break;
            case dw::opPlusUconst: {
                const std::uint64_t amount = code_.uleb();
                push(pop() + amount);
                break;
            }
            case dw::opShl: binary([](std::uint64_t a, std::uint64_t b) { return b < 64 ? a << b : 0; }); break;
            case dw::opShr: binary([](std::uint64_t a, std::uint64_t b) { return b < 64 ? a >> b : 0; }); break;
            case dw::opShra:
                binary([](std::uint64_t a, std::uint64_t b) {
                    return static_cast<std::uint64_t>(static_cast<Signed>(a) >> (b < 64 ? b : 63));
                });
                break;
            case dw::opEq: binary([](std::uint64_t a, std::uint64_t b) { return std::uint64_t{a == b}; }); break;
            case dw::opNe: binary([](std::uint64_t a, std::uint64_t b) { return std::uint64_t{a != b}; }); break;
            case dw::opGe: compare([](Signed a, Signed b) { return a >= b; }); break;
            case dw::opGt: compare([](Signed a, Signed b) { return a > b; }); break;
            case dw::opLe: compare([](Signed a, Signed b) { return a <= b; }); break;
            case dw::opLt: compare([](Signed a, Signed b) { return a < b; }); break;
            case dw::opSkip: jump(); break;
            case dw::opBra:
                if (pop() != 0) {
                    jump();
                } else {
                    code_.skip(2);
                }
                break;
            case dw::opNop: break;
            case dw::opRegx: setRegister(code_.uleb()); break;
            case dw::opBregx: {
                const std::uint64_t base = general(code_.uleb());
                push(base + static_cast<std::uint64_t>(code_.sleb()));
                break;
            }
            case dw::opFbreg:
                if (!context_.frameBase) throw Undetermined{};
                push(*context_.frameBase + static_cast<std::uint64_t>(code_.sleb()));
                break;
            case dw::opCallFrameCfa:
                if (!context_.frameAddress) throw Undetermined{};
                push(*context_.frameAddress);
                break;
            case dw::opStackValue: {
                const std::uint64_t value = pop();
                current_.kind = LocationPiece::Kind::Bytes;
                current_.bytes.resize(sizeof value);
                std::memcpy(current_.bytes.data(), &value, sizeof value);
                break;
            }
            case dw::opImplicitValue: {
                const ByteView bytes = code_.bytes(code_.uleb());
                current_.kind = LocationPiece::Kind::Bytes;
                current_.bytes.assign(bytes.data, bytes.data + bytes.size);
                break;
            }
            case dw::opPiece: {
                const std::uint64_t size = code_.uleb();
                if (pieces_.size() > 64 || size == 0 || size > 4096) throw Undetermined{};
                LocationPiece piece = currentPiece();
                piece.size = size;
                pieces_.push_back(std::move(piece));
                break;
            }
            case dw::opEntryValue:
            case dw::opGnuEntryValue: {
                // The value a register had when the function was entered. Expressions are only evaluated at that moment.
                const ByteView inner = code_.bytes(code_.uleb());
                if (nesting_ > 2) throw Undetermined{};
                Machine machine(inner, context_, std::nullopt, nesting_ + 1);
                const auto where = machine.run();
                if (where.size() != 1) throw Undetermined{};
                if (where[0].kind == LocationPiece::Kind::Register) {
                    push(general(where[0].place));
                } else if (where[0].kind == LocationPiece::Kind::Memory) {
                    push(loadBytes(where[0].place, 8));
                } else {
                    throw Undetermined{};
                }
                break;
            }
            default: throw Undetermined{};
        }
    }

    void pick(std::size_t depth) {
        if (depth >= stack_.size()) throw Undetermined{};
        push(stack_[stack_.size() - 1 - depth]);
    }

    template <typename Function>
    void compare(Function&& function) {
        binary([&](std::uint64_t a, std::uint64_t b) {
            return std::uint64_t{function(static_cast<Signed64>(a), static_cast<Signed64>(b))};
        });
    }

    using Signed64 = std::int64_t;

    Cursor code_;
    std::uint64_t size_;
    const ExpressionContext& context_;
    int nesting_;
    std::vector<std::uint64_t> stack_;
    std::vector<LocationPiece> pieces_;
    LocationPiece current_{LocationPiece::Kind::Memory, 0, {}, 0};
};

}  // namespace

std::optional<std::vector<LocationPiece>> evaluateLocation(ByteView expression, const ExpressionContext& context,
                                                           std::optional<std::uint64_t> start) {
    try {
        return Machine(expression, context, start, 0).run();
    } catch (const Undetermined&) {
        return std::nullopt;
    } catch (const FormatError&) {
        return std::nullopt;
    }
}

std::optional<std::uint64_t> evaluateNumber(ByteView expression, const ExpressionContext& context,
                                            std::optional<std::uint64_t> start) {
    try {
        return Machine(expression, context, start, 0).result();
    } catch (const Undetermined&) {
        return std::nullopt;
    } catch (const FormatError&) {
        return std::nullopt;
    }
}

}  // namespace calltrace
