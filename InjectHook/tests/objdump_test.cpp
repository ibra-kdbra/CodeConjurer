// Compares the lengths of the instructions of the C library with the ones that objdump finds.
#include <gtest/gtest.h>
#include <stdio.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../src/decoder.hpp"

TEST(Decoder, AgreesWithObjdumpOnTheCLibrary) {
    if (std::system("objdump --version >/dev/null 2>&1") != 0) {
        GTEST_SKIP() << "objdump is not installed";
    }
    std::string library;
    std::ifstream maps("/proc/self/maps");
    for (std::string line; std::getline(maps, line) && library.empty();) {
        if (line.find("libc.so.6") != std::string::npos) {
            library = line.substr(line.find('/'));
        }
    }
    const std::unique_ptr<FILE, int (*)(FILE*)> pipe(popen(("objdump -d -w --insn-width=16 '" + library + "'").c_str(), "r"), pclose);
    ASSERT_NE(pipe, nullptr);
    constexpr int wanted = 150000;
    int same = 0;
    int unknown = 0;
    int different = 0;
    char line[512];
    // "   28f5b:\t48 8d 15 1e 2d 19 00 \tlea    0x192d1e(%rip),%rdx"
    while (same + unknown + different < wanted && fgets(line, sizeof line, pipe.get()) != nullptr) {
        const std::string text = line;
        const std::size_t first = text.find(":\t");
        const std::size_t second = first == std::string::npos ? first : text.find('\t', first + 2);
        if (second == std::string::npos || text.find("(bad)", second) != std::string::npos || text.find(".byte", second) != std::string::npos) {
            continue;  // not an instruction
        }
        std::vector<std::uint8_t> bytes;
        for (std::size_t i = first + 2; i + 1 < second && text[i] != ' '; i += 3) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoul(text.substr(i, 2), nullptr, 16)));
        }
        if (bytes[0] == 0x9b && bytes.size() > 1) {
            bytes.erase(bytes.begin());  // fwait is an instruction of its own, but objdump shows it with the next one
        }
        const std::size_t length = bytes.size();
        bytes.resize(length + 15, 0x90);
        const std::size_t found = hook::detail::decode(bytes.data(), bytes.size(), hook::detail::Mode::x64).length;
        if (found == length) {
            ++same;
        } else if (found == 0) {
            ++unknown;
        } else {
            ++different;
            ADD_FAILURE() << "length " << found << ": " << text;
        }
    }
    RecordProperty("same", same);
    EXPECT_EQ(different, 0);
    EXPECT_GE(same, 100000);
    EXPECT_LE(unknown, same / 1000);
}
