#include "values/type.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace calltrace {

namespace {

constexpr int longestChain = 64;
constexpr std::size_t mostParameters = 64;
// Damaged debug information can describe a type that contains itself several times. This ends the recursion.
constexpr int mostParts = 2000;

const Type& opaqueType() {
    static const Type type;
    return type;
}

bool isQualifier(TypeKind kind) {
    return kind == TypeKind::Const || kind == TypeKind::Volatile || kind == TypeKind::Restrict ||
           kind == TypeKind::Atomic;
}

const char* qualifierName(TypeKind kind) {
    switch (kind) {
        case TypeKind::Const: return "const";
        case TypeKind::Volatile: return "volatile";
        case TypeKind::Atomic: return "_Atomic";
        default: return "__restrict";
    }
}

// The text before and after the declared name.
struct Spelling {
    std::string left;
    std::string right;
};

// Whether what follows stands directly behind the `*` of something like `int (*`.
bool endsInBrackets(const Spelling& text) {
    const char last = text.left.empty() ? '\0' : text.left.back();
    return (last == '*' || last == '&') && std::count(text.left.begin(), text.left.end(), '(') >
                                               std::count(text.left.begin(), text.left.end(), ')');
}

Spelling spell(TypePtr type, int depth, int& budget) {
    if (!type) return {"void", ""};
    if (depth > longestChain || --budget < 0) return {"...", ""};
    const auto target = [&] { return spell(type->details().target, depth + 1, budget); };
    // `*`, `&` and `&&` bind weaker than `[]` and `()`.
    const auto pointerLike = [&](const std::string& symbol) {
        TypePtr behind = type->details().target;
        for (int i = 0; behind && isQualifier(behind->kind) && i < longestChain; ++i) behind = behind->details().target;
        Spelling text = target();
        const bool brackets = behind && (behind->kind == TypeKind::Array || behind->kind == TypeKind::Function);
        if (brackets) {
            text.left += (endsInBrackets(text) ? "(" : " (") + symbol;
            text.right = ")" + text.right;
        } else {
            if (std::isalnum(static_cast<unsigned char>(symbol.front()))) text.left += ' ';
            text.left += symbol;
        }
        return text;
    };
    switch (type->kind) {
        case TypeKind::Pointer: return pointerLike("*");
        case TypeKind::Reference: return pointerLike("&");
        case TypeKind::RvalueReference: return pointerLike("&&");
        case TypeKind::MemberPointer: {
            const TypePtr container = type->details().container;
            return pointerLike((container ? container->name : std::string("?")) + "::*");
        }
        case TypeKind::Const:
        case TypeKind::Volatile:
        case TypeKind::Restrict:
        case TypeKind::Atomic: {
            // All qualifiers of one level, in the usual order.
            std::array<bool, 4> present{};
            constexpr std::array<TypeKind, 4> order{TypeKind::Const, TypeKind::Volatile, TypeKind::Atomic,
                                                    TypeKind::Restrict};
            TypePtr inner = type;
            for (int i = 0; inner && isQualifier(inner->kind) && i < longestChain; ++i) {
                present[static_cast<std::size_t>(std::find(order.begin(), order.end(), inner->kind) - order.begin())] =
                    true;
                inner = inner->details().target;
            }
            if (inner && isQualifier(inner->kind)) return {"...", ""};
            std::string words;
            for (std::size_t i = 0; i < order.size(); ++i)
                if (present[i]) words += (words.empty() ? "" : " ") + std::string(qualifierName(order[i]));
            Spelling text = spell(inner, depth + 1, budget);
            const bool behind = inner && (inner->kind == TypeKind::Pointer || inner->kind == TypeKind::MemberPointer ||
                                          isReference(*inner));
            text.left = behind ? text.left + " " + words : words + " " + text.left;
            return text;
        }
        case TypeKind::Array: {
            Spelling text = target();
            const auto count = type->details().count;
            if (type->isVector && !type->name.empty()) return {type->name, ""};
            text.right = "[" + (count ? std::to_string(*count) : std::string()) + "]" + text.right;
            return text;
        }
        case TypeKind::Function: {
            Spelling text = target();
            std::string list;
            const TypeDetails& details = type->details();
            for (std::size_t i = 0; i < details.parameters.size(); ++i) {
                if (!list.empty()) list += ", ";
                if (i == mostParameters) {
                    list += "...";
                    break;
                }
                const Spelling parameter = spell(details.parameters[i], depth + 1, budget);
                list += parameter.left + parameter.right;
            }
            if (details.variadic) list += list.empty() ? "..." : ", ...";
            text.right = "(" + list + ")" + text.right;
            return text;
        }
        case TypeKind::NullPointer: return {type->name.empty() ? "std::nullptr_t" : type->name, ""};
        default: break;
    }
    if (!type->name.empty()) return {(type->keyword.empty() ? "" : type->keyword + " ") + type->name, ""};
    switch (type->kind) {
        case TypeKind::Structure: return {"(anonymous struct)", ""};
        case TypeKind::Union: return {"(anonymous union)", ""};
        case TypeKind::Enumeration: return {"(anonymous enum)", ""};
        default: return {"(unknown type)", ""};
    }
}

std::uint64_t alignmentOf(TypePtr type, int depth, int& budget) {
    if (!type || depth > 16 || --budget < 0) return 1;
    if (type->alignment && *type->alignment > 0) return *type->alignment;
    switch (type->kind) {
        case TypeKind::Const:
        case TypeKind::Volatile:
        case TypeKind::Restrict:
        case TypeKind::Atomic:
        case TypeKind::Alias: return alignmentOf(type->details().target, depth + 1, budget);
        case TypeKind::Array:
            if (type->isVector) return std::max<std::uint64_t>(sizeOf(type).value_or(1), 1);
            return alignmentOf(type->details().target, depth + 1, budget);
        case TypeKind::Structure:
        case TypeKind::Union: {
            std::uint64_t largest = 1;
            for (const Member& member : type->details().members) {
                const std::uint64_t own = alignmentOf(member.type, depth + 1, budget);
                if (member.bitSize == 0 && member.offset % own != 0) return 1;  // packed
                largest = std::max(largest, own);
            }
            return type->size.value_or(0) % largest == 0 ? largest : 1;
        }
        case TypeKind::ComplexFloat: return std::max<std::uint64_t>(type->size.value_or(2) / 2, 1);
        case TypeKind::MemberPointer: return 8;
        default: return std::clamp<std::uint64_t>(type->size.value_or(1), 1, 16);
    }
}

}  // namespace

