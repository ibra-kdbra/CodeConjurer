// The generated source files of this program include every header alone, twice, and all headers in both orders. Here
// their two copies of the same functions meet.
#include <gtest/gtest.h>

bool in_first_file(int x);
bool in_second_file(int x);

TEST(Headers, InSeveralSourceFiles)
{
    for (int x = 0; x < 4; ++x)
        EXPECT_EQ(in_first_file(x), in_second_file(x));
    EXPECT_TRUE(in_first_file(2));
}
