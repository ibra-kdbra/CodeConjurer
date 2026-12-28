// Turning mangled C++ names into readable ones, for names that nobody can trust.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "symbol_index.h"

namespace abidump {

enum class NameStatus {
    readable,      ///< the text is the readable form
    not_mangled,   ///< the name does not begin with `_Z`, so it is not a C++ name; the text is the name itself
    unknown,       ///< the C++ runtime does not understand the name; the text is the name itself
    refused        ///< too long, or the readable form would be too long; the text is the name itself
};

struct ReadableName {
    std::string text;
    NameStatus status = NameStatus::not_mangled;
};

/// Longer names are not made readable.
constexpr std::size_t max_mangled_length = 16384;
/// Names whose readable form is longer than this are not made readable.
constexpr std::size_t max_readable_length = std::size_t{1} << 20;

/// Makes the names readable with abi::__cxa_demangle. That function has no limits of its own: parts of a name can be
/// used again, so a name of 400 characters can stand for a text that fills the memory. Names that cannot become
/// long are translated directly. All others are translated in a second process, which gives up when a name needs too
/// much time or memory; a crash there costs one name, not the result. Systems without fork() refuse such names if they
/// could become dangerous.
std::vector<ReadableName> make_readable(const std::vector<std::string_view>& names);

/// An upper limit for the length of the readable form, without understanding the name: every reference to an earlier part
/// of the name at most doubles the text. Not exact, but never too small. Capped at UINT64_MAX.
std::uint64_t expansion_limit(std::string_view mangled);

/// Collects names, translates them together and remembers the results.
class NameBook {
public:
    /// Adds a name; a version behind `@` is not part of the C++ name. The text must stay alive.
    void want(std::string_view name);
    /// Translates everything that was added since the last call.
    void resolve();

    /// The readable form with the version behind it. The name must have been added and resolved.
    std::string readable(std::string_view name) const;
    NameStatus status(std::string_view name) const;
    /// The length of readable(name).
    std::size_t readable_length(std::string_view name) const;

    std::size_t unknown_names() const { return unknown_; }
    std::size_t refused_names() const { return refused_; }

private:
    std::unordered_map<std::string_view, ReadableName> names_;
    std::vector<std::string_view> waiting_;
    std::size_t unknown_ = 0, refused_ = 0;
};

/// The last part of a readable function name with its parameters: `ns::Car::open(int, bool)` gives `open(int, bool)`.
/// The text in front of thunks is ignored. Two functions with the same signature can stand in the same slot.
std::string_view signature_of(std::string_view readable);

/// The kind of destructor, checked against the readable name.
DestructorKind destructor_kind(std::string_view mangled, std::string_view readable);

}  // namespace abidump
