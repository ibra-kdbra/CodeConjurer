#include "view.h"

#include <gtest/gtest.h>

using namespace pong;

TEST(View, TheFieldKeepsItsProportion) {
    EXPECT_EQ(fitField(640, 480), (PixelBox{0, 0, 640, 480}));
    EXPECT_EQ(fitField(1920, 1080), (PixelBox{240, 0, 1440, 1080}));
    EXPECT_EQ(fitField(1080, 1920), (PixelBox{0, 555, 1080, 810}));
    EXPECT_EQ(fitField(2560, 1080), (PixelBox{560, 0, 1440, 1080}));
    for (int width = 1; width < 3000; width += 37) {
        for (int height = 1; height < 2000; height += 41) {
            const PixelBox field = fitField(width, height);
            ASSERT_GE(field.x, 0);
            ASSERT_GE(field.y, 0);
            ASSERT_LE(field.x + field.width, width);
            ASSERT_LE(field.y + field.height, height);
            ASSERT_TRUE(field.width == width || field.height == height);
            ASSERT_NEAR(field.width * 3.0, field.height * 4.0, 4);
        }
    }
}

TEST(View, ShapesHaveNoGapsBetweenThem) {
    for (const int height : {120, 481, 719, 1080, 1441}) {
        const PixelBox field = fitField(3000, height);
        int end = field.y;
        for (int i = 0; i < 480; ++i) {
            const PixelBox row = toPixels(field, {0, static_cast<double>(i), 640, 1, Shade::White});
            if (height >= 480) {
                ASSERT_EQ(row.y, end) << i;
            }
            ASSERT_GE(row.height, 1);
            end = row.y + row.height;
        }
        EXPECT_EQ(end, field.y + field.height);
    }
}

TEST(View, NothingIsPaintedOutsideTheField) {
    const PixelBox field = fitField(1000, 480);
    ASSERT_EQ(field, (PixelBox{180, 0, 640, 480}));
    EXPECT_EQ(toPixels(field, {-4, 100, 10, 10, Shade::White}), (PixelBox{180, 100, 6, 10}));
    EXPECT_EQ(toPixels(field, {637, 100, 10, 10, Shade::White}), (PixelBox{817, 100, 3, 10}));
    EXPECT_EQ(toPixels(field, {-10, 100, 10, 10, Shade::White}).width, 0);
    EXPECT_EQ(toPixels(field, {640, 100, 10, 10, Shade::White}).width, 0);
    EXPECT_EQ(toPixels(field, {639.9, 479.9, 0.1, 0.1, Shade::White}), (PixelBox{819, 479, 1, 1}));
}

TEST(View, ThePointer) {
    const PixelBox field = fitField(1000, 1000); // the field is 750 high and begins at 125
    EXPECT_EQ(field, (PixelBox{0, 125, 1000, 750}));
    EXPECT_DOUBLE_EQ(toFieldHeight(field, 125), 0);
    EXPECT_DOUBLE_EQ(toFieldHeight(field, 500), 240);
    EXPECT_DOUBLE_EQ(toFieldHeight(field, 875), 480);
    EXPECT_DOUBLE_EQ(toFieldHeight(field, 0), 0);
    EXPECT_DOUBLE_EQ(toFieldHeight(field, 999), 480);
    // The paddle needs only 30 to 450, so it reaches both ends of its way inside the window.
    EXPECT_LE(toFieldHeight(fitField(640, 480), 0), kPaddleTop);
    EXPECT_GE(toFieldHeight(fitField(640, 480), 479), kPaddleBottom);
}
