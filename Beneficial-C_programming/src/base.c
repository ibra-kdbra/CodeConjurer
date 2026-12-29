#include "base.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

bool verbose;
void (*before_exit)(void);

/* ---- memory ---- */

struct block {
    struct block *next;
    max_align_t data[];
};
static struct block *blocks;

void *keep(size_t size)
{
    struct block *block = NULL;
    if (size <= SIZE_MAX / 2)
        block = calloc(1, sizeof *block + size);
    if (!block)
        fail("not enough memory");
    block->next = blocks;
    blocks = block;
    return block->data;
}

char *keep_bytes(const char *bytes, size_t size)
{
    char *copy = keep(size + 1);
    if (size)
        memcpy(copy, bytes, size);
    return copy;
}

char *keep_text(const char *text)
{
    return keep_bytes(text, strlen(text));
}

char *joined(const char *first, ...)
{
    va_list parts;
    size_t size = 0;
    va_start(parts, first);
    for (const char *part = first; part; part = va_arg(parts, const char *))
        size += strlen(part);
    va_end(parts);

    char *result = keep(size + 1);
    char *end = result;
    va_start(parts, first);
    for (const char *part = first; part; part = va_arg(parts, const char *)) {
        size_t length = strlen(part);
        memcpy(end, part, length);
        end += length;
    }
    va_end(parts);
    return result;
}

char *formatted(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    int size = vsnprintf(NULL, 0, format, values);
    va_end(values);
    if (size < 0)
        fail("cannot format a text");
    char *result = keep((size_t)size + 1);
    va_start(values, format);
    vsnprintf(result, (size_t)size + 1, format, values);
    va_end(values);
    return result;
}

void buffer_add(struct buffer *buffer, const void *bytes, size_t size)
{
    if (size >= SIZE_MAX / 4 - buffer->size)
        fail("not enough memory");
    if (buffer->size + size + 1 > buffer->room) {
        size_t room = (buffer->size + size + 1) * 2;
        char *larger = keep(room);
        if (buffer->size)
            memcpy(larger, buffer->data, buffer->size);
        buffer->data = larger;
        buffer->room = room;
    }
    if (size)
        memcpy(buffer->data + buffer->size, bytes, size);
    buffer->size += size;
    buffer->data[buffer->size] = '\0';
}

void buffer_text(struct buffer *buffer, const char *text)
{
    buffer_add(buffer, text, strlen(text));
}

void list_add(struct list *list, const char *text)
{
    if (list->count + 2 > list->room) {
        size_t room = list->room ? list->room * 2 : 16;
        const char **larger = keep(room * sizeof *larger);
        if (list->count)
            memcpy(larger, list->item, list->count * sizeof *larger);
        list->item = larger;
        list->room = room;
    }
    list->item[list->count++] = text;
    list->item[list->count] = NULL;
}

void list_add_all(struct list *list, const struct list *more)
{
    for (size_t i = 0; i < more->count; i++)
        list_add(list, more->item[i]);
}

/* FNV-1a: only spreads texts over the table, nothing depends on its strength. */
static size_t spread(const char *text)
{
    uint64_t value = 14695981039346656037u;
    for (; *text; text++)
        value = (value ^ (unsigned char)*text) * 1099511628211u;
    return (size_t)(value ^ value >> 32);
}

static const char **set_place(const struct set *set, const char *text)
{
    size_t place = spread(text) & (set->room - 1);
    while (set->slot[place] && strcmp(set->slot[place], text) != 0)
        place = (place + 1) & (set->room - 1);
    return &set->slot[place];
}

bool set_has(const struct set *set, const char *text)
{
    return set->room && *set_place(set, text);
}

bool set_add(struct set *set, const char *text)
{
    if ((set->count + 1) * 2 > set->room) {
        struct set larger = {.room = set->room ? set->room * 2 : 64};
        larger.slot = keep(larger.room * sizeof *larger.slot);
        for (size_t i = 0; i < set->room; i++)
            if (set->slot[i])
                *set_place(&larger, set->slot[i]) = set->slot[i];
        larger.count = set->count;
        *set = larger;
    }
    const char **place = set_place(set, text);
    if (*place)
        return false;
    *place = text;
    set->count++;
    return true;
}

/* ---- messages ---- */

