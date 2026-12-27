// Takes the place of the function of the C library: preloaded by cli_process_test.cmake, linked to genx_gui_tests.
#include <cerrno>
#include <cstdlib>
#include <cstring>

#include <sys/random.h>
#include <sys/syscall.h>
#include <unistd.h>

extern "C" ssize_t getrandom(void *buffer, size_t size, unsigned flags) noexcept(noexcept(::getrandom(nullptr, 0, 0)))
{
    static unsigned calls{ 0 };
    const char *const mode{ std::getenv("GENX_GETRANDOM") };
    if (mode != nullptr && std::strcmp(mode, "fail") == 0) {
        errno = EIO;
        return -1;
    }
    // Interrupted every other time, and never more than 3 bytes at once: allowed, and has to be handled.
    if (++calls % 2 == 0) {
        errno = EINTR;
        return -1;
    }
    return syscall(SYS_getrandom, buffer, size < 3? size: 3, flags);
}
