/* The highlighter, run as a separate program. */
#define _XOPEN_SOURCE 700
#include "json_check.h"
#include "run_tool.h"
#include "samples.h"

#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>

#define ARGS(...) (const char *const[]){ __VA_ARGS__, NULL }

/* Runs the tool and compares the exit code and, unless NULL, the output and a
 * part of the messages. */
static void expect(const char *const *args, const char *input, int code, const char *out,
                   const char *err)
{
    tool_result r = run_tool(args, input, NULL);

    CONTEXT(args[0] == NULL ? "" : args[0]);
    CHECK(r.code == code);
    if (r.code != code)
        fprintf(stderr, "    exit code %d, expected %d, messages: %s\n", r.code, code, r.err);
    if (out != NULL)
        CHECK_TEXT(r.out, out);
    if (err == NULL)
        CHECK_TEXT(r.err, "");
    else
        CHECK(strstr(r.err, err) != NULL);
    tool_result_free(&r);
    CONTEXT("");
}

/* ---- Terminal ---- */

/* Follows the colours: at the end of a line none may be switched on, and
 * without the colours the text must be the source. */
static void check_colours(const tool_result *r, const char *source, size_t length)
{
    size_t i, at = 0;
    bool on = false;

    for (i = 0; i < r->out_length; i++) {
        if (r->out[i] == '\033') {
            size_t start = i;

            while (i < r->out_length && r->out[i] != 'm')
                i++;
            on = strncmp(r->out + start, "\033[0m", 4) != 0;
            continue;
        }
        if (r->out[i] == '\n' || r->out[i] == '\r')
            CHECK(!on);
        if (at >= length || r->out[i] != source[at]) {
            CHECK(!"the output without colours is the source");
            return;
        }
        at++;
    }
    CHECK(!on);
    CHECK_SIZE(at, length);
}

static void test_ansi(void)
{
    static const char odd[] = "a\0b \xFF\r\n/*x\ry*/ \"\x01\" @";
    char *all = NULL;
    size_t i;

    tool_write("odd.c", odd, sizeof odd - 1);
    {
        tool_result r = run_tool(ARGS("--color", "never", "odd.c"), NULL, NULL);

        CHECK_SIZE(r.out_length, sizeof odd - 1);
        CHECK(r.out_length == sizeof odd - 1 && memcmp(r.out, odd, sizeof odd - 1) == 0);
        tool_result_free(&r);
        r = run_tool(ARGS("--color=always", "odd.c"), NULL, NULL);
        check_colours(&r, odd, sizeof odd - 1);
        CHECK(r.out_length > sizeof odd);
        tool_result_free(&r);
    }
    /* A long file, larger than any buffer. */
    all = check_memory(malloc(300001));
    for (i = 0; i < 300000; i++)
        all[i] = "/* a\n */ x = 1;\n"[i % 16];
    tool_write("odd.c", all, 300000);
    {
        tool_result r = run_tool(ARGS("odd.c"), NULL, NULL); /* a file is no terminal */

        CHECK(r.code == 0 && r.out_length == 300000 && memcmp(r.out, all, 300000) == 0);
        tool_result_free(&r);
    }
    free(all);
    unlink("odd.c");

    expect(ARGS("--lang", "c", "--color", "always", "-"), "int a = 1;\n", 0,
           "\033[34mint\033[0m a \033[33m=\033[0m \033[36m1\033[0m;\n", NULL);
    expect(ARGS("--lang", "c", "--color", "always", "-"), "/*a\r\n\nb*/@", 0,
           "\033[90m/*a\033[0m\r\n\n\033[90mb*/\033[0m\033[4;31m@\033[0m", NULL);
    expect(ARGS("--lang=c", "-"), "", 0, "", NULL);
}

