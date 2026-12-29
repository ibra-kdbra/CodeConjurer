// The command line, the settings file, the exit status and the output of the finished program.
#include <gtest/gtest.h>

#include <algorithm>

#include "core/license.hpp"
#include "support.hpp"

using namespace support;

namespace {

const std::string awkward = "100% \"free\" \\ */ $(HOME) #1 ${x} <b>";

int count_lines(const std::string& text) { return static_cast<int>(std::count(text.begin(), text.end(), '\n')); }

}  // namespace

TEST(Command, InformationGoesToStandardOutput) {
    const TemporaryDirectory work;
    const Surroundings here{work.path()};
    const Result help = run_cgen({"--help"}, here);
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.errors, "");
    EXPECT_EQ(help.output.rfind("usage: cgen", 0), 0U);
    EXPECT_EQ(run_cgen({"--version"}, here).output, "cgen 1.0.0\n");
    const Result licenses = run_cgen({"--list-licenses"}, here);
    EXPECT_EQ(count_lines(licenses.output), static_cast<int>(cgen::all_licenses().size()));
    EXPECT_NE(licenses.output.find("GPL-2.0-or-later    GNU General Public License v2.0 or later\n"), std::string::npos);
    EXPECT_TRUE(snapshot(work.path()).empty());
}

TEST(Command, WrongUseWritesNothing) {
    const TemporaryDirectory work;
    const Surroundings here{work.path()};
    for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
             {}, {"--yes"}, {"a", "b"}, {"--wrong", "x"}, {"a/b"}, {"../x"}, {"-x"}, {"Größe"}, {"--lang", "rust", "x"},
             {"--linking", "both", "x"}, {"--keep-existing", "x"}, {"--output", "missing", "x"}, {"--template", "missing", "x"},
             {"--config", "missing", "x"}, {"--type", "library", "m"}, {"--print-template"}, {"--year", "x", "y"}}) {
        const Result result = run_cgen(arguments, here);
        EXPECT_EQ(result.status, 2);
        EXPECT_EQ(result.output, "");
        EXPECT_EQ(count_lines(result.errors), 1) << result.errors;
        EXPECT_EQ(result.errors.rfind("cgen: ", 0), 0U) << result.errors;
        EXPECT_NE(result.errors.find("--help"), std::string::npos) << result.errors;
    }
    EXPECT_TRUE(snapshot(work.path()).empty());
}

