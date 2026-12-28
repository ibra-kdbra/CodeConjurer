// Finding symbols by address and by name.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "loaded_image.h"

namespace abidump {

/// Compilers generate up to three functions for one `~T()`.
enum class DestructorKind { none, deleting /* D0 */, complete /* D1 */, base /* D2 */ };

/// The kind that the end of a mangled name stands for if the name is one of a destructor. The end alone cannot prove
/// that: a function `D1` of a class gives the same letters. Whoever needs to be sure asks for the readable name too.
DestructorKind destructor_ending(std::string_view mangled);

/// Mangled name of the encoding behind the prefix of a thunk: `_ZThn16_N3Car4tuneEd` gives `N3Car4tuneEd`.
/// Names that are not thunks lose only `_Z`; other names give an empty text.
std::string_view encoding_without_thunk(std::string_view mangled);

/// What a mangled member function name says about the function without its class: two functions override each other only
/// if this is equal. Empty if the name is of a kind that would need a complete parser, or if it refers back to its class.
struct MemberSignature {
    std::string_view qualifiers;           ///< const and the like
    std::string_view name_and_parameters;

    bool empty() const { return name_and_parameters.empty(); }
    friend bool operator<(const MemberSignature& a, const MemberSignature& b) {
        return std::tie(a.qualifiers, a.name_and_parameters) < std::tie(b.qualifiers, b.name_and_parameters);
    }
};
MemberSignature member_signature(std::string_view mangled);

/// Whether two names stand for the same function: thunks, copies made by the optimizer and the kinds of a destructor
/// count as the function itself.
bool same_function(std::string_view a, std::string_view b);
/// Whether the name is that of a member of the class with this mangled type.
bool is_member_of(std::string_view mangled, std::string_view class_type);

/// All symbols of the file that stand for an address, from the full and from the dynamic table.
class SymbolIndex {
public:
    explicit SymbolIndex(const LoadedImage& image);

    /// All symbols at a place, the preferred one first. The rule is described at `order_of_preference`.
    struct Range {
        const Symbol* const* first = nullptr;
        const Symbol* const* last = nullptr;
        const Symbol* const* begin() const { return first; }
        const Symbol* const* end() const { return last; }
        std::size_t size() const { return static_cast<std::size_t>(last - first); }
        bool empty() const { return first == last; }
    };
    Range at(Place place) const;

    /// A function at `place` that is a member of the class with the mangled type name `class_type`; null if there is none.
    const Symbol* member_at(Place place, std::string_view class_type) const;

    /// The symbol whose data contains `place`; null if there is none.
    const Symbol* covering(Place place) const;

    /// The next position behind `place` in the same section that has a symbol.
    std::optional<std::uint64_t> next_position(Place place) const;

    /// The symbol with this mangled name (without version); a defined one is preferred. Null if there is none.
    const Symbol* find(std::string_view name) const;

    /// Every symbol with a usable name, defined or not, once, in the order of the file.
    const std::vector<const Symbol*>& all() const { return all_; }

private:
    struct Entry {
        Place place;
        const Symbol* symbol;
    };
    struct Member {
        Place place;
        std::string_view key;  // the mangled name from the class on
        const Symbol* symbol;
    };

    std::vector<Place> places_;                 // sorted
    std::vector<const Symbol*> symbols_;        // belongs to places_
    std::vector<Member> members_;               // sorted by place and key
    std::unordered_map<std::string_view, const Symbol*> by_name_;
    std::vector<const Symbol*> all_;
};

}  // namespace abidump