static void test_line_numbers(void)
{
    char source[40] = "", expected[200] = "";
    int i;

    expect(ARGS("--lang", "c", "--line-numbers", "-"), "a\n/*\n*/ b", 0, "1  a\n2  /*\n3  */ b",
           NULL);
    /* No number for the place behind the last line end. */
    expect(ARGS("--lang", "c", "--line-numbers", "-"), "a\r\n\nb\n", 0, "1  a\r\n2  \n3  b\n", NULL);
    expect(ARGS("--lang", "c", "--line-numbers", "-"), "", 0, "", NULL);
    for (i = 1; i <= 10; i++) {
        strcat(source, "a\n");
        sprintf(expected + strlen(expected), "%2d  a\n", i);
    }
    expect(ARGS("--lang", "c", "--line-numbers", "-"), source, 0, expected, NULL);
    expect(ARGS("--lang", "c", "--line-numbers", "--color", "always", "-"), "a\n1\n", 0,
           "\033[90m1\033[0m  a\n\033[90m2\033[0m  \033[36m1\033[0m\n", NULL);
}

/* ---- HTML ---- */

/* Every tag must be one that the tool writes itself. Returns the text between
 * the tags of <code>. The caller frees it. */
static char *html_text(const char *html)
{
    static const char *const tags[] = { "<span class=\"", "</span>", "</code>" };
    static const char *const entities[][2] = { { "&lt;", "<" }, { "&gt;", ">" },
                                               { "&amp;", "&" }, { "&quot;", "\"" } };
    const char *at = strstr(html, "<pre><code>");
    char *text = check_memory(calloc(1, strlen(html) + 1)), *to = text;
    size_t i;

    CHECK(at != NULL);
    if (at == NULL)
        return text;
    at += strlen("<pre><code>");
    while (*at != '\0' && strncmp(at, "</code>", 7) != 0) {
        if (*at == '<') {
            for (i = 0; i < TOK_COUNT(tags) && strncmp(at, tags[i], strlen(tags[i])) != 0; i++)
                ;
            CHECK(i < TOK_COUNT(tags));
            at = strchr(at, '>');
            if (at == NULL)
                break;
            at++;
        } else if (*at == '&') {
            for (i = 0; i < TOK_COUNT(entities) &&
                        strncmp(at, entities[i][0], strlen(entities[i][0])) != 0; i++)
                ;
            CHECK(i < TOK_COUNT(entities));
            if (i == TOK_COUNT(entities))
                break;
            *to++ = entities[i][1][0];
            at += strlen(entities[i][0]);
        } else {
            CHECK(*at != '>' && *at != '"');
            *to++ = *at++;
        }
    }
    CHECK(at != NULL && strcmp(at, "</code></pre>\n</body>\n</html>\n") == 0);
    return text;
}

static void test_html(const char *data)
{
    static const char attack[] =
        "\"</code></pre><script>alert('&amp;')</script>\" <b> & /* <!-- */ ' onclick=\"x\n@<i>";
    size_t s;
    tool_result r = run_tool(ARGS("--lang", "c", "--format", "html", "-"), attack, NULL);
    char *text = html_text(r.out);

    CHECK(r.code == 0);
    CHECK_TEXT(text, attack);
    CHECK(strncmp(r.out, "<!DOCTYPE html>\n", 16) == 0);
    CHECK(strstr(r.out, "<style>") != NULL && strstr(r.out, "<script") == NULL);
    CHECK(strstr(r.out, "http") == NULL && strstr(r.out, "url(") == NULL);
    CHECK(strstr(r.out, "title=\"unknown character\"") != NULL);
    free(text);
    tool_result_free(&r);

    for (s = 0; s < TOK_COUNT(samples); s++) {
        size_t length;
        char *sample = read_sample(data, samples[s].file, "", &length);
        char *plain = check_memory(calloc(1, length + 1)), *to = plain;
        size_t i;

        /* Line ends become LF. */
        for (i = 0; i < length; i++) {
            if (sample[i] != '\r')
                *to++ = sample[i];
        }
        tool_write("page", sample, length);
        r = run_tool(ARGS("--lang", samples[s].language, "--format=html", "page"), NULL, NULL);
        text = html_text(r.out);
        CHECK_TEXT(text, plain);
        free(text);
        tool_result_free(&r);
        free(plain);
        free(sample);
        unlink("page");
    }

    /* The file name is shown in the title. */
    tool_write("<b>&.c", "a\n", 2);
    r = run_tool(ARGS("--format", "html", "--line-numbers", "<b>&.c"), NULL, NULL);
    CHECK(strstr(r.out, "<title>&lt;b&gt;&amp;.c</title>") != NULL);
    CHECK(strstr(r.out, "<span class=\"line\">1  </span>a\n</code>") != NULL);
    tool_result_free(&r);
    unlink("<b>&.c");

    /* Bytes that a page must not contain. */
    r = run_tool(ARGS("--lang", "c", "--format", "html", "-"), "\x01\x7F\xFF\xED\xA0\x80\xC3\xA9",
                 NULL);
    CHECK(strstr(r.out, "\xE2\x90\x81\xE2\x90\xA1") != NULL);
    CHECK(strstr(r.out, "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xC3\xA9") != NULL);
    CHECK(memchr(r.out, 0xFF, r.out_length) == NULL);
    tool_result_free(&r);
}

