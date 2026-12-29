// Text without needless copies:
//
//   text_view              a view of characters that knows whether a zero byte follows
//   fixed_text<Capacity>   text inside of an object, which can also be a template argument
//   number(...)            a number as text, in any base
//   concat(...)            several parts as one text; nothing is written before the length is known
//   join(separator, ...)   the same with a separator between the parts
//
// Everything works at compile time and at run time.
#ifndef KIT_TEXT_HPP
#define KIT_TEXT_HPP

#include "check.hpp"
#include "detail/range_box.hpp"
#include "forward.hpp"
#include "slice.hpp"

#include <compare>
#include <concepts>
#include <cstddef>
#include <limits>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace kit {

class text_view;

namespace detail {
template <class T>
concept standard_text = std::same_as<T, std::string> || std::same_as<T, std::string_view>;
template <class T>
concept character_range = std::ranges::contiguous_range<const T&> && std::ranges::sized_range<const T&> && !std::is_array_v<T> &&
                          std::same_as<std::ranges::range_value_t<const T&>, char> && !std::same_as<T, text_view>;
} // namespace detail

/// Characters that somebody else owns: an address, a count, and one bit for "a zero byte follows", in the size of a std::string_view.
/// The characters can have any value, also zero.
class text_view {
    const char* data_ = "";
    std::size_t bits_ = 1; // twice the size, plus one if a zero byte follows

    template <std::size_t> friend class fixed_text;
    constexpr text_view(const char* data, std::size_t size, bool terminated) noexcept : data_(data), bits_(size << 1 | (terminated ? 1u : 0u)) {}

public:
    using value_type = char;
    using iterator = const char*;
    using const_iterator = const char*;

    constexpr text_view() noexcept = default;
    /// From a literal. Zero bytes inside of it belong to the text, the one at its end does not.
    template <std::size_t Count>
    constexpr text_view(const char (&literal)[Count]) noexcept
        : text_view(literal, literal[Count - 1] == '\0' ? Count - 1 : Count, literal[Count - 1] == '\0')
    {
    }
    /// A changeable array is mostly a buffer that is not full. Use from_c_string, or the constructor with a count.
    template <std::size_t Count> text_view(char (&buffer)[Count]) = delete;
    /// From a std::string, whose text always ends with a zero byte.
    template <class Text>
        requires std::same_as<Text, std::string>
    constexpr text_view(const Text& text) noexcept : text_view(text.data(), text.size(), true)
    {
    }
    /// From other ranges of characters: std::string_view, slices, arrays, std::vector.
    template <class Text>
        requires(!std::same_as<Text, std::string> && detail::character_range<Text>)
    constexpr text_view(const Text& text) : text_view(std::ranges::data(text), static_cast<std::size_t>(std::ranges::size(text)), false)
    {
    }
    constexpr text_view(const char* data, std::size_t size) noexcept : text_view(data, size, false) {}

    /// All characters before the first zero byte. Contract: the address is not null. Linear time.
    static constexpr text_view from_c_string(const char* text) noexcept
    {
        KIT_EXPECT(text != nullptr, "from_c_string needs an address");
        return text_view(text, std::char_traits<char>::length(text), true);
    }

    constexpr std::size_t size() const noexcept { return bits_ >> 1; }
    constexpr bool empty() const noexcept { return size() == 0; }
    constexpr const char* data() const noexcept { return data_; }
    constexpr const char* begin() const noexcept { return data_; }
    constexpr const char* end() const noexcept { return data_ + size(); }

    /// Is it known that a zero byte follows? If not, there may still be one.
    constexpr bool is_terminated() const noexcept { return (bits_ & 1) != 0; }
    /// For C functions. Contract: is_terminated(). A C function stops at the first zero byte, also at one inside of the text.
    constexpr const char* c_str() const noexcept
    {
        KIT_EXPECT(is_terminated(), "it is not known that a zero byte follows this text");
        return data_;
    }
    /// Calls `function(const char*)`. The text is only copied if no zero byte follows.
    template <class Function> constexpr decltype(auto) with_c_string(Function&& function) const
    {
        if (is_terminated())
            return std::forward<Function>(function)(data_);
        const std::string copy(data_, size());
        return std::forward<Function>(function)(copy.c_str());
    }

