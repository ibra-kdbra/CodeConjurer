// The same classes for every supported machine and in every form in which addresses get into a table.
#include <gtest/gtest.h>

#include <cctype>

#include "class_file.h"
#include "errors.h"
#include "reports.h"

namespace abidump {
namespace {

using test::ClassFileOptions;
using test::Linking;
using test::MachineRules;

const char* name_of(Linking linking) {
    switch (linking) {
        case Linking::object_by_section: return "object file, relocations with sections";
        case Linking::object_by_symbol: return "object file, relocations with symbols";
        case Linking::fixed_address: return "program at a fixed address";
        case Linking::relative: return "relative relocations";
        case Linking::packed: return "packed relative relocations";
        case Linking::by_symbol: return "relocations with symbols";
        case Linking::global_data: return "relocations with symbols and without addend";
    }
    return "";
}

constexpr char my_classes[] = "^(Radio|Timer|Sender)$";

test::Text my_tables(const test::Bytes& bytes) { return test::tables_of(bytes, test::with_numbers(), my_classes); }

class OtherMachines : public testing::TestWithParam<MachineRules> {
protected:
    /// Calls `check(linking, options)` for every way to fill the tables.
    template <typename Check>
    void for_every_form(const Check& check) const {
        for (const Linking linking : {Linking::object_by_section, Linking::object_by_symbol, Linking::fixed_address, Linking::relative,
                                      Linking::packed, Linking::by_symbol, Linking::global_data}) {
            if (linking == Linking::global_data && GetParam().global_data == 0) continue;
            for (const bool addends : {true, false}) {
                SCOPED_TRACE(std::string(name_of(linking)) + (addends ? ", addends in the list" : ", addends in the place"));
                ClassFileOptions options;
                options.addends = addends;
                check(linking, options);
            }
        }
    }
    static bool is_object(Linking linking) { return linking == Linking::object_by_section || linking == Linking::object_by_symbol; }
    std::string expected() const { return test::expected_tables(GetParam().format.word); }
};

TEST_P(OtherMachines, SameTables) {
    for_every_form([&](Linking linking, const ClassFileOptions& options) {
        const test::Text text = my_tables(test::class_file(GetParam(), linking, options).build());
        EXPECT_EQ(text.out, expected());
        EXPECT_FALSE(text.result.damaged);
    });
}

TEST_P(OtherMachines, SameClasses) {
    const std::string word = std::to_string(GetParam().format.word);
    for_every_form([&](Linking linking, const ClassFileOptions& options) {
        EXPECT_EQ(test::classes_of(test::class_file(GetParam(), linking, options).build()).out,
                  "Radio : Sender (offset 0), Timer (offset " + word + ")\nTimer\nSender\n");
    });
}

TEST_P(OtherMachines, WithoutTypeInformation) {
    std::string without_name = expected();
    const std::string named = "Part for Timer, ";
    without_name.replace(without_name.find(named), named.size(), "Part ");
    for_every_form([&](Linking linking, ClassFileOptions options) {
        options.type_information = false;
        const test::Bytes bytes = test::class_file(GetParam(), linking, options).build();
        EXPECT_EQ(my_tables(bytes).out, without_name);
        const test::Text classes = test::classes_of(bytes);
        EXPECT_EQ(classes.out, "");
        EXPECT_TRUE(classes.has_note("-fno-rtti")) << classes.notes();
    });
}

TEST_P(OtherMachines, StrippedAndWithoutSectionHeaders) {
    for_every_form([&](Linking linking, ClassFileOptions options) {
        if (is_object(linking)) return;
        options.stripped = true;
        EXPECT_EQ(my_tables(test::class_file(GetParam(), linking, options).build()).out, expected());
        options.without_section_headers = true;
        EXPECT_EQ(my_tables(test::class_file(GetParam(), linking, options).build()).out, expected());
    });
}

TEST_P(OtherMachines, UnknownRelocationIsAnErrorAndNotAWrongRow) {
    for_every_form([&](Linking linking, ClassFileOptions options) {
        if (linking == Linking::fixed_address || linking == Linking::packed) return;  // no relocations
        options.unknown_relocation = GetParam().pc_relative;
        const test::Bytes bytes = test::class_file(GetParam(), linking, options).build();
        try {
            const test::Text text = test::tables_of(bytes);
            ADD_FAILURE() << text.out;
        } catch (const UnsupportedFile& error) {
            EXPECT_NE(std::string(error.what()).find("relocation type " + std::to_string(options.unknown_relocation)), std::string::npos)
                << error.what();
        }
    });
}

INSTANTIATE_TEST_SUITE_P(Every, OtherMachines, testing::ValuesIn(test::machines()), [](const auto& info) {
    std::string name = info.param.name;
    for (char& c : name) c = std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    return name;
});

TEST(Thumb, TheMarkInTheAddressIsNotPartOfIt) {
    for (const MachineRules& machine : test::machines()) {
        if (machine.format.machine != 40) continue;
        for (const Linking linking : {Linking::object_by_section, Linking::fixed_address, Linking::relative, Linking::by_symbol}) {
            ClassFileOptions options;
            options.addends = false;
            options.thumb = true;
            const test::Bytes bytes = test::class_file(machine, linking, options).build();
            EXPECT_EQ(my_tables(bytes).out, test::expected_tables(4)) << name_of(linking);
            const test::Json rows = test::tables_json(bytes, {}, "^Timer$")["vtables"][0]["parts"][0]["rows"];
            const std::string address = rows[0]["address"].text;
            EXPECT_EQ(std::stoul(address, nullptr, 16) % 2, 0u) << address;
        }
    }
}

TEST(UnknownMachine, SymbolsWorkAndTablesNameTheMachine) {
    MachineRules machine = test::machines()[0];
    machine.format = {8, true, 22};
    const test::Bytes bytes = test::class_file(machine, Linking::relative).build();
    EXPECT_NE(test::symbols_of(bytes).out.find("Radio::tune(int)"), std::string::npos);
    try {
        test::tables_of(bytes);
        FAIL();
    } catch (const UnsupportedFile& error) {
        EXPECT_NE(std::string(error.what()).find("IBM S/390"), std::string::npos) << error.what();
    }
    EXPECT_EQ(my_tables(test::class_file(machine, Linking::fixed_address).build()).out, test::expected_tables(8))
        << "without relocations nothing about the machine has to be known";
}

TEST(Relocations, HalfAWordIsNotAnAddress) {
    ClassFileOptions options;
    options.half_word = true;
    EXPECT_THROW(test::tables_of(test::class_file(test::machines()[0], Linking::relative, options).build()), UnsupportedFile);
}

}  // namespace
}  // namespace abidump
