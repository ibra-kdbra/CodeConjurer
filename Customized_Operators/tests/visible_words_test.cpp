// All words are made visible at file level after all standard headers: none of them may collide with a name that a
// standard header puts into the global namespace. The macros `near` and `far` of some system headers are defined, too.
#include <gtest/gtest.h>  // first, because it does not compile after the macro I of <complex.h>

#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <complex>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <forward_list>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <iomanip>
#include <ios>
#include <iosfwd>
#include <iostream>
#include <istream>
#include <iterator>
#include <limits>
#include <list>
#include <locale>
#include <map>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <numeric>
#include <optional>
#include <ostream>
#include <queue>
#include <random>
#include <ratio>
#include <regex>
#include <scoped_allocator>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <stack>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <valarray>
#include <variant>
#include <vector>

#include <assert.h>
#include <complex.h>
#include <ctype.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <inttypes.h>
#include <iso646.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdalign.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tgmath.h>
#include <time.h>
#include <uchar.h>
#include <wchar.h>
#include <wctype.h>

#define near
#define far

#include <opword/opword.hpp>

#if !defined(near) || !defined(far)
#error "the headers must leave the macros of others as they are"
#endif

using namespace opword::words;
using namespace opword::literals;

using opword::after;
using opword::all_of;
using opword::any_of;
using opword::approx;
using opword::before;
using opword::ge;
using opword::gt;
using opword::in;
using opword::is;
using opword::is_not;
using opword::le;
using opword::less;
using opword::lt;
using opword::match;
using opword::mod;
using opword::more;
using opword::never;
using opword::none_of;
using opword::not_after;
using opword::not_approx;
using opword::not_before;
using opword::not_ge;
using opword::not_gt;
using opword::not_in;
using opword::not_le;
using opword::not_less;
using opword::not_lt;
using opword::not_more;
using opword::one_of;
using opword::otherwise;
using opword::over;
using opword::over_float;
using opword::over_long_double;
using opword::then;
using opword::when;
using opword::xx;

TEST(VisibleWords, WorkAtFileLevel)
{
    EXPECT_EQ(17 /mod/ 5, 2);
    EXPECT_EQ(2 /xx/ 5, 32);
    EXPECT_EQ(1 /over/ 4, 0.25);
    EXPECT_TRUE(1 <less> 2 <is_not> 3);
    EXPECT_TRUE(1000 <approx> 1001);
    EXPECT_TRUE(1000 <not_approx> 1002);
    EXPECT_TRUE(3 <is> any_of(1, 3));
    EXPECT_EQ(10_pow3, 1000);
    EXPECT_EQ((match(1) |when| 1 |then| [] { return 'a'; } |otherwise| [] { return 'b'; }), 'a');
}