    /// The character at this position. Contract: position < size().
    constexpr const char& operator[](std::size_t position) const noexcept
    {
        KIT_EXPECT(position < size(), "the position is outside of the text");
        return data_[position];
    }
    /// The same, but throws std::out_of_range if there is no such character.
    constexpr const char& at(std::size_t position) const
    {
        if (position >= size())
            detail::throw_out_of_range();
        return data_[position];
    }

    /// Parts, as in slice: contract is that there are enough characters, `..._at_most` takes what is there. A part that reaches the end still
    /// knows about the zero byte.
    constexpr text_view first(std::size_t count) const noexcept { return middle(0, count); }
    constexpr text_view without_last(std::size_t count) const noexcept { return first(size() - checked(count)); }
    constexpr text_view last(std::size_t count) const noexcept { return without_first(size() - checked(count)); }
    constexpr text_view without_first(std::size_t count) const noexcept
    {
        return text_view(data_ + checked(count), size() - count, is_terminated());
    }
    constexpr text_view middle(std::size_t position, std::size_t count) const noexcept
    {
        KIT_EXPECT(position <= size() && count <= size() - position, "the text has fewer characters");
        return text_view(data_ + position, count, is_terminated() && position + count == size());
    }
    constexpr text_view first_at_most(std::size_t count) const noexcept { return first(limited(count)); }
    constexpr text_view without_last_at_most(std::size_t count) const noexcept { return without_last(limited(count)); }
    constexpr text_view last_at_most(std::size_t count) const noexcept { return last(limited(count)); }
    constexpr text_view without_first_at_most(std::size_t count) const noexcept { return without_first(limited(count)); }
    constexpr text_view middle_at_most(std::size_t position, std::size_t count) const noexcept
    {
        return without_first_at_most(position).first_at_most(count);
    }

    /// The standard types. The conversion to std::string_view is implicit, a copy has to be asked for.
    constexpr operator std::string_view() const noexcept { return std::string_view(data_, size()); }
    constexpr std::string str() const { return std::string(data_, size()); }

    /// Equal means the same characters. The order is that of the bytes as unsigned numbers. The zero byte behind the text does not count.
    friend constexpr bool operator==(text_view a, text_view b) noexcept { return std::string_view(a) == std::string_view(b); }
    friend constexpr std::strong_ordering operator<=>(text_view a, text_view b) noexcept { return std::string_view(a) <=> std::string_view(b); }
    template <detail::standard_text Text> friend constexpr bool operator==(text_view a, const Text& b) noexcept
    {
        return std::string_view(a) == std::string_view(b);
    }
    template <detail::standard_text Text> friend constexpr std::strong_ordering operator<=>(text_view a, const Text& b) noexcept
    {
        return std::string_view(a) <=> std::string_view(b);
    }

private:
    constexpr std::size_t checked(std::size_t count) const noexcept
    {
        KIT_EXPECT(count <= size(), "the text has fewer characters");
        return count;
    }
    constexpr std::size_t limited(std::size_t count) const noexcept { return count < size() ? count : size(); }
};

/// Up to Capacity characters inside of the object, with a zero byte behind them. All unused characters are zero, so that equal texts are the
/// same template argument: `template <kit::fixed_text Name> struct column;` is used as `column<"age">`.
template <std::size_t Capacity> class fixed_text {
public:
    // A template argument must not have private members. Do not use them directly.
    char characters_[Capacity + 1] = {};
    std::size_t size_ = 0;

    constexpr fixed_text() noexcept = default;
    /// From a literal that fits.
    template <std::size_t Count>
        requires(Count <= Capacity + 1)
    constexpr fixed_text(const char (&literal)[Count]) : fixed_text(text_view(literal))
    {
    }
    /// Copies the text. Throws std::length_error if it is too long.
    constexpr explicit fixed_text(text_view text) { append(text); }

    static constexpr std::size_t capacity() noexcept { return Capacity; }
    constexpr std::size_t size() const noexcept { return size_; }
    constexpr bool empty() const noexcept { return size_ == 0; }
    constexpr const char* data() const noexcept { return characters_; }
    constexpr const char* c_str() const noexcept { return characters_; }
    constexpr std::string str() const { return std::string(characters_, size_); }

    /// Adds text at the end. If it does not fit, std::length_error is thrown and nothing changes. The text can be a part of this one.
    constexpr void append(text_view text)
    {
        if (text.size() > Capacity - size_)
            throw std::length_error("kit: the text is longer than the capacity of the fixed text");
        const std::size_t count = text.size();
        for (std::size_t i = 0; i < count; ++i)
            characters_[size_ + i] = text.data()[i];
        size_ += count;
    }
    constexpr void clear() noexcept
    {
        for (std::size_t i = 0; i < size_; ++i)
            characters_[i] = '\0';
        size_ = 0;
    }

    constexpr text_view view() const noexcept { return text_view(characters_, size_, true); }
    constexpr operator text_view() const noexcept { return view(); }
    constexpr operator std::string_view() const noexcept { return std::string_view(characters_, size_); }

    template <std::size_t Other> friend constexpr bool operator==(const fixed_text& a, const fixed_text<Other>& b) noexcept
    {
        return std::string_view(a) == std::string_view(b);
    }
    template <std::size_t Other> friend constexpr std::strong_ordering operator<=>(const fixed_text& a, const fixed_text<Other>& b) noexcept
    {
        return std::string_view(a) <=> std::string_view(b);
    }
};
template <std::size_t Count> fixed_text(const char (&)[Count]) -> fixed_text<Count - 1>;

