#ifndef JSONCONVERTER_SRC_NAME_INDEX_HPP
#define JSONCONVERTER_SRC_NAME_INDEX_HPP

#include <jsonconverter/value.hpp>

#include <cstddef>
#include <string_view>
#include <vector>

namespace jsonconverter::detail {

/// Finds the member with a given name in a large object.
///
/// It is a crit-bit tree: each branch names one bit in which the names on its two sides differ,
/// and the member is reached by looking at those bits only. The number of steps to find a name is
/// limited by its length. A hash table is faster on average, but a text made for the purpose can
/// give all its names the same hash; here there is nothing that could collide.
class NameIndex {
public:
    /// Makes room for one more member, so that add() cannot fail.
    void reserve(std::size_t members);

    /// The name must not be there yet, and reserve() must have made room.
    void add(Member& member) noexcept;
    void remove(std::string_view name) noexcept;
    void clear() noexcept;

    Member* find(std::string_view name) const noexcept;

private:
    struct Link {
        Member* member = nullptr;  // set: the end of the way; otherwise see `branch`
        std::size_t branch = none;
        bool ends() const noexcept { return member != nullptr; }
    };
    struct Branch {
        std::size_t place;  // byte of the name
        unsigned bit;       // mask for symbol_at()
        Link sides[2];
    };
    static constexpr std::size_t none = static_cast<std::size_t>(-1);

    static unsigned symbol_at(std::string_view name, std::size_t place) noexcept;
    static std::size_t side_of(const Branch& branch, std::string_view name) noexcept;
    /// The member that shares the longest beginning with the name, or null if there is no member.
    Member* nearest(std::string_view name) const noexcept;

    std::vector<Branch> branches_;
    std::size_t unused_ = none;  // branches left by remove(), chained by sides[0].branch
    std::size_t unused_count_ = 0;
    Link root_;
};

}  // namespace jsonconverter::detail

#endif
