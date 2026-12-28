#include "symbol_index.h"

#include <gtest/gtest.h>

#include "elf_builder.h"

namespace abidump {
namespace {

using test::ElfBuilder;

TEST(MangledNames, EndingsOfDestructors) {
    EXPECT_EQ(destructor_ending("_ZN3CarD0Ev"), DestructorKind::deleting);
    EXPECT_EQ(destructor_ending("_ZN3CarD1Ev"), DestructorKind::complete);
    EXPECT_EQ(destructor_ending("_ZN3CarD2Ev"), DestructorKind::base);
    EXPECT_EQ(destructor_ending("_ZThn16_N3CarD1Ev"), DestructorKind::complete);
    EXPECT_EQ(destructor_ending("_ZN3CarD2Ev.part.0"), DestructorKind::base);
    EXPECT_EQ(destructor_ending("_ZN3CarD1Ev@@LIB_1.0"), DestructorKind::complete);
    EXPECT_EQ(destructor_ending("_ZN3Car4openEv"), DestructorKind::none);
    EXPECT_EQ(destructor_ending("D1Ev"), DestructorKind::none);
    EXPECT_EQ(destructor_ending("_ZD1Ev"), DestructorKind::complete) << "too short for a real name, but it must not read outside";
    EXPECT_EQ(destructor_ending(""), DestructorKind::none);
}

TEST(MangledNames, Thunks) {
    EXPECT_EQ(encoding_without_thunk("_ZThn16_N3Car4tuneEd"), "N3Car4tuneEd");
    EXPECT_EQ(encoding_without_thunk("_ZTv0_n24_N3Car4tuneEd"), "N3Car4tuneEd");
    EXPECT_EQ(encoding_without_thunk("_ZTch0_h16_N3Car5cloneEv"), "N3Car5cloneEv");
    EXPECT_EQ(encoding_without_thunk("_ZN3Car4tuneEd"), "N3Car4tuneEd");
    EXPECT_EQ(encoding_without_thunk("_ZTV3Car"), "TV3Car");
    EXPECT_EQ(encoding_without_thunk("_ZTh"), "Th") << "damaged";
    EXPECT_EQ(encoding_without_thunk("main"), "");
}

std::string signature(std::string_view mangled) {
    const MemberSignature found = member_signature(mangled);
    return std::string(found.qualifiers) + "|" + std::string(found.name_and_parameters);
}

TEST(MangledNames, SignaturesOfMembers) {
    EXPECT_EQ(signature("_ZN3Car4tuneEd"), "|4tuneEd");
    EXPECT_EQ(signature("_ZThn16_N3Car4tuneEd"), "|4tuneEd");
    EXPECT_EQ(signature("_ZNK2ns3Car4nameEv"), "K|4nameEv") << "a const function is another function";
    EXPECT_EQ(signature("_ZNSt3foo3barEi"), "|3barEi");
    EXPECT_EQ(signature("_ZN3CarplEi"), "|plEi");
    EXPECT_EQ(signature("_ZN3Car4nameB5cxx11Ev"), "|4nameB5cxx11Ev");
    EXPECT_EQ(signature("_ZN3Car4joinERKS_"), "|") << "the number refers to the class";
    EXPECT_EQ(signature("_ZN3BoxIiE3getEv"), "|") << "templates need a complete parser";
    EXPECT_EQ(signature("_ZN3CarcvbEv"), "|");
    EXPECT_EQ(signature("_Z4freei"), "|");
    EXPECT_EQ(signature("_ZN99999999999999999999999Car"), "|");
    EXPECT_EQ(signature("_ZN3Car"), "|");
    EXPECT_EQ(signature("_ZNS"), "|");
}

TEST(MangledNames, SameFunction) {
    EXPECT_TRUE(same_function("_ZN3CarD1Ev", "_ZN3CarD2Ev"));
    EXPECT_TRUE(same_function("_ZThn16_N3Car4tuneEd", "_ZN3Car4tuneEd"));
    EXPECT_TRUE(same_function("_ZN3Car4tuneEd.localalias", "_ZN3Car4tuneEd"));
    EXPECT_FALSE(same_function("_ZN3Car4tuneEd", "_ZN3Car4tuneEi"));
    EXPECT_FALSE(same_function("_ZN3CarD1Ev", "_ZN3BusD1Ev"));
}

TEST(MangledNames, MembersOfAClass) {
    EXPECT_TRUE(is_member_of("_ZN3Car4openEv", "3Car"));
    EXPECT_TRUE(is_member_of("_ZThn8_NK2ns3Car4openEv", "N2ns3CarE"));
    EXPECT_FALSE(is_member_of("_ZN3Bus4openEv", "3Car"));
    EXPECT_FALSE(is_member_of("_Z4openv", "3Car"));
    EXPECT_FALSE(is_member_of("_ZN3Bus4openEv", ""));
}

class IndexTest : public testing::Test {
protected:
    ElfBuilder elf{test::Format(), ElfBuilder::program};
    std::uint32_t code = elf.add({".text", 1, 6, 0x401000, test::Bytes(256)});
    test::Bytes bytes;
    std::optional<ElfFile> file;
    std::optional<LoadedImage> image;
    std::optional<SymbolIndex> index;

