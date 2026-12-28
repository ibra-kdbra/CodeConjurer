// Reads values out of the memory of the observed program, guided by their types.
#pragma once

#include "values/memory.h"
#include "values/type.h"
#include "values/value.h"

#include <cstdint>
#include <functional>
#include <string>

namespace calltrace {

struct ValueLimits {
    std::size_t elements = 8;
    std::size_t characters = 80;
    int nesting = 2;
};

class ValueReader {
public:
    // Name of the function at an address, empty if unknown.
    using SymbolLookup = std::function<std::string(std::uint64_t)>;

    explicit ValueReader(ValueLimits limits, SymbolLookup symbols = {});

    Value read(TypePtr type, const Place& place);
    // For a pointer to the first of `count` elements. `exact` shows all of them even if the limit is lower.
    Value readSequence(TypePtr pointerType, const Place& place, std::uint64_t count, bool exact);

private:
    Value visit(TypePtr type, const Place& place, int level, int depth);
    Value scalar(const Type& type, unsigned __int128 raw, unsigned bits) const;
    Value floating(const Type& type, const Place& place) const;
    Value pointer(const Type& type, const Place& place, int level, int depth);
    Value follow(TypePtr target, std::uint64_t address, const Memory& memory, int level, int depth);
    Value memberPointer(const Type& type, const Place& place) const;
    Value record(const Type& type, const Place& place, int level, int depth);
    Value array(const Type& type, const Place& place, int level, int depth);
    Value elements(TypePtr type, const Place& place, std::uint64_t count, std::uint64_t limit, int level, int depth);
    // Text that ends with a zero character, or after `length` characters if that is given.
    Value text(const Type& character, const Place& place, std::optional<std::uint64_t> length, bool stopAtZero,
               std::size_t limit) const;
    std::optional<Value> standardContainer(const Type& type, const Place& place, int level, int depth);
    std::string symbolAt(std::uint64_t address) const { return symbols_ ? symbols_(address) : std::string(); }

    ValueLimits limits_;
    SymbolLookup symbols_;
    std::uint64_t budget_ = 0;
};

// The shortest decimal number that gives the same value again.
std::string shortest(double value);
std::string shortest(float value);
std::string shortest(long double value);

}  // namespace calltrace
