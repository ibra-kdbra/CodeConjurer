// The same program in every form that compilers and linkers can give it.
#include "support/traced.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

using namespace testing_support;

namespace {

const char* const source = R"(
extern "C" int puts(const char*);
// Without knowledge of the arguments no compiler can put them into the function, even if it sees the whole program.
#ifdef __clang__
#define KEEP __attribute__((noinline))
#else
#define KEEP __attribute__((noipa))
#endif
#define HIDDEN(x) ({ auto copy = x; asm volatile("" : : "r"(&copy) : "memory"); copy; })
struct Pair { long a; double b; };
struct Big { int values[6]; };
enum class Kind { food = 1, tool = 2 };
volatile int sink;
KEEP int numbers(int a, unsigned char b, long long c, float d, double e, bool f) { sink = a + b + c + d + e + f; return a - 1; }
KEEP Pair pairs(Pair p, const Pair& q, Kind kind) { sink = p.a + q.a + q.b + int(kind); return {q.a, p.b}; }
KEEP Big big(Big in, const char* text) { sink = text[0]; for (int v : in.values) sink = v; in.values[0]++; return in; }
KEEP long double stack(int a, int b, int c, int d, int e, int f, int g, long double h, short i) {
    sink = a + b + c + d + e + f + g + i;
    return h * 2;
}
namespace space { struct Thing { int id; KEEP int method(int n) const { sink = n; return id + n; } }; }
int main() {
    sink = numbers(HIDDEN(-5), HIDDEN(200), HIDDEN(1ll << 40), HIDDEN(0.5f), HIDDEN(1e100), HIDDEN(true));
    Pair a{-7, 2.5}, b{8, -0.25};
    Pair c = pairs(HIDDEN(a), HIDDEN(b), HIDDEN(Kind::tool));
    sink = c.a + int(c.b);
    Big large{{1, 2, 3, 4, 5, 6}};
    sink = big(HIDDEN(large), HIDDEN("tab\t")).values[0];
    sink = int(stack(HIDDEN(1), HIDDEN(2), HIDDEN(3), HIDDEN(4), HIDDEN(5), HIDDEN(6), HIDDEN(7), HIDDEN(0.75L), HIDDEN(-8)));
    space::Thing thing{40};
    sink = thing.method(HIDDEN(2));
    puts("done");
    return 3;
}
)";

const char* const expected = R"(main()   source.cpp:22
  numbers(int a = -5, unsigned char b = 200, long long c = 1099511627776, float d = 0.5, double e = 1e+100, bool f = true)   source.cpp:14
  = -6
  pairs(Pair p = {a = -7, b = 2.5}, const Pair& q = {a = 8, b = -0.25}, Kind kind = Kind::tool)   source.cpp:15
  = {a = 8, b = 2.5}
  big(Big in = {values = [1, 2, 3, 4, 5, 6]}, const char* text = "tab\t")   source.cpp:16
  = {values = [2, 2, 3, 4, 5, 6]}
  stack(int a = 1, int b = 2, int c = 3, int d = 4, int e = 5, int f = 6, int g = 7, long double h = 0.75, short i = -8)   source.cpp:17
  = 1.5
  space::Thing::method(const space::Thing* this = ADDR -> {id = 40}, int n = 2)   source.cpp:21
  = 42
= 3
)";

struct Build {
    std::string name;
    std::vector<std::string> flags;
    bool isOptional = false;  // depends on installed linkers and libraries
};

void PrintTo(const Build& build, std::ostream* out) { *out << build.name; }

std::vector<Build> builds() {
    std::vector<Build> all;
    for (const char* version : {"4", "5"})
        for (const char* level : {"O0", "Og", "O2"})
            for (const char* form : {"pie", "no-pie", "static"})
                all.push_back({std::string("Dwarf") + version + level + (form == std::string("no-pie") ? "nopie" : form),
                               {std::string("-gdwarf-") + version, std::string("-") + level, std::string("-") + form}});
    all.push_back({"Split4", {"-g", "-gdwarf-4", "-gsplit-dwarf", "-O2"}});
    all.push_back({"Split5", {"-g", "-gdwarf-5", "-gsplit-dwarf", "-O2"}});
    all.push_back({"Split5O0", {"-g", "-gdwarf-5", "-gsplit-dwarf", "-O0"}});
    all.push_back({"CompressedZlib", {"-g", "-O1", "-gz=zlib"}});
    all.push_back({"CompressedZstd", {"-g", "-O1", "-gz=zstd"}, true});
    all.push_back({"LinkTime", {"-g", "-O2", "-flto"}, true});
    all.push_back({"LinkTime4", {"-g", "-gdwarf-4", "-O2", "-flto"}, true});
    all.push_back({"Lld", {"-g", "-O2", "-fuse-ld=lld"}, true});
    all.push_back({"LldFolding", {"-g", "-O2", "-fuse-ld=lld", "-ffunction-sections", "-Wl,--icf=all"}, true});
    all.push_back({"Gold", {"-g", "-O2", "-fuse-ld=gold"}, true});
    all.push_back({"Sections", {"-g", "-O2", "-ffunction-sections", "-Wl,--gc-sections"}});
    all.push_back({"O3", {"-g", "-O3"}});
    all.push_back({"Os", {"-g", "-Os"}});
    all.push_back({"NoFramePointer", {"-g", "-O0", "-fomit-frame-pointer"}});
    all.push_back({"NoUnwindTables", {"-g", "-O0", "-fno-asynchronous-unwind-tables", "-fno-exceptions"}});
    all.push_back({"Protected", {"-g", "-O2", "-fcf-protection=full", "-fstack-protector-all"}});
    all.push_back({"TypeUnits4", {"-g", "-gdwarf-4", "-O2", "-fdebug-types-section"}});
    all.push_back({"TypeUnits5", {"-g", "-gdwarf-5", "-O2", "-fdebug-types-section"}});
    return all;
}

