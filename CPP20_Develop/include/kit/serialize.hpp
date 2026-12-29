// Values as bytes, and back, also from data that nobody has checked.
//
//   auto bytes = kit::to_bytes(value);                    the exact size is allocated once
//   auto value = kit::from_bytes<Person>(bytes.all());    throws read_error if anything is wrong with the data
//
// An own type is described once, by the list of its members, inside of it or beside it:
//
//   struct Person { std::string name; int age = 0;
//                   static constexpr auto kit_members() { return kit::members(&Person::name, &Person::age); } };
//
//   template <> struct kit::described<Person> { static constexpr auto members() { return kit::members(&Person::name, &Person::age); } };
//
// This header knows numbers, enumerations, std::string and the types of this library, serialize_std.hpp the types of the standard library.
// The README has the table of the format.
#ifndef KIT_SERIALIZE_HPP
#define KIT_SERIALIZE_HPP

#include "array.hpp"
#include "forward.hpp"
#include "nothing.hpp"
#include "slice.hpp"
#include "strong.hpp"
#include "tuple.hpp"
#include "types.hpp"

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace kit {

// ---- choices ----

/// The format, as a template argument: `to_bytes<format_options{.order = std::endian::big}>(value)`. Writer and reader need the same one.
struct format_options {
    /// The order of the bytes of each number.
    std::endian order = std::endian::little;
    /// The bytes of a count, that is the number of elements or characters: 1, 2, 4 or 8.
    std::size_t count_bytes = 4;
    /// Allows wchar_t, long double, and long where it is no type of <cstdint>. The data can then only be read on a similar machine.
    bool platform_types = false;
    /// When reading an enumeration of KIT_ENUM: are values without a name allowed? Other enumerations take every number.
    bool unknown_enumerators = false;
};

/// Bounds for data that nobody has checked.
struct read_limits {
    /// All containers together may take memory_factor * (bytes of the data) + memory_extra bytes.
    std::size_t memory_factor = 16;
    std::size_t memory_extra = std::size_t{16} << 20;
    /// How deep objects may lie in each other. Own types, containers, optionals and so on count as one level each.
    std::size_t depth = 500;
    /// How many elements that need no bytes, like `nothing`, all containers may have together.
    std::size_t empty_elements = 65536;
};

// ---- errors ----

enum class read_error_kind {
    too_short,       ///< the data ends before the value is complete
    bad_count,       ///< a count is larger than the rest of the data allows, or than the type can hold
    bad_alternative, ///< no alternative of the variant has this number
    bad_value,       ///< these bytes are no value of the type: a bool with 2, an unknown enumerator, bits that must be 0, a wrong order
    repeated_key,    ///< two equal keys in a map, or two equal values in a set
    too_deep,        ///< more levels than read_limits::depth
    too_much_memory, ///< more memory or more empty elements than the limits allow
    bytes_left       ///< the value is complete, but there are more bytes
};

/// The reason in words.
constexpr const char* describe(read_error_kind kind) noexcept
{
    switch (kind) {
    case read_error_kind::too_short: return "the data is too short";
    case read_error_kind::bad_count: return "a count is too large";
    case read_error_kind::bad_alternative: return "there is no such alternative";
    case read_error_kind::bad_value: return "these bytes are no value of the type";
    case read_error_kind::repeated_key: return "a key is there twice";
    case read_error_kind::too_deep: return "the objects are nested too deep";
    case read_error_kind::too_much_memory: return "the value needs more memory than allowed";
    case read_error_kind::bytes_left: return "there are bytes behind the value";
    }
    return "unknown error";
}

/// What went wrong, where, and in which member: "address.town". A member without a name is shown by its position: "0.2".
struct read_failure {
    read_error_kind kind = read_error_kind::too_short;
    std::size_t position = 0; ///< in bytes from the beginning of the data: where the part begins that is wrong
    std::string member{};     ///< empty if it is not in an own type
};

/// Thrown when data cannot be read.
class read_error : public std::exception {
    read_failure failure_;
    std::string text_;

public:
    explicit read_error(read_failure failure) : failure_(std::move(failure))
    {
        text_ = "kit: cannot read byte " + std::to_string(failure_.position);
        if (!failure_.member.empty())
            text_ += " (member " + failure_.member + ")";
        text_ += std::string(": ") + describe(failure_.kind);
    }
    const char* what() const noexcept override { return text_.c_str(); }
    const read_failure& failure() const noexcept { return failure_; }
    read_error_kind kind() const noexcept { return failure_.kind; }
    std::size_t position() const noexcept { return failure_.position; }
    const std::string& member() const noexcept { return failure_.member; }
};

/// Thrown when a value cannot be written: a count needs more bytes than the format has for it, or a variant has no value.
class write_error : public std::length_error {
public:
    using std::length_error::length_error;
};

// ---- the description of own types ----

/// How T is written and read. Specialize it for types that need more than a list of members:
///
///   template <> struct kit::codec<T> {
///       static constexpr std::size_t smallest();                    // no value needs fewer bytes; used to check counts
///       template <class Out> static void write(Out& out, const T&); // calls out.write(part) for each part
///       template <class In> static T read(In& in);                  // calls in.template read<Part>() in the same order, or in.fail(kind)
///   };
template <class T> struct codec;

/// Specialize it to describe a type from outside: `static constexpr auto members()`.
template <class T> struct described;

template <class Class, class Type> struct named_member {
    std::string_view name;
    Type Class::*pointer;
};
/// A member with a name, which error messages show.
template <class Class, class Type> constexpr named_member<Class, Type> member(std::string_view name, Type Class::*pointer) noexcept
{
    return {name, pointer};
}

namespace detail {
template <class Class, class Type> constexpr named_member<Class, Type> as_member(Type Class::*pointer) noexcept { return {{}, pointer}; }
template <class Class, class Type> constexpr named_member<Class, Type> as_member(named_member<Class, Type> named) noexcept { return named; }

template <class T>
concept described_inside = std::is_class_v<T> && requires { T::kit_members(); };
template <class T>
concept described_outside = requires { described<T>::members(); };
template <class T>
concept own_type = described_inside<T> || described_outside<T>;
template <class T> constexpr auto members_of() noexcept
{
    if constexpr (described_outside<T>)
        return described<T>::members();
    else
        return T::kit_members();
}
} // namespace detail

/// The list of members, in the order in which they are written: addresses of members, or `member("name", &T::name)`.
template <class... Members> constexpr auto members(Members... each) noexcept { return kit::tuple(detail::as_member(each)...); }

namespace detail {

// ---- numbers ----

template <std::size_t Size>
using unsigned_of = std::conditional_t<Size == 1, std::uint8_t, std::conditional_t<Size == 2, std::uint16_t, std::conditional_t<Size == 4, std::uint32_t, std::uint64_t>>>;

template <class T> inline constexpr bool is_fixed_integer = false;
template <> inline constexpr bool is_fixed_integer<char> = true;
template <> inline constexpr bool is_fixed_integer<char8_t> = true;
template <> inline constexpr bool is_fixed_integer<char16_t> = true;
template <> inline constexpr bool is_fixed_integer<char32_t> = true;
template <> inline constexpr bool is_fixed_integer<signed char> = true;
template <> inline constexpr bool is_fixed_integer<unsigned char> = true;
template <> inline constexpr bool is_fixed_integer<short> = true;
template <> inline constexpr bool is_fixed_integer<unsigned short> = true;
template <> inline constexpr bool is_fixed_integer<int> = true;
template <> inline constexpr bool is_fixed_integer<unsigned int> = true;
template <> inline constexpr bool is_fixed_integer<long long> = true;
template <> inline constexpr bool is_fixed_integer<unsigned long long> = true;
// On many systems std::int64_t is long. It must be possible to store it there, so long is only refused where no fixed type is called like that.
template <class T> inline constexpr bool names_fixed_type = std::same_as<T, std::int64_t> || std::same_as<T, std::uint64_t> ||
                                                            std::same_as<T, std::int32_t> || std::same_as<T, std::uint32_t>;
template <> inline constexpr bool is_fixed_integer<long> = names_fixed_type<long>;
template <> inline constexpr bool is_fixed_integer<unsigned long> = names_fixed_type<unsigned long>;
static_assert(sizeof(short) == 2 && sizeof(int) == 4 && sizeof(long long) == 8, "serialize.hpp: this machine has unusual integers");

template <class T>
concept fixed_number = is_fixed_integer<T> || std::same_as<T, float> || std::same_as<T, double>;
static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4 && std::numeric_limits<double>::is_iec559 && sizeof(double) == 8);
template <class T>
concept platform_integer = (std::same_as<T, long> || std::same_as<T, unsigned long> || std::same_as<T, wchar_t>)&&!is_fixed_integer<T>;

// Only these bytes of a long double have a meaning. The 80 bit form is followed by unused ones.
inline constexpr std::size_t long_double_bytes = std::numeric_limits<long double>::digits == 64 ? 10 : sizeof(long double);

// Can these numbers be copied as they lie in memory?
template <class T, format_options Options>
inline constexpr bool is_same_in_memory = (fixed_number<T> || std::same_as<T, std::byte>)&&(sizeof(T) == 1 || Options.order == std::endian::native);

template <class T> constexpr std::size_t smallest_size()
{
    static_assert(requires { { codec<T>::smallest() } -> std::convertible_to<std::size_t>; },
                  "a codec needs the function smallest(): no value of the type has fewer bytes");
    return codec<T>::smallest();
}

template <class T> constexpr void check_codec()
{
    static_assert(requires { sizeof(codec<T>); }, "there is no codec for this type: describe its members with kit::described, include "
                                                  "kit/serialize_std.hpp for a type of the standard library, or specialize kit::codec");
}

// ---- writing ----

// The functions for codecs. Self only has to take raw bytes; one of the two classes counts them, the other one stores them.
template <class Self, format_options Options> class output {
    static_assert(Options.count_bytes == 1 || Options.count_bytes == 2 || Options.count_bytes == 4 || Options.count_bytes == 8,
                  "format_options: a count has 1, 2, 4 or 8 bytes");
    Self& self() noexcept { return static_cast<Self&>(*this); }

public:
    static constexpr format_options options = Options;

    /// Writes any value that has a codec.
    template <class T> void write(const T& value)
    {
        detail::check_codec<std::remove_cv_t<T>>();
        codec<std::remove_cv_t<T>>::write(self(), value);
    }
    /// Writes an unsigned number with all its bytes in the order of the format.
    template <std::unsigned_integral Number> void number(Number value)
    {
        std::byte bytes[sizeof(Number)];
        for (std::size_t i = 0; i < sizeof(Number); ++i) {
            const std::size_t place = Options.order == std::endian::little ? i : sizeof(Number) - 1 - i;
            bytes[place] = static_cast<std::byte>(static_cast<std::uint64_t>(value) >> (8 * i));
        }
        self().raw(bytes, sizeof(Number));
    }
    /// Writes a count. Throws write_error if it does not fit.
    void count(std::size_t value)
    {
        using number_type = unsigned_of<Options.count_bytes>;
        if (value > (std::numeric_limits<number_type>::max)())
            throw write_error("kit: a count does not fit into the bytes that the format has for it");
        number(static_cast<number_type>(value));
    }
    /// Writes elements that lie side by side, without their count.
    template <class T> void elements(const T* first, std::size_t count)
    {
        if constexpr (is_same_in_memory<T, Options>) {
            self().raw(first, count * sizeof(T));
        } else {
            for (std::size_t i = 0; i < count; ++i)
                write(first[i]);
        }
    }
};

template <format_options Options> class counting_output : public output<counting_output<Options>, Options> {
    std::size_t size_ = 0;

public:
    static constexpr bool only_counts = true;
    void raw(const void*, std::size_t count) noexcept { size_ += count; }
    std::size_t size() const noexcept { return size_; }
};
// The size was calculated before, so there is always enough memory.
template <format_options Options> class memory_output : public output<memory_output<Options>, Options> {
    std::byte* place_;

public:
    static constexpr bool only_counts = false;
    explicit memory_output(std::byte* place) noexcept : place_(place) {}
    void raw(const void* source, std::size_t count) noexcept
    {
        if (count == 0)
            return;
        std::memcpy(place_, source, count);
        place_ += count;
    }
};

// ---- reading ----

template <class T>
concept simple_value = std::is_arithmetic_v<T> || std::is_enum_v<T>;

template <format_options Options> class input {
    struct member_frame {
        const member_frame* outer;
        std::string_view name;
        std::size_t position;
    };

    const std::byte* data_;
    std::size_t size_;
    std::size_t position_;
    std::size_t memory_left_;
    std::size_t depth_left_;
    std::size_t empty_left_;
    const member_frame* member_ = nullptr;

    static std::string path_of(const member_frame* frame)
    {
        if (!frame)
            return {};
        std::string path = path_of(frame->outer);
        if (!path.empty())
            path += '.';
        return path += frame->name.empty() ? std::to_string(frame->position) : std::string(frame->name);
    }

public:
    static constexpr format_options options = Options;

    input(slice<const std::byte> data, std::size_t position, const read_limits& limits) noexcept
        : data_(data.data()), size_(data.size()), position_(position), depth_left_(limits.depth), empty_left_(limits.empty_elements)
    {
        const std::size_t rest = data.size() - position;
        const std::size_t most = (std::numeric_limits<std::size_t>::max)();
        const std::size_t multiple = limits.memory_factor != 0 && rest > most / limits.memory_factor ? most : rest * limits.memory_factor;
        memory_left_ = multiple > most - limits.memory_extra ? most : multiple + limits.memory_extra;
    }

    std::size_t position() const noexcept { return position_; }
    std::size_t remaining() const noexcept { return size_ - position_; }

    /// Ends reading with a read_error for this place, or for another one.
    [[noreturn]] void fail(read_error_kind kind) const { fail(kind, position_); }
    [[noreturn]] void fail(read_error_kind kind, std::size_t position) const { throw read_error(read_failure{kind, position, path_of(member_)}); }

    /// Reads any value that has a codec.
    template <class T> T read()
    {
        detail::check_codec<T>();
        if constexpr (simple_value<T>) {
            return codec<T>::read(*this);
        } else {
            struct level {
                std::size_t& left;
                ~level() { ++left; }
            };
            if (depth_left_ == 0)
                fail(read_error_kind::too_deep);
            --depth_left_;
            const level guard{depth_left_};
            return codec<T>::read(*this);
        }
    }
    /// Reads a member of an own type, so that errors can name it.
    template <class T> T read_member(std::string_view name, std::size_t number)
    {
        struct frame_guard {
            const member_frame*& current;
            const member_frame* outer;
            ~frame_guard() { current = outer; }
        };
        const member_frame frame{member_, name, number};
        const frame_guard guard{member_, member_};
        member_ = &frame;
        return read<T>();
    }
    /// The next bytes. They are still in the data, nothing is copied.
    slice<const std::byte> raw(std::size_t count)
    {
        if (count > remaining())
            fail(read_error_kind::too_short);
        const slice<const std::byte> result(data_ + position_, count);
        position_ += count;
        return result;
    }
    template <std::unsigned_integral Number> Number number()
    {
        const slice<const std::byte> bytes = raw(sizeof(Number));
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < sizeof(Number); ++i) {
            const std::size_t place = Options.order == std::endian::little ? i : sizeof(Number) - 1 - i;
            value |= static_cast<std::uint64_t>(bytes.data()[place]) << (8 * i);
        }
        return static_cast<Number>(value);
    }
    /// A count of elements of the type T, each of which takes `memory` bytes in the container. When this function returns, there are enough
    /// bytes for so many elements, and the memory for them is allowed.
    template <class T> std::size_t count(std::size_t memory = sizeof(T)) { return count(detail::smallest_size<T>(), memory); }
    /// The same for elements that need at least so many bytes in the data.
    std::size_t count(std::size_t least, std::size_t memory)
    {
        const std::size_t begin = position_;
        const std::uint64_t wanted = number<unsigned_of<Options.count_bytes>>();
        if (least > 0) {
            if (wanted > remaining() / least)
                fail(read_error_kind::bad_count, begin);
        } else {
            if (wanted > empty_left_)
                fail(read_error_kind::too_much_memory, begin);
            empty_left_ -= static_cast<std::size_t>(wanted);
        }
        const std::size_t result = static_cast<std::size_t>(wanted);
        take_memory(result, memory, begin);
        return result;
    }
    /// A count without any check.
    std::uint64_t plain_count() { return number<unsigned_of<Options.count_bytes>>(); }
    /// Subtracts memory from what is allowed.
    void take_memory(std::size_t count, std::size_t size, std::size_t position)
    {
        if (size != 0 && count > memory_left_ / size)
            fail(read_error_kind::too_much_memory, position);
        memory_left_ -= count * size;
    }
    /// Reads elements side by side: calls add(element) for each.
    template <class T, class Add> void elements(std::size_t count, Add&& add)
    {
        for (std::size_t i = 0; i < count; ++i)
            add(read<T>());
    }
};

} // namespace detail

