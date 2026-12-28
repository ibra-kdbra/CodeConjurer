// The program without a terminal: options, messages and the exit status.
#include <gtest/gtest.h>

#include "options.hpp"
#include "support/pty_program.hpp"
#include "support/sandbox.hpp"

namespace {

using test::Output;
using test::Sandbox;

app::ParsedOptions parse(const std::vector<std::string>& arguments) { return app::parse_options(arguments); }

Output tfm(const Sandbox& sandbox, std::vector<std::string> arguments, const std::string& terminal = "xterm") {
    test::ProgramSetup setup;
    setup.arguments = {TFM_PROGRAM};
    setup.arguments.insert(setup.arguments.end(), arguments.begin(), arguments.end());
    setup.environment = {{"TERM", terminal}, {"LC_ALL", "C.UTF-8"}, {"HOME", sandbox.home()}};
    setup.directory = sandbox.path();
    return test::run(setup);
}

TEST(Options, AreUnderstood) {
    const app::Options none = parse({}).options;
    EXPECT_TRUE(none.show_hidden);
    EXPECT_TRUE(none.path.empty());
    const app::ParsedOptions all = parse({"--no-hidden", "--sort", "size", "--reverse", "--cwd-file=a=b", "--no-color", "--read-only", "x y"});
    EXPECT_EQ(all.error, "");
    EXPECT_FALSE(all.options.show_hidden);
    EXPECT_EQ(all.options.order.by, files::SortBy::size);
    EXPECT_TRUE(all.options.order.reversed);
    EXPECT_EQ(all.options.cwd_file, "a=b");
    EXPECT_TRUE(all.options.no_color);
    EXPECT_TRUE(all.options.read_only);
    EXPECT_EQ(all.options.path, "x y");
    EXPECT_TRUE(parse({"--no-hidden", "-a"}).options.show_hidden);
    EXPECT_EQ(parse({"--", "-a"}).options.path, "-a");
    for (const char* key : {"name", "size", "time", "type", "bytes"}) EXPECT_EQ(parse({"--sort", key}).error, "") << key;
}

TEST(Options, MistakesAreNamed) {
    const std::vector<std::pair<std::vector<std::string>, std::string>> mistakes = {
        {{"--unknown"}, "--unknown"}, {{"-x"}, "-x"},          {{"--sort"}, "--sort"},   {{"--sort", "color"}, "color"},
        {{"--cwd-file"}, "--cwd-file"}, {{"--cwd-file="}, "--cwd-file"}, {{"a", "b"}, "b"}, {{""}, "empty"},
        {{"--all=1"}, "--all"},       {{"--\x1b[2J"}, "␛[2J"},
    };
    for (const auto& [arguments, expected] : mistakes) {
        const std::string error = parse(arguments).error;
        EXPECT_NE(error.find(expected), std::string::npos) << error;
        EXPECT_EQ(error.find('\x1b'), std::string::npos);
    }
}

TEST(CommandLine, HelpAndVersion) {
    const Sandbox sandbox;
    const Output help = tfm(sandbox, {"--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.err, "");
    for (const char* option : {"-a", "--all", "--no-hidden", "--sort", "--reverse", "--cwd-file", "--no-color", "--read-only", "-h", "--help", "--version"}) {
        EXPECT_NE(help.out.find(option), std::string::npos) << option;
    }
    const Output version = tfm(sandbox, {"--version"});
    EXPECT_EQ(version.status, 0);
    EXPECT_EQ(version.out.find("tfm "), 0U);
}

TEST(CommandLine, WithoutATerminalThereIsOnlyAMessage) {
    const Sandbox sandbox;
    for (const auto& arguments : std::vector<std::vector<std::string>>{{}, {"--unknown"}, {"missing"}}) {
        const Output output = tfm(sandbox, arguments);
        EXPECT_EQ(output.status, 2);
        EXPECT_EQ(output.out, "");
        EXPECT_EQ(output.err.find("tfm: "), 0U);
    }
}

}  // namespace
