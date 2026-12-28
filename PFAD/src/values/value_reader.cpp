#include "values/value_reader.h"

#include "dwarf/expression.h"
#include "values/text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The C library has these functions, but its headers offer them only for some compilers.
extern "C" {
int formatQuadruple(char* out, std::size_t size, const char* format, __float128 value) __asm__("strfromf128");
__float128 parseQuadruple(const char* text, char** end) __asm__("strtof128");
}

namespace calltrace {

namespace {

constexpr int deepestRecursion = 200;
constexpr std::uint64_t largestExactInteger = (std::uint64_t{1} << 53) - 1;

using Wide = unsigned __int128;
using SignedWide = __int128;

std::string decimal(Wide value) {
    std::string out;
    do {
        out += static_cast<char>('0' + static_cast<int>(value % 10));
        value /= 10;
    } while (value != 0);
    std::reverse(out.begin(), out.end());
    return out;
}

Wide lowBits(Wide value, unsigned bits) { return bits >= 128 ? value : value & ((Wide{1} << bits) - 1); }

SignedWide extended(Wide value, unsigned bits) {
    if (bits == 0 || bits >= 128) return static_cast<SignedWide>(value);
    const Wide sign = Wide{1} << (bits - 1);
    return static_cast<SignedWide>((lowBits(value, bits) ^ sign) - sign);
}

Value number(std::string text, bool exact) {
    Value value;
    value.kind = Value::Kind::Number;
    value.text = std::move(text);
    value.exactInJson = exact;
    return value;
}

Value integer(Wide raw, unsigned bits, bool isSigned) {
    const SignedWide value = extended(raw, bits);
    if (isSigned && value < 0) {
        const Wide magnitude = Wide{0} - static_cast<Wide>(value);
        return number("-" + decimal(magnitude), magnitude <= largestExactInteger);
    }
    const Wide magnitude = lowBits(raw, bits);
    return number(decimal(magnitude), magnitude <= largestExactInteger);
}

Value problem(Place::Status status) {
    return Value::note(status == Place::Status::Lost ? Value::Kind::OptimizedOut : Value::Kind::Unreadable);
}

template <typename Float>
std::string shortestOf(Float value) {
    if (std::isnan(value)) return "nan";
    if (std::isinf(value)) return value < 0 ? "-inf" : "inf";
    char buffer[8192];
    auto end = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::scientific).ptr;
    const std::string scientific(buffer, end);
    const std::size_t mark = scientific.find('e');
    const int exponent = mark == std::string::npos ? 0 : std::atoi(scientific.c_str() + mark + 1);
    if (exponent < -5 || exponent > 15) return scientific;
    end = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed).ptr;
    return {buffer, end};
}

Value floatValue(std::string text, bool exact) {
    const bool finite = text.find('n') == std::string::npos;  // neither inf nor nan
    return number(std::move(text), exact && finite);
}

std::string quadruple(const std::uint8_t* bytes) {
    __float128 value;
    std::memcpy(&value, bytes, sizeof value);
    char buffer[80];
    for (int digits = 1; digits <= 36; ++digits) {
        char format[16];
        std::snprintf(format, sizeof format, "%%.%dg", digits);
        formatQuadruple(buffer, sizeof buffer, format, value);
        const __float128 back = parseQuadruple(buffer, nullptr);
        if (std::memcmp(&back, &value, sizeof value) == 0) break;
    }
    return buffer;
}

float fromHalf(std::uint16_t raw) {
    const int exponent = raw >> 10 & 31;
    const int fraction = raw & 1023;
    float value = 0;
    if (exponent == 31) {
        value = fraction ? NAN : INFINITY;
    } else if (exponent == 0) {
        value = std::ldexp(static_cast<float>(fraction), -24);
    } else {
        value = std::ldexp(static_cast<float>(fraction + 1024), exponent - 25);
    }
    return raw & 0x8000 ? -value : value;
}

template <typename T>
T loadAs(const std::uint8_t* bytes) {
    T value;
    std::memcpy(&value, bytes, sizeof value);
    return value;
}

// uint8_t is an alias of a character type in C and C++ but means a number.
bool isByteAlias(TypePtr type) {
    for (int i = 0; type && i < 64; ++i) {
        if (type->kind == TypeKind::Alias) {
            std::string_view name = type->name;
            if (name.substr(0, 5) == "std::") name.remove_prefix(5);
            for (const char* known : {"uint8_t", "int8_t", "__uint8_t", "__int8_t", "u_int8_t", "uint_least8_t",
                                      "int_least8_t", "uint_fast8_t", "int_fast8_t"})
                if (name == known) return true;
        } else if (type->kind != TypeKind::Const && type->kind != TypeKind::Volatile &&
                   type->kind != TypeKind::Restrict && type->kind != TypeKind::Atomic) {
            return false;
        }
        type = type->details().target;
    }
    return false;
}

