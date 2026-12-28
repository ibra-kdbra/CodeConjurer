#include "virtual_tables.h"

#include <gtest/gtest.h>

#include "class_file.h"
#include "errors.h"
#include "reports.h"

namespace abidump {
namespace {

using test::Data;
using test::ElfBuilder;

/// A program at a fixed address: the words of the tables are the addresses themselves.
class Program {
public:
    static constexpr std::uint64_t code = 0x401000, data = 0x402000;

    Program() {
        text_ = elf.add({".text", 1, 6, code, test::Bytes(0x100)});
        data_ = elf.add({".data.rel.ro", 1, 3, data});
    }

    void function(const std::string& name, std::uint64_t address, unsigned binding = ElfBuilder::global) {
        elf.add_symbol({name, address, 16, ElfBuilder::function, binding, 0, text_});
    }
    /// Adds a table behind the last one. A `size` of UINT64_MAX stands for the right one. Returns its address.
    std::uint64_t table(const std::string& name, const std::vector<std::uint64_t>& words, std::uint64_t size = UINT64_MAX,
                        unsigned binding = ElfBuilder::global) {
        const std::uint64_t address = data + contents_.size();
        elf.add_symbol({name, address, size == UINT64_MAX ? 8 * words.size() : size, ElfBuilder::data_object, binding, 0, data_});
        for (const std::uint64_t word : words) contents_.word(word);
        return address;
    }
    std::uint64_t next_address() const { return data + contents_.size(); }

    struct Base {
        std::uint64_t type_information;
        std::int64_t offset;
        bool is_virtual = false;
    };
    /// Adds the type information of a class and returns its address. Without `named` there is no symbol for it.
    std::uint64_t class_type(const std::string& type, const std::vector<Base>& bases = {}, bool named = true) {
        if (kinds_ == 0) {
            kinds_ = table("_ZTVN10__cxxabiv117__class_type_infoE", {0, 0, 0});
            table("_ZTVN10__cxxabiv121__vmi_class_type_infoE", {0, 0, 0});
        }
        const std::uint64_t text = next_address();
        contents_.text(type);
        contents_.zeros((8 - contents_.size() % 8) % 8);
        const std::uint64_t address = next_address();
        contents_.word(kinds_ + (bases.empty() ? 16 : 40)).word(text);
        if (!bases.empty()) contents_.number(0, 4).number(bases.size(), 4);
        for (const Base& base : bases) {
            contents_.word(base.type_information).word(static_cast<std::uint64_t>(base.offset * 256 + (base.is_virtual ? 3 : 2)));
        }
        if (named) elf.add_symbol({"_ZTI" + type, address, next_address() - address, ElfBuilder::data_object, 1, 0, data_});
        return address;
    }
    test::Bytes build() {
        elf.section(data_).data = contents_.bytes();
        return elf.build();
    }