/* ---- JSON and tokens ---- */

static void test_json(const char *data)
{
    char *bytes = check_memory(malloc(256 * 3));
    tool_result r;
    size_t i, s;

    expect(ARGS("--lang", "c", "--format", "json", "-"), "a\n\"\xFF", 0,
           "{\"language\": \"c\", \"tokens\": [\n"
           "  {\"type\": \"variable\", \"text\": \"a\", \"offset\": 0, \"length\": 1, \"line\": 1, "
           "\"column\": 1, \"malformed\": false},\n"
           "  {\"type\": \"separator\", \"text\": \"\\n\", \"offset\": 1, \"length\": 1, \"line\": 1, "
           "\"column\": 2, \"malformed\": false},\n"
           "  {\"type\": \"string\", \"text\": \"\\\"\\ufffd\", \"exact\": false, \"offset\": 2, "
           "\"length\": 2, \"line\": 2, \"column\": 1, \"malformed\": true}\n"
           "], \"diagnostics\": [\n"
           "  {\"line\": 2, \"column\": 1, \"offset\": 2, \"message\": \"unterminated string\"}\n"
           "]}\n",
           NULL);
    expect(ARGS("--lang", "c", "--format", "json", "-"), "", 0,
           "{\"language\": \"c\", \"tokens\": [\n], \"diagnostics\": [\n]}\n", NULL);

    /* Every byte, alone and in all kinds of bad company. */
    for (i = 0; i < 256; i++) {
        bytes[3 * i] = (char)i;
        bytes[3 * i + 1] = (char)(i * 7 + 128);
        bytes[3 * i + 2] = (char)(255 - i);
    }
    tool_write("bytes", bytes, 256 * 3);
    free(bytes);
    for (s = 0; s < TOK_COUNT(samples); s++) {
        size_t length;
        char *sample = read_sample(data, samples[s].file, "", &length);

        r = run_tool(ARGS("--lang", samples[s].language, "--format", "json", "bytes"), NULL, NULL);
        CHECK(r.code == 0);
        CHECK(json_is_valid(r.out, r.out_length));
        tool_result_free(&r);
        tool_write("sample", sample, length);
        r = run_tool(ARGS("--lang", samples[s].language, "--format", "json", "sample"), NULL, NULL);
        CHECK(json_is_valid(r.out, r.out_length));
        CHECK(strstr(r.out, "\"exact\"") == NULL);
        tool_result_free(&r);
        free(sample);
    }
    unlink("bytes");
    unlink("sample");
}

static void test_tokens(void)
{
    expect(ARGS("--lang", "js", "--format", "tokens", "-"), "f(`a${b}`\n0xz", 0,
           "0 1:1 function \"f\"\n"
           "1 1:2 separator \"(\"\n"
           "2 1:3 string \"`a${\"\n"
           "3 1:7 variable \"b\"\n"
           "4 1:8 string \"}`\"\n"
           "5 1:10 separator \"\\n\"\n"
           "6 2:1 number! \"0xz\"\n",
           NULL);
}

/* ---- Check, output file, exit codes ---- */