std::uint64_t alignedTo(std::uint64_t value, std::uint64_t alignment) {
    return alignment <= 1 || alignment > 4096 ? value : (value + alignment - 1) / alignment * alignment;
}

struct Found {
    TypePtr type = nullptr;
    std::uint64_t offset = 0;
};

// A member by name, also in base classes.
std::optional<Found> findMember(TypePtr record, std::string_view name, int depth = 0) {
    record = plain(record);
    if (!record || !isRecord(*record) || depth > 8) return std::nullopt;
    for (const Member& member : record->details().members)
        if (!member.isBase && member.name == name) return Found{member.type, member.offset};
    for (const Member& member : record->details().members) {
        if (!member.isBase || !member.virtualBase.empty()) continue;
        if (auto found = findMember(member.type, name, depth + 1)) {
            found->offset += member.offset;
            return found;
        }
    }
    return std::nullopt;
}

std::optional<Found> findPath(TypePtr record, std::initializer_list<std::string_view> names) {
    Found result{record, 0};
    for (const std::string_view name : names) {
        const auto next = findMember(result.type, name);
        if (!next) return std::nullopt;
        result.type = next->type;
        result.offset += next->offset;
    }
    return result;
}

std::optional<Found> findBase(TypePtr record, std::string_view prefix, int depth = 0) {
    record = plain(record);
    if (!record || !isRecord(*record) || depth > 8) return std::nullopt;
    if (std::string_view(record->name).substr(0, prefix.size()) == prefix) return Found{record, 0};
    for (const Member& member : record->details().members) {
        if (!member.isBase || !member.virtualBase.empty()) continue;
        if (auto found = findBase(member.type, prefix, depth + 1)) {
            found->offset += member.offset;
            return found;
        }
    }
    return std::nullopt;
}

std::optional<std::uint64_t> word(const Place& place, std::uint64_t offset) {
    std::uint64_t value = 0;
    if (place.read(offset, &value, sizeof value) != Place::Status::Ok) return std::nullopt;
    return value;
}

std::optional<std::uint64_t> wordAt(const Place& place, const std::optional<Found>& member) {
    return member ? word(place, member->offset) : std::nullopt;
}

}  // namespace

std::string shortest(double value) { return shortestOf(value); }
std::string shortest(float value) { return shortestOf(value); }
std::string shortest(long double value) { return shortestOf(value); }

ValueReader::ValueReader(ValueLimits limits, SymbolLookup symbols) : limits_(limits), symbols_(std::move(symbols)) {}

Value ValueReader::read(TypePtr type, const Place& place) {
    budget_ = 5000 + 4 * static_cast<std::uint64_t>(limits_.elements);
    return visit(type, place, 0, 0);
}

Value ValueReader::readSequence(TypePtr pointerType, const Place& place, std::uint64_t count, bool exact) {
    const TypePtr type = plain(pointerType);
    if (!type || type->kind != TypeKind::Pointer) return read(pointerType, place);
    const TypePtr target = type->details().target;
    const TypePtr element = plain(target);
    if (!element || element->kind == TypeKind::Function || element->isIncomplete) return read(pointerType, place);
    std::uint64_t address = 0;
    const auto status = place.read(0, &address, sizeof address);
    if (status != Place::Status::Ok) return problem(status);

    Value value;
    value.kind = Value::Kind::Pointer;
    value.address = address;
    if (address == 0) {
        value.target = Value::Target::Null;
        return value;
    }
    const std::uint64_t limit = exact ? count : std::min<std::uint64_t>(count, limits_.elements);
    budget_ = 5000 + 4 * limit;
    value.target = Value::Target::Shown;
    const Place there = Place::inMemory(place.memory(), address);
    if (element->kind == TypeKind::Character && !isByteAlias(target)) {
        value.elements.push_back(text(*element, there, count, false, exact ? count : limits_.characters));
    } else {
        value.elements.push_back(elements(target, there, count, limit, 1, 0));
    }
    const Value& shown = value.elements.front();
    const bool nothing = shown.kind == Value::Kind::Unreadable ||
                         (shown.kind == Value::Kind::List && !shown.elements.empty() &&
                          shown.elements.front().kind == Value::Kind::Unreadable);
    if (nothing) {
        value.elements.clear();
        value.target = Value::Target::Unreadable;
    }
    return value;
}

