#pragma once // C++
#include <vector>
namespace a::b {
template <typename T, int N = 4>
class Box final : public Base<T> {
public:
	explicit Box(T&& v) noexcept : v_{std::move(v)} {}
	auto operator<=>(const Box&) const = default;
	[[nodiscard]] constexpr bool empty() const { return not v_; }
private:
	T v_;
};
}  // namespace
auto raw = R"x(a "quoted" )"
// not a comment)x"sv + u8R"(\)";
auto t = 5min + 12_km + 1'000uz + 0x1p-2f + "s"s + 'c'_c;
int main() {
	auto f = [&](auto... xs) -> int { return (xs + ...); };
	(obj.*member)(1, 2); (ptr->*member)();
	co_await f<int>(3); delete[] p;
	if (a <= b and c != d) throw std::runtime_error{"x"};
}
auto bad = R"y(no end )x";
