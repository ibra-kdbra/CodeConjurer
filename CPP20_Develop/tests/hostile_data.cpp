// Data that somebody has shortened, changed, or made up. Reading must end with a value or with an error, and stay below the memory limit.
#include "stored_types.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdlib>
#include <new>

// ---- counts the memory in use ----

namespace {
struct memory {
    static inline std::size_t used = 0;
    static inline std::size_t most = 0;
};
// In front of each block there are 64 bytes for its size. Without inlining, so that GCC does not mix up the replaced functions and free().
[[gnu::noinline]] void* take(std::size_t size, std::size_t alignment)
{
    if (size > std::size_t{1} << 40)
        throw std::bad_alloc();
    const std::size_t head = alignment > 64 ? alignment : 64;
    void* const block = std::aligned_alloc(head, (size + 2 * head - 1) / head * head);
    if (!block)
        throw std::bad_alloc();
    *static_cast<std::size_t*>(block) = size;
    memory::used += size;
    memory::most = std::max(memory::most, memory::used);
    return static_cast<char*>(block) + head;
}
[[gnu::noinline]] void give_back(void* place, std::size_t alignment) noexcept
{
    if (!place)
        return;
    void* const block = static_cast<char*>(place) - (alignment > 64 ? alignment : 64);
    memory::used -= *static_cast<std::size_t*>(block);
    std::free(block);
}
} // namespace