    ElfBuilder elf{test::Format(), ElfBuilder::program};
    std::uint32_t text_, data_;

private:
    Data contents_{test::Format()};
    std::uint64_t kinds_ = 0;  // where the tables of the runtime for the kinds of types begin
};

constexpr std::uint64_t code = Program::code;

test::Text numbered(const test::Bytes& bytes) { return test::tables_of(bytes, test::with_numbers()); }

TEST(VirtualTables, EveryKindOfRow) {
    Program program;
    program.function("_ZN1A1fEv", code);
    program.function("__cxa_pure_virtual", code + 0x10);
    program.function("__cxa_deleted_virtual", code + 0x20);
    program.function("a_c_function", code + 0x30);
    program.table("_ZTV1A", {0, 0, code + 0x10, code, code + 0x20, code + 0x40, 0, code + 0x30, 12345, code});
    EXPECT_EQ(numbered(program.build()).out,
              "VTable for A:\n"
              "    [0] (pure virtual)\n"
              "    [1] A::f()\n"
              "    [2] (deleted virtual)\n"
              "    [3] 0x401040 (no symbol)\n"
              "    [4] (null)\n"
              "    [5] a_c_function\n"
              "    [6] 0x3039 (not an address of this file)\n"
              "    [7] A::f()\n");
    EXPECT_EQ(test::tables_of(program.build()).out.find('['), std::string::npos) << "the numbers are optional";
}

TEST(VirtualTables, CNamesInRowsAreNotTheCodesOfTypes) {
    Program program;
    program.function("f", code);
    program.function("Pc", code + 0x10);
    program.table("_ZTV1A", {0, 0, code, code + 0x10});
    EXPECT_EQ(numbered(program.build()).out, "VTable for A:\n    [0] f\n    [1] Pc\n");
}

TEST(VirtualTables, TheSizeOfTheSymbolIsTheEnd) {
    Program program;
    program.function("_ZN1A1fEv", code);
    program.function("_ZN1B1gEv", code + 0x10);
    program.table("_ZTV1A", {0, 0, code, code + 0x10}, 24);  // a word without an owner stands behind it
    program.table("_ZTV1B", {0, 0, code + 0x10});
    program.table("_ZTV1C", {0, 0});  // a class with virtual functions in other parts only
    const test::Text text = numbered(program.build());
    EXPECT_EQ(text.out, "VTable for A:\n    [0] A::f()\nVTable for B:\n    [0] B::g()\nVTable for C:\n");
    EXPECT_FALSE(text.result.damaged);
}

TEST(VirtualTables, WithoutASizeTheNextSymbolIsTheEndAndARemarkSaysSo) {
    Program program;
    program.function("_ZN1A1fEv", code);
    program.table("_ZTV1A", {0, 0, code}, 0);
    program.table("_ZTV1B", {0, 0, code, code}, 0);
    EXPECT_EQ(numbered(program.build()).out,
              "VTable for A:\n"
              "  Remark: the file does not record the size; the table is shown up to the next symbol\n"
              "    [0] A::f()\n"
              "VTable for B:\n"
              "  Remark: the file does not record the size; the table is shown up to the end of the section\n"
              "    [0] A::f()\n"
              "    [1] A::f()\n");
}

TEST(VirtualTables, SizesThatCannotBeRight) {
    for (const auto& [size, message] : {std::pair<std::uint64_t, const char*>{25, "_ZTV1A at 0x402000 has 0x19 bytes, which cannot be a table"},
                                        {8, "_ZTV1A at 0x402000 has 0x8 bytes, which cannot be a table"},
                                        {0x1000, "_ZTV1A at 0x402000 should have 0x1000 bytes, but its section ends after 0x30"},
                                        {UINT64_MAX - 7, "should have 0xfffffffffffffff8 bytes"}}) {
        Program program;
        program.function("_ZN1A1fEv", code);
        program.table("_ZTV1A", {0, 0, code}, size);
        program.table("_ZTV1B", {0, 0, code});
        const test::Text text = numbered(program.build());
        EXPECT_TRUE(text.result.damaged);
        EXPECT_TRUE(text.has_note(message)) << text.notes();
        EXPECT_EQ(text.out, "VTable for B:\n    [0] A::f()\n") << "the other table is shown";
    }
}

TEST(VirtualTables, TableOutsideOfEverySection) {
    Program program;
    program.elf.add_symbol({"_ZTV1A", 0x999000, 24, 1, 1, 0, program.data_});
    program.table("_ZTV1B", {0, 0, code});
    const test::Text text = numbered(program.build());
    EXPECT_TRUE(text.result.damaged);
    EXPECT_TRUE(text.has_note("_ZTV1A at 0x999000 is outside of the data of all sections")) << text.notes();
    EXPECT_EQ(text.out, "VTable for B:\n    [0] 0x401000 (no symbol)\n");
}

TEST(VirtualTables, SeveralFunctionsAtOneAddress) {
    Program program;
    program.function("_ZN3Zoo4openEv", code);
    program.function("_ZN3Car4openEv", code);
    program.function("_ZN3Car5closeEv", code + 0x10);
    program.function("_ZN3Car4stopEv", code + 0x10);
    program.table("_ZTV3Zoo", {0, 0, code});
    program.table("_ZTV3Car", {0, 0, code, code + 0x10, code + 0x10});
    const test::Bytes bytes = program.build();
    const test::Text text = numbered(bytes);
    EXPECT_EQ(text.out,
              "VTable for Zoo:\n    [0] Zoo::open()\n"
              "VTable for Car:\n    [0] Car::open()\n    [1] Car::stop()\n    [2] Car::stop()\n")
        << "a function of the class itself is preferred, then the first in the alphabet";
    EXPECT_TRUE(text.has_note("2 rows show one of several functions with the same address")) << text.notes();

    TableOptions options = test::with_numbers();
    options.aliases = true;
    const test::Text all = test::tables_of(bytes, options, "^Car$");
    EXPECT_NE(all.out.find("[0] Car::open()  (same address: _ZN3Zoo4openEv = Zoo::open())\n"), std::string::npos) << all.out;
    EXPECT_NE(all.out.find("[2] Car::stop()  (same address: _ZN3Car5closeEv = Car::close())\n"), std::string::npos) << all.out;
    const test::Json json = test::tables_json(bytes, options, "^Car$");
    const test::Json& rows = json["vtables"][0]["parts"][0]["rows"];
    EXPECT_FALSE(rows[0].has("shares_address"));
    EXPECT_TRUE(rows[1]["shares_address"].boolean);
    EXPECT_EQ(rows[1]["aliases"][0]["name"].text, "Car::close()");
}

TEST(VirtualTables, TheTwoDestructorsOfOneAddress) {
    Program program;
    program.function("_ZN1AD0Ev", code + 0x10);
    program.function("_ZN1AD1Ev", code);
    program.function("_ZN1AD2Ev", code);
    program.table("_ZTV1A", {0, 0, code, code + 0x10});
    Program only_base;  // the other names are missing
    only_base.function("_ZN1AD2Ev", code);
    only_base.table("_ZTV1A", {0, 0, code});
    EXPECT_EQ(numbered(program.build()).out, "VTable for A:\n    [0] A::~A() [complete]\n    [1] A::~A() [deleting]\n");
    EXPECT_EQ(numbered(program.build()).notes(), "");
    EXPECT_EQ(numbered(only_base.build()).out, "VTable for A:\n    [0] A::~A() [complete]\n");
}

TEST(VirtualTables, FunctionsThatOnlyLookLikeDestructors) {
    Program program;
    program.function("_ZN1A2D1Ev", code);
    program.table("_ZTV1A", {0, 0, code});
    EXPECT_EQ(numbered(program.build()).out, "VTable for A:\n    [0] A::D1()\n");
}

TEST(VirtualTables, SecondNameFromLinkTimeOptimization) {
    Program program;
    program.function("_ZN1A1fEv", code);
    const std::uint64_t address = program.table("_ZTV1A", {0, 0, code});
    program.elf.add_symbol({"_ZTV1A.localalias", address, 24, 1, 0, 0, program.data_});
    program.table("_ZTV1B.lto_priv.0", {0, 0, code});
    EXPECT_EQ(numbered(program.build()).out, "VTable for A:\n    [0] A::f()\nVTable for B [clone .lto_priv.0]:\n    [0] A::f()\n");
}

TEST(VirtualTables, ConstructionTablesAndTablesOfTablesOnlyWithAll) {
    Program program;
    program.function("_ZN1A1fEv", code);
    const std::uint64_t table = program.table("_ZTV1B", {8, 0, 0, code, 0, std::uint64_t{0} - 8, 0, code});
    const std::uint64_t construction = program.table("_ZTC1B0_1A", {0, 0, code});
    program.table("_ZTT1B", {table + 24, construction + 16, table + 56});
    EXPECT_EQ(numbered(program.build()).out,
              "VTable for B:\n    [0] A::f()\n  Part 8 bytes behind the start of the object:\n    [0] A::f()\n");
    TableOptions options = test::with_numbers();
    options.all = true;
    EXPECT_EQ(test::tables_of(program.build(), options).out,
              "VTable for B:\n    [0] A::f()\n  Part 8 bytes behind the start of the object:\n    [0] A::f()\n"
              "Construction VTable for A-in-B:\n    [0] A::f()\n"
              "VTT for B:\n    [0] vtable for B + 24\n    [1] construction vtable for A-in-B + 16\n    [2] vtable for B + 56\n");
}

TEST(VirtualTables, TablesOfOtherLibraries) {
    Program program;
    program.table("_ZTV1A", {0, 0, code});
    program.elf.add_symbol({"_ZTVN2ns5OtherE"});
    const test::Bytes bytes = program.build();
    const test::Text text = numbered(bytes);
    EXPECT_EQ(text.out, "VTable for A:\n    [0] 0x401000 (no symbol)\n");
    EXPECT_TRUE(text.has_note("1 virtual table is used here but defined in another library")) << text.notes();
    TableOptions options = test::with_numbers();
    options.undefined = true;
    const test::Text all = test::tables_of(bytes, options);
    EXPECT_EQ(all.out, "VTable for A:\n    [0] 0x401000 (no symbol)\nVTable for ns::Other: (other library)\n");
    EXPECT_EQ(all.notes(), "");
}

TEST(VirtualTables, ProgramWithACopyOfATableOfAnotherLibrary) {
    // The loader fills the place; the zeros in the file are not the table.
    Program program;
    const std::uint64_t address = program.table("_ZTV5Other", {0, 0, 0});
    program.table("_ZTV1A", {0, 0, code});
    const std::uint32_t symbol = program.elf.add_dynamic_symbol({"_ZTV5Other", address, 24, 1, 1, 0, program.data_});
    const std::uint32_t list =
        program.elf.add({".rela.dyn", 4, 2, 0x500000, Data({}).word(address).word(std::uint64_t{symbol} << 32 | 5).word(0).bytes()});
    program.elf.section(list).entry_size = 24;
    program.elf.section(list).link = program.elf.dynamic_symbol_section();
    TableOptions options = test::with_numbers();
    options.undefined = true;
    EXPECT_EQ(test::tables_of(program.build(), options).out,
              "VTable for A:\n    [0] 0x401000 (no symbol)\nVTable for Other: (other library)\n");
}

TEST(VirtualTables, FileWithoutTables) {
    Program program;
    program.function("_ZN1A1fEv", code);
    const test::Text text = numbered(program.build());
    EXPECT_FALSE(text.result.found);
    EXPECT_EQ(text.result.reason, "no virtual tables in this file");
    Program c_only;
    c_only.function("main", code);
    EXPECT_NE(numbered(c_only.build()).result.reason.find("the file has no C++ names"), std::string::npos);
    EXPECT_EQ(test::tables_of(test::class_file(test::machines()[0], test::Linking::relative).build(), {}, "Bicycle").result.reason,
              "no virtual table of this file matches the filter");
}

TEST(VirtualTables, FileWithoutASectionForCode) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, 0, test::Bytes(24)});
    elf.add_symbol({"_ZTV1A", 0, 24, 1, 1, 0, data});
    EXPECT_EQ(numbered(elf.build()).out, "VTable for A:\n    [0] (null)\n");
}