/// Is there a codec for T? Then it can be written, and read if it is no view.
template <class T>
concept can_serialize = (!strong_type<T> || has_tag<T, serializable>) && requires { codec<T>::smallest(); };

// ---- numbers and enumerations ----

template <class T>
    requires(detail::fixed_number<T> || detail::platform_integer<T>)
struct codec<T> {
private:
    using bits = detail::unsigned_of<sizeof(T)>;
    template <class Direction> static constexpr void check()
    {
        static_assert(detail::fixed_number<T> || Direction::options.platform_types,
                      "the size of this type (long or wchar_t) depends on the platform: store a type of <cstdint>, or set format_options::platform_types");
    }

public:
    static constexpr std::size_t smallest() noexcept { return sizeof(T); }
    template <class Out> static void write(Out& out, T value)
    {
        check<Out>();
        out.number(std::bit_cast<bits>(value));
    }
    template <class In> static T read(In& in)
    {
        check<In>();
        return std::bit_cast<T>(in.template number<bits>());
    }
};
template <> struct codec<bool> {
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class Out> static void write(Out& out, bool value) { out.number(static_cast<std::uint8_t>(value ? 1 : 0)); }
    template <class In> static bool read(In& in)
    {
        const std::size_t begin = in.position();
        const std::uint8_t value = in.template number<std::uint8_t>();
        if (value > 1)
            in.fail(read_error_kind::bad_value, begin);
        return value == 1;
    }
};
template <> struct codec<long double> {
    static constexpr std::size_t smallest() noexcept { return detail::long_double_bytes; }
    template <class Out> static void write(Out& out, long double value)
    {
        static_assert(Out::options.platform_types, "the size of long double depends on the platform: store a double, or set format_options::platform_types");
        std::byte bytes[sizeof(long double)];
        std::memcpy(bytes, &value, sizeof(value));
        if constexpr (Out::options.order != std::endian::native)
            std::reverse(bytes, bytes + detail::long_double_bytes);
        out.raw(bytes, detail::long_double_bytes);
    }
    template <class In> static long double read(In& in)
    {
        static_assert(In::options.platform_types, "the size of long double depends on the platform: store a double, or set format_options::platform_types");
        std::byte bytes[sizeof(long double)] = {};
        std::memcpy(bytes, in.raw(detail::long_double_bytes).data(), detail::long_double_bytes);
        if constexpr (In::options.order != std::endian::native)
            std::reverse(bytes, bytes + detail::long_double_bytes);
        long double value;
        std::memcpy(&value, bytes, sizeof(value));
        return value;
    }
};
template <class T>
    requires std::is_enum_v<T>
