#include "class_catalog.h"

#include <gtest/gtest.h>

#include <map>

#include "class_file.h"
#include "reports.h"

namespace abidump {
namespace {

using test::Data;
using test::ElfBuilder;

constexpr char simple_kind[] = "_ZTVN10__cxxabiv117__class_type_infoE";
constexpr char single_kind[] = "_ZTVN10__cxxabiv120__si_class_type_infoE";
constexpr char many_kind[] = "_ZTVN10__cxxabiv121__vmi_class_type_infoE";

/// Type information written by hand in an object file.
class Types {
public:
    struct Base {
        std::string type;  // mangled name of the class, "3Car"
        std::int64_t offset = 0;
        bool is_virtual = false, is_public = true;
    };

    void add_simple(const std::string& type) { start(type, simple_kind); }
    void add_single(const std::string& type, const std::string& base) {
        start(type, single_kind);
        address("_ZTI" + base);
    }
    void add_many(const std::string& type, const std::vector<Base>& bases, std::uint32_t count = UINT32_MAX) {
        start(type, many_kind);
        data_.number(0, 4).number(count == UINT32_MAX ? bases.size() : count, 4);
        for (const Base& base : bases) {
            address("_ZTI" + base.type);
            data_.word(static_cast<std::uint64_t>(base.offset * 256 + (base.is_virtual ? 1 : 0) + (base.is_public ? 2 : 0)));
        }
    }
    /// The name of `type` comes only from the text, there is no symbol for it.
    void without_symbol(const std::string& type) { unnamed_ = type; }

    test::Bytes build() {
        ElfBuilder elf({}, ElfBuilder::object);
        const std::uint32_t names = elf.add({".rodata", 1, 2});
        const std::uint32_t info = elf.add({".data.rel.ro", 1, 3, 0, data_.bytes()});
        Data texts{test::Format()}, relocations{test::Format()};
        std::map<std::string, std::uint32_t> symbols;
        const std::uint32_t info_section = elf.add_symbol({"", 0, 0, ElfBuilder::section_symbol, 0, 0, info});
        for (const auto& [type, place] : types_) {
            symbols["_ZTS" + type] = elf.add_symbol({"_ZTS" + type, texts.size(), type.size() + 1, 1, 1, 0, names});
            texts.text(type);
            if (type != unnamed_) symbols["_ZTI" + type] = elf.add_symbol({"_ZTI" + type, place, 16, 1, 1, 0, info});
        }
        for (const auto& [place, wanted] : addresses_) {
            const auto [name, addend] = wanted;
            const bool by_section = !unnamed_.empty() && name == "_ZTI" + unnamed_;
            if (!by_section && symbols.count(name) == 0) symbols[name] = elf.add_symbol({name});
            const std::uint64_t symbol = by_section ? info_section : symbols[name];
            relocations.word(place).word(symbol << 32 | 1).word(by_section ? types_.at(unnamed_) : addend);
        }
        elf.section(names).data = texts.bytes();
        const std::uint32_t list = elf.add({".rela", 4, 0, 0, relocations.bytes()});
        elf.section(list).entry_size = 24;
        elf.section(list).link = elf.symbol_section();
        elf.section(list).info = info;
        return elf.build();
    }

private:
    void start(const std::string& type, const std::string& kind) {
        types_[type] = data_.size();
        address(kind, 16);
        address("_ZTS" + type);
    }
    void address(const std::string& symbol, std::uint64_t addend = 0) {
        addresses_[data_.size()] = {symbol, addend};
        data_.word(0);
    }