/// Comparisons of a fixed text with everything that is a text: literals, text_view, std::string, std::string_view.
template <std::size_t Capacity, class Text>
    requires std::convertible_to<const Text&, text_view>
constexpr bool operator==(const fixed_text<Capacity>& a, const Text& b) noexcept
{
    return a.view() == text_view(b);
}
template <std::size_t Capacity, class Text>
    requires std::convertible_to<const Text&, text_view>
constexpr std::strong_ordering operator<=>(const fixed_text<Capacity>& a, const Text& b) noexcept
{
    return a.view() <=> text_view(b);
}

// ---- numbers ----

namespace detail {

template <class T> inline constexpr bool is_character = false;
template <> inline constexpr bool is_character<char> = true;
template <> inline constexpr bool is_character<wchar_t> = true;
template <> inline constexpr bool is_character<char8_t> = true;
template <> inline constexpr bool is_character<char16_t> = true;
template <> inline constexpr bool is_character<char32_t> = true;

// Every part of a concatenation has these two functions: size() and write(place), which returns the place behind the last character.
template <std::integral T> class number_part {
    using plain = std::conditional_t<std::same_as<T, bool>, unsigned char, T>;
    using magnitude = std::make_unsigned_t<plain>;
    magnitude magnitude_;
    bool negative_;
    unsigned char base_;
    std::size_t digits_;

    static constexpr bool is_negative([[maybe_unused]] plain value) noexcept
    {
        if constexpr (std::is_signed_v<plain>)
            return value < 0;
        else
            return false;
    }

public:
    constexpr number_part(T value, int base, std::size_t digits) noexcept
        : magnitude_(static_cast<magnitude>(value)), negative_(is_negative(static_cast<plain>(value))), base_(static_cast<unsigned char>(base)),
          digits_(1)
    {
        KIT_EXPECT(base >= 2 && base <= 36, "the base of a number must be 2 to 36");
        if (negative_)
            magnitude_ = static_cast<magnitude>(magnitude{} - magnitude_); // also right for the smallest number
        for (magnitude rest = magnitude_; rest >= base_; rest = static_cast<magnitude>(rest / base_))
            ++digits_;
        if (digits_ < digits)
            digits_ = digits;
    }
    constexpr std::size_t size() const noexcept { return digits_ + (negative_ ? 1 : 0); }
    constexpr char* write(char* place) const noexcept
    {
        if (negative_)
            *place++ = '-';
        magnitude rest = magnitude_;
        for (std::size_t i = digits_; i-- > 0; rest = static_cast<magnitude>(rest / base_))
            place[i] = "0123456789abcdefghijklmnopqrstuvwxyz"[rest % base_];
        return place + digits_;
    }
};

class view_part {
    text_view text_;

public:
    constexpr explicit view_part(text_view text) noexcept : text_(text) {}
    constexpr std::size_t size() const noexcept { return text_.size(); }
    constexpr char* write(char* place) const noexcept
    {
        std::char_traits<char>::copy(place, text_.data(), text_.size());
        return place + text_.size();
    }
};
class character_part {
    char character_;

public:
    constexpr explicit character_part(char character) noexcept : character_(character) {}
    static constexpr std::size_t size() noexcept { return 1; }
    constexpr char* write(char* place) const noexcept
    {
        *place = character_;
        return place + 1;
    }
};
// A temporary text moves into the concatenation, so that the concatenation can outlive it.
template <class Text> class owned_part {
    Text text_;

public:
    constexpr explicit owned_part(Text&& text) : text_(std::move(text)) {}
    constexpr std::size_t size() const noexcept { return text_.size(); }
    constexpr char* write(char* place) const { return view_part(text_view(text_)).write(place); }
};
template <class Sum> class referred_sum {
    const Sum* sum_;

public:
    constexpr explicit referred_sum(const Sum& sum) noexcept : sum_(std::addressof(sum)) {}
    constexpr std::size_t size() const { return sum_->size(); }
    constexpr char* write(char* place) const { return sum_->write(place); }
};

template <class T> inline constexpr bool is_number_part = false;
template <class T> inline constexpr bool is_number_part<number_part<T>> = true;
template <class T> inline constexpr bool is_text_sum = false;
template <class... Parts> inline constexpr bool is_text_sum<text_sum<Parts...>> = true;
template <class T> inline constexpr bool is_fixed_text = false;
template <std::size_t Capacity> inline constexpr bool is_fixed_text<fixed_text<Capacity>> = true;
template <class T> struct always_false : std::false_type {};

template <class T> constexpr auto as_part(T&& value)
{
    using plain = std::remove_cvref_t<T>;
    if constexpr (std::same_as<plain, char>) {
        return character_part(value);
    } else if constexpr (std::same_as<plain, bool>) {
        static_assert(always_false<T>::value, "text from bool: write number(value) for 0 and 1, or value ? \"yes\" : \"no\"");
    } else if constexpr (is_character<plain>) {
        static_assert(always_false<T>::value, "text consists of char, this is another character type");
    } else if constexpr (std::integral<plain>) {
        return number_part<plain>(value, 10, 1);
    } else if constexpr (std::floating_point<plain>) {
        static_assert(always_false<T>::value, "text from a floating point number: use std::to_chars or std::format, and pass their text");
    } else if constexpr (is_number_part<plain>) {
        return plain(value);
    } else if constexpr (is_text_sum<plain>) {
        if constexpr (std::is_lvalue_reference_v<T>)
            return referred_sum<plain>(value);
        else
            return plain(std::move(value));
    } else if constexpr (std::same_as<std::decay_t<T>, const char*> && !std::is_array_v<plain>) {
        return view_part(text_view::from_c_string(value));
    } else if constexpr (!std::is_lvalue_reference_v<T> && (std::same_as<plain, std::string> || is_fixed_text<plain>)) {
        return owned_part<plain>(std::move(value));
    } else {
        static_assert(std::is_convertible_v<T, text_view>, "this is no text, no character and no number");
        return view_part(text_view(value));
    }
}
template <class T> using part_of = decltype(detail::as_part(std::declval<T>()));

} // namespace detail

