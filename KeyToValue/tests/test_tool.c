/* The command line tool, run as a program. */
#define _XOPEN_SOURCE 700
#include "check.h"
#include "json_check.h"
#include "run_tool.h"

#include <sys/resource.h>
#include <sys/stat.h>

#define ARGS(...) (const char *const[]){ __VA_ARGS__, NULL }

static const char config[] = "# head\n"
                             "name = \"demo\"\n"
                             "port=\"8080\"\n"
                             "ratio=\"0.5\"\n"
                             "on=\"true\"\n"
                             "junk\n"
                             "list=[\"a\", \"b c\"]\n"
                             "empty=\"\"\n"
                             "none=[]\n"
                             "esc=\"a\\\"b\\nc\"\n"
                             "-dash=\"-value\"\n"
                             "name=\"twice\"\n";

/* Checks exit code and standard output; standard error is only shown. */
static void expect(const char *const *args, const char *input, int code, const char *out)
{
    tool_result r = run_tool(args, input, NULL);
    char name[200] = "";
    size_t i;

    for (i = 0; args[i] != NULL && strlen(name) + strlen(args[i]) < 190; i++)
        strcat(strcat(name, " "), args[i]);
    CONTEXT(name);
    CHECK_SIZE(r.code, code);
    CHECK_TEXT(r.out, out);
    if (code != 0)
        CHECK(r.err[0] != '\0');
    else
        CHECK_TEXT(r.err, "");
    tool_result_free(&r);
    CONTEXT("");
}

static void expect_error(const char *const *args, const char *input, int code, const char *err)
{
    tool_result r = run_tool(args, input, NULL);

    CONTEXT(args[0]);
    CHECK_SIZE(r.code, code);
    CHECK_TEXT(r.out, "");
    CHECK_TEXT(r.err, err);
    tool_result_free(&r);
    CONTEXT("");
}

static void reset(const char *text)
{
    tool_write("f", text, strlen(text));
}

static void expect_file(const char *text)
{
    char *now = tool_read("f", NULL);

    CHECK_TEXT(now, text);
    free(now);
}

static void test_get(void)
{
    reset(config);
    expect(ARGS("get", "f", "name"), NULL, 0, "demo\n");
    expect(ARGS("get", "-", "x"), "x=\"from stdin\"", 0, "from stdin\n");
    expect(ARGS("get", "f", "list"), NULL, 0, "a\nb c\n");
    expect(ARGS("get", "f", "none"), NULL, 0, "");
    expect(ARGS("get", "f", "empty"), NULL, 0, "\n");
    expect(ARGS("get", "f", "esc"), NULL, 0, "a\\\"b\\nc\n");
    expect(ARGS("get", "--decode", "f", "esc"), NULL, 0, "a\"b\nc\n");
    expect(ARGS("get", "f", "missing"), NULL, 1, "");
    expect_error(ARGS("get", "f", "missing"), NULL, 1,
                 "k2v: missing: key not found\n"
                 "k2v: f: 1 malformed line ignored, see \"k2v check\"\n");

    expect(ARGS("get", "--type", "int", "f", "port"), NULL, 0, "8080\n");
    expect(ARGS("get", "--type=float", "f", "ratio"), NULL, 0, "0.5\n");
    expect(ARGS("get", "f", "on", "--type", "bool"), NULL, 0, "true\n");
    expect(ARGS("get", "--type", "string", "f", "name"), NULL, 0, "demo\n");
    expect(ARGS("get", "--type", "array", "f", "list"), NULL, 0, "a\nb c\n");
    expect(ARGS("get", "--type", "int", "f", "ratio"), NULL, 1, "");
    expect(ARGS("get", "--type", "float", "f", "name"), NULL, 1, "");
    expect(ARGS("get", "--type", "bool", "f", "port"), NULL, 1, "");
    expect(ARGS("get", "--type", "string", "f", "list"), NULL, 1, "");
    expect(ARGS("get", "--type", "int", "f", "list"), NULL, 1, "");
    expect(ARGS("get", "--type", "array", "f", "name"), NULL, 1, "");
    expect(ARGS("get", "--type", "int", "-", "a"), "a=\"9223372036854775808\"", 1, "");

    expect(ARGS("get", "--default", "none", "f", "missing"), NULL, 0, "none\n");
    expect(ARGS("get", "--default=-1", "f", "missing"), NULL, 0, "-1\n");
    expect(ARGS("get", "--default", "none", "f", "name"), NULL, 0, "demo\n");
    expect(ARGS("get", "--default", "", "--type", "int", "f", "missing"), NULL, 0, "\n");
    expect(ARGS("get", "--default", "1", "--type", "int", "f", "name"), NULL, 1, "");
    expect(ARGS("get", "--", "f", "-dash"), NULL, 0, "-value\n");
    expect(ARGS("get", "f", "--", "-dash"), NULL, 0, "-value\n");
}

