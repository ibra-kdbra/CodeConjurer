#define _POSIX_C_SOURCE 200809L
#include "save.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_LINKS 40 /* symbolic links to follow, as Linux does */
#define MAX_NAME_TRIES 100

/* ---- Interruption ---- */

/* The new file, as long as it is not complete. */
static const char *volatile unfinished;

static void remove_unfinished(int number)
{
    if (unfinished != NULL)
        unlink(unfinished);
    raise(number); /* it now has its usual effect */
}

static void watch_signals(void)
{
    static const int numbers[] = {
        SIGHUP, SIGINT, SIGTERM,
#ifdef SIGXFSZ
        SIGXFSZ, /* the file is larger than the user may write */
#endif
    };
    struct sigaction ours, before;
    size_t i;

    memset(&ours, 0, sizeof ours);
    ours.sa_handler = remove_unfinished;
    ours.sa_flags = SA_RESETHAND;
    sigemptyset(&ours.sa_mask);
    for (i = 0; i < sizeof numbers / sizeof numbers[0]; i++) {
        /* What the caller ignores, as nohup does, stays ignored. */
        if (sigaction(numbers[i], NULL, &before) == 0 && before.sa_handler != SIG_IGN)
            sigaction(numbers[i], &ours, NULL);
    }
}

/* ---- Names ---- */

static bool same_file(const char *path, const struct stat *file)
{
    struct stat found;

    return stat(path, &found) == 0 && found.st_dev == file->st_dev && found.st_ino == file->st_ino;
}

/* Length of the directory part of path, with its final slash. */
static size_t directory_length(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash == NULL ? 0 : (size_t)(slash - path) + 1;
}

/* The file that path stands for after following symbolic links. It need not
 * exist yet. The result is a new block. */
static char *resolve_links(const char *path)
{
    char *current = strdup(path);
    int links;

    for (links = 0; current != NULL && links <= MAX_LINKS; links++) {
        char target[PATH_MAX], *next;
        ssize_t length = readlink(current, target, sizeof target);
        size_t directory;

        if (length < 0)
            return current; /* not a link, or nothing there */
        if ((size_t)length == sizeof target) {
            free(current);
            errno = ENAMETOOLONG;
            return NULL;
        }
        directory = length > 0 && target[0] == '/' ? 0 : directory_length(current);
        next = malloc(directory + (size_t)length + 1);
        if (next != NULL) {
            memcpy(next, current, directory);
            memcpy(next + directory, target, (size_t)length);
            next[directory + (size_t)length] = '\0';
        }
        free(current);
        current = next;
    }
    if (current != NULL)
        errno = ELOOP;
    free(current);
    return NULL;
}

/* ---- Opening ---- */

/* Creates the new file beside file->target. Returns the descriptor or -1. */
static int create_beside(saved_file *file)
{
    size_t directory = directory_length(file->target), size = directory + 40;
    sigset_t all, before;
    int attempt, error, fd = -1;

    file->name = malloc(size);
    if (file->name == NULL)
        return -1;
    memcpy(file->name, file->target, directory);
    watch_signals();
    /* No signal may come between creating the file and remembering it. */
    sigfillset(&all);
    sigprocmask(SIG_SETMASK, &all, &before);
    for (attempt = 0; fd < 0 && attempt < MAX_NAME_TRIES; attempt++) {
        snprintf(file->name + directory, size - directory, ".tok-%lx-%d",
                 (unsigned long)getpid(), attempt);
        /* The copy of an existing file is private until it gets its rights. */
        fd = open(file->name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                  file->exists ? 0600 : 0666);
        if (fd < 0 && errno != EEXIST && errno != EINTR)
            break;
    }
    if (fd >= 0)
        unfinished = file->name;
    error = errno;
    sigprocmask(SIG_SETMASK, &before, NULL);
    errno = error;
    return fd;
}

/* Forgets the new file and frees the names. Keeps errno. */
static void discard(saved_file *file)
{
    int error = errno;

    if (unfinished != NULL) {
        unlink(unfinished);
        unfinished = NULL;
    }
    free(file->name);
    free(file->target);
    file->name = file->target = NULL;
    errno = error;
}

static bool use_descriptor(saved_file *file, int fd)
{
    int error;

    file->stream = fd < 0 ? NULL : fdopen(fd, "wb");
    if (file->stream != NULL)
        return true;
    error = errno;
    if (fd >= 0)
        close(fd);
    errno = error;
    discard(file);
    return false;
}

bool save_open(saved_file *file, const char *path)
{
    int fd, error;

    *file = (saved_file){ 0 };
    /* Opening for writing without truncation asks the system whether we may
     * change the file. Renaming over it would not ask. */
    do
        fd = open(path, O_WRONLY | O_CLOEXEC | O_NOCTTY);
    while (fd < 0 && errno == EINTR);
    if (fd < 0 && (errno != ENOENT || path[0] == '\0'))
        return false;
    file->exists = fd >= 0;
    if (file->exists && fstat(fd, &file->old) != 0) {
        error = errno;
        close(fd);
        errno = error;
        return false;
    }
    if (file->exists && !S_ISREG(file->old.st_mode))
        return use_descriptor(file, fd); /* a device or a pipe cannot be replaced */
    if (file->exists && (file->old.st_mode & 0222) == 0) {
        /* Root may write to it all the same, but it is meant to stay. */
        close(fd);
        errno = EACCES;
        return false;
    }

    file->target = resolve_links(path);
    if (file->target != NULL && file->exists && !same_file(file->target, &file->old)) {
        /* An open file without a name, reached through something like
         * /dev/fd/3: there is nothing to rename over. */
        discard(file);
        if (ftruncate(fd, 0) == 0)
            return use_descriptor(file, fd);
    }
    error = errno;
    if (file->exists)
        close(fd);
    errno = error;
    return file->target != NULL && use_descriptor(file, create_beside(file));
}

/* ---- Closing ---- */

/* Gives a new file the owner, group and permission bits of the old one as far
 * as the system allows it. */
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

bool save_close(saved_file *file, bool good)
{
    int fd = fileno(file->stream), error;

    if (good)
        good = fflush(file->stream) == 0;
    if (good && file->target != NULL)
        good = (!file->exists || keep_rights(fd, &file->old)) && fsync(fd) == 0;
    error = errno;
    if (fclose(file->stream) != 0 && good) {
        good = false;
        error = errno;
    }
    file->stream = NULL;
    if (good && file->target != NULL) {
        good = rename(file->name, file->target) == 0;
        if (good)
            unfinished = NULL;
        else
            error = errno;
    }
    errno = error;
    discard(file);
    return good;
}