TEST(VirtualTables, FunctionsInSeveralSections) {
    Program program;
    const std::uint32_t cold = program.elf.add({".text.unlikely", 1, 6, 0x400000, test::Bytes(64)});
    const std::uint32_t own = program.elf.add({".text._ZN1A1hEv", 1, 6, 0x600000, test::Bytes(64)});
    program.function("_ZN1A1fEv", code);
    program.elf.add_symbol({"_ZN1A1gEv", 0x400020, 8, 2, 1, 0, cold});
    program.elf.add_symbol({"_ZN1A1hEv", 0x600010, 8, 2, 1, 0, own});
    program.table("_ZTV1A", {0, 0, code, 0x400020, 0x600010});
    EXPECT_EQ(numbered(program.build()).out, "VTable for A:\n    [0] A::f()\n    [1] A::g()\n    [2] A::h()\n");
}

TEST(VirtualTables, OneNameForAllMeansNoMultipliedWork) {
    // Many symbols of large tables at the same place would give an endless result.
    Program program;
    const std::uint64_t address = program.table("_ZTV1A", std::vector<std::uint64_t>(5000, 0));
    for (int i = 0; i < 3000; ++i) program.elf.add_symbol({"_ZTV4C" + std::to_string(1000 + i), address, 40000, 1, 1, 0, program.data_});
    try {
        numbered(program.build());
        FAIL();
    } catch (const DamagedFile& error) {
        EXPECT_NE(std::string(error.what()).find("the virtual tables overlap"), std::string::npos) << error.what();
    }
}