struct codec<T> {
    using number = std::underlying_type_t<T>;
    static constexpr std::size_t smallest() noexcept { return sizeof(number); }
    template <class Out> static void write(Out& out, T value) { out.write(static_cast<number>(value)); }
    template <class In> static T read(In& in)
    {
        const std::size_t begin = in.position();
        const T value = static_cast<T>(in.template read<number>());
        if constexpr (!In::options.unknown_enumerators && requires { kit_enum_info(T{}); })
            if (!detail::enum_text<T>::is_member(value))
                in.fail(read_error_kind::bad_value, begin);
        return value;
    }
};

// ---- own types ----

namespace detail {
template <class T> constexpr std::size_t smallest_member_size()
{
    if constexpr (std::is_array_v<T>)
        return std::extent_v<T> * smallest_member_size<std::remove_extent_t<T>>();
    else
        return detail::smallest_size<T>();
}
template <class Out, class T> void write_member(Out& out, const T& value)
{
    if constexpr (std::is_array_v<T>)
        for (const auto& each : value)
            detail::write_member(out, each);
    else
        out.write(value);
}
template <class In, class T> void read_member(In& in, T& target, std::string_view name, std::size_t number)
{
    if constexpr (std::is_array_v<T>)
        for (auto& each : target)
            detail::read_member(in, each, name, number);
    else
        target = in.template read_member<T>(name, number);
}
template <class Class, class Type> std::type_identity<Type> type_of_member(named_member<Class, Type>);
} // namespace detail

