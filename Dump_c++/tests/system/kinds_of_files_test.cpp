// The same source gives the same tables in every kind of file.
#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "json_reader.h"
#include "process.h"
#include "samples.h"
#include "tables.h"

namespace abidump::test {
namespace {

bool has_short_addresses(const Sample& sample) {
    for (const char* end : {"-m32", "-x86", "-x32", "-arm", "-thumb"}) {
        const std::string text = end;
        if (sample.kind.size() >= text.size() && sample.kind.compare(sample.kind.size() - text.size(), text.size(), text) == 0) return true;
    }
    return false;
}

/// Files whose tables cannot be shown or that lack information; they have tests of their own.
bool is_usual(const Sample& sample) {
    static const std::set<std::string> others = {"dump", "debug-only", "no-type-information", "relative-object", "relative-shared", "lto-object",
                                                 "static", "stripped", "object-mips64", "object-s390x"};
    return others.count(sample.kind) == 0;
}

const char* const tables_of_fleet =
    "VTable for Car:\n"
    "    [0] Car::~Car() [complete]\n"
    "    [1] Car::~Car() [deleting]\n"
    "    [2] Car::wheels() const\n"
    "    [3] Vehicle::name() const\n"
    "    [4] Car::tune(double)\n"
    "    [5] Car::open(int, bool)\n"
    "  Part for Radio, 16 bytes behind the start of the object:\n"
    "    [0] non-virtual thunk to Car::~Car() [complete]\n"
    "    [1] non-virtual thunk to Car::~Car() [deleting]\n"
    "    [2] non-virtual thunk to Car::tune(double)\n"
    "VTable for Radio:\n"
    "    [0] Radio::~Radio() [complete]\n"
    "    [1] Radio::~Radio() [deleting]\n"
    "    [2] Radio::tune(double)\n"
    "VTable for Vehicle:\n"
    "    [0] Vehicle::~Vehicle() [complete]\n"
    "    [1] Vehicle::~Vehicle() [deleting]\n"
    "    [2] (pure virtual)\n"
    "    [3] Vehicle::name() const\n";

/// No object of an abstract class is ever destroyed as such, so GCC writes zeros for its destructors.
void allow_zeros_for_vehicle(Tables& tables) {
    std::vector<std::string>& lines = tables["VTable for Vehicle:"];
    ASSERT_EQ(lines.size(), 4u);
    if (lines[0] == "    [0] (null)") lines[0] = "    [0] Vehicle::~Vehicle() [complete]";
    if (lines[1] == "    [1] (null)") lines[1] = "    [1] Vehicle::~Vehicle() [deleting]";
}

TEST(KindsOfFiles, Fleet) {
    int count = 0;
    for (const Sample& sample : samples("fleet")) {
        if (!is_usual(sample)) continue;
        SCOPED_TRACE(sample.path);
        Tables tables = tables_of_file(sample.path);
        allow_zeros_for_vehicle(tables);
        if (has_short_addresses(sample)) replace_in(tables, "Radio, 8 bytes", "Radio, 16 bytes");
        EXPECT_EQ(to_text(tables), tables_of_fleet);
        ++count;
    }
    if (count == 0) GTEST_SKIP() << "there is no compiler for the samples";
    RecordProperty("files", count);
}

/// Tables written by hand from the rules of the ABI, for the most complicated classes.
const char* const difficult_tables =
    "VTable for shapes::Bottom:\n"
    "    [0] shapes::Left::top()\n"
    "    [1] shapes::Left::left()\n"
    "    [2] shapes::Bottom::~Bottom() [complete]\n"
    "    [3] shapes::Bottom::~Bottom() [deleting]\n"
    "    [4] shapes::Bottom::right()\n"
    "    [5] shapes::Bottom::bottom()\n"
    "  Part for shapes::Right, 16 bytes behind the start of the object:\n"
    "    [0] non-virtual thunk to shapes::Bottom::right()\n"
    "    [1] non-virtual thunk to shapes::Bottom::~Bottom() [complete]\n"
    "    [2] non-virtual thunk to shapes::Bottom::~Bottom() [deleting]\n"
    "  Part for shapes::Top, 40 bytes behind the start of the object:\n"
    "    [0] virtual thunk to shapes::Bottom::~Bottom() [complete]\n"
    "    [1] virtual thunk to shapes::Bottom::~Bottom() [deleting]\n"
    "    [2] virtual thunk to shapes::Left::top()\n"
    "VTable for shapes::Child:\n"
    "    [0] shapes::Plain::first()\n"
    "    [1] shapes::Child::second(int) const\n"
    "    [2] shapes::Plain::third() volatile\n"
    "    [3] (pure virtual)\n"
    "VTable for shapes::Clone:\n"
    "    [0] shapes::Offset::offset()\n"
    "    [1] shapes::Clone::clone()\n"
    "    [2] shapes::Clone::~Clone() [complete]\n"
    "    [3] shapes::Clone::~Clone() [deleting]\n"
    "  Part for shapes::Cloneable, 16 bytes behind the start of the object:\n"
    "    [0] covariant return thunk to shapes::Clone::clone()\n"
    "    [1] non-virtual thunk to shapes::Clone::~Clone() [complete]\n"
    "    [2] non-virtual thunk to shapes::Clone::~Clone() [deleting]\n"
    "VTable for shapes::Front:\n"
    "    [0] (pure virtual)\n"
    "    [1] shapes::Front::close()\n"
    "VTable for shapes::Gone:\n"
    "    [0] shapes::Gone::here()\n"
    "    [1] (deleted virtual)\n"
    "    [2] shapes::Gone::there()\n"
    "VTable for shapes::Middle:\n"
    "    [0] shapes::Middle::a()\n"
    "    [1] (pure virtual)\n"
    "    [2] shapes::Middle::c()\n"
    "VTable for shapes::Tagged[abi:v2]:\n"
    "    [0] shapes::Tagged[abi:v2]::~Tagged() [complete]\n"
    "    [1] shapes::Tagged[abi:v2]::~Tagged() [deleting]\n"
    "    [2] shapes::Tagged[abi:v2]::act()\n"
    "VTable for shapes::Twice:\n"
    "    [0] shapes::Middle::a()\n"
    "    [1] shapes::TwiceLeft::b()\n"
    "    [2] shapes::Twice::c()\n"
    "  Part for shapes::TwiceRight, 24 bytes behind the start of the object:\n"
    "    [0] shapes::Middle::a()\n"
    "    [1] shapes::TwiceRight::b()\n"
    "    [2] non-virtual thunk to shapes::Twice::c()\n"
    "    [3] shapes::TwiceRight::only()\n";

/// The offsets of the parts for machines with addresses of four bytes, in the form of the others.
void use_long_addresses(Tables& tables) {
    const std::pair<const char*, const char*> changes[] = {{"Front, 8 ", "Front, 16 "},          {"Right, 8 ", "Right, 16 "},
                                                           {"Top, 20 ", "Top, 40 "},             {"Top, 8 ", "Top, 16 "},
                                                           {"Cloneable, 8 ", "Cloneable, 16 "},  {"Offset, 4 ", "Offset, 8 "},
                                                           {"TwiceRight, 12 ", "TwiceRight, 24 "}};
    for (const auto& [from, to] : changes) replace_in(tables, from, to);
}

TEST(KindsOfFiles, Shapes) {
    const Tables expected = tables_in(difficult_tables);
    Tables first;
    for (const Sample& sample : samples("shapes")) {
        if (!is_usual(sample)) continue;
        SCOPED_TRACE(sample.path);
        Tables tables = tables_of_file(sample.path);
        if (has_short_addresses(sample)) use_long_addresses(tables);
        // The optimizer of Clang gives both destructors one function if they do the same.
        replace_in(tables, "Hidden::~Hidden() [complete]", "Hidden2::~Hidden2() [complete]");
        Tables chosen;
        for (const auto& entry : expected) chosen[entry.first] = tables[entry.first];
        EXPECT_EQ(to_text(chosen), to_text(expected));
        if (first.empty()) first = tables;
        EXPECT_EQ(to_text(tables), to_text(first));
        const auto large = tables.find("VTable for shapes::Large:");
        ASSERT_NE(large, tables.end());
        ASSERT_EQ(large->second.size(), 144u);
        EXPECT_EQ(large->second[137], "    [137] shapes::Large::b81()");
    }
    if (first.empty()) GTEST_SKIP() << "there is no compiler for the samples";
}

/// Classes that share their table with a virtual base class. Written by hand from the rules of the ABI: the functions of that
/// class come first, and if the object has it at another place, their slots are zero.
const char* const tables_with_virtual_bases =
    "VTable for virtuals::Concrete:\n"
    "    [0] virtuals::Plain::plain()\n"
    "    [1] virtuals::Concrete::~Concrete() [complete]\n"
    "    [2] virtuals::Concrete::~Concrete() [deleting]\n"
    "    [3] virtuals::Concrete::open()\n"
    "  Part for virtuals::Abstract, 16 bytes behind the start of the object:\n"
    "    [0] virtuals::Small::one()\n"
    "    [1] virtuals::Small::two()\n"
    "    [2] virtual thunk to virtuals::Concrete::~Concrete() [complete]\n"
    "    [3] virtual thunk to virtuals::Concrete::~Concrete() [deleting]\n"
    "    [4] virtual thunk to virtuals::Concrete::open()\n"
    "VTable for virtuals::CopiesMore:\n"
    "    [0] virtuals::Plain::plain()\n"
    "    [1] virtuals::CopiesMore::copy()\n"
    "    [2] virtuals::CopiesMore::last()\n"
    "  Part for virtuals::Copies, 16 bytes behind the start of the object:\n"
    "    [0] virtuals::Small::one()\n"
    "    [1] virtuals::Small::two()\n"
    "    [2] covariant return thunk to virtuals::CopiesMore::copy()\n"
    "VTable for virtuals::Loses:\n"
    "    [0] virtuals::Loses::one()\n"
    "    [1] virtuals::Shares::two()\n"
    "    [2] virtuals::Shares::three()\n"
    "  Part for virtuals::Other, 8 bytes behind the start of the object:\n"
    "    [0] (null)\n"
    "    [1] (null)\n"
    "    [2] virtuals::Other::six()\n"
    "VTable for virtuals::LosesMore:\n"
    "    [0] virtuals::Plain::plain()\n"
    "    [1] virtuals::LosesMore::two()\n"
    "  Part for virtuals::Other, 16 bytes behind the start of the object:\n"
    "    [0] (null)\n"
    "    [1] (null)\n"
    "    [2] virtuals::Other::six()\n"
    "  Part for virtuals::SharesTwice, 24 bytes behind the start of the object:\n"
    "    [0] virtuals::SharesTwice::one()\n"
    "    [1] virtual thunk to virtuals::LosesMore::two()\n"
    "    [2] virtuals::Shares::three()\n"
    "    [3] virtuals::SharesTwice::four()\n"
    "VTable for virtuals::Second:\n"
    "    [0] virtuals::Plain::plain()\n"
    "    [1] virtuals::Second::five()\n"
    "  Part for virtuals::Shares, 16 bytes behind the start of the object:\n"
    "    [0] virtuals::Small::one()\n"
    "    [1] virtuals::Shares::two()\n"
    "    [2] virtuals::Shares::three()\n"
    "VTable for virtuals::SharesTwice:\n"
    "    [0] virtuals::SharesTwice::one()\n"
    "    [1] virtuals::Shares::two()\n"
    "    [2] virtuals::Shares::three()\n"
    "    [3] virtuals::SharesTwice::four()\n";

TEST(KindsOfFiles, Virtuals) {
    const Tables expected = tables_in(tables_with_virtual_bases);
    int count = 0;
    for (const Sample& sample : samples("virtuals")) {
        if (!is_usual(sample)) continue;
        SCOPED_TRACE(sample.path);
        const RunResult result = run_program({sample.path, "vtables"});
        EXPECT_EQ(result.out.find("Remark:"), std::string::npos) << result.out;
        Tables tables = tables_of_file(sample.path), chosen;
        if (has_short_addresses(sample)) {
            replace_in(tables, ", 8 bytes", ", 16 bytes");
            replace_in(tables, ", 12 bytes", ", 24 bytes");
            replace_in(tables, ", 4 bytes", ", 8 bytes");
        }
        for (const auto& entry : expected) chosen[entry.first] = tables[entry.first];
        EXPECT_EQ(to_text(chosen), to_text(expected));
        ++count;
    }
    if (count == 0) GTEST_SKIP() << "there is no compiler for the samples";
}

class PerCompiler : public testing::TestWithParam<const char*> {};
INSTANTIATE_TEST_SUITE_P(Compilers, PerCompiler, testing::Values("gcc", "clang"), [](const auto& info) { return std::string(info.param); });

TEST_P(PerCompiler, StrippedLibraryShowsWhatItExports) {
    GET_SAMPLE(stripped, "shapes", GetParam(), "stripped");
    GET_SAMPLE(library, "shapes", GetParam(), "shared");
    Tables expected = tables_of_file(library);
    EXPECT_EQ(expected.erase("VTable for shapes::(anonymous namespace)::Hidden:") + expected.erase("VTable for shapes::(anonymous namespace)::Hidden2:") +
                  expected.erase("VTable for shapes::make_hidden(int)::Local:"),
              3u);
    EXPECT_EQ(to_text(tables_of_file(stripped)), to_text(expected));
    const RunResult result = run_program({stripped, "vtables"});
    EXPECT_NE(result.err.find("the file has no full symbol table; classes that it does not export cannot be found"), std::string::npos) << result.err;
    const RunResult symbols = run_program({stripped, "symbols", "Bottom::bottom"});
    EXPECT_EQ(symbols.status, 0);
    EXPECT_NE(symbols.out.find("    shapes::Bottom::bottom()\n"), std::string::npos);
    EXPECT_NE(symbols.err.find("no full symbol table"), std::string::npos) << symbols.err;
}

TEST_P(PerCompiler, WithoutTypeInformationTheRowsAreTheSame) {
    GET_SAMPLE(plain, "shapes", GetParam(), "no-type-information");
    GET_SAMPLE(library, "shapes", GetParam(), "shared");
    Tables expected = tables_of_file(library);
    for (auto& [heading, lines] : expected) {
        for (std::string& line : lines) {  // "Part for NAME, 16 bytes" -> "Part 16 bytes"
            if (line.rfind("  Part for ", 0) == 0) line = "  Part" + line.substr(line.find(',') + 1);
        }
    }
    EXPECT_EQ(to_text(tables_of_file(plain)), to_text(expected));
    const RunResult classes = run_program({plain, "classes"});
    EXPECT_EQ(classes.status, 1);
    EXPECT_EQ(classes.out, "");
    EXPECT_NE(classes.err.find("without RTTI"), std::string::npos) << classes.err;
}

TEST_P(PerCompiler, ClassDerivedFromOneInAnotherLibrary) {
    for (const char* kind : {"object", "shared", "pie", "fixed"}) {
        GET_SAMPLE(path, "plugin", GetParam(), kind);
        SCOPED_TRACE(path);
        const Tables tables = tables_of_file(path);
        ASSERT_EQ(tables.count("VTable for Player:") + tables.count("VTable for Mixer:"), 2u);
        const std::vector<std::string>& player = tables.at("VTable for Player:");
        ASSERT_EQ(player.size(), 5u);
        const bool is_shortened = player[0] == "    [0] Plugin::~Plugin() [complete] (other library)";  // by the optimizer of Clang
        EXPECT_TRUE(is_shortened || player[0] == "    [0] Player::~Player() [complete]") << player[0];
        EXPECT_EQ(player[1], "    [1] Player::~Player() [deleting]");
        EXPECT_EQ(player[2], "    [2] Player::start()");
        EXPECT_EQ(player[3], "    [3] Plugin::stop() const (other library)");
        EXPECT_EQ(player[4], "    [4] Player::play(char const*)");
        const std::vector<std::string>& mixer = tables.at("VTable for Mixer:");
        ASSERT_EQ(mixer.size(), 10u);
        EXPECT_EQ(mixer[0], "    [0] Mixer::share()");
        EXPECT_EQ(mixer[1], "    [1] Shared::stop() const (other library)");
        EXPECT_EQ(mixer[4], "    [4] Mixer::mix(double)");
        EXPECT_EQ(mixer[5], "  Part 8 bytes behind the start of the object:") << "only the other library knows the base classes of Shared";
        EXPECT_EQ(mixer[8], "    [2] Plugin::start() (other library)");
        EXPECT_EQ(mixer[9], "    [3] virtual thunk to Shared::stop() const (other library)");

        const RunResult classes = run_program({path, "classes", "Player|Mixer"});
        EXPECT_EQ(classes.status, 0) << classes.err;
        EXPECT_NE(classes.out.find("Player : Plugin (offset 0, other library)\n"), std::string::npos) << classes.out;
        EXPECT_NE(classes.out.find("Mixer : Shared (offset 0, other library)\n"), std::string::npos) << classes.out;
    }
}

TEST_P(PerCompiler, TablesOfOtherLibrariesAreCounted) {
    GET_SAMPLE(path, "plugin", GetParam(), "pie");
    const RunResult counted = run_program({path, "vtables", "--ids"}), listed = run_program({path, "vtables", "--ids", "--undefined"});
    EXPECT_EQ(counted.out.find("VTable for Shared"), std::string::npos) << counted.out;
    EXPECT_NE(counted.err.find("--undefined shows the names"), std::string::npos) << counted.err;
    EXPECT_EQ(listed.out.rfind(counted.out, 0), 0u) << "the lines stand at the end";
    EXPECT_NE(listed.out.find("VTable for Shared: (other library)\n"), std::string::npos) << listed.out;
    EXPECT_NE(listed.out.find("VTable for __cxxabiv1::__si_class_type_info: (other library)\n"), std::string::npos) << listed.out;
}

TEST_P(PerCompiler, DebugFileHasNamesButNoTables) {
    GET_SAMPLE(path, "fleet", GetParam(), "debug-only");
    EXPECT_EQ(run_program({path, "symbols", "Car::open"}).status, 0);
    for (const char* command : {"vtables", "classes"}) {
        const RunResult result = run_program({path, command});
        EXPECT_EQ(result.status, 1);
        EXPECT_EQ(result.out, "");
        EXPECT_NE(result.err.find("debug information only"), std::string::npos) << result.err;
    }
}

TEST_P(PerCompiler, Classes) {
    for (const char* kind : {"object", "shared", "shared-packed", "pie", "fixed", "stripped"}) {
        GET_SAMPLE(path, "fleet", GetParam(), kind);
        const RunResult result = run_program({path, "classes", "^(Car|Vehicle|Radio)$"});
        EXPECT_EQ(result.status, 0) << path;
        std::vector<std::string> lines = split_lines(result.out);
        std::sort(lines.begin(), lines.end());
        EXPECT_EQ(lines, (std::vector<std::string>{"Car : Vehicle (offset 0), Radio (offset 16)", "Radio", "Vehicle"})) << path;
    }
    GET_SAMPLE(shapes, "shapes", GetParam(), "shared");
    EXPECT_EQ(run_program({shapes, "classes", "::(Bottom|Hides|Left)$", "--tree"}).status, 0);
    EXPECT_EQ(run_program({shapes, "classes", "::Bottom$", "--tree"}).out,
              "shapes::Bottom\n"
              "    shapes::Left (offset 0)\n"
              "        virtual shapes::Top (offset 40)\n"
              "    shapes::Right (offset 16)\n"
              "        virtual shapes::Top (offset 40)\n");
    EXPECT_EQ(run_program({shapes, "classes", "::(Hides|Left)$"}).out.find("virtual shapes::Top (offset 16)") != std::string::npos, true);
    EXPECT_NE(run_program({shapes, "classes", "::Hides$"}).out.find("shapes::Hides : shapes::Plain (offset 0, not public), shapes::Offset (offset 8, not public)\n"),
              std::string::npos);
}

TEST_P(PerCompiler, Letters) {
    GET_SAMPLE(path, "letters", GetParam(), "object");
    for (char c = 'a'; c <= 'z'; ++c) {
        const std::string name(1, c);
        const RunResult result = run_program({path, "symbols", "^" + name + "$"});
        EXPECT_EQ(result.status, 0) << name;
        EXPECT_EQ(result.out.substr(22), name + "\n");
    }
    EXPECT_EQ(run_program({path, "symbols", "^real"}).out.substr(22), "real(char)\n");
    EXPECT_EQ(run_program({path, "vtables"}).status, 1);
}

TEST_P(PerCompiler, NamesWithConstraints) {
    GET_SAMPLE(path, "modern", GetParam(), "object");
    // Depending on the version of the C++ runtime these names are readable or stay as they are.
    const RunResult symbols = run_program({path, "symbols"}), tables = run_program({path, "vtables", "--ids"});
    EXPECT_EQ(symbols.status, 0) << symbols.err;
    EXPECT_NE(symbols.out.find("constrained"), std::string::npos) << symbols.out;
    EXPECT_EQ(tables.status, 0) << tables.err;
    EXPECT_NE(tables.out.find("    [0] "), std::string::npos) << tables.out;
    const bool has_unknown_names = symbols.out.find("    _Z") != std::string::npos;
    EXPECT_EQ(symbols.err.find("not known to the C++ runtime") != std::string::npos, has_unknown_names) << symbols.err;
}

TEST(KindsOfFiles, MoreSectionsThanSixteenBitsCount) {
    GET_SAMPLE(path, "many", "gcc", "object");
    EXPECT_EQ(to_text(tables_of_file(path)), "VTable for Last:\n    [0] Last::run()\n");
    const RunResult last = run_program({path, "symbols", "Last::run", "--details"});
    EXPECT_NE(last.out.find(".text.last"), std::string::npos) << last.out;
    EXPECT_NE(run_program({path, "symbols", "^void f<65999>", "--details"}).out.find(".text.f65999"), std::string::npos);
    EXPECT_EQ(split_lines(run_program({path, "symbols", "^void f<"}).out).size(), 66000u);
}

TEST(KindsOfFiles, ProgramWithTheRuntimeInside) {
    GET_SAMPLE(path, "fleet", "gcc", "static");
    const RunResult result = run_program({path, "vtables", "--ids", "^(Car|std::type_info)$"});
    EXPECT_EQ(result.status, 0) << result.err;
    const Tables tables = tables_in(result.out), expected = tables_in(tables_of_fleet);
    EXPECT_EQ(tables.at("VTable for Car:"), expected.at("VTable for Car:"));
    const std::vector<std::string>& runtime = tables.at("VTable for std::type_info:");
    ASSERT_GE(runtime.size(), 4u);
    EXPECT_EQ(runtime[0], "    [0] std::type_info::~type_info() [complete]");
    EXPECT_EQ(runtime[1], "    [1] std::type_info::~type_info() [deleting]");
    EXPECT_EQ(runtime[2], "    [2] std::type_info::__is_pointer_p() const");
}

TEST(KindsOfFiles, ObjectFileForLinkTimeOptimization) {
    GET_SAMPLE(path, "fleet", "gcc", "lto-object");
    for (const char* command : {"vtables", "classes"}) {
        const RunResult result = run_program({path, command});
        EXPECT_EQ(result.status, 1);
        EXPECT_NE(result.err.find("-flto"), std::string::npos) << result.err;
    }
}

TEST(KindsOfFiles, FunctionsFoldedByTheOptimizer) {
    GET_SAMPLE(library, "folded", "gcc", "shared");
    EXPECT_EQ(run_program({library, "vtables", "--ids"}).out, "VTable for Folded:\n    [0] Folded::first(int)\n    [1] Folded::second(int)\n")
        << "the loader looks for these functions by name, so the names are known";
    GET_SAMPLE(path, "folded", "gcc", "symbolic");
    const RunResult plain = run_program({path, "vtables", "--ids"});
    EXPECT_EQ(plain.out, "VTable for Folded:\n    [0] Folded::first(int)\n    [1] Folded::first(int)\n");
    EXPECT_NE(plain.err.find("2 rows show one of several functions with the same address"), std::string::npos) << plain.err;
    const RunResult result = run_program({path, "vtables", "--ids", "--aliases"});
    EXPECT_NE(result.out.find("[1] Folded::first(int)  (same address: _ZN6Folded6secondEi = Folded::second(int))"), std::string::npos) << result.out;
    for (const RunResult& comparison : {run_program({library, "diff", path}), run_program({path, "diff", library})}) {
        EXPECT_EQ(comparison.out, "") << "each slot may still hold the same function";
        EXPECT_EQ(comparison.status, 0);
    }
}

TEST(KindsOfFiles, TablesOfDistancesAreRefused) {
    for (const char* kind : {"relative-object", "relative-shared"}) {
        GET_SAMPLE(path, "fleet", "clang", kind);
        const RunResult result = run_program({path, "vtables"});
        EXPECT_EQ(result.status, 3) << result.err;
        EXPECT_EQ(result.out, "") << "wrong rows would be worse than none";
        EXPECT_NE(result.err.find("relative"), std::string::npos) << result.err;
    }
}

TEST(KindsOfFiles, UnknownMachinesHaveSymbolsButNoTables) {
    for (const auto& [kind, name] : {std::pair<const char*, const char*>{"object-mips64", "MIPS"}, {"object-s390x", "S/390"}}) {
        GET_SAMPLE(path, "fleet", "clang", kind);
        const RunResult symbols = run_program({path, "symbols", "Car::open"});
        EXPECT_EQ(symbols.status, 0) << symbols.err;
        EXPECT_NE(symbols.out.find("    Car::open(int, bool)\n"), std::string::npos) << symbols.out;
        const RunResult tables = run_program({path, "vtables"});
        EXPECT_EQ(tables.status, 3);
        EXPECT_EQ(tables.out, "");
        EXPECT_NE(tables.err.find(name), std::string::npos) << tables.err;
    }
}

TEST(KindsOfFiles, StaticLibrary) {
    GET_SAMPLE(path, "library", "gcc", "archive");
    const RunResult result = run_program({path, "vtables", "--ids", "^Car$|::Gone$"});
    EXPECT_EQ(result.status, 0) << result.err;
    const std::size_t fleet = result.out.find(path + "(fleet.gcc.object):\n"), car = result.out.find("VTable for Car:"),
                      shapes = result.out.find(path + "(shapes.gcc.object):\n"), gone = result.out.find("VTable for shapes::Gone:");
    EXPECT_TRUE(fleet < car && car < shapes && shapes < gone && gone != std::string::npos) << result.out;
    EXPECT_EQ(result.out.find("letters"), std::string::npos) << "a member without a result has no heading";
    EXPECT_EQ(result.err.find("letters"), std::string::npos) << result.err;

    const RunResult nothing = run_program({path, "vtables", "Bicycle"});
    EXPECT_EQ(nothing.status, 1);
    EXPECT_NE(nothing.err.find("matches the filter"), std::string::npos) << nothing.err;

    const RunResult json = run_program({path, "vtables", "--json", "^Car$"});
    const Json document = Json::parse(json.out);
    ASSERT_EQ(document["files"].items.size(), 3u);
    EXPECT_EQ(document["files"][1]["file"].text, path + "(fleet.gcc.object)");
    EXPECT_EQ(document["files"][1]["vtables"][0]["class"].text, "Car");
}

TEST(KindsOfFiles, ThinArchive) {
    GET_SAMPLE(path, "library", "gcc", "thin-archive");
    const RunResult result = run_program({path, "symbols"});
    EXPECT_EQ(result.status, 3);
    EXPECT_NE(result.err.find("thin archive"), std::string::npos) << result.err;
}

TEST_P(PerCompiler, TwoVersionsOfALibrary) {
    GET_SAMPLE(before, "version_old", GetParam(), "shared");
    GET_SAMPLE(after, "version_new", GetParam(), "shared");
    const RunResult result = run_program({before, "diff", after});
    EXPECT_EQ(result.status, 1) << result.err;
    for (const char* line : {
             "breaking: net::Socket: has other base classes: net::Logger (offset 0), net::Stream (offset 8); before: net::Stream (offset 0), net::Logger (offset 8)\n",
             "breaking: net::Stream: net::Stream::close() moved from slot 3 to slot 4\n",
             "breaking: net::Stream: net::Stream::flush() is gone; it was in slot 4\n",
             "breaking: net::Stream::flush(): is not exported any more\n",
             "breaking: net::connect(char const*): is not exported any more\n",
             "breaking: net::limits: has 24 bytes instead of 16\n",
             "information: net::Stream: new virtual function in slot 3: net::Stream::open(char const*)\n",
             "information: net::Task: new virtual function in slot 2: net::Task::pause(); classes derived from net::Task in other programs must be compiled again\n",
             "information: net::connect(char const*, int): is new\n",
         }) {
        EXPECT_NE(result.out.find(line), std::string::npos) << line << "\n" << result.out;
    }
    EXPECT_EQ(result.out.find("net::disconnect"), std::string::npos);
    const RunResult breaking = run_program({before, "diff", after, "--breaking"});
    EXPECT_EQ(breaking.status, 1);
    EXPECT_EQ(breaking.out.find("information"), std::string::npos);
    EXPECT_NE(breaking.out, "");
    const RunResult only_information = run_program({before, "diff", after, "pause", "--breaking"});
    EXPECT_EQ(only_information.status, 0) << only_information.out;
    const RunResult same = run_program({before, "diff", before});
    EXPECT_EQ(same.status, 0);
    EXPECT_EQ(same.out, "");
    EXPECT_NE(same.err.find("no difference"), std::string::npos);
}

TEST(KindsOfFiles, CompilersAgreeAboutALibrary) {
    GET_SAMPLE(one, "fleet", "gcc", "shared");
    GET_SAMPLE(other, "fleet", "clang", "shared");
    const RunResult result = run_program({one, "diff", other, "--breaking"});
    EXPECT_EQ(result.status, 0) << result.out;
}

TEST(KindsOfFiles, LibrariesForDifferentMachinesAreNotCompared) {
    GET_SAMPLE(one, "fleet", "clang", "shared-aarch64");
    GET_SAMPLE(other, "fleet", "clang", "shared-arm");
    const RunResult result = run_program({one, "diff", other});
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.out, "");
    EXPECT_NE(result.err.find("AArch64, 64 bit"), std::string::npos) << result.err;
}

}  // namespace
}  // namespace abidump::test