static void print_line(const char *kind, const char *format, va_list values)
{
    char text[8192];
    int start = snprintf(text, sizeof text, "c: %s", kind);
    int size = vsnprintf(text + start, sizeof text - (size_t)start - 1, format, values);
    if (size < 0)
        return;
    size_t length = strlen(text);
    text[length++] = '\n';
    /* One write, so that lines of calls that run at the same time do not mix. */
    write_all(STDERR_FILENO, text, length);
}

void say(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    print_line("", format, values);
    va_end(values);
}

void warn(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    print_line("warning: ", format, values);
    va_end(values);
}

void note(const char *format, ...)
{
    if (!verbose)
        return;
    va_list values;
    va_start(values, format);
    print_line("", format, values);
    va_end(values);
}

void fail(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    print_line("", format, values);
    va_end(values);
    if (before_exit) {
        void (*clean)(void) = before_exit;
        before_exit = NULL;
        clean();
    }
    exit(EXIT_FAILURE);
}

const char *reason(int error)
{
    char *text = keep_text(strerror(error));
    if (isupper((unsigned char)text[0]) && islower((unsigned char)text[1]))
        text[0] = (char)tolower((unsigned char)text[0]);
    return text;
}

/* ---- paths ---- */

const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

char *directory_part(const char *path)
{
    return keep_bytes(path, (size_t)(base_name(path) - path));
}

char *in_directory(const char *directory, const char *name)
{
    if (!*directory || ends_with(directory, "/"))
        return joined(directory, name, NULL);
    return joined(directory, "/", name, NULL);
}

bool starts_with(const char *text, const char *start)
{
    return strncmp(text, start, strlen(start)) == 0;
}

bool ends_with(const char *text, const char *end)
{
    size_t length = strlen(text), wanted = strlen(end);
    return length >= wanted && strcmp(text + length - wanted, end) == 0;
}

bool is_absolute(const char *path)
{
    return path[0] == '/';
}

bool exists(const char *path)
{
    struct stat status;
    return stat(path, &status) == 0;
}

/* ---- files ---- */

bool read_descriptor(int descriptor, size_t limit, struct buffer *into)
{
    char piece[65536];
    size_t total = 0;
    for (;;) {
        ssize_t got = read(descriptor, piece, sizeof piece);
        if (got < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (got == 0)
            return true;
        total += (size_t)got;
        if (total > limit) {
            errno = EFBIG;
            return false;
        }
        buffer_add(into, piece, (size_t)got);
    }
}

bool read_file(const char *path, size_t limit, struct buffer *into)
{
    int descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (descriptor < 0)
        return false;
    bool good = read_descriptor(descriptor, limit, into);
    int error = errno;
    close(descriptor);
    errno = error;
    return good;
}

bool write_all(int descriptor, const void *bytes, size_t size)
{
    const char *next = bytes;
    while (size) {
        ssize_t done = write(descriptor, next, size);
        if (done < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        next += done;
        size -= (size_t)done;
    }
    return true;
}

static bool remove_below(int directory, const char *name, int depth)
{
    if (unlinkat(directory, name, 0) == 0 || errno == ENOENT)
        return true;
    if (depth > 64)
        return false;
    int descriptor = openat(directory, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (descriptor < 0)
        return false;
    DIR *stream = fdopendir(descriptor);
    if (!stream) {
        close(descriptor);
        return false;
    }
    /* One pass: what cannot be removed is left, so this always ends. */
    struct dirent *entry;
    while ((entry = readdir(stream)))
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
            remove_below(dirfd(stream), entry->d_name, depth + 1);
    closedir(stream);
    return unlinkat(directory, name, AT_REMOVEDIR) == 0;
}

bool remove_tree(const char *path)
{
    return remove_below(AT_FDCWD, path, 0);
}

struct timespec change_time(const struct stat *status)
{
#ifdef __APPLE__
    return status->st_ctimespec;
#else
    return status->st_ctim;
#endif
}

struct timespec modification_time(const struct stat *status)
{
#ifdef __APPLE__
    return status->st_mtimespec;
#else
    return status->st_mtim;
#endif
}

int compare_times(struct timespec a, struct timespec b)
{
    if (a.tv_sec != b.tv_sec)
        return a.tv_sec < b.tv_sec ? -1 : 1;
    if (a.tv_nsec != b.tv_nsec)
        return a.tv_nsec < b.tv_nsec ? -1 : 1;
    return 0;
}
