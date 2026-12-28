// Real libraries that are cut off or changed, through the whole program: no signal, no other exit status than the documented
// ones, and limits for time and memory.
#include <gtest/gtest.h>

#include <algorithm>
#include <random>

#include "process.h"
#include "samples.h"

namespace abidump::test {
namespace {

const std::vector<std::vector<std::string>> commands = {
    {"symbols", "--details", "--all"}, {"vtables", "--details", "--all", "--undefined", "--aliases"}, {"classes", "--tree"}, {"vtables", "--json", "--all"}};

void expect_survival(const std::string& file, const std::vector<std::string>& command) {
    std::vector<std::string> arguments = {file};
    arguments.insert(arguments.end(), command.begin(), command.end());
    RunOptions options;
    options.processor_seconds = with_sanitizer() ? 60 : 12;
    const RunResult result = run_program(arguments, options);
    EXPECT_EQ(result.signal, 0) << result.err;
    EXPECT_TRUE(result.status == 0 || result.status == 1 || result.status == 3) << result.status << "\n" << result.err.substr(0, 3000);
    EXPECT_TRUE(result.status == 0 || !result.err.empty()) << "there must be a reason";
    EXPECT_TRUE(with_sanitizer() || result.memory < 300000) << result.memory << " kilobytes";
}

std::vector<std::string> files() {
    std::vector<std::string> paths;
    for (const auto& [compiler, kind] : {std::pair<const char*, const char*>{"gcc", "shared"}, {"gcc", "object-sections"}, {"clang", "shared-packed"},
                                         {"clang", "shared-arm"}, {"clang", "object-aarch64-big"}}) {
        const std::string path = sample_path("shapes", compiler, kind);
        if (!path.empty()) paths.push_back(path);
    }
    return paths;
}

TEST(DamagedSamples, CutOff) {
    const TemporaryFolder folder;
    std::size_t turn = 0;
    for (const std::string& path : files()) {
        const std::vector<unsigned char> whole = read_file(path);
        for (std::size_t i = 0; i < 24; ++i) {
            const std::size_t length = whole.size() * (i + 1) / 25 + i % 7;
            SCOPED_TRACE(path + " " + std::to_string(length));
            const std::string file = folder.write("cut", std::vector<unsigned char>(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length)));
            expect_survival(file, commands[turn++ % commands.size()]);
        }
    }
    if (turn == 0) GTEST_SKIP() << "there is no compiler for the samples";
}

TEST(DamagedSamples, RandomChanges) {
    const TemporaryFolder folder;
    std::size_t turn = 0;
    for (const std::string& path : files()) {
        const std::vector<unsigned char> whole = read_file(path);
        for (unsigned seed = 0; seed < 50; ++seed) {
            std::mt19937 random(seed);
            std::vector<unsigned char> changed = whole;
            // The headers at both ends of the file and everything between them.
            for (unsigned count = 1 + random() % 40; count > 0; --count) {
                const std::size_t area = std::min<std::size_t>(changed.size(), random() % 3 == 0 ? changed.size() : 2048);
                const std::size_t place = random() % area;
                changed[random() % 2 == 0 ? place : changed.size() - 1 - place] = static_cast<unsigned char>(random() % 3 == 0 ? 0xff : random());
            }
            SCOPED_TRACE(path + " seed " + std::to_string(seed));
            expect_survival(folder.write("changed", changed), commands[turn++ % commands.size()]);
        }
    }
    if (turn == 0) GTEST_SKIP() << "there is no compiler for the samples";
}

}  // namespace
}  // namespace abidump::test