static void test_list(void)
{
    static const char odd[] = "\xFF\\\"\x01=\"\xE2\x82\xAC\xE2\x82\xED\xA0\x80\"\n"
                              "k\\\"=\"\\\"\x7F\x1B[31m\xF5\"\na=[\"\t\",\"\xC0\x80\"]\n";
    uint64_t state = 5;
    tool_result r;
    int i;

    reset(config);
    expect(ARGS("list", "f"), NULL, 0,
           "scalar name=\"demo\"\nscalar port=\"8080\"\nscalar ratio=\"0.5\"\n"
           "scalar on=\"true\"\narray list=[\"a\",\"b c\"]\nscalar empty=\"\"\narray none=[]\n"
           "scalar esc=\"a\\\"b\\nc\"\nscalar -dash=\"-value\"\n");
    expect(ARGS("list", "--json", "-"), "a = \"x\\\"\xC3\xA9\"\n\nb=[\"1\",\"2\"]\nc=[]\nd=\"\xFF\"",
           0,
           "[\n"
           "  {\"key\": \"a\", \"line\": 1, \"kind\": \"scalar\", \"value\": \"x\\\\\\\"\xC3\xA9\"},\n"
           "  {\"key\": \"b\", \"line\": 3, \"kind\": \"array\", \"value\": [\"1\", \"2\"]},\n"
           "  {\"key\": \"c\", \"line\": 4, \"kind\": \"array\", \"value\": []},\n"
           "  {\"key\": \"d\", \"line\": 5, \"kind\": \"scalar\", \"value\": \"\\ufffd\", "
           "\"exact\": false}\n"
           "]\n");
    expect(ARGS("list", "--json", "-"), "", 0, "[\n]\n");
    expect(ARGS("list", "-"), "", 0, "");

    r = run_tool(ARGS("--strict", "list", "--json", "-"), odd, NULL);
    CHECK_SIZE(r.code, 0);
    CHECK(json_is_valid(r.out, r.out_length));
    tool_result_free(&r);

    /* Any bytes as keys, values and items. */
    for (i = 0; i < 60; i++) {
        char text[1000];
        size_t n = 0, j;
        int line;

        for (line = 0; line < 8; line++) {
            n += (size_t)sprintf(text + n, "%c%d", 'a' + line, i);
            for (j = random_below(&state, 9); j > 0; j--)
                text[n++] = (char)(128 + random_below(&state, 128));
            n += (size_t)sprintf(text + n, line % 2 ? "=[\"" : "=\"x");
            for (j = 1 + random_below(&state, 30); j > 0; j--) {
                char c = (char)(1 + random_below(&state, 255));

                text[n++] = c == '\n' || c == '"' || c == '\\' ? '?' : c;
            }
            n += (size_t)sprintf(text + n, line % 2 ? "\"]\n" : "\"\n");
        }
        text[n] = '\0';
        r = run_tool(ARGS("--strict", "list", "--json", "-"), text, NULL);
        CHECK_SIZE(r.code, 0);
        CHECK(json_is_valid(r.out, r.out_length));
        tool_result_free(&r);
    }
}

static void test_check(void)
{
    reset(config);
    expect_error(ARGS("check", "f"), NULL, 1,
                 "f:6:1: error: missing '=' after the key\n"
                 "f:12:1: warning: repeated key, the entry in line 2 is used\n");
    expect_error(ARGS("check", "-"), "a=\"1\"\na=\"2\"\n", 0,
                 "-:2:1: warning: repeated key, the entry in line 1 is used\n");
    expect(ARGS("check", "-"), "a=\"1\"\n", 0, "");
    expect(ARGS("check", "-"), "", 0, "");
    expect_error(ARGS("--strict", "check", "f"), NULL, 3,
                 "f:6:1: error: missing '=' after the key\n");
}

static void test_strict(void)
{
    reset(config);
    expect(ARGS("--strict", "get", "f", "name"), NULL, 3, "");
    expect(ARGS("get", "--strict", "f", "name"), NULL, 3, "");
    expect(ARGS("list", "--strict", "f"), NULL, 3, "");
    expect(ARGS("set", "--strict", "f", "name", "x"), NULL, 3, "");
    expect(ARGS("unset", "--strict", "f", "name"), NULL, 3, "");
    expect(ARGS("export", "--strict", "f"), NULL, 3, "");
    expect_file(config);
    expect(ARGS("--strict", "get", "-", "a"), "a=\"1\"\na=\"2\"\n", 0, "1\n");
}

