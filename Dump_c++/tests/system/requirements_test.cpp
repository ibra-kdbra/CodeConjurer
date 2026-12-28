// One test for each mistake that is easy to make in a program of this kind.
#include <gtest/gtest.h>

#include <algorithm>

#include "class_file.h"
#include "process.h"
#include "samples.h"
#include "tables.h"

namespace abidump::test {
namespace {

class Mistakes : public testing::Test {
protected:
    /// Runs the program with a file written by the test.
    RunResult run(const Bytes& bytes, std::vector<std::string> arguments) {
        arguments.insert(arguments.begin(), folder.write("file", bytes));
        return run_program(arguments);
    }
    TemporaryFolder folder;
};

/// A table of `A` with a function in each of the places that `addresses` names.
ElfBuilder program_with_table(const std::vector<std::uint64_t>& addresses) {
    ElfBuilder elf({}, ElfBuilder::program);
    const std::uint32_t text = elf.add({".text", 1, 6, 0x401000, Bytes(256)});
    Data words{Format()};
    words.word(0).word(0);
    for (const std::uint64_t address : addresses) words.word(address);
    const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, 0x402000, words.bytes()});
    elf.add_symbol({"_ZN1A1fEv", 0x401000, 16, ElfBuilder::function, ElfBuilder::global, 0, text});
    elf.add_symbol({"_ZN1A1gEv", 0x401010, 16, ElfBuilder::function, ElfBuilder::global, 0, text});
    elf.add_symbol({"_ZTV1A", 0x402000, words.size(), ElfBuilder::data_object, ElfBuilder::global, 0, data});
    return elf;
}

const char* const arm = "arm";
const MachineRules& machine(const std::string& name) {
    const std::vector<MachineRules>& all = machines();
    return *std::find_if(all.begin(), all.end(), [&](const MachineRules& rules) { return name == rules.name; });
}

TEST_F(Mistakes, TheFirstFunctionHasTheNumberZero) {
    EXPECT_EQ(run(program_with_table({0x401000, 0x401010}).build(), {"vtables", "--ids"}).out, "VTable for A:\n    [0] A::f()\n    [1] A::g()\n");
}

TEST_F(Mistakes, TablesThatTheLoaderFillsAreNotEmpty) {
    for (const Linking linking : {Linking::relative, Linking::packed, Linking::by_symbol, Linking::global_data, Linking::fixed_address}) {
        const Bytes bytes = class_file(machines()[0], linking).build();
        EXPECT_EQ(to_text(tables_in(run(bytes, {"vtables", "--ids", "Radio|Sender|Timer"}).out)), to_text(tables_in(expected_tables(8))));
    }
}

TEST_F(Mistakes, TableDoesNotEndTooEarly) {
    ElfBuilder elf = program_with_table({0x400000, 0x401000, 0x401080, 0, 0x401010});
    elf.add_symbol({"_ZN1A4coldEv", 0x400000, 16, ElfBuilder::function, ElfBuilder::global, 0, elf.add({".text.unlikely", 1, 6, 0x400000, Bytes(16)})});
    EXPECT_EQ(run(elf.build(), {"vtables", "--ids"}).out,
              "VTable for A:\n    [0] A::cold()\n    [1] A::f()\n    [2] 0x401080 (no symbol)\n    [3] (null)\n    [4] A::g()\n");
    const std::string both = run(class_file(machines()[0], Linking::relative).build(), {"vtables", "--ids", "Radio"}).out;
    EXPECT_NE(both.find("[1] (pure virtual)\n    [2] Sender::name()"), std::string::npos) << both;
    EXPECT_NE(both.find("Part for Timer"), std::string::npos) << both;
}

TEST_F(Mistakes, TableDoesNotRunIntoTheNextOne) {
    ElfBuilder elf = program_with_table({0x401000, 0, 0, 0x401010});
    ElfBuilder::Symbol second{"_ZTV1B", 0x402018, 24, ElfBuilder::data_object, ElfBuilder::global, 0, 2};
    elf.add_symbol(second);
    Bytes bytes = elf.build();
    // The table of A ends behind its first row.
    const std::size_t symbols = elf.section(elf.symbol_section()).offset;
    poke(bytes, symbols + 3 * 24 + 16, 24, 8);
    EXPECT_EQ(run(bytes, {"vtables", "--ids"}).out, "VTable for A:\n    [0] A::f()\nVTable for B:\n    [0] A::g()\n");
}

TEST_F(Mistakes, ClassesWithVirtualBasesHaveRows) {
    GET_SAMPLE(path, "shapes", "gcc", "shared");
    const Tables tables = tables_of_file(path);
    EXPECT_GE(tables.at("VTable for shapes::Left:").size(), 8u);
    EXPECT_GE(tables.at("VTable for shapes::Bottom:").size(), 14u);
}

TEST_F(Mistakes, MappingMarksAreNoFunctions) {
    ElfBuilder elf = class_file(machine(arm), Linking::relative);
    for (std::uint64_t address = 0x10000; address < 0x10040; address += 8) elf.add_symbol({"$a", address, 0, 0, 0, 0, 1});
    const std::string out = run(elf.build(), {"vtables", "--ids"}).out;
    EXPECT_EQ(to_text(tables_in(out)), to_text(tables_in(expected_tables(4))));
    EXPECT_EQ(run(elf.build(), {"symbols", "\\$a"}).status, 1);
}

