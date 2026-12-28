// The types of C and C++ as the tracer sees them, independent of the format of the debug information.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace calltrace {

struct Type;
// nullptr stands for void.
using TypePtr = const Type*;

enum class TypeKind {
    Integer,
    Character,
    Boolean,
    Float,
    ComplexFloat,
    Enumeration,
    Pointer,
    Reference,
    RvalueReference,
    MemberPointer,
    Array,
    Structure,
    Union,
    Function,
    NullPointer,
    Opaque,  // no usable description in the debug information
    Const,
    Volatile,
    Restrict,
    Atomic,
    Alias,  // typedef, using
};

enum class Passing { Unknown, ByValue, ByReference };

struct Member {
    std::string name;
    TypePtr type = nullptr;
    std::uint64_t offset = 0;  // in bytes from the start of the object
    std::uint32_t bitSize = 0;  // 0: not a bit field
    std::uint64_t bitOffset = 0;  // of a bit field, in bits from the start of the object
    bool isBase = false;
    // Bytes of a DWARF expression that computes the address of a virtual base class from that of the object.
    std::vector<std::uint8_t> virtualBase;
};

struct Enumerator {
    std::string name;
    std::uint64_t value = 0;
};

// The part of a type that refers to other types. It is loaded when it is needed for the first time.
struct TypeDetails {
    TypePtr target = nullptr;     // of pointers, arrays, aliases, qualifiers; the result of a function
    TypePtr container = nullptr;  // class of a member pointer
    std::optional<std::uint64_t> count;  // of array elements
    std::vector<Member> members;
    std::vector<Enumerator> enumerators;
    std::vector<TypePtr> parameters;         // of a function type
    std::vector<TypePtr> templateArguments;  // only the types among them
    bool variadic = false;
};

struct Type {
    TypeKind kind = TypeKind::Opaque;
    std::string name;     // with namespaces and classes; empty if it has none
    std::string keyword;  // "struct", "union", "enum": part of the type in C
    std::string scope;    // of an enumeration without `class`: prefix of its enumerators
    std::optional<std::uint64_t> size;
    std::optional<std::uint64_t> alignment;  // if it was given explicitly
    bool isSigned = false;
    bool isVector = false;     // array that is a SIMD vector
    bool isScoped = false;     // enum class
    bool isIncomplete = false; // declared only
    Passing passing = Passing::Unknown;

    const TypeDetails& details() const {
        if (loader) {
            // The loader is removed first, so that a type that contains itself ends here.
            const auto load = std::move(loader);
            loader = nullptr;
            load(loaded);
        }
        return loaded;
    }

    mutable std::function<void(TypeDetails&)> loader;
    mutable TypeDetails loaded;
};

// Removes const, volatile, typedef and the like. Endless chains in damaged files give an opaque type.
TypePtr plain(TypePtr type);
std::optional<std::uint64_t> sizeOf(TypePtr type);
// Natural alignment, needed for arguments on the stack.
std::uint64_t alignmentOf(TypePtr type);

inline bool isReference(const Type& type) {
    return type.kind == TypeKind::Reference || type.kind == TypeKind::RvalueReference;
}
inline bool isRecord(const Type& type) { return type.kind == TypeKind::Structure || type.kind == TypeKind::Union; }
bool isCharacter(TypePtr type);

// Declaration as in the source: `char (*names)[8]`. Without a name only the type.
std::string declaration(TypePtr type, std::string_view name = {});

// One spelling for what the compilers write differently: "long unsigned int" becomes "unsigned long", "> >" ">>".
std::string normalizedTypeName(std::string_view name);

// The long names behind std::string and std::string_view are replaced by these. Only for names that are shown.
std::string withShortNames(std::string text);

}  // namespace calltrace
