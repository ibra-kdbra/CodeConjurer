// Complete names of entries: `shop::Stack<int>::push`, `main::{lambda}`.
#pragma once

#include "dwarf/debug_file.h"

#include <string>
#include <unordered_map>

namespace calltrace {

struct DieKey {
    const Unit* unit = nullptr;
    std::uint64_t offset = 0;
    bool operator==(const DieKey& other) const { return unit == other.unit && offset == other.offset; }
};

struct DieKeyHash {
    std::size_t operator()(const DieKey& key) const {
        return std::hash<const void*>{}(key.unit) ^ static_cast<std::size_t>(key.offset * 0x9e3779b97f4a7c15u);
    }
};

inline DieKey keyOf(const Die& die) { return {die.unit(), die.offset()}; }

// The entry at the end of the chain of DW_AT_abstract_origin and DW_AT_specification: the first declaration.
Die firstDeclaration(const Die& die);

class NameBuilder {
public:
    // Name of the entry itself, for example `push`, `{lambda}` or `(anonymous namespace)`.
    std::string ownName(const Die& die) const;
    // Name with everything around it. The entry must be a first declaration.
    std::string completeName(const Die& die);
    // Text that has to stand before the name of something declared next to `die`: empty or ending with "::".
    std::string prefix(const Die& die) { return prefix(die, 0); }
    // The class, namespace or function around the entry. Blocks are skipped.
    static std::optional<Die> namingScope(const Die& die);
    static bool isLambda(const Die& die);

private:
    std::string prefix(const Die& die, int depth);
    std::unordered_map<DieKey, std::string, DieKeyHash> prefixes_;  // by enclosing scope
    std::uint64_t prefixBytes_ = 0;
};

}  // namespace calltrace