template <class T>
    requires detail::own_type<T>
struct codec<T> {
    static constexpr std::size_t smallest()
    {
        std::size_t sum = 0;
        kit::for_each(detail::members_of<T>(), [&](auto each) {
            sum += detail::smallest_member_size<typename decltype(detail::type_of_member(each))::type>();
        });
        return sum;
    }
    template <class Out> static void write(Out& out, const T& value)
    {
        kit::for_each(detail::members_of<T>(), [&](const auto& each) { detail::write_member(out, value.*each.pointer); });
    }
    /// Begins with a default value of T. If T has none, specialize codec<T>.
    template <class In> static T read(In& in)
    {
        static_assert(std::is_default_constructible_v<T>, "reading a type by its members needs a default constructor; otherwise specialize codec<T>");
        T value{};
        kit::for_each_with_position(detail::members_of<T>(), [&](auto position, const auto& each) {
            detail::read_member(in, value.*each.pointer, each.name, position);
        });
        return value;
    }
};

// ---- parts of other codecs ----

namespace detail {

// A count and then the elements of a container that lies in one block.
template <class T> struct sequence_codec {
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class Out> static void write_sequence(Out& out, const T* first, std::size_t count)
    {
        out.count(count);
        out.elements(first, count);
    }
    template <class In> static growing_array<T> read_sequence(In& in, std::size_t copies = 1)
    {
        const std::size_t count = in.template count<T>(sizeof(T) * copies);
        growing_array<T> result;
        result.reserve(count);
        if constexpr (is_same_in_memory<T, In::options>) {
            const slice<const std::byte> bytes = in.raw(count * sizeof(T));
            if (count > 0)
                std::memcpy(result.append_open(count).data(), bytes.data(), bytes.size());
        } else {
            in.template elements<T>(count, [&](T&& element) { result.push_back(std::move(element)); });
        }
        return result;
    }
};

// Text: a count and the characters. The result is a view of the data.
template <class In> std::string_view read_characters(In& in)
{
    const slice<const std::byte> bytes = in.raw(in.template count<char>());
    return bytes.empty() ? std::string_view() : std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}
struct text_codec {
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class Out> static void write(Out& out, std::string_view text)
    {
        out.count(text.size());
        out.raw(text.data(), text.size());
    }
};

// Bits, 8 in a byte, the first one in the highest place. Unused bits must be 0.
template <std::size_t Count> struct bits_codec {
    static constexpr std::size_t smallest() noexcept { return (Count + 7) / 8; }
    template <class Out, class Bits> static void write_bits(Out& out, const Bits& bits)
    {
        for (std::size_t begin = 0; begin < Count; begin += 8) {
            unsigned byte = 0;
            for (std::size_t i = 0; i < 8 && begin + i < Count; ++i)
                byte |= (bits.test(begin + i) ? 0x80u : 0u) >> i;
            out.number(static_cast<std::uint8_t>(byte));
        }
    }
    template <class In, class Bits> static void read_bits(In& in, Bits& bits)
    {
        for (std::size_t begin = 0; begin < Count; begin += 8) {
            const std::size_t position = in.position();
            const unsigned byte = in.template number<std::uint8_t>();
            for (std::size_t i = 0; i < 8; ++i)
                if (byte & (0x80u >> i)) {
                    if (begin + i >= Count)
                        in.fail(read_error_kind::bad_value, position);
                    bits.set(begin + i);
                }
        }
    }
};

// A byte 0 or 1, and then the value.
template <class Optional, class T> struct optional_codec {
    static constexpr std::size_t smallest() noexcept { return 1; }
    template <class Out> static void write(Out& out, const Optional& value)
    {
        const bool exists = static_cast<bool>(value);
        out.write(exists);
        if (exists)
            out.write(static_cast<const T&>(*value));
    }
    template <class In> static Optional read(In& in)
    {
        if (!in.template read<bool>())
            return Optional();
        return Optional(in.template read<T>());
    }
};

template <class... Ts> constexpr std::size_t sum_of_smallest() { return (std::size_t{0} + ... + detail::smallest_size<Ts>()); }

} // namespace detail