// All forms are replaced, because a tool like the address sanitizer has its own for those that are missing.
void* operator new(std::size_t size) { return take(size, 1); }
void* operator new[](std::size_t size) { return take(size, 1); }
void* operator new(std::size_t size, std::align_val_t alignment) { return take(size, static_cast<std::size_t>(alignment)); }
void* operator new[](std::size_t size, std::align_val_t alignment) { return take(size, static_cast<std::size_t>(alignment)); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try {
        return take(size, 1);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
void operator delete(void* place) noexcept { give_back(place, 1); }
void operator delete[](void* place) noexcept { give_back(place, 1); }
void operator delete(void* place, std::size_t) noexcept { give_back(place, 1); }
void operator delete[](void* place, std::size_t) noexcept { give_back(place, 1); }
void operator delete(void* place, const std::nothrow_t&) noexcept { give_back(place, 1); }
void operator delete(void* place, std::align_val_t alignment) noexcept { give_back(place, static_cast<std::size_t>(alignment)); }
void operator delete[](void* place, std::align_val_t alignment) noexcept { give_back(place, static_cast<std::size_t>(alignment)); }
void operator delete(void* place, std::size_t, std::align_val_t alignment) noexcept { give_back(place, static_cast<std::size_t>(alignment)); }
void operator delete[](void* place, std::size_t, std::align_val_t alignment) noexcept { give_back(place, static_cast<std::size_t>(alignment)); }

namespace {

using kit::format_options;
using kit::growing_array;

struct outcomes {
    long good = 0;
    long bad = 0;
};

template <class T, format_options Options> void read_checked(const growing_array<std::byte>& data, outcomes& seen)
{
    constexpr kit::read_limits limits{.memory_factor = 16, .memory_extra = 4096, .depth = 60, .empty_elements = 1000};
    // A block of exactly this size, so that the address sanitizer sees every step beyond the end.
    const kit::heap_array<std::byte> exact(data.all());
    const std::size_t before = memory::used;
    memory::most = before;
    {
        auto result = kit::try_from_bytes<T, Options>(exact, limits);
        // The limit holds for the containers. A single object, exceptions and hash tables need a little more.
        ASSERT_LE(memory::most - before, 2 * (16 * data.size() + 4096) + 4 * sizeof(T) + 4096);
        if (result) {
            ++seen.good;
            ASSERT_LE(kit::byte_size<Options>(*result.value), data.size()) << "a value that was read can be written again";
        } else {
            ++seen.bad;
            ASSERT_LE(result.failure.position, data.size());
        }
    }
    ASSERT_EQ(memory::used, before) << "nothing is left behind";
}

template <class T, format_options Options> void every_change(unsigned seed)
{
    random_source random(seed);
    outcomes seen;
    for (int round = 0; round < 4; ++round) {
        const T value = any<T>(random);
        const growing_array<std::byte> bytes(kit::to_bytes<Options>(value).all());
        const std::size_t size = std::min<std::size_t>(bytes.size(), 300);
        outcomes shortened;
        for (std::size_t i = 0; i < size; ++i) {
            read_checked<T, Options>(growing_array<std::byte>(bytes.all().first(i)), shortened);
            if (testing::Test::HasFatalFailure())
                return;
        }
        ASSERT_EQ(shortened.good, 0) << "a shortened value is never complete";
        for (std::size_t i = 0; i < size; ++i)
            for (const int change : {0x01, 0x80, 0xff, 0x10}) {
                growing_array<std::byte> changed(bytes);
                changed[i] ^= static_cast<std::byte>(change);
                read_checked<T, Options>(changed, seen);
                if (testing::Test::HasFatalFailure())
                    return;
            }
        growing_array<std::byte> longer(bytes);
        longer.push_back(std::byte{0});
        outcomes with_more;
        read_checked<T, Options>(longer, with_more);
        ASSERT_EQ(with_more.good, 0);
    }
}
template <class T, format_options Options> void random_bytes(unsigned seed)
{
    random_source random(seed);
    outcomes seen;
    for (int round = 0; round < 300; ++round) {
        growing_array<std::byte> data;
        for (std::size_t i = random() % 64; i > 0; --i)
            data.push_back(static_cast<std::byte>(random() % 3 ? random() % 4 : random()));
        read_checked<T, Options>(data, seen);
        if (testing::Test::HasFatalFailure())
            return;
    }
}
template <class T> void huge_counts()
{
    constexpr format_options wide{.count_bytes = 8};
    outcomes seen;
    for (const std::uint64_t count : {std::uint64_t{0x80000000}, std::uint64_t{0xffffffff}, std::uint64_t{0xffffffffffffffff}, std::uint64_t{0x100000000},
                                      std::uint64_t{1} << 61, std::uint64_t{1} << 63, std::uint64_t{0xfffffffffffffff8}}) {
        growing_array<std::byte> data;
        kit::append_bytes(data, static_cast<std::uint32_t>(count));
        for (int i = 0; i < 40; ++i)
            data.push_back(std::byte{0});
        if ((count & 0xffffffff) != 0)
            read_checked<T, format_options{}>(data, seen);
        growing_array<std::byte> wide_data;
        kit::append_bytes(wide_data, count);
        for (int i = 0; i < 40; ++i)
            wide_data.push_back(std::byte{0});
        read_checked<T, wide>(wide_data, seen);
    }
    EXPECT_EQ(seen.good, 0);
}

constexpr format_options big{.order = std::endian::big, .count_bytes = 2};
template <class T> void everything()
{
    SCOPED_TRACE(std::string(kit::full_type_name<T>()));
    every_change<T, format_options{}>(1);
    every_change<T, big>(2);
    random_bytes<T, format_options{}>(3);
    random_bytes<T, format_options{.count_bytes = 1}>(4);
}
template <class... Ts> void for_all_types(kit::type_list<Ts...>) { (..., everything<Ts>()); }

TEST(HostileData, IsRefusedOrRead) { for_all_types(all_stored_types{}); }

TEST(HostileData, HasHugeCounts)
{
    huge_counts<std::string>();
    huge_counts<std::vector<std::uint8_t>>();
    huge_counts<std::vector<double>>();
    huge_counts<std::vector<bool>>();
    huge_counts<std::vector<kit::nothing>>();
    huge_counts<std::vector<std::string>>();
    huge_counts<std::map<std::string, int>>();
    huge_counts<std::unordered_map<std::string, int>>();
    huge_counts<std::set<int>>();
    huge_counts<std::unordered_set<int>>();
    huge_counts<growing_array<double>>();
    huge_counts<growing_array<std::string>>();
    huge_counts<kit::heap_array<std::uint16_t>>();
    huge_counts<kit::sorted_set<int>>();
    huge_counts<kit::fixed_text<20>>();
    huge_counts<std::vector<std::vector<kit::nothing>>>();
}

// One byte for each element, which needs more than a thousand bytes in memory. The data is long enough for the count.
TEST(HostileData, CannotMultiplyItsSize)
{
    using large = std::optional<std::array<std::uint8_t, 1000>>;
    growing_array<std::byte> data;
    kit::append_bytes(data, std::uint32_t{2000});
    data.append_defaults(2000);
    outcomes seen;
    read_checked<std::vector<large>, format_options{}>(data, seen);
    read_checked<growing_array<large>, format_options{}>(data, seen);
    read_checked<kit::heap_array<large>, format_options{}>(data, seen);
    EXPECT_EQ(seen.bad, 3);
    EXPECT_EQ(kit::from_bytes<std::vector<large>>(data).size(), 2000u) << "2 MB are allowed by default";
}

// Many small counts that together ask for a lot: 4 bytes for each inner vector, which needs 24 bytes, and elements without bytes.
TEST(HostileData, CannotCollectMemory)
{
    growing_array<std::byte> data;
    kit::append_bytes(data, std::uint32_t{100});
    for (int i = 0; i < 100; ++i)
        kit::append_bytes(data, std::uint32_t{900});
    const auto result = kit::try_from_bytes<std::vector<std::vector<kit::nothing>>>(data, {.empty_elements = 1000});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.failure.kind, kit::read_error_kind::too_much_memory);
}

} // namespace