using Parameter = std::tuple<std::size_t, Build>;

class Builds : public ::testing::TestWithParam<Parameter> {
protected:
    void SetUp() override { REQUIRE_TRACING(); }
};

INSTANTIATE_TEST_SUITE_P(All, Builds,
                         ::testing::Combine(::testing::Range(std::size_t{0}, compilers().size()),
                                            ::testing::ValuesIn(builds())),
                         [](const ::testing::TestParamInfo<Parameter>& info) {
                             return compilers().at(std::get<0>(info.param)).name + std::get<1>(info.param).name;
                         });

TEST_P(Builds, GiveTheSameReport) {
    const Compiler& compiler = compilers().at(std::get<0>(GetParam()));
    const Build& build = std::get<1>(GetParam());
    Workspace workspace;
    workspace.write("source.cpp", source);
    const auto compiled = compile(workspace, "source.cpp", "program", build.flags, compiler);
    if (!compiled && build.isOptional) GTEST_SKIP() << "not available: " << compiled.message();
    ASSERT_TRUE(compiled);
    const RunResult result = calltrace(workspace, {"-r", "./program"});
    expectClean(result);
    EXPECT_EQ(result.status, 3);
    EXPECT_EQ(result.out, "done\n");
    EXPECT_EQ(withoutAddresses(result.err), expected);
}

class SeparateFiles : public ::testing::Test {
protected:
    void SetUp() override {
        REQUIRE_TRACING();
        workspace.write("source.cpp", source);
        ASSERT_TRUE(compile(workspace, "source.cpp", "program", {"-g", "-O1", "-Wl,--build-id=sha1"}));
        if (command({"objcopy", "--version"}).status != 0) GTEST_SKIP() << "objcopy is not installed";
        ASSERT_EQ(command({"objcopy", "--only-keep-debug", "program", "program.debug"}).status, 0);
        ASSERT_EQ(command({"objcopy", "--strip-all", "program"}).status, 0);
    }
    RunResult command(const std::vector<std::string>& words) {
        RunSettings settings;
        settings.directory = workspace.path();
        return run(words, settings);
    }
    void expectReport(const std::vector<std::string>& options = {}) {
        std::vector<std::string> words{"-r"};
        words.insert(words.end(), options.begin(), options.end());
        words.push_back("./program");
        const RunResult result = calltrace(workspace, words);
        expectClean(result);
        EXPECT_EQ(result.status, 3);
        EXPECT_EQ(withoutAddresses(result.err), expected);
    }

    Workspace workspace;
};

TEST_F(SeparateFiles, FoundByLink) {
    ASSERT_EQ(command({"objcopy", "--add-gnu-debuglink=program.debug", "program"}).status, 0);
    expectReport();
    workspace.write(".debug/program.debug", workspace.read("program.debug"));
    std::filesystem::remove(workspace.path("program.debug"));
    expectReport();
    // One with the same name that belongs to another program must not be used.
    workspace.write(".debug/program.debug", workspace.read("program"));
    const RunResult result = calltrace(workspace, {"./program"});
    EXPECT_EQ(result.status, 125);
    EXPECT_NE(result.err.find("no debug information"), std::string::npos) << result.err;
}

TEST_F(SeparateFiles, FoundByBuildNumber) {
    const RunResult notes = command({"readelf", "--notes", "program"});
    const std::string mark = "Build ID: ";
    const std::size_t at = notes.out.find(mark);
    ASSERT_NE(at, std::string::npos);
    const std::string id = notes.out.substr(at + mark.size(), 40);
    workspace.write("store/.build-id/" + id.substr(0, 2) + "/" + id.substr(2) + ".debug", workspace.read("program.debug"));
    std::filesystem::remove(workspace.path("program.debug"));
    expectReport({"--debug-directory", "store"});
    EXPECT_EQ(calltrace(workspace, {"./program"}).status, 125);
}