/// A number as a part of a text: in a base from 2 to 36 with small letters, and with leading zeros up to `digits` digits. The sign is
/// not a digit: `number(-5, 10, 3)` is "-005". A `bool` is 0 or 1, a `char` its code.
template <std::integral T> constexpr detail::number_part<T> number(T value, int base = 10, std::size_t digits = 1) noexcept
{
    return detail::number_part<T>(value, base, digits);
}

// ---- several parts ----

namespace detail {
template <std::size_t Position, class Part> struct sum_leaf {
    Part part;
};
template <class Positions, class... Parts> struct sum_leaves;
template <std::size_t... Positions, class... Parts>
struct sum_leaves<std::index_sequence<Positions...>, Parts...> : sum_leaf<Positions, Parts>... {
    // Calls function(part) for each part, in their order.
    template <class Function> constexpr void each(Function&& function) const
    {
        (function(static_cast<const sum_leaf<Positions, Parts>&>(*this).part), ...);
    }
};

template <class Sum> constexpr std::string sum_to_string(const Sum& sum)
{
    std::string result(sum.size(), '\0');
    sum.write(result.data());
    return result;
}
template <class Sum> constexpr std::size_t sum_to_buffer(const Sum& sum, slice<char> buffer)
{
    const std::size_t needed = sum.size();
    if (needed <= buffer.size())
        sum.write(buffer.data());
    return needed;
}
} // namespace detail

