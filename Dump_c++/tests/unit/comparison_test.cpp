#include "comparison.h"

#include <gtest/gtest.h>

#include <sstream>

#include "class_file.h"
#include "json_reader.h"

namespace abidump {
namespace {

using test::ElfBuilder;
using Surface = LibrarySurface;

/// Lines like `! Car: text` for breaking differences and `- Car: text` for others.
std::string text_of(const Surface& before, const Surface& after) {
    std::string text;
    for (const Difference& difference : compare(before, after)) {
        text += (difference.breaking ? "! " : "- ") + difference.subject + ": " + difference.text + "\n";
    }
    return text;
}

/// `A::f() pure g(int)`: slots by their readable names; `pure`, `?` (no symbol) and `~C` (both destructors) are special.
std::vector<Surface::Slot> slots(const std::vector<std::string>& names) {
    std::vector<Surface::Slot> result;
    for (const std::string& name : names) {
        if (name == "pure") {
            result.push_back({"(pure virtual)", "", true});
        } else if (name == "?") {
            result.push_back({"a function without a symbol", "", false});
        } else {
            result.push_back({name, name.substr(name.rfind(':') == std::string::npos ? 0 : name.rfind(':') + 1), false});
        }
    }
    return result;
}

Surface table(const std::vector<Surface::Part>& parts, bool exported = true) {
    Surface surface;
    surface.tables["3Car"] = {"Car", exported, parts};
    return surface;
}
Surface simple(const std::vector<std::string>& names) { return table({{"", 0, slots(names)}}); }

Surface with_symbol(const std::string& kind, std::uint64_t size, const std::string& mangled = "x") {
    Surface surface;
    surface.symbols[mangled] = {"x", kind, size};
    return surface;
}

TEST(Compare, Symbols) {
    EXPECT_EQ(text_of(with_symbol("function", 8), with_symbol("function", 100)), "") << "the size of code does not matter";
    EXPECT_EQ(text_of(with_symbol("function", 8), Surface()), "! x: is not exported any more\n");
    EXPECT_EQ(text_of(Surface(), with_symbol("function", 8)), "- x: is new\n");
    EXPECT_EQ(text_of(with_symbol("function", 8), with_symbol("object", 8)), "! x: was exported as function and is now of the kind object\n");
    EXPECT_EQ(text_of(with_symbol("object", 8), with_symbol("object", 16)), "! x: has 16 bytes instead of 8\n");
    EXPECT_EQ(text_of(with_symbol("object", 0), with_symbol("object", 16)), "") << "the old size is not known";
    for (const char* name : {"_ZTV3Car", "_ZTT3Car", "_ZTI3Car", "_ZTS3Car"}) {
        EXPECT_EQ(text_of(with_symbol("object", 8, name), with_symbol("object", 16, name)), "") << "described by the class";
    }
}

TEST(Compare, AWeakSymbolMayBeInTheProgramsAsWell) {
    Surface before = with_symbol("function", 8);
    before.symbols["x"].is_weak = true;
    EXPECT_EQ(text_of(before, Surface()), "! x: is not exported any more; it was weak, so programs may have a copy of their own\n");
    EXPECT_EQ(compare(before, Surface())[0].kind, "weak symbol gone");
    EXPECT_EQ(text_of(before, with_symbol("function", 8)), "");
}

TEST(Compare, FunctionsWithTheSameCodeAtOneAddress) {
    // The linker has joined A::f() and A::g(), so both slots show one of the two names.
    const Surface apart = simple({"A::f()", "A::g()", "A::h()"});
    Surface joined = simple({"A::f()", "A::f()", "A::h()"});
    for (const int i : {0, 1}) joined.tables["3Car"].parts[0].slots[i].others = {"g()"};
    EXPECT_EQ(text_of(apart, joined), "");
    EXPECT_EQ(text_of(joined, apart), "");
    EXPECT_EQ(text_of(joined, joined), "");
    EXPECT_EQ(text_of(simple({"A::x()", "A::g()", "A::h()"}), joined),
              "! Car: A::x() is gone; it was in slot 0\n- Car: new virtual function in slot 0: A::f()\n");
    joined.tables["3Car"].parts[0].slots[0].others_complete = false;
    EXPECT_EQ(text_of(simple({"A::x()", "A::g()", "A::h()"}), joined), "") << "there are more names than were collected";
}

TEST(Compare, SlotsThatMove) {
    EXPECT_EQ(text_of(simple({"Car::a()", "Car::b()"}), simple({"Car::a()", "Car::b()"})), "");
    EXPECT_EQ(text_of(simple({"Car::a()", "Car::b()"}), simple({"Car::a()", "Car::x()", "Car::b()"})),
              "! Car: Car::b() moved from slot 1 to slot 2\n"
              "- Car: new virtual function in slot 1: Car::x()\n");
    EXPECT_EQ(text_of(simple({"Car::a()", "Car::b()"}), simple({"Car::b()", "Car::a()"})),
              "! Car: Car::a() moved from slot 0 to slot 1\n"
              "! Car: Car::b() moved from slot 1 to slot 0\n");
}

TEST(Compare, SlotsThatDisappear) {
    EXPECT_EQ(text_of(simple({"Car::a()", "Car::b()"}), simple({"Car::a()"})),
              "! Car: Car::b() is gone; it was in slot 1\n"
              "! Car: the table has only 1 slot instead of 2\n");
    EXPECT_EQ(text_of(simple({"Car::a(int)"}), simple({"Car::a(long)"})),
              "! Car: Car::a(int) is gone; it was in slot 0\n"
              "- Car: new virtual function in slot 0: Car::a(long)\n");
    EXPECT_EQ(text_of(simple({"Car::a()"}), simple({"pure"})), "! Car: Car::a() in slot 0 is now pure virtual\n");
}

TEST(Compare, NewFunctionsAtTheEnd) {
    EXPECT_EQ(text_of(simple({"Car::a()"}), simple({"Car::a()", "Car::b()"})),
              "- Car: new virtual function in slot 1: Car::b(); classes derived from Car in other programs must be compiled again\n");
}

TEST(Compare, OtherImplementationsOfTheSameSlot) {
    EXPECT_EQ(text_of(simple({"Vehicle::a()"}), simple({"Car::a()"})), "- Car: slot 0 is now Car::a() instead of Vehicle::a()\n");
    EXPECT_EQ(text_of(simple({"pure"}), simple({"Car::a()"})), "- Car: slot 0 was (pure virtual) and is now Car::a()\n");
    EXPECT_EQ(text_of(simple({"pure"}), simple({"pure"})), "");
    EXPECT_EQ(text_of(simple({"?"}), simple({"?"})), "");
    EXPECT_EQ(text_of(simple({"Car::a()"}), simple({"?"})), "- Car: slot 0 was Car::a() and is now a function without a symbol\n");
    EXPECT_EQ(text_of(simple({"?", "?"}), simple({"?"})), "! Car: the table has only 1 slot instead of 2\n");
}

TEST(Compare, EqualSignaturesInSeveralSlots) {
    // Covariant return types give a second slot for the same signature.
    EXPECT_EQ(text_of(simple({"Car::clone()", "Car::b()", "Car::clone()"}), simple({"Car::clone()", "Car::b()", "Car::clone()"})), "");
    EXPECT_EQ(text_of(simple({"Car::clone()", "Car::clone()"}), simple({"Car::clone()"})),
              "! Car: Car::clone() is gone; it was in slot 1\n"
              "! Car: the table has only 1 slot instead of 2\n");
}

TEST(Compare, Parts) {
    const Surface::Part first{"", 0, slots({"Car::a()"})}, radio{"Radio", 16, slots({"Car::r()"})}, moved{"Radio", 24, slots({"Car::r()"})},
        other{"Radio", 16, slots({"pure", "Car::r()"})}, unnamed{"", 16, slots({"Car::r()"})};
    EXPECT_EQ(text_of(table({first, radio}), table({first, radio})), "");
    EXPECT_EQ(text_of(table({first, radio}), table({first})), "! Car: the part for Radio is gone from the table\n");
    EXPECT_EQ(text_of(table({first}), table({first, radio})), "! Car: the table has a new part for Radio\n");
    EXPECT_EQ(text_of(table({first, radio}), table({first, moved})), "! Car: the part for Radio starts at byte 24 of the object instead of byte 16\n");
    EXPECT_EQ(text_of(table({first, radio}), table({first, other})),
              "! Car: in the part for Radio: Car::r() moved from slot 0 to slot 1\n"
              "- Car: in the part for Radio: new virtual function in slot 0: (pure virtual)\n");
    EXPECT_EQ(text_of(table({first, unnamed}), table({first, radio})), "") << "one of the files has no type information";
    EXPECT_EQ(text_of(table({first, unnamed}), table({first})), "! Car: the part 16 bytes behind the start is gone from the table\n");
    // The order of the bases is exchanged: the parts are found by their names.
    const Surface::Part timer{"Timer", 24, slots({"Car::t()"})};
    EXPECT_EQ(text_of(table({first, radio, timer}), table({first, timer, radio})), "");
}

TEST(Compare, Classes) {
    const auto with_bases = [](const std::vector<Surface::Base>& bases) {
        Surface surface;
        surface.classes["3Car"] = {"Car", bases};
        return surface;
    };
    const Surface one = with_bases({{"Vehicle", false, true, 0}, {"Radio", false, true, 16}});
    EXPECT_EQ(text_of(one, one), "");
    EXPECT_EQ(text_of(one, Surface()), "") << "a library without type information says nothing about the classes";
    EXPECT_EQ(text_of(one, with_bases({{"Vehicle", false, true, 0}, {"Radio", false, true, std::nullopt}})), "") << "not known";
    const std::string before = "; before: Vehicle (offset 0), Radio (offset 16)\n", start = "! Car: has other base classes: ";
    EXPECT_EQ(text_of(one, with_bases({{"Vehicle", false, true, 0}, {"Radio", false, true, 24}})), start + "Vehicle (offset 0), Radio (offset 24)" + before);
    EXPECT_EQ(text_of(one, with_bases({{"Radio", false, true, 0}, {"Vehicle", false, true, 8}})), start + "Radio (offset 0), Vehicle (offset 8)" + before);
    EXPECT_EQ(text_of(one, with_bases({{"Vehicle", false, true, 0}, {"Radio", true, true, 16}})), start + "Vehicle (offset 0), virtual Radio (offset 16)" + before);
    EXPECT_EQ(text_of(one, with_bases({{"Vehicle", false, true, 0}, {"Radio", false, false, 16}})), start + "Vehicle (offset 0), Radio (offset 16, not public)" + before);
    EXPECT_EQ(text_of(one, with_bases({})), start + "none" + before);
}

TEST(Compare, AMovedBaseClassIsReportedOnce) {
    Surface before = table({{"", 0, slots({"Car::a()"})}, {"Radio", 16, slots({"Car::r()"})}});
    Surface after = table({{"", 0, slots({"Car::a()"})}, {"Radio", 24, slots({"Car::r()"})}});
    before.classes["3Car"] = {"Car", {{"Radio", false, true, 16}}};
    after.classes["3Car"] = {"Car", {{"Radio", false, true, 24}}};
    EXPECT_EQ(text_of(before, after), "! Car: has other base classes: Radio (offset 24); before: Radio (offset 16)\n");
}

TEST(Compare, TablesThatAreNotExported) {
    const Surface hidden = table({{"", 0, slots({"Car::a()"})}}, false);
    EXPECT_EQ(text_of(hidden, Surface()), "- Car: has no virtual table in the new file (the table is not exported)\n");
    EXPECT_EQ(text_of(Surface(), hidden), "- Car: has a virtual table only in the new file (the table is not exported)\n");
    EXPECT_EQ(text_of(hidden, table({{"", 0, slots({"Car::b()", "Car::a()"})}}, false)),
              "! Car: Car::a() moved from slot 0 to slot 1 (the table is not exported)\n"
              "- Car: new virtual function in slot 0: Car::b() (the table is not exported)\n");
}

TEST(Compare, BreakingDifferencesComeFirst) {
    Surface before = with_symbol("function", 1), after;
    before.symbols["_a"] = {"a", "function", 1};
    after.symbols["_b"] = {"b", "function", 1};
    EXPECT_EQ(text_of(before, after), "! a: is not exported any more\n! x: is not exported any more\n- b: is new\n");
}

Surface surface_of(const test::Bytes& bytes) {
    Surface surface;
    surface.add(ElfFile(ByteView(bytes.data(), bytes.size())), true);
    return surface;
}

TEST(LibrarySurface, OfAFile) {
    ElfBuilder elf = test::class_file(test::machines()[0], test::Linking::relative);
    const std::uint32_t code = 1;
    elf.add_dynamic_symbol({"_init", 0x10000, 0, ElfBuilder::function, ElfBuilder::global, 0, code});
    elf.add_dynamic_symbol({"_end", 0x10000, 0, ElfBuilder::notype, ElfBuilder::global, 0, code});
    elf.add_dynamic_symbol({"__bss_end__", 0x10000, 0, ElfBuilder::notype, ElfBuilder::global, 0, code});
    elf.add_dynamic_symbol({"__global_pointer$", 0x10000, 0, ElfBuilder::notype, ElfBuilder::global, 0, code});
    elf.add_dynamic_symbol({"needed_here", 0, 0, ElfBuilder::function, ElfBuilder::global, 0, 0});
    elf.add_dynamic_symbol({"new_name@@V2", 0x10000, 4, ElfBuilder::function, ElfBuilder::global, 0, code});
    const Surface surface = surface_of(elf.build());
    EXPECT_EQ(surface.machine, "x86-64, 64 bit, little-endian");
    EXPECT_FALSE(surface.damaged);
    for (const char* mark : {"_init", "_end", "__bss_end__", "__global_pointer$"}) EXPECT_EQ(surface.symbols.count(mark), 0u) << mark;
    EXPECT_EQ(surface.symbols.count("needed_here"), 0u);
    ASSERT_EQ(surface.symbols.count("new_name"), 1u);
    ASSERT_EQ(surface.tables.count("5Radio"), 1u);
    const Surface::Table& radio = surface.tables.at("5Radio");
    EXPECT_EQ(radio.class_name, "Radio");
    ASSERT_EQ(radio.parts.size(), 2u);
    EXPECT_EQ(radio.parts[1].base, "Timer");
    EXPECT_EQ(radio.parts[1].offset, 8);
    ASSERT_EQ(radio.parts[1].slots.size(), 1u);
    EXPECT_EQ(radio.parts[1].slots[0].signature, "tick()") << "the same as in the table of Timer";
    ASSERT_EQ(surface.classes.count("5Radio"), 1u);
    EXPECT_EQ(surface.classes.at("5Radio").bases.size(), 2u);
}

TEST(LibrarySurface, EveryKindOfFileOfOneSourceIsEqual) {
    using test::Linking;
    Surface first = surface_of(test::class_file(test::machines()[0], Linking::relative).build());
    first.symbols.clear();  // some of the files contain the C++ runtime
    for (const Linking linking : {Linking::packed, Linking::by_symbol, Linking::global_data}) {
        Surface other = surface_of(test::class_file(test::machines()[0], linking).build());
        other.symbols.clear();
        EXPECT_EQ(text_of(first, other), "") << static_cast<int>(linking);
    }
}

TEST(LibrarySurface, ClassesOfOneSourceFileArePrivate) {
    ElfBuilder elf({}, ElfBuilder::object);
    const std::uint32_t data = elf.add({".data", 1, 3, 0, test::Bytes(96)});
    elf.add_symbol({"_ZTVZL4makevE5Local", 48, 24, 1, ElfBuilder::local, 0, data});  // in a static function
    elf.add_symbol({"_ZTVN12_GLOBAL__N_13CarE", 0, 24, 1, ElfBuilder::local, 0, data});
    elf.add_symbol({"_ZTV3Car", 24, 24, 1, ElfBuilder::local, 0, data});
    const Surface surface = surface_of(elf.build());
    EXPECT_EQ(surface.tables.size(), 1u);
    EXPECT_FALSE(surface.tables.at("3Car").exported);
}

struct Report {
    std::string out;
    ReportResult result;
};
Report report(const Surface& before, const Surface& after, bool only_breaking = false, const std::string& filter = "", bool json = false) {
    std::ostringstream out;
    JsonWriter writer(out);
    CompareOptions options;
    options.only_breaking = only_breaking;
    NamePattern pattern(filter, NamePattern::Syntax::regular_expression, false);
    NameOptions names;
    names.filter = &pattern;
    ReportTarget target;
    if (json) {
        target.json = &writer;
    } else {
        target.text = &out;
    }
    Report result;
    result.result = report_differences(before, after, "old.so", "new.so", options, names, target);
    result.out = out.str();
    return result;
}

TEST(CompareReport, LinesAndSelection) {
    Surface before = with_symbol("function", 1), after;
    after.symbols["_Z1yv"] = {"y()", "function", 1};
    EXPECT_EQ(report(before, after).out, "breaking: x: is not exported any more\ninformation: y(): is new\n");
    EXPECT_EQ(report(before, after, true).out, "breaking: x: is not exported any more\n");
    EXPECT_EQ(report(before, after, false, "^y").out, "information: y(): is new\n");
    const Report nothing = report(before, after, true, "^y");
    EXPECT_FALSE(nothing.result.found);
    EXPECT_NE(nothing.result.reason.find("no breaking difference"), std::string::npos) << nothing.result.reason;
    EXPECT_NE(report(before, before).result.reason.find("no difference; the old version has 1 exported symbol, 0 virtual tables and 0 classes"),
              std::string::npos);
}

TEST(CompareReport, Json) {
    Surface before = with_symbol("function", 1, "_Z1xv");
    const test::Json json = test::Json::parse(report(before, Surface(), false, "", true).out);
    EXPECT_EQ(json["old"].text, "old.so");
    EXPECT_EQ(json["new"].text, "new.so");
    const test::Json& difference = json["differences"][0];
    EXPECT_TRUE(difference["breaking"].boolean);
    EXPECT_EQ(difference["kind"].text, "symbol gone");
    EXPECT_EQ(difference["subject"].text, "x");
    EXPECT_EQ(difference["mangled"].text, "_Z1xv");
    EXPECT_EQ(difference["text"].text, "is not exported any more");
}

}  // namespace
}  // namespace abidump