// ---- text ----

template <> struct codec<std::string> : detail::text_codec {
    template <class In> static std::string read(In& in) { return std::string(detail::read_characters(in)); }
};
// Views can only be written. Read a std::string instead.
template <> struct codec<std::string_view> : detail::text_codec {};
template <> struct codec<text_view> : detail::text_codec {};
template <std::size_t Capacity> struct codec<fixed_text<Capacity>> : detail::text_codec {
    template <class In> static fixed_text<Capacity> read(In& in)
    {
        const std::size_t begin = in.position();
        const std::string_view text = detail::read_characters(in);
        if (text.size() > Capacity)
            in.fail(read_error_kind::bad_count, begin);
        fixed_text<Capacity> result;
        result.append(text);
        return result;
    }
};

// ---- arrays and sets of this library ----

template <class T> struct codec<slice<T>> : detail::sequence_codec<std::remove_const_t<T>> { // can only be written
    template <class Out> static void write(Out& out, slice<T> value) { codec::write_sequence(out, value.data(), value.size()); }
};
template <class T> struct codec<growing_array<T>> : detail::sequence_codec<T> {
    template <class Out> static void write(Out& out, const growing_array<T>& value) { codec::write_sequence(out, value.data(), value.size()); }
    template <class In> static growing_array<T> read(In& in) { return codec::read_sequence(in); }
};
template <class T> struct codec<heap_array<T>> : detail::sequence_codec<T> {
    template <class Out> static void write(Out& out, const heap_array<T>& value) { codec::write_sequence(out, value.data(), value.size()); }
    template <class In> static heap_array<T> read(In& in)
    {
        growing_array<T> elements = codec::read_sequence(in, 2);
        return heap_array<T>(moving(elements));
    }
};
template <class T, class Less> struct codec<sorted_set<T, Less>> : detail::sequence_codec<T> {
    template <class Out> static void write(Out& out, const sorted_set<T, Less>& value) { codec::write_sequence(out, value.data(), value.size()); }
    /// The values must be in the order of the set.
    template <class In> static sorted_set<T, Less> read(In& in)
    {
        const std::size_t begin = in.position();
        growing_array<T> values = codec::read_sequence(in);
        const Less less{};
        for (std::size_t i = 1; i < values.size(); ++i)
            if (!static_cast<bool>(std::invoke(less, std::as_const(values)[i - 1], std::as_const(values)[i])))
                in.fail(read_error_kind::bad_value, begin);
        return sorted_set<T, Less>::from(std::move(values));
    }
};
template <class T, std::size_t Count> struct codec<fixed_array<T, Count>> {
    static constexpr std::size_t smallest() { return Count * detail::smallest_size<T>(); }
    template <class Out> static void write(Out& out, const fixed_array<T, Count>& value) { out.elements(value.data(), Count); }
    template <class In> static fixed_array<T, Count> read(In& in)
    {
        if constexpr (Count == 0) {
            return {};
        } else if constexpr (std::is_default_constructible_v<T> && std::is_move_assignable_v<T>) {
            fixed_array<T, Count> result;
            for (T& each : result)
                each = in.template read<T>();
            return result;
        } else {
            return [&]<std::size_t... Positions>(std::index_sequence<Positions...>) {
                return fixed_array<T, Count>{(static_cast<void>(Positions), in.template read<T>())...};
            }(std::make_index_sequence<Count>{});
        }
    }
};
template <std::size_t Count> struct codec<bit_set<Count>> : detail::bits_codec<Count> {
    template <class Out> static void write(Out& out, const bit_set<Count>& value) { codec::write_bits(out, value); }
    template <class In> static bit_set<Count> read(In& in)
    {
        bit_set<Count> result;
        codec::read_bits(in, result);
        return result;
    }
};