Value ValueReader::visit(TypePtr type, const Place& place, int level, int depth) {
    if (budget_ == 0 || depth > deepestRecursion) return Value::note(Value::Kind::Cut);
    --budget_;
    const TypePtr actual = plain(type);
    if (!actual) return Value::note(Value::Kind::Unknown);
    switch (actual->kind) {
        case TypeKind::Integer:
        case TypeKind::Character:
        case TypeKind::Boolean:
        case TypeKind::Enumeration: {
            const std::uint64_t size = sizeOf(actual).value_or(0);
            if (size == 0 || size > sizeof(Wide)) return Value::note(Value::Kind::Unknown);
            Wide raw = 0;
            const auto status = place.read(0, &raw, size);
            if (status != Place::Status::Ok) return problem(status);
            return scalar(*actual, raw, static_cast<unsigned>(size * 8));
        }
        case TypeKind::Float:
        case TypeKind::ComplexFloat: return floating(*actual, place);
        case TypeKind::Pointer: return pointer(*actual, place, level, depth);
        case TypeKind::Reference:
        case TypeKind::RvalueReference: {
            std::uint64_t address = 0;
            const auto status = place.read(0, &address, sizeof address);
            if (status != Place::Status::Ok) return problem(status);
            const TypePtr target = actual->details().target;
            const TypePtr behind = plain(target);
            Value value;
            value.kind = Value::Kind::Pointer;
            value.address = address;
            if (behind && behind->kind == TypeKind::Function) {
                value.symbol = symbolAt(address);
                return value;
            }
            std::uint8_t probe = 0;
            if (!place.memory().readAll(address, &probe, 1)) {
                value.target = Value::Target::Unreadable;
                return value;
            }
            const Place there = Place::inMemory(place.memory(), address);
            if (!behind) return value;
            if (behind->isIncomplete || behind->kind == TypeKind::Opaque) {
                if (auto known = standardContainer(*behind, there, level, depth)) return *known;
                return value;
            }
            return visit(target, there, level, depth + 1);
        }
        case TypeKind::MemberPointer: return memberPointer(*actual, place);
        case TypeKind::Array:
        case TypeKind::Structure:
        case TypeKind::Union: {
            const auto& details = actual->details();
            const bool isEmpty = isRecord(*actual) && details.members.empty();
            if (!isEmpty && place.isLost(sizeOf(actual).value_or(0))) return problem(Place::Status::Lost);
            return actual->kind == TypeKind::Array ? array(*actual, place, level, depth)
                                                   : record(*actual, place, level, depth);
        }
        case TypeKind::NullPointer: {
            Value value;
            value.kind = Value::Kind::Pointer;
            value.target = Value::Target::Null;
            return value;
        }
        default: return Value::note(Value::Kind::Unknown);
    }
}

Value ValueReader::scalar(const Type& type, Wide raw, unsigned bits) const {
    raw = lowBits(raw, bits);
    switch (type.kind) {
        case TypeKind::Boolean: {
            if (raw > 1) return Value::word("bool(" + decimal(raw) + ")");
            Value value;
            value.kind = Value::Kind::Boolean;
            value.text = raw ? "true" : "false";
            return value;
        }
        case TypeKind::Character: {
            Value value = integer(raw, bits, type.isSigned);
            value.kind = Value::Kind::Character;
            const auto code = static_cast<std::uint32_t>(raw);
            std::string character;
            if (raw < 0x80) {
                character = static_cast<char>(code);
            } else if (type.size.value_or(1) > 1 && raw <= 0x10ffff && !(code >= 0xd800 && code <= 0xdfff)) {
                appendUtf8(character, code);
            }
            const bool printable = code >= 0x20 && code < 0x7f;
            const bool plainUnsigned = !type.isSigned && type.size.value_or(1) == 1 && type.name == "unsigned char";
            if (!character.empty() && (printable || !plainUnsigned)) value.quoted = "'" + escaped(character, '\'') + "'";
            return value;
        }
        case TypeKind::Enumeration: {
            const auto& all = type.details().enumerators;
            const std::string prefix = type.isScoped ? type.name + "::" : type.scope;
            for (const Enumerator& entry : all)
                if (lowBits(entry.value, bits) == raw) return Value::word(prefix + entry.name);
            // A combination of flags, if every bit has a name.
            Wide rest = raw;
            std::string names;
            for (const Enumerator& entry : all) {
                const Wide bit = lowBits(entry.value, bits);
                if (bit == 0 || (bit & (bit - 1)) != 0 || (rest & bit) == 0) continue;
                names += (names.empty() ? "" : "|") + prefix + entry.name;
                rest &= ~bit;
            }
            if (raw != 0 && rest == 0) return Value::word(names);
            return Value::word((type.name.empty() ? "(anonymous enum)" : type.name) + "(" +
                               integer(raw, bits, type.isSigned).text + ")");
        }
        default: return integer(raw, bits, type.isSigned);
    }
}

