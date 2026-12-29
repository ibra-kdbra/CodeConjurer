/* c: compiles a C or C++ source file, keeps the result, and becomes the compiled program. */
#include "build.h"
#include "process.h"
#include "store.h"
#include "version.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
    "usage: c FILE [ARGUMENT...]\n"
    "       c 'FILE... COMPILER-OPTION...' [ARGUMENT...]\n"
    "       c OPTION\n"
    "\n"
    "Compiles a C or C++ source file and runs it. The compiled program is kept, so\n"
    "that the next start needs no compiler as long as nothing has changed.\n"
    "\n"
    "  c hello.c one two                 compile hello.c, run it with two arguments\n"
    "  c 'main.c util.c -O3 -lm' one     several files and options are one argument\n"
    "  c 'src/*.cpp -std=c++20'          patterns and quotes work as in the shell\n"
    "\n"
    "As the first line of an executable source file:\n"
    "\n"
    "  #!/usr/bin/c                      the file is all there is to compile\n"
    "  #!/usr/bin/c util.c -lm --        more files and options; -- is the last word\n"
    "\n"
    "Options, only as the first argument:\n"
    "  -h, --help           this text\n"
    "  --version            name and version\n"
    "  --check WORDS        compile and report, but do not run\n"
    "  --rebuild WORDS...   compile even if a stored program is up to date, then run\n"
    "  --verbose WORDS...   show on standard error what is done, then run\n"
    "  --cache-info         where stored programs are, how many, how large\n"
    "  --cache-clear        remove all stored programs\n"
    "\n"
    "Environment:\n"
    "  CC, CXX              compiler for C and for C++, may have options (cc, c++)\n"
    "  CFLAGS, CXXFLAGS     more options for C and for C++\n"
    "  CPPFLAGS             more options for both\n"
    "  C_CACHE_SIZE         limit of the cache in KB (5120); 0 stores nothing\n"
    "  C_CACHE_PATH         directory of the cache ($XDG_CACHE_HOME/c or ~/.cache/c)\n"
    "\n"
    "The exit status is that of the program, or 1 if there was no program to run.\n";

static void print_and_exit(const char *text)
{
    if (fputs(text, stdout) == EOF || fflush(stdout) != 0)
        fail("cannot write to standard output: %s", reason(errno));
    exit(EXIT_SUCCESS);
}

/* With the set-user-id bit this program would run the code of one user with the rights of another one. */
static void drop_privileges(void)
{
    gid_t group = getgid();
    uid_t user = getuid();
    if (getegid() != group && (setregid(group, group) != 0 || getegid() != group))
        fail("cannot give up the rights of another group: %s", reason(errno));
    if (geteuid() != user && (setreuid(user, user) != 0 || geteuid() != user))
        fail("cannot give up the rights of another user: %s", reason(errno));
}

static void NEVER_RETURNS show_cache(void)
{
    struct store store;
    struct store_summary summary = {0, 0};
    unsigned long long limit = store_limit();
    const char *why = open_store(&store, false);
    if (!why)
        summary = summarize_store(&store);
    printf("place:    %s\nlimit:    %llu KB\nused:     %llu KB\nprograms: %zu\n",
           why ? formatted("none (%s)", why) : store.directory, limit, (summary.bytes + 1023) / 1024, summary.programs);
    print_and_exit("");
    abort();
}

static void NEVER_RETURNS clear_cache(void)
{
    struct store store;
    const char *why = open_store(&store, false);
    if (why)
        fail("no cache can be used: %s", why);
    size_t removed = clear_store(&store);
    remove_old_places();
    printf("removed programs: %zu\n", removed);
    print_and_exit("");
    abort();
}