// ---- small types of this library ----

template <> struct codec<nothing> {
    static constexpr std::size_t smallest() noexcept { return 0; }
    template <class Out> static void write(Out&, const nothing&) {}
    template <class In> static nothing read(In&) { return {}; }
};
template <class T>
    requires(!std::is_reference_v<T>)
struct codec<optional<T>> : detail::optional_codec<optional<T>, T> {};
template <class T, class Rule> struct codec<compact_optional<T, Rule>> : detail::optional_codec<compact_optional<T, Rule>, T> {
    template <class In> static compact_optional<T, Rule> read(In& in)
    {
        const std::size_t begin = in.position();
        const bool exists = in.template read<bool>();
        if (!exists)
            return none;
        compact_optional<T, Rule> result(in.template read<T>());
        if (!result.has_value()) // a value that means "empty" is never written
            in.fail(read_error_kind::bad_value, begin);
        return result;
    }
};
template <class... Ts> struct codec<tuple<Ts...>> {
    static constexpr std::size_t smallest() { return detail::sum_of_smallest<Ts...>(); }
    template <class Out> static void write(Out& out, const tuple<Ts...>& value)
    {
        kit::for_each(value, [&](const auto& each) { out.write(each); });
    }
    template <class In> static tuple<Ts...> read(In& in) // the braces keep the order of the elements
    {
        static_cast<void>(in);
        return tuple<Ts...>{in.template read<Ts>()...};
    }
};
template <class... Ts> struct codec<variant<Ts...>> {
private:
    using number = std::conditional_t<(sizeof...(Ts) <= 256), std::uint8_t, std::uint16_t>;

public:
    static constexpr std::size_t smallest() noexcept { return sizeof(number); }
    template <class Out> static void write(Out& out, const variant<Ts...>& value)
    {
        if (value.is_valueless())
            throw write_error("kit: a variant without a value cannot be written");
        out.number(static_cast<number>(value.position()));
        detail::with_position<0, sizeof...(Ts)>(value.position(), [&](auto position) { out.write(value.template raw<position>()); });
    }
    template <class In> static variant<Ts...> read(In& in)
    {
        const std::size_t begin = in.position();
        const std::size_t chosen = in.template number<number>();
        if (chosen >= sizeof...(Ts))
            in.fail(read_error_kind::bad_alternative, begin);
        return detail::with_position<0, sizeof...(Ts)>(chosen, [&](auto position) {
            return variant<Ts...>(std::in_place_index<position>, in.template read<type_at<position, type_list<Ts...>>>());
        });
    }
};
template <class... Ts> struct codec<sparse_record<Ts...>> {
    static constexpr std::size_t smallest() noexcept { return (sizeof...(Ts) + 7) / 8; }
    template <class Out> static void write(Out& out, const sparse_record<Ts...>& value)
    {
        out.write(value.existing());
        value.for_each([&](const auto& each) { out.write(each); });
    }
    template <class In> static sparse_record<Ts...> read(In& in)
    {
        const std::size_t begin = in.position();
        const auto exists = in.template read<bit_set<sizeof...(Ts)>>();
        std::size_t memory = 0;
        std::size_t place = 0;
        detail::run({(memory += exists.test(place++) ? sizeof(Ts) : 0, true)..., true});
        in.take_memory(1, memory, begin);
        return sparse_record<Ts...>::build([&](auto position) { return exists.test(position); },
                                           [&](auto position) { return in.template read<type_at<position, type_list<Ts...>>>(); });
    }
};
template <class T>
    requires strong_type<T>
