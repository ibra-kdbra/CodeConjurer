#include "dwarf/names.h"

#include "values/type.h"

namespace calltrace {

namespace {

constexpr int deepestNesting = 64;
constexpr std::size_t longestName = 16384;
// Many small entries can share one long name of what is around them.
constexpr std::uint64_t mostPrefixBytes = std::uint64_t{200} << 20;

bool isClass(std::uint16_t tag) {
    return tag == dw::tagClassType || tag == dw::tagStructureType || tag == dw::tagUnionType ||
           tag == dw::tagInterfaceType;
}

}  // namespace

Die firstDeclaration(const Die& die) {
    Die current = die;
    for (int step = 0; step < 8; ++step) {
        auto next = current.find(dw::atAbstractOrigin);
        if (!next) next = current.find(dw::atSpecification);
        // The place of a type that is described in a unit of its own.
        if (!next && current.name().empty()) next = current.find(dw::atSignature);
        if (!next) break;
        const auto target = next->reference();
        if (!target) break;
        current = *target;
    }
    return current;
}

bool NameBuilder::isLambda(const Die& die) {
    if (!isClass(die.tag())) return false;
    const std::string_view name = die.name();
    if (name.substr(0, 7) == "<lambda") return true;
    if (!name.empty()) return false;
    bool found = false;
    die.unit()->forEachChild(die, [&](const Die& child) {
        if (child.tag() == dw::tagSubprogram) found = child.name().substr(0, 10) == "operator()";
        return !found;
    });
    return found;
}

std::string NameBuilder::ownName(const Die& die) const {
    if (isLambda(die)) return "{lambda}";
    const std::string_view name = die.name();
    if (!name.empty() && name.substr(0, 8) != "<unnamed") {
        die.unit()->file->owner().charge(name.size() / 8);
        std::string text = normalizedTypeName(name.substr(0, longestName));
        if (name.size() > longestName) text += "...";
        return text;
    }
    switch (die.tag()) {
        case dw::tagNamespace: return "(anonymous namespace)";
        case dw::tagUnionType: return "(anonymous union)";
        case dw::tagEnumerationType: return "(anonymous enum)";
        case dw::tagClassType:
        case dw::tagStructureType:
        case dw::tagInterfaceType: return "(anonymous struct)";
        default: return {};
    }
}

std::optional<Die> NameBuilder::namingScope(const Die& die) {
    std::optional<Die> scope = die.unit()->enclosingScope(die);
    for (int step = 0; scope && step < 1000; ++step) {
        const std::uint16_t tag = scope->tag();
        if (tag != dw::tagLexicalBlock && tag != dw::tagInlinedSubroutine) return scope;
        scope = die.unit()->enclosingScope(*scope);
    }
    return std::nullopt;
}

std::string NameBuilder::prefix(const Die& die, int depth) {
    if (depth > deepestNesting) return {};
    const auto scope = namingScope(die);
    if (!scope) return {};
    const auto known = prefixes_.find(keyOf(*scope));
    if (known != prefixes_.end()) return known->second;
    const Die naming = firstDeclaration(*scope);
    std::string text = prefix(naming, depth + 1) + ownName(naming);
    if (text.size() > longestName) text = text.substr(0, longestName) + "...";
    text += "::";
    prefixBytes_ += text.size();
    if (prefixBytes_ > mostPrefixBytes) throw FormatError("the names are too long");
    prefixes_.emplace(keyOf(*scope), text);
    return text;
}

std::string NameBuilder::completeName(const Die& described) {
    const Die die = firstDeclaration(described);
    const std::string own = ownName(die);
    if (die.tag() == dw::tagSubprogram && own.substr(0, 10) == "operator()") {
        const auto scope = namingScope(die);
        if (scope && isLambda(*scope)) {
            std::string text = prefix(die);
            text.resize(text.size() - 2);  // "main::{lambda}" says enough
            return text + own.substr(10);
        }
    }
    return prefix(die) + own;
}

}  // namespace calltrace
