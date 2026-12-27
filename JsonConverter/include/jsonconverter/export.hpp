#ifndef JSONCONVERTER_EXPORT_HPP
#define JSONCONVERTER_EXPORT_HPP

// JSONCONVERTER_API marks everything that a program outside the library may link to.
// JSONCONVERTER_STATIC is set by the CMake target and the pkg-config file of a static library,
// JSONCONVERTER_BUILDING only while the library itself is compiled.
#if defined(JSONCONVERTER_STATIC)
#    define JSONCONVERTER_API
#elif defined(_WIN32)
#    if defined(JSONCONVERTER_BUILDING)
#        define JSONCONVERTER_API __declspec(dllexport)
#    else
#        define JSONCONVERTER_API __declspec(dllimport)
#    endif
#elif defined(__GNUC__)
#    define JSONCONVERTER_API __attribute__((visibility("default")))
#else
#    define JSONCONVERTER_API
#endif

#endif