static void test_check(void)
{
    expect(ARGS("--lang", "c", "--check", "-"), "int a;\n", 0, "", NULL);
    expect(ARGS("--lang", "c", "--check", "-"), "int a = 08;\n \"b\n/*", 1,
           "-:1:9: malformed number\n-:2:2: unterminated string\n-:3:1: unterminated comment\n",
           NULL);
    tool_write("x.py", "a = '''", 7);
    expect(ARGS("--check", "x.py"), NULL, 1, "x.py:1:5: unterminated string\n", NULL);
    unlink("x.py");
}

static void test_output(void)
{
    char *text;
    size_t length;

    tool_write("a.c", "int a;\n", 7);
    expect(ARGS("a.c", "--output", "b"), NULL, 0, "", NULL);
    text = tool_read("b", &length);
    CHECK_TEXT(text, "int a;\n");
    free(text);
    unlink("b");
    /* The same file as input and output. */
    expect(ARGS("--color=always", "--output=a.c", "a.c"), NULL, 0, "", NULL);
    text = tool_read("a.c", &length);
    CHECK_TEXT(text, "\033[34mint\033[0m a;\n");
    free(text);

    expect(ARGS("--output", "no/such/folder", "a.c"), NULL, 3, "", "no/such/folder: ");
    expect(ARGS("--output", "/dev/full", "a.c"), NULL, access("/dev/full", W_OK) == 0 ? 3 : 0, "",
           access("/dev/full", W_OK) == 0 ? "/dev/full: " : NULL);
    if (access("/dev/full", W_OK) == 0) {
        const char *const *const cases[] = { ARGS("a.c"), ARGS("--format", "html", "a.c"),
                                             ARGS("--format", "tokens", "a.c"), ARGS("--help"),
                                             ARGS("--version"), ARGS("--list-languages") };
        size_t i;

        for (i = 0; i < TOK_COUNT(cases); i++) {
            tool_result r = run_tool(cases[i], NULL, "/dev/full");

            CHECK(r.code == 3);
            CHECK(strstr(r.err, "tok: standard output: ") == r.err);
            tool_result_free(&r);
        }
    }
    unlink("a.c");
}

static void expect_file(const char *path, const char *expected)
{
    char *text = tool_read(path, NULL);

    CHECK_TEXT(text, expected);
    free(text);
}

