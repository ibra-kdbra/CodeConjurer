#include "machine.h"

#include <gtest/gtest.h>

namespace abidump {
namespace {

TEST(Machine, Names) {
    EXPECT_EQ(machine_name(62), "x86-64");
    EXPECT_EQ(machine_name(3), "x86");
    EXPECT_EQ(machine_name(183), "AArch64");
    EXPECT_EQ(machine_name(40), "ARM");
    EXPECT_EQ(machine_name(243), "RISC-V");
    EXPECT_EQ(machine_name(21), "PowerPC 64");
    EXPECT_EQ(machine_name(8), "MIPS");
    EXPECT_EQ(machine_name(4711), "machine 4711");
}

TEST(Machine, MappingMarks) {
    for (const char* mark : {"$a", "$t", "$d", "$d.12"}) EXPECT_TRUE(is_mapping_mark(40, mark)) << mark;
    for (const char* mark : {"$x", "$d", "$x.3"}) EXPECT_TRUE(is_mapping_mark(183, mark)) << mark;
    for (const char* mark : {"$x", "$d", "$xrv64i2p1_m2p0"}) EXPECT_TRUE(is_mapping_mark(243, mark)) << mark;
    EXPECT_FALSE(is_mapping_mark(40, "$x"));
    EXPECT_FALSE(is_mapping_mark(40, "$data")) << "an ordinary name";
    EXPECT_FALSE(is_mapping_mark(183, "$xrv64")) << "only RISC-V has these";
    EXPECT_FALSE(is_mapping_mark(183, "$"));
    EXPECT_FALSE(is_mapping_mark(183, "d"));
    EXPECT_FALSE(is_mapping_mark(62, "$d")) << "x86 has no such marks";
}

TEST(Machine, RelocationsOfAnotherWidthAreNotTrusted) {
    EXPECT_EQ(relocation_effect(62, 1, 8), RelocationEffect::symbol);
    EXPECT_EQ(relocation_effect(62, 10, 8), RelocationEffect::unknown) << "32 bits are not a whole word here";
    EXPECT_EQ(relocation_effect(62, 10, 4), RelocationEffect::symbol) << "but they are in files of the x32 kind";
    EXPECT_EQ(relocation_effect(62, 0, 8), RelocationEffect::none);
    EXPECT_EQ(relocation_effect(62, 2, 8), RelocationEffect::unknown);
    EXPECT_EQ(relocation_effect(8, 0, 8), RelocationEffect::unknown) << "nothing is known about MIPS";
    EXPECT_FALSE(has_known_relocations(8));
    EXPECT_TRUE(has_known_relocations(62));
}

}  // namespace
}  // namespace abidump