TEST(VirtualTables, OnePartForEachBaseClassIsTheMost) {
    Program program;
    const std::uint64_t type = program.class_type("1A");
    std::vector<std::uint64_t> words;
    for (int i = 0; i < 5000; ++i) words.insert(words.end(), {static_cast<std::uint64_t>(-8 * i), type, code});
    program.table("_ZTV1A", words);
    program.table("_ZTV1B", {0, 0, code});
    const test::Text text = test::tables_of(program.build(), test::with_numbers(), "^[AB]$");
    EXPECT_TRUE(text.result.damaged);
    EXPECT_TRUE(text.has_note("_ZTV1A: a virtual table has more than 4096 parts")) << text.notes();
    EXPECT_EQ(text.out, "VTable for B:\n    [0] 0x401000 (no symbol)\n");
}

TEST(VirtualTables, DistancesAtTheLimitOfTheNumbers) {
    constexpr std::uint64_t lowest = std::uint64_t{1} << 63;
    constexpr std::int64_t largest_offset = (std::int64_t{1} << 55) - 1;
    Program program;
    program.function("_ZN1C1fEv", code);
    std::uint64_t type = program.class_type("1A");
    for (int i = 0; i < 300; ++i) {  // all offsets together are larger than any number
        type = program.class_type("4B" + std::to_string(100 + i), {{type, largest_offset}});
    }
    program.table("_ZTV1C", {0, type, code, 0, lowest, type, code, 0, 0, lowest - 1, type, code});
    program.table("_ZTV1D", {0, 0, code, lowest, 0, code});
    TableOptions options;
    options.details = true;
    const test::Text text = test::tables_of(program.build(), options, "^[CD]$");
    EXPECT_NE(text.out.find("distance to the start of the object: -9223372036854775808"), std::string::npos) << text.out;
    ClassOptions tree;
    tree.tree = true;
    EXPECT_TRUE(test::classes_of(program.build(), tree).result.found);
}

