#include <gtest/gtest.h>

#include "elf_builder.h"
#include "reports.h"
#include "text.h"

namespace abidump {
namespace {

using test::ElfBuilder;

/// Every kind of entry that a symbol table can have.
ElfBuilder library() {
    ElfBuilder elf({}, ElfBuilder::shared);
    const std::uint32_t text = elf.add({".text", 1, 6, 0x1000, test::Bytes(256)});
    const std::uint32_t data = elf.add({".data", 1, 3, 0x2000, test::Bytes(256)});
    elf.add_symbol({"", 0x1000, 0, ElfBuilder::section_symbol, ElfBuilder::local, 0, text});
    elf.add_symbol({"file.cpp", 0, 0, ElfBuilder::file_symbol, ElfBuilder::local, 0, 0xfff1});
    elf.add_symbol({"", 0x1004, 0, ElfBuilder::notype, ElfBuilder::local, 0, text});
    elf.add_symbol({"_ZL5countv", 0x1030, 16, ElfBuilder::function, ElfBuilder::local, 0, text});
    elf.add_symbol({"_ZN3Car4openEib", 0x1010, 32, ElfBuilder::function, ElfBuilder::global, 0, text});
    elf.add_symbol({"_ZN3Car4hornE", 0x2000, 4, ElfBuilder::data_object, ElfBuilder::weak, 0, data});
    elf.add_symbol({"_ZN3Car6secretEv", 0x1050, 8, ElfBuilder::function, ElfBuilder::local, 2, text});
    elf.add_symbol({"slot", 0x10, 8, ElfBuilder::tls, ElfBuilder::global, 0, data});
    elf.add_symbol({"_ZN5Radio4tuneEd@LIB_2", 0, 0, ElfBuilder::function, ElfBuilder::global, 0, 0});
    elf.add_symbol({"limit", 0x7fff, 0, ElfBuilder::notype, ElfBuilder::global, 0, 0xfff1});
    elf.add_dynamic_symbol({"_ZN3Car4openEib", 0x1010, 32, ElfBuilder::function, ElfBuilder::global, 0, text});
    elf.add_dynamic_symbol({"_ZN3Car4hornE", 0x2000, 4, ElfBuilder::data_object, ElfBuilder::weak, 0, data});
    elf.add_dynamic_symbol({"_ZN5Radio4tuneEd", 0, 0, ElfBuilder::function, ElfBuilder::global, 0, 0});
    return elf;
}

std::string names_only(const std::string& text) {
    std::string names;
    for (const std::string& line : test::lines_of(text)) names += line.substr(22) + "\n";
    return names;
}

TEST(Symbols, DefaultLines) {
    EXPECT_EQ(test::symbols_of(library().build()).out,
              "0x0000000000001030    count()\n"
              "0x0000000000001010    Car::open(int, bool)\n"
              "0x0000000000002000    Car::horn\n"
              "0x0000000000001050    Car::secret()\n"
              "0x0000000000000010    slot\n"
              "0x0000000000000000    Radio::tune(double)@LIB_2\n"
              "0x0000000000007FFF    limit\n");
}

TEST(Symbols, MangledNames) {
    SymbolOptions options;
    options.show_mangled = true;
    EXPECT_EQ(test::lines_of(test::symbols_of(library().build(), options, "horn").out),
              std::vector<std::string>{"0x0000000000002000    _ZN3Car4hornE    Car::horn"});
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options, "slot|limit").out), "slot\nlimit\n");  // C names once
    EXPECT_EQ(names_only(test::symbols_of(library().build(), {}, "open", false).out), "_ZN3Car4openEib\n");
}

TEST(Symbols, Details) {
    SymbolOptions options;
    options.details = true;
    EXPECT_EQ(test::symbols_of(library().build(), options).out,
              "0x0000000000001030          16  function      local   default    .text      count()\n"
              "0x0000000000001010          32  function      global  default    .text      Car::open(int, bool)\n"
              "0x0000000000002000           4  object        weak    default    .data      Car::horn\n"
              "0x0000000000001050           8  function      local   hidden     .text      Car::secret()\n"
              "0x0000000000000010           8  thread-local  global  default    .data      slot\n"
              "0x0000000000000000           0  function      global  default    undefined  Radio::tune(double)@LIB_2\n"
              "0x0000000000007FFF           0  other         global  default    absolute   limit\n");
}

TEST(Symbols, Order) {
    SymbolOptions options;
    options.order = SymbolOptions::Order::address;
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options).out),
              "Radio::tune(double)@LIB_2\nslot\nCar::open(int, bool)\ncount()\nCar::secret()\nCar::horn\nlimit\n");
    options.order = SymbolOptions::Order::name;
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options).out),
              "Car::horn\nCar::open(int, bool)\nCar::secret()\nRadio::tune(double)@LIB_2\ncount()\nlimit\nslot\n");
    options.order = SymbolOptions::Order::size;
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options).out),
              "Radio::tune(double)@LIB_2\nlimit\nCar::horn\nCar::secret()\nslot\ncount()\nCar::open(int, bool)\n")
        << "equal sizes keep the order of the file";
}

TEST(Symbols, Selections) {
    SymbolOptions options;
    options.only_undefined = true;
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options).out), "Radio::tune(double)@LIB_2\n");
    options = {};
    options.only_defined = true;
    EXPECT_EQ(test::lines_of(test::symbols_of(library().build(), options).out).size(), 6u);
    options = {};
    options.only_exported = true;
    EXPECT_EQ(names_only(test::symbols_of(library().build(), options).out), "Car::open(int, bool)\nCar::horn\n");
    options = {};
    options.dynamic = true;
    const test::Text dynamic = test::symbols_of(library().build(), options);
    EXPECT_EQ(names_only(dynamic.out), "Car::open(int, bool)\nCar::horn\nRadio::tune(double)\n");
    EXPECT_EQ(dynamic.notes(), "") << "it was asked for";
}

