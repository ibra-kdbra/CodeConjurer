#include "place.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- trust ---- */

static const char *why_untrusted_one(const char *path, bool last)
{
    struct stat status;
    if (lstat(path, &status) != 0)
        return formatted("%s: %s", path, reason(errno));
    if (status.st_uid != geteuid() && status.st_uid != 0)
        return formatted("%s belongs to another user", path);
    if ((status.st_mode & (S_IWGRP | S_IWOTH)) && (last || !(status.st_mode & S_ISVTX)))
        return formatted("other users can write to %s", path);
    return NULL;
}

static const char *why_untrusted_path(const char *path, bool may_be_shared)
{
    char *real = realpath(path, NULL);
    if (!real)
        return formatted("%s: %s", path, reason(errno));
    char *copy = keep_text(real);
    free(real);
    const char *why = why_untrusted_one(copy, !may_be_shared);
    while (!why && strcmp(copy, "/") != 0) {
        char *slash = strrchr(copy, '/');
        slash[slash == copy] = '\0';
        why = why_untrusted_one(copy, false);
    }
    return why;
}

const char *why_untrusted(const char *path)
{
    return why_untrusted_path(path, false);
}

const char *why_untrusted_above(const char *path)
{
    char *copy = keep_text(path);
    for (;;) {
        char *slash = strrchr(copy, '/');
        if (!slash)
            copy = keep_text(".");
        else
            slash[slash == copy] = '\0';
        struct stat status;
        if (stat(copy, &status) == 0) {
            if (!S_ISDIR(status.st_mode))
                return formatted("%s is not a directory", copy);
            return why_untrusted_path(copy, true);
        }
        if (errno != ENOENT)
            return formatted("%s: %s", copy, reason(errno));
        if (!slash || slash == copy)
            return formatted("%s: %s", path, reason(ENOENT));
    }
}

/* ---- the private directory ---- */

static char *current;
static int current_lock = -1;

static char *place_prefix(void)
{
    return formatted("c-%ju-build.", (uintmax_t)geteuid());
}

static void list_bases(struct list *bases)
{
    const char *chosen = getenv("TMPDIR");
    if (chosen && is_absolute(chosen))
        list_add(bases, chosen);
    list_add(bases, "/tmp");
    list_add(bases, "/var/tmp");
    list_add(bases, "/dev/shm");
}

bool has_little_space(const char *path)
{
    struct statvfs status;
    return statvfs(path, &status) == 0 && status.f_blocks &&
           (unsigned long long)status.f_bavail * status.f_frsize < 4ull << 20;
}

/* The lock gets its name only when it is held. So a lock that can be taken belongs to a call that has ended. */
static bool hold_place(const char *path, bool *can_run)
{
    char *draft = in_directory(path, "lock.new");
    int lock = open(draft, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0700);
    if (lock < 0)
        return false;
    *can_run = access(draft, X_OK) == 0; /* not if the file system is mounted without execution */
    if (flock(lock, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
        close(lock);
        return false;
    }
    if (rename(draft, in_directory(path, "lock")) != 0) {
        close(lock);
        return false;
    }
    current_lock = lock;
    return true;
}

static bool try_base(const char *base, struct place *place)
{
    struct stat status;
    if (stat(base, &status) != 0 || !S_ISDIR(status.st_mode) || why_untrusted_above(in_directory(base, "x")))
        return false;
    char *path = in_directory(base, joined(place_prefix(), "XXXXXX", NULL));
    if (!mkdtemp(path))
        return false;
    if (!hold_place(path, &place->can_run)) {
        remove_tree(path);
        return false;
    }
    place->path = path;
    return true;
}

/*
 * Waits until the clock of the file system has moved on. After that, a file with a change time up to `start` was
 * certainly not changed any more after this function returned.
 */
static void take_time(struct place *place)
{
    struct stat first, now;
    if (fstat(current_lock, &first) != 0)
        fail("cannot use %s: %s", place->path, reason(errno));
    futimens(current_lock, NULL);
    fstat(current_lock, &first);
    place->start = change_time(&first);
    for (int i = 0; i < 100; i++) {
        nanosleep(&(struct timespec){0, 1000000}, NULL);
        if (futimens(current_lock, NULL) != 0 || fstat(current_lock, &now) != 0)
            break;
        if (compare_times(change_time(&now), place->start) > 0)
            return;
    }
    /* The clock is a slow one: only older files are certain. */
    if (place->start.tv_nsec)
        place->start.tv_nsec--;
    else
        place->start = (struct timespec){place->start.tv_sec - 1, 999999999};
}

void enter_place(struct place *place)
{
    struct list bases = {0};
    list_bases(&bases);
    for (int demanding = 1; demanding >= 0; demanding--) {
        for (size_t i = 0; i < bases.count; i++) {
            if (demanding && has_little_space(bases.item[i]))
                continue;
            if (!try_base(bases.item[i], place))
                continue;
            if (demanding && !place->can_run) {
                remove_tree(place->path);
                close(current_lock);
                continue;
            }
            current = place->path;
            before_exit = leave_place;
            take_time(place);
            return;
        }
    }
    fail("cannot create a private temporary directory, neither in TMPDIR nor in /tmp or /var/tmp");
}

void leave_place(void)
{
    if (!current)
        return;
    before_exit = NULL;
    remove_tree(current);
    close(current_lock);
    current = NULL;
}

void leave_place_later(void)
{
    int channel[2];
    if (!current || pipe(channel) != 0)
        return;
    fcntl(channel[1], F_SETFD, FD_CLOEXEC);
    pid_t child = fork();
    if (child == 0) {
        /* A child of a child: the program must not find a child that it has not started. */
        pid_t helper = fork();
        if (helper != 0)
            _exit(helper < 0);
        sigset_t all;
        sigfillset(&all);
        sigprocmask(SIG_BLOCK, &all, NULL);
        setpgid(0, 0);
        for (int descriptor = 0; descriptor <= 2; descriptor++)
            close(descriptor);
        close(channel[1]);
        char byte;
        while (read(channel[0], &byte, 1) < 0 && errno == EINTR)
            ;
        remove_tree(current);
        _exit(0);
    }
    close(channel[0]);
    int status;
    while (child > 0 && waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    /* channel[1] stays open until this process becomes the program. */
}

void remove_old_places(void)
{
    struct list bases = {0};
    char *prefix = place_prefix();
    list_bases(&bases);
    for (size_t i = 0; i < bases.count; i++) {
        DIR *stream = opendir(bases.item[i]);
        if (!stream)
            continue;
        struct dirent *entry;
        while ((entry = readdir(stream))) {
            if (!starts_with(entry->d_name, prefix))
                continue;
            char *path = in_directory(bases.item[i], entry->d_name);
            struct stat status;
            if ((current && strcmp(path, current) == 0) || lstat(path, &status) != 0 || !S_ISDIR(status.st_mode) ||
                status.st_uid != geteuid())
                continue;
            int lock = open(in_directory(path, "lock"), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
            if (lock >= 0) {
                if (flock(lock, LOCK_EX | LOCK_NB) == 0)
                    remove_tree(path);
                close(lock);
            } else if (errno == ENOENT && status.st_mtime + 60 < time(NULL)) {
                remove_tree(path); /* killed before it had its lock */
            }
        }
        closedir(stream);
    }
}
