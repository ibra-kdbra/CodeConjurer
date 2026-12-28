#include "byte_view.h"

#include <gtest/gtest.h>

#include "errors.h"

namespace abidump {
namespace {

const unsigned char bytes[] = {1, 2, 3, 4, 5, 6, 7, 0x88, 0};
const ByteView view(bytes, sizeof bytes);

TEST(ByteView, NumbersInBothOrders) {
    EXPECT_EQ(view.number(0, 1, ByteOrder::little), 1u);
    EXPECT_EQ(view.number(0, 2, ByteOrder::little), 0x0201u);
    EXPECT_EQ(view.number(0, 2, ByteOrder::big), 0x0102u);
    EXPECT_EQ(view.number(1, 4, ByteOrder::little), 0x05040302u);
    EXPECT_EQ(view.number(1, 4, ByteOrder::big), 0x02030405u);
    EXPECT_EQ(view.number(0, 8, ByteOrder::little), 0x8807060504030201u);
    EXPECT_EQ(view.number(0, 8, ByteOrder::big), 0x0102030405060788u);
}

TEST(ByteView, NothingOutsideIsRead) {
    EXPECT_EQ(view.number(8, 1, ByteOrder::little), 0u);
    EXPECT_THROW(view.number(9, 1, ByteOrder::little), DamagedFile);
    EXPECT_THROW(view.number(2, 8, ByteOrder::little), DamagedFile);
    EXPECT_THROW(view.number(UINT64_MAX, 8, ByteOrder::little), DamagedFile);
    EXPECT_THROW(view.number(UINT64_MAX - 3, 4, ByteOrder::big), DamagedFile);
    EXPECT_THROW(ByteView().number(0, 1, ByteOrder::big), DamagedFile);
}

TEST(ByteView, Parts) {
    EXPECT_EQ(view.part(2, 3).size(), 3u);
    EXPECT_EQ(view.part(2, 3).number(0, 1, ByteOrder::little), 3u);
    EXPECT_EQ(view.part(9, 0).size(), 0u);
    EXPECT_THROW(view.part(9, 1), DamagedFile);
    EXPECT_THROW(view.part(1, UINT64_MAX), DamagedFile);
    EXPECT_THROW(view.part(UINT64_MAX, 1), DamagedFile);
    EXPECT_TRUE(view.contains(9, 0));
    EXPECT_FALSE(view.contains(10, 0));
    EXPECT_FALSE(view.contains(1, UINT64_MAX));
}

TEST(ByteView, TextNeedsItsEnd) {
    EXPECT_EQ(view.terminated_text(5)->size(), 3u);
    EXPECT_EQ(view.terminated_text(8), "");
    EXPECT_FALSE(view.terminated_text(9));
    EXPECT_FALSE(view.terminated_text(UINT64_MAX));
    EXPECT_FALSE(view.part(0, 8).terminated_text(0)) << "there is no zero byte";
    EXPECT_TRUE(view.terminated_text(0, 8));
    EXPECT_FALSE(view.terminated_text(0, 7)) << "longer than allowed";
}

}  // namespace
}  // namespace abidump