/* An old file is there in full until the new one is, and keeps its rights. */
static void test_replacing(void)
{
    struct rlimit size_limit, small, no_core = { 0, 0 };
    struct stat info;
    char source[8000];
    int round, fd;

    memset(source, ' ', sizeof source);
    tool_write("a.c", source, sizeof source);
    tool_write("b", "old", 3);
    CHECK(chmod("b", 0640) == 0);

    /* The writing ends in the middle: first with an error, then by a signal.
     * The rmdir() at the end of all tests finds files that are left behind. */
    setrlimit(RLIMIT_CORE, &no_core);
    CHECK(getrlimit(RLIMIT_FSIZE, &size_limit) == 0);
    small = size_limit;
    small.rlim_cur = 4096;
    for (round = 0; round < 2; round++) {
        tool_result r;

        signal(SIGXFSZ, round == 0 ? SIG_IGN : SIG_DFL);
        CHECK(setrlimit(RLIMIT_FSIZE, &small) == 0);
        r = run_tool(ARGS("--output", "b", "a.c"), NULL, NULL);
        CHECK(setrlimit(RLIMIT_FSIZE, &size_limit) == 0);
        CHECK(r.code == (round == 0 ? 3 : -1));
        tool_result_free(&r);
        expect_file("b", "old");
        /* A new file does not appear in half either. */
        CHECK(setrlimit(RLIMIT_FSIZE, &small) == 0);
        r = run_tool(ARGS("--output", "new", "a.c"), NULL, NULL);
        CHECK(setrlimit(RLIMIT_FSIZE, &size_limit) == 0);
        CHECK(r.code == (round == 0 ? 3 : -1));
        tool_result_free(&r);
        CHECK(access("new", F_OK) != 0);
    }

    tool_write("a.c", "int a;", 6);
    expect(ARGS("--output", "b", "a.c"), NULL, 0, "", NULL);
    expect_file("b", "int a;");
    CHECK(stat("b", &info) == 0 && (info.st_mode & 07777) == 0640);

    /* Links stay links, also to a file that does not exist yet. */
    CHECK(symlink("b", "link") == 0 && symlink("later", "dangling") == 0);
    tool_write("a.c", "int b;", 6);
    expect(ARGS("--output", "link", "a.c"), NULL, 0, "", NULL);
    expect(ARGS("--output", "dangling", "a.c"), NULL, 0, "", NULL);
    expect_file("b", "int b;");
    expect_file("later", "int b;");
    CHECK(lstat("link", &info) == 0 && S_ISLNK(info.st_mode));

    CHECK(chmod("b", 0440) == 0);
    tool_write("a.c", "int c;", 6);
    expect(ARGS("--output", "b", "a.c"), NULL, 3, "", "b: ");
    expect(ARGS("--output", ".", "a.c"), NULL, 3, "", ".: ");
    expect(ARGS("--output", "", "a.c"), NULL, 3, "", ": ");
    expect_file("b", "int b;");

    /* Names of open files: a file without a name is written directly. */
    if (access("/dev/fd/0", F_OK) == 0) {
        char text[100] = "", path[40];

        expect(ARGS("--output", "/dev/stdout", "a.c"), NULL, 0, NULL, NULL);
        fd = open("gone", O_RDWR | O_CREAT, 0600);
        CHECK(fd >= 0 && write(fd, "a longer old text", 17) == 17 && unlink("gone") == 0);
        snprintf(path, sizeof path, "/dev/fd/%d", fd);
        expect(ARGS("--output", path, "a.c"), NULL, 0, "", NULL);
        CHECK(pread(fd, text, sizeof text - 1, 0) == 6);
        CHECK_TEXT(text, "int c;");
        close(fd);
    }
    CHECK(unlink("a.c") == 0 && unlink("b") == 0 && unlink("link") == 0 &&
          unlink("dangling") == 0 && unlink("later") == 0);
}

static void test_max_size(void)
{
    size_t size = (1 << 20) + 1;
    char *text = check_memory(malloc(size));
    tool_result r;

    memset(text, ' ', size);
    tool_write("a.c", text, size - 1);
    r = run_tool(ARGS("--max-size", "1", "a.c"), NULL, NULL);
    CHECK(r.code == 0 && r.out_length == size - 1);
    tool_result_free(&r);
    tool_write("a.c", text, size);
    free(text);
    expect(ARGS("--max-size", "1", "a.c"), NULL, 3, "", "a.c: larger than 1 MiB");
    expect(ARGS("--max-size=0", "--check", "a.c"), NULL, 0, "", NULL);
    expect(ARGS("--check", "a.c"), NULL, 0, "", NULL);
    expect(ARGS("--max-size", "", "a.c"), NULL, 2, "", "--max-size takes");
    expect(ARGS("--max-size", "1k", "a.c"), NULL, 2, "", "--max-size takes");
    expect(ARGS("--max-size", "99999999999999999999", "a.c"), NULL, 2, "", "--max-size takes");
    unlink("a.c");
}