/* This process becomes the program. Returns only if that is not possible, with errno set. */
static void become_program(const char *path, const struct request *request)
{
    size_t count = 0;
    while (request->arguments[count])
        count++;
    char **arguments = keep((count + 2) * sizeof *arguments);
    arguments[0] = keep_text(request->name);
    memcpy(arguments + 1, request->arguments, count * sizeof *arguments);

    extern char **environ;
    restore_state();
    /* Another call may just be looking whether this program is running, which takes it a moment. */
    for (int i = 0; i < 200; i++) {
        execve(path, arguments, environ);
        if (errno != ETXTBSY)
            break;
        nanosleep(&(struct timespec){0, 5000000}, NULL);
    }
}

struct order {
    bool check;
    bool rebuild;
};

static int run_request(const struct order *order, char **words, int count)
{
    struct request request;
    read_request(&request, words, count);
    if (order->check && request.arguments[0])
        fail("--check does not run the program, there is nobody to take the argument %s", request.arguments[0]);

    char key[KEY_LENGTH + 1];
    struct store store = {.lock = -1};
    struct record record = {0};
    unsigned long long limit = store_limit();
    bool storing = limit > 0;
    request_key(&request, key);
    if (storing) {
        const char *why = open_store(&store, true);
        store.limit = limit * 1024;
        if (why) {
            warn("no cache can be used: %s; the program is compiled every time", why);
            storing = false;
        }
    }
    if (storing && !order->rebuild) {
        char *program = find_stored(&store, key, &record);
        if (program) {
            note("up to date: %s", program);
            if (verbose || order->check)
                show_messages(&record.messages);
            if (order->check)
                return EXIT_SUCCESS;
            become_program(program, &request);
            if (errno == E2BIG || errno == ENOMEM || errno == EAGAIN)
                fail("cannot start %s: %s", program, reason(errno));
            /* The file system may not permit it, or somebody has removed the file. A new one may do. */
            note("cannot start it: %s", reason(errno));
            remember_state();
            release_store(&store);
        }
    }

    struct place place;
    watch_signals();
    enter_place(&place);
    char *program = build_program(&request, &place, &record);
    if (!program) {
        leave_place();
        stop_if_ended();
        return EXIT_FAILURE;
    }
    remove_old_places();
    char *stored = NULL;
    if (record.obstacle)
        note("not stored: %s", record.obstacle);
    else if (storing)
        stored = add_to_store(&store, key, &record, program);
    if (order->check || stored)
        leave_place();
    stop_if_ended();
    if (stored)
        note("stored: %s", stored);
    if (order->check)
        return EXIT_SUCCESS;
    if (stored) {
        become_program(stored, &request);
        fail("cannot start %s: %s", stored, reason(errno));
    }
    leave_place_later();
    become_program(program, &request);
    /* The helper removes the directory when this process ends. */
    before_exit = NULL;
    fail("cannot start %s: %s", program, reason(errno));
}

int main(int count, char **words)
{
    drop_privileges();
    remember_state();
    if (count < 2) {
        write_all(STDERR_FILENO, usage, sizeof usage - 1);
        return EXIT_FAILURE;
    }

    struct order order = {false, false};
    int next = 1;
    const char *option = NULL;
    for (; next < count; next++) {
        const char *word = words[next];
        if (next == 1 && (strcmp(word, "-h") == 0 || strcmp(word, "--help") == 0))
            print_and_exit(usage);
        else if (next == 1 && strcmp(word, "--version") == 0)
            print_and_exit("c " C_VERSION "\n");
        else if (next == 1 && strcmp(word, "--cache-info") == 0)
            show_cache();
        else if (next == 1 && strcmp(word, "--cache-clear") == 0)
            clear_cache();
        else if (strcmp(word, "--check") == 0)
            order.check = true;
        else if (strcmp(word, "--rebuild") == 0)
            order.rebuild = true;
        else if (strcmp(word, "--verbose") == 0)
            verbose = true;
        else
            break;
        option = word;
    }
    if (next == count)
        fail("no source file behind %s", option);
    return run_request(&order, words + next, count - next);
}
