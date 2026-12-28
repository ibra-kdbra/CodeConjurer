#include "values/calling_convention.h"

#include "values/registers.h"

#include <algorithm>
#include <array>

namespace calltrace {

namespace {

// The classes of the ABI document for each part of 8 bytes.
enum class Class { None, Integer, Sse, SseUp, X87, X87Up, ComplexX87, Memory };

constexpr std::size_t mostParts = 8;
constexpr std::uint64_t largestClassified = mostParts * 8;
using Classes = std::array<Class, mostParts>;

Class merged(Class a, Class b) {
    if (a == b) return a;
    if (a == Class::None) return b;
    if (b == Class::None) return a;
    if (a == Class::Memory || b == Class::Memory) return Class::Memory;
    if (a == Class::Integer || b == Class::Integer) return Class::Integer;
    const auto isX87 = [](Class c) { return c == Class::X87 || c == Class::X87Up || c == Class::ComplexX87; };
    if (isX87(a) || isX87(b)) return Class::Memory;
    return Class::Sse;
}

class Classifier {
public:
    // False if the value belongs in memory.
    bool classify(TypePtr type) {
        const auto size = sizeOf(type);
        if (!size || *size > largestClassified) return false;
        if (!add(type, 0, 0)) return false;
        const std::size_t parts = static_cast<std::size_t>((*size + 7) / 8);
        for (std::size_t i = 0; i < parts; ++i) {
            if (classes[i] == Class::Memory) return false;
            if (classes[i] == Class::X87Up && (i == 0 || classes[i - 1] != Class::X87)) return false;
        }
        if (parts > 2) {
            // Only one long vector stays in a register.
            if (classes[0] != Class::Sse) return false;
            for (std::size_t i = 1; i < parts; ++i)
                if (classes[i] != Class::SseUp) return false;
        }
        for (std::size_t i = 0; i < parts; ++i)
            if (classes[i] == Class::SseUp && (i == 0 || (classes[i - 1] != Class::Sse && classes[i - 1] != Class::SseUp)))
                classes[i] = Class::Sse;
        return true;
    }

    Classes classes{};

private:
    void put(std::uint64_t offset, Class value) {
        const std::size_t index = static_cast<std::size_t>(offset / 8);
        if (index < mostParts) classes[index] = merged(classes[index], value);
    }

    bool add(TypePtr type, std::uint64_t offset, int depth) {
        type = plain(type);
        if (!type || depth > 16 || ++steps_ > 2000) return false;
        const auto size = sizeOf(type);
        if (!size || offset > largestClassified || *size > largestClassified - offset) return false;
        const auto aligned = [&](std::uint64_t alignment) { return offset % alignment == 0; };
        switch (type->kind) {
            case TypeKind::Integer:
            case TypeKind::Character:
            case TypeKind::Boolean:
            case TypeKind::Enumeration:
            case TypeKind::Pointer:
            case TypeKind::Reference:
            case TypeKind::RvalueReference:
            case TypeKind::NullPointer:
            case TypeKind::MemberPointer: {
                const bool pair = type->kind == TypeKind::MemberPointer;
                if (*size == 0 || !aligned(pair ? 8 : std::min<std::uint64_t>(*size, 16))) return *size == 0;
                for (std::uint64_t i = 0; i < *size; i += 8) put(offset + i, Class::Integer);
                return true;
            }
            case TypeKind::Float: return addFloat(*type, *size, offset);
            case TypeKind::ComplexFloat: {
                const std::uint64_t half = *size / 2;
                if (half == 16 && type->name.find("loat128") == std::string::npos) {
                    if (!aligned(16)) return false;
                    for (std::uint64_t i = 0; i < 32; i += 8) put(offset + i, Class::ComplexX87);
                    return true;
                }
                return addFloat(*type, half, offset) && addFloat(*type, half, offset + half);
            }
            case TypeKind::Opaque:
                // Decimal floating point numbers are not decoded but take a register like others.
                if (type->name.find("ecimal") == std::string::npos) return false;
                return addFloat(*type, *size, offset);
            case TypeKind::Array: {
                if (type->isVector) {
                    if (*size < 8 && *size > 0) {
                        put(offset, Class::Sse);
                        return true;
                    }
                    for (std::uint64_t i = 0; i < *size; i += 8) put(offset + i, i == 0 ? Class::Sse : Class::SseUp);
                    return true;
                }
                const TypePtr element = type->details().target;
                const auto step = sizeOf(element);
                const std::uint64_t count = type->details().count.value_or(0);
                if (!step) return false;
                if (*step == 0) return true;
                for (std::uint64_t i = 0; i < count; ++i)
                    if (!add(element, offset + i * *step, depth + 1)) return false;
                return true;
            }
            case TypeKind::Structure:
            case TypeKind::Union: {
                if (type->passing == Passing::ByReference && depth > 0) return false;
                if (type->isIncomplete) return false;
                for (const Member& member : type->details().members) {
                    if (!member.virtualBase.empty()) return false;
                    if (member.bitSize > 0) {
                        const std::uint64_t first = offset * 8 + member.bitOffset;
                        if (first / 8 >= largestClassified) return false;
                        for (std::uint64_t bit = first / 64; bit <= (first + member.bitSize - 1) / 64; ++bit)
                            put(bit * 8, Class::Integer);
                        continue;
                    }
                    // An array without elements at the end of a structure takes no space.
                    const TypePtr actual = plain(member.type);
                    if (actual && actual->kind == TypeKind::Array && !actual->details().count) continue;
                    if (!add(member.type, offset + member.offset, depth + 1)) return false;
                }
                return true;
            }
            default: return false;
        }
    }

