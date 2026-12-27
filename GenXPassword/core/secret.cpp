#if defined(__APPLE__) && !defined(__STDC_WANT_LIB_EXT1__)
#define __STDC_WANT_LIB_EXT1__ 1
#endif

#include "secret.h"

#include <cstring>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace genx {

void secureWipe(void *data, std::size_t size) noexcept
{
    if (data == nullptr || size == 0)
        return;
#if defined(_WIN32)
    SecureZeroMemory(data, size);
#elif defined(__APPLE__)
    memset_s(data, size, 0, size);
#elif defined(__GLIBC__) || defined(__FreeBSD__) || defined(__OpenBSD__)
    explicit_bzero(data, size);
#else
    volatile unsigned char *p{ static_cast<volatile unsigned char *>(data) };
    while (size-- != 0)
        *p++ = 0;
#endif
}

} // namespace genx
