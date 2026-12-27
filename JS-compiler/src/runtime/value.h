#pragma once

#include <cstdint>
#include <cstring>

namespace jsteps {

struct Cell;
struct String;
struct Object;

// One JavaScript value in 64 bits. Numbers are stored as they are; everything
// else uses bit patterns that no calculation produces as "not a number".
class Value {
public:
    Value() : bits_(kUndefined) {}

    static Value undefined() { return Value(kUndefined); }
    static Value null() { return Value(kNull); }
    static Value boolean(bool value) { return Value(value ? kTrue : kFalse); }
    // `value` must be a number or one of the NaNs that arithmetic produces.
    static Value number(double value) {
        Value result;
        std::memcpy(&result.bits_, &value, sizeof value);
        return result;
    }
    // Marks a missing array element and a variable before its declaration. No
    // script gets to see it.
    static Value hole() { return Value(kHole); }
    static Value of(const String* text) { return Value(kStringTag | addressOf(text)); }
    static Value of(const Object* object) { return Value(kObjectTag | addressOf(object)); }
    // Something of the engine itself: a scope, an iterator or a caught exception.
    static Value internal(const Cell* cell) { return Value(kInternalTag | addressOf(cell)); }

    bool isNumber() const { return bits_ < kSpecialTag; }
    bool isUndefined() const { return bits_ == kUndefined; }
    bool isNull() const { return bits_ == kNull; }
    bool isNullish() const { return bits_ == kUndefined || bits_ == kNull; }
    bool isBoolean() const { return bits_ == kTrue || bits_ == kFalse; }
    bool isTrue() const { return bits_ == kTrue; }
    bool isHole() const { return bits_ == kHole; }
    bool isString() const { return (bits_ & kTagMask) == kStringTag; }
    bool isObject() const { return (bits_ & kTagMask) == kObjectTag; }
    bool isInternal() const { return (bits_ & kTagMask) == kInternalTag; }
    bool isCell() const { return bits_ >= kStringTag; }

    double number() const {
        double value;
        std::memcpy(&value, &bits_, sizeof value);
        return value;
    }
    String* string() const { return reinterpret_cast<String*>(address()); }
    Object* object() const { return reinterpret_cast<Object*>(address()); }
    Cell* cell() const { return reinterpret_cast<Cell*>(address()); }

    // The same bits: identity of objects, but not equality of numbers or strings.
    bool same(Value other) const { return bits_ == other.bits_; }
    std::uint64_t bits() const { return bits_; }

private:
    explicit Value(std::uint64_t bits) : bits_(bits) {}
    static std::uint64_t addressOf(const void* pointer) {
        return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(pointer));
    }
    std::uintptr_t address() const { return static_cast<std::uintptr_t>(bits_ & ~kTagMask); }

    static constexpr std::uint64_t kTagMask = 0xFFFF000000000000;
    static constexpr std::uint64_t kSpecialTag = 0xFFF9000000000000;
    static constexpr std::uint64_t kStringTag = 0xFFFA000000000000;
    static constexpr std::uint64_t kObjectTag = 0xFFFB000000000000;
    static constexpr std::uint64_t kInternalTag = 0xFFFC000000000000;
    static constexpr std::uint64_t kUndefined = kSpecialTag;
    static constexpr std::uint64_t kNull = kSpecialTag + 1;
    static constexpr std::uint64_t kFalse = kSpecialTag + 2;
    static constexpr std::uint64_t kTrue = kSpecialTag + 3;
    static constexpr std::uint64_t kHole = kSpecialTag + 4;

    std::uint64_t bits_;
};

}  // namespace jsteps
