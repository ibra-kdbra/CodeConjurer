// Reads the data as each of the types that can be stored. The first byte chooses the type and the format. What can be read is written again,
// and must give the same value.
#include "stored_types.hpp"

#include <cstdlib>

namespace {

constexpr kit::format_options big{.order = std::endian::big, .count_bytes = 2};

template <class T, kit::format_options Options> void read_and_write(kit::slice<const std::byte> data)
{
    auto result = kit::try_from_bytes<T, Options>(data, kit::read_limits{.memory_extra = 1 << 16, .depth = 100});
    if (!result)
        return;
    const auto bytes = kit::to_bytes<Options>(*result.value);
    const auto again = kit::try_from_bytes<T, Options>(bytes, kit::read_limits{.memory_extra = 1 << 16, .depth = 100});
    // The bytes are compared, because a not-a-number is not equal to itself.
    if (!again || !(kit::to_bytes<Options>(*again.value) == bytes))
        std::abort();
}
template <class... Ts> void with_type(kit::type_list<Ts...>, unsigned char choice, kit::slice<const std::byte> data)
{
    kit::detail::with_position<0, sizeof...(Ts)>(choice % sizeof...(Ts), [&](auto position) {
        using type = kit::type_at<position, kit::type_list<Ts...>>;
        if (choice < 128)
            read_and_write<type, kit::format_options{}>(data);
        else
            read_and_write<type, big>(data);
    });
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const unsigned char* data, std::size_t size)
{
    if (size > 0)
        with_type(all_stored_types{}, data[0], kit::slice<const std::byte>(reinterpret_cast<const std::byte*>(data) + 1, size - 1));
    return 0;
}