Value ValueReader::floating(const Type& type, const Place& place) const {
    const std::uint64_t size = type.size.value_or(0);
    std::uint8_t bytes[32] = {};
    if (size == 0 || size > sizeof bytes) return Value::note(Value::Kind::Unknown);
    const auto status = place.read(0, bytes, size);
    if (status != Place::Status::Ok) return problem(status);

    const bool isQuadruple = type.name.find("loat128") != std::string::npos;
    const auto single = [&](const std::uint8_t* from, std::uint64_t width) -> std::optional<Value> {
        switch (width) {
            case 2: {
                const auto raw = loadAs<std::uint16_t>(from);
                if (type.name.find("bf16") != std::string::npos) {
                    const std::uint32_t wide = std::uint32_t{raw} << 16;
                    float value;
                    std::memcpy(&value, &wide, sizeof value);
                    return floatValue(shortest(value), true);
                }
                return floatValue(shortest(fromHalf(raw)), true);
            }
            case 4: return floatValue(shortest(loadAs<float>(from)), true);
            case 8: return floatValue(shortest(loadAs<double>(from)), true);
            case 12:
            case 16: {
                if (isQuadruple) return floatValue(quadruple(from), false);
                // The highest bit of the fraction is stored. Patterns without it are not numbers.
                const std::uint64_t fraction = loadAs<std::uint64_t>(from);
                const unsigned exponent = loadAs<std::uint16_t>(from + 8) & 0x7fffu;
                if (exponent != 0 && !(fraction >> 63)) return floatValue("nan", false);
                long double value = 0;
                std::memcpy(&value, from, 10);
                const bool exact = static_cast<long double>(static_cast<double>(value)) == value;
                return floatValue(shortest(value), exact);
            }
            default: return std::nullopt;
        }
    };
    if (type.kind == TypeKind::Float) {
        const auto value = single(bytes, size);
        return value ? *value : Value::note(Value::Kind::Unknown);
    }
    const auto real = single(bytes, size / 2);
    const auto imaginary = single(bytes + size / 2, size / 2);
    if (!real || !imaginary) return Value::note(Value::Kind::Unknown);
    const bool negative = imaginary->text.front() == '-';
    return number(real->text + (negative ? "" : "+") + imaginary->text + "i", false);
}

Value ValueReader::pointer(const Type& type, const Place& place, int level, int depth) {
    std::uint64_t address = 0;
    const auto status = place.read(0, &address, sizeof address);
    if (status != Place::Status::Ok) return problem(status);
    return follow(type.details().target, address, place.memory(), level, depth);
}

Value ValueReader::follow(TypePtr target, std::uint64_t address, const Memory& memory, int level, int depth) {
    Value value;
    value.kind = Value::Kind::Pointer;
    value.address = address;
    if (address == 0) {
        value.target = Value::Target::Null;
        return value;
    }
    const TypePtr behind = plain(target);
    if (!behind) return value;  // void*
    if (behind->kind == TypeKind::Function) {
        value.symbol = symbolAt(address);
        return value;
    }
    const Place there = Place::inMemory(memory, address);
    if (behind->kind == TypeKind::Character && !isByteAlias(target)) {
        Value content = text(*behind, there, std::nullopt, true, limits_.characters);
        if (content.kind != Value::Kind::Unreadable) return content;
        value.target = Value::Target::Unreadable;
        return value;
    }
    std::uint8_t probe = 0;
    if (!memory.readAll(address, &probe, 1)) {
        value.target = Value::Target::Unreadable;
        return value;
    }
    const bool unknown = behind->isIncomplete || behind->kind == TypeKind::Opaque;
    if (level >= limits_.nesting) {
        if (!unknown) value.target = Value::Target::Cut;
        return value;
    }
    Value content;
    if (unknown) {
        auto known = standardContainer(*behind, there, level + 1, depth);
        if (!known) return value;
        content = std::move(*known);
    } else {
        content = visit(target, there, level + 1, depth + 1);
    }
    if (content.kind == Value::Kind::Unreadable) {
        value.target = Value::Target::Unreadable;
    } else if (content.kind != Value::Kind::Unknown) {
        value.target = Value::Target::Shown;
        value.elements.push_back(std::move(content));
    }
    return value;
}