TEST_F(Mistakes, TablesOfOtherLibrariesAreNotShownAsEmpty) {
    const RunResult result = run(class_file(machines()[0], Linking::by_symbol).build(), {"vtables"});
    EXPECT_EQ(result.out.find("__cxxabiv1"), std::string::npos) << result.out;
}

TEST_F(Mistakes, FileWithoutTheUsualSectionForCode) {
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add_symbol({"_ZTV1A", 0, 24, ElfBuilder::data_object, 1, 0, elf.add({".mydata", 1, 3, 0, Bytes(24)})});
    const RunResult result = run(elf.build(), {"vtables", "--ids"});
    EXPECT_EQ(result.status, 0) << result.err;
    EXPECT_EQ(result.out, "VTable for A:\n    [0] (null)\n");
}

TEST_F(Mistakes, NoFileIsIgnoredSilently) {
    const Bytes big_endian = class_file(machine("ppc64 big-endian"), Linking::relative).build();
    EXPECT_EQ(to_text(tables_in(run(big_endian, {"vtables", "--ids"}).out)), to_text(tables_in(expected_tables(8))));
    ClassFileOptions options;
    options.stripped = true;
    EXPECT_NE(run(class_file(machines()[0], Linking::relative, options).build(), {"symbols"}).out, "");
    Bytes cut = class_file(machines()[0], Linking::relative).build();
    cut.resize(cut.size() / 2);
    for (const char* command : {"symbols", "vtables", "classes"}) {
        const RunResult result = run(cut, {command});
        EXPECT_EQ(result.status, 3);
        EXPECT_NE(result.err.find(" ends at 0x"), std::string::npos) << result.err;
        EXPECT_NE(result.err.find("but the file has only 0x"), std::string::npos) << result.err;
    }
}

TEST_F(Mistakes, EntrySizeOfZero) {
    ElfBuilder elf = class_file(machines()[0], Linking::relative);
    Bytes bytes = elf.build();
    for (const ElfBuilder::Field& field : elf.fields()) {
        if (field.name.find("sh_entsize") != std::string::npos) poke(bytes, field.offset, 0, field.width);
    }
    const RunResult result = run(bytes, {"symbols"});
    EXPECT_EQ(result.status, 3);
    EXPECT_NE(result.err.find("bytes"), std::string::npos) << result.err;
}

TEST_F(Mistakes, SymbolTableAsTheLastThingInTheFile) {
    ElfBuilder elf = program_with_table({0x401000});
    elf.symbols_last = true;
    EXPECT_EQ(run(elf.build(), {"vtables", "--ids"}).out, "VTable for A:\n    [0] A::f()\n");
    GET_SAMPLE(path, "fleet", "clang", "object");
    EXPECT_EQ(run_program({path, "symbols"}).status, 0);
}

TEST_F(Mistakes, NamesFromOtherLibrariesAreReadable) {
    const std::string out = run(class_file(machines()[0], Linking::by_symbol).build(), {"symbols", "--undefined"}).out;
    EXPECT_NE(out.find("vtable for __cxxabiv1::__class_type_info"), std::string::npos) << out;
    GET_SAMPLE(path, "plugin", "gcc", "shared");
    EXPECT_NE(run_program({path, "vtables"}).out.find("Plugin::stop() const (other library)"), std::string::npos);
}

TEST_F(Mistakes, CNamesAreNotTypes) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, Bytes(16)});
    for (const char* name : {"f", "i", "x", "s"}) elf.add_symbol({name, 0, 1, ElfBuilder::function, 1, 0, text});
    EXPECT_EQ(run(elf.build(), {"symbols"}).out, "0x0000000000000000    f\n0x0000000000000000    i\n0x0000000000000000    x\n0x0000000000000000    s\n");
}

TEST_F(Mistakes, ConstructorsOfClassesWithATagHaveNames) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, Bytes(16)});
    elf.add_symbol({"_ZN5ShapeB2v2D1Ev", 0, 1, ElfBuilder::function, 1, 0, text});
    elf.add_symbol({"_ZN5ShapeB2v2C1Ev", 1, 1, ElfBuilder::function, 1, 0, text});
    EXPECT_EQ(run(elf.build(), {"symbols"}).out,
              "0x0000000000000000    Shape[abi:v2]::~Shape()\n0x0000000000000001    Shape[abi:v2]::Shape()\n");
}

TEST_F(Mistakes, FiltersAreNeverIgnored) {
    const Bytes bytes = program_with_table({0x401000}).build();
    EXPECT_EQ(run(bytes, {"symbols", "[abc"}).status, 2);
    EXPECT_EQ(run(bytes, {"symbols", "[abc"}).out, "");
    EXPECT_EQ(run(bytes, {"symbols", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}).status, 1);
    EXPECT_EQ(split_lines(run(bytes, {"symbols", "A::f|A::g"}).out).size(), 2u);
    EXPECT_EQ(split_lines(run(bytes, {"symbols", "--show-mangled", "A::f"}).out).size(), 1u);
}

TEST_F(Mistakes, ErrorsAreNotResults) {
    const RunResult result = run_program({folder.path("missing"), "symbols"});
    EXPECT_EQ(result.out, "");
    EXPECT_NE(result.err, "");
    EXPECT_NE(result.status, 0);
}

TEST_F(Mistakes, TheHelpNamesEveryOptionOfTheTables) {
    const std::string help = run_program({"--help"}).out;
    for (const char* option : {"--ids", "--details", "--aliases", "--undefined", "--all"}) EXPECT_NE(help.find(option), std::string::npos) << option;
}

}  // namespace
}  // namespace abidump::test
