// The library puts nothing into the global namespace: a program may use every name for itself.
#include <opword/opword.hpp>

#include <gtest/gtest.h>

#define USE(name) [[maybe_unused]] int const name = __LINE__;
USE(after) USE(all_of) USE(ampersand) USE(angle) USE(any_of) USE(approx) USE(arrow) USE(bar) USE(before) USE(caret)
USE(comparison) USE(define) USE(define_comparison) USE(detail) USE(far) USE(ge) USE(gt) USE(in) USE(infix) USE(is)
USE(is_not) USE(is_truth) USE(le) USE(less) USE(literals) USE(lt) USE(margins) USE(match) USE(maybe) USE(minus) USE(mod)
USE(more) USE(names) USE(near) USE(never) USE(none_of) USE(not_in) USE(on) USE(one_of) USE(otherwise) USE(over)
USE(percent) USE(plus) USE(shape) USE(shift) USE(slash) USE(star) USE(then) USE(when) USE(word) USE(words) USE(xx)
#undef USE

TEST(GlobalNames, BelongToTheProgram)
{
    EXPECT_LT(near, xx);
    EXPECT_NE(near, 0);
    EXPECT_EQ(17 /opword::mod/ 5, 2);
}