    void add(const std::string& name, std::uint64_t address, unsigned binding = ElfBuilder::global, unsigned type = ElfBuilder::function) {
        elf.add_symbol({name, address, 8, type, binding, 0, code});
    }
    void build() {
        bytes = elf.build();
        file.emplace(ByteView(bytes.data(), bytes.size()));
        image.emplace(*file);
        index.emplace(*image);
    }
    std::string names_at(std::uint64_t address) {
        std::string all;
        for (const Symbol* symbol : index->at({0, address})) all += (all.empty() ? "" : " ") + std::string(symbol->name);
        return all;
    }
};

TEST_F(IndexTest, OrderOfPreference) {
    add("a_c_name", 0x401000);
    add("_ZN3Car9localnameEv", 0x401000, ElfBuilder::local);
    add("_ZN3Car8weaknameEv", 0x401000, ElfBuilder::weak);
    add("_ZN3Car6longerEv", 0x401000);
    add("_ZN3Car1bEv", 0x401000);
    add("_ZN3Car1aEv", 0x401000);
    add("_ZN3CarD2Ev", 0x401000);
    add("_ZN3Car4dataE", 0x401000, ElfBuilder::global, ElfBuilder::data_object);
    build();
    EXPECT_EQ(names_at(0x401000),
              "_ZN3Car1aEv _ZN3Car1bEv _ZN3Car6longerEv _ZN3Car8weaknameEv _ZN3Car9localnameEv _ZN3CarD2Ev a_c_name _ZN3Car4dataE");
}

TEST_F(IndexTest, TheMarkForPureFunctionsComesFirst) {
    add("_Z1av", 0x401000);
    add("__cxa_pure_virtual", 0x401000, ElfBuilder::weak);
    build();
    EXPECT_EQ(names_at(0x401000), "__cxa_pure_virtual _Z1av");
}

TEST_F(IndexTest, MemberOfTheWantedClass) {
    add("_ZN3Bus4openEv", 0x401000);
    add("_ZN3CarD2Ev", 0x401000);
    add("_ZN3CarD1Ev", 0x401000);
    add("_ZN2ns3Van4openEv", 0x401000);
    build();
    EXPECT_EQ(index->member_at({0, 0x401000}, "3Car")->name, "_ZN3CarD1Ev");
    EXPECT_EQ(index->member_at({0, 0x401000}, "N2ns3VanE")->name, "_ZN2ns3Van4openEv");
    EXPECT_EQ(index->member_at({0, 0x401000}, "4Tram"), nullptr);
    EXPECT_EQ(index->member_at({0, 0x401008}, "3Car"), nullptr);
}

TEST_F(IndexTest, PositionsAndNames) {
    add("first", 0x401000);
    add("second", 0x401010);
    elf.add_symbol({"elsewhere", 0, 0, ElfBuilder::function, ElfBuilder::global, 0, 0});
    elf.add_symbol({"with_version@@V1", 0x401020, 0, ElfBuilder::function, ElfBuilder::global, 0, code});
    build();
    EXPECT_EQ(index->next_position({0, 0x401000}), 0x401010u);
    EXPECT_EQ(index->next_position({0, 0x401011}), 0x401020u);
    EXPECT_FALSE(index->next_position({0, 0x401020}));
    EXPECT_EQ(index->covering({0, 0x401007})->name, "first");
    EXPECT_EQ(index->covering({0, 0x401008}), nullptr);
    EXPECT_EQ(index->covering({0, 0x400fff}), nullptr);
    EXPECT_EQ(index->find("with_version")->value, 0x401020u);
    EXPECT_FALSE(index->find("elsewhere")->defined());
    EXPECT_EQ(index->find("nothing"), nullptr);
    EXPECT_EQ(index->all().size(), 4u);
}

}  // namespace
}  // namespace abidump
