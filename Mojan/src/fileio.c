#include "fileio.h"

#include "mem.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_NOCTTY
#define O_NOCTTY 0
#endif

/* ---- system calls --------------------------------------------------------------------------- */

static int real_open(const char *path, int flags, mode_t mode)
{
    return open(path, flags, mode);
}

static int real_stat(const char *path, struct stat *st)
{
    return stat(path, st);
}

static int real_fstat(int fd, struct stat *st)
{
    return fstat(fd, st);
}

static int real_allocate(int fd, off_t from, off_t len)
{
#if defined(__APPLE__) || defined(__OpenBSD__)
    (void)fd, (void)from, (void)len;
    return EOPNOTSUPP;
#else
    return posix_fallocate(fd, from, len);
#endif
}

const struct system_calls real_calls = {
    real_open, read,  write,  fsync, close, real_fstat, real_stat, access,
    rename,    link,  unlink, fchmod, fchown, ftruncate, real_allocate, readlink,
};
const struct system_calls *sys = &real_calls;

/* A signal may interrupt a call before it has done anything. */
#define AGAIN(result, call)                                                                        \
    do {                                                                                           \
        (result) = (call);                                                                         \
    } while ((result) < 0 && errno == EINTR)

static int open_file(const char *path, int flags, mode_t mode)
{
    int fd;

    AGAIN(fd, sys->open(path, flags | O_CLOEXEC | O_NOCTTY, mode));
    return fd;
}

/* ---- hash and look of a file ----------------------------------------------------------------- */

#define HASH_START 14695981039346656037ull

static uint64_t hash_more(uint64_t h, const char *s, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ull;
    return h;
}

static struct file_look look_of(const struct stat *st)
{
    struct file_look l;

    memset(&l, 0, sizeof l);
    l.exists = true;
    l.dev = st->st_dev;
    l.ino = st->st_ino;
    l.size = st->st_size;
#if defined(__APPLE__)
    l.mtime = (int64_t)st->st_mtimespec.tv_sec * 1000000000 + st->st_mtimespec.tv_nsec;
    l.ctime = (int64_t)st->st_ctimespec.tv_sec * 1000000000 + st->st_ctimespec.tv_nsec;
#else
    l.mtime = (int64_t)st->st_mtim.tv_sec * 1000000000 + st->st_mtim.tv_nsec;
    l.ctime = (int64_t)st->st_ctim.tv_sec * 1000000000 + st->st_ctim.tv_nsec;
#endif
    return l;
}

static bool looks_same(const struct file_look *a, const struct file_look *b)
{
    if (!a->exists || !b->exists)
        return a->exists == b->exists;
    return a->dev == b->dev && a->ino == b->ino && a->size == b->size && a->mtime == b->mtime &&
           a->ctime == b->ctime;
}

/* ---- reading --------------------------------------------------------------------------------- */

/* So much of a path is shown in messages. */
#define PATH_SHOWN 400

static bool explain(char reason[REASON_SIZE], const char *path, const char *why)
{
    snprintf(reason, REASON_SIZE, "%.*s: %s", PATH_SHOWN, path, why);
    return false;
}

static const char *kind_of(mode_t mode)
{
    if (S_ISDIR(mode))
        return "is a directory";
    if (S_ISCHR(mode) || S_ISBLK(mode))
        return "is a device, not a text file";
    if (S_ISFIFO(mode))
        return "is a pipe, not a text file";
    if (S_ISSOCK(mode))
        return "is a socket, not a text file";
    return "is not an ordinary file";
}

static void close_quietly(int fd)
{
    int saved = errno;

    sys->close(fd);
    errno = saved;
}