TEST(Command, NameWithASpaceIsOneProject) {
    const TemporaryDirectory work;
    const Result result = run_cgen({"Weather Station"}, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_EQ(result.errors, "");
    EXPECT_EQ(result.output, "Created Weather-Station\n\n  cd Weather-Station\n  make && make check\n"
                             "  ./out/bin/Weather-Station\n");
    std::vector<std::string> top;
    for (const auto& entry : fs::directory_iterator(work.path())) {
        top.push_back(entry.path().filename());
    }
    EXPECT_EQ(top, std::vector<std::string>{"Weather-Station"});
    EXPECT_EQ(read_file(work / "Weather-Station/README.md").rfind("# Weather Station\n", 0), 0U);
}

TEST(Command, DescriptionArrivesInTheReadme) {
    const TemporaryDirectory work;
    EXPECT_EQ(run_cgen({"a", "--description", "C:\\data\\new"}, {work.path()}).status, 0);
    EXPECT_NE(read_file(work / "a/README.md").find("\nC:\\data\\new\n"), std::string::npos);
    EXPECT_EQ(run_cgen({"b", "--description", awkward, "--title", "Größe %s `id`"}, {work.path()}).status, 0);
    const std::string readme = read_file(work / "b/README.md");
    EXPECT_NE(readme.find("# Größe %s \\`id\\`\n"), std::string::npos);
    EXPECT_NE(readme.find("\n100% \"free\" \\ \\*/ \\$(HOME) \\#1 \\${x} \\<b>\n"), std::string::npos) << readme;
}

TEST(Command, OutputDirectory) {
    const TemporaryDirectory work;
    fs::create_directory(work / "it's here");
    const Result result = run_cgen({"--output", "it's here", "demo", "--build", "cmake"}, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_EQ(result.output, "Created it's here/demo\n\n  cd 'it'\\''s here/demo'\n"
                             "  cmake -S . -B build && cmake --build build\n  ./build/bin/demo\n");
    EXPECT_TRUE(fs::exists(work / "it's here/demo/README.md"));
    // The command that is shown must work, and nothing may control the terminal.
    fs::create_directory(work / "-dir");
    const std::string output = run_cgen({"--output=-dir", "demo"}, {work.path()}).output;
    EXPECT_NE(output.find("\n  cd ./-dir/demo\n"), std::string::npos) << output;
    fs::create_directory(work / "\x1b[1m");
    EXPECT_EQ(run_cgen({"--output=\x1b[1m", "demo"}, {work.path()}).output,
              "Created \\x1b[1m/demo\n\n  make && make check\n  ./out/bin/demo\n");
}

TEST(Command, DryRunPrintsTheFilesThatWouldBeCreated) {
    const TemporaryDirectory work;
    const std::vector<std::string> arguments = {"My Lib", "--type", "library", "--license", "LGPL-3.0-only", "--author", "A"};
    std::vector<std::string> dry = arguments;
    dry.push_back("--dry-run");
    const Result result = run_cgen(dry, {work.path()});
    EXPECT_EQ(result.status, 0) << result.errors;
    EXPECT_TRUE(snapshot(work.path()).empty());
    EXPECT_EQ(run_cgen(arguments, {work.path()}).status, 0);
    std::string expected;
    std::vector<std::string> files = files_below(work.path());
    std::sort(files.begin(), files.end());
    for (const std::string& path : files) {
        expected += path + "\n";
    }
    EXPECT_EQ(result.output, expected);
    // The target exists now, so the result would be an error.
    EXPECT_EQ(run_cgen(dry, {work.path()}).status, 1);
}

TEST(Command, SettingsFile) {
    const TemporaryDirectory work;
    const Surroundings here{work.path()};
    write_file(work / "good", "lang = c++\nlicense = MIT\nauthor = Jane\nbuild = make\n");
    EXPECT_EQ(run_cgen({"--config", "good", "a"}, here).status, 0);
    EXPECT_TRUE(fs::exists(work / "a/src/main.cpp"));
    EXPECT_FALSE(fs::exists(work / "a/CMakeLists.txt"));
    EXPECT_NE(read_file(work / "a/LICENSE").find(" Jane\n"), std::string::npos);
    // An option is stronger, and --no-config leaves the file out.
    EXPECT_EQ(run_cgen({"--config", "good", "--lang", "c", "b"}, here).status, 0);
    EXPECT_TRUE(fs::exists(work / "b/src/main.c"));

    write_file(work / "bad", "lang = c\nwrong = 1\n");
    const Result bad = run_cgen({"--config", "bad", "c"}, here);
    EXPECT_EQ(bad.status, 2);
    EXPECT_EQ(bad.errors.rfind("cgen: bad:2: unknown key 'wrong'", 0), 0U) << bad.errors;
    EXPECT_EQ(run_cgen({"--config", ".", "c"}, here).status, 2);
    EXPECT_FALSE(fs::exists(work / "c"));
}

TEST(Command, SettingsFromAPipe) {
    if (!has_program("bash")) {
        GTEST_SKIP() << "bash is not installed";
    }
    const TemporaryDirectory work;
    const Result result = run({"bash", "-c", "\"$0\" x --dry-run --config <(sleep 0.1; echo 'lang = c++')", CGEN_PROGRAM},
                              {work.path(), clean_environment()});
    EXPECT_NE(result.output.find("x/src/main.cpp\n"), std::string::npos) << result.errors;
}

TEST(Command, PlaceOfTheSettingsFile) {
    const TemporaryDirectory work;
    write_file(work / "xdg/cgen/config", "lang = c++\n");
    write_file(work / "home/.config/cgen/config", "build = make\n");
    const std::string home = work / "home";
    const std::string xdg = work / "xdg";
    const auto files = [&](std::vector<std::string> arguments, Surroundings setup) {
        arguments.insert(arguments.begin(), {CGEN_PROGRAM, "--dry-run", "x"});
        setup.directory = work.path();
        setup.without.emplace_back("SOURCE_DATE_EPOCH");
        return run(arguments, setup).output;
    };
    const std::string with_xdg = files({}, {{}, {{"HOME", home}, {"XDG_CONFIG_HOME", xdg}}});
    EXPECT_NE(with_xdg.find("main.cpp"), std::string::npos);
    EXPECT_NE(with_xdg.find("CMakeLists.txt"), std::string::npos);
    // A path that is not absolute does not count.
    for (const Surroundings& setup :
         {Surroundings{{}, {{"HOME", home}, {"XDG_CONFIG_HOME", "xdg"}}}, Surroundings{{}, {{"HOME", home}}, {"XDG_CONFIG_HOME"}}}) {
        const std::string with_home = files({}, setup);
        EXPECT_NE(with_home.find("main.c\n"), std::string::npos);
        EXPECT_EQ(with_home.find("CMakeLists.txt"), std::string::npos);
    }
    EXPECT_NE(files({"--no-config"}, {{}, {{"HOME", home}}, {"XDG_CONFIG_HOME"}}).find("CMakeLists.txt"), std::string::npos);
    EXPECT_NE(files({}, {{}, {}, {"XDG_CONFIG_HOME", "HOME"}}).find("CMakeLists.txt"), std::string::npos);
}

TEST(Command, CopyrightHolder) {
    const TemporaryDirectory work;
    const auto holder = [&](const std::string& name, const std::vector<std::string>& more, const Surroundings& setup) {
        std::vector<std::string> arguments = {name, "--license", "MIT", "--year", "2001"};
        arguments.insert(arguments.end(), more.begin(), more.end());
        Surroundings here = setup;
        here.directory = work.path();
        const Result result = run_cgen(arguments, here);
        EXPECT_EQ(result.status, 0) << result.errors;
        const std::string text = read_file(work / (name + "/LICENSE"));
        const std::size_t begin = text.find("(c) ") + 4;
        return text.substr(begin, text.find('\n', begin) - begin);
    };
    write_file(work / "config", "author = From File\n");
    const std::string gitconfig = work / "gitconfig";
    write_file(gitconfig, "[user]\n\tname = From Git\n");
    const Surroundings with_git{{}, {{"GIT_CONFIG_GLOBAL", gitconfig}}};
    EXPECT_EQ(holder("a", {"--config", "config", "--author", "José Ñandú & Söhne <mail@example.org>"}, with_git),
              "2001 José Ñandú & Söhne <mail@example.org>");
    EXPECT_EQ(holder("b", {"--config", "config"}, with_git), "2001 From File");
    EXPECT_EQ(holder("c", {}, with_git), "2001 From Git");
}

// Without a name anywhere, a licence that needs one is refused; the login name is not used.
TEST(Command, NoCopyrightHolder) {
    if (geteuid() != 0 || !has_program("setpriv")) {
        GTEST_SKIP() << "only root can run a program as a user without an entry in the user database";
    }
    const TemporaryDirectory work;
    fs::permissions(work.path(), fs::perms::all);
    fs::copy_file(CGEN_PROGRAM, work / "cgen");
    fs::permissions(work / "cgen", fs::perms::others_read | fs::perms::others_exec, fs::perm_options::add);
    const auto as_nobody = [&](const std::string& license) {
        return run({"setpriv", "--reuid=54321", "--regid=54321", "--clear-groups", "./cgen", "--no-config", "--license", license,
                    "x-" + license},
                   {work.path(), {{"HOME", work.path()}, {"USER", "login"}, {"GIT_CONFIG_NOSYSTEM", "1"}}, {"XDG_CONFIG_HOME"}});
    };
    for (const char* license : {"MIT", "ISC", "0BSD", "BSD-1-Clause", "BSD-2-Clause", "BSD-3-Clause"}) {
        const Result result = as_nobody(license);
        EXPECT_EQ(result.status, 2) << result.errors;
        EXPECT_NE(result.errors.find("--author"), std::string::npos) << result.errors;
        EXPECT_FALSE(fs::exists(work / ("x-" + std::string(license))));
    }
    for (const char* license : {"Unlicense", "Apache-2.0", "none"}) {
        EXPECT_EQ(as_nobody(license).status, 0);
        EXPECT_EQ(read_file(work / ("x-" + std::string(license)) / "README.md").find("Copyright"), std::string::npos);
    }
}

TEST(Command, Year) {
    const TemporaryDirectory work;
    const auto year = [&](const std::string& name, const std::vector<std::string>& more, const std::string& epoch) {
        std::vector<std::string> arguments = {CGEN_PROGRAM, "--no-config", "--author", "A", "--license", "MIT", name};
        arguments.insert(arguments.end(), more.begin(), more.end());
        EXPECT_EQ(run(arguments, {work.path(), {{"SOURCE_DATE_EPOCH", epoch}}}).status, 0);
        const std::string text = read_file(work / (name + "/LICENSE"));
        return text.substr(text.find("(c) ") + 4, 4);
    };
    EXPECT_EQ(year("a", {}, "0"), "1970");
    EXPECT_EQ(year("b", {}, "946684799"), "1999");  // the last second of 1999
    EXPECT_EQ(year("c", {}, "946684800"), "2000");
    EXPECT_EQ(year("d", {"--year", "0800"}, "0"), "0800");
    EXPECT_EQ(year("e", {}, ""), run({"date", "-u", "+%Y"}).output.substr(0, 4));
    for (const char* epoch : {"x", "-1", "1.5", "99999999999999999999", "999999999999"}) {
        EXPECT_EQ(run({CGEN_PROGRAM, "--no-config", "f"}, {work.path(), {{"SOURCE_DATE_EPOCH", epoch}}}).status, 2) << epoch;
    }
    EXPECT_FALSE(fs::exists(work / "f"));
}

TEST(Command, SameBytesInEveryEnvironment) {
    const TemporaryDirectory work;
    const std::vector<std::string> arguments = {"demo", "--type", "library", "--linking", "both", "--license", "MIT",
                                                "--author", "Ä", "--description", awkward, "--output"};
    const auto create = [&](const std::string& directory, const Surroundings& setup) {
        fs::create_directory(work / directory);
        std::vector<std::string> all = arguments;
        all.push_back(directory);
        Surroundings here = setup;
        here.directory = work.path();
        here.variables.emplace("SOURCE_DATE_EPOCH", "1700000000");
        all.insert(all.begin(), {CGEN_PROGRAM, "--no-config"});
        EXPECT_EQ(run(all, here).status, 0);
        return snapshot(work / directory);
    };
    const auto first = create("a", {});
    EXPECT_EQ(create("b", {{}, {{"LC_ALL", "de_DE.UTF-8"}, {"TZ", "Pacific/Kiritimati"}}}), first);
    EXPECT_EQ(create("c", {{}, {{"LC_ALL", "C"}, {"TZ", "America/Los_Angeles"}, {"SHELL", "/bin/false"}}}), first);
    Surroundings strict;
    strict.umask = 077;
    EXPECT_EQ(create("d", strict), first);
}

TEST(Command, PermissionsFollowTheUmask) {
    const TemporaryDirectory work;
    for (const int mask : {022, 002, 077}) {
        const std::string name = "p" + std::to_string(mask);
        Surroundings setup{work.path()};
        setup.umask = mask;
        EXPECT_EQ(run_cgen({name}, setup).status, 0);
        for (const auto& entry : fs::recursive_directory_iterator(work / name)) {
            const int expected = (entry.is_directory() ? 0777 : 0666) & ~mask;
            EXPECT_EQ(static_cast<int>(entry.status().permissions()), expected) << entry.path();
        }
        EXPECT_EQ(static_cast<int>(fs::status(work / name).permissions()), 0777 & ~mask);
    }
}

TEST(Command, OutputThatCannotBeWritten) {
    const TemporaryDirectory work;
    if (!fs::exists("/dev/full")) {
        GTEST_SKIP() << "there is no /dev/full";
    }
    const auto to_full_disk = [&](const std::string& command) {
        return run({"sh", "-c", command + " > /dev/full", CGEN_PROGRAM}, {work.path(), clean_environment()});
    };
    EXPECT_EQ(to_full_disk("\"$0\" --help").status, 1);
    // The project itself is complete, so this is a success with a message.
    const Result result = to_full_disk("\"$0\" --no-config demo");
    EXPECT_EQ(result.status, 0);
    EXPECT_NE(result.errors.find("standard output"), std::string::npos);
    EXPECT_TRUE(fs::exists(work / "demo/README.md"));
}

TEST(Command, ClosedStandardFiles) {
    const TemporaryDirectory work;
    const Result result = run({"sh", "-c", "\"$0\" --no-config demo <&- >&- 2>&-", CGEN_PROGRAM}, {work.path(), clean_environment()});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(read_file(work / "demo/.gitignore"), "/out/\n/build/\n");
}

// No question without a terminal, and no terminal is needed.
TEST(Command, WithoutATerminal) {
    const TemporaryDirectory work;
    if (has_program("setsid")) {
        EXPECT_EQ(run({"setsid", "-w", CGEN_PROGRAM, "--no-config", "demo"}, {work.path(), clean_environment()}).status, 0);
    }
    const Result result = run_cgen({}, {work.path(), {}, {}, "demo\n"});
    EXPECT_EQ(result.status, 2);
    EXPECT_NE(result.errors.find("name of the project is missing"), std::string::npos);
}