static void test_set(void)
{
    struct stat info;

    reset("# c\n a = \"1\"  \nb=\"2\"");
    expect(ARGS("set", "f", "a", "x y"), NULL, 0, "");
    expect_file("# c\n a = \"x y\"  \nb=\"2\"");
    expect(ARGS("set", "--", "f", "-k", "-5"), NULL, 0, "");
    expect(ARGS("set", "--array", "f", "b", "p", "q,r"), NULL, 0, "");
    expect(ARGS("set", "--array", "f", "none"), NULL, 0, "");
    expect(ARGS("set", "--encode", "f", "e", "say \"hi\"\n\\"), NULL, 0, "");
    expect(ARGS("set", "--array", "--encode", "f", "n", "1\n", "\""), NULL, 0, "");
    expect_file("# c\n a = \"x y\"  \nb=[\"p\",\"q,r\"]\n-k=\"-5\"\nnone=[]\n"
                "e=\"say \\\"hi\\\"\\n\\\\\"\nn=[\"1\\n\",\"\\\"\"]\n");
    expect(ARGS("get", "--decode", "f", "e"), NULL, 0, "say \"hi\"\n\\\n");

    /* Refused values leave the file alone. */
    reset("a=\"1\"\n");
    expect(ARGS("set", "f", "a", "\""), NULL, 1, "");
    expect(ARGS("set", "f", "bad=key", "1"), NULL, 1, "");
    expect(ARGS("set", "--array", "f", "a", ""), NULL, 1, "");
    expect(ARGS("set", "--encode", "f", "", "1"), NULL, 1, "");
    expect_file("a=\"1\"\n");

    expect(ARGS("set", "new", "a", "1"), NULL, 3, "");
    CHECK(stat("new", &info) != 0);
    expect(ARGS("set", "--create", "new", "a", "1"), NULL, 0, "");
    expect(ARGS("get", "new", "a"), NULL, 0, "1\n");
    CHECK(unlink("new") == 0);
    expect(ARGS("set", "--create", "none/new", "a", "1"), NULL, 3, "");

    CHECK(chmod("f", 0444) == 0);
    expect(ARGS("set", "f", "a", "2"), NULL, 3, "");
    expect(ARGS("unset", "f", "a"), NULL, 3, "");
    expect_file("a=\"1\"\n");
    CHECK(chmod("f", 0644) == 0);
}

static void test_unset(void)
{
    reset("a=\"1\"\n# c\na=\"2\"\nb=\"3\"\n");
    expect(ARGS("unset", "f", "a"), NULL, 0, "");
    expect_file("# c\nb=\"3\"\n");
    expect(ARGS("unset", "f", "a"), NULL, 1, "");
    expect_file("# c\nb=\"3\"\n");
}

static void test_export(void)
{
    char *script;
    FILE *shell;
    char out[100] = "";
    size_t got;
    tool_result r;

    expect(ARGS("export", "-"), "A=\"x 'y' $(z)\"\n_b1=\"\\n\"\n", 0,
           "A='x '\\''y'\\'' $(z)'\n_b1='\\n'\n");
    expect(ARGS("export", "-"), "A=\"1\"\n1b=\"2\"\n", 1, "");
    expect(ARGS("export", "-"), "A=\"1\"\nb-c=\"2\"\n", 1, "");
    expect(ARGS("export", "-"), "A=[\"1\"]\n", 1, "");
    /* No escape sequence from a file reaches the terminal. */
    expect_error(ARGS("export", "-"), "a\x1B[2J\rb\x7F=\"1\"\n", 1,
                 "k2v: a?[2J?b?: not a name for a shell variable\n");

    /* A shell must see exactly the decoded text. */
    r = run_tool(ARGS("export", "--decode", "-"), "A=\"'`$x\\\\\\n\\\"*' ;\"\n", NULL);
    CHECK_SIZE(r.code, 0);
    script = check_memory(malloc(r.out_length + 100));
    sprintf(script, "%sprintf '%%s' \"$A\"\n", r.out);
    tool_write("script", script, strlen(script));
    shell = popen("sh ./script", "r");
    CHECK(shell != NULL);
    if (shell != NULL) {
        got = fread(out, 1, sizeof out - 1, shell);
        out[got] = '\0';
        CHECK(pclose(shell) == 0);
        CHECK_TEXT(out, "'`$x\\\n\"*' ;");
    }
    unlink("script");
    free(script);
    tool_result_free(&r);
}