    Data data_{test::Format()};
    std::map<std::string, std::uint64_t> types_;
    std::map<std::uint64_t, std::pair<std::string, std::uint64_t>> addresses_;
    std::string unnamed_;
};

TEST(Classes, EveryKindOfTypeInformation) {
    Types types;
    types.add_simple("1A");
    types.add_single("1B", "1A");
    types.add_many("1C", {{"1A", 8}, {"1B", 24, false, false}, {"5Other", 40}});
    const test::Text text = test::classes_of(types.build());
    EXPECT_EQ(text.out,
              "A\n"
              "B : A (offset 0)\n"
              "C : A (offset 8), B (offset 24, not public), Other (offset 40, other library)\n");
    EXPECT_FALSE(text.result.damaged);
}

TEST(Classes, OffsetOfAVirtualBaseNeedsTheTable) {
    Types types;
    types.add_simple("1A");
    types.add_many("1B", {{"1A", -24, true}});
    EXPECT_EQ(test::classes_of(types.build()).out, "A\nB : virtual A (offset not known)\n");
}

TEST(Classes, NegativeOffsets) {
    Types types;
    types.add_simple("1A");
    types.add_many("1B", {{"1A", -8}});
    EXPECT_EQ(test::classes_of(types.build()).out, "A\nB : A (offset -8)\n");
}

TEST(Classes, BaseWithoutASymbolIsNamedByItsText) {
    Types types;
    types.add_simple("N12_GLOBAL__N_11AE");
    types.add_single("1B", "N12_GLOBAL__N_11AE");
    types.without_symbol("N12_GLOBAL__N_11AE");
    EXPECT_EQ(test::classes_of(types.build()).out, "B : (anonymous namespace)::A (offset 0)\n(anonymous namespace)::A\n");
}

TEST(Classes, Tree) {
    Types types;
    types.add_simple("3Top");
    types.add_single("4Left", "3Top");
    types.add_single("5Right", "3Top");
    types.add_many("6Bottom", {{"4Left", 0}, {"5Right", 16}});
    ClassOptions options;
    options.tree = true;
    EXPECT_EQ(test::classes_of(types.build(), options, "Bottom").out,
              "Bottom\n"
              "    Left (offset 0)\n"
              "        Top (offset 0)\n"
              "    Right (offset 16)\n"
              "        Top (offset 16)\n");
    const test::Json json = test::classes_json(types.build(), options);
    for (const test::Json& entry : json["classes"].items) {
        if (entry["name"].text != "Bottom") continue;
        ASSERT_EQ(entry["bases"].items.size(), 2u);
        const test::Json& right = entry["bases"][1];
        EXPECT_EQ(right["name"].text, "Right");
        EXPECT_EQ(right["offset"].number, 16);
        EXPECT_FALSE(right["virtual"].boolean);
        EXPECT_TRUE(right["public"].boolean);
        EXPECT_FALSE(right["other_library"].boolean);
        EXPECT_EQ(right["bases"][0]["mangled"].text, "_ZTI3Top");
    }
}

TEST(Classes, ClassThatContainsItselfIsDamaged) {
    Types types;
    types.add_single("1A", "1C");
    types.add_single("1B", "1A");
    types.add_single("1C", "1B");
    types.add_simple("1D");
    types.add_many("1E", {{"1D", 0}, {"1E", 8}, {"1D", 16}});
    ClassOptions options;
    options.tree = true;
    const test::Text text = test::classes_of(types.build(), options);
    EXPECT_TRUE(text.result.damaged);
    EXPECT_TRUE(text.has_note("has a base class that is derived from the class itself")) << text.notes();
    EXPECT_EQ(text.out,
              "A\n    C (offset 0)\n        B (offset 0)\n"
              "C\n    B (offset 0)\n"
              "B\nD\n"
              "E\n    D (offset 0)\n    D (offset 16)\n");
}

TEST(Classes, MoreBasesThanTheFileHas) {
    Types types;
    types.add_simple("1A");
    types.add_many("1B", {{"1A", 0}}, 1000000);
    const test::Text text = test::classes_of(types.build());
    EXPECT_TRUE(text.result.damaged);
    EXPECT_TRUE(text.has_note("counts 1000000 base classes, but the data ends before")) << text.notes();
    EXPECT_EQ(text.out, "A\n") << "the other classes are shown";
}

TEST(Classes, TreeThatDoublesAtEveryLevelIsCut) {
    // Each class has the one before it twice: 2^40 lines.
    Types types;
    types.add_simple("3C00");
    const auto name = [](int i) { return "3C" + std::string(i < 10 ? "0" : "") + std::to_string(i); };
    for (int i = 1; i <= 40; ++i) types.add_many(name(i), {{name(i - 1), 0}, {name(i - 1), 8}});
    ClassOptions options;
    options.tree = true;
    const test::Text text = test::classes_of(types.build(), options, "C40");
    EXPECT_LE(test::lines_of(text.out).size(), 10001u);
    EXPECT_TRUE(text.has_note("was cut")) << text.notes();
}

TEST(Classes, AllTreesTogetherHaveALimit) {
    // Each class has all the ones before it: a small file with a very long result.
    Types types;
    const auto name = [](int i) { return "2000" + std::string(1996, 'x') + std::to_string(1000 + i); };
    types.add_simple(name(0));
    for (int i = 1; i < 700; ++i) types.add_single(name(i), name(i - 1));
    ClassOptions options;
    options.tree = true;
    const test::Text text = test::classes_of(types.build(), options);
    EXPECT_LE(text.out.size(), std::size_t{300} << 20);
    EXPECT_TRUE(text.has_note("all trees together are too long")) << text.notes();
}

TEST(Classes, VeryDeepHierarchyNeedsNoStack) {
    Types types;
    const auto name = [](int i) { return "5C" + std::to_string(1000 + i); };
    types.add_simple(name(0));
    for (int i = 1; i < 9000; ++i) types.add_single(name(i), name(i - 1));
    const test::Text text = test::classes_of(types.build());
    EXPECT_EQ(test::lines_of(text.out).size(), 9000u);
}

TEST(Classes, OtherTypesAreNotClasses) {
    // Type information of an enumeration has another table of the runtime.
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, 0, test::Bytes(16)});
    elf.add_symbol({"_ZTI5Color", 0, 16, 1, 1, 0, data});
    const std::uint32_t kind = elf.add_symbol({"_ZTVN10__cxxabiv116__enum_type_infoE"});
    const std::uint32_t list = elf.add({".rela", 4, 0, 0, Data({}).word(0).word(std::uint64_t{kind} << 32 | 1).word(16).bytes()});
    elf.section(list).entry_size = 24;
    elf.section(list).link = elf.symbol_section();
    elf.section(list).info = data;
    const test::Text text = test::classes_of(elf.build());
    EXPECT_EQ(text.out, "");
    EXPECT_FALSE(text.result.damaged);
}

}  // namespace
}  // namespace abidump
