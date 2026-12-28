// The time grows with the size of the file and not with its square.
#include <gtest/gtest.h>

#include "elf_builder.h"
#include "process.h"
#include "tables.h"

namespace abidump::test {
namespace {

constexpr std::uint64_t code_address = 0x1000000, data_address = 0x2000000;

struct Shape {
    int functions = 200000, tables = 10000, rows = 12;
    bool one_address = false;  ///< all functions are the same code
};

/// A program whose tables contain the functions one after the other.
Bytes large_file(const Shape& shape) {
    ElfBuilder elf({}, ElfBuilder::program);
    const std::uint32_t text = elf.add({".text", 1, 6, code_address, Bytes(static_cast<std::size_t>(shape.functions) * 4)});
    const auto address = [&](int function) { return code_address + (shape.one_address ? 0 : 4 * static_cast<std::uint64_t>(function)); };
    const auto name = [](const char* start, int number) {
        const std::string text = "Class" + std::to_string(number);
        return start + std::to_string(text.size()) + text;
    };
    Data words{Format()};
    const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, data_address});
    for (int i = 0; i < shape.tables; ++i) {
        elf.add_symbol({name("_ZTV", i), data_address + words.size(), 8 * (2 + static_cast<std::uint64_t>(shape.rows)), ElfBuilder::data_object,
                        ElfBuilder::global, 0, data});
        words.word(0).word(0);
        for (int k = 0; k < shape.rows; ++k) words.word(address(static_cast<int>((i * 7919LL + k * 104729LL) % shape.functions)));
    }
    elf.section(data).data = words.bytes();
    for (int i = 0; i < shape.functions; ++i) {
        elf.add_symbol({name("_ZN", i % shape.tables) + "6method" + std::to_string(i) + "Eib", address(i), 4, ElfBuilder::function, ElfBuilder::global, 0, text});
    }
    // The names above contain their length only for the first part.
    return elf.build();
}

/// Seconds that a Release build may need. Other builds are only checked for the kind of growth.
double limit(double seconds) {
#if defined(NDEBUG)
    return with_sanitizer() ? 30 * seconds : seconds;
#else
    return 30 * seconds;
#endif
}

TEST(Performance, ManySymbolsAndTables) {
    const TemporaryFolder folder;
    const std::string file = folder.write("large", large_file({}));
    const RunResult tables = run_program({file, "vtables", "--ids"});
    EXPECT_EQ(tables.status, 0) << tables.err;
    EXPECT_EQ(split_lines(tables.out).size(), 130000u);
    EXPECT_LT(tables.seconds, limit(2));
    const RunResult symbols = run_program({file, "symbols", "--details", "--sort", "name"});
    EXPECT_EQ(split_lines(symbols.out).size(), 210000u);
    EXPECT_LT(symbols.seconds, limit(2));
    const RunResult json = run_program({file, "vtables", "--json"});
    EXPECT_EQ(json.status, 0);
    EXPECT_LT(json.seconds, limit(3));
    const RunResult same = run_program({file, "diff", file});
    EXPECT_EQ(same.status, 0);
    EXPECT_LT(same.seconds, limit(4));
}

TEST(Performance, AllFunctionsAtOneAddress) {
    const TemporaryFolder folder;
    Shape shape;
    shape.one_address = true;
    const std::string file = folder.write("large", large_file(shape));
    const RunResult tables = run_program({file, "vtables", "--ids"});
    EXPECT_EQ(tables.status, 0) << tables.err;
    EXPECT_EQ(split_lines(tables.out).size(), 130000u);
    EXPECT_LT(tables.seconds, limit(4));
}

TEST(Performance, FilterThatIsHardForOtherEngines) {
    const TemporaryFolder folder;
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t text = elf.add({".text", 1, 6, 0, Bytes(16)});
    for (int i = 0; i < 50; ++i) elf.add_symbol({std::string(5000, 'a') + std::to_string(i), 0, 1, ElfBuilder::function, 1, 0, text});
    const std::string file = folder.write("long", elf.build());
    for (const char* filter : {"(a+)+$b", "(a|a)*c$", "(a*)*x", "^(a?){30}a{30}b$"}) {
        const RunResult result = run_program({file, "symbols", filter});
        EXPECT_EQ(result.status, 1) << filter;
        EXPECT_LT(result.seconds, limit(5)) << filter;
    }
}

}  // namespace
}  // namespace abidump::test
