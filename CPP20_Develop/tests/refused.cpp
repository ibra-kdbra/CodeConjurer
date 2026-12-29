// Lines that the compiler has to refuse. With CASE=0 the right form of every line is compiled, with CASE=n the wrong form of line n.
// REFUSED(n, "text"): the message of the compiler must match this expression. The file refused.cmake reads these lines.
#include <kit/array.hpp>
#include <kit/enums.hpp>
#include <kit/optional.hpp>
#include <kit/record.hpp>
#include <kit/serialize.hpp>
#include <kit/signal.hpp>
#include <kit/strong.hpp>
#include <kit/tuple.hpp>
#include <kit/types.hpp>
#include <kit/variant.hpp>

#include <memory>

#define REFUSED(number, text)

struct Meters : kit::strong<Meters, double, kit::addable, kit::serializable> {
    using strong::strong;
};
struct Seconds : kit::strong<Seconds, double> {
    using strong::strong;
};
KIT_ENUM(Fruit, int, Apple, Pear);

int main()
{
    const Meters way(1);
    const Seconds time(1);

    REFUSED(1, "Seconds")
#if CASE == 1
    static_cast<void>(way == time);
#else
    static_cast<void>(way == Meters(time.value()));
#endif

    REFUSED(2, "double.*Meters")
#if CASE == 2
    const Meters other = 2.5;
#else
    const Meters other = Meters(2.5);
#endif
    static_cast<void>(other);

    REFUSED(3, "operator.")
#if CASE == 3
    static_cast<void>(time + time);
#else
    static_cast<void>(way + way);
#endif

    REFUSED(4, "the position is outside of the list")
#if CASE == 4
    using third = kit::type_at<2, kit::type_list<int, char>>;
#else
    using third = kit::type_at<1, kit::type_list<int, char>>;
#endif
    static_cast<void>(third());

    REFUSED(5, "position_check<3")
#if CASE == 5
    static_cast<void>(kit::get<3>(kit::tuple<int, char, long>()));
#else
    static_cast<void>(kit::get<2>(kit::tuple<int, char, long>()));
#endif

    kit::variant<int, long, Meters> value(5);
    REFUSED(6, "function_for_alternative<.*Meters ?&")
#if CASE == 6
    value.visit([](int) {}, [](long) {});
#else
    value.visit([](int) {}, [](long) {}, [](Meters) {});
#endif

    REFUSED(7, "the functions must have results of the same type")
#if CASE == 7
    static_cast<void>(value.visit([](auto each) { return each; }));
#else
    static_cast<void>(value.visit([](auto each) { return sizeof(each); }));
#endif

    int numbers[] = {1, 2};
#if CASE == 8
    const kit::slice<const int> all(numbers);
#else
    const kit::slice<int> all(numbers);
#endif
    REFUSED(8, "read-only|const-qualified")
    all[0] = 3;

    const kit::growing_array<int> constant(1, 2);
    REFUSED(9, "slice<const int>.*slice<int>")
#if CASE == 9
    const kit::slice<int> part = constant.all();
#else
    const kit::slice<const int> part = constant.all();
#endif
    static_cast<void>(part);

    REFUSED(10, "deleted")
#if CASE == 10
    const kit::optional<const int&> reference(5);
#else
    const kit::optional<const int&> reference(numbers[0]);
#endif
    static_cast<void>(reference);

    REFUSED(11, "depends on the platform")
#if CASE == 11
    static_cast<void>(kit::to_bytes(1.0L));
#else
    static_cast<void>(kit::to_bytes<kit::format_options{.platform_types = true}>(1.0L));
#endif

    REFUSED(12, "it does not have the tag kit::serializable")
#if CASE == 12
    static_cast<void>(kit::to_bytes(time));
#else
    static_cast<void>(kit::to_bytes(way));
#endif

    REFUSED(13, "a type can be in the list only once")
#if CASE == 13
    static_cast<void>(kit::sparse_record<int, char, int>());
#else
    static_cast<void>(kit::sparse_record<int, char, long>());
#endif

    REFUSED(14, "an argument cannot be an rvalue reference")
#if CASE == 14
    kit::signal<Meters&&> event;
#else
    kit::signal<Meters> event;
#endif
    static_cast<void>(event);

    REFUSED(15, "inspectable_enum")
#if CASE == 15
    static_cast<void>(kit::enum_members<std::byte>());
#else
    static_cast<void>(kit::enum_members<Fruit>());
#endif

    kit::growing_array<std::unique_ptr<int>> pointers;
    REFUSED(16, "no matching")
#if CASE == 16
    auto copy = pointers;
#else
    auto copy = std::move(pointers);
#endif
    static_cast<void>(copy);

    REFUSED(17, "there is no codec for this type")
#if CASE == 17
    static_cast<void>(kit::byte_size(pointers));
#else
    static_cast<void>(kit::byte_size(kit::growing_array<int>()));
#endif
}
