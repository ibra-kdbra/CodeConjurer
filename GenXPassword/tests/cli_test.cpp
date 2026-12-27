#include "cli.h"
#include "test_sources.h"
#include "unicode.h"
#include "version.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include <gtest/gtest.h>

using namespace genx;

namespace {

struct Result
{
    int status;
    std::string out, err;

    std::vector<std::string> lines() const
    {
        std::vector<std::string> all;
        std::istringstream stream{ out };
        for (std::string line; std::getline(stream, line);)
            all.push_back(line);
        return all;
    }
};

Result run(const std::vector<std::string> &arguments)
{
    SeededSource source{ 1234 };
    std::ostringstream out, err;
    const int status{ runCli(arguments, out, err, source) };
    return { status, out.str(), err.str() };
}

// Success, exactly one line, nothing on standard error.
std::string single(const std::vector<std::string> &arguments)
{
    const Result result{ run(arguments) };
    EXPECT_EQ(result.status, EXIT_OK) << result.err;
    EXPECT_EQ(result.err, "");
    EXPECT_EQ(result.lines().size(), 1U);
    EXPECT_EQ(result.out.back(), '\n');
    return result.out.substr(0, result.out.size() - 1);
}

bool madeOf(const std::string &text, const std::string &characters)
{
    return text.find_first_not_of(characters) == std::string::npos;
}

void expectUsageError(const std::vector<std::string> &arguments, const std::string &message)
{
    const Result result{ run(arguments) };
    EXPECT_EQ(result.status, EXIT_USAGE) << message;
    EXPECT_EQ(result.out, "") << message;
    EXPECT_NE(result.err.find(message), std::string::npos) << result.err;
}

class TemporaryFile
{
public:
    explicit TemporaryFile(const std::string &content)
        : path{ testing::TempDir() + "genx_" + testing::UnitTest::GetInstance()->current_test_info()->name() }
    {
        std::ofstream{ path, std::ios::binary } << content;
    }
    ~TemporaryFile() { std::remove(path.c_str()); }
    const std::string path;
};

const std::string DIGITS{ "0123456789" }, LOWER{ "abcdefghijklmnopqrstuvwxyz" };

} // namespace

TEST(Cli, PrintsOnePasswordByDefault)
{
    const std::string password{ single({ }) };
    EXPECT_EQ(password.size(), 32U);
    for (const char c: password)
        EXPECT_TRUE(c > ' ' && c < 0x7F);
}

TEST(Cli, AcceptsAllSpellingsOfAnOption)
{
    for (const std::vector<std::string> &arguments: std::vector<std::vector<std::string>>{
             { "--length", "12" }, { "--length=12" }, { "-l", "12" }, { "-l12" } })
        EXPECT_EQ(single(arguments).size(), 12U);
}

TEST(Cli, CountsAndKeepsStandardOutputClean)
{
    const Result result{ run({ "-c", "50", "--entropy", "-l", "20" }) };
    EXPECT_EQ(result.status, EXIT_OK);
    ASSERT_EQ(result.lines().size(), 50U);
    for (const std::string &line: result.lines())
        EXPECT_EQ(line.size(), 20U);
    EXPECT_EQ(result.err, "entropy: 130.9 bits (very strong), 20 characters out of 94\n");
}