/// Several parts that together are one text. Made by `concat` and `join`. Texts with a name are only referred to and must live as long as this
/// object, temporary ones move into it. Nothing is written before one of these functions is called.
template <class... Parts> class text_sum {
    text_view separator_;
    detail::sum_leaves<std::index_sequence_for<Parts...>, Parts...> parts_;

public:
    // For the library.
    constexpr explicit text_sum(std::in_place_t, text_view separator, Parts&&... parts) : separator_(separator), parts_{{std::move(parts)}...} {}

    /// The number of characters. Linear in the number of parts.
    constexpr std::size_t size() const
    {
        std::size_t sum = sizeof...(Parts) > 1 ? separator_.size() * (sizeof...(Parts) - 1) : 0;
        parts_.each([&](const auto& part) { sum += part.size(); });
        return sum;
    }
    /// Writes exactly size() characters and returns the place behind the last one. The memory must not overlap with the parts.
    constexpr char* write(char* place) const
    {
        bool first = true;
        parts_.each([&](const auto& part) {
            if (!first)
                place = detail::view_part(separator_).write(place);
            first = false;
            place = part.write(place);
        });
        return place;
    }
    /// Writes into this memory, without a zero byte behind the text, and returns size(). If the memory is too small, nothing is written.
    constexpr std::size_t write_to(slice<char> buffer) const { return detail::sum_to_buffer(*this, buffer); }
    /// The text as a std::string, which is allocated once.
    constexpr std::string str() const { return detail::sum_to_string(*this); }
};

/// The parts one behind the other: `concat("page ", 3, ' ', name).str()`. A part is a text, a `char`, an integer, a `number(...)`, a C string, or
/// another concatenation.
template <class... Ts> constexpr auto concat(Ts&&... parts)
{
    return text_sum<detail::part_of<Ts>...>(std::in_place, text_view(), detail::as_part(std::forward<Ts>(parts))...);
}
/// The same with a separator between the parts, but not at the ends. The characters of the separator must live as long as the result.
template <class... Ts> constexpr auto join(text_view separator, Ts&&... parts)
{
    return text_sum<detail::part_of<Ts>...>(std::in_place, separator, detail::as_part(std::forward<Ts>(parts))...);
}

/// All elements of a range with a separator between them. Made by `join_all`.
template <class Range> class text_list {
    text_view separator_;
    detail::range_box<Range> elements_;

public:
    constexpr text_list(text_view separator, Range&& elements) : separator_(separator), elements_(std::forward<Range>(elements)) {}
    constexpr std::size_t size() const
    {
        std::size_t sum = 0;
        std::size_t count = 0;
        for (const auto& element : elements_.get()) {
            sum += detail::as_part(element).size();
            ++count;
        }
        return count > 1 ? sum + separator_.size() * (count - 1) : sum;
    }
    constexpr char* write(char* place) const
    {
        bool first = true;
        for (const auto& element : elements_.get()) {
            if (!first)
                place = detail::view_part(separator_).write(place);
            first = false;
            place = detail::as_part(element).write(place);
        }
        return place;
    }
    constexpr std::size_t write_to(slice<char> buffer) const { return detail::sum_to_buffer(*this, buffer); }
    constexpr std::string str() const { return detail::sum_to_string(*this); }
};
namespace detail {
template <class Range> inline constexpr bool is_text_sum<text_list<Range>> = true;
}

/// Joins as many elements as the range has: `join_all(", ", names).str()`. The range is gone through twice.
template <std::ranges::forward_range Range> constexpr text_list<Range> join_all(text_view separator, Range&& elements)
{
    return text_list<Range>(separator, std::forward<Range>(elements));
}

/// At compile time: the text that `make()` returns, in an object of exactly its size.
/// `constexpr auto title = exact_text([] { return concat("version ", 3); });`
template <class Make> consteval auto exact_text(Make)
{
    constexpr std::size_t size = Make{}().size();
    fixed_text<size> result;
    Make{}().write(result.characters_);
    result.size_ = size;
    return result;
}

} // namespace kit

template <> inline constexpr bool std::ranges::enable_borrowed_range<kit::text_view> = true;
template <> inline constexpr bool std::ranges::enable_view<kit::text_view> = true;

#endif