static void test_usage(void)
{
    tool_result r = run_tool(ARGS("--help"), NULL, NULL);

    CHECK_SIZE(r.code, 0);
    CHECK(strncmp(r.out, "Usage: k2v", 10) == 0);
    CHECK_TEXT(r.err, "");
    tool_result_free(&r);
    expect(ARGS("--version"), NULL, 0, "k2v " K2V_VERSION "\n");

    reset(config);
    expect((const char *const[]){ NULL }, NULL, 2, "");
    expect(ARGS("frobnicate", "f"), NULL, 2, "");
    expect(ARGS("get", "f"), NULL, 2, "");
    expect(ARGS("get", "f", "a", "b"), NULL, 2, "");
    expect(ARGS("list"), NULL, 2, "");
    expect(ARGS("set", "f", "a"), NULL, 2, "");
    expect(ARGS("set", "f", "a", "-5"), NULL, 2, "");
    expect(ARGS("set", "--array", "f"), NULL, 2, "");
    expect(ARGS("set", "-", "a", "1"), "a=\"1\"", 2, "");
    expect(ARGS("unset", "-", "a"), "a=\"1\"", 2, "");
    expect(ARGS("get", "--type", "colour", "f", "a"), NULL, 2, "");
    expect(ARGS("get", "f", "a", "--type"), NULL, 2, "");
    expect(ARGS("get", "f", "a", "--default"), NULL, 2, "");
    expect(ARGS("get", "--json", "f", "a"), NULL, 2, "");
    expect(ARGS("list", "--bogus", "f"), NULL, 2, "");
    expect_file(config);

    expect(ARGS("get", "missing", "a"), NULL, 3, "");
    expect(ARGS("get", ".", "a"), NULL, 3, "");
    expect_error(ARGS("get", "missing", "a"), NULL, 3,
                 "k2v: missing: No such file or directory\n");
    if (access("/dev/full", W_OK) == 0) {
        r = run_tool(ARGS("get", "f", "name"), NULL, "/dev/full");
        CHECK_SIZE(r.code, 3);
        CHECK(r.err[0] != '\0');
        tool_result_free(&r);
    }
}

static void test_max_size(void)
{
    size_t size = (1 << 20) + 1;
    char *text = check_memory(malloc(size));

    memset(text, ' ', size);
    memcpy(text, "a=\"1\"\n", 6);
    tool_write("f", text, size - 1);
    expect(ARGS("get", "--max-size", "1", "f", "a"), NULL, 0, "1\n");
    tool_write("f", text, size);
    expect_error(ARGS("get", "--max-size", "1", "f", "a"), NULL, 3,
                 "k2v: f: larger than 1 MiB, see --max-size\n");
    expect(ARGS("set", "--max-size=1", "f", "a", "2"), NULL, 3, "");
    expect(ARGS("get", "--max-size", "0", "f", "a"), NULL, 0, "1\n");
    expect(ARGS("get", "f", "a"), NULL, 0, "1\n");
    free(text);
    expect(ARGS("get", "--max-size", "", "f", "a"), NULL, 2, "");
    expect(ARGS("get", "--max-size", "-1", "f", "a"), NULL, 2, "");
    expect(ARGS("get", "--max-size", "99999999999999999999", "f", "a"), NULL, 2, "");
    expect(ARGS("get", "f", "a", "--max-size"), NULL, 2, "");
}

/* Processor time of all runs so far. */
static double tool_seconds(void)
{
    struct rusage used;

    getrusage(RUSAGE_CHILDREN, &used);
    return (double)(used.ru_utime.tv_sec + used.ru_stime.tv_sec) +
           (double)(used.ru_utime.tv_usec + used.ru_stime.tv_usec) / 1e6;
}

/* Printing an array must not cost items times length of the key. */
static void test_long_array(void)
{
    const char *const *const commands[] = { ARGS("list", "f"), ARGS("list", "--json", "f") };
    size_t length = 1000000, items = 300000, i;
    char *text = check_memory(malloc(length + 4 * items + 10)), *to = text;
    double start, load;
    tool_result r;

    memset(to, 'k', length);
    to += length;
    to += sprintf(to, "=[\"a\"");
    for (i = 1; i < items; i++)
        to += sprintf(to, ",\"a\"");
    to += sprintf(to, "]\n");
    tool_write("f", text, (size_t)(to - text));
    free(text);

    start = tool_seconds();
    expect(ARGS("check", "f"), NULL, 0, "");
    load = tool_seconds() - start;
    for (i = 0; i < 2; i++) {
        start = tool_seconds();
        r = run_tool(commands[i], NULL, NULL);
        CHECK(r.code == 0 && r.out_length > length + 4 * items);
        CHECK(tool_seconds() - start < 20 * load + 1);
        tool_result_free(&r);
    }
}

int main(int argc, char **argv)
{
    tool_start(argc, argv);
    test_get();
    test_list();
    test_check();
    test_strict();
    test_set();
    test_unset();
    test_export();
    test_usage();
    test_max_size();
    test_long_array();
    unlink("f");
    tool_finish();
    return check_result();
}
