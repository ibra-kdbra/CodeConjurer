#ifndef JSONCONVERTER_VALUE_HPP
#define JSONCONVERTER_VALUE_HPP

#include <jsonconverter/detail/traits.hpp>
#include <jsonconverter/error.hpp>
#include <jsonconverter/export.hpp>
#include <jsonconverter/text_view.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace jsonconverter {

class Member;

namespace detail {
class NameIndex;
}

enum class Kind : unsigned char { null, boolean, integer, floating, string, array, object };

/// "null", "boolean", "integer", "floating point number", "string", "array" or "object".
JSONCONVERTER_API std::string_view to_string(Kind kind) noexcept;

/// One JSON value of any kind.
///
/// Integers from -2^63 to 2^64-1 are exact; other numbers are doubles. The two kinds of numbers
/// are kept apart, so 1.0 is written as 1.0 again, although it equals 1.
///
/// A moved-from value is null. Copying, comparing and destroying need no stack, however deep the
/// value is nested. Different values may be used in different threads, and one value may be read
/// by several threads as long as none changes it.
class JSONCONVERTER_API Value {
public:
    /// null
    Value() noexcept = default;

    /// From bool, every integer type up to 64 bits, float, double, nullptr, a literal,
    /// std::string, std::string_view, Array and Object. Characters (char) and pointers do not
    /// compile. A null `const char*` throws an Error.
    template <class T, std::enable_if_t<detail::is_simple_source<T>, int> = 0>
    Value(T source);

    /// From a standard container: an object if it maps texts to values, otherwise an array.
    template <class T, std::enable_if_t<detail::is_container<T>, int> = 0>
    Value(const T& items);

    Value(const Value& other);
    Value(Value&& other) noexcept : tag_(other.tag_), data_(other.data_) { other.tag_ = Tag::null; }
    ~Value() {
        if (tag_ >= Tag::string) {
            release();
        }
    }

    /// `other` may be a part of this value: `document = document["part"]`.
    Value& operator=(const Value& other);
    Value& operator=(Value&& other) noexcept;

    friend void swap(Value& left, Value& right) noexcept {
        std::swap(left.tag_, right.tag_);
        std::swap(left.data_, right.data_);
    }

    // ---- Which kind is it?

    Kind kind() const noexcept;
    bool is_null() const noexcept { return tag_ == Tag::null; }
    bool is_boolean() const noexcept { return tag_ == Tag::boolean; }
    bool is_integer() const noexcept { return tag_ == Tag::integer || tag_ == Tag::large_integer; }
    bool is_floating() const noexcept { return tag_ == Tag::floating; }
    bool is_number() const noexcept { return is_integer() || is_floating(); }
    bool is_string() const noexcept { return tag_ == Tag::string; }
    bool is_array() const noexcept { return tag_ == Tag::array; }
    bool is_object() const noexcept { return tag_ == Tag::object; }

    // ---- Reading this value as a C++ type
    //
    // T is bool, an integer type, float, double, std::string, std::string_view (which refers to
    // the string inside this value), Array, Object or Value. An integer type also takes a
    // floating point number without a fraction. Nothing else is converted; null is only null.
    // A std::string_view of a temporary value does not compile, because it would outlive the text.

    /// The value, or an Error: wrong_kind, not_an_integer or does_not_fit.
    template <class T, std::enable_if_t<detail::is_target<T>, int> = 0>
    T as() const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void as() const&& = delete;

    /// The value, or `fallback` where as<T>() would throw.
    template <class T, std::enable_if_t<detail::is_target<detail::Target<T>>, int> = 0>
    detail::Target<T> as_or(T fallback) const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void as_or(T fallback) const&& = delete;

    /// The value, or nothing where as<T>() would throw.
    template <class T, std::enable_if_t<detail::is_target<T>, int> = 0>
    std::optional<T> try_as() const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void try_as() const&& = delete;

    // References to the content, to read it without a copy or to change it. On a temporary they
    // return the content itself, so `for (auto& item : read(text).as_array())` is safe.
    const std::string& as_string() const&;
    std::string& as_string() &;
    std::string as_string() &&;
    const Array& as_array() const&;
    Array& as_array() &;
    Array as_array() &&;
    const Object& as_object() const&;
    Object& as_object() &;
    Object as_object() &&;

