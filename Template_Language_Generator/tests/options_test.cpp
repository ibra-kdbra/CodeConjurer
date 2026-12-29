#include "core/options.hpp"

#include <gtest/gtest.h>

#include <random>

using namespace cgen;

namespace {

CommandLine parse(const std::vector<std::string>& arguments) { return parse_command_line(arguments); }

std::string error_of(const std::vector<std::string>& arguments) {
    try {
        const CommandLine command = parse(arguments);
        combine(command.choices, {});
    } catch (const UsageError& error) {
        return error.what();
    }
    return "no error";
}

std::string settings_error(const std::string& content) {
    try {
        parse_settings(content, "FILE");
    } catch (const UsageError& error) {
        return error.what();
    }
    return "no error";
}

}  // namespace

TEST(Options, EveryValueInBothSpellings) {
    const std::vector<std::pair<std::string, std::string>> options = {
        {"--description", "a = b"}, {"--title", "Größe"},   {"--lang", "C++"},     {"--std", "20"},
        {"--type", "library"},      {"--linking", "both"},  {"--build", "cmake"},  {"--pkg", "gtk+-3.0"},
        {"--license", "mit"},       {"--author", "J. Doe"}, {"--year", "1999"},    {"--output", "dir"},
        {"--template", "t"},        {"--config", "c"},
    };
    std::vector<std::string> separate;
    std::vector<std::string> joined;
    for (const auto& [option, value] : options) {
        separate.insert(separate.end(), {option, value});
        joined.push_back(option + "=" + value);
    }
    separate.insert(separate.begin(), "Weather Station");
    joined.push_back("Weather Station");
    for (const auto& arguments : {separate, joined}) {
        const CommandLine command = parse(arguments);
        const Choices& choices = command.choices;
        EXPECT_EQ(choices.name, "Weather Station");
        EXPECT_EQ(choices.description, "a = b");
        EXPECT_EQ(choices.title, "Größe");
        EXPECT_EQ(choices.language, Language::cxx);
        EXPECT_EQ(choices.standard, 20);
        EXPECT_EQ(choices.kind, Kind::library);
        EXPECT_EQ(choices.linking, Linking::both);
        EXPECT_EQ(choices.build, BuildSystem::cmake);
        EXPECT_EQ(choices.packages, std::vector<std::string>{"gtk+-3.0"});
        EXPECT_EQ((*choices.license)->id, "MIT");
        EXPECT_EQ(choices.author, "J. Doe");
        EXPECT_EQ(choices.year, "1999");
        EXPECT_EQ(choices.output, "dir");
        EXPECT_EQ(choices.template_directory, "t");
        EXPECT_EQ(command.settings_file, "c");
    }
}

TEST(Options, Switches) {
    const CommandLine command =
        parse({"x", "--in-place", "--keep-existing", "--dry-run", "--yes", "--no-tests", "--commit", "--no-config"});
    EXPECT_TRUE(command.in_place && command.keep_existing && command.dry_run && command.yes && command.no_settings);
    EXPECT_EQ(command.choices.tests, false);
    EXPECT_EQ(command.choices.repository, Repository::commit);
    EXPECT_EQ(parse({"--git", "x"}).choices.repository, Repository::init);
    EXPECT_EQ(parse({"--no-git", "x"}).choices.repository, Repository::none);
    EXPECT_EQ(parse({"--tests", "x"}).choices.tests, true);
}

TEST(Options, ShortForms) {
    const CommandLine command = parse({"-d", "text", "-l", "c", "-t", "library", "-L", "isc", "-a", "A", "-o", "D", "-n", "-y"});
    EXPECT_EQ(command.choices.description, "text");
    EXPECT_EQ(command.choices.language, Language::c);
    EXPECT_EQ(command.choices.kind, Kind::library);
    EXPECT_EQ((*command.choices.license)->id, "ISC");
    EXPECT_EQ(command.choices.author, "A");
    EXPECT_EQ(command.choices.output, "D");
    EXPECT_TRUE(command.dry_run && command.yes);
}

TEST(Options, Information) {
    EXPECT_EQ(parse({"--help"}).action, Action::help);
    EXPECT_EQ(parse({"x", "-h", "--wrong"}).action, Action::help);
    EXPECT_EQ(parse({"--version"}).action, Action::version);
    EXPECT_EQ(parse({"--list-licenses"}).action, Action::list_licenses);
    EXPECT_EQ(parse({"--print-template", "d"}).action, Action::print_template);
    EXPECT_EQ(parse({"--print-template=d"}).print_directory, "d");
}

