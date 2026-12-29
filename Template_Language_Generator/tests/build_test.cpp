// Builds, tests, installs and uses the generated projects.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>

#include "core/name.hpp"
#include "support.hpp"

using namespace support;

namespace {

const std::string awkward = "100% \"free\" \\ */ $(HOME) #1 ${x} <b>";

struct Combination {
    std::string language = "c";
    std::string type = "executable";
    std::string linking = "dynamic";
    std::string build = "make";
    std::string compiler = "gcc";

    std::string file_name() const {
        std::string result = language + "_" + type + "_" + linking + "_" + build + "_" + compiler;
        std::replace(result.begin(), result.end(), '+', 'x');
        return result;
    }
    std::string cxx_compiler() const { return compiler == "gcc" ? "g++" : "clang++"; }
};

std::ostream& operator<<(std::ostream& out, const Combination& c) { return out << c.file_name(); }

// Runs a command and expects success and no warning.
Result expect_success(const std::vector<std::string>& command, const fs::path& directory,
                      std::map<std::string, std::string> variables = {}) {
    for (const auto& [name, value] : clean_environment()) {
        variables.emplace(name, value);
    }
    const Surroundings setup{directory, variables, {"CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "LDLIBS", "MAKEFLAGS", "MAKELEVEL", "DESTDIR"}};
    const Result result = run(command, setup);
    std::string shown;
    for (const std::string& argument : command) {
        shown += argument + " ";
    }
    EXPECT_EQ(result.status, 0) << shown << "\n" << result.output << result.errors;
    EXPECT_EQ(result.errors.find("warning"), std::string::npos) << shown << "\n" << result.errors;
    return result;
}

std::vector<std::string> compiler_options(const Combination& c) {
    if (c.build == "make") {
        return {"CC=" + c.compiler, "CXX=" + c.cxx_compiler()};
    }
    return {c.language == "c" ? "-DCMAKE_C_COMPILER=" + c.compiler : "-DCMAKE_CXX_COMPILER=" + c.cxx_compiler()};
}

// A project of a combination, and the commands of its build system.
class Generated {
public:
    Generated(const fs::path& directory, const std::string& name, const Combination& combination,
              const std::vector<std::string>& more = {})
        : combination_(combination), name_(cgen::make_project_name(name)), path_(directory / name_.file_name) {
        std::vector<std::string> arguments = {name, "--lang", combination.language, "--type", combination.type,
                                              "--linking", combination.linking, "--build", combination.build,
                                              "--license", "MIT", "--author", "Jane \\ \"Doe\"", "--output", directory};
        arguments.insert(arguments.end(), more.begin(), more.end());
        const Result result = run_cgen(arguments, {directory});
        EXPECT_EQ(result.status, 0) << result.errors;
    }

    bool make() const { return combination_.build == "make"; }
    const fs::path& path() const { return path_; }
    const cgen::ProjectName& name() const { return name_; }
    fs::path binary() const {
        return path_ / (make() ? "out/bin" : "build/bin") / (combination_.type == "library" ? "example" : name_.file_name);
    }

    Result build(const std::vector<std::string>& more = {}, std::map<std::string, std::string> variables = {}) const {
        const std::vector<std::string> options = compiler_options(combination_);
        if (make()) {
            std::vector<std::string> command = {"make"};
            command.insert(command.end(), options.begin(), options.end());
            command.insert(command.end(), more.begin(), more.end());
            return expect_success(command, path_, variables);
        }
        std::vector<std::string> command = {"cmake", "-S", ".", "-B", "build"};
        command.insert(command.end(), options.begin(), options.end());
        command.insert(command.end(), more.begin(), more.end());
        expect_success(command, path_, variables);
        return expect_success({"cmake", "--build", "build"}, path_, variables);
    }

    void run_tests(const std::vector<std::string>& more = {}) const {
        if (make()) {
            std::vector<std::string> command = {"make", "check"};
            const std::vector<std::string> options = compiler_options(combination_);
            command.insert(command.end(), options.begin(), options.end());
            command.insert(command.end(), more.begin(), more.end());
            EXPECT_NE(expect_success(command, path_).output.find("passed: "), std::string::npos);
        } else {
            EXPECT_NE(expect_success({"ctest", "--output-on-failure"}, path_ / "build").output.find("100% tests passed"),
                      std::string::npos);
        }
    }

    void install(const fs::path& prefix) const {
        if (make()) {
            std::vector<std::string> command = {"make", "install", "PREFIX=" + prefix.string()};
            const std::vector<std::string> options = compiler_options(combination_);
            command.insert(command.end(), options.begin(), options.end());
            expect_success(command, path_);
        } else {
            expect_success({"cmake", "--install", "build", "--prefix", prefix}, path_);
        }
    }

    void uninstall(const fs::path& prefix) const {
        if (make()) {
            expect_success({"make", "uninstall", "PREFIX=" + prefix.string(), "CC=missing", "CXX=missing"}, path_);
        } else {
            expect_success({"cmake", "--build", "build", "--target", "uninstall"}, path_);
        }
    }

private:
    Combination combination_;
    cgen::ProjectName name_;
    fs::path path_;
};

std::string pkg_config_path(const fs::path& prefix) {
    std::string result;
    for (const auto& entry : fs::recursive_directory_iterator(prefix)) {
        if (entry.path().filename() == "pkgconfig") {
            result += (result.empty() ? "" : ":") + entry.path().string();
        }
    }
    return result;
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> result;
    std::string word;
    for (const char c : text) {
        if (c != ' ' && c != '\n') {
            word += c;
        } else if (!word.empty()) {
            result.push_back(std::exchange(word, ""));
        }
    }
    return result;
}

// A program that knows nothing but the output of pkg-config.
void use_installed_library(const fs::path& directory, const fs::path& prefix, const cgen::ProjectName& name, const Combination& c,
                           bool cxx_program) {
    const std::string source = c.language == "c"
                                   ? "#include <" + name.identifier + "/" + name.identifier +
                                         ".h>\nint main(void) { double v[2] = {1, 4}, m = 0; return " + name.function_prefix +
                                         "mean(v, 2, &m) == 0 && m == 2.5 ? 0 : 1; }\n"
                                   : "#include <" + name.identifier + "/" + name.identifier + ".hpp>\nint main() { return " +
                                         name.identifier + "::mean({1, 4}) == 2.5 ? 0 : 1; }\n";
    const std::string file = cxx_program ? "user.cpp" : "user.c";
    write_file(directory / file, source);
    const Result flags = expect_success({"pkg-config", "--cflags", "--libs", name.file_name}, directory,
                                        {{"PKG_CONFIG_PATH", pkg_config_path(prefix)}});
    std::vector<std::string> command = {cxx_program ? c.cxx_compiler() : c.compiler, "-Wall", "-Wextra", file, "-o", "user"};
    for (const std::string& word : words(flags.output)) {
        command.push_back(word);
    }
    expect_success(command, directory);
    std::string library_path;
    for (const auto& entry : fs::recursive_directory_iterator(prefix)) {
        if (entry.path().extension() == ".pc") {
            library_path += entry.path().parent_path().parent_path().string() + ":";
        }
    }
    expect_success({"./user"}, directory, {{"LD_LIBRARY_PATH", library_path}});
}

std::string without_compiler(const Combination& c) {
    for (const std::string& program : {c.build, c.language == "c" ? c.compiler : c.cxx_compiler()}) {
        if (!has_program(program)) {
            return program + " is not installed";
        }
    }
    return "";
}

std::vector<Combination> combinations() {
    std::vector<Combination> result;
    int kind = 0;
    for (const char* language : {"c", "c++"}) {
        for (const auto& [type, linking] : std::vector<std::pair<const char*, const char*>>{
                 {"executable", "static"}, {"executable", "dynamic"}, {"library", "static"}, {"library", "dynamic"}, {"library", "both"}}) {
            // The short selection has every kind of project with both build systems, one with GCC
            // and the other one with Clang.
            const bool swapped = kind++ % 2 != 0;
            for (const bool cmake : {false, true}) {
                for (const bool clang : {false, true}) {
                    if (FULL_MATRIX != 0 || (cmake != clang) == swapped) {
                        result.push_back({language, type, linking, cmake ? "cmake" : "make", clang ? "clang" : "gcc"});
                    }
                }
            }
        }
    }
    return result;
}

class Matrix : public testing::TestWithParam<Combination> {};

}  // namespace

TEST_P(Matrix, BuildTestInstallUseUninstall) {
    const Combination c = GetParam();
    if (const std::string reason = without_compiler(c); !reason.empty()) {
        GTEST_SKIP() << reason;
    }
    const TemporaryDirectory work;
    const Generated project(work.path(), "Weather Station", c, {"--description", awkward});
    project.build();
    project.run_tests();
    EXPECT_EQ(expect_success({project.binary(), c.type == "library" ? "2" : "Ada"}, work.path()).output,
              c.type == "library" ? "2\n" : "Hello, Ada!\n");

    const fs::path prefix = work / "prefix";
    project.install(prefix);
    if (c.type == "library") {
        EXPECT_NE(files_below(prefix).size(), 0U);
        use_installed_library(work.path(), prefix, project.name(), c, c.language != "c");
        if (c.language == "c") {
            use_installed_library(work.path(), prefix, project.name(), c, true);
        }
    } else {
        EXPECT_EQ(expect_success({prefix / "bin/Weather-Station", "--version"}, work.path()).output, "Weather Station 0.1.0\n");
        const std::string kind = run({"file", "-L", prefix / "bin/Weather-Station"}).output;
        if (!kind.empty()) {
            EXPECT_EQ(kind.find("statically linked") != std::string::npos || kind.find("static-pie") != std::string::npos,
                      c.linking == "static")
                << kind;
        }
    }
    project.uninstall(prefix);
    EXPECT_EQ(files_below(prefix), std::vector<std::string>{});
    EXPECT_FALSE(fs::exists(prefix / "include/weather_station"));
}

INSTANTIATE_TEST_SUITE_P(Projects, Matrix, testing::ValuesIn(combinations()),
                         [](const auto& test) { return test.param.file_name(); });

// Names that are targets of build tools, keywords, names of the C library or names that the
// templates use themselves.
struct AwkwardProject {
    std::string name;
    Combination kind;
};

std::string test_name(const AwkwardProject& project) {
    return cgen::make_project_name(project.name).identifier + "_" + project.kind.file_name();
}

std::ostream& operator<<(std::ostream& out, const AwkwardProject& project) { return out << test_name(project); }

std::vector<AwkwardProject> awkward_projects() {
    std::vector<AwkwardProject> result;
    int number = 0;
    for (const char* name : {"test", "install", "json-2.0", "all", "clean", "src", "new", "a--b", "clock", "linux", "lib", "libfoo",
                             "check", "example", "greeting", "Makefile", "mean", "main", "failures"}) {
        for (const char* build : {"make", "cmake"}) {
            for (const char* type : {"library", "executable"}) {
                for (const char* language : {"c", "c++"}) {
                    // The short selection takes some of them, each time of another kind.
                    if (FULL_MATRIX == 0 && number++ % 17 != 0) {
                        continue;
                    }
                    Combination kind;
                    kind.language = language;
                    kind.type = type;
                    kind.build = build;
                    result.push_back({name, kind});
                }
            }
        }
    }
    return result;
}

class AwkwardNames : public testing::TestWithParam<AwkwardProject> {};

TEST_P(AwkwardNames, BuildTestInstallUseUninstall) {
    const auto& [name, c] = GetParam();
    const TemporaryDirectory work;
    const Generated project(work.path(), name, c, {"--description", awkward});
    project.build();
    project.run_tests();
    project.install(work / "prefix");
    if (c.type == "library") {
        use_installed_library(work.path(), work / "prefix", project.name(), c, c.language != "c");
    }
    project.uninstall(work / "prefix");
    EXPECT_EQ(files_below(work / "prefix"), std::vector<std::string>{});
}

INSTANTIATE_TEST_SUITE_P(Projects, AwkwardNames, testing::ValuesIn(awkward_projects()),
                         [](const auto& test) { return test_name(test.param); });

TEST(Build, EveryStandard) {
    int number = 0;
    const TemporaryDirectory work;
    for (const auto& [language, standards] : std::vector<std::pair<std::string, std::vector<std::string>>>{
             {"c", {"99", "23"}}, {"c++", {"11", "14", "20", "23"}}}) {
        for (const std::string& standard : standards) {
            for (const char* type : {"executable", "library"}) {
                if (FULL_MATRIX == 0 && number++ % 3 != 0) {
                    continue;
                }
                Combination c;
                c.language = language;
                c.type = type;
                const Generated project(work.path(), "x" + standard + language.substr(0, 1) + std::to_string(language.size()) + type, c,
                                        {"--std", standard});
                project.build();
                project.run_tests();
            }
        }
    }
    Combination c;
    c.build = "cmake";
    Generated(work.path(), "newest", c, {"--std", "23"}).build();
}

// Every text arrives in the pkg-config file, or at least does not damage it.
TEST(Build, DescriptionInThePkgConfigFile) {
    for (const char* build : {"make", "cmake"}) {
        const TemporaryDirectory work;
        Combination c;
        c.type = "library";
        c.linking = "static";
        c.build = build;
        const Generated project(work.path(), "demo", c, {"--description", awkward, "--no-tests"});
        project.build();
        project.install(work / "prefix");
        const Result list = expect_success({"pkg-config", "--list-all"}, work.path(),
                                           {{"PKG_CONFIG_LIBDIR", pkg_config_path(work / "prefix")}, {"PKG_CONFIG_PATH", ""}});
        EXPECT_NE(list.output.find(awkward + "\n"), std::string::npos) << list.output;
        EXPECT_EQ(expect_success({"pkg-config", "--modversion", "demo"}, work.path(),
                                 {{"PKG_CONFIG_PATH", pkg_config_path(work / "prefix")}})
                      .output,
                  "0.1.0\n");
    }
}

TEST(Build, DifficultDescriptions) {
    const TemporaryDirectory work;
    std::vector<std::string> expected;
    int number = 0;
    for (const char* text : {"ends with \\", "what?\?/", "/* /**/ */", "\\#", "$", "$$ $< @x@ ;", "it's", "`id`", "endif", "[=[ ]=] ]]",
                             "%s %n", "Größe €"}) {
        for (const char* build : {"make", "cmake"}) {
            for (const char* type : {"library", "executable"}) {
                if (FULL_MATRIX == 0 && number % 5 != 0) {
                    ++number;
                    continue;
                }
                Combination c;
                c.type = type;
                c.language = number % 2 == 0 ? "c" : "c++";
                c.build = build;
                const std::string name = "demo" + std::to_string(number++);
                SCOPED_TRACE(text);
                const Generated project(work.path(), name, c, {"--description", text, "--title", text, "--no-tests"});
                project.build();
                if (c.type == "executable") {
                    EXPECT_EQ(expect_success({project.binary(), "--version"}, work.path()).output, std::string(text) + " 0.1.0\n");
                } else {
                    project.install(work / "prefix");
                    // A backslash at the end or before # cannot be written in this format.
                    expected.push_back(name + " - " + (text[0] == '\\' ? "\\ #" : text[0] == 'e' && text[3] == 's' ? "ends with \\." : text));
                }
            }
        }
    }
    const std::string list = expect_success({"pkg-config", "--list-all"}, work.path(),
                                            {{"PKG_CONFIG_LIBDIR", pkg_config_path(work / "prefix")}, {"PKG_CONFIG_PATH", ""}})
                                 .output;
    for (const std::string& line : expected) {
        EXPECT_NE(list.find(line + "\n"), std::string::npos) << line << "\n" << list;
    }
    EXPECT_GT(expected.size(), 2U);
}

TEST(Build, ReadmeCommandsWork) {
    int number = 0;
    for (const char* language : {"c", "c++"}) {
        for (const char* type : {"executable", "library"}) {
            for (const char* build : {"make", "cmake"}) {
                if (FULL_MATRIX == 0 && number++ % 3 != 0) {
                    continue;
                }
                const TemporaryDirectory work;
                Combination c;
                c.language = language;
                c.type = type;
                c.build = build;
                const Generated project(work.path(), "My Demo", c);
                const std::string readme = read_file(project.path() / "README.md");
                std::string script = "set -e\n";
                const std::string begin_mark = "```sh\n";
                for (std::size_t begin = 0; (begin = readme.find(begin_mark, begin)) != std::string::npos;) {
                    begin += begin_mark.size();
                    script += readme.substr(begin, readme.find("```", begin) - begin);
                }
                fs::create_directory(work / "home");
                const Result result = expect_success({"sh", "-c", script}, project.path(), {{"HOME", work / "home"}});
                EXPECT_NE(result.output.find(c.type == "library" ? "\n3\n" : "\nHello, Ada!\n"), std::string::npos) << result.output;
                EXPECT_EQ(files_below(work / "home"), std::vector<std::string>{}) << script;
            }
        }
    }
}

// Everything that a project owner does later with make.
TEST(Build, WorkWithMake) {
    for (const char* language : {"c", "c++"}) {
        const TemporaryDirectory work;
        Combination c;
        c.language = language;
        // One of the names ends like a file with the dependencies of an object file.
        const Generated project(work.path(), c.language == "c" ? "demo.d" : "demo", c);
        const std::string suffix = c.language == "c" ? "c" : "cpp";
        const std::string header = c.language == "c" ? "h" : "hpp";
        const auto source = [&](const std::string& name) { return project.path() / "src" / name; };
        project.build();
        EXPECT_EQ(project.build().output, "make: Nothing to be done for 'all'.\n");

        // A second source file, in a directory of its own, without a change of the Makefile.
        write_file(source("more/twice." + suffix), "#include \"twice." + header + "\"\nint twice(int x) { return FACTOR * x; }\n");
        write_file(source("more/twice." + header), "#define FACTOR 2\nint twice(int x);\n");
        write_file(source("main." + suffix),
                   "#include \"more/twice." + header + "\"\n#include <stdio.h>\nint main(void) { return printf(\"%d\\n\", twice(4)) < 0; }\n");
        project.build();
        EXPECT_EQ(expect_success({project.binary()}, work.path()).output, "8\n");
        EXPECT_EQ(project.build().output, "make: Nothing to be done for 'all'.\n");

        // A changed header compiles everything that includes it, and only that.
        run({"sleep", "0.02"});
        write_file(source("more/twice." + header), "#define FACTOR 3\nint twice(int x);\n");
        const std::string output = project.build().output;
        EXPECT_NE(output.find("src/more/twice.o"), std::string::npos);
        EXPECT_EQ(output.find("-c -o out/obj/src/greeting.o"), std::string::npos) << output;
        EXPECT_EQ(expect_success({project.binary()}, work.path()).output, "12\n");

        // The same for a test program.
        write_file(project.path() / ("tests/test_more." + suffix), "#include \"more.h\"\nint main(void) { return RESULT; }\n");
        write_file(project.path() / "tests/more.h", "#define RESULT 0\n");
        project.run_tests();
        run({"sleep", "0.02"});
        write_file(project.path() / "tests/more.h", "#define RESULT 1\n");
        EXPECT_NE(run({"make", "check", "CC=gcc", "CXX=g++"}, {project.path()}).output.find("FAILED: out/tests/test_more"), std::string::npos);
        fs::remove(project.path() / ("tests/test_more." + suffix));

        // Files that go away do not stay in the program or stop the build.
        fs::remove_all(project.path() / "src/more");
        write_file(source("main." + suffix), "int main(void) { return 0; }\n");
        project.build();
        project.run_tests();

        // Own flags do not remove the flags of the project, and lead to a new build.
        const std::string flags = c.language == "c" ? "CFLAGS" : "CXXFLAGS";
        const std::string own = project.build({flags + "=-O0 -g", "CPPFLAGS=-DMY_OWN=1", "LDFLAGS=-Wl,-O1", "LDLIBS=-lm"}).output;
        EXPECT_NE(own.find(" -std="), std::string::npos) << own;
        EXPECT_NE(own.find(" -Isrc "), std::string::npos) << own;
        EXPECT_NE(own.find("-DMY_OWN=1 -O0 -g"), std::string::npos) << own;
        EXPECT_NE(own.find("-Wl,-O1"), std::string::npos) << own;
        EXPECT_NE(own.find(" -lm"), std::string::npos) << own;

        project.build({"clean"});
        EXPECT_FALSE(fs::exists(project.path() / "out"));
    }
}

TEST(Build, WorkWithCMake) {
    const TemporaryDirectory work;
    Combination c;
    c.build = "cmake";
    const Generated project(work.path(), "demo", c);
    project.build();
    const std::string again = expect_success({"cmake", "--build", "build"}, project.path()).output;
    EXPECT_EQ(again.find("Building"), std::string::npos) << again;
    EXPECT_EQ(again.find("Linking"), std::string::npos) << again;

    run({"sleep", "0.02"});
    write_file(project.path() / "src/more/twice.c", "#include \"twice.h\"\nint twice(int x) { return FACTOR * x; }\n");
    write_file(project.path() / "src/more/twice.h", "#define FACTOR 2\nint twice(int x);\n");
    write_file(project.path() / "src/main.c",
               "#include \"more/twice.h\"\n#include <stdio.h>\nint main(void) { return printf(\"%d\\n\", twice(4)) < 0; }\n");
    write_file(project.path() / "tests/test_twice.c", "#include \"more/twice.h\"\nint main(void) { return twice(1) == 2 ? 0 : 1; }\n");
    expect_success({"cmake", "--build", "build"}, project.path());
    EXPECT_EQ(expect_success({project.binary()}, work.path()).output, "8\n");
    EXPECT_NE(expect_success({"ctest"}, project.path() / "build").output.find("out of 2"), std::string::npos);

    run({"sleep", "0.02"});
    write_file(project.path() / "src/more/twice.h", "#define FACTOR 3\nint twice(int x);\n");
    const std::string output = expect_success({"cmake", "--build", "build"}, project.path()).output;
    EXPECT_EQ(expect_success({project.binary()}, work.path()).output, "12\n");
    EXPECT_EQ(output.find("greeting.c.o"), std::string::npos) << output;
}

// A failing test must make "make check" fail.
TEST(Build, FailingTestIsReported) {
    const TemporaryDirectory work;
    const Generated project(work.path(), "demo", {});
    write_file(project.path() / "tests/test_wrong.c", "int main(void) { return 1; }\n");
    const Result result = run({"make", "check"}, {project.path()});
    EXPECT_NE(result.status, 0);
    EXPECT_NE(result.output.find("passed: out/tests/test_greeting"), std::string::npos);
    EXPECT_NE(result.output.find("FAILED: out/tests/test_wrong"), std::string::npos);
}

TEST(Build, ParallelBuilds) {
    const TemporaryDirectory work;
    Combination c;
    c.type = "library";
    c.linking = "both";
    const Generated project(work.path(), "demo", c);
    for (int i = 0; i < 6; ++i) {
        write_file(project.path() / ("src/part" + std::to_string(i) + ".c"), "int part" + std::to_string(i) + "(void);\nint part" +
                                                                                std::to_string(i) + "(void) { return 0; }\n");
    }
    for (int i = 0; i < (FULL_MATRIX != 0 ? 50 : 5); ++i) {
        expect_success({"make", "-j8", "all", "check"}, project.path());
        expect_success({"make", "clean"}, project.path());
    }
}

TEST(Build, OtherShell) {
    const TemporaryDirectory work;
    const Generated project(work.path(), "demo", {});
    for (const char* shell : {"/bin/bash", "/bin/dash", "/bin/ksh"}) {
        if (fs::exists(shell)) {
            expect_success({"make", "SHELL=" + std::string(shell), "clean", "all"}, project.path());
            expect_success({"make", "SHELL=" + std::string(shell), "check"}, project.path());
        }
    }
}

TEST(Build, PathWithSpaces) {
    for (const char* build : {"make", "cmake"}) {
        const TemporaryDirectory work;
        fs::create_directory(work / "my projects");
        Combination c;
        c.type = "library";
        c.linking = "both";
        c.build = build;
        const Generated project(work / "my projects", "demo", c);
        project.build();
        project.run_tests();
    }
}

TEST(Build, Sanitizers) {
    const std::string bug = "\nint broken(int index);\nint broken(int index) { int data[4] = {0}; data[index & 7] = 1; return data[0]; }\n";
    for (const char* linking : {"static", "dynamic"}) {  // a static program is linked dynamically for this
        for (const char* build : {"make", "cmake"}) {
            const TemporaryDirectory work;
            Combination c;
            c.linking = linking;
            c.build = build;
            const Generated project(work.path(), "demo", c);
            write_file(project.path() / "src/main.c", bug + "int main(int argc, char *argv[]) { (void)argv; return broken(argc + 4); }\n");
            project.build({std::string(build) == "make" ? "SANITIZE=1" : "-DDEMO_SANITIZE=ON"});
            const Result result = run({project.binary()}, {work.path()});
            EXPECT_NE(result.status, 0);
            EXPECT_NE(result.errors.find("runtime error: index 5 out of bounds"), std::string::npos) << result.errors;
        }
    }
    const TemporaryDirectory work;
    Combination library;
    library.type = "library";
    const Generated project(work.path(), "demo", library);
    project.build({"SANITIZE=1"});
    project.run_tests({"SANITIZE=1"});
}

// The debug information is in a second file, and gdb finds it from the installed program.
TEST(Build, SplitDebugInformation) {
    if (!has_program("gdb") || !has_program("objcopy")) {
        GTEST_SKIP() << "gdb or objcopy is not installed";
    }
    for (const char* type : {"executable", "library"}) {
        for (const char* build : {"make", "cmake"}) {
            if (FULL_MATRIX == 0 && (std::string(type) == "library") != (std::string(build) == "cmake")) {
                continue;
            }
            const TemporaryDirectory work;
            Combination c;
            c.type = type;
            c.build = build;
            const std::string option = std::string(build) == "make" ? "SPLIT_DEBUG=1" : "-DDEMO_SPLIT_DEBUG=ON";
            const Generated project(work.path(), "demo", c);
            project.build({option});
            const fs::path prefix = work / "prefix";
            if (project.make()) {
                expect_success({"make", "install", "CC=gcc", option, "PREFIX=" + prefix.string()}, project.path());
                EXPECT_EQ(expect_success({"make", "CC=gcc", option}, project.path()).output, "make: Nothing to be done for 'all'.\n");
            } else {
                project.install(prefix);
            }
            fs::path installed;
            for (const auto& entry : fs::recursive_directory_iterator(prefix)) {
                if (entry.path().filename() == (c.type == "library" ? "libdemo.so" : "demo")) {
                    installed = entry.path();
                }
            }
            fs::rename(project.path(), work / "moved");  // so that only the installed files can help
            const std::string function = c.type == "library" ? "demo_mean" : "demo_greeting";
            const std::string output =
                run({"gdb", "-batch", "-nx", "-ex", "info line " + function, installed.string()}, {work.path(), clean_environment()}).output;
            EXPECT_NE(output.find("Line "), std::string::npos) << installed << "\n" << output;
            fs::rename(work / "moved", project.path());
            project.uninstall(prefix);
            EXPECT_EQ(files_below(prefix), std::vector<std::string>{});
        }
    }
}

TEST(Build, SharedLibraryShowsOnlyThePublicFunctions) {
    for (const char* build : {"make", "cmake"}) {
        const TemporaryDirectory work;
        Combination c;
        c.type = "library";
        c.build = build;
        const Generated project(work.path(), "MyLib", c);
        write_file(project.path() / "src/internal.c", "int mylib_internal(void);\nint mylib_internal(void) { return 1; }\n");
        project.build();
        const fs::path library = project.path() / (project.make() ? "out/lib" : "build/lib") / "libMyLib.so";
        std::string names;
        for (const std::string& word : words(expect_success({"nm", "-D", "--defined-only", library}, work.path()).output)) {
            names += word.size() > 1 && word.rfind("0000", 0) != 0 ? word + "\n" : "";
        }
        EXPECT_EQ(names, "mylib_mean\n");
        EXPECT_NE(expect_success({"objdump", "-p", library}, work.path()).output.find("SONAME               libMyLib.so.0\n"),
                  std::string::npos);
        EXPECT_EQ(fs::read_symlink(library), "libMyLib.so.0");
        EXPECT_EQ(fs::read_symlink(library.string() + ".0"), "libMyLib.so.0.1.0");
    }
}

// The library "base" is made with cgen, installed, and used by other generated projects.
TEST(Build, Packages) {
    for (const char* build : {"make", "cmake"}) {
        const TemporaryDirectory work;
        const fs::path prefix = work / "prefix";
        Combination c;
        c.type = "library";
        c.linking = "both";
        c.build = build;
        const Generated base(work.path(), "base", c);
        base.build();
        base.install(prefix);
        const std::map<std::string, std::string> variables = {{"PKG_CONFIG_PATH", pkg_config_path(prefix)}};
        const std::string library_path = fs::path(pkg_config_path(prefix)).parent_path();

        c.linking = "static";
        const Generated middle(work.path(), "middle", c, {"--pkg", "base"});
        write_file(middle.path() / "src/more.c",
                   "#include <base/base.h>\n#include \"middle/middle.h\"\n"
                   "int middle_mean(const double *values, size_t count, double *result) { return base_mean(values, count, result); }\n");
        fs::remove(middle.path() / "src/middle.c");
        middle.build({}, variables);
        const fs::path archive = middle.path() / (middle.make() ? "out/lib" : "build/lib") / "libmiddle.a";
        for (const std::string& member : words(expect_success({"ar", "t", archive}, work.path()).output)) {
            EXPECT_EQ(fs::path(member).extension(), ".o") << member;
        }
        const std::string second_prefix = work / "prefix2";
        if (middle.make()) {
            expect_success({"make", "install", "CC=gcc", "CXX=g++", "PREFIX=" + second_prefix}, middle.path(), variables);
        } else {
            expect_success({"cmake", "--install", "build", "--prefix", second_prefix}, middle.path(), variables);
        }
        // The user of the static library gets both libraries.
        write_file(work / "user.c", "#include <middle/middle.h>\n"
                                    "int main(void) { double v[2] = {1, 4}, m = 0; return middle_mean(v, 2, &m) == 0 && m == 2.5 ? 0 : 1; }\n");
        std::vector<std::string> command = {"gcc", "user.c", "-o", "user"};
        for (const std::string& word :
             words(expect_success({"pkg-config", "--cflags", "--libs", "middle"}, work.path(),
                                  {{"PKG_CONFIG_PATH", pkg_config_path(prefix) + ":" + pkg_config_path(second_prefix)}})
                       .output)) {
            command.push_back(word);
        }
        expect_success(command, work.path());
        expect_success({"./user"}, work.path(), {{"LD_LIBRARY_PATH", library_path}});

        // Programs, also a fully static one.
        for (const char* linking : {"dynamic", "static"}) {
            Combination program;
            program.linking = linking;
            program.build = build;
            const Generated user(work.path(), std::string("user-") + linking, program, {"--pkg", "base", "--no-tests"});
            write_file(user.path() / "src/main.c",
                       "#include <base/base.h>\nint main(void) { double v = 2, m = 0; return base_mean(&v, 1, &m); }\n");
            user.build({}, variables);
            expect_success({user.binary()}, work.path(), {{"LD_LIBRARY_PATH", library_path}});
        }
    }
}

TEST(Build, MissingPackageIsNamed) {
    const TemporaryDirectory work;
    Combination c;
    c.build = "both";
    const Generated project(work.path(), "demo", c, {"--pkg", "no-such-package"});
    const Result make = run({"make"}, {project.path(), clean_environment()});
    EXPECT_NE(make.status, 0);
    EXPECT_NE(make.errors.find("does not find: no-such-package"), std::string::npos) << make.errors;
    expect_success({"make", "clean"}, project.path());
    expect_success({"make", "uninstall", "PREFIX=" + (work / "prefix").string()}, project.path());
    const Result cmake = run({"cmake", "-S", ".", "-B", "build"}, {project.path(), clean_environment()});
    EXPECT_NE(cmake.status, 0);
    EXPECT_NE(cmake.errors.find("no-such-package"), std::string::npos) << cmake.errors;
}

// Two libraries in one program, found with the CMake package files.
TEST(Build, CMakePackagesOfTwoLibraries) {
    const TemporaryDirectory work;
    for (const char* name : {"First Lib", "second"}) {
        Combination c;
        c.type = "library";
        c.linking = std::string(name) == "second" ? "static" : "both";
        c.build = "cmake";
        const Generated project(work.path(), name, c);
        project.build();
        project.install(work / "prefix");
    }
    write_file(work / "user/main.cpp",
               "#include <first_lib/first_lib.h>\n#include <second/second.h>\n"
               "int main() { double v = 2, m = 0; return first_lib_mean(&v, 1, &m) + second_mean(&v, 1, &m); }\n");
    write_file(work / "user/CMakeLists.txt",
               "cmake_minimum_required(VERSION 3.16...3.28)\nproject(user LANGUAGES CXX)\nfind_package(First-Lib 0.1 REQUIRED)\n"
               "find_package(second REQUIRED)\nadd_executable(user main.cpp)\n"
               "target_link_libraries(user PRIVATE first_lib::first_lib second::second)\n");
    expect_success({"cmake", "-S", ".", "-B", "build", "-DCMAKE_PREFIX_PATH=" + (work / "prefix").string()}, work / "user");
    expect_success({"cmake", "--build", "build"}, work / "user");
    expect_success({"build/user"}, work / "user");
}

TEST(Build, DestDir) {
    const TemporaryDirectory work;
    Combination c;
    c.type = "library";
    c.linking = "both";
    c.build = "both";
    const Generated project(work.path(), "demo", c);
    write_file(project.path() / "include/demo/more/types.h", "");
    expect_success({"make", "-n", "install"}, project.path());  // shows the commands, does nothing
    EXPECT_FALSE(fs::exists(project.path() / "out"));
    expect_success({"make", "install", "PREFIX=/usr", "DESTDIR=" + (work / "stage").string()}, project.path());
    EXPECT_EQ(files_below(work / "stage"),
              (std::vector<std::string>{"usr/include/demo/demo.h", "usr/include/demo/more/types.h", "usr/lib/libdemo.a", "usr/lib/libdemo.so", "usr/lib/libdemo.so.0",
                                        "usr/lib/libdemo.so.0.1.0", "usr/lib/pkgconfig/demo.pc"}));
    EXPECT_EQ(read_file(work / "stage/usr/lib/pkgconfig/demo.pc").rfind("prefix=/usr\n", 0), 0U);
    write_file(work / "stage/usr/include/other.h", "");
    expect_success({"make", "uninstall", "PREFIX=/usr", "DESTDIR=" + (work / "stage").string()}, project.path());
    EXPECT_EQ(files_below(work / "stage"), std::vector<std::string>{"usr/include/other.h"});
    EXPECT_FALSE(fs::exists(work / "stage/usr/include/demo"));
}