TEST(Symbols, AuxiliaryEntriesOnlyWithAll) {
    SymbolOptions options;
    options.all = true;
    const std::vector<std::string> lines = test::lines_of(test::symbols_of(library().build(), options).out);
    EXPECT_EQ(lines.size(), 11u) << "with the empty entry at the start";
    EXPECT_EQ(lines[2], "0x0000000000000000    file.cpp");
    for (const auto& [machine, mark, shown] : {std::tuple<std::uint16_t, const char*, bool>{40, "$t", false}, {183, "$x.5", false}, {62, "$d", true}}) {
        ElfBuilder elf({8, false, machine}, ElfBuilder::object);
        elf.add_symbol({mark, 0, 0, 0, 0, 0, elf.add({".text", 1, 6, 0, test::Bytes(4)})});
        EXPECT_EQ(test::symbols_of(elf.build()).result.found, shown) << mark;
        EXPECT_TRUE(test::symbols_of(elf.build(), options).result.found) << mark;
    }
}

TEST(Symbols, StrippedFileUsesTheDynamicTableAndSaysSo) {
    ElfBuilder elf({}, ElfBuilder::shared);
    elf.add_dynamic_symbol({"_ZN3Car4openEib", 0x1010, 32, 2, 1, 0, elf.add({".text", 1, 6, 0x1000, test::Bytes(64)})});
    const test::Text text = test::symbols_of(elf.build());
    EXPECT_EQ(names_only(text.out), "Car::open(int, bool)\n");
    EXPECT_TRUE(text.has_note("no full symbol table")) << text.notes();
    EXPECT_EQ(test::symbols_json(elf.build())["table"].text, "dynamic");
}

TEST(Symbols, FilterLooksAtBothNames) {
    EXPECT_EQ(names_only(test::symbols_of(library().build(), {}, "^Car::(open|horn)").out), "Car::open(int, bool)\nCar::horn\n");
    EXPECT_EQ(names_only(test::symbols_of(library().build(), {}, "^_ZN3Car4").out), "Car::open(int, bool)\nCar::horn\n");
    const test::Text nothing = test::symbols_of(library().build(), {}, "bicycle");
    EXPECT_FALSE(nothing.result.found);
    EXPECT_EQ(nothing.result.reason, "no symbol matches the filter");
}

TEST(Symbols, ThumbMarkIsNotPartOfTheAddress) {
    ElfBuilder elf({4, false, 40}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, test::Bytes(32)});
    elf.add_symbol({"thumb", 0x11, 2, ElfBuilder::function, 1, 0, text});
    elf.add_symbol({"label", 0x13, 0, ElfBuilder::notype, 1, 0, text});
    EXPECT_EQ(test::symbols_of(elf.build()).out, "0x0000000000000010    thumb\n0x0000000000000013    label\n");
}

TEST(Symbols, NamesCannotSendCommandsToTheTerminal) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".te\x1bxt", 1, 6, 0, test::Bytes(32)});
    elf.add_symbol({"a\x1b[2Jb\nc", 0, 0, 2, 1, 0, text});
    elf.add_symbol({"\xff\xfe", 1, 0, 2, 1, 0, text});
    elf.add_symbol({"\xc3\xa4", 2, 0, 2, 1, 0, text});
    SymbolOptions options;
    options.details = options.show_mangled = true;
    const std::string out = test::symbols_of(elf.build(), options).out;
    EXPECT_EQ(out.find('\x1b'), std::string::npos);
    EXPECT_EQ(test::lines_of(out).size(), 3u);
    EXPECT_NE(out.find("a\\x1b[2Jb\\x0ac"), std::string::npos) << out;
    EXPECT_NE(out.find("\\xff\\xfe"), std::string::npos) << out;
    EXPECT_NE(out.find("\xc3\xa4"), std::string::npos) << out;
    const test::Json json = test::symbols_json(elf.build());
    EXPECT_EQ(json["symbols"][0]["name"].text, "a\x1b[2Jb\nc");
    EXPECT_EQ(json["symbols"][1]["name"].text, "\\xff\\xfe");
}

TEST(Symbols, Json) {
    const test::Json json = test::symbols_json(library().build());
    EXPECT_EQ(json["file"].text, "memory");
    EXPECT_EQ(json["table"].text, "full");
    ASSERT_EQ(json["symbols"].items.size(), 7u);
    const test::Json& open = json["symbols"][1];
    EXPECT_EQ(open["address"].text, "0x1010");
    EXPECT_EQ(open["size"].number, 32);
    EXPECT_EQ(open["kind"].text, "function");
    EXPECT_EQ(open["binding"].text, "global");
    EXPECT_EQ(open["visibility"].text, "default");
    EXPECT_EQ(open["section"].text, ".text");
    EXPECT_EQ(open["name"].text, "Car::open(int, bool)");
    EXPECT_EQ(open["mangled"].text, "_ZN3Car4openEib");
}

TEST(Symbols, UnknownNamesAreCounted) {
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add_symbol({"_Zbroken"});
    elf.add_symbol({"_Zbroken2"});
    elf.add_symbol({"_Z1f" + std::string(20000, 'i')});
    const test::Text text = test::symbols_of(elf.build());
    EXPECT_NE(text.out.find("    _Zbroken\n"), std::string::npos);
    EXPECT_TRUE(text.has_note("2 C++ names are not known to the C++ runtime")) << text.notes();
    EXPECT_TRUE(text.has_note("1 C++ name is too long in readable form")) << text.notes();
    EXPECT_FALSE(text.result.damaged);
}

}  // namespace
}  // namespace abidump