Value ValueReader::memberPointer(const Type& type, const Place& place) const {
    const TypePtr container = type.details().container;
    const std::string prefix = "&" + (container ? container->name : std::string("?")) + "::";
    const TypePtr target = plain(type.details().target);
    std::uint64_t first = 0;
    const auto status = place.read(0, &first, sizeof first);
    if (status != Place::Status::Ok) return problem(status);
    Value null;
    null.kind = Value::Kind::Pointer;
    null.target = Value::Target::Null;
    if (target && target->kind == TypeKind::Function) {
        if (first == 0) return null;
        // An odd number is a place in the table of virtual functions.
        if (first & 1) return Value::word(prefix + "(virtual function " + std::to_string((first - 1) / 8) + ")");
        const std::string name = symbolAt(first);
        return Value::word(name.empty() ? prefix + "(" + hexAddress(first) + ")" : "&" + name);
    }
    if (first == ~std::uint64_t{0}) return null;
    if (const TypePtr record = plain(container); record && isRecord(*record))
        for (const Member& member : record->details().members)
            if (!member.isBase && !member.name.empty() && member.offset == first && member.bitSize == 0)
                return Value::word(prefix + member.name);
    return Value::word(prefix + "(offset " + std::to_string(static_cast<std::int64_t>(first)) + ")");
}

Value ValueReader::record(const Type& type, const Place& place, int level, int depth) {
    if (auto known = standardContainer(type, place, level, depth)) return *known;
    if (type.isIncomplete) return Value::note(Value::Kind::Unknown);
    if (level >= limits_.nesting) return Value::note(Value::Kind::Cut);
    Value value;
    value.kind = type.kind == TypeKind::Union ? Value::Kind::Union : Value::Kind::Record;
    bool anyReadable = false;
    for (const Member& member : type.details().members) {
        if (budget_ == 0) {
            value.truncated = true;
            break;
        }
        Value content;
        if (!member.virtualBase.empty()) {
            ExpressionContext context;
            context.memory = &place.memory();
            const ByteView expression{member.virtualBase.data(), member.virtualBase.size()};
            const auto address =
                place.hasAddress() ? evaluateNumber(expression, context, place.address()) : std::nullopt;
            content = address ? visit(member.type, Place::inMemory(place.memory(), *address), level + 1, depth + 1)
                              : Value::note(Value::Kind::Unreadable);
        } else if (member.bitSize > 0) {
            const TypePtr actual = plain(member.type);
            const std::uint64_t firstByte = member.bitOffset / 8;
            const unsigned shift = static_cast<unsigned>(member.bitOffset % 8);
            const std::uint64_t count = (shift + std::uint64_t{member.bitSize} + 7) / 8;
            Wide raw = 0;
            if (!actual || count > sizeof raw) {
                content = Value::note(Value::Kind::Unknown);
            } else if (const auto status = place.read(firstByte, &raw, count); status != Place::Status::Ok) {
                content = problem(status);
            } else {
                --budget_;
                content = scalar(*actual, raw >> shift, member.bitSize);
            }
        } else {
            content = visit(member.type, place.part(member.offset), level + 1, depth + 1);
        }
        anyReadable = anyReadable || content.kind != Value::Kind::Unreadable;
        value.fields.emplace_back(member.name, std::move(content));
    }
    if (!value.fields.empty() && !anyReadable) return Value::note(Value::Kind::Unreadable);
    return value;
}

Value ValueReader::array(const Type& type, const Place& place, int level, int depth) {
    const TypeDetails& details = type.details();
    const TypePtr element = plain(details.target);
    if (!element) return Value::note(Value::Kind::Unknown);
    if (!details.count) {
        Value value;
        value.kind = Value::Kind::List;
        value.truncated = true;
        return value;
    }
    const bool isText = element->kind == TypeKind::Character && !type.isVector && !isByteAlias(details.target) &&
                        element->name != "unsigned char" && element->name != "signed char";
    if (isText) return text(*element, place, *details.count, true, limits_.characters);
    return elements(details.target, place, *details.count, std::min<std::uint64_t>(*details.count, limits_.elements),
                    level, depth);
}

