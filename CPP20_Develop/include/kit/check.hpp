// Contract checks: a wrong use, for example an index outside of the range, ends the program with a message.
//
// They are active in debug builds, that is without NDEBUG. Defining KIT_CHECKED as 1 or 0 for the whole program
// switches them on or off.
#ifndef KIT_CHECK_HPP
#define KIT_CHECK_HPP

#include <cstdio>
#include <cstdlib>

#ifndef KIT_CHECKED
#ifdef NDEBUG
#define KIT_CHECKED 0
#else
#define KIT_CHECKED 1
#endif
#endif

namespace kit::detail {

[[noreturn]] inline void contract_violated(const char* condition, const char* text, const char* file, int line) noexcept
{
    std::fprintf(stderr, "%s:%d: contract violated: %s (%s)\n", file, line, text, condition);
    std::fflush(stderr);
    std::abort();
}

} // namespace kit::detail

// Also usable in constant expressions, where a violation is a compile error.
#define KIT_EXPECT(condition, text)                                                           \
    do {                                                                                      \
        if (KIT_CHECKED && !(condition))                                                      \
            ::kit::detail::contract_violated(#condition, text, __FILE__, __LINE__);           \
    } while (false)

#endif