struct codec<T> {
    static_assert(has_tag<T, serializable>, "this strong type cannot be stored: it does not have the tag kit::serializable");
    using stored = typename T::stored_type;
    static constexpr std::size_t smallest() { return detail::smallest_size<stored>(); }
    template <class Out> static void write(Out& out, const T& value) { out.write(value.value()); }
    template <class In> static T read(In& in) { return T(in.template read<stored>()); }
};

// ---- writing ----

/// The number of bytes that the value needs. Throws write_error if a count does not fit into the format.
template <format_options Options = format_options{}, class T> std::size_t byte_size(const T& value)
{
    detail::counting_output<Options> out;
    out.write(value);
    return out.size();
}
/// The value as bytes. The memory has exactly the needed size.
template <format_options Options = format_options{}, class T> heap_array<std::byte> to_bytes(const T& value)
{
    heap_array<std::byte> result = heap_array<std::byte>::open(kit::byte_size<Options>(value));
    detail::memory_output<Options> out(result.data());
    out.write(value);
    return result;
}
/// Writes into this memory and returns the number of bytes. If it is too small, the result is empty and nothing was written.
template <format_options Options = format_options{}, class T> optional<std::size_t> write_bytes(slice<std::byte> buffer, const T& value)
{
    const std::size_t size = kit::byte_size<Options>(value);
    if (size > buffer.size())
        return none;
    detail::memory_output<Options> out(buffer.data());
    out.write(value);
    return size;
}
/// Adds the bytes of the value at the end. The value can be a part of the array. If something throws, the array is unchanged.
template <format_options Options = format_options{}, class T> void append_bytes(growing_array<std::byte>& target, const T& value)
{
    const heap_array<std::byte> bytes = kit::to_bytes<Options>(value);
    target.append(bytes.all());
}

