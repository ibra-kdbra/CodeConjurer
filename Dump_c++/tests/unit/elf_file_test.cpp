#include "elf_file.h"

#include <gtest/gtest.h>

#include <algorithm>

#include "elf_builder.h"
#include "errors.h"
#include "reports.h"
#include "text.h"

namespace abidump {
namespace {

using test::Bytes;
using test::Data;
using test::ElfBuilder;
using test::Format;

ElfFile open(const Bytes& bytes) { return ElfFile(ByteView(bytes.data(), bytes.size())); }

std::string error_of(const Bytes& bytes) {
    try {
        test::symbols_of(bytes);
    } catch (const DamagedFile& error) {
        return error.what();
    } catch (const UnsupportedFile& error) {
        return std::string("not supported: ") + error.what();
    }
    return "";
}

const Format all_formats[] = {{8, false, 62}, {8, true, 21}, {4, false, 3}, {4, true, 20}};

/// An object file with a function, a variable and an undefined symbol.
ElfBuilder small_object(Format format) {
    ElfBuilder elf(format, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, Bytes(32, 0x90)});
    const std::uint32_t data = elf.add({".data", 1, 3, 0, Bytes(16)});
    elf.add_symbol({"_ZN3Car4openEib", 0x10, 8, ElfBuilder::function, ElfBuilder::global, 0, text});
    elf.add_symbol({"counter", 4, 4, ElfBuilder::data_object, ElfBuilder::local, 0, data});
    elf.add_symbol({"_ZN3Car5closeEv", 0, 0, ElfBuilder::notype, ElfBuilder::global, 0, 0});
    return elf;
}

const char small_object_text[] =
    "0x0000000000000010    Car::open(int, bool)\n"
    "0x0000000000000004    counter\n"
    "0x0000000000000000    Car::close()\n";

TEST(ElfFile, BothWordSizesAndByteOrders) {
    for (const Format& format : all_formats) {
        const Bytes bytes = small_object(format).build();
        const ElfFile file = open(bytes);
        EXPECT_EQ(file.word_size(), format.word);
        EXPECT_EQ(file.byte_order(), format.big ? ByteOrder::big : ByteOrder::little);
        EXPECT_EQ(file.machine(), format.machine);
        EXPECT_TRUE(file.is_object());
        ASSERT_NE(file.full_symbols(), nullptr);
        EXPECT_EQ(file.dynamic_symbols(), nullptr);
        EXPECT_EQ(test::symbols_of(bytes).out, small_object_text);
    }
    const Bytes bytes = small_object({4, true, 20}).build();
    EXPECT_EQ(open(bytes).description(), "PowerPC object file, 32 bit, big-endian");
}

TEST(ElfFile, UnusualButValidLayouts) {
    for (const Format& format : all_formats) {
        ElfBuilder elf = small_object(format);
        elf.bytes_before_section_headers = 3;
        EXPECT_EQ(test::symbols_of(elf.build()).out, small_object_text) << "section headers at an odd position";
        elf.extra_symbol_bytes = 5;
        EXPECT_EQ(test::symbols_of(elf.build()).out, small_object_text) << "larger symbols";
        elf.extra_header_bytes = 24;
        EXPECT_EQ(test::symbols_of(elf.build()).out, small_object_text) << "larger section headers";
        elf.symbols_last = true;
        const Bytes bytes = elf.build();
        EXPECT_EQ(test::symbols_of(bytes).out, small_object_text) << "the symbols are the last thing in the file";
        const ElfFile file = open(bytes);
        const Section& symbols = file.sections()[file.full_symbols()->section];
        EXPECT_EQ(symbols.offset + symbols.size, bytes.size());
    }
}

TEST(ElfFile, SectionWithoutDataMayPointAnywhere) {
    ElfBuilder elf = small_object({});
    ElfBuilder::Section bss{".bss", 8, 3};
    bss.memory_size = std::uint64_t{1} << 40;
    const std::uint32_t number = elf.add(bss);
    elf.add_symbol({"zeros", 0, 4, ElfBuilder::data_object, ElfBuilder::global, 0, number});
    const test::Text text = test::symbols_of(elf.build());
    EXPECT_NE(text.out.find("zeros"), std::string::npos);
    EXPECT_FALSE(text.result.damaged);
}

TEST(ElfFile, MoreSectionsThanTheHeaderCanCount) {
    for (const Format& format : {all_formats[0], all_formats[3]}) {
        ElfBuilder elf(format, ElfBuilder::object);
        std::uint32_t last = 0;
        for (int i = 0; i < 65400; ++i) last = elf.add({"s", 1, 6});
        elf.section(last).data = Bytes(8);
        elf.add_symbol({"early", 1, 0, ElfBuilder::function, ElfBuilder::global, 0, 5});
        elf.add_symbol({"late", 2, 0, ElfBuilder::function, ElfBuilder::global, 0, last});
        elf.add_symbol({"fixed", 3, 0, ElfBuilder::notype, ElfBuilder::global, 0, 0xfff1});
        const Bytes bytes = elf.build();
        const ElfFile file = open(bytes);
        EXPECT_GT(file.sections().size(), 65400u);
        const std::vector<Symbol>& symbols = file.full_symbols()->symbols;
        ASSERT_EQ(symbols.size(), 4u);
        EXPECT_EQ(symbols[1].section, 5u);
        EXPECT_EQ(symbols[2].section, last);
        EXPECT_GE(symbols[2].section, 0xff00u);
        EXPECT_EQ(symbols[3].home, Symbol::Home::absolute);
        EXPECT_EQ(test::symbols_of(bytes).out,
                  "0x0000000000000001    early\n0x0000000000000002    late\n0x0000000000000003    fixed\n");
    }
}

TEST(ElfFile, KindsOfFiles) {
    for (const auto& [type, text] : {std::pair<std::uint16_t, const char*>{2, "x86-64 program, 64 bit, little-endian"},
                                     {3, "x86-64 shared library or position independent program, 64 bit, little-endian"}}) {
        ElfBuilder elf({}, type);
        elf.add_symbol({"x"});
        const Bytes bytes = elf.build();
        EXPECT_EQ(open(bytes).description(), text);
    }
    EXPECT_NE(error_of(ElfBuilder({}, 4).build()).find("not supported: a memory image"), std::string::npos);
    EXPECT_NE(error_of(ElfBuilder({}, 0xfe00).build()).find("not supported: ELF files of type 65024"), std::string::npos);
}

TEST(ElfFile, OtherFilesGetAHint) {
    EXPECT_EQ(error_of({}), "the file is empty");
    EXPECT_EQ(error_of({'h', 'e', 'l', 'l', 'o'}), "not an ELF file");
    EXPECT_EQ(error_of({'M', 'Z', 0x90, 0}), "not an ELF file (it looks like a Windows program)");
    EXPECT_EQ(error_of({0xcf, 0xfa, 0xed, 0xfe, 7}), "not an ELF file (it looks like a macOS program)");
    EXPECT_EQ(error_of({'B', 'C', 0xc0, 0xde}), "not an ELF file (it looks like LLVM bitcode, the result of clang -flto)");
    EXPECT_EQ(error_of({0x7f, 'E', 'L', 'F'}), "the ELF header ends at 0x34, but the file has only 0x4 bytes");
}

/// Changes one header field and returns the message.
std::string error_with(ElfBuilder elf, const std::string& field, std::uint64_t value) {
    Bytes bytes = elf.build();
    for (const ElfBuilder::Field& f : elf.fields()) {
        if (f.name != field) continue;
        test::poke(bytes, f.offset, value, f.width, elf.format().big);
        return error_of(bytes);
    }
    ADD_FAILURE() << "there is no field " << field;
    return "";
}

TEST(ElfFile, MessagesNameTheThingAndItsPosition) {
    const ElfBuilder elf = small_object({});
    EXPECT_EQ(error_with(elf, "class", 3), "byte 4 of the ELF header must be 1 (32 bit) or 2 (64 bit), but is 3");
    EXPECT_EQ(error_with(elf, "byte order", 0), "byte 5 of the ELF header must be 1 (little-endian) or 2 (big-endian), but is 0");
    EXPECT_EQ(error_with(elf, "e_shentsize", 0),
              "the entries of the section header table must have at least 64 bytes, but the header says 0");
    EXPECT_EQ(error_with(elf, "e_shoff", UINT64_MAX),
              "the first section header ends at 0xffffffffffffffff, but the file has only " + hex(ElfBuilder(elf).build().size()) + " bytes");
    EXPECT_EQ(error_with(elf, "e_shoff", 0), "the header counts 7 sections, but gives no position for their table");
    EXPECT_NE(error_with(elf, "e_shnum", 0xfeff).find("the section header table ends at 0x"), std::string::npos);
    EXPECT_EQ(error_with(elf, "e_shstrndx", 200), "the names of the sections should be in section 200, but the file has only 7 sections");
    EXPECT_EQ(error_with(elf, "e_shstrndx", 1), "section 1 should hold the names of the sections, but is not a string table");
    EXPECT_NE(error_with(elf, "section 2 .data: sh_name", 100000).find("the name of section 2 at 0x186a0"), std::string::npos);
    EXPECT_NE(error_with(elf, "section 4 .strtab: sh_size", 100000).find("section 4 (.strtab) ends at 0x"), std::string::npos);
    EXPECT_NE(error_with(elf, "section 1 .text: sh_offset", UINT64_MAX - 5).find("section 1 (.text) ends at 0xffffffffffffffff"), std::string::npos);
    EXPECT_EQ(error_with(elf, "section 3 .symtab: sh_entsize", 0),
              "section 3 (.symtab): the entries of a symbol table must have at least 24 bytes, but the section header says 0");
    EXPECT_EQ(error_with(elf, "section 3 .symtab: sh_size", 90),
              "section 3 (.symtab) has 0x5a bytes, which is not a multiple of its entry size 24");
    for (const std::uint64_t link : {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{3}, std::uint64_t{99}}) {
        EXPECT_EQ(error_with(elf, "section 3 .symtab: sh_link", link),
                  "section 3 (.symtab): the names should be in section " + std::to_string(link) + ", which is not a string table");
    }
}

TEST(ElfFile, SymbolInASectionThatDoesNotExist) {
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add({".text", 1, 6});
    elf.add_symbol({"lost", 0, 0, 2, 1, 0, 77});
    EXPECT_EQ(error_of(elf.build()), "section 2 (.symtab): symbol 1 is in section 77, but the file has only 6 sections");
}

TEST(ElfFile, SymbolThatNeedsALongNumberWithoutATable) {
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add_symbol({"lost", 0, 0, 2, 1, 0, 0});
    Bytes bytes = elf.build();
    test::poke(bytes, elf.section(elf.symbol_section()).offset + 24 + 6, 0xffff, 2);
    EXPECT_NE(error_of(bytes).find("symbol 1 needs a table of long section numbers"), std::string::npos);
}

TEST(ElfFile, OneDamagedNameDoesNotHideTheOthers) {
    ElfBuilder elf = small_object({});
    Bytes bytes = elf.build();
    test::poke(bytes, elf.section(elf.symbol_section()).offset + 2 * 24, 0x7fffffff, 4);
    const test::Text text = test::symbols_of(bytes);
    EXPECT_EQ(text.out,
              "0x0000000000000010    Car::open(int, bool)\n"
              "0x0000000000000004    (damaged name)\n"
              "0x0000000000000000    Car::close()\n");
    EXPECT_TRUE(text.result.damaged);
}

TEST(ElfFile, NamesTableWithoutAnEnd) {
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add_symbol({"first"});
    elf.add_symbol({"last"});
    Bytes bytes = elf.build();
    const std::size_t names = elf.section(elf.symbol_section() + 1).offset;
    bytes[names + 1 + 5 + 1 + 4] = 'x';  // the zero byte behind the last name
    const test::Text text = test::symbols_of(bytes);
    EXPECT_EQ(text.out, "0x0000000000000000    first\n0x0000000000000000    (damaged name)\n");
    EXPECT_TRUE(text.result.damaged);
}

// ---- files without section headers ------------------------------------------------------------------------------------

enum class Counting { hash, gnu_hash, neither };

/// A shared library as `sstrip` leaves it: only the program headers lead to the symbols.
Bytes library_without_sections(Format format, Counting counting, std::uint64_t* symbol_address = nullptr) {
    ElfBuilder elf(format, ElfBuilder::shared);
    elf.with_section_headers = false;
    const std::uint32_t text = elf.add({".text", 1, 6, 0x1000, Bytes(64, 1)});
    elf.dynamic_symbol_address = 0x2000;
    elf.dynamic_string_address = 0x2000 + 3 * (format.word == 8 ? 24 : 16);  // directly behind the symbols
    const std::uint32_t symbols = elf.dynamic_symbol_section();
    elf.add_dynamic_symbol({"_ZN3Car4openEib", 0x1010, 8, 2, 1, 0, text});
    elf.add_dynamic_symbol({"puts", 0, 0, 2, 1, 0, 0});
    std::uint32_t hash = 0;
    if (counting == Counting::hash) {
        Data table(format);
        table.number(1, 4).number(3, 4).number(1, 4).zeros(12);
        hash = elf.add({".hash", 5, 2, 0x3000, table.bytes()});
    } else if (counting == Counting::gnu_hash) {
        // One bucket; the chain covers the symbols 1 and 2, the last one has an odd number.
        Data table(format);
        table.number(1, 4).number(1, 4).number(1, 4).number(5, 4).word(0).number(1, 4).number(0x10, 4).number(0x21, 4);
        hash = elf.add({".gnu.hash", 0x6ffffff6, 2, 0x3000, table.bytes()});
    }
    Data dynamic(format);
    dynamic.word(6).word(0x2000).word(5).word(elf.dynamic_string_address).word(10).word(22).word(11).word(format.word == 8 ? 24 : 16);
    if (counting == Counting::hash) dynamic.word(4).word(0x3000);
    if (counting == Counting::gnu_hash) dynamic.word(0x6ffffef5).word(0x3000);
    dynamic.word(0).word(0);
    const std::uint32_t dynamic_section = elf.add({".dynamic", 6, 3, 0x4000, dynamic.bytes()});
    elf.add_segment({1, 5, text});
    elf.add_segment({1, 4, symbols});
    elf.add_segment({1, 4, symbols + 1});
    if (hash != 0) elf.add_segment({1, 4, hash});
    elf.add_segment({1, 6, dynamic_section});
    elf.add_segment({2, 6, dynamic_section});
    if (symbol_address != nullptr) *symbol_address = 0x2000;
    return elf.build();
}

TEST(ElfFile, WithoutSectionHeadersTheLoaderTablesAreUsed) {
    for (const Format& format : all_formats) {
        for (const Counting counting : {Counting::hash, Counting::gnu_hash, Counting::neither}) {
            const Bytes bytes = library_without_sections(format, counting);
            const test::Text text = test::symbols_of(bytes);
            EXPECT_EQ(text.out, "0x0000000000001010    Car::open(int, bool)\n0x0000000000000000    puts\n")
                << format.word << " bytes, method " << static_cast<int>(counting);
            EXPECT_TRUE(text.has_note("no section headers")) << text.notes();
        }
    }
}

TEST(ElfFile, DamagedLoaderTables) {
    const Format format;
    Bytes bytes = library_without_sections(format, Counting::hash);
    // The number of symbols in the hash table: search for the bytes 1, 3, 1 of the table.
    const Bytes wanted = Data(format).number(1, 4).number(3, 4).number(1, 4).bytes();
    const auto hash = std::search(bytes.begin(), bytes.end(), wanted.begin(), wanted.end());
    ASSERT_NE(hash, bytes.end());
    test::poke(bytes, static_cast<std::size_t>(hash - bytes.begin()) + 4, 0xffffffff, 4);
    EXPECT_NE(error_of(bytes).find("counts 4294967295 symbols, more than the file can hold"), std::string::npos) << error_of(bytes);
}

TEST(ElfFile, CompressedRelocationsAreRefused) {
    // The forms of LLVM (CREL) and Android. Without them the slots would look empty.
    for (const std::uint32_t type : {0x40000014u, 0x60000001u, 0x60000002u}) {
        for (const std::uint16_t kind : {ElfBuilder::shared, ElfBuilder::object}) {
            if (kind == ElfBuilder::object && type != 0x40000014u) continue;  // Android has them only in libraries
            ElfBuilder elf({}, kind);
            const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, 0x2000, Bytes(24)});
            elf.add_symbol({"_ZTV1A", kind == ElfBuilder::object ? 0u : 0x2000u, 24, 1, 1, 0, data});
            const std::uint32_t list = elf.add({".relocations", type, 2, 0x3000, Bytes(8, 1)});
            elf.section(list).info = data;
            try {
                test::tables_of(elf.build());
                ADD_FAILURE() << type;
            } catch (const UnsupportedFile& error) {
                EXPECT_NE(std::string(error.what()).find("compressed form of relocations"), std::string::npos) << error.what();
            }
        }
    }
}