    bool addFloat(const Type& type, std::uint64_t size, std::uint64_t offset) {
        if (size == 0 || offset % std::min<std::uint64_t>(size, 16) != 0) return false;
        const bool isLongDouble = size == 16 && type.kind != TypeKind::Opaque &&
                                  type.name.find("loat128") == std::string::npos;
        if (isLongDouble) {
            put(offset, Class::X87);
            put(offset + 8, Class::X87Up);
            return true;
        }
        put(offset, Class::Sse);
        if (size == 16) put(offset + 8, Class::SseUp);
        return true;
    }

    int steps_ = 0;
};

bool isPassedByAddress(TypePtr type) {
    type = plain(type);
    if (!type || !isRecord(*type)) return false;
    // A class without description: those whose description is left out are not trivial to copy.
    return type->passing == Passing::ByReference || type->isIncomplete;
}

// Not as a member of a class and not a _BitInt.
bool isPlainInt128(TypePtr type) {
    type = plain(type);
    return type && (type->kind == TypeKind::Integer || type->kind == TypeKind::Enumeration) && type->size == 16 &&
           type->name.find("_BitInt") == std::string::npos;
}

constexpr std::array<unsigned, 6> integerArguments{Registers::rdi, Registers::rsi, Registers::rdx,
                                                   Registers::rcx, Registers::r8,  Registers::r9};
constexpr std::array<unsigned, 2> integerResults{Registers::rax, Registers::rdx};

// Distributes the parts of a classified value over registers. False if there are not enough.
bool assign(const Classes& classes, std::uint64_t size, const unsigned* integers, std::size_t integerCount,
            std::size_t vectorCount, std::size_t& nextInteger, std::size_t& nextVector, PassedValue& out) {
    std::size_t integersNeeded = 0;
    std::size_t vectorsNeeded = 0;
    const std::size_t parts = static_cast<std::size_t>((size + 7) / 8);
    for (std::size_t i = 0; i < parts; ++i) {
        if (classes[i] == Class::Integer) ++integersNeeded;
        if (classes[i] == Class::Sse) ++vectorsNeeded;
    }
    if (nextInteger + integersNeeded > integerCount || nextVector + vectorsNeeded > vectorCount) return false;
    for (std::size_t i = 0; i < parts; ++i) {
        const std::uint64_t offset = i * 8;
        const std::uint64_t length = std::min<std::uint64_t>(8, size - offset);
        switch (classes[i]) {
            case Class::Integer: out.parts.push_back({integers[nextInteger++], offset, length, 0}); break;
            case Class::Sse:
                out.parts.push_back({Registers::firstVector + static_cast<unsigned>(nextVector++), offset, length, 0});
                break;
            case Class::SseUp: out.parts.back().size += length; break;
            default: break;
        }
    }
    out.kind = out.parts.empty() ? PassedValue::Kind::Nothing : PassedValue::Kind::InRegisters;
    return true;
}

}  // namespace

CallLayout layoutCall(TypePtr result, const std::vector<TypePtr>& arguments, CompilerFamily compiler) {
    CallLayout layout;
    std::size_t nextInteger = 0;
    std::size_t nextVector = 0;
    std::uint64_t stack = 0;
    // Clang counts the registers twice. An __int128 needs two of them. If only r9 is left, the convention keeps it for
    // the next argument, and so does the part of Clang that takes classes to pieces; but the part that hands out the
    // registers does not use it any more, and the piece that should be there is on the stack.
    bool lastIsUnusable = false;
    const auto takeNextWord = [&stack] {
        stack += 8;
        return stack - 8;
    };

    if (result) {
        const std::uint64_t size = sizeOf(result).value_or(0);
        Classifier classifier;
        const bool inRegisters = !isPassedByAddress(result) && classifier.classify(result);
        if (!inRegisters) {
            // The caller gives the address of the place for the result like a first argument and gets it back in rax.
            layout.result.kind = PassedValue::Kind::AddressInRegister;
            layout.result.parts.push_back({Registers::rax, 0, 8, 0});
            ++nextInteger;
        } else if (classifier.classes[0] == Class::X87) {
            layout.result.kind = PassedValue::Kind::InRegisters;
            layout.result.parts.push_back({Registers::firstX87, 0, std::min<std::uint64_t>(size, 16), 0});
        } else if (classifier.classes[0] == Class::ComplexX87) {
            layout.result.kind = PassedValue::Kind::InRegisters;
            layout.result.parts.push_back({Registers::firstX87, 0, 16, 0});
            layout.result.parts.push_back({Registers::firstX87 + 1, 16, 16, 0});
        } else {
            std::size_t integer = 0;
            std::size_t vector = 0;
            assign(classifier.classes, size, integerResults.data(), integerResults.size(), 2, integer, vector,
                   layout.result);
        }
    }

    for (const TypePtr type : arguments) {
        PassedValue place;
        if (isPassedByAddress(type)) {
            if (nextInteger < integerArguments.size() && !lastIsUnusable) {
                place.kind = PassedValue::Kind::AddressInRegister;
                place.parts.push_back({integerArguments[nextInteger++], 0, 8, 0});
            } else {
                place.kind = PassedValue::Kind::AddressOnStack;
                place.stackOffset = takeNextWord();
                if (nextInteger < integerArguments.size()) ++nextInteger;
            }
            layout.arguments.push_back(std::move(place));
            continue;
        }
        const std::uint64_t size = sizeOf(type).value_or(8);
        Classifier classifier;
        bool inRegisters = classifier.classify(type);
        // Numbers of the x87 unit are returned but not passed in registers.
        for (const Class part : classifier.classes)
            if (part == Class::X87 || part == Class::X87Up || part == Class::ComplexX87) inRegisters = false;
        if (inRegisters)
            inRegisters = assign(classifier.classes, size, integerArguments.data(), integerArguments.size(), 8,
                                 nextInteger, nextVector, place);
        if (inRegisters && lastIsUnusable)
            for (RegisterPart& part : place.parts)
                if (part.number == integerArguments.back()) {
                    part.number = RegisterPart::onStack;
                    part.stackOffset = takeNextWord();
                }
        if (!inRegisters) {
            if (compiler == CompilerFamily::Clang && isPlainInt128(type) && nextInteger + 1 == integerArguments.size())
                lastIsUnusable = true;
            const std::uint64_t alignment = std::max<std::uint64_t>(alignmentOf(type), 8);
            if (alignment <= 4096) stack = (stack + alignment - 1) / alignment * alignment;
            place.kind = PassedValue::Kind::OnStack;
            place.stackOffset = stack;
            stack += (std::min<std::uint64_t>(size, std::uint64_t{1} << 40) + 7) / 8 * 8;
        }
        layout.arguments.push_back(std::move(place));
    }
    return layout;
}

}  // namespace calltrace