TEST_F(SeparateFiles, MissingPartsAreNamed) {
    ASSERT_TRUE(compile(workspace, "source.cpp", "split", {"-g", "-gsplit-dwarf", "-O1"}));
    for (const auto& entry : std::filesystem::directory_iterator(workspace.path()))
        if (entry.path().extension() == ".dwo") std::filesystem::remove(entry.path());
    const RunResult result = calltrace(workspace, {"--list", "./split"});
    EXPECT_EQ(result.status, 125);
    EXPECT_NE(result.err.find(".dwo"), std::string::npos) << result.err;
}

TEST(MergedFunctions, AreNamedTogether) {
    REQUIRE_TRACING();
    Workspace workspace;
    workspace.write("same.cpp", R"(
__attribute__((noinline)) int first(int a) { return a * 7 + 1; }
__attribute__((noinline)) int second(int b) { return b * 7 + 1; }
int main(int argc, char**) { return first(argc) + second(argc + 1); }
)");
    const auto compiled = compile(workspace, "same.cpp", "program",
                                  {"-g", "-O2", "-fno-ipa-icf", "-ffunction-sections", "-fuse-ld=gold", "-Wl,--icf=all"});
    if (!compiled) GTEST_SKIP() << "this linker cannot merge functions: " << compiled.message();
    const RunResult result = calltrace(workspace, {"-r", "-f", "first", "-f", "second", "./program"});
    EXPECT_EQ(result.status, 23);
    EXPECT_EQ(result.err, "first | second(int a = 1)   same.cpp:2\n= 8\n"
                          "first | second(int a = 2)   same.cpp:2\n= 15\n");
    const RunResult json = calltrace(workspace, {"--json", "-f", "first", "-f", "second", "./program"});
    EXPECT_NE(json.err.find(R"("function":"first","file":"same.cpp","line":2,"also":["second"],)"), std::string::npos)
        << json.err;
}

TEST(OldFunctions, WithoutPrototype) {
    REQUIRE_TRACING();
    for (const Compiler& compiler : compilers()) {
        Workspace workspace;
        workspace.write("old.c", R"(
int old(a, b, c) int a; float b; char c; { return a + b + c; }
int main(void) { return old(1, 2.5f, 'x') == 0; }
)");
        ASSERT_TRUE(compile(workspace, "old.c", "program", {"-g", "-O0", "-std=gnu89", "-w"}, compiler));
        const RunResult result = calltrace(workspace, {"-f", "old", "./program"});
        EXPECT_EQ(result.err, "old(int a = 1, float b = 2.5, char c = 120 'x')   old.c:2\n") << compiler.name;
    }
}

TEST(LanguageC, TypesAndNames) {
    REQUIRE_TRACING();
    for (const Compiler& compiler : compilers()) {
        Workspace workspace;
        workspace.write("plain.c", R"(#include <complex.h>
#include <stdint.h>
struct node { int value; struct node *next; };
typedef struct { unsigned char bytes[4]; } color;
union either { int whole; float part; };
enum mode { off, on };
static int count(const struct node *list, color c, union either e, enum mode m, uint8_t raw) { return list->value; }
static void numbers(double complex z, float complex w, _Bool flag, int n, int values[n], double matrix[][2]) {}
int main(void) {
  struct node second = {2, 0}, first = {1, &second};
  union either e = {5};
  int values[2] = {7, 8};
  double matrix[1][2] = {{1, 2}};
  numbers(1.5 - 2 * I, 3, 1, 2, values, matrix);
  return count(&first, (color){{1, 2, 3, 65}}, e, on, 65);
}
)");
        ASSERT_TRUE(compile(workspace, "plain.c", "program", {"-g", "-O0"}, compiler));
        const RunResult result = calltrace(workspace, {"./program"});
        EXPECT_EQ(result.status, 1);
        EXPECT_EQ(withoutAddresses(result.err), R"(main()   plain.c:9
  numbers(double complex z = 1.5-2i, float complex w = 3+0i, _Bool flag = true, int n = 2, int* values = ADDR -> 7, double (*matrix)[2] = ADDR -> [1, 2])   plain.c:8
  count(const struct node* list = ADDR -> {value = 1, next = ADDR -> ...}, color c = {bytes = [1, 2, 3, 65 'A']}, union either e = {whole = 5 | part = 7e-45}, enum mode m = on, uint8_t raw = 65 'A')   plain.c:7
)") << compiler.name;
    }
}

}  // namespace
