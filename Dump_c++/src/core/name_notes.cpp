#include "name_notes.h"

#include "errors.h"
#include "text.h"

namespace abidump {

bool NameFilter::accepts(std::string_view first, std::string_view second) {
    if (!active()) return true;
    const NamePattern::Result result = pattern_->search(first);
    if (result == NamePattern::Result::yes) return true;
    const NamePattern::Result other = second.empty() ? NamePattern::Result::no : pattern_->search(second);
    if (other == NamePattern::Result::yes) return true;
    if (result == NamePattern::Result::gave_up || other == NamePattern::Result::gave_up) ++undecided_;
    return false;
}

void NameFilter::add_note(std::vector<std::string>& notes) const {
    if (undecided_ == 0) return;
    notes.push_back("the filter needs too much time for " + counted(undecided_, "name; it is", "names; they are") + " left out");
}

void add_notes(const NameBook& book, std::vector<std::string>& notes) {
    if (book.unknown_names() != 0) {
        notes.push_back(counted(book.unknown_names(), "C++ name is", "C++ names are") +
                        " not known to the C++ runtime of this computer or too long for it, and shown as in the file");
    }
    if (book.refused_names() != 0) {
        notes.push_back(counted(book.refused_names(), "C++ name is", "C++ names are") +
                        " too long in readable form and shown as in the file");
    }
}

TextBudget::TextBudget(const ElfFile& file) : left_((std::uint64_t{128} << 20) + 8 * std::uint64_t{file.bytes().size()}) {}

void TextBudget::spend(std::size_t characters) {
    if (characters > left_) throw DamagedFile("the file refers to long names so often that the result would be many times larger than the file");
    left_ -= characters;
}

std::string_view class_in(std::string_view readable) {
    for (const std::string_view prefix : {"vtable for ", "typeinfo for ", "construction vtable for ", "VTT for "}) {
        if (starts_with(readable, prefix)) return readable.substr(prefix.size());
    }
    return readable;
}

}  // namespace abidump
