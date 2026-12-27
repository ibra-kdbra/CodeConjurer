#include "options.hpp"
#include "support.hpp"

namespace filelock::test {
namespace {

using app::Command;
using app::Options;
using app::parseOptions;
using Arguments = std::vector<std::string>;

TEST(OptionsTest, EveryCommandWithItsDefaults)
{
    const Options encrypt = parseOptions({"encrypt", "a.txt"});
    EXPECT_EQ(encrypt.command, Command::Encrypt);
    EXPECT_EQ(encrypt.input, "a.txt");
    EXPECT_EQ(encrypt.output, std::nullopt);
    EXPECT_EQ(encrypt.kdfCost, 17);
    EXPECT_FALSE(encrypt.force || encrypt.quiet || encrypt.legacy);

    const Options receive = parseOptions({"receive", "0"});
    EXPECT_EQ(receive.command, Command::Receive);
    EXPECT_EQ(receive.port, 0);
    EXPECT_EQ(receive.directory, ".");
    EXPECT_EQ(receive.timeoutSeconds, 60u);
    EXPECT_EQ(receive.maxKdfMemoryMiB, 256u);
    EXPECT_EQ(receive.waitSeconds, std::nullopt);

    EXPECT_EQ(parseOptions({"info", "x"}).command, Command::Info);
    EXPECT_EQ(parseOptions({"--version"}).command, Command::Version);
    EXPECT_EQ(parseOptions({"--help"}).command, Command::Help);
    EXPECT_EQ(parseOptions({"decrypt", "--help"}).command, Command::Help);
    EXPECT_EQ(parseOptions({"send", "f", "h:1", "-h"}).command, Command::Help);
}

TEST(OptionsTest, ValuesInEveryNotation)
{
    for (const Arguments& arguments : {Arguments{"encrypt", "in", "-o", "out", "--kdf-cost", "14"},
                                       Arguments{"encrypt", "-oout", "--kdf-cost=14", "in"},
                                       Arguments{"encrypt", "--output=out", "--kdf-cost", "14", "--", "in"}}) {
        const Options options = parseOptions(arguments);
        EXPECT_EQ(options.input, "in");
        EXPECT_EQ(options.output, "out");
        EXPECT_EQ(options.kdfCost, 14);
    }
    EXPECT_EQ(parseOptions({"encrypt", "--", "-o"}).input, "-o");
    EXPECT_EQ(parseOptions({"encrypt", "-", "-o", "x"}).input, "-");
    EXPECT_EQ(parseOptions({"receive", "9000", "-d", "in", "-o", ".bashrc"}).output, ".bashrc");
    EXPECT_EQ(parseOptions({"encrypt", "in", "-o", "-x.txt"}).output, "-x.txt");
    EXPECT_EQ(parseOptions({"encrypt", "in", "--output=--force"}).output, "--force");
}

TEST(OptionsTest, Endpoints)
{
    const auto endpoint = [](const std::string& text) {
        const Options options = parseOptions({"send", "f", text});
        return options.host + " " + std::to_string(options.port);
    };
    EXPECT_EQ(endpoint("example.org:9000"), "example.org 9000");
    EXPECT_EQ(endpoint("127.0.0.1:1"), "127.0.0.1 1");
    EXPECT_EQ(endpoint("[::1]:65535"), "::1 65535");
    EXPECT_EQ(endpoint("[fe80::1%eth0]:9"), "fe80::1%eth0 9");
    for (const char* wrong : {"host", "host:", ":9000", "[]:9000", "::1:9000", "[::1]", "[::1]9000", "host:0",
                              "host:65536", "host:99999", "host:9x", "host: 9", "host:-1", "host:+1", "[a:1", "a]:1"})
        EXPECT_EQ(reasonOf([&] { endpoint(wrong); }), Reason::Usage) << wrong;
}

TEST(OptionsTest, WrongUsage)
{
    const Arguments cases[] = {
        {},
        {"frobnicate"},
        {"--quiet"},
        {"--help", "extra"},
        {"encrypt"},
        {"encrypt", "a", "b"},
        {"send", "f"},
        {"send", "f", "h:1", "x"},
        {"receive"},
        {"receive", "65536"},
        {"receive", "-1"},
        {"receive", "99999"},
        {"receive", "80x"},
        {"receive", "0x50"},
        {"receive", ""},
        {"receive", "1", "2"},
        {"encrypt", "a", "--unknown"},
        {"encrypt", "a", "-x"},
        {"encrypt", "a", "-o"},
        {"encrypt", "a", "-o", ""},
        {"encrypt", "a", "-o", "--force"}, // the value was forgotten
        {"encrypt", "a", "-o", "--kdf-cost=15"},
        {"encrypt", "a", "--output", "--password-file", "p"},
        {"receive", "1", "-d", "-o", "x"},
        {"encrypt", "-o", "--", "a"},
        {"encrypt", "a", "-o", "--help"},
        {"encrypt", "a", "-o", "b", "-o", "c"},
        {"encrypt", "a", "-o", "b", "--output=c"},
        {"encrypt", "a", "--force", "--force"},
        {"encrypt", "a", "--force=yes"},
        {"encrypt", "a", "--forc"}, // no guessing of abbreviations
        {"encrypt", "a", "--legacy"},
        {"encrypt", "a", "--timeout", "5"},
        {"encrypt", "a", "--kdf-cost", "13"},
        {"encrypt", "a", "--kdf-cost", "21"},
        {"encrypt", "a", "--kdf-cost", "17 "},
        {"encrypt", "a", "--kdf-cost", ""},
        {"encrypt", "a", "--kdf-cost="},
        {"encrypt", "a", "--password-file", "p", "--password-fd", "3"},
        {"encrypt", "a", "--password-fd", "-1"},
        {"encrypt", "a", "--password-fd", "99999999999999999999"},
        {"encrypt", "-", "-o", "x", "--password-fd", "0"},
        {"decrypt", "a", "--legacy", "--max-kdf-memory", "512"},
        {"decrypt", "-", "--legacy", "-o", "x"},
        {"decrypt", "a", "--kdf-cost", "15"},
        {"decrypt", "a", "--max-size", "0"},
        {"decrypt", "a", "--max-size", "1G"},
        {"decrypt", "a", "--max-kdf-memory", "4096"},
        {"send", "f", "h:1", "-o", "x"},
        {"send", "f", "h:1", "--force"},
        {"send", "f", "h:1", "--wait", "3"},
        {"receive", "1", "-o", "a/b"},
        {"receive", "1", "-o", ".."},
        {"receive", "1", "--wait", "0"},
        {"receive", "1", "--timeout", "0"},
        {"info", "a", "--password-file", "p"},
        {"info", "a", "--quiet"},
    };
    for (const Arguments& arguments : cases) {
        std::string joined;
        for (const std::string& a : arguments)
            joined += a + " ";
        EXPECT_EQ(reasonOf([&] { parseOptions(arguments); }), Reason::Usage) << joined;
    }
}

TEST(OptionsTest, PasswordsInArgumentsAreRefusedAndNotRepeated)
{
    for (const Arguments& arguments :
         {Arguments{"encrypt", "a", "--password", "hunter2"}, Arguments{"encrypt", "a", "--password=hunter2"},
          Arguments{"encrypt", "a", "-phunter2"}, Arguments{"encrypt", "a", "--pasword=hunter2"},
          Arguments{"encrypt", "a", "-xhunter2"}, Arguments{"--password=hunter2", "encrypt", "a"}}) {
        std::string message;
        EXPECT_EQ(reasonOf([&] { parseOptions(arguments); }, &message), Reason::Usage);
        EXPECT_EQ(message.find("hunter2"), std::string::npos) << message;
    }
}

TEST(OptionsTest, HelpMentionsEveryOption)
{
    const std::string help = app::helpText();
    for (const char* name : {"--output", "--force", "--quiet", "--password-file", "--password-fd", "--kdf-cost", "--legacy",
                             "--max-kdf-memory", "--max-size", "--timeout", "--directory", "--bind", "--wait"})
        EXPECT_NE(help.find(name), std::string::npos) << name;
}

} // namespace
} // namespace filelock::test