TypePtr plain(TypePtr type) {
    for (int i = 0; i < longestChain; ++i) {
        if (!type) return nullptr;
        if (!isQualifier(type->kind) && type->kind != TypeKind::Alias) return type;
        type = type->details().target;
    }
    return &opaqueType();
}

std::optional<std::uint64_t> sizeOf(TypePtr type) {
    std::uint64_t factor = 1;
    for (int i = 0; i < longestChain; ++i) {
        type = plain(type);
        if (!type) return std::nullopt;
        std::uint64_t size = 0;
        if (type->size) {
            size = *type->size;
        } else {
            switch (type->kind) {
                case TypeKind::Pointer:
                case TypeKind::Reference:
                case TypeKind::RvalueReference:
                case TypeKind::NullPointer: size = 8; break;
                case TypeKind::MemberPointer: {
                    const TypePtr target = plain(type->details().target);
                    size = target && target->kind == TypeKind::Function ? 16 : 8;
                    break;
                }
                case TypeKind::Array: {
                    const auto count = type->details().count;
                    if (!count) return std::nullopt;
                    if (__builtin_mul_overflow(factor, *count, &factor)) return std::nullopt;
                    type = type->details().target;
                    continue;
                }
                default: return std::nullopt;
            }
        }
        std::uint64_t total = 0;
        if (__builtin_mul_overflow(factor, size, &total)) return std::nullopt;
        return total;
    }
    return std::nullopt;
}

std::uint64_t alignmentOf(TypePtr type) {
    int budget = mostParts;
    return alignmentOf(type, 0, budget);
}

bool isCharacter(TypePtr type) {
    type = plain(type);
    return type && type->kind == TypeKind::Character;
}

std::string declaration(TypePtr type, std::string_view name) {
    int budget = mostParts;
    Spelling text = spell(type, 0, budget);
    text.left = withShortNames(std::move(text.left));
    text.right = withShortNames(std::move(text.right));
    if (name.empty()) return text.left + text.right;
    return text.left + (endsInBrackets(text) ? "" : " ") + std::string(name) + text.right;
}

std::string withShortNames(std::string text) {
    static constexpr std::pair<std::string_view, std::string_view> names[] = {
        {"std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char>>", "std::string"},
        {"std::__cxx11::basic_string<char>", "std::string"},
        {"std::basic_string_view<char, std::char_traits<char>>", "std::string_view"},
        {"std::basic_string_view<char>", "std::string_view"},
    };
    if (text.find("std::") == std::string::npos) return text;
    for (const auto& [from, to] : names)
        for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size())
            text.replace(at, from.size(), to);
    return text;
}

std::string normalizedTypeName(std::string_view name) {
    static constexpr std::pair<std::string_view, std::string_view> spellings[] = {
        {"long long unsigned int", "unsigned long long"},
        {"long long int", "long long"},
        {"long unsigned int", "unsigned long"},
        {"long int", "long"},
        {"short unsigned int", "unsigned short"},
        {"short int", "short"},
        {"__int128 unsigned", "unsigned __int128"},
    };
    const auto isWord = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$'; };
    std::string out;
    out.reserve(name.size());
    std::size_t i = 0;
    while (i < name.size()) {
        const bool atStart = i == 0 || !isWord(name[i - 1]);
        if (atStart && (name[i] == 'l' || name[i] == 's' || name[i] == '_')) {
            bool replaced = false;
            for (const auto& [from, to] : spellings) {
                if (name.substr(i, from.size()) != from) continue;
                if (i + from.size() < name.size() && isWord(name[i + from.size()])) continue;
                // "unsigned long int" is already in the wanted order.
                if (out.size() >= 9 && out.compare(out.size() - 9, 9, "unsigned ") == 0) continue;
                out += to;
                i += from.size();
                replaced = true;
                break;
            }
            if (replaced) continue;
        }
        if (name[i] == ' ' && i + 1 < name.size() && name[i + 1] == '>' && !out.empty() && out.back() == '>') {
            ++i;  // "> >" was only necessary before C++11
            continue;
        }
        if (name[i] == ' ' && i + 1 < name.size() && (name[i + 1] == '*' || name[i + 1] == '&')) {
            ++i;  // Clang writes "const char *", GCC "const char*"
            continue;
        }
        out += name[i++];
    }
    return out;
}

}  // namespace calltrace
