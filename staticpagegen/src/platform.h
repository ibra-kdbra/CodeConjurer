/* Feature selection. Every source file includes this header before any other. */
#ifndef PLATFORM_H
#define PLATFORM_H

#define _XOPEN_SOURCE 700 /* includes POSIX.1-2008 */
#define _DARWIN_C_SOURCE  /* macOS shows O_NOFOLLOW and the exact times of files only with this */
#define _FILE_OFFSET_BITS 64

#define PROGRAM_NAME "staticpagegen"
#define PROGRAM_VERSION "1.0.0"

#if defined(__GNUC__)
#define PRINTF_LIKE(text_at, first_at) __attribute__((format(printf, text_at, first_at)))
#else
#define PRINTF_LIKE(text_at, first_at)
#endif

/* The exact times in struct stat have names of their own on macOS. */
#if defined(__APPLE__)
#define MODIFIED_TIME(st) ((st)->st_mtimespec)
#define CHANGED_TIME(st) ((st)->st_ctimespec)
#else
#define MODIFIED_TIME(st) ((st)->st_mtim)
#define CHANGED_TIME(st) ((st)->st_ctim)
#endif

#endif