TEST(VirtualTables, OneLongNameInManyRowsGivesNoEndlessResult) {
    Program program;
    program.function("_Z" + std::string("10000") + std::string(10000, 'f') + "v", code);
    std::vector<std::uint64_t> words(100'000, code);
    words[0] = words[1] = 0;
    program.table("_ZTV1A", words);
    const test::Bytes bytes = program.build();  // less than a megabyte for two gigabytes of text
    try {
        numbered(bytes);
        FAIL();
    } catch (const DamagedFile& error) {
        EXPECT_NE(std::string(error.what()).find("refers to long names so often"), std::string::npos) << error.what();
    }
}

TEST(VirtualTables, ADamagedRelocationCostsOneTable) {
    test::Bytes bytes = test::class_file(test::machines()[0], test::Linking::by_symbol).build();
    const std::string expected = numbered(bytes).out;
    // Give the relocation of a slot of Radio (0x200b8 + 5 * 8) a symbol that does not exist.
    std::size_t changed = 0;
    for (std::size_t at = 0; at + 24 <= bytes.size(); at += 8) {
        if (test::peek(bytes, at, 8) != 0x200b8 + 40 || test::peek(bytes, at + 8, 4) == 0) continue;
        test::poke(bytes, at + 12, 9999, 4);
        ++changed;
    }
    ASSERT_EQ(changed, 1u);
    const test::Text text = numbered(bytes);
    EXPECT_TRUE(text.result.damaged);
    EXPECT_TRUE(text.has_note("uses symbol 9999, which does not exist")) << text.notes();
    EXPECT_EQ(text.out.find("VTable for Radio:"), std::string::npos) << text.out;
    EXPECT_NE(text.out.find("VTable for Timer:"), std::string::npos) << text.out;
    EXPECT_NE(expected.find("VTable for Radio:"), std::string::npos);
}

TEST(VirtualTables, TypeInformationWithoutASymbol) {
    // A stripped library that exports only the tables.
    Program program;
    program.function("_ZN1C1fEv", code);
    const std::uint64_t a = program.class_type("1A", {}, false), b = program.class_type("1B", {}, false);
    const std::uint64_t c = program.class_type("1C", {{a, 0}, {b, 8}}, false);
    program.table("_ZTV1C", {0, c, code, code, static_cast<std::uint64_t>(-8), c, code});
    const test::Bytes bytes = program.build();
    EXPECT_EQ(test::tables_of(bytes, test::with_numbers(), "^C$").out,
              "VTable for C:\n    [0] C::f()\n    [1] C::f()\n"
              "  Part for B, 8 bytes behind the start of the object:\n    [0] C::f()\n");
    EXPECT_EQ(test::classes_of(bytes).out, "C : A (offset 0), B (offset 8)\nB\nA\n");
}

TEST(VirtualTables, ClassesWithTheSameNameInDifferentSourceFiles) {
    // `namespace { struct D : virtual B ... }` in two files with different layouts.
    Program program;
    const std::uint64_t base = program.class_type("1B");
    for (const std::uint64_t offset : {8, 48}) {
        const std::uint64_t type = program.class_type("N12_GLOBAL__N_11DE", {{base, -24, true}});
        program.table("_ZTVN12_GLOBAL__N_11DE", {offset, 0, type, code, 0, 0 - offset, type, code}, UINT64_MAX, ElfBuilder::local);
    }
    const test::Bytes bytes = program.build();
    EXPECT_EQ(test::classes_of(bytes, {}, "D").out,
              "(anonymous namespace)::D : virtual B (offset 8)\n"
              "(anonymous namespace)::D : virtual B (offset 48)\n");
    const std::string tables = test::tables_of(bytes, {}, "D").out;
    EXPECT_NE(tables.find("Part for B, 8 bytes"), std::string::npos) << tables;
    EXPECT_NE(tables.find("Part for B, 48 bytes"), std::string::npos) << tables;
}

TEST(VirtualTables, Details) {
    TableOptions options;
    options.details = true;
    const test::Bytes bytes = test::class_file(test::machines()[0], test::Linking::relative).build();
    EXPECT_EQ(test::tables_of(bytes, options, "Radio").out,
              "VTable for Radio:\n"
              "  Symbol _ZTV5Radio at 0x200b8 in .data.rel.ro, 72 bytes\n"
              "    [-2]     -16  distance to the start of the object: 0\n"
              "    [-1]      -8  type information: typeinfo for Radio\n"
              "    [0]       +0  0x0000000000010018  Radio::send()\n"
              "    [1]       +8  -                   (pure virtual)\n"
              "    [2]      +16  0x0000000000010008  Sender::name()\n"
              "    [3]      +24  0x0000000000010028  Radio::tune(int)\n"
              "  Part for Timer, 8 bytes behind the start of the object:\n"
              "    [-2]     -16  distance to the start of the object: -8\n"
              "    [-1]      -8  type information: typeinfo for Radio\n"
              "    [0]       +0  0x0000000000010030  non-virtual thunk to Radio::tick()\n");
}

TEST(VirtualTables, Json) {
    const test::Json json = test::tables_json(test::class_file(test::machines()[0], test::Linking::by_symbol).build(), {}, "Radio");
    ASSERT_EQ(json["vtables"].items.size(), 1u);
    const test::Json& table = json["vtables"][0];
    EXPECT_EQ(table["class"].text, "Radio");
    EXPECT_EQ(table["mangled"].text, "_ZTV5Radio");
    EXPECT_EQ(table["kind"].text, "vtable");
    EXPECT_EQ(table["address"].text, "0x200b8");
    EXPECT_EQ(table["section"].text, ".data.rel.ro");
    EXPECT_EQ(table["size"].number, 72);
    ASSERT_EQ(table["parts"].items.size(), 2u);
    EXPECT_EQ(table["parts"][0]["base"].kind, test::Json::Kind::null);
    EXPECT_EQ(table["parts"][1]["base"].text, "Timer");
    EXPECT_EQ(table["parts"][1]["offset"].number, 8);
    EXPECT_EQ(table["parts"][1]["front"][0]["kind"].text, "distance to start");
    EXPECT_EQ(table["parts"][1]["front"][0]["value"].number, -8);
    const test::Json& rows = table["parts"][0]["rows"];
    ASSERT_EQ(rows.items.size(), 4u);
    EXPECT_EQ(rows[0]["kind"].text, "function");
    EXPECT_EQ(rows[0]["address"].text, "0x10018");
    EXPECT_EQ(rows[0]["name"].text, "Radio::send()");
    EXPECT_EQ(rows[0]["mangled"].text, "_ZN5Radio4sendEv");
    EXPECT_FALSE(rows[0]["other_library"].boolean);
    EXPECT_EQ(rows[1]["kind"].text, "pure virtual");
    EXPECT_EQ(rows[1]["address"].kind, test::Json::Kind::null);
    EXPECT_TRUE(rows[1]["other_library"].boolean);
    EXPECT_EQ(rows[3]["row"].number, 3);
    EXPECT_EQ(rows[3]["distance"].number, 24);
}

TEST(VirtualTables, WithoutReadableNames) {
    const test::Bytes bytes = test::class_file(test::machines()[0], test::Linking::relative).build();
    EXPECT_EQ(test::tables_of(bytes, test::with_numbers(), "Timer", false).out, "VTable for _ZTV5Timer:\n    [0] _ZN5Timer4tickEv\n");
}

}  // namespace
}  // namespace abidump