Value ValueReader::elements(TypePtr type, const Place& place, std::uint64_t count, std::uint64_t limit, int level,
                            int depth) {
    Value value;
    value.kind = Value::Kind::List;
    const auto size = sizeOf(type);
    if (!size) return Value::note(Value::Kind::Unknown);
    std::uint64_t shown = 0;
    for (; shown < limit && budget_ > 0; ++shown) {
        Value element = visit(type, place.part(shown * *size), level, depth + 1);
        // Everything behind the first unreadable element is unreadable, too, or belongs to something else.
        const bool readable = element.kind != Value::Kind::Unreadable;
        value.elements.push_back(std::move(element));
        if (!readable) {
            ++shown;
            break;
        }
    }
    value.truncated = shown < count;
    return value;
}

Value ValueReader::text(const Type& character, const Place& place, std::optional<std::uint64_t> length, bool stopAtZero,
                        std::size_t limit) const {
    const std::size_t width = static_cast<std::size_t>(character.size.value_or(1));
    if (width != 1 && width != 2 && width != 4) return Value::note(Value::Kind::Unknown);
    Value value;
    value.kind = Value::Kind::Text;
    if (width == 2) value.prefix = "u";
    if (width == 4) value.prefix = character.name == "wchar_t" ? "L" : "U";

    // Enough for the wanted number of characters of any size, and for one more that shows whether the text goes on.
    std::uint64_t wanted = (width == 1 ? 4 : width == 2 ? 2 : 1) * (std::uint64_t{limit} + 1) * width;
    bool complete = false;  // the end of the array lies within the bytes that are read
    if (length && *length <= wanted / width) {
        wanted = *length * width;
        complete = true;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(wanted));
    std::size_t available = 0;
    if (place.hasAddress()) {
        available = place.memory().read(place.address(), bytes.data(), bytes.size());
    } else if (const auto status = place.read(0, bytes.data(), bytes.size()); status == Place::Status::Ok) {
        available = bytes.size();
    } else {
        return problem(status);
    }
    if (available == 0 && wanted > 0) return Value::note(Value::Kind::Unreadable);
    const bool cutByMemory = available < bytes.size();
    std::size_t units = available / width;
    bool ended = false;
    if (stopAtZero) {
        for (std::size_t i = 0; i < units; ++i) {
            const std::uint8_t* unit = bytes.data() + i * width;
            if (std::all_of(unit, unit + width, [](std::uint8_t byte) { return byte == 0; })) {
                units = i;
                ended = true;
                break;
            }
        }
    }

    std::size_t characters = 0;
    std::size_t position = 0;
    if (width == 1) {
        const std::string_view all(reinterpret_cast<const char*>(bytes.data()), units);
        while (position < units && characters < limit) {
            position += std::max<std::size_t>(utf8Length(all.substr(position)), 1);
            ++characters;
        }
        value.text = std::string(all.substr(0, position));
    } else {
        while (position < units && characters < limit) {
            std::uint32_t code = 0;
            std::memcpy(&code, bytes.data() + position * width, width);
            ++position;
            if (width == 2 && code >= 0xd800 && code < 0xdc00 && position < units) {
                std::uint32_t second = 0;
                std::memcpy(&second, bytes.data() + position * width, width);
                if (second >= 0xdc00 && second < 0xe000) {
                    code = 0x10000 + ((code - 0xd800) << 10) + (second - 0xdc00);
                    ++position;
                }
            }
            const bool valid = code <= 0x10ffff && !(code >= 0xd800 && code <= 0xdfff);
            appendUtf8(value.text, valid ? code : 0xfffd);
            ++characters;
        }
    }
    if (position < units) {
        value.truncated = true;
    } else if (!ended && cutByMemory) {
        value.endUnreadable = true;
    } else if (!ended && !complete) {
        value.truncated = true;
    }
    return value;
}