// ---- reading ----

/// Reads several values one after the other. The data must live as long as the reader.
template <format_options Options = format_options{}> class byte_reader {
    slice<const std::byte> data_;
    std::size_t position_ = 0;
    read_limits limits_;

public:
    explicit byte_reader(slice<const std::byte> data, read_limits limits = {}) noexcept : data_(data), limits_(limits) {}

    /// The next value. Throws read_error, or what the types throw. The reader then still stands in front of this value. The limits hold for
    /// each value anew.
    template <class T> T read()
    {
        detail::input<Options> in(data_, position_, limits_);
        T result = in.template read<T>();
        position_ = in.position();
        return result;
    }
    /// The bytes that were not read yet.
    std::size_t remaining() const noexcept { return data_.size() - position_; }
    std::size_t position() const noexcept { return position_; }
    /// Throws a read_error with the kind bytes_left if there are any.
    void expect_end() const
    {
        if (remaining() != 0)
            throw read_error(read_failure{read_error_kind::bytes_left, position_});
    }
};

/// Reads one value that must use all bytes. Throws read_error. To replace an object, assign the result: if the data is wrong, the old
/// value is still there.
template <class T, format_options Options = format_options{}> T from_bytes(slice<const std::byte> data, read_limits limits = {})
{
    byte_reader<Options> reader(data, limits);
    T result = reader.template read<T>();
    reader.expect_end();
    return result;
}

/// The value, or the reason why there is none.
template <class T> struct read_result {
    optional<T> value;
    read_failure failure;
    explicit operator bool() const noexcept { return value.has_value(); }
};
/// Like from_bytes, but wrong data is no exception. Lack of memory still is.
template <class T, format_options Options = format_options{}> read_result<T> try_from_bytes(slice<const std::byte> data, read_limits limits = {})
{
    try {
        return read_result<T>{optional<T>(kit::from_bytes<T, Options>(data, limits)), {}};
    } catch (const read_error& error) {
        return read_result<T>{none, error.failure()};
    }
}

} // namespace kit

#endif
