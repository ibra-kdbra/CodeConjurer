/* Loading from and saving to files. */
#define _POSIX_C_SOURCE 200809L
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_LINKS 40      /* symbolic links to follow, as Linux does */
#define MAX_NAME_TRIES 100

static k2v_status open_status(int error)
{
    switch (error) {
    case ENOENT:
    case ENOTDIR: return K2V_ERR_FILE_MISSING;
    case EACCES:
    case EPERM:
    case EROFS: return K2V_ERR_FILE_ACCESS;
    case EISDIR: return K2V_ERR_FILE_DIRECTORY;
    case ENOMEM: return K2V_ERR_MEMORY;
    default: return K2V_ERR_FILE_OPEN;
    }
}

static k2v_status fail(k2v_error *error, k2v_status status, int system_error)
{
    if (error != NULL)
        *error = (k2v_error){ status, system_error, { 0, K2V_ISSUE_NONE, 0, 0, 0 } };
    return status;
}

/* ---- Loading ---- */

/* Reads up to the end of the input, whatever size the file system reports, but
 * not more than one byte beyond the limit. */
static k2v_status read_all(const k2v_allocator *a, int fd, size_t limit, char **text,
                           size_t *size, int *system_error)
{
    size_t capacity = limit < 16384 ? limit + 1 : 16384, used = 0;
    char *buffer = memory_resize(a, NULL, capacity);

    while (buffer != NULL) {
        size_t room = capacity - used;
        ssize_t got = read(fd, buffer + used, room > SSIZE_MAX ? SSIZE_MAX : room);

        if (got < 0) {
            if (errno == EINTR)
                continue;
            *system_error = errno;
            memory_release(a, buffer);
            return *system_error == EISDIR ? K2V_ERR_FILE_DIRECTORY : K2V_ERR_FILE_READ;
        }
        if (got == 0) {
            *text = buffer;
            *size = used;
            return K2V_OK;
        }
        used += (size_t)got;
        if (used > limit) {
            memory_release(a, buffer);
            return K2V_ERR_SIZE;
        }
        if (used == capacity) {
            char *grown = NULL;

            if (size_add(&capacity, capacity)) {
                if (capacity > limit)
                    capacity = limit + 1;
                grown = memory_resize(a, buffer, capacity);
            }
            if (grown == NULL)
                memory_release(a, buffer);
            buffer = grown;
        }
    }
    *system_error = ENOMEM;
    return K2V_ERR_MEMORY;
}

k2v_status k2v_load_fd(int fd, const k2v_options *options, k2v_doc **doc, k2v_error *error)
{
    k2v_allocator a = memory_allocator(options);
    k2v_status status;
    int system_error = 0;
    size_t limit = SIZE_MAX - 1, size;
    char *text;

    if (doc == NULL)
        return fail(error, K2V_ERR_ARGUMENT, 0);
    *doc = NULL;
    if (options != NULL && options->max_size != 0 && options->max_size < limit)
        limit = options->max_size;
    status = read_all(&a, fd, limit, &text, &size, &system_error);
    if (status != K2V_OK)
        return fail(error, status, system_error);
    return document_adopt(&a, text, size, options != NULL && options->strict, doc, error);
}

k2v_status k2v_load_file(const char *path, const k2v_options *options, k2v_doc **doc,
                         k2v_error *error)
{
    k2v_status status;
    int fd;

    if (doc != NULL)
        *doc = NULL;
    if (path == NULL || doc == NULL)
        return fail(error, K2V_ERR_ARGUMENT, 0);
    do
        fd = open(path, O_RDONLY | O_CLOEXEC);
    while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        int system_error = errno;

        return fail(error, open_status(system_error), system_error);
    }
    status = k2v_load_fd(fd, options, doc, error);
    close(fd);
    return status;
}

/* ---- Saving ---- */

/* Functions below return false with errno set on failure. */

