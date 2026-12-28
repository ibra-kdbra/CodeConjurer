// The names in a report: filtering them and telling the reader which of them could not be translated.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "elf_file.h"
#include "name_pattern.h"
#include "readable_names.h"

namespace abidump {

/// Applies a filter to names and counts the ones that could not be decided.
class NameFilter {
public:
    explicit NameFilter(const NamePattern* pattern) : pattern_(pattern) {}

    bool active() const { return pattern_ != nullptr && !pattern_->matches_everything(); }
    /// True if the pattern occurs in one of the names.
    bool accepts(std::string_view first, std::string_view second = {});
    /// Adds a note if names were left out.
    void add_note(std::vector<std::string>& notes) const;

private:
    const NamePattern* pattern_;
    std::size_t undecided_ = 0;
};

/// One line each for names that the runtime does not know and for names that are too long.
void add_notes(const NameBook& book, std::vector<std::string>& notes);

/// The class in the readable name of a symbol that belongs to it: `vtable for Car` gives `Car`. Names without such a
/// beginning stay as they are.
std::string_view class_in(std::string_view readable);

/// Limits the text of a result. A few bytes in a file can refer to a very long name again and again.
class TextBudget {
public:
    /// Far above the needs of real files, in which every long name is written out.
    explicit TextBudget(const ElfFile& file);
    /// Throws DamagedFile when all names together are too long.
    void spend(std::size_t characters);

private:
    std::uint64_t left_;
};

/// The names that a report shows, in readable or in mangled form. Texts given to want() must stay alive.
class ShownNames {
public:
    explicit ShownNames(bool readable) : readable_(readable) {}

    void want(std::string_view mangled) { book_.want(mangled); }
    void resolve() { book_.resolve(); }

    std::string shown(std::string_view mangled) const { return readable_ ? book_.readable(mangled) : std::string(mangled); }
    /// For the symbols that belong to a class (`_ZTV...`, `_ZTI...`): the name of the class.
    std::string class_of(std::string_view mangled) const { return std::string(class_in(shown(without_version(mangled)))); }
    DestructorKind destructor(std::string_view mangled) const { return destructor_kind(mangled, book_.readable(mangled)); }
    const NameBook& book() const { return book_; }
    /// The characters that a line with this name needs at most, for a TextBudget.
    std::size_t cost(std::string_view mangled) const { return mangled.size() + book_.readable_length(mangled); }

private:
    bool readable_;
    NameBook book_;
};

}  // namespace abidump