    // ---- Members of an object and items of an array

    /// The number of items or members; wrong_kind for anything but arrays and objects.
    std::size_t size() const;
    bool empty() const { return size() == 0; }
    bool contains(TextView name) const noexcept { return find(name) != nullptr; }

    /// The member or item, or an Error: wrong_kind, no_such_member or no_such_item.
    const Value& at(TextView name) const&;
    Value& at(TextView name) &;
    Value at(TextView name) &&;
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value& at(I index) const& {
        return item(detail::Index(index));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& at(I index) & {
        return const_cast<Value&>(item(detail::Index(index)));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value at(I index) && {
        return std::move(const_cast<Value&>(item(detail::Index(index))));
    }

    /// The member or item, or a null pointer if there is none or if this value has another kind.
    const Value* find(TextView name) const& noexcept;
    Value* find(TextView name) & noexcept;
    void find(TextView name) && = delete;
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value* find(I index) const& noexcept {
        return find_item(detail::Index(index));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value* find(I index) & noexcept {
        return const_cast<Value*>(find_item(detail::Index(index)));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    void find(I index) && = delete;

    /// On a value that can be changed, `[name]` adds a missing member with the value null and turns
    /// null into an object first. On a constant value it is the same as at(name). References to
    /// other members stay valid, so `document["new"] = document["old"]` works.
    Value& operator[](TextView name) &;
    const Value& operator[](TextView name) const& { return at(name); }
    Value operator[](TextView name) && { return std::move(*this).at(name); }

    /// `[index]` is the same as at(index); it never makes an array longer.
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value& operator[](I index) const& {
        return at(index);
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& operator[](I index) & {
        return at(index);
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value operator[](I index) && {
        return std::move(*this).at(index);
    }

    /// Adds an item at the end and returns it. null becomes an array first. References to other
    /// items of this array are no longer valid afterwards.
    Value& append(Value item);

    /// Puts an item in front of the one at `index`; an index equal to size() adds it at the end.
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& insert(I index, Value item) {
        return insert_item(detail::Index(index), std::move(item));
    }

    /// Adds a member, or replaces the value of the member with that name, which keeps its place.
    /// null becomes an object first.
    Value& set(TextView name, Value value);

    /// Removes a member; false if there was none.
    bool erase(TextView name);

    /// Removes an item; no_such_item if there is none.
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    void erase(I index) {
        erase_item(detail::Index(index));
    }

    /// Makes an array or an object empty.
    void clear();

    // ---- Paths (JSON Pointer, RFC 6901)
    //
    // "/tags/0" is the first item of the member "tags", "/a~1b" the member "a/b", "/m~0n" the
    // member "m~n" and "" the whole value. All of these functions throw invalid_path for a text
    // that is no JSON Pointer. An Error names the part of the path that failed in Error::path().

    const Value& at_path(TextView path) const&;
    Value& at_path(TextView path) &;
    Value at_path(TextView path) &&;

    /// A null pointer if there is no such value.
    const Value* find_path(TextView path) const&;
    Value* find_path(TextView path) &;
    void find_path(TextView path) && = delete;

    /// as<T>() of the value at the path. The error names the path: "/user/born: expected string,
    /// found integer".
    template <class T, std::enable_if_t<detail::is_target<T>, int> = 0>
    T get(TextView path) const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void get(TextView path) const&& = delete;

    /// `fallback` if there is no such value or if as<T>() would throw.
    template <class T, std::enable_if_t<detail::is_target<detail::Target<T>>, int> = 0>
    detail::Target<T> get_or(TextView path, T fallback) const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void get_or(TextView path, T fallback) const&& = delete;

    /// Nothing if there is no such value or if as<T>() would throw.
    template <class T, std::enable_if_t<detail::is_target<T>, int> = 0>
    std::optional<T> try_get(TextView path) const&;
    template <class T, std::enable_if_t<detail::is_view<T>, int> = 0>
    void try_get(TextView path) const&& = delete;

    /// Replaces an existing value, adds a member to an object, or adds an item at the end of an
    /// array if the last part of the path is "-". Everything before the last part must exist.
    Value& set_path(TextView path, Value value);

    /// Removes a member or an item and returns it. The path "" leaves null behind.
    Value remove_path(TextView path);

    /// Equal data: the order of members does not matter, 1 equals 1.0, and integers are compared
    /// with floating point numbers exactly. As in C++, not-a-number does not equal itself.
    friend JSONCONVERTER_API bool operator==(const Value& left, const Value& right);
    friend bool operator!=(const Value& left, const Value& right) { return !(left == right); }

private:
    // The order matters: everything from `string` on owns memory.
    enum class Tag : unsigned char { null, boolean, integer, large_integer, floating, string, array, object };
    union Data {
        std::int64_t integer;
        std::uint64_t large_integer;  // only for values above 2^63-1
        double floating;
        bool boolean;
        std::string* string;
        Array* array;
        Object* object;
    };

    void release() noexcept;
    void hold(std::string text);
    void hold(Array items);
    void hold(Object members);
    [[noreturn]] void refuse_kind(std::string_view wanted) const;
    [[noreturn]] void refuse(detail::Fit fit, std::string_view wanted, const TextView* path) const;
    const Value* find_item(detail::Index index) const noexcept;
    const Value& item(detail::Index index) const;
    Value& insert_item(detail::Index index, Value item);
    void erase_item(detail::Index index);

    detail::Fit fit(std::int64_t& out) const noexcept;
    detail::Fit fit(std::uint64_t& out) const noexcept;
    template <class T>
    detail::Fit read_as(T& out) const;

    Tag tag_ = Tag::null;
    Data data_{};
};

/// The items of an array, in order.
class JSONCONVERTER_API Array {
public:
    using value_type = Value;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference = Value&;
    using const_reference = const Value&;
    using iterator = Value*;
    using const_iterator = const Value*;

    // Without a constructor from a braced list: Array{other} is a copy with every compiler.
    // array({...}) makes an array from its items.
    Array() noexcept = default;
    Array(const Array&) = default;
    Array(Array&& other) noexcept : items_(std::exchange(other.items_, {})) {}
    Array& operator=(const Array& other) { return *this = Array(other); }
    Array& operator=(Array&& other) noexcept {
        // By way of a third array, because `other` may be a part of an item of this one.
        Array taken(std::move(other));
        items_.swap(taken.items_);
        return *this;
    }
    ~Array() = default;

    std::size_t size() const noexcept { return items_.size(); }
    bool empty() const noexcept { return items_.empty(); }
    iterator begin() noexcept { return items_.data(); }
    iterator end() noexcept { return items_.data() + items_.size(); }
    const_iterator begin() const noexcept { return items_.data(); }
    const_iterator end() const noexcept { return items_.data() + items_.size(); }

    /// The item, or an Error (no_such_item).
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value& at(I index) const {
        return item(detail::Index(index));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& at(I index) {
        return const_cast<Value&>(item(detail::Index(index)));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value& operator[](I index) const {
        return at(index);
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& operator[](I index) {
        return at(index);
    }

    /// The item, or a null pointer.
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    const Value* find(I index) const noexcept {
        return find_item(detail::Index(index));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value* find(I index) noexcept {
        return const_cast<Value*>(find_item(detail::Index(index)));
    }

    Value& append(Value item) { return items_.emplace_back(std::move(item)); }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    Value& insert(I index, Value item) {
        return insert_item(detail::Index(index), std::move(item));
    }
    template <class I, std::enable_if_t<detail::is_integer<I>, int> = 0>
    void erase(I index) {
        erase_item(detail::Index(index));
    }
    void clear() noexcept { items_.clear(); }
    void reserve(std::size_t count) { items_.reserve(count); }

    friend JSONCONVERTER_API bool operator==(const Array& left, const Array& right);
    friend bool operator!=(const Array& left, const Array& right) { return !(left == right); }

private:
    friend class Value;

    const Value* find_item(detail::Index index) const noexcept;
    const Value& item(detail::Index index) const;
    Value& insert_item(detail::Index index, Value item);
    void erase_item(detail::Index index);

    std::vector<Value> items_;
};

/// One member of an object. The name is fixed; the value can be changed.
/// `for (auto& [name, value] : object)` takes both apart.
class JSONCONVERTER_API Member {
public:
    Member(TextView name, Value value) : name_(name.view()), value_(std::move(value)) {}

    const std::string& name() const noexcept { return name_; }
    const Value& value() const noexcept { return value_; }
    Value& value() noexcept { return value_; }

    template <std::size_t I>
    decltype(auto) get() const& noexcept {
        if constexpr (I == 0) {
            return (name_);
        } else {
            return (value_);
        }
    }
    template <std::size_t I>
    decltype(auto) get() & noexcept {
        if constexpr (I == 0) {
            return std::as_const(name_);
        } else {
            return (value_);
        }
    }
    template <std::size_t I>
    decltype(auto) get() && noexcept {
        if constexpr (I == 0) {
            return std::move(std::as_const(name_));
        } else {
            return std::move(value_);
        }
    }

private:
    friend class Object;
    struct TakeName {};
    Member(TakeName, std::string&& name) noexcept : name_(std::move(name)) {}

    std::string name_;
    Value value_;
};

/// The members of an object, in the order in which they were added.
///
/// Adding a member leaves references to the other members valid. Looking up a name takes a time
/// that depends on the length of the name, not on the number of members, whatever the names are.
class JSONCONVERTER_API Object {
    template <class M>
    class Iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = Member;
        using difference_type = std::ptrdiff_t;
        using pointer = M*;
        using reference = M&;

        Iterator() noexcept = default;
        // From the changing form to the reading form.
        template <class Other, std::enable_if_t<std::is_same_v<const Other, M>, int> = 0>
        Iterator(const Iterator<Other>& other) noexcept : place_(other.place_) {}

        reference operator*() const noexcept { return **place_; }
        pointer operator->() const noexcept { return place_->get(); }
        Iterator& operator++() noexcept {
            ++place_;
            return *this;
        }
        Iterator operator++(int) noexcept { return Iterator(place_++); }
        Iterator& operator--() noexcept {
            --place_;
            return *this;
        }
        Iterator operator--(int) noexcept { return Iterator(place_--); }
        friend bool operator==(const Iterator& left, const Iterator& right) noexcept { return left.place_ == right.place_; }
        friend bool operator!=(const Iterator& left, const Iterator& right) noexcept { return left.place_ != right.place_; }

    private:
        friend class Object;
        template <class>
        friend class Iterator;
        explicit Iterator(const std::unique_ptr<Member>* place) noexcept : place_(place) {}
        const std::unique_ptr<Member>* place_ = nullptr;
    };

public:
    using value_type = Member;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference = Member&;
    using const_reference = const Member&;
    using iterator = Iterator<Member>;
    using const_iterator = Iterator<const Member>;

    // object({...}) makes an object from its members.
    Object() noexcept;
    Object(const Object& other);
    Object(Object&& other) noexcept;
    Object& operator=(const Object& other);
    Object& operator=(Object&& other) noexcept;
    ~Object();

    std::size_t size() const noexcept { return members_.size(); }
    bool empty() const noexcept { return members_.empty(); }
    iterator begin() noexcept { return iterator(members_.data()); }
    iterator end() noexcept { return iterator(members_.data() + members_.size()); }
    const_iterator begin() const noexcept { return const_iterator(members_.data()); }
    const_iterator end() const noexcept { return const_iterator(members_.data() + members_.size()); }

    bool contains(TextView name) const noexcept { return find(name) != nullptr; }

    /// The value of the member, or an Error (no_such_member).
    const Value& at(TextView name) const;
    Value& at(TextView name);

    /// The value of the member, or a null pointer.
    const Value* find(TextView name) const noexcept;
    Value* find(TextView name) noexcept;

    /// Adds a missing member with the value null; on a constant object the same as at(name).
    Value& operator[](TextView name);
    const Value& operator[](TextView name) const { return at(name); }

    /// Adds a member, or replaces the value of the member with that name, which keeps its place.
    Value& set(TextView name, Value value);

    /// Removes a member; false if there was none. The members behind it move up, so to remove many
    /// from a large object use erase_if, which does it in one go.
    bool erase(TextView name);

    /// Removes all members for which `test(const Member&)` is true, and returns their number.
    template <class Test>
    std::size_t erase_if(Test test);

    void clear() noexcept;
    void reserve(std::size_t count) { members_.reserve(count); }

    friend JSONCONVERTER_API bool operator==(const Object& left, const Object& right);
    friend bool operator!=(const Object& left, const Object& right) { return !(left == right); }

private:
    friend class Value;
    friend class Parser;

    Member* find_member(std::string_view name) const noexcept;
    Member& add_member(std::string&& name);
    void drop_empty_places() noexcept;

    // Each member has its own block of memory; that keeps references valid while others are added.
    std::vector<std::unique_ptr<Member>> members_;
    std::unique_ptr<detail::NameIndex> index_;  // only for objects with many members
};

/// An array with the given items: `array({1, "two", nullptr})`.
JSONCONVERTER_API Value array(std::initializer_list<Value> items = {});

/// An object with the given members: `object({{"name", "Ada"}, {"born", 1815}})`.
/// A name that occurs twice is an Error (repeated_name).
JSONCONVERTER_API Value object(std::initializer_list<Member> members = {});

/// One part of a JSON Pointer: `path_part("a/b")` is "/a~1b".
JSONCONVERTER_API std::string path_part(TextView name);

// ---------------------------------------------------------------------------------------------

template <class T, std::enable_if_t<detail::is_simple_source<T>, int>>
Value::Value(T source) {
    if constexpr (std::is_same_v<T, bool>) {
        tag_ = Tag::boolean;
        data_.boolean = source;
    } else if constexpr (detail::is_integer<T>) {
        constexpr auto largest = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (std::is_unsigned_v<T> && static_cast<std::uint64_t>(source) > largest) {
            tag_ = Tag::large_integer;
            data_.large_integer = static_cast<std::uint64_t>(source);
        } else {
            tag_ = Tag::integer;
            data_.integer = static_cast<std::int64_t>(source);
        }
    } else if constexpr (detail::is_floating<T>) {
        tag_ = Tag::floating;
        data_.floating = static_cast<double>(source);
    } else if constexpr (detail::is_one_of<T, const char*, char*>) {
        hold(std::string(TextView(source).view()));
    } else if constexpr (std::is_same_v<T, std::string_view>) {
        hold(std::string(source));
    } else if constexpr (detail::is_one_of<T, std::string, Array, Object>) {
        hold(std::move(source));
    }
}

template <class T, std::enable_if_t<detail::is_container<T>, int>>
Value::Value(const T& items) {
    if constexpr (detail::IsDictionary<T>::value) {
        Object members;
        for (const auto& [name, value] : items) {
            if constexpr (std::is_convertible_v<decltype(name), const char*>) {
                members.set(static_cast<const char*>(name), Value(value));
            } else {
                members.set(static_cast<std::string_view>(name), Value(value));
            }
        }
        hold(std::move(members));
    } else {
        Array list;
        for (const auto& item : items) {
            list.append(Value(static_cast<const typename T::value_type&>(item)));
        }
        hold(std::move(list));
    }
}

template <class T>
detail::Fit Value::read_as(T& out) const {
    using detail::Fit;
    if constexpr (detail::is_integer<T>) {
        std::conditional_t<std::is_signed_v<T>, std::int64_t, std::uint64_t> number = 0;
        if (const Fit result = fit(number); result != Fit::yes) {
            return result;
        }
        if (number < std::numeric_limits<T>::min() || number > std::numeric_limits<T>::max()) {
            return Fit::does_not_fit;
        }
        out = static_cast<T>(number);
        return Fit::yes;
    } else if constexpr (detail::is_floating<T>) {
        double number = 0;
        if (is_floating()) {
            number = data_.floating;
        } else if (tag_ == Tag::integer) {
            number = static_cast<double>(data_.integer);
        } else if (tag_ == Tag::large_integer) {
            number = static_cast<double>(data_.large_integer);
        } else {
            return Fit::wrong_kind;
        }
        if constexpr (std::is_same_v<T, float>) {
            // Everything below `limit` rounds to the largest float; the text 3.4028235e38 is such a
            // case. The conversion itself is only defined up to the largest float.
            constexpr double largest = std::numeric_limits<float>::max();
            constexpr double limit = 0x1.ffffffp+127;
            const double magnitude = number < 0 ? -number : number;
            if (magnitude > largest && magnitude <= std::numeric_limits<double>::max()) {
                if (magnitude >= limit) {
                    return Fit::does_not_fit;
                }
                number = number < 0 ? -largest : largest;
            }
        }
        out = static_cast<T>(number);
        return Fit::yes;
    } else if constexpr (std::is_same_v<T, Value>) {
        out = *this;
        return Fit::yes;
    } else if constexpr (std::is_same_v<T, bool>) {
        if (!is_boolean()) {
            return Fit::wrong_kind;
        }
        out = data_.boolean;
        return Fit::yes;
    } else if constexpr (std::is_same_v<T, Array>) {
        if (!is_array()) {
            return Fit::wrong_kind;
        }
        out = *data_.array;
        return Fit::yes;
    } else if constexpr (std::is_same_v<T, Object>) {
        if (!is_object()) {
            return Fit::wrong_kind;
        }
        out = *data_.object;
        return Fit::yes;
    } else {
        if (!is_string()) {
            return Fit::wrong_kind;
        }
        out = *data_.string;
        return Fit::yes;
    }
}

template <class T, std::enable_if_t<detail::is_target<T>, int>>
T Value::as() const& {
    T result{};
    if (const detail::Fit fit = read_as(result); fit != detail::Fit::yes) {
        refuse(fit, detail::target_name<T>(), nullptr);
    }
    return result;
}

template <class T, std::enable_if_t<detail::is_target<detail::Target<T>>, int>>
detail::Target<T> Value::as_or(T fallback) const& {
    detail::Target<T> result{};
    return read_as(result) == detail::Fit::yes ? result : detail::Target<T>(std::move(fallback));
}

template <class T, std::enable_if_t<detail::is_target<T>, int>>
std::optional<T> Value::try_as() const& {
    T result{};
    if (read_as(result) != detail::Fit::yes) {
        return std::nullopt;
    }
    return std::optional<T>(std::move(result));
}

template <class T, std::enable_if_t<detail::is_target<T>, int>>
T Value::get(TextView path) const& {
    const Value& value = at_path(path);
    T result{};
    if (const detail::Fit fit = value.read_as(result); fit != detail::Fit::yes) {
        value.refuse(fit, detail::target_name<T>(), &path);
    }
    return result;
}

template <class T, std::enable_if_t<detail::is_target<detail::Target<T>>, int>>
detail::Target<T> Value::get_or(TextView path, T fallback) const& {
    const Value* value = find_path(path);
    return value != nullptr ? value->as_or(std::move(fallback)) : detail::Target<T>(std::move(fallback));
}

template <class T, std::enable_if_t<detail::is_target<T>, int>>
std::optional<T> Value::try_get(TextView path) const& {
    const Value* value = find_path(path);
    return value != nullptr ? value->try_as<T>() : std::nullopt;
}

template <class Test>
std::size_t Object::erase_if(Test test) {
    const std::size_t before = members_.size();
    try {
        for (std::unique_ptr<Member>& member : members_) {
            if (test(std::as_const(*member))) {
                member.reset();
            }
        }
    } catch (...) {
        drop_empty_places();
        throw;
    }
    drop_empty_places();
    return before - members_.size();
}

}  // namespace jsonconverter

template <>
struct std::tuple_size<jsonconverter::Member> : std::integral_constant<std::size_t, 2> {};
template <>
struct std::tuple_element<0, jsonconverter::Member> {
    using type = const std::string;
};
template <>
struct std::tuple_element<1, jsonconverter::Member> {
    using type = jsonconverter::Value;
};

#endif
