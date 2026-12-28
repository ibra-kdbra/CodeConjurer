#include "class_catalog.h"

#include <algorithm>
#include <set>

#include "errors.h"
#include "readable_names.h"
#include "text.h"

// Layout of the type information in the Itanium C++ ABI, in words:
//   all classes          [address in the table of the class that describes the kind] [address of the mangled name]
//   one simple base      ... [type information of the base]
//   everything else      ... [flags, number of bases: 32 bits each] then for each base [type information] [offset and flags]

namespace abidump {
namespace {

// A file can give thousands of symbols the same address. A few of them are enough to find a type information.
constexpr int max_aliases_tried = 8;

}  // namespace

ClassCatalog::ClassCatalog(const LoadedImage& image, const SymbolIndex& symbols) : image_(&image), symbols_(&symbols) {
    for (const Symbol* symbol : symbols.all()) {
        if (!starts_with(symbol->name, "_ZTI") || !symbol->defined() || symbol->home != Symbol::Home::section) continue;
        const Place place = image.place_of(*symbol);
        if (image.is_copy(place)) continue;
        if (image.data_behind(place) == 0) {
            ++without_data_;
            continue;
        }
        read_with_bases(place);
    }
    find_tables();
    for (std::size_t i = 0; i < classes_.size(); ++i) {
        for (std::size_t k = 0; k < classes_[i].bases.size(); ++k) {
            if (!base_places_[i][k]) continue;
            const auto found = by_place_.find(*base_places_[i][k]);
            if (found == by_place_.end()) continue;  // the pointer does not lead to a class
            classes_[i].bases[k].info = found->second;
            classes_[i].bases[k].type = classes_[found->second].type;
        }
    }
    remove_cycles();
}

const ClassInfo* ClassCatalog::at(Place place) const {
    const auto found = by_place_.find(place);
    return found == by_place_.end() ? nullptr : &classes_[found->second];
}

const Symbol* ClassCatalog::table_of(const ClassInfo& info) const {
    const auto found = tables_.find(info.place);
    return found == tables_.end() ? nullptr : found->second;
}

void ClassCatalog::read_with_bases(Place place) {
    waiting_.push_back(place);
    while (!waiting_.empty()) {
        const Place next = waiting_.back();
        waiting_.pop_back();
        try {
            read(next);
        } catch (const DamagedFile& error) {
            if (is_too_much()) throw;
            problems_.push_back(std::string("a class cannot be read: ") + error.what());
        }
    }
}

/// The word, or nothing if it is damaged; whoever shows the word itself reports that.
std::optional<Word> ClassCatalog::readable_word(Place place) const {
    try {
        return image_->word_at(place);
    } catch (const DamagedFile&) {
        return std::nullopt;
    }
}

/// Follows the pointers from the virtual tables to the type information. A stripped library can export a table without its
/// type information; that has no symbol then, but it is still there.
void ClassCatalog::find_tables() {
    const unsigned word = image_->file().word_size();
    // Tables do not overlap, so in a sound file this is more than enough.
    std::uint64_t words_left = 4 * (image_->file().bytes().size() / word);
    for (const Symbol* symbol : symbols_->all()) {
        if (!starts_with(symbol->name, "_ZTV") || symbol->home != Symbol::Home::section) continue;
        const Place table = image_->place_of(*symbol);
        if (image_->is_copy(table)) continue;
        const std::uint64_t available = image_->data_behind(table);
        const std::uint64_t size = symbol->size == 0 ? available : std::min(symbol->size, available);
        // The type information is the first address in a table; only numbers are in front of it.
        for (std::uint64_t at = word; size >= word && at <= size - word && words_left != 0; at += word, --words_left) {
            const auto value = readable_word(Place{table.section, table.offset + at});
            if (!value) break;
            if (value->kind == Word::Kind::number) continue;
            if (value->kind == Word::Kind::address) {
                read_with_bases(value->place);
                if (by_place_.count(value->place) != 0) tables_.emplace(value->place, symbol);
            }
            break;
        }
    }
}

/// The first word points behind the two words in front of the slots of a virtual table of the C++ runtime. Which
/// table it is tells the kind of the type.
ClassCatalog::Kind ClassCatalog::kind_at(Place place) const {
    const auto word = image_->word_at(place);
    if (!word) return Kind::none;
    const auto kind_of = [](const Symbol& symbol) {
        const std::string_view name = without_version(symbol.name);
        if (name == "_ZTVN10__cxxabiv117__class_type_infoE") return Kind::no_bases;
        if (name == "_ZTVN10__cxxabiv120__si_class_type_infoE") return Kind::single_base;
        if (name == "_ZTVN10__cxxabiv121__vmi_class_type_infoE") return Kind::many_bases;
        return Kind::none;
    };
    if (word->symbol != nullptr) return kind_of(*word->symbol);
    if (word->kind != Word::Kind::address) return Kind::none;
    Place table = word->place;
    table.offset -= 2 * std::uint64_t{image_->file().word_size()};
    int left = max_aliases_tried;
    for (const Symbol* symbol : symbols_->at(table)) {
        const Kind kind = kind_of(*symbol);
        if (kind != Kind::none) return kind;
        if (--left == 0) break;
    }
    return Kind::none;
}

void ClassCatalog::read(Place place) {
    if (!seen_.insert(place).second) return;
    const Kind kind = kind_at(place);
    if (kind == Kind::none) return;  // the type information of an enumeration, a pointer, ...

    const unsigned word = image_->file().word_size();
    const auto behind = [&](std::uint64_t distance) { return Place{place.section, place.offset + distance}; };
    std::vector<std::optional<Place>> bases;
    ClassInfo info;
    info.place = place;
    if (const Symbol* symbol = type_symbol_at(place)) {
        info.symbol = symbol;
        info.type = std::string(without_version(symbol->name).substr(4));
    }
    if (info.symbol == nullptr) {
        const auto name = image_->word_at(behind(word));
        std::optional<std::string_view> text;
        if (name && name->kind == Word::Kind::address) text = image_->text_at(name->place, max_mangled_length);
        if (!text || text->empty()) {
            problems_.push_back("the type information at " + image_->describe(place) + " has no readable name");
            return;
        }
        // GCC marks types that must not be compared by name with a star.
        if ((*text)[0] == '*') text->remove_prefix(1);
        info.type = std::string(*text);
    }

    if (kind == Kind::single_base) {
        add_base(info, bases, behind(2 * word), false, true, 0);
    } else if (kind == Kind::many_bases) {
        const auto count = image_->number_at(behind(2 * word + 4), 4);
        const std::uint64_t start = 2 * std::uint64_t{word} + 8, entry = 2 * std::uint64_t{word};
        const std::uint64_t available = image_->data_behind(place);
        if (!count || available < start || *count > (available - start) / entry) {
            problems_.push_back("the type information at " + image_->describe(place) + " counts " +
                                (count ? counted(*count, "base class", "base classes") : std::string("no base classes")) +
                                ", but the data ends before");
            return;
        }
        base_count_ += *count;
        if (is_too_much()) {
            throw DamagedFile("the type information counts more base classes than the file can hold");
        }
        for (std::uint64_t i = 0; i < *count; ++i) {
            const auto packed = image_->number_at(behind(start + i * entry + word), word);
            // The offset is a signed number above eight bits with flags: 1 is virtual, 2 is public.
            const std::int64_t value = word == 8 ? static_cast<std::int64_t>(*packed)
                                                 : static_cast<std::int32_t>(static_cast<std::uint32_t>(*packed));
            const std::int64_t flags = value & 0xff;
            add_base(info, bases, behind(start + i * entry), (flags & 1) != 0, (flags & 2) != 0, (value - flags) / 256);
        }
    }
    by_place_.emplace(place, classes_.size());
    for (const auto& base : bases) {
        if (base && by_place_.count(*base) == 0) waiting_.push_back(*base);
    }
    classes_.push_back(std::move(info));
    base_places_.push_back(std::move(bases));
}

bool ClassCatalog::is_too_much() const { return base_count_ > image_->file().bytes().size() / (2 * image_->file().word_size()); }

const Symbol* ClassCatalog::type_symbol_at(Place place) const {
    int left = max_aliases_tried;
    for (const Symbol* symbol : symbols_->at(place)) {
        if (starts_with(symbol->name, "_ZTI")) return symbol;
        if (--left == 0) break;
    }
    return nullptr;
}

/// Reads the pointer to the type information of a base class. Its own data is read later.
void ClassCatalog::add_base(ClassInfo& info, std::vector<std::optional<Place>>& places, Place pointer, bool is_virtual,
                            bool is_public, std::int64_t offset) {
    BaseClass base;
    base.is_virtual = is_virtual;
    base.is_public = is_public;
    base.offset = offset;
    std::optional<Place> place;
    const auto word = image_->word_at(pointer);
    if (word && word->kind == Word::Kind::import) {
        const std::string_view name = without_version(word->symbol->name);
        if (starts_with(name, "_ZTI")) base.type = std::string(name.substr(4));
    } else if (word && word->kind == Word::Kind::address) {
        if (const Symbol* symbol = type_symbol_at(word->place)) {
            base.type = std::string(without_version(symbol->name).substr(4));
        }
        // A program with a fixed address has room for a copy of the type information of other libraries. The loader fills it.
        if (!image_->is_copy(word->place) && image_->data_behind(word->place) != 0) place = word->place;
    }
    info.bases.push_back(std::move(base));
    places.push_back(place);
}

/// Later steps follow the base classes without looking back, so a class must not contain itself. In a damaged file the base class
/// that leads back is left out.
void ClassCatalog::remove_cycles() {
    enum class State : char { unseen, open, done };
    std::vector<State> states(classes_.size(), State::unseen);
    struct Step {
        std::size_t info, next_base;
    };
    std::vector<Step> path;
    std::map<std::size_t, std::set<std::size_t>> leading_back;  // by class, the numbers of the base classes
    for (std::size_t start = 0; start < classes_.size(); ++start) {
        if (states[start] != State::unseen) continue;
        path.push_back({start, 0});
        states[start] = State::open;
        while (!path.empty()) {
            const std::size_t current = path.back().info;
            const std::vector<BaseClass>& bases = classes_[current].bases;
            if (path.back().next_base == bases.size()) {
                states[current] = State::done;
                path.pop_back();
                continue;
            }
            const auto base = bases[path.back().next_base++].info;
            if (!base || states[*base] == State::done) continue;
            if (states[*base] == State::open) {
                leading_back[current].insert(path.back().next_base - 1);
                continue;
            }
            states[*base] = State::open;
            path.push_back({*base, 0});
        }
    }
    for (const auto& [number, unwanted] : leading_back) {
        ClassInfo& info = classes_[number];
        problems_.push_back("the type information at " + image_->describe(info.place) + " has a base class that is derived from the class itself");
        std::vector<BaseClass> sound;
        for (std::size_t i = 0; i < info.bases.size(); ++i) {
            if (unwanted.count(i) == 0) sound.push_back(std::move(info.bases[i]));
        }
        info.bases = std::move(sound);
    }
}

std::optional<std::size_t> ClassCatalog::count_virtual_bases(const ClassInfo& info, std::uint64_t& steps) const {
    std::set<const ClassInfo*> seen, virtual_bases;
    std::vector<const ClassInfo*> waiting = {&info};
    while (!waiting.empty()) {
        const ClassInfo* current = waiting.back();
        waiting.pop_back();
        for (const BaseClass& base : current->bases) {
            if (steps == 0 || !base.info) return std::nullopt;
            --steps;
            const ClassInfo* next = &classes_[*base.info];
            if (base.is_virtual) virtual_bases.insert(next);
            if (seen.insert(next).second) waiting.push_back(next);
        }
    }
    return virtual_bases.size();
}

}  // namespace abidump