TEST(ElfFile, NoSymbolsAtAll) {
    ElfBuilder elf({}, ElfBuilder::program);
    elf.add({".text", 1, 6, 0x401000, Bytes(16)});
    const test::Text text = test::symbols_of(elf.build());
    EXPECT_EQ(text.out, "");
    EXPECT_FALSE(text.result.found);
    EXPECT_FALSE(text.result.damaged);
    EXPECT_NE(text.result.reason, "");
}

TEST(ElfFile, OverlappingNamesCannotMultiplyTheWork) {
    // Every symbol uses the end of the same very long name.
    ElfBuilder elf({}, ElfBuilder::object);
    elf.add_symbol({std::string(100000, 'n')});
    for (int i = 0; i < 20000; ++i) elf.add_symbol({""});
    Bytes bytes = elf.build();
    const std::size_t symbols = elf.section(elf.symbol_section()).offset;
    for (std::size_t i = 1; i <= 20000; ++i) test::poke(bytes, symbols + i * 24, 1 + i % 50, 4);
    EXPECT_NE(error_of(bytes).find("overlap in a way that no linker produces"), std::string::npos);
}

TEST(ElfFile, VersionsBelongToTheNameInTheFile) {
    EXPECT_EQ(without_version("puts@GLIBC_2.2.5"), "puts");
    EXPECT_EQ(without_version("puts@@GLIBC_2.2.5"), "puts");
    EXPECT_EQ(without_version("puts"), "puts");
    EXPECT_EQ(without_version("@odd"), "@odd") << "a name that begins with the character";
}

}  // namespace
}  // namespace abidump