// The containers of libstdc++. Whatever does not look as expected is shown as an ordinary class.
std::optional<Value> ValueReader::standardContainer(const Type& type, const Place& place, int level, int depth) {
    std::string_view name = type.name;
    if (name.substr(0, 5) != "std::") return std::nullopt;
    name.remove_prefix(5);
    if (name.substr(0, 9) == "__cxx11::") name.remove_prefix(9);
    const auto is = [&](std::string_view prefix) { return name.substr(0, prefix.size()) == prefix; };
    constexpr std::uint64_t mostElements = std::uint64_t{1} << 40;
    const Memory& memory = place.memory();

    if (is("basic_string<") || is("basic_string_view<")) {
        std::optional<std::uint64_t> data;
        std::optional<std::uint64_t> length;
        TypePtr character = nullptr;
        static const Type plainCharacter = [] {
            Type result;
            result.kind = TypeKind::Character;
            result.name = "char";
            result.size = 1;
            result.isSigned = true;
            return result;
        }();
        if (type.isIncomplete) {
            // Clang leaves out the description of std::string if another part of the program contains it.
            if (!is("basic_string<char,") && !is("basic_string<char>")) return std::nullopt;
            data = word(place, 0);
            length = word(place, 8);
            character = &plainCharacter;
        } else {
            const bool view = is("basic_string_view<");
            // The address is the first and only member of _M_dataplus, which Clang sometimes only declares.
            const auto start = findMember(&type, view ? "_M_str" : "_M_dataplus");
            const auto& arguments = type.details().templateArguments;
            character = arguments.empty() ? nullptr : plain(arguments.front());
            data = wordAt(place, start);
            length = wordAt(place, findMember(&type, view ? "_M_len" : "_M_string_length"));
        }
        if (!data || !length || *length > mostElements) return std::nullopt;
        if (!character || character->kind != TypeKind::Character) return std::nullopt;
        if (*length == 0 && *data == 0) *data = 1;  // an empty view has no address; nothing is read
        Value value = text(*character, Place::inMemory(memory, *data), *length, false, limits_.characters);
        return value;
    }
    if (type.isIncomplete) return std::nullopt;

    const auto list = [&](std::uint64_t total) {
        Value value;
        value.kind = Value::Kind::List;
        value.total = total;
        value.truncated = total > 0;
        return value;
    };
    const auto finish = [&](Value value) -> std::optional<Value> {
        value.truncated = value.elements.size() < *value.total;
        return value;
    };
    // Adds the element at an address and tells whether to go on.
    const auto add = [&](Value& value, TypePtr element, std::uint64_t address) {
        value.elements.push_back(visit(element, Place::inMemory(memory, address), level + 1, depth + 1));
        return value.elements.back().kind != Value::Kind::Unreadable && value.elements.size() < limits_.elements &&
               budget_ > 0;
    };
    const auto templateArgument = [](TypePtr record, std::size_t index) -> TypePtr {
        record = plain(record);
        if (!record || record->details().templateArguments.size() <= index) return nullptr;
        return record->details().templateArguments[index];
    };
    const bool cut = level >= limits_.nesting || limits_.elements == 0;

    if (is("vector<")) {
        const auto start = findPath(&type, {"_M_impl", "_M_start"});
        const TypePtr pointerType = start ? plain(start->type) : nullptr;
        if (!pointerType || pointerType->kind != TypeKind::Pointer) return std::nullopt;
        const TypePtr element = pointerType->details().target;
        const auto size = sizeOf(element);
        const auto first = wordAt(place, start);
        const auto last = wordAt(place, findPath(&type, {"_M_impl", "_M_finish"}));
        if (!size || *size == 0 || !first || !last || *last < *first || (*last - *first) % *size != 0)
            return std::nullopt;
        const std::uint64_t total = (*last - *first) / *size;
        if (total > mostElements) return std::nullopt;
        Value value = list(total);
        for (std::uint64_t i = 0; !cut && i < total && add(value, element, *first + i * *size); ++i) {}
        return finish(std::move(value));
    }
    if (is("array<")) {
        const auto content = findMember(&type, "_M_elems");
        if (!content) return std::nullopt;
        return visit(content->type, place.part(content->offset), level, depth + 1);
    }
    if (is("list<")) {
        const TypePtr element = templateArgument(&type, 0);
        const auto head = findPath(&type, {"_M_impl", "_M_node"});
        const auto total = head ? wordAt(place, findPath(&type, {"_M_impl", "_M_node", "_M_size"})) : std::nullopt;
        auto node = head ? word(place, head->offset) : std::nullopt;
        if (!element || !total || !node || *total > mostElements) return std::nullopt;
        const std::uint64_t offset = alignedTo(16, alignmentOf(element));
        Value value = list(*total);
        for (std::uint64_t i = 0; !cut && i < *total && node && add(value, element, *node + offset); ++i)
            node = memory.value<std::uint64_t>(*node);
        return finish(std::move(value));
    }
    if (is("deque<")) {
        const TypePtr element = templateArgument(&type, 0);
        const auto size = element ? sizeOf(element) : std::nullopt;
        const auto field = [&](const char* iterator, const char* member) {
            return wordAt(place, findPath(&type, {"_M_impl", iterator, member}));
        };
        auto current = field("_M_start", "_M_cur");
        auto last = field("_M_start", "_M_last");
        auto block = field("_M_start", "_M_node");
        const auto endCurrent = field("_M_finish", "_M_cur");
        const auto endFirst = field("_M_finish", "_M_first");
        const auto endBlock = field("_M_finish", "_M_node");
        if (!size || *size == 0 || !current || !last || !block || !endCurrent || !endFirst || !endBlock)
            return std::nullopt;
        const std::uint64_t perBlock = *size < 512 ? 512 / *size : 1;
        const std::uint64_t blocks = (*endBlock - *block) / 8;
        if (*endBlock < *block || blocks > mostElements || *last < *current || *endCurrent < *endFirst)
            return std::nullopt;
        const std::uint64_t total = blocks == 0 ? (*endCurrent - *current) / *size
                                                : (blocks - 1) * perBlock + (*endCurrent - *endFirst) / *size +
                                                      (*last - *current) / *size;
        if (total > mostElements) return std::nullopt;
        Value value = list(total);
        for (std::uint64_t i = 0; !cut && i < total && add(value, element, *current); ++i) {
            *current += *size;
            if (*current < *last) continue;
            *block += 8;
            current = memory.value<std::uint64_t>(*block);
            if (!current) break;
            last = *current + perBlock * *size;
        }
        return finish(std::move(value));
    }
    if (is("map<") || is("multimap<") || is("set<") || is("multiset<")) {
        const auto tree = findMember(&type, "_M_t");
        const TypePtr element = tree ? templateArgument(tree->type, 1) : nullptr;
        const auto head = findPath(&type, {"_M_t", "_M_impl", "_M_header"});
        const auto total = wordAt(place, findPath(&type, {"_M_t", "_M_impl", "_M_node_count"}));
        if (!element || !head || !total || *total > mostElements || !place.hasAddress()) return std::nullopt;
        const std::uint64_t end = place.address() + head->offset;
        const std::uint64_t offset = alignedTo(32, alignmentOf(element));
        // A node consists of its colour and the addresses of its parent and its left and right neighbour below.
        const auto field = [&](std::uint64_t node, int index) {
            return memory.value<std::uint64_t>(node + 8 * static_cast<std::uint64_t>(index)).value_or(0);
        };
        std::uint64_t node = field(end, 2);
        Value value = list(*total);
        for (std::uint64_t i = 0; !cut && i < *total && node != 0 && node != end && add(value, element, node + offset);
             ++i) {
            int steps = 0;
            if (std::uint64_t below = field(node, 3)) {
                while (below != 0 && ++steps < 100) {
                    node = below;
                    below = field(node, 2);
                }
            } else {
                std::uint64_t parent = field(node, 1);
                while (parent != 0 && node == field(parent, 3) && ++steps < 100) {
                    node = parent;
                    parent = field(node, 1);
                }
                node = parent;
            }
        }
        return finish(std::move(value));
    }
    if (is("unordered_map<") || is("unordered_multimap<") || is("unordered_set<") || is("unordered_multiset<")) {
        const auto table = findMember(&type, "_M_h");
        const TypePtr element = table ? templateArgument(table->type, 1) : nullptr;
        const auto total = wordAt(place, findPath(&type, {"_M_h", "_M_element_count"}));
        auto node = wordAt(place, findPath(&type, {"_M_h", "_M_before_begin", "_M_nxt"}));
        if (!element || !total || !node || *total > mostElements) return std::nullopt;
        const std::uint64_t offset = alignedTo(8, alignmentOf(element));
        Value value = list(*total);
        for (std::uint64_t i = 0; !cut && i < *total && node && *node && add(value, element, *node + offset); ++i)
            node = memory.value<std::uint64_t>(*node);
        return finish(std::move(value));
    }
    if (is("unique_ptr<")) {
        const auto holder = findPath(&type, {"_M_t", "_M_t"});
        const auto head = holder ? findBase(holder->type, "std::_Head_base<0") : std::nullopt;
        const auto content = head ? findMember(head->type, "_M_head_impl") : std::nullopt;
        if (!content) return std::nullopt;
        return visit(content->type, place.part(holder->offset + head->offset + content->offset), level, depth + 1);
    }
    if (is("shared_ptr<")) {
        const auto content = findMember(&type, "_M_ptr");
        if (!content) return std::nullopt;
        return visit(content->type, place.part(content->offset), level, depth + 1);
    }
    if (is("optional<")) {
        const auto engaged = findPath(&type, {"_M_payload", "_M_engaged"});
        const auto content = findPath(&type, {"_M_payload", "_M_payload", "_M_value"});
        std::uint8_t present = 0;
        if (!engaged || !content || place.read(engaged->offset, &present, 1) != Place::Status::Ok || present > 1)
            return std::nullopt;
        if (!present) return Value::word("std::nullopt");
        return visit(content->type, place.part(content->offset), level, depth + 1);
    }
    return std::nullopt;
}

}  // namespace calltrace
