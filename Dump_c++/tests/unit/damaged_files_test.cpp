// Files that are cut off or changed. Whatever they contain, the library may only succeed or throw one of its two errors for
// files. The sanitizers of the test build see the reads outside of the memory.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>

#include "class_file.h"
#include "comparison.h"
#include "errors.h"
#include "reports.h"

namespace abidump {
namespace {

using test::Bytes;
using test::ElfBuilder;
using test::Linking;

struct Outcome {
    int succeeded = 0, partly = 0, refused = 0;
};

/// Runs every report. The file is copied into a buffer of its exact size, so that a sanitizer sees the first byte behind it.
void try_everything(const Bytes& contents, Outcome& outcome) {
    const std::vector<unsigned char> bytes(contents.begin(), contents.end());
    const auto attempt = [&](const auto& action) {
        try {
            ++(action().damaged ? outcome.partly : outcome.succeeded);
        } catch (const DamagedFile& error) {
            ++outcome.refused;
            EXPECT_GT(std::string(error.what()).size(), 10u);
        } catch (const UnsupportedFile& error) {
            ++outcome.refused;
            EXPECT_GT(std::string(error.what()).size(), 10u);
        }
    };
    SymbolOptions symbols;
    symbols.details = symbols.all = true;
    TableOptions tables;
    tables.details = tables.all = tables.aliases = tables.undefined = true;
    ClassOptions classes;
    classes.tree = true;
    attempt([&] { return test::symbols_of(bytes, symbols, "", false).result; });
    symbols.dynamic = true;
    attempt([&] { return test::symbols_of(bytes, symbols, "", false).result; });
    attempt([&] { return test::tables_of(bytes, tables, "", false).result; });
    attempt([&] { return test::classes_of(bytes, classes, "", false).result; });
    attempt([&] {
        LibrarySurface surface;
        surface.add(ElfFile(ByteView(bytes.data(), bytes.size())), false);
        compare(surface, LibrarySurface());
        ReportResult result;
        result.damaged = surface.damaged;
        return result;
    });
}

/// Files that together use every part of the reader.
std::vector<ElfBuilder> files() {
    const auto machine = [](const char* name) {
        for (const test::MachineRules& rules : test::machines()) {
            if (std::string(rules.name) == name) return rules;
        }
        throw std::logic_error(name);
    };
    std::vector<ElfBuilder> all;
    all.push_back(test::class_file(test::machines()[0], Linking::relative));
    all.push_back(test::class_file(test::machines()[0], Linking::packed));
    all.push_back(test::class_file(test::machines()[0], Linking::object_by_section));
    all.push_back(test::class_file(machine("x86"), Linking::object_by_symbol, {false}));
    test::ClassFileOptions options;
    options.without_section_headers = options.stripped = true;
    all.push_back(test::class_file(test::machines()[0], Linking::by_symbol, options));
    return all;
}

TEST(DamagedFiles, CutOffAtEveryByte) {
    for (ElfBuilder& elf : files()) {
        const Bytes whole = elf.build();
        ASSERT_LT(whole.size(), 20000u);
        Outcome outcome;
        for (std::size_t length = 0; length < whole.size(); ++length) {
            try_everything(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length)), outcome);
        }
        EXPECT_GT(outcome.refused, 0);
        Outcome complete;
        try_everything(whole, complete);
        EXPECT_EQ(complete.partly + complete.refused, 0);
    }
}

TEST(DamagedFiles, TheHeadersAtTheEndMustBeComplete) {
    // The section headers are the last thing in the file, so no shorter version can be valid.
    ElfBuilder elf = test::class_file(test::machines()[0], Linking::relative);
    const Bytes whole = elf.build();
    for (std::size_t length = 0; length < whole.size(); ++length) {
        EXPECT_THROW(ElfFile(ByteView(whole.data(), length)), std::runtime_error) << length;
    }
}

