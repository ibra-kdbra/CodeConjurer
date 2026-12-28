// Virtual tables in the layout of the Itanium C++ ABI.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "class_catalog.h"
#include "loaded_image.h"
#include "symbol_index.h"

namespace abidump {

/// A word in front of the function slots.
struct FrontWord {
    enum class Kind {
        call_offset,    ///< correction of `this` for a call through a virtual base class
        base_offset,    ///< distance to a virtual base class
        either_offset,  ///< one of the two; the class is not known well enough to tell
        distance_to_start,
        type_information
    };
    Kind kind = Kind::either_offset;
    std::int64_t distance = 0;  ///< in bytes from the first function slot, negative
    std::int64_t value = 0;     ///< for the offsets
    std::string base_type;      ///< for base_offset: mangled name of the base class if it is known
    Word word;                  ///< for type_information
};

/// Not more than this many names are collected for one address.
constexpr std::size_t max_alias_names = 32;

/// A function slot.
struct Row {
    enum class Kind {
        function,         ///< `symbol` is its name
        pure_virtual,
        deleted_virtual,
        unnamed,          ///< there is an address, but no symbol for it
        empty,            ///< the value zero
        number            ///< a value that is no address of this file
    };
    Kind kind = Kind::empty;
    const Symbol* symbol = nullptr;
    std::uint64_t addend = 0;   ///< the slot points this far behind the symbol (tables of tables)
    bool elsewhere = false;     ///< another library has the function
    bool shares_address = false;  ///< another function has the same address, and the file does not tell which one is meant
    std::optional<Place> place;
    std::uint64_t value = 0;    ///< the word itself
    std::vector<const Symbol*> aliases;  ///< other symbols with the same address
};

/// One table of the group: for the class itself or for a base class with its own part of the object.
struct TablePart {
    std::int64_t offset = 0;      ///< of the part of the object, in bytes behind the start
    bool has_base = false;        ///< `base_type` is known
    std::string base_type;        ///< mangled name of the base class
    std::vector<FrontWord> front;
    std::vector<Row> rows;
};

struct VirtualTable {
    enum class Kind {
        table,         ///< `_ZTV`
        construction,  ///< `_ZTC`: used while a base class is being constructed
        pointers       ///< `_ZTT`: the table of virtual tables that constructors use
    };
    Kind kind = Kind::table;
    const Symbol* symbol = nullptr;
    Place place;
    std::uint64_t size = 0;
    std::vector<TablePart> parts;
    std::vector<std::string> remarks;  ///< what the reader has to know about the result
};

class TableReader {
public:
    struct Options {
        bool all = false;      ///< construction tables and tables of tables as well
        bool aliases = false;  ///< fill Row::aliases
    };

    TableReader(const LoadedImage& image, const SymbolIndex& symbols, const ClassCatalog& classes);

    struct Result {
        std::vector<VirtualTable> tables;       ///< in the order of the file
        std::vector<const Symbol*> elsewhere;   ///< used here, but defined in another library
        std::vector<const Symbol*> without_data;  ///< defined here, but the file does not hold the contents
        std::vector<std::string> problems;      ///< tables that are damaged, one message each
    };
    /// Reads all tables. Throws UnsupportedFile if a table is in a form that would be shown wrongly.
    Result read(const Options& options) const;

    /// Offset of a virtual base class in a complete object of the class `info`, from the class's own virtual table. `base` is an
    /// entry of `ClassInfo::bases` of a class whose part of the object starts at `object_offset`.
    std::optional<std::int64_t> virtual_base_offset(const ClassInfo& info, std::int64_t object_offset, const BaseClass& base) const;

    /// All base classes of `info` with their places in a complete object.
    struct Subobject {
        const ClassInfo* info = nullptr;  ///< null if another library has the class
        std::string_view type;
        std::int64_t offset = 0;
        bool is_virtual = false;
        bool shares_start = false;  ///< lies at the start of another base class in this list, which contains it
    };

private:
    struct Bounds {
        std::size_t start = 0;  // first word of the part
        std::size_t slots = 0;  // first function slot
        std::size_t end = 0;    // behind the last function slot
        std::int64_t offset = 0;
    };
    struct Layout {
        std::vector<Word> words;
        std::vector<Bounds> parts;
        const ClassInfo* info = nullptr;
        bool has_type_information = false;
        std::uint64_t size = 0;
        std::vector<std::string> remarks;
    };
    enum class Presence { here, elsewhere, without_data };

    Presence presence(const Symbol& symbol) const;
    std::optional<Layout> read_layout(const Symbol& symbol, std::string& problem) const;
    const Layout* own_layout(const ClassInfo* info, std::string_view type) const;
    bool is_too_much(std::uint64_t bytes) const;
    void check_total_size(std::uint64_t bytes) const;
    static void add_part(Layout& layout, const Bounds& part);
    void split_with_type_information(Layout& layout, std::size_t marker) const;
    void split_without_type_information(Layout& layout, const Symbol& symbol) const;
    void find_ends(Layout& layout, const std::vector<Subobject>& bases) const;
    struct Interval {
        std::size_t least = 0, most = 0;  // nothing is known if `least` is larger
    };
    struct SlotName {
        std::string_view function;  // mangled; empty if the slot has no function with a name
        bool is_destructor = false, is_empty = false;
    };
    bool empty_slots_are_destructors(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const;
    std::optional<std::size_t> end_by_destructors(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases, std::size_t least,
                                                  std::size_t most) const;
    SlotName slot_name(const Word& word) const;
    Interval words_in_front(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const;

    std::vector<Subobject> subobjects(const ClassInfo& info, const Layout& layout) const;
    std::optional<std::int64_t> virtual_offset(const Layout& layout, std::int64_t object_offset, std::int64_t distance) const;
    static const Subobject* owner_of_part(const std::vector<Subobject>& bases, std::int64_t offset, const SymbolIndex& symbols);

    bool is_type_information(const Word& word) const;
    bool is_function_address(const Word& word) const;
    std::int64_t as_signed(const Word& word) const;
    Row make_row(const Word& word, const std::vector<std::string_view>& types, bool after_complete_destructor, bool aliases) const;
    bool shares_address(const Symbol& chosen, const SymbolIndex::Range& here, const std::vector<std::string_view>& types) const;
    bool is_second_name(const Symbol& symbol) const;
    bool may_start_with_virtual_base(const ClassInfo& info) const;
    std::vector<FrontWord> make_front(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const;
    VirtualTable make_table(const Symbol& symbol, VirtualTable::Kind kind, const Layout& layout, const Options& options) const;

    const LoadedImage* image_;
    const SymbolIndex* symbols_;
    const ClassCatalog* classes_;
    mutable std::map<const Symbol*, std::optional<Layout>> layouts_;  // only those that were asked for
    mutable std::uint64_t layout_bytes_ = 0;                          // the sum of their sizes in the file
    mutable int nested_layouts_ = 0;
    mutable std::uint64_t steps_left_;  // limits the work for hierarchies that are made to be expensive
};

}  // namespace abidump
