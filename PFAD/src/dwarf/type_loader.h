// Turns debug information entries into types.
#pragma once

#include "dwarf/names.h"
#include "values/type.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace calltrace {

class TypeLoader {
public:
    TypeLoader(DebugInformation& information, NameBuilder& names) : information_(information), names_(names) {}
    TypeLoader(const TypeLoader&) = delete;
    TypeLoader& operator=(const TypeLoader&) = delete;

    // The type of an entry (its DW_AT_type, also inherited); nullptr stands for void.
    TypePtr typeOf(const Die& die);
    TypePtr load(const Die& die);

private:
    Type& create();
    TypePtr loadBase(const Die& die);
    TypePtr loadRecord(const Die& die);
    TypePtr loadEnumeration(const Die& die);
    TypePtr loadArray(const Die& die);
    void loadMembers(const Die& die, TypeDetails& details);
    void loadMember(const Die& die, TypeDetails& details);
    Passing passingFromMembers(const Die& die, const Type& type);
    std::optional<Die> findDefinition(const Die& declaration, const std::string& name);
    // Errors in one type must not end the report: they make the type opaque.
    template <typename Function>
    std::function<void(TypeDetails&)> guarded(Function function);

    DebugInformation& information_;
    NameBuilder& names_;
    std::unordered_map<DieKey, TypePtr, DieKeyHash> known_;
    std::vector<std::unique_ptr<Type>> types_;
    std::optional<std::unordered_multimap<std::string, Die>> definitions_;
};

}  // namespace calltrace