TEST(Cli, SelectsClasses)
{
    EXPECT_TRUE(madeOf(single({ "--digits", "-l", "200" }), DIGITS));
    EXPECT_TRUE(madeOf(single({ "--digits", "--lower", "-l", "200" }), DIGITS + LOWER));
    EXPECT_TRUE(madeOf(single({ "--no-symbols", "--no-upper", "-l", "200" }), DIGITS + LOWER));
    EXPECT_TRUE(madeOf(single({ "--digits", "--lower", "--no-lower", "-l", "200" }), DIGITS));
    EXPECT_NE(single({ "--no-symbols", "-l", "200" }).find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ"), std::string::npos);
}

TEST(Cli, AddsRemovesAndAvoidsCharacters)
{
    EXPECT_TRUE(madeOf(single({ "--digits", "--add", "abc", "--remove", "0b9", "-l", "300" }), "12345678ac"));
    // The value of --add may start with a dash, and options repeat.
    EXPECT_TRUE(madeOf(single({ "--digits", "--add", "--", "--add=x", "-l", "300" }), DIGITS + "-x"));
    EXPECT_TRUE(madeOf(single({ "--digits", "--no-ambiguous", "-l", "300" }), "34679"));

    const std::string euros{ single({ "--no-digits", "--no-symbols", "--no-lower", "--no-upper",
                                      "--add", "\xE2\x82\xAC\xF0\x9F\x94\x92", "-l", "40" }) };
    const auto characters{ decodeUtf8(euros) };
    ASSERT_TRUE(characters.has_value());
    EXPECT_EQ(characters->size(), 40U);
    EXPECT_EQ(characters->find_first_not_of(U"\u20AC\U0001F512"), std::u32string::npos);
}

TEST(Cli, MakesPassphrases)
{
    const Result result{ run({ "--words", "7", "--entropy" }) };
    EXPECT_EQ(result.status, EXIT_OK);
    EXPECT_EQ(result.err, "entropy: 77.0 bits (strong), 7 words out of 2048\n");
    EXPECT_GE(result.out.size(), 7U * 3 + 6 + 1);

    const std::string spaced{ single({ "-w", "4", "--separator", " " }) };
    EXPECT_EQ(std::count(spaced.begin(), spaced.end(), ' '), 3);
    EXPECT_TRUE(madeOf(single({ "-w4", "--separator=" }), LOWER + "-"));
}

TEST(Cli, ReadsWordListFiles)
{
    const TemporaryFile file{ "11\tant\n12\tbee\n13\tcat\n" };
    const Result result{ run({ "--wordlist", file.path, "--separator", "", "--entropy" }) };
    EXPECT_EQ(result.status, EXIT_OK);
    EXPECT_EQ(result.out.size(), 7U * 3 + 1);
    EXPECT_EQ(result.err, "entropy: 11.0 bits (weak), 7 words out of 3\n");

    EXPECT_EQ(run({ "--list-words", "--wordlist", file.path }).out, "1\tant\n2\tbee\n3\tcat\n");

    const TemporaryFile bad{ "ant\nbee cat\n" };
    const Result broken{ run({ "--wordlist", bad.path }) };
    EXPECT_EQ(broken.status, EXIT_RUNTIME);
    EXPECT_EQ(broken.out, "");
    EXPECT_NE(broken.err.find("line 2"), std::string::npos);

    for (const std::string &path: { file.path + ".missing", testing::TempDir() }) {
        const Result unreadable{ run({ "--wordlist", path }) };
        EXPECT_EQ(unreadable.status, EXIT_RUNTIME) << path;
        EXPECT_EQ(unreadable.out, "");
        EXPECT_NE(unreadable.err, "");
    }
}

TEST(Cli, WarnsWhenPassphrasesAreAmbiguous)
{
    const TemporaryFile file{ "a\nab\nba\nb\n" };
    const Result result{ run({ "--wordlist", file.path, "--words", "2", "--separator", "", "--entropy" }) };
    EXPECT_EQ(result.status, EXIT_OK);
    EXPECT_EQ(result.lines().size(), 1U);
    EXPECT_NE(result.err.find("note: some words run into each other"), std::string::npos);
    EXPECT_NE(result.err.find("entropy: at most 4.0 bits"), std::string::npos);
}

TEST(Cli, ListsWordsWithDiceNumbers)
{
    const Result result{ run({ "--list-words" }) };
    const std::vector<std::string> lines{ result.lines() };
    ASSERT_EQ(lines.size(), 2048U);
    EXPECT_EQ(lines.front(), "11111\tabsent");
    EXPECT_EQ(lines[6], "11121\tacoustic");
    EXPECT_EQ(lines.back(), "24362\tzoom");
}

TEST(Cli, ShowsHelpAndVersion)
{
    for (const char *const option: { "-h", "--help" }) {
        const Result help{ run({ option }) };
        EXPECT_EQ(help.status, EXIT_OK);
        for (const char *const name: { "--length", "--count", "--digits", "--no-upper", "--add", "--remove",
                                       "--no-ambiguous", "--no-guarantee", "--words", "--separator", "--wordlist",
                                       "--entropy", "--list-words", "--version" })
            EXPECT_NE(help.out.find(name), std::string::npos) << name;
    }
    EXPECT_EQ(run({ "--version" }).out, "genxpass " GENX_VERSION "\n");
}

TEST(Cli, RefusesWrongUsage)
{
    for (const char *const number: { "0", "513", "-1", "+5", "12x", "", " 7", "1e3", "99999999999999999999999" })
        expectUsageError({ "--length", number }, "--length needs a whole number from 1 to 512");
    expectUsageError({ "--count", "0" }, "--count needs a whole number");
    expectUsageError({ "--words", "101" }, "--words needs a whole number from 1 to 100");
    expectUsageError({ "--length" }, "--length needs a value");
    expectUsageError({ "--lenght", "4" }, "unknown option --lenght");
    expectUsageError({ "-x" }, "unknown option -x");
    expectUsageError({ "20" }, "unexpected argument \"20\"");
    expectUsageError({ "--" }, "unexpected argument");
    expectUsageError({ "-" }, "unexpected argument");
    expectUsageError({ "" }, "unexpected argument");
    expectUsageError({ "--digits=yes" }, "--digits does not take a value");
    expectUsageError({ "-hx" }, "--help does not take a value");
    expectUsageError({ "--add", "\xC3" }, "--add needs valid UTF-8");
    expectUsageError({ "--words", "5", "--length", "9" }, "--length is for passwords and --words is for passphrases");
}

TEST(Cli, RefusesImpossibleRequests)
{
    expectUsageError({ "-l", "3" }, "3 characters cannot hold one of each of the 4 selected kinds");
    EXPECT_EQ(single({ "-l", "3", "--no-guarantee" }).size(), 3U);
    expectUsageError({ "--no-digits", "--no-symbols", "--no-lower", "--no-upper" }, "no characters left");
    expectUsageError({ "--digits", "--remove", DIGITS }, "all digits were removed");
    expectUsageError({ "--add", "\xE2\x80\x8B" }, "U+200B cannot be added");
    expectUsageError({ "--words", "3", "--separator", "\n" }, "U+000A cannot be part of the separator");
    // No-break space, easily typed by mistake on some keyboards
    expectUsageError({ "--words", "3", "--separator", "\xC2\xA0" }, "U+00A0 cannot be part of the separator");
}

TEST(Cli, ReportsFailures)
{
    FailingSource failing;
    std::ostringstream out, err;
    EXPECT_EQ(runCli({ "-c", "3" }, out, err, failing), EXIT_RUNTIME);
    EXPECT_EQ(out.str(), "");
    EXPECT_NE(err.str().find("no randomness today"), std::string::npos);

    SeededSource source{ 1 };
    std::ostringstream full, message;
    full.setstate(std::ios::badbit);
    EXPECT_EQ(runCli({ }, full, message, source), EXIT_RUNTIME);
    EXPECT_NE(message.str().find("cannot write"), std::string::npos);
}