bool file_read(const char *path, char **block, size_t *n, struct file_look *look, bool *missing,
               char reason[REASON_SIZE])
{
    struct stat st;
    char *buf = NULL, *less;
    size_t room = 0, len = 0;
    int fd;

    memset(look, 0, sizeof *look);
    *missing = false;
    /* Without waiting, or a pipe would block here. */
    fd = open_file(path, O_RDONLY | O_NONBLOCK, 0);
    if (fd < 0) {
        /* A link that points to nothing is a new file as well. */
        *missing = errno == ENOENT;
        return explain(reason, path, strerror(errno));
    }
    if (sys->fstat(fd, &st) != 0) {
        explain(reason, path, strerror(errno));
        close_quietly(fd);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        close_quietly(fd);
        return explain(reason, path, kind_of(st.st_mode));
    }
    *look = look_of(&st);
    if (st.st_size > 0 && (uintmax_t)st.st_size < SIZE_MAX / 2)
        room = (size_t)st.st_size;
    room++; /* so that the end is seen without another allocation */
    if (st.st_size < 0 || (uintmax_t)st.st_size >= SIZE_MAX / 2 || !(buf = mem_alloc(room))) {
        close_quietly(fd);
        return explain(reason, path, "not enough memory for this file");
    }
    for (;;) {
        ssize_t got;
        if (len == room && !mem_reserve(&buf, &room, room + 65536, 1)) {
            mem_free(buf);
            close_quietly(fd);
            return explain(reason, path, "not enough memory for this file");
        }
        AGAIN(got, sys->read(fd, buf + len, room - len));
        if (got < 0) {
            explain(reason, path, strerror(errno));
            mem_free(buf);
            close_quietly(fd);
            return false;
        }
        if (got == 0)
            break;
        len += (size_t)got;
    }
    close_quietly(fd);
    look->hash = hash_more(HASH_START, buf, len);
    look->size = (off_t)len;
    if (room > len + 65536 && (less = mem_resize(buf, len)) != NULL)
        buf = less;
    *block = buf;
    *n = len;
    return true;
}

bool file_is_protected(const char *path)
{
    return sys->access(path, W_OK) != 0 && errno != ENOENT;
}

/* Hash of the content of a file now, to see whether it is still the one that is known. */
static bool file_hash(const char *path, uint64_t *hash)
{
    char buf[65536];
    ssize_t got;
    int fd = open_file(path, O_RDONLY | O_NONBLOCK, 0);

    if (fd < 0)
        return false;
    *hash = HASH_START;
    for (;;) {
        AGAIN(got, sys->read(fd, buf, sizeof buf));
        if (got <= 0)
            break;
        *hash = hash_more(*hash, buf, (size_t)got);
    }
    close_quietly(fd);
    return got == 0;
}

/* ---- writing --------------------------------------------------------------------------------- */

static bool write_all(int fd, const char *s, size_t n)
{
    while (n > 0) {
        ssize_t put;
        AGAIN(put, sys->write(fd, s, n));
        if (put <= 0) {
            if (put == 0)
                errno = EIO;
            return false;
        }
        s += put;
        n -= (size_t)put;
    }
    return true;
}

struct writer {
    int fd;
    char *buf; /* of BUFFER bytes */
    size_t used;
    const char *run; /* bytes that lie in one piece in memory and wait to be written */
    size_t run_len;
    size_t bytes;
    uint64_t hash;
    bool hashing;
};

#define BUFFER 65536

static bool flush_buffer(struct writer *w)
{
    size_t n = w->used;

    w->used = 0;
    return n == 0 || write_all(w->fd, w->buf, n);
}

static bool flush_run(struct writer *w)
{
    const char *s = w->run;
    size_t n = w->run_len;

    w->run = NULL;
    w->run_len = 0;
    if (n == 0)
        return true;
    if (w->hashing)
        w->hash = hash_more(w->hash, s, n);
    w->bytes += n;
    if (n >= BUFFER / 2)
        return flush_buffer(w) && write_all(w->fd, s, n);
    if (w->used + n > BUFFER && !flush_buffer(w))
        return false;
    memcpy(w->buf + w->used, s, n);
    w->used += n;
    return true;
}

static bool put(struct writer *w, const char *s, size_t n)
{
    if (n == 0)
        return true;
    if (w->run && w->run + w->run_len == s) {
        w->run_len += n;
        return true;
    }
    if (!flush_run(w))
        return false;
    w->run = s;
    w->run_len = n;
    return true;
}

static bool write_content(struct writer *w, const struct content *c)
{
    size_t i;

    if (!put(w, c->head, strlen(c->head)))
        return false;
    for (i = 0; i < c->text->count; i++) {
        const struct line *l = text_line(c->text, i);
        if (!put(w, l->s, l->len))
            return false;
    }
    return put(w, c->tail, strlen(c->tail)) && flush_run(w) && flush_buffer(w);
}

/* ---- saving ---------------------------------------------------------------------------------- */

