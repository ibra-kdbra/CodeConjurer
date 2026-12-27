#include "regauto/alphabet.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "regauto/error.hpp"
#include "regauto/unicode.hpp"

namespace regauto {
namespace {

// A class is only called "any other" if spelling it out would not tell a reader more.
constexpr std::size_t bulk_size = 1000;

/// The course of a value along the code points: from `at` on it is `value`, until the next step.
struct Step {
    char32_t at;
    std::uint32_t value;
};
using Course = std::vector<Step>;

Course course_of(const SymbolSet& set) {
    Course course{{0, 0}};
    for (SymbolRange range : set.ranges()) {
        if (range.first == 0)
            course.front().value = 1;
        else
            course.push_back({range.first, 1});
        course.push_back({range.last + 1, 0});
    }
    return course;
}

/// Walks along two courses at once and numbers the pairs of values that occur.
Course combine(const Course& a, const Course& b) {
    std::unordered_map<std::uint64_t, std::uint32_t> numbers;
    Course result;
    std::size_t i = 0;
    std::size_t j = 0;
    char32_t at = 0;
    for (;;) {
        const std::uint64_t pair = (std::uint64_t{a[i].value} << 32) | b[j].value;
        const std::uint32_t number = numbers.emplace(pair, static_cast<std::uint32_t>(numbers.size())).first->second;
        if (result.empty() || result.back().value != number) result.push_back({at, number});

        const bool more_a = i + 1 < a.size();
        const bool more_b = j + 1 < b.size();
        if (!more_a && !more_b) return result;
        if (!more_b || (more_a && a[i + 1].at <= b[j + 1].at)) {
            at = a[i + 1].at;
            if (more_b && b[j + 1].at == at) ++j;
            ++i;
        } else {
            at = b[++j].at;
        }
    }
}

} // namespace

// Two symbols belong together if they are members of the same sets. Comparing memberships symbol by symbol, or set by
// set, takes quadratic time for expressions with many different symbols. Instead the sets are combined in pairs, the
// results again in pairs, and so on; every level costs time proportional to the number of ranges.
Alphabet::Alphabet(SymbolSet symbols, const std::vector<SymbolSet>& told_apart) : symbols_(std::move(symbols)) {
    if (symbols_.empty()) throw Error(ErrorKind::empty_alphabet, "the alphabet has no symbols");

    std::vector<Course> courses{course_of(symbols_)};
    for (const SymbolSet& set : told_apart) courses.push_back(course_of(set));
    while (courses.size() > 1) {
        std::vector<Course> next;
        next.reserve(courses.size() / 2 + 1);
        for (std::size_t i = 0; i + 1 < courses.size(); i += 2) next.push_back(combine(courses[i], courses[i + 1]));
        if (courses.size() % 2 != 0) next.push_back(std::move(courses.back()));
        courses = std::move(next);
    }

    // Equal numbers now mean equal membership in every set, the alphabet itself included.
    const Course& course = courses.front();
    std::unordered_map<std::uint32_t, ClassId> class_of_number;
    std::vector<std::vector<SymbolRange>> ranges;
    for (std::size_t i = 0; i < course.size(); ++i) {
        if (!symbols_.contains(course[i].at)) continue;
        const char32_t last = i + 1 < course.size() ? course[i + 1].at - 1 : char32_t{0x10FFFF};
        const auto [entry, is_new] = class_of_number.emplace(course[i].value, static_cast<ClassId>(ranges.size()));
        if (is_new) ranges.emplace_back();
        ranges[entry->second].push_back({course[i].at, last});
    }
    classes_.reserve(ranges.size());
    for (std::vector<SymbolRange>& members : ranges) classes_.emplace_back(std::move(members));
    index();
}

void Alphabet::index() {
    segments_.clear();
    for (std::size_t id = 0; id < classes_.size(); ++id)
        for (SymbolRange range : classes_[id].ranges()) segments_.push_back({range, static_cast<ClassId>(id)});
    std::sort(segments_.begin(), segments_.end(),
              [](const Segment& a, const Segment& b) { return a.range.first < b.range.first; });

    for (const Segment& segment : segments_)
        for (char32_t symbol = segment.range.first; symbol <= segment.range.last && symbol < ascii_.size(); ++symbol)
            ascii_[symbol] = segment.id + 1;

    std::size_t largest = 0;
    for (std::size_t id = 0; id < classes_.size(); ++id) {
        const std::size_t size = classes_[id].size();
        if (size <= largest) continue;
        largest = size;
        bulk_.reset();
        if (size >= bulk_size && classes_[id].ranges().size() > 1) bulk_ = static_cast<ClassId>(id);
    }
}

std::optional<ClassId> Alphabet::find(char32_t symbol) const noexcept {
    if (symbol < ascii_.size()) {
        if (ascii_[symbol] == 0) return std::nullopt;
        return ascii_[symbol] - 1;
    }
    const auto after = std::upper_bound(segments_.begin(), segments_.end(), symbol,
                                        [](char32_t value, const Segment& s) { return value < s.range.first; });
    if (after == segments_.begin() || symbol > std::prev(after)->range.last) return std::nullopt;
    return std::prev(after)->id;
}

std::vector<std::pair<ClassId, ClassId>> Alphabet::classes_of(const SymbolSet& set) const {
    // Classes are ordered by their smallest symbol, and a class lies inside the set if its smallest symbol does.
    const auto first_from = [this](char32_t symbol) {
        const auto found = std::lower_bound(classes_.begin(), classes_.end(), symbol,
                                            [](const SymbolSet& c, char32_t value) { return c.smallest() < value; });
        return static_cast<ClassId>(found - classes_.begin());
    };
    std::vector<std::pair<ClassId, ClassId>> result;
    for (SymbolRange range : set.ranges()) {
        const ClassId first = first_from(range.first);
        const ClassId last = first_from(range.last + 1);
        if (first == last) continue;
        if (!result.empty() && result.back().second == first)
            result.back().second = last;
        else
            result.emplace_back(first, last);
    }
    return result;
}

Alphabet Alphabet::merged(const std::vector<std::uint32_t>& group_of) const {
    std::unordered_map<std::uint32_t, ClassId> class_of_group;
    std::vector<std::vector<SymbolRange>> ranges;
    for (std::size_t id = 0; id < classes_.size(); ++id) {
        const auto [entry, is_new] = class_of_group.emplace(group_of[id], static_cast<ClassId>(ranges.size()));
        if (is_new) ranges.emplace_back();
        std::vector<SymbolRange>& members = ranges[entry->second];
        members.insert(members.end(), classes_[id].ranges().begin(), classes_[id].ranges().end());
    }
    Alphabet result;
    result.symbols_ = symbols_;
    for (std::vector<SymbolRange>& members : ranges) result.classes_.emplace_back(std::move(members));
    result.index();
    return result;
}

char32_t Alphabet::representative(ClassId id) const {
    const SymbolSet& members = classes_[id];
    for (SymbolRange range : members.ranges())
        for (char32_t symbol = range.first; symbol <= range.last; ++symbol)
            if (is_printable(symbol)) return symbol;
    return members.smallest();
}

std::string Alphabet::label(ClassId id) const {
    if (bulk_ == id) return classes_.size() == 1 ? "any" : "any other";
    return to_string(classes_[id]);
}

} // namespace regauto
