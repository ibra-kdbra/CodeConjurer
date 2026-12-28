// Command line, patterns and the output, without a program.
#include "cli/options.h"
#include "report/output.h"
#include "report/selection.h"

#include <cerrno>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <system_error>
#include <sys/wait.h>
#include <unistd.h>

using namespace calltrace;

namespace {

TEST(Patterns, MatchTheWholeText) {
    EXPECT_TRUE(matchesPattern("main", "main"));
    EXPECT_FALSE(matchesPattern("main", "main2"));
    EXPECT_FALSE(matchesPattern("main", "domain"));
    EXPECT_FALSE(matchesPattern("Main", "main"));
    EXPECT_TRUE(matchesPattern("*", ""));
    EXPECT_TRUE(matchesPattern("", ""));
    EXPECT_FALSE(matchesPattern("", "a"));
    EXPECT_TRUE(matchesPattern("shop::*", "shop::print"));
    EXPECT_TRUE(matchesPattern("shop::*", "shop::"));
    EXPECT_FALSE(matchesPattern("shop::*", "myshop::print"));
    EXPECT_TRUE(matchesPattern("*::print", "a::b::print"));
    EXPECT_TRUE(matchesPattern("*a*b*c", "xxaxxbxxbxxc"));
    EXPECT_FALSE(matchesPattern("*a*b*c", "xxaxxcxxb"));
    EXPECT_TRUE(matchesPattern("*ab", "aab"));
    EXPECT_TRUE(matchesPattern("**", "anything"));
    EXPECT_TRUE(matchesPattern("p?int", "print"));
    EXPECT_FALSE(matchesPattern("p?int", "pint"));
    EXPECT_FALSE(matchesPattern("?", ""));
    // One character, not one byte.
    EXPECT_TRUE(matchesPattern("Gr?\u00dfe", "Gr\u00f6\u00dfe"));
    EXPECT_FALSE(matchesPattern("Gr??\u00dfe", "Gr\u00f6\u00dfe"));
    EXPECT_TRUE(matchesPattern("std::vector<int*>::*", "std::vector<int*>::size"));
}

TEST(Patterns, AreFastInTheWorstCase) {
    std::string pattern;
    for (int i = 0; i < 50; ++i) pattern += "a*";
    EXPECT_FALSE(matchesPattern(pattern + "b", std::string(20000, 'a')));
}

TEST(Selections, IncludeAndExclude) {
    Function print;
    print.name = "shop::print";
    print.file = "shop.cpp";
    print.fullPath = "/work/shop/shop.cpp";
    Function other = print;
    other.name = "main";
    using Subject = Selection::Subject;

    Selection all;
    EXPECT_TRUE(all.contains(print));

    Selection some;
    some.include(Subject::Function, "shop::*");
    some.include(Subject::Function, "nothing");
    some.exclude(Subject::Function, "*::total");
    EXPECT_TRUE(some.contains(print));
    EXPECT_FALSE(some.contains(other));
    EXPECT_EQ(some.unusedPatterns(), (std::vector<std::string>{"nothing", "*::total"}));

    Selection withoutFile;
    withoutFile.exclude(Subject::File, "shop.cpp");
    EXPECT_FALSE(withoutFile.contains(print));
    EXPECT_TRUE(withoutFile.unusedPatterns().empty());
}

TEST(CommandLineOptions, ShortAndLongForms) {
    const Options options =
        parseOptions({"-rf", "main", "-fshop::*", "--function=a", "-d3", "--string", "10", "--no-types", "./shop", "-x", "--json"});
    EXPECT_EQ(options.functions, (std::vector<std::string>{"main", "shop::*", "a"}));
    EXPECT_EQ(options.program, "./shop");
    EXPECT_EQ(options.arguments, (std::vector<std::string>{"-x", "--json"}));
    EXPECT_FALSE(options.types);
    EXPECT_FALSE(options.json);
    EXPECT_TRUE(options.excludedFunctions.empty());
    EXPECT_EQ(options.action, Options::Action::Trace);
}

TEST(CommandLineOptions, ArgumentsMayLookLikeOptions) {
    EXPECT_EQ(parseOptions({"-f", "-r", "./shop"}).functions, std::vector<std::string>{"-r"});
    EXPECT_EQ(parseOptions({"--function=", "./shop"}).functions, std::vector<std::string>{""});
    EXPECT_EQ(parseOptions({"--", "-odd-name", "--"}).program, "-odd-name");
    EXPECT_EQ(parseOptions({"--", "-odd-name", "--"}).arguments, std::vector<std::string>{"--"});
}

TEST(CommandLineOptions, HelpWinsOverEverythingBehindIt) {
    EXPECT_EQ(parseOptions({"--help", "--nonsense"}).action, Options::Action::Help);
    EXPECT_EQ(parseOptions({"--version"}).action, Options::Action::Version);
    EXPECT_THROW(parseOptions({"--nonsense", "--help"}), UsageError);
}

TEST(Outputs, RemembersTheFirstError) {
    Output full("/dev/full");
    EXPECT_FALSE(full.failed());
    full.write("text\n");
    EXPECT_EQ(full.error(), ENOSPC);
    EXPECT_FALSE(full.isTerminal());
    EXPECT_THROW(Output("/missing/directory/file"), std::system_error);
}

TEST(Outputs, WritesEverythingToASlowReader) {
    int ends[2];
    ASSERT_EQ(pipe2(ends, O_NONBLOCK | O_CLOEXEC), 0);
    const pid_t child = fork();
    if (child == 0) {
        close(ends[0]);
        Output output(ends[1]);
        for (int i = 0; i < 40; ++i) output.write(std::string(10000, static_cast<char>('a' + i % 26)));
        _exit(output.failed() ? 1 : 0);
    }
    close(ends[1]);
    std::string received;
    char buffer[4096];
    for (;;) {
        const ssize_t count = read(ends[0], buffer, sizeof buffer);
        if (count == 0) break;
        if (count > 0) received.append(buffer, static_cast<std::size_t>(count));
        else if (errno == EAGAIN) usleep(100);
        else break;
    }
    close(ends[0]);
    int status = -1;
    waitpid(child, &status, 0);
    EXPECT_EQ(status, 0);
    ASSERT_EQ(received.size(), 400000u);
    for (int i = 0; i < 40; ++i) EXPECT_EQ(received[static_cast<std::size_t>(i) * 10000], 'a' + i % 26);
}

}  // namespace