static bool failed(struct save_job *job, const char *path, const char *doing)
{
    int e = errno;
    const char *why = e == EFBIG ? "file larger than the limit for this process" : strerror(e);

    snprintf(job->reason, sizeof job->reason, "%.*s: %s%s%s", PATH_SHOWN, path, doing,
             *doing ? ": " : "", why);
    errno = e;
    return false;
}

#define UNSURE "written, but the disk did not confirm it"

static size_t dir_length(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash ? (size_t)(slash - path) + 1 : 0;
}

static uint64_t random_number(void)
{
    static uint64_t state;
    struct timespec now;
    uint64_t z;

    clock_gettime(CLOCK_REALTIME, &now);
    state += (uint64_t)now.tv_nsec * 6364136223846793005ull + (uint64_t)now.tv_sec +
             ((uint64_t)getpid() << 32) + 0x9e3779b97f4a7c15ull;
    z = state;
    z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ z >> 27) * 0x94d049bb133111ebull;
    return z ^ z >> 31;
}

/* Creates a new file in the directory of `target`. O_EXCL makes sure that it is really new and
 * no link that somebody else has put there. */
static int open_temporary(const char *target, char *name, size_t size)
{
    size_t dir = dir_length(target);
    int tries, fd = -1;

    if (dir + sizeof ".mojan-0123456789abcdef" > size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(name, target, dir);
    for (tries = 0; tries < 100; tries++) {
        snprintf(name + dir, size - dir, ".mojan-%016llx", (unsigned long long)random_number());
        fd = open_file(name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    return fd;
}

/* Access lists, labels and other attributes, as far as they may be set. */
static void copy_attributes(const char *from, int to, mode_t mode)
{
#ifdef __linux__
    static char names[65536], value[65536]; /* there are no longer ones */
    char *name;
    ssize_t len = listxattr(from, names, sizeof names);

    for (name = names; len > 0 && name < names + len; name += strlen(name) + 1) {
        ssize_t n;
        if (strcmp(name, "security.capability") == 0 || strcmp(name, "security.ima") == 0 ||
            strcmp(name, "security.evm") == 0)
            continue; /* belong to the old content */
        n = getxattr(from, name, value, sizeof value);
        if (n < 0)
            continue;
        if (fsetxattr(to, name, value, (size_t)n, 0) != 0 &&
            strcmp(name, "system.posix_acl_access") == 0)
            /* The bits for the group are those of the list: without it they would give more
             * rights to the group than before. */
            sys->fchmod(to, mode & ~(mode_t)070);
    }
#else
    (void)from, (void)to, (void)mode;
#endif
}

/* Gives the new file the owner and the rights of the old one. */
static bool copy_rights(int fd, const char *old, const struct stat *st)
{
    mode_t mode = st->st_mode & 07777;
    struct stat now;
    int r;

    if (sys->fstat(fd, &now) != 0)
        return false;
    if (now.st_uid != st->st_uid || now.st_gid != st->st_gid) {
        AGAIN(r, sys->fchown(fd, st->st_uid, st->st_gid));
        if (r != 0) {
            mode &= ~(mode_t)06000; /* no program may run under a wrong name */
            AGAIN(r, sys->fchown(fd, (uid_t)-1, st->st_gid));
            if (r != 0)
                mode &= ~(mode_t)070 | (mode & 07) << 3; /* another group than before */
        }
    }
    AGAIN(r, sys->fchmod(fd, mode));
    if (r != 0 && (sys->fstat(fd, &now) != 0 || ((now.st_mode ^ mode) & 0777)))
        return false;
    copy_attributes(old, fd, mode);
    return true;
}

static mode_t mode_of_new_file(void)
{
    mode_t mask = umask(077);

    umask(mask);
    return 0666 & ~mask;
}

static bool flush_file(int fd)
{
    int r;

    AGAIN(r, sys->fsync(fd));
    /* Some file systems cannot do it; there is nothing more to be done then. */
    return r == 0 || errno == EINVAL || errno == ENOTSUP;
}

static bool flush_directory(const char *file)
{
    char dir[PATH_MAX];
    size_t n = dir_length(file);
    int fd;
    bool ok;

    if (n >= sizeof dir)
        return true;
    memcpy(dir, n ? file : ".", n ? n : 1);
    dir[n ? n : 1] = '\0';
    fd = open_file(dir, O_RDONLY, 0);
    if (fd < 0)
        return true; /* a directory may be writable but not readable */
    ok = flush_file(fd) || errno == EBADF || errno == EACCES;
    close_quietly(fd);
    return ok;
}

static bool close_file(int fd)
{
    /* Linux closes the file also when it reports an interruption. */
    return sys->close(fd) == 0 || errno == EINTR;
}

/* Writes the content to the open new file and closes it in any case. */
static bool fill(struct save_job *job, int fd, const char *old, const struct stat *st)
{
    struct writer w;
    bool ok;

    memset(&w, 0, sizeof w);
    w.fd = fd;
    w.hash = HASH_START;
    w.hashing = true;
    w.buf = mem_alloc(BUFFER);
    if (!w.buf) {
        close_quietly(fd);
        errno = ENOMEM;
        return false;
    }
    ok = write_content(&w, &job->content);
    mem_free(w.buf);
    job->bytes = w.bytes;
    job->look.hash = w.hash;
    if (ok && old)
        ok = copy_rights(fd, old, st);
    else if (ok)
        /* Some file systems have fixed rights and refuse this. */
        ok = sys->fchmod(fd, mode_of_new_file()) == 0 || errno == EPERM || errno == ENOTSUP ||
             errno == ENOSYS;
    ok = ok && flush_file(fd);
    if (!ok) {
        close_quietly(fd);
        return false;
    }
    return close_file(fd);
}

static void remove_quietly(const char *path)
{
    int saved = errno;

    sys->unlink(path);
    errno = saved;
}

static const char *safety_copy(const char *path, const struct content *content);

/* Overwrites the file itself. This is needed when the file has other names or when nothing can be
 * created next to it. The new text is on the disk elsewhere before the first byte changes (or the
 * user has agreed to go without that), and the old content is put back if anything fails. */
static enum save_result save_in_place(struct save_job *job, const char *target,
                                      const struct stat *st)
{
    struct writer w;
    struct file_look look;
    struct stat now;
    char *old = NULL;
    const char *copy = NULL;
    size_t old_len = 0, bytes;
    bool missing, ok, grown = false;
    char why[REASON_SIZE];
    int fd, e;

    if (!file_read(target, &old, &old_len, &look, &missing, why)) {
        /* The user knows the file by another name than the one behind all links. */
        size_t skip = strlen(target) < PATH_SHOWN ? strlen(target) : PATH_SHOWN;
        snprintf(job->reason, sizeof job->reason, "%.*s%.100s", PATH_SHOWN, job->path, why + skip);
        return SAVE_FAILED;
    }
    AGAIN(fd, sys->open(target, O_WRONLY | O_CLOEXEC | O_NOCTTY, 0));
    if (fd < 0) {
        failed(job, job->path, "");
        mem_free(old);
        return SAVE_FAILED;
    }
    bytes = strlen(job->content.head) + job->content.text->bytes + strlen(job->content.tail);
    memset(&w, 0, sizeof w);
    w.fd = fd;
    w.hash = HASH_START;
    w.hashing = true;
    w.buf = mem_alloc(BUFFER);
    /* Next to the name that the user knows: there the next start looks for it. */
    copy = safety_copy(job->path, &job->content);
    e = copy ? 0 : errno;
    if (!w.buf) {
        e = ENOMEM;
    } else if (e == EACCES || e == EROFS || e == EPERM || e == ENOENT) {
        /* No directory takes a copy. The space for the file itself is a different matter. */
        if (!job->risk) {
            close_quietly(fd);
            mem_free(w.buf);
            mem_free(old);
            return SAVE_WOULD_RISK;
        }
        e = 0;
    }
    /* Reading the old content and writing the copy took a while. */
    if (!e && sys->fstat(fd, &now) != 0)
        e = errno;
    if (!e) {
        struct file_look before = look_of(st);
        job->look = look_of(&now);
        if (!looks_same(&before, &job->look)) {
            close_quietly(fd);
            if (copy)
                remove_quietly(copy);
            mem_free(w.buf);
            mem_free(old);
            return job->own_name ? SAVE_WOULD_LOSE : SAVE_WOULD_REPLACE;
        }
    }
    if (!e && bytes > old_len) {
        do
            e = sys->allocate(fd, (off_t)old_len, (off_t)(bytes - old_len));
        while (e == EINTR);
        grown = true;
        if (e == EOPNOTSUPP || e == EINVAL || e == ENOSYS)
            e = 0; /* this file system cannot reserve space */
    }
    ok = e == 0;
    if (!ok)
        errno = e;
    if (ok) {
        ok = write_content(&w, &job->content);
        if (ok && bytes < old_len) {
            int r;
            AGAIN(r, sys->ftruncate(fd, (off_t)bytes));
            ok = r == 0;
        }
        ok = ok && flush_file(fd);
        if (!ok) {
            /* Back to what was there. The space for it has been in use before. */
            int r;
            bool back;
            e = errno;
            back = lseek(fd, 0, SEEK_SET) == 0 && write_all(fd, old, old_len);
            AGAIN(r, sys->ftruncate(fd, (off_t)old_len));
            if (!back || r != 0) {
                job->damaged = true;
                snprintf(job->copy, sizeof job->copy, "%.*s", (int)sizeof job->copy - 1,
                         copy ? copy : "");
                copy = NULL;
            }
            flush_file(fd);
            errno = e;
        }
    } else if (grown) {
        int r;
        AGAIN(r, sys->ftruncate(fd, (off_t)old_len));
        errno = e;
    }
    if (!ok) {
        close_quietly(fd);
        failed(job, job->path, "");
    } else if (!close_file(fd)) {
        failed(job, job->path, UNSURE);
        job->unsure = true;
    }
    if (copy)
        remove_quietly(copy);
    job->bytes = w.bytes;
    job->look.hash = ok ? w.hash : look.hash;
    job->touched = true;
    mem_free(w.buf);
    mem_free(old);
    return ok && !job->unsure ? SAVED : SAVE_FAILED;
}

/* Finds the file behind links, which may not exist yet. Links to directories in the path do no
 * harm and stay. */
static bool resolve(struct save_job *job, char target[PATH_MAX])
{
    char next[PATH_MAX];
    int hops;

    errno = ENAMETOOLONG;
    if (strlen(job->path) >= PATH_MAX)
        return failed(job, job->path, "");
    strcpy(target, job->path);
    for (hops = 0; hops < 40; hops++) {
        ssize_t n = sys->readlink(target, next, sizeof next - 1);
        size_t dir;
        if (n < 0)
            return errno == EINVAL || errno == ENOENT || failed(job, job->path, "");
        next[n] = '\0';
        dir = next[0] == '/' ? 0 : dir_length(target);
        errno = ENAMETOOLONG;
        if (dir + (size_t)n >= PATH_MAX)
            return failed(job, job->path, "");
        memcpy(target + dir, next, (size_t)n + 1);
    }
    errno = ELOOP;
    return failed(job, job->path, "");
}

/* May the file that is there now be replaced? */
static enum save_result check_target(struct save_job *job, const char *target,
                                     const struct stat *st, bool exists)
{
    struct file_look now;
    uint64_t hash;
    bool same_file;

    memset(&now, 0, sizeof now);
    if (!exists)
        return SAVED;
    now = look_of(st);
    if (job->allowed && looks_same(&now, job->allowed))
        return SAVED;
    same_file = job->known && job->known->exists && now.dev == job->known->dev &&
                now.ino == job->known->ino;
    if (job->known && looks_same(&now, job->known))
        return SAVED;
    if (!job->own_name && !same_file) {
        job->look = now;
        return SAVE_WOULD_REPLACE;
    }
    /* Only the times or the place on the disk may be new, for example after a restored backup. */
    if (job->known && job->known->exists && now.size == job->known->size &&
        file_hash(target, &hash) && hash == job->known->hash)
        return SAVED;
    job->look = now;
    return SAVE_WOULD_LOSE;
}

static bool stat_target(const char *target, struct stat *st, bool *exists)
{
    if (sys->stat(target, st) == 0) {
        *exists = true;
        return true;
    }
    *exists = false;
    return errno == ENOENT;
}

static void take_look(struct save_job *job, const char *target)
{
    uint64_t hash = job->look.hash;
    struct stat st;

    memset(&job->look, 0, sizeof job->look);
    if (sys->stat(target, &st) == 0)
        job->look = look_of(&st);
    job->look.hash = hash;
}

enum save_result file_save(struct save_job *job)
{
    char target[PATH_MAX], temporary[PATH_MAX + 32];
    struct stat st;
    enum save_result verdict;
    bool exists, in_place, moved;
    int fd;

    job->reason[0] = job->copy[0] = '\0';
    job->touched = job->damaged = job->unsure = false;
    job->bytes = 0;
    if (!resolve(job, target))
        return SAVE_FAILED;
    if (!stat_target(target, &st, &exists)) {
        failed(job, job->path, "");
        return SAVE_FAILED;
    }
    if (exists && !S_ISREG(st.st_mode)) {
        explain(job->reason, job->path, kind_of(st.st_mode));
        return SAVE_FAILED;
    }
    /* A new file could take its place even without the right to write to it. */
    if (exists && sys->access(target, W_OK) != 0) {
        failed(job, job->path, "");
        return SAVE_FAILED;
    }
    verdict = check_target(job, target, &st, exists);
    if (verdict != SAVED)
        return verdict;

    in_place = exists && st.st_nlink > 1;
    if (!in_place) {
        fd = open_temporary(target, temporary, sizeof temporary);
        if (fd < 0) {
            if (!exists || (errno != EACCES && errno != EPERM && errno != EROFS)) {
                failed(job, job->path, exists ? "cannot create a file next to it" : "");
                return SAVE_FAILED;
            }
            in_place = true;
        }
    }
    if (!in_place) {
        if (!fill(job, fd, exists ? target : NULL, &st)) {
            failed(job, job->path, "");
            remove_quietly(temporary);
            /* Without a way to give the new file the rights of the old one, the old one stays. */
            if (!exists || (errno != EPERM && errno != ENOTSUP))
                return SAVE_FAILED;
            in_place = true;
        }
    }
    if (!in_place) {
        struct stat now;
        bool still;
        /* Writing took a while: look again before the old file goes. */
        if (!stat_target(target, &now, &still)) {
            failed(job, job->path, "");
            remove_quietly(temporary);
            return SAVE_FAILED;
        }
        if (still) {
            struct file_look before = look_of(&st), after = look_of(&now);
            if (!exists || !looks_same(&before, &after)) {
                remove_quietly(temporary);
                job->look = after;
                return job->own_name ? SAVE_WOULD_LOSE : SAVE_WOULD_REPLACE;
            }
        }
        if (!still && sys->link(temporary, target) == 0) {
            /* This way a file that appears at the last moment is not replaced. */
            remove_quietly(temporary);
            moved = true;
        } else if (!still && errno == EEXIST) {
            remove_quietly(temporary);
            if (sys->stat(target, &now) == 0)
                job->look = look_of(&now);
            return job->own_name ? SAVE_WOULD_LOSE : SAVE_WOULD_REPLACE;
        } else {
            moved = sys->rename(temporary, target) == 0;
        }
        if (moved) {
            take_look(job, target);
            job->touched = true;
            if (!flush_directory(target)) {
                failed(job, job->path, UNSURE);
                job->unsure = true;
                return SAVE_FAILED;
            }
            return SAVED;
        }
        /* A mounted file, or one of another owner in a directory like /tmp. */
        in_place = exists && (errno == EBUSY || errno == EPERM || errno == EACCES);
        if (!in_place)
            failed(job, job->path, "");
        remove_quietly(temporary);
        if (!in_place)
            return SAVE_FAILED;
    }
    verdict = save_in_place(job, target, &st);
    if (verdict != SAVE_FAILED || job->touched)
        take_look(job, target);
    return verdict;
}

/* ---- rescue ---------------------------------------------------------------------------------- */

#define PLACES 3    /* next to the file, home directory, directory for temporary files */
#define NUMBERS 100 /* so many names are tried in each of them */

static char rescue_dirs[PLACES - 1][PATH_MAX];
static char rescue_name[PATH_MAX + NAME_MAX + 32];

static void keep_dir(char out[PATH_MAX], const char *dir)
{
    size_t n = dir ? strlen(dir) : 0;

    out[0] = '\0';
    if (n == 0 || n + 2 > PATH_MAX || dir[0] != '/')
        return;
    memcpy(out, dir, n + 1);
    if (dir[n - 1] != '/')
        memcpy(out + n, "/", 2);
}

void file_rescue_prepare(void)
{
    const char *tmp = getenv("TMPDIR");

    keep_dir(rescue_dirs[0], getenv("HOME"));
    keep_dir(rescue_dirs[1], tmp && tmp[0] == '/' ? tmp : "/tmp");
}

/* Builds the name number `number` of place `place`; false if there is no such place. */
static bool rescue_path(const char *path, int place, int number)
{
    size_t dir = path ? dir_length(path) : 0, base, n = 0;
    const char *name = path && path[dir] ? path + dir : "mojan";
    char *out = rescue_name;

    base = strlen(name);
    if (base > NAME_MAX - 8)
        base = NAME_MAX - 8; /* also leaves room for ".save.99" */
    if (place == 0) {
        if (dir >= PATH_MAX)
            return false;
        if (dir)
            memcpy(out, path, dir);
        n = dir;
    } else {
        n = strlen(rescue_dirs[place - 1]);
        if (n == 0)
            return false;
        memcpy(out, rescue_dirs[place - 1], n);
    }
    memcpy(out + n, name, base);
    n += base;
    memcpy(out + n, ".save", 6);
    n += 5;
    if (number) {
        out[n++] = '.';
        if (number > 9)
            out[n++] = (char)('0' + number / 10);
        out[n++] = (char)('0' + number % 10);
        out[n] = '\0';
    }
    return true;
}

/* Writes the text to the open new file and closes it in any case. */
static bool write_rescue(int fd, const struct content *content, bool flush)
{
    static char buffer[BUFFER];
    struct writer w;

    memset(&w, 0, sizeof w);
    w.fd = fd;
    w.buf = buffer;
    if (write_content(&w, content) && (!flush || flush_file(fd)))
        return close_file(fd);
    close_quietly(fd);
    return false;
}

static int open_new(const char *path)
{
    return open_file(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
}

const char *file_rescue(const char *path, const struct content *content)
{
    int place, number, reason = 0;

    for (place = 0; place < PLACES; place++) {
        for (number = 0; number < NUMBERS; number++) {
            int fd;
            if (!rescue_path(path, place, number))
                break;
            fd = open_new(rescue_name);
            if (fd < 0 && errno == EEXIST)
                continue;
            if (fd >= 0 && write_rescue(fd, content, false))
                return rescue_name;
            reason = reason ? reason : errno;
            if (fd >= 0)
                sys->unlink(rescue_name);
            break;
        }
    }
    errno = reason ? reason : EEXIST;
    return NULL;
}

/* Gives the file `from` the first free name of a place. Nothing is ever replaced. */
static bool name_copy(const char *from, const char *path, int place)
{
    int number, fd;

    for (number = 0; number < NUMBERS; number++) {
        rescue_path(path, place, number);
        if (sys->link(from, rescue_name) == 0) {
            remove_quietly(from);
            return true;
        }
        if (errno == EEXIST)
            continue;
        /* No hard links here: an empty file keeps the name free until the other one takes it. */
        fd = open_new(rescue_name);
        if (fd < 0 && errno == EEXIST)
            continue;
        if (fd < 0)
            return false;
        close_quietly(fd);
        if (sys->rename(from, rescue_name) == 0)
            return true;
        remove_quietly(rescue_name);
        return false;
    }
    errno = EEXIST;
    return false;
}

/* The copy for save_in_place(). It gets its name NAME.save when it is complete and on the disk, so
 * that nobody ever takes a part of the text for the whole. Returns the name, or NULL with the
 * reason in errno. */
static const char *safety_copy(const char *path, const struct content *content)
{
    char temporary[PATH_MAX + 32];
    int place, reason = 0;

    for (place = 0; place < PLACES; place++) {
        int fd;
        if (!rescue_path(path, place, 0))
            continue;
        fd = open_temporary(rescue_name, temporary, sizeof temporary);
        if (fd >= 0) {
            if (write_rescue(fd, content, true) && name_copy(temporary, path, place)) {
                if (flush_directory(rescue_name))
                    return rescue_name;
                remove_quietly(rescue_name);
            } else {
                remove_quietly(temporary);
            }
        }
        reason = reason ? reason : errno;
    }
    errno = reason ? reason : ENOENT;
    return NULL;
}

const char *file_find_rescued(const char *path)
{
    int place, number;

    for (place = 0; place < PLACES; place++) {
        int newest = -1;
        int64_t time = 0;
        for (number = 0; number < NUMBERS && rescue_path(path, place, number); number++) {
            struct stat st;
            if (lstat(rescue_name, &st) != 0) {
                if (number)
                    break;
                continue; /* the first one may have been removed */
            }
            if (S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                (newest < 0 || look_of(&st).mtime >= time)) {
                newest = number;
                time = look_of(&st).mtime;
            }
        }
        if (newest >= 0 && rescue_path(path, place, newest))
            return rescue_name;
    }
    return NULL;
}
