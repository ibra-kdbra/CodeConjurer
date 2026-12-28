// The classes of a file and their base classes, from the type information that compilers write for
// dynamic_cast, typeid and exceptions.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "loaded_image.h"
#include "symbol_index.h"

namespace abidump {

struct BaseClass {
    std::string type;          ///< mangled name of the class, `3Car`; empty if it cannot be found out
    std::optional<std::size_t> info;  ///< number of its entry in the catalog; nothing if another library has it
    bool is_virtual = false;
    bool is_public = true;
    /// Bytes from the start of the derived class. For a virtual base class: the distance between the slots of
    /// the virtual table and the word that holds the offset, because it differs from object to object.
    std::int64_t offset = 0;
};

struct ClassInfo {
    Place place;
    std::string type;                ///< mangled name of the class, the part behind `_ZTI`
    const Symbol* symbol = nullptr;  ///< null if the name comes only from the text in the type information
    std::vector<BaseClass> bases;    ///< in the order of declaration
};

class ClassCatalog {
public:
    /// Finds the classes of all `_ZTI` and `_ZTV` symbols and, through them, base classes without a symbol.
    ClassCatalog(const LoadedImage& image, const SymbolIndex& symbols);

    const std::vector<ClassInfo>& classes() const { return classes_; }
    /// The class whose type information is at `place`; null if there is none.
    const ClassInfo* at(Place place) const;
    /// The symbol of the virtual table that belongs to the class; null if there is none. Classes in unnamed namespaces can
    /// have the same name, so the name alone does not lead to the right one.
    const Symbol* table_of(const ClassInfo& info) const;

    /// Type information that cannot be read: one message each.
    const std::vector<std::string>& problems() const { return problems_; }
    /// Number of `_ZTI` symbols whose data is not in the file.
    std::size_t without_data() const { return without_data_; }

    /// The number of different virtual base classes, direct and indirect; nothing if a part of the hierarchy is in
    /// another library. `steps` is reduced by the work done; when it is used up there is no answer.
    std::optional<std::size_t> count_virtual_bases(const ClassInfo& info, std::uint64_t& steps) const;

private:
    enum class Kind { none, no_bases, single_base, many_bases };

    Kind kind_at(Place place) const;
    void read(Place place);
    void read_with_bases(Place place);
    void find_tables();
    std::optional<Word> readable_word(Place place) const;
    bool is_too_much() const;
    const Symbol* type_symbol_at(Place place) const;
    void add_base(ClassInfo& info, std::vector<std::optional<Place>>& places, Place pointer, bool is_virtual, bool is_public,
                  std::int64_t offset);
    void remove_cycles();

    const LoadedImage* image_;
    const SymbolIndex* symbols_;
    std::vector<ClassInfo> classes_;
    std::vector<std::vector<std::optional<Place>>> base_places_;  // belongs to classes_ and their bases
    std::map<Place, std::size_t> by_place_;
    std::set<Place> seen_;  // also what is no class or damaged
    std::map<Place, const Symbol*> tables_;  // by the place of the type information
    std::vector<Place> waiting_;
    std::uint64_t base_count_ = 0;
    std::vector<std::string> problems_;
    std::size_t without_data_ = 0;
};

}  // namespace abidump
