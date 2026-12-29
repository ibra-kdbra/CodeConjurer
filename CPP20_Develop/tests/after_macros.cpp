// The headers have to work after system headers that define such macros. Those of the standard library come first, they are not the subject.
#include <algorithm>
#include <any>
#include <array>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <compare>
#include <concepts>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <initializer_list>
#include <ios>
#include <iosfwd>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <ostream>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <version>
#if __has_include(<format>)
#include <format>
#endif

#define near
#define far
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define ERROR 0
#define small char
#define interface struct
#define IN
#define OUT
#define major(x) x
#define minor(x) x

#include "all_headers.hpp"

KIT_ENUM(Macros, int, One, Two);

// Uses what only exists as a template, so that its content is compiled, too.
std::size_t use_after_macros()
{
    kit::growing_array<int> numbers(3, 1, 2);
    numbers.append(numbers.all());
    kit::sorted_set<int> sorted(numbers.all());
    const auto bytes = kit::to_bytes(sorted);
    const auto back = kit::from_bytes<kit::sorted_set<int>>(bytes);
    const kit::variant<int, char> value('c');
    std::ostringstream out;
    out << value << kit::tuple(1, 2) << kit::describe(Macros::Two) << kit::concat(*kit::largest(back.all()));
    return out.str().size();
}