TEST(DamagedFiles, EveryHeaderFieldWithExtremeValues) {
    for (ElfBuilder& elf : files()) {
        const Bytes whole = elf.build();
        const bool big = elf.format().big;
        ASSERT_GT(elf.fields().size(), 13u);
        for (const ElfBuilder::Field& field : elf.fields()) {
            SCOPED_TRACE(field.name);
            const std::uint64_t old = test::peek(whole, field.offset, field.width, big);
            const std::uint64_t size = whole.size();
            for (const std::uint64_t value : {std::uint64_t{0}, std::uint64_t{1}, UINT64_MAX, UINT64_MAX >> 1, UINT64_MAX - 15, size - 1, size, size + 1,
                                              old - 1, old + 1, old * 2, std::uint64_t{0x7fffffff}, std::uint64_t{0x80000000}, std::uint64_t{0xfff1}}) {
                Bytes changed = whole;
                test::poke(changed, field.offset, value, field.width, big);
                Outcome outcome;
                try_everything(changed, outcome);
            }
        }
    }
}

TEST(DamagedFiles, RandomChangesWithFixedSeeds) {
    for (ElfBuilder& elf : files()) {
        const Bytes whole = elf.build();
        for (unsigned seed = 0; seed < 600; ++seed) {
            std::mt19937 random(seed);
            Bytes changed = whole;
            for (unsigned count = 1 + random() % 8; count > 0; --count) {
                const std::size_t offset = random() % changed.size();
                switch (random() % 4) {
                    case 0: changed[offset] = static_cast<unsigned char>(random()); break;
                    case 1: changed[offset] ^= static_cast<unsigned char>(1u << (random() % 8)); break;
                    case 2: changed[offset] = random() % 2 == 0 ? 0 : 0xff; break;
                    default:  // a piece of the file at another place
                        const std::size_t from = random() % changed.size();
                        const std::size_t length = std::min({std::size_t{1 + random() % 64}, changed.size() - from, changed.size() - offset});
                        std::copy_n(whole.begin() + static_cast<std::ptrdiff_t>(from), length, changed.begin() + static_cast<std::ptrdiff_t>(offset));
                }
            }
            SCOPED_TRACE(seed);
            Outcome outcome;
            try_everything(changed, outcome);
        }
    }
}

TEST(DamagedFiles, OneDamagedNameDoesNotHideTheOthers) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, Bytes(64)});
    elf.add_symbol({"first", 0, 8, ElfBuilder::function, 1, 0, text});
    elf.add_symbol({"second", 8, 8, ElfBuilder::function, 1, 0, text});
    elf.add_symbol({"third", 16, 8, ElfBuilder::function, 1, 0, text});
    Bytes bytes = elf.build();
    const std::size_t symbols = elf.section(elf.symbol_section()).offset;
    test::poke(bytes, symbols + 2 * 24, 0x7fffffff, 4);
    const test::Text report = test::symbols_of(bytes);
    EXPECT_EQ(report.out, "0x0000000000000000    first\n0x0000000000000008    (damaged name)\n0x0000000000000010    third\n");
    EXPECT_TRUE(report.result.damaged);
    EXPECT_TRUE(report.has_note("(.symtab): the name of symbol 2 is outside of the string table")) << report.notes();
    test::poke(bytes, symbols + 3 * 24, 0x7fffffff, 4);
    EXPECT_TRUE(test::symbols_of(bytes).has_note("the name of symbol 2 and 1 other are outside of the string table"));
}

TEST(DamagedFiles, NumbersInTheFileReserveNoMemory) {
    // A list with a huge claimed size is refused before anything is allocated for it.
    ElfBuilder elf = test::class_file(test::machines()[0], Linking::relative);
    const Bytes whole = elf.build();
    const auto start = std::chrono::steady_clock::now();
    for (const ElfBuilder::Field& field : elf.fields()) {
        Bytes changed = whole;
        test::poke(changed, field.offset, UINT64_MAX / 48, field.width);
        Outcome outcome;
        try_everything(changed, outcome);
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
}

}  // namespace
}  // namespace abidump