TEST(Options, EndOfOptions) {
    EXPECT_EQ(parse({"--lang", "c", "--", "demo"}).choices.name, "demo");
    EXPECT_NE(error_of({"--", "--help"}).find("begins with '-'"), std::string::npos);
}

TEST(Options, Refused) {
    for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
             {"--wrong", "x"}, {"-z"}, {"--lan", "c"}, {"a", "b"}, {"--lang"}, {"--lang="}, {"--lang", "rust"},
             {"--std", "12"}, {"--std", "011"}, {"--std=+11"}, {"--type", "program"}, {"--linking", "shared"},
             {"--build", "ninja"}, {"--license", "GPL"}, {"--year", "24"}, {"--year", "20245"}, {"--year", "-024"},
             {"--author", ""}, {"--author", std::string(201, 'x')}, {"--author", "a\nb"}, {"--title", " "},
             {"--description", "a\nb"}, {"--description", "\xff"}, {"--description", std::string(1001, 'x')},
             {"--pkg", ""}, {"--pkg", "a b"}, {"--pkg", "-x"}, {"--pkg", "$(id)"}, {"--output", ""},
             {"--yes=1"}, {"--help=1"}, {"--tests=yes"}, {"--git=init"}, {""}, {"-"},
             // Combinations
             {"--lang", "c", "--lang", "c++"}, {"--tests", "--no-tests"}, {"--git", "--commit"}, {"--git", "--no-git"},
             {"--config", "a", "--no-config"}, {"--config", "a", "--config", "b"}, {"--year", "2000", "--year=2001"},
             {"--linking", "both"}, {"--linking", "both", "--type", "executable"}, {"--keep-existing", "x"},
             {"--in-place", "--output", "d"}, {"--lang", "c", "--std", "14"}, {"--lang", "c", "--std", "20"},
             {"--lang", "c++", "--std", "99"}, {"--std", "20"}, {"--print-template", "d", "x"},
             {"--print-template", "d", "--lang", "c"}, {"--print-template", "d", "--yes"},
             {"--print-template", "d", "--print-template", "e"}}) {
        EXPECT_NE(error_of(arguments), "no error") << arguments.front();
    }
}

TEST(Options, RepeatedWithTheSameMeaning) {
    EXPECT_EQ(error_of({"--lang", "c++", "--lang", "C++", "--git", "--git", "--license", "mit", "--license=MIT"}), "no error");
    EXPECT_EQ(parse({"--pkg", "a", "--pkg", "b", "--pkg", "a"}).choices.packages, (std::vector<std::string>{"a", "b"}));
}

TEST(Options, MessagesNameTheOption) {
    EXPECT_NE(error_of({"--lang", "rust"}).find("--lang"), std::string::npos);
    EXPECT_NE(error_of({"--git", "--no-git"}).find("--git and --no-git"), std::string::npos);
    EXPECT_NE(error_of({"--wr\x1bong"}).find("--wr\\x1bong"), std::string::npos);
}

TEST(Options, Defaults) {
    const Choices values = combine(parse({"x"}).choices, {});
    EXPECT_EQ(values.description, "");
    EXPECT_EQ(values.language, Language::c);
    EXPECT_EQ(values.standard, 11);
    EXPECT_EQ(values.kind, Kind::executable);
    EXPECT_EQ(values.linking, Linking::dynamic);
    EXPECT_EQ(values.build, BuildSystem::both);
    EXPECT_EQ((*values.license)->id, "Unlicense");
    EXPECT_EQ(values.tests, true);
    EXPECT_EQ(combine(parse({"x", "--lang", "c++"}).choices, {}).standard, 17);
}

TEST(Options, HelpNamesEveryOption) {
    const std::string help = help_text();
    for (const char* option :
         {"--description", "--title", "--lang", "--std", "--type", "--linking", "--build", "--pkg", "--license", "--author",
          "--year", "--tests", "--no-tests", "--output", "--in-place", "--keep-existing", "--git", "--commit", "--no-git",
          "--template", "--print-template", "--config", "--no-config", "--dry-run", "--yes", "--list-licenses", "--help",
          "--version"}) {
        EXPECT_NE(help.find(option), std::string::npos) << option;
    }
}