static void test_usage(void)
{
    tool_write("a.c", "a", 1);
    tool_write("-b.c", "b", 1);
    tool_write("a.txt", "a", 1);
    expect(ARGS("--list-languages"), NULL, 0,
           "c: .c .h\n"
           "cpp: .cpp .cc .cxx .c++ .C .hpp .hh .hxx .h++ .H .ipp .tpp .inl\n"
           "python: .py .pyi .pyw\n"
           "javascript: .js .mjs .cjs\n",
           NULL);
    expect(ARGS("--version"), NULL, 0, "tok " TOK_VERSION "\n", NULL);
    {
        tool_result r = run_tool(ARGS("--help"), NULL, NULL);

        CHECK(r.code == 0 && strncmp(r.out, "Usage: tok ", 11) == 0);
        tool_result_free(&r);
    }
    expect((const char *const[]){ NULL }, NULL, 2, "", "no file given");
    expect(ARGS("--what"), NULL, 2, "", "unknown option \"--what\"");
    expect(ARGS("-x"), NULL, 2, "", "unknown option \"-x\"");
    expect(ARGS("a.c", "a.c"), NULL, 2, "", "more than one file");
    expect(ARGS("a.c", "--lang"), NULL, 2, "", "--lang needs a value");
    expect(ARGS("--lang", "cobol", "a.c"), NULL, 2, "", "unknown language \"cobol\"");
    expect(ARGS("--format", "pdf", "a.c"), NULL, 2, "", "unknown format \"pdf\"");
    expect(ARGS("--color", "red", "a.c"), NULL, 2, "", "not \"red\"");
    expect(ARGS("--check", "--format", "json", "a.c"), NULL, 2, "", "--check has no --format");
    expect(ARGS("--check", "--line-numbers", "a.c"), NULL, 2, "", "--line-numbers works");
    expect(ARGS("--format", "json", "--line-numbers", "a.c"), NULL, 2, "", "--line-numbers works");
    expect(ARGS("-"), "a", 2, "", "standard input needs --lang");
    expect(ARGS("a.txt"), NULL, 2, "", "no language known for \"a.txt\"");
    expect(ARGS("--lang", "c++", "a.txt"), NULL, 0, "a", NULL);
    expect(ARGS("--", "-b.c"), NULL, 0, "b", NULL);
    expect(ARGS("missing.c"), NULL, 3, "", "missing.c: ");
    expect(ARGS("--lang", "c", "."), NULL, 3, "", ".: ");
    unlink("a.c");
    unlink("-b.c");
    unlink("a.txt");
}

/* ---- Colours by themselves need a terminal ---- */

/* Runs the tool with a pseudo terminal as standard output and returns whether
 * it wrote a colour. */
static bool colours_on_terminal(const char *no_colour, const char *when)
{
    int leader = posix_openpt(O_RDWR | O_NOCTTY), status;
    char text[200] = "";
    size_t used = 0;
    pid_t child;

    if (leader < 0 || grantpt(leader) != 0 || unlockpt(leader) != 0)
        tool_die("pseudo terminal");
    fflush(NULL);
    child = fork();
    if (child < 0)
        tool_die("fork");
    if (child == 0) {
        int follower = open(ptsname(leader), O_RDWR | O_NOCTTY);

        if (follower < 0 || dup2(follower, 1) < 0)
            _exit(99);
        close(leader);
        if (no_colour == NULL)
            unsetenv("NO_COLOR");
        else
            setenv("NO_COLOR", no_colour, 1);
        execl(tool_path, tool_path, "--color", when, "a.c", (char *)NULL);
        _exit(98);
    }
    if (waitpid(child, &status, 0) != child)
        tool_die("waitpid");
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    fcntl(leader, F_SETFL, O_NONBLOCK);
    while (used < sizeof text - 1) {
        ssize_t got = read(leader, text + used, sizeof text - 1 - used);

        if (got <= 0)
            break;
        used += (size_t)got;
    }
    close(leader);
    CHECK(strstr(text, "int") != NULL);
    return strchr(text, '\033') != NULL;
}

static void test_terminal(void)
{
    tool_write("a.c", "int a;\n", 7);
    CHECK(colours_on_terminal(NULL, "auto"));
    CHECK(colours_on_terminal("", "auto")); /* set, but empty */
    CHECK(!colours_on_terminal("1", "auto"));
    CHECK(colours_on_terminal("1", "always"));
    CHECK(!colours_on_terminal(NULL, "never"));
    unlink("a.c");
}

int main(int argc, char **argv)
{
    char *data;

    if (argc != 3) {
        fprintf(stderr, "usage: %s TOOL DATA_FOLDER\n", argv[0]);
        return 2;
    }
    data = realpath(argv[2], NULL);
    if (data == NULL)
        tool_die(argv[2]);
    tool_start(2, argv);
    test_ansi();
    test_line_numbers();
    test_html(data);
    test_json(data);
    test_tokens();
    test_check();
    test_output();
    test_replacing();
    test_max_size();
    test_usage();
    test_terminal();
    tool_finish();
    free(data);
    return check_result();
}
