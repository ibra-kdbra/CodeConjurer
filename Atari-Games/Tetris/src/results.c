#include "results.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char heading[] = "tetris results 1";
static const char four_columns_tag[] = "four-columns";

enum {
    LINE_BYTES = 1024,
    FILE_BYTES_MAX = 1024 * 1024,
    LOCK_SECONDS = 5
};

__attribute__((format(printf, 2, 3)))
static bool fail(char *message, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(message, MESSAGE_BYTES, format, arguments);
    va_end(arguments);
    return false;
}

/* ---- names and dates ---- */

/* Length of the UTF-8 character at `text`, or 0 if the bytes are not valid or a control character. */
static int printable_length(const unsigned char *text)
{
    if (text[0] < 0x80)
        return text[0] >= 0x20 && text[0] != 0x7F ? 1 : 0;
    int length;
    unsigned code;
    if ((text[0] & 0xE0) == 0xC0) {
        length = 2;
        code = text[0] & 0x1Fu;
    } else if ((text[0] & 0xF0) == 0xE0) {
        length = 3;
        code = text[0] & 0x0Fu;
    } else if ((text[0] & 0xF8) == 0xF0) {
        length = 4;
        code = text[0] & 0x07u;
    } else {
        return 0;
    }
    for (int i = 1; i < length; i++) {
        if ((text[i] & 0xC0) != 0x80)
            return 0;
        code = code << 6 | (text[i] & 0x3Fu);
    }
    static const unsigned smallest[] = {0, 0, 0xA0, 0x800, 0x10000}; /* 0x80 to 0x9F are controls */
    if (code < smallest[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
        return 0;
    /* Marks that change the direction of the text would disturb the table. */
    if ((code >= 0x200B && code <= 0x200F) || (code >= 0x2028 && code <= 0x202E) || (code >= 0x2060 && code <= 0x206F)
        || code == 0xFEFF)
        return 0;
    return length;
}

static int character_count(const char *text)
{
    int count = 0;
    for (; *text != '\0'; text++)
        if (((unsigned char)*text & 0xC0) != 0x80)
            count++;
    return count;
}

void clean_name(const char *raw, char name[NAME_BYTES])
{
    const unsigned char *from = (const unsigned char *)raw;
    size_t length = 0;
    int characters = 0;
    while (*from != '\0' && characters < NAME_LENGTH) {
        const int bytes = printable_length(from);
        if (bytes == 0 || (*from == ' ' && length == 0)) {
            from++;
            continue;
        }
        memcpy(name + length, from, (size_t)bytes);
        length += (size_t)bytes;
        from += bytes;
        characters++;
    }
    while (length > 0 && name[length - 1] == ' ')
        length--;
    name[length] = '\0';
    if (length == 0)
        strcpy(name, "anonymous");
}

void date_now(char date[DATE_BYTES])
{
    const time_t now = time(NULL);
    struct tm parts;
    if (gmtime_r(&now, &parts) == NULL || strftime(date, DATE_BYTES, "%Y-%m-%dT%H:%M:%SZ", &parts) == 0)
        strcpy(date, "1970-01-01T00:00:00Z");
}

/* ---- sections ---- */

static bool same(const Result *a, const Result *b)
{
    return a->points == b->points && a->second == b->second && a->level == b->level
           && strcmp(a->date, b->date) == 0 && strcmp(a->name, b->name) == 0;
}

/* Own results have a date with seconds, so two equal ones are one that was read twice. Results with four columns have
 * none: there two equal ones can be two games. */
static bool can_be_repeated(const Result *result)
{
    return result->date[0] == '\0';
}

int section_insert(Section *section, const Result *result)
{
    int place = 0;
    while (place < section->count) {
        const Result *other = &section->entries[place];
        if (other->points < result->points
            || (other->points == result->points && strcmp(other->date, result->date) > 0))
            break;
        place++;
    }
    for (int i = 0; i < section->count && !can_be_repeated(result); i++)
        if (same(&section->entries[i], result))
            return i;
    if (place == LIST_LENGTH)
        return -1;
    if (section->count < LIST_LENGTH)
        section->count++;
    memmove(&section->entries[place + 1], &section->entries[place],
            (size_t)(section->count - 1 - place) * sizeof section->entries[0]);
    section->entries[place] = *result;
    return place;
}

/* ---- the text of the file ---- */

static bool is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* Reads a number without sign and the blanks around it. */
static bool take_number(const char **text, long long limit, long long *number)
{
    const char *at = *text;
    while (is_blank(*at))
        at++;
    if (*at < '0' || *at > '9')
        return false;
    long long value = 0;
    for (; *at >= '0' && *at <= '9'; at++) {
        value = value * 10 + (*at - '0');
        if (value > limit)
            return false;
    }
    if (!is_blank(*at) && *at != '\0')
        return false;
    while (is_blank(*at))
        at++;
    *text = at;
    *number = value;
    return true;
}

static bool take_date(const char **text, char date[DATE_BYTES])
{
    static const char pattern[] = "0000-00-00T00:00:00Z";
    static const struct {
        int at, smallest, largest;
    } parts[] = {{5, 1, 12}, {8, 1, 31}, {11, 0, 23}, {14, 0, 59}, {17, 0, 60}};
    for (int i = 0; i < DATE_BYTES - 1; i++) {
        const char c = (*text)[i];
        if (pattern[i] == '0' ? c < '0' || c > '9' : c != pattern[i])
            return false;
        date[i] = c;
    }
    date[DATE_BYTES - 1] = '\0';
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        const int value = 10 * (date[parts[i].at] - '0') + date[parts[i].at + 1] - '0';
        if (value < parts[i].smallest || value > parts[i].largest)
            return false;
    }
    *text += DATE_BYTES - 1;
    return is_blank(**text);
}

static const long long points_limit = 1000000000000000; /* a million billion */
static const long long level_limit = 1000000000;

static bool parse_own(const char *line, Result *result)
{
    long long level;
    if (!take_number(&line, points_limit, &result->points) || !take_number(&line, points_limit, &result->second)
        || !take_number(&line, level_limit, &level) || !take_date(&line, result->date))
        return false;
    result->level = (long)level;
    clean_name(line, result->name);
    return true;
}

static bool parse_four_columns(const char *line, Result *result)
{
    long long level;
    if (!take_number(&line, points_limit, &result->points) || !take_number(&line, points_limit, &result->second)
        || !take_number(&line, level_limit, &level))
        return false;
    result->level = (long)level;
    result->date[0] = '\0';
    clean_name(line, result->name);
    return true;
}

static bool only_blanks(const char *text)
{
    while (is_blank(*text))
        text++;
    return *text == '\0';
}

typedef enum {
    LINE_COMPLETE,
    LINE_DAMAGED, /* too long, or with a zero byte in it */
    NO_LINE
} LineKind;

/* Reads one line without its end and adds its length to `total`. It stops when the file is too large. */
static LineKind read_line(FILE *file, char line[LINE_BYTES], long *total)
{
    size_t length = 0;
    bool damaged = false;
    int c = fgetc(file);
    if (c == EOF)
        return NO_LINE;
    for (; c != EOF && ++*total <= FILE_BYTES_MAX && c != '\n'; c = fgetc(file)) {
        damaged = damaged || c == '\0' || length + 1 == LINE_BYTES;
        if (!damaged)
            line[length++] = (char)c;
    }
    while (length > 0 && line[length - 1] == '\r')
        length--;
    line[length] = '\0';
    return damaged ? LINE_DAMAGED : LINE_COMPLETE;
}

/* Every line is looked at for itself, so that a damaged heading does not turn own results into other ones. */
static bool parse_line(const char *line, bool own_file, Results *results)
{
    const size_t tag_length = sizeof four_columns_tag - 1;
    Result result;
    if (strncmp(line, four_columns_tag, tag_length) == 0 && is_blank(line[tag_length])) {
        if (!parse_four_columns(line + tag_length, &result))
            return false;
        section_insert(&results->four_columns, &result);
    } else if (parse_own(line, &result)) {
        section_insert(&results->own, &result);
    } else if (!own_file && parse_four_columns(line, &result)) {
        section_insert(&results->four_columns, &result);
    } else {
        return false;
    }
    return true;
}

/* `path` is only for messages. */
static bool parse_file(FILE *file, const char *path, Results *results, Damage *damage, char *message)
{
    char line[LINE_BYTES];
    bool own_file = false;
    int number = 0, valid = 0, seen = 0;
    long total = 0;
    LineKind kind;
    while ((kind = read_line(file, line, &total)) != NO_LINE) {
        number++;
        if (total > FILE_BYTES_MAX)
            return fail(message, "%s is too large for a list of results", path);
        if (number == 1 && kind == LINE_COMPLETE && strcmp(line, heading) == 0) {
            own_file = true;
            continue;
        }
        if (kind == LINE_COMPLETE && only_blanks(line))
            continue;
        seen++;
        if (kind == LINE_COMPLETE && parse_line(line, own_file, results)) {
            valid++;
        } else {
            if (damage->damaged_lines == 0)
                damage->first_damaged = number;
            damage->damaged_lines++;
        }
    }
    if (ferror(file))
        return fail(message, "cannot read %s: %s", path, strerror(errno));
    if (!own_file && seen > 0 && valid == 0)
        return fail(message, "%s is not a list of results", path);
    return true;
}

static bool print_file(FILE *file, const Results *results)
{
    fprintf(file, "%s\n", heading);
    for (int i = 0; i < results->own.count; i++) {
        const Result *entry = &results->own.entries[i];
        fprintf(file, "%lld\t%lld\t%ld\t%s\t%s\n", entry->points, entry->second, entry->level, entry->date,
                entry->name);
    }
    for (int i = 0; i < results->four_columns.count; i++) {
        const Result *entry = &results->four_columns.entries[i];
        fprintf(file, "%s\t%lld\t%lld\t%ld\t%s\n", four_columns_tag, entry->points, entry->second, entry->level,
                entry->name);
    }
    return fflush(file) == 0 && !ferror(file);
}

/* ---- the file and its directory ---- */

/* The part before the last slash, "." without one. */
static void directory_of(const char *path, char *directory)
{
    const char *slash = strrchr(path, '/');
    if (slash == NULL)
        strcpy(directory, ".");
    else if (slash == path)
        strcpy(directory, "/");
    else
        sprintf(directory, "%.*s", (int)(slash - path), path);
}

static bool make_directories(const char *directory)
{
    char part[PATH_MAX];
    const size_t length = strlen(directory);
    for (size_t i = 1; i <= length; i++) {
        if (directory[i] != '/' && directory[i] != '\0')
            continue;
        memcpy(part, directory, i);
        part[i] = '\0';
        if (mkdir(part, 0700) != 0 && errno != EEXIST) {
            struct stat status;
            const int error = errno;
            if (stat(part, &status) != 0 || !S_ISDIR(status.st_mode)) {
                errno = error;
                return false;
            }
        }
    }
    return true;
}

/* A link in a directory that everybody can write to can be a trap set by somebody else. This finds one that leads to
 * the file, or to a directory on the way to it. */
static bool find_trap(const char *path, char part[PATH_MAX])
{
    char directory[PATH_MAX];
    struct stat status;
    const size_t length = strlen(path);
    for (size_t i = 1; i <= length; i++) {
        if ((path[i] != '/' && path[i] != '\0') || path[i - 1] == '/')
            continue;
        memcpy(part, path, i);
        part[i] = '\0';
        if (lstat(part, &status) != 0)
            return false; /* nothing there, so nothing after it either */
        if (!S_ISLNK(status.st_mode))
            continue;
        directory_of(part, directory);
        if (stat(directory, &status) != 0 || (status.st_mode & S_IWOTH))
            return true;
    }
    return false;
}

/* Finds the file that is really meant. Links in private directories may lead to another place. */
static bool follow(const char *path, char real[PATH_MAX], char *message)
{
    struct stat status;
    if (strlen(path) + 32 >= PATH_MAX)
        return fail(message, "the name of the list is too long");
    if (find_trap(path, real))
        return fail(message, "%s is a link in a directory that everybody can write to; it is not followed", real);
    strcpy(real, path);
    if (lstat(path, &status) != 0)
        return errno == ENOENT || fail(message, "cannot use %s: %s", path, strerror(errno));
    if (!S_ISLNK(status.st_mode))
        return true;
    char target[PATH_MAX];
    if (realpath(path, target) == NULL)
        return fail(message, "%s is a link that leads nowhere: %s", path, strerror(errno));
    if (strlen(target) + 32 >= PATH_MAX)
        return fail(message, "the name of the list is too long");
    strcpy(real, target);
    return true;
}

/* `mode` gets the rights of an existing file and stays as it is without one. */
static bool read_real(const char *path, Results *results, Damage *damage, mode_t *mode, char *message)
{
    memset(results, 0, sizeof *results);
    memset(damage, 0, sizeof *damage);
    /* O_NONBLOCK: a pipe in this place must not stop the program. */
    const int descriptor = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (descriptor < 0)
        return errno == ENOENT || fail(message, "cannot read %s: %s", path, strerror(errno));
    struct stat status;
    if (fstat(descriptor, &status) != 0 || !S_ISREG(status.st_mode)) {
        close(descriptor);
        return fail(message, "%s is not a regular file", path);
    }
    *mode = status.st_mode & 0777;
    FILE *file = fdopen(descriptor, "r");
    if (file == NULL) {
        close(descriptor);
        return fail(message, "cannot read %s: %s", path, strerror(errno));
    }
    const bool good = parse_file(file, path, results, damage, message);
    fclose(file);
    return good;
}

bool results_read(const char *path, Results *results, Damage *damage, char *message)
{
    char real[PATH_MAX];
    mode_t mode = 0;
    memset(results, 0, sizeof *results);
    memset(damage, 0, sizeof *damage);
    return follow(path, real, message) && read_real(real, results, damage, &mode, message);
}

/* Rights that the files need so that everybody who may write into the directory can take part. */
typedef struct {
    mode_t mode;
    gid_t group;
} Sharing;

static Sharing sharing_in(const char *directory)
{
    struct stat status;
    if (stat(directory, &status) != 0)
        return (Sharing){0, (gid_t)-1};
    return (Sharing){((status.st_mode & S_IWGRP) ? 0660 : 0) | ((status.st_mode & S_IWOTH) ? 0666 : 0),
                     status.st_gid};
}

/* A new file belongs to the group of its user, but the rights are meant for the group of the directory. */
static void give_to_group(int descriptor, Sharing sharing)
{
    struct stat status;
    if ((sharing.mode & S_IRGRP) && fstat(descriptor, &status) == 0 && status.st_gid != sharing.group
        && fchown(descriptor, (uid_t)-1, sharing.group) != 0) {
        /* The user is not in this group; then the rights for all others have to be enough. */
    }
}

static bool replace_file(const char *path, const Results *results, mode_t mode, Sharing sharing, char *message)
{
    char directory[PATH_MAX], temporary[PATH_MAX + 16];
    directory_of(path, directory);
    snprintf(temporary, sizeof temporary, "%s/.tetris-XXXXXX", directory);
    const int descriptor = mkstemp(temporary); /* a new file with a name nobody can foresee */
    if (descriptor < 0)
        return fail(message, "cannot write into %s: %s", directory, strerror(errno));
    give_to_group(descriptor, sharing);
    FILE *file = fdopen(descriptor, "w");
    bool good = file != NULL && print_file(file, results) && fchmod(descriptor, mode) == 0
                && fsync(descriptor) == 0;
    int error = errno;
    if (file == NULL) {
        close(descriptor);
    } else if (fclose(file) != 0 && good) {
        good = false;
        error = errno;
    }
    if (good && rename(temporary, path) != 0) {
        good = false;
        error = errno;
    }
    if (!good) {
        struct stat status;
        const bool sticky = error == EPERM && stat(directory, &status) == 0 && (status.st_mode & S_ISVTX);
        unlink(temporary);
        return fail(message, "cannot write %s: %s%s", path, strerror(error),
                    sticky ? "; its directory has the sticky bit, so only the owner of the file can replace it" : "");
    }
    return true;
}

/* Returns a descriptor that holds the lock until it is closed, or -1. */
static int lock(const char *path, Sharing sharing, char *message)
{
    char name[PATH_MAX + 8];
    struct stat status;
    snprintf(name, sizeof name, "%s.lock", path);
    const int descriptor = open(name, O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0666);
    if (descriptor < 0) {
        fail(message, "cannot open %s: %s", name, strerror(errno));
        return -1;
    }
    /* With a second name it is somebody's file, and its rights must not change. */
    if (fstat(descriptor, &status) != 0 || !S_ISREG(status.st_mode) || status.st_nlink != 1) {
        fail(message, "%s is not a file of this program", name);
        close(descriptor);
        return -1;
    }
    if (status.st_uid == geteuid()) {
        give_to_group(descriptor, sharing);
        if ((status.st_mode & sharing.mode) != sharing.mode)
            fchmod(descriptor, (status.st_mode | sharing.mode) & 0777);
    }
    struct flock whole;
    memset(&whole, 0, sizeof whole);
    whole.l_type = F_WRLCK;
    whole.l_whence = SEEK_SET;
    const struct timespec pause = {0, 20000000};
    for (int attempt = 0; fcntl(descriptor, F_SETLK, &whole) != 0; attempt++) {
        if ((errno != EACCES && errno != EAGAIN) || attempt == LOCK_SECONDS * 50) {
            fail(message, "cannot lock %s: %s", name, strerror(errno));
            close(descriptor);
            return -1;
        }
        nanosleep(&pause, NULL);
    }
    return descriptor;
}

/* Returns the place of the first own entry of `more`. */
static int merge(Results *results, const Results *more)
{
    int place = -1;
    for (int i = more->own.count - 1; i >= 0; i--)
        place = section_insert(&results->own, &more->own.entries[i]);
    for (int i = 0; i < more->four_columns.count; i++) {
        /* The second of two equal results is new only if fewer than two are there already. */
        const Result *result = &more->four_columns.entries[i];
        int wanted = 0, there = 0;
        for (int j = 0; j <= i; j++)
            wanted += same(&more->four_columns.entries[j], result);
        for (int j = 0; j < results->four_columns.count; j++)
            there += same(&results->four_columns.entries[j], result);
        if (there < wanted)
            section_insert(&results->four_columns, result);
    }
    return place;
}

bool results_add(const char *path, const Results *more, Results *results, int *place, Damage *damage,
                 char *message)
{
    char real[PATH_MAX], directory[PATH_MAX];
    memset(results, 0, sizeof *results);
    memset(damage, 0, sizeof *damage);
    *place = merge(results, more); /* what is shown if nothing can be read */
    if (!follow(path, real, message))
        return false;
    directory_of(real, directory);
    if (!make_directories(directory))
        return fail(message, "cannot create %s: %s", directory, strerror(errno));

    const Sharing sharing = sharing_in(directory);
    const int locked = lock(real, sharing, message);
    char ignored[MESSAGE_BYTES];
    const mode_t mask = umask(0);
    umask(mask);
    mode_t mode = (0666 & ~mask) | (sharing.mode & 0444);
    Results stored;
    const bool readable = read_real(real, &stored, damage, &mode, locked >= 0 ? message : ignored);
    if (readable) {
        *results = stored;
        *place = merge(results, more);
    }
    const bool good = locked >= 0 && readable && replace_file(real, results, mode, sharing, message);
    if (locked >= 0)
        close(locked);
    return good;
}

bool results_usual_path(char *path, size_t size)
{
    const char *data = getenv("XDG_DATA_HOME");
    if (data != NULL && data[0] == '/')
        return snprintf(path, size, "%s/tetris/scores", data) < (int)size;
    const char *home = getenv("HOME");
    if (home == NULL || home[0] != '/') {
        const struct passwd *user = getpwuid(getuid());
        home = user != NULL ? user->pw_dir : NULL;
    }
    return home != NULL && home[0] == '/' && snprintf(path, size, "%s/.local/share/tetris/scores", home) < (int)size;
}

/* ---- printing ---- */

void results_print(FILE *output, const Results *results, int marked)
{
    if (results->own.count == 0 && results->four_columns.count == 0) {
        fprintf(output, "The list of results is empty.\n");
        return;
    }
    if (results->own.count > 0) {
        int width = 4;
        for (int i = 0; i < results->own.count; i++) {
            const int length = character_count(results->own.entries[i].name);
            width = length > width ? length : width;
        }
        fprintf(output, "  Rank      Points   Rows  Level  Date        Name\n");
        for (int i = 0; i < results->own.count; i++) {
            const Result *entry = &results->own.entries[i];
            fprintf(output, "%c %4d %11lld %6lld %6ld  %.10s  %s", i == marked ? '>' : ' ', i + 1, entry->points,
                    entry->second, entry->level, entry->date, entry->name);
            if (i == marked)
                fprintf(output, "%*s  <- new", width - character_count(entry->name), "");
            fputc('\n', output);
        }
    }
    if (results->four_columns.count > 0) {
        fprintf(output, "%sResults from a list with four columns, which are counted in another way:\n",
                results->own.count > 0 ? "\n" : "");
        fprintf(output, "  Rank      Result      Points  Level  Name\n");
        for (int i = 0; i < results->four_columns.count; i++) {
            const Result *entry = &results->four_columns.entries[i];
            fprintf(output, "  %4d %11lld %11lld %6ld  %s\n", i + 1, entry->points, entry->second, entry->level,
                    entry->name);
        }
    }
}