static bool write_all(int fd, const char *text, size_t length)
{
    while (length > 0) {
        ssize_t put = write(fd, text, length > SSIZE_MAX ? SSIZE_MAX : length);

        if (put < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        text += put;
        length -= (size_t)put;
    }
    return true;
}

/* Length of the directory part of path, with its final slash. */
static size_t directory_length(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash == NULL ? 0 : (size_t)(slash - path) + 1;
}

/*
 * The file that path stands for after following symbolic links, which need not
 * exist yet. The result is a new block.
 */
static char *resolve_links(const k2v_allocator *a, const char *path)
{
    size_t length = strlen(path);
    char *current = memory_resize(a, NULL, length + 1);
    int links;

    if (current == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    memcpy(current, path, length + 1);

    for (links = 0; links <= MAX_LINKS; links++) {
        char target[PATH_MAX];
        ssize_t got = readlink(current, target, sizeof target);
        size_t directory;
        char *next;

        if (got < 0) {
            /* Not a link, or nothing there: this is the file to write. Other
             * errors show up when it is opened. */
            return current;
        }
        if ((size_t)got == sizeof target) {
            memory_release(a, current);
            errno = ENAMETOOLONG;
            return NULL;
        }
        directory = got > 0 && target[0] == '/' ? 0 : directory_length(current);
        next = memory_resize(a, NULL, directory + (size_t)got + 1);
        if (next == NULL) {
            memory_release(a, current);
            errno = ENOMEM;
            return NULL;
        }
        memcpy(next, current, directory);
        memcpy(next + directory, target, (size_t)got);
        next[directory + (size_t)got] = '\0';
        memory_release(a, current);
        current = next;
    }
    memory_release(a, current);
    errno = ELOOP;
    return NULL;
}

/* Creates a new file in the directory of target. name must have room for that
 * directory and 40 more bytes. Returns the descriptor or -1. */
static int create_beside(const char *target, char *name, mode_t mode)
{
    size_t directory = directory_length(target);
    int attempt;

    memcpy(name, target, directory);
    for (attempt = 0; attempt < MAX_NAME_TRIES; attempt++) {
        int fd;

        /* The address differs between threads, the process id between
         * processes; what is left over is handled by O_EXCL. */
        snprintf(name + directory, 40, ".k2v-%lx-%lx-%d", (unsigned long)getpid(),
                 (unsigned long)((uintptr_t)name & 0xffffffffu), attempt);
        fd = open(name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
        if (fd >= 0 || (errno != EEXIST && errno != EINTR))
            return fd;
    }
    return -1;
}

/* Makes the rename itself durable. Some file systems cannot do this for a
 * directory; the new file is complete in any case. */
static void flush_directory(char *name, size_t directory)
{
    int fd;

    if (directory == 0)
        strcpy(name, ".");
    else
        name[directory] = '\0';
    fd = open(name, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

/* Gives a new file the owner, group and permission bits of the old one as far
 * as the system allows it: anyone may choose a group they are in, only root
 * another owner. */
static bool keep_rights(int fd, const struct stat *old)
{
    mode_t mode = old->st_mode & 07777;
    struct stat made;

    if (fstat(fd, &made) != 0)
        return false;
    if (made.st_gid != old->st_gid && fchown(fd, (uid_t)-1, old->st_gid) != 0) {
        /* The bits of the group now mean another one, which must not get more
         * rights than everybody had. */
        mode &= 0707 | (mode & 07) << 3;
    }
    if (made.st_uid != old->st_uid && fchown(fd, old->st_uid, (gid_t)-1) != 0)
        mode &= 0777; /* the set-user-ID bit would now mean somebody else */
    return fchmod(fd, mode) == 0;
}

/* Replaces target. old is its state, or NULL if it does not exist. */
static bool replace_file(const char *target, const struct stat *old, const char *text,
                         size_t length, char *name)
{
    /* A new file gets the usual rights of the process; the copy of an existing
     * one is private until it has the rights of the original. */
    int fd = create_beside(target, name, old == NULL ? 0666 : 0600);
    bool good;
    int system_error;

    if (fd < 0)
        return false;
    good = write_all(fd, text, length);
    good = good && (old == NULL || keep_rights(fd, old)) && fsync(fd) == 0;
    system_error = errno;
    if (close(fd) != 0 && good) {
        good = false;
        system_error = errno;
    }
    if (good && rename(name, target) != 0) {
        good = false;
        system_error = errno;
    }
    if (!good) {
        unlink(name);
        errno = system_error;
        return false;
    }
    flush_directory(name, directory_length(target));
    return true;
}

static bool same_file(const char *path, const struct stat *file)
{
    struct stat found;

    return stat(path, &found) == 0 && found.st_dev == file->st_dev && found.st_ino == file->st_ino;
}

/* Writes to an open file and closes it. */
static bool write_directly(int fd, const char *text, size_t length)
{
    bool good = write_all(fd, text, length);
    int system_error = errno;

    if (close(fd) != 0 && good)
        return false;
    errno = system_error;
    return good;
}

static k2v_status save_text(const k2v_allocator *a, const char *path, const char *text,
                            size_t length, int *system_error)
{
    bool exists, good;
    char *target, *name;
    struct stat old;
    int fd;

    if (path[0] == '\0') {
        *system_error = ENOENT;
        return K2V_ERR_FILE_MISSING;
    }
    /* Opening for writing without truncation asks the system whether we may
     * change the file. Renaming over it would not ask. */
    do
        fd = open(path, O_WRONLY | O_CLOEXEC | O_NOCTTY);
    while (fd < 0 && errno == EINTR);
    exists = fd >= 0;
    if (!exists && errno != ENOENT) {
        *system_error = errno;
        return open_status(*system_error);
    }
    if (exists && fstat(fd, &old) != 0) {
        *system_error = errno;
        close(fd);
        return K2V_ERR_FILE_OPEN;
    }
    if (exists && !S_ISREG(old.st_mode)) {
        /* A device or a pipe cannot be replaced. */
        good = write_directly(fd, text, length);
        *system_error = errno;
        return good ? K2V_OK : K2V_ERR_FILE_WRITE;
    }
    if (exists && (old.st_mode & 0222) == 0) {
        /* Root may write to it all the same, but it is meant to stay. */
        close(fd);
        *system_error = EACCES;
        return K2V_ERR_FILE_ACCESS;
    }

    target = resolve_links(a, path);
    if (target == NULL) {
        *system_error = errno;
        if (exists)
            close(fd);
        return open_status(*system_error);
    }
    if (exists && !same_file(target, &old)) {
        /* An open file without a name, reached through something like
         * /dev/fd/3: there is nothing to rename over. */
        memory_release(a, target);
        good = ftruncate(fd, 0) == 0;
        good = write_directly(fd, text, good ? length : 0) && good;
        *system_error = errno;
        return good ? K2V_OK : K2V_ERR_FILE_WRITE;
    }
    if (exists)
        close(fd);

    name = memory_resize(a, NULL, directory_length(target) + 40);
    if (name == NULL) {
        memory_release(a, target);
        *system_error = ENOMEM;
        return K2V_ERR_MEMORY;
    }
    good = replace_file(target, exists ? &old : NULL, text, length, name);
    *system_error = errno;
    memory_release(a, name);
    memory_release(a, target);
    if (good)
        return K2V_OK;
    if (*system_error == ENOENT || *system_error == EACCES || *system_error == EROFS)
        return open_status(*system_error);
    return K2V_ERR_FILE_WRITE;
}

k2v_status k2v_save_file(const k2v_doc *doc, const char *path, int *system_error)
{
    int error = 0;
    size_t length;
    char *text;
    k2v_status status;

    if (doc == NULL || path == NULL) {
        status = K2V_ERR_ARGUMENT;
        error = EINVAL;
    } else {
        status = k2v_write(doc, &text, &length);
        error = ENOMEM;
    }
    if (status == K2V_OK) {
        status = save_text(&doc->allocator, path, text, length, &error);
        k2v_free(text);
    }
    if (status != K2V_OK && system_error != NULL)
        *system_error = error;
    return status;
}