TEST(Settings, AllKeys) {
    const Choices choices = parse_settings(
        "# comment\n\n lang = c++ \nstd=20\ntype = library\nlinking = both\r\nbuild = make\nlicense = apache-2.0\n"
        "author = José # Ñandú\ntests = no\ngit = commit\ntemplate = /t\noutput = /o",
        "FILE");
    EXPECT_EQ(choices.language, Language::cxx);
    EXPECT_EQ(choices.standard, 20);
    EXPECT_EQ(choices.kind, Kind::library);
    EXPECT_EQ(choices.linking, Linking::both);
    EXPECT_EQ(choices.build, BuildSystem::make);
    EXPECT_EQ((*choices.license)->id, "Apache-2.0");
    EXPECT_EQ(choices.author, "José # Ñandú");
    EXPECT_EQ(choices.tests, false);
    EXPECT_EQ(choices.repository, Repository::commit);
    EXPECT_EQ(choices.template_directory, "/t");
    EXPECT_EQ(choices.output, "/o");
}

TEST(Settings, ErrorsWithLine) {
    EXPECT_EQ(settings_error("\n#x\nlanguage = c\n"), "FILE:3: unknown key 'language'");
    EXPECT_EQ(settings_error("name = x"), "FILE:1: unknown key 'name'");
    EXPECT_EQ(settings_error("year = 2000"), "FILE:1: unknown key 'year'");
    EXPECT_EQ(settings_error("lang = c\nlang = c\n"), "FILE:2: 'lang' is already set in line 1");
    EXPECT_EQ(settings_error("lang c"), "FILE:1: expected 'key = value'");
    EXPECT_EQ(settings_error("\nlang = rust"), "FILE:2: lang: the value is 'rust', but must be c or c++");
    EXPECT_EQ(settings_error("author ="), "FILE:1: author: the value is empty");
    EXPECT_EQ(settings_error("std = 14\nlang = c"), "FILE:2: lang: there is no standard 14 for C");
    EXPECT_EQ(settings_error("type = executable\nlinking = both"), "FILE:2: linking: 'both' is only possible for a library");
    EXPECT_NE(settings_error("author = \xff"), "no error");
    EXPECT_NE(settings_error("git = yes"), "no error");
    EXPECT_NE(settings_error(std::string("lang = c\0", 9)), "no error");
}

TEST(Settings, Precedence) {
    const Choices settings =
        parse_settings("lang = c++\nstd = 20\nlicense = MIT\ntype = library\nlinking = both\noutput = o\n", "FILE");
    const Choices values = combine(parse({"--license", "isc", "x"}).choices, settings);
    EXPECT_EQ((*values.license)->id, "ISC");
    EXPECT_EQ(values.language, Language::cxx);
    EXPECT_EQ(values.standard, 20);
    EXPECT_EQ(values.linking, Linking::both);
    EXPECT_EQ(values.output, "o");
}

// "std = 20" belongs to the C++ projects of the user and must not disturb "--lang c".
TEST(Settings, ValuesThatDoNotFitToAnOption) {
    const Choices settings = parse_settings("lang = c++\nstd = 20\ntype = library\nlinking = both\n", "FILE");
    const Choices values = combine(parse({"--lang", "c", "--type", "executable", "x"}).choices, settings);
    EXPECT_EQ(values.standard, 11);
    EXPECT_EQ(values.linking, Linking::dynamic);
    EXPECT_THROW(combine(parse({"x"}).choices, parse_settings("std = 20", "FILE")), UsageError);
    EXPECT_EQ(combine(parse({"--lang", "c++", "x"}).choices, parse_settings("std = 20", "FILE")).standard, 20);
    EXPECT_THROW(combine(parse({"x"}).choices, parse_settings("linking = both", "FILE")), UsageError);
}

TEST(Settings, RandomInput) {
    const std::vector<std::string> parts = {"lang", "std", "author", "=", " ", "\n", "#", "c", "c++", "11", "x", "\r", "\xff",
                                            "type", "library", "linking", "both", std::string(1, '\0')};
    std::mt19937 random(11);
    int results = 0;
    for (int i = 0; i < 50000; ++i) {
        std::string content;
        for (std::size_t n = random() % 12; n > 0; --n) {
            content += parts[random() % parts.size()];
        }
        try {
            parse_settings(content, "FILE");
            ++results;
        } catch (const UsageError& error) {
            EXPECT_EQ(std::string(error.what()).rfind("FILE:", 0), 0U);
        }
    }
    EXPECT_GT(results, 1000);
}
