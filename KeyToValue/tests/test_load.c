/* The file format: what is read, what is refused, and where. */
#include "check.h"

/* ---- Entries ---- */

typedef struct lookup_row {
    const char *file, *key, *value; /* value NULL: the key must be missing */
} lookup_row;

static const lookup_row scalars[] = {
    /* The examples of the format description. */
    { "a=\"1\"", "a", "1" },
    { "  ab  =  \"1\"  \n", "ab", "1" },
    { "a =\"1\"\n", "a", "1" },
    { "K=\"1\"\nk=\"2\"\n", "k", "2" },
    { "K=\"1\"\nk=\"2\"\n", "K", "1" },
    { "   #a=\"1\"\na=\"3\"\n", "a", "3" },
    { "a=\"\"\n", "a", "" },
    { "a=\"1\"\na=\"2\"\n", "a", "1" },
    { "a=\"[1]\"\n", "a", "[1]" },
    { "a=\"1\";\n", "a", NULL },
    { "a=[\"1\",\"2\"\n", "a", NULL },
    { "a=x\na=\"2\"\n", "a", "2" },
    /* Keys. */
    { "max size =\"1\"", "max size", "1" },
    { "a#b=\"1\"", "a#b", "1" },
    { "a[0]=\"1\"", "a[0]", "1" },
    { "[s]=\"1\"", "[s]", "1" },
    { "it's, a.b=\"1\"", "it's, a.b", "1" },
    { "a\\=b=\"1\"", "a\\=b", "1" },
    { "a\\=b=\"1\"", "a=b", NULL },
    { "a\\\"b=\"1\"", "a\\\"b", "1" },
    { "a\\\\=\"1\"", "a\\\\", "1" },
    { "a\\\\ =\"1\"", "a\\\\", "1" },
    { "a\\ b=\"1\"", "a\\ b", "1" },
    { "a\\ =\"1\"", "a\\", NULL }, /* neither "a\" nor "a\ " is a key */
    { "a\\ =\"1\"", "a\\ ", NULL },
    { "\ta=\"1\"", "\ta", "1" },
    { "\ta=\"1\"", "a", NULL },
    { "a\t=\"1\"", "a\t", "1" },
    { "\t=\"1\"", "\t", "1" },
    { "\xC3\xA9t\xC3\xA9=\"\xE2\x82\xAC\"", "\xC3\xA9t\xC3\xA9", "\xE2\x82\xAC" },
    { "\xFF\x01=\"\xFE\"", "\xFF\x01", "\xFE" },
    /* Values. */
    { "k=\" x \"", "k", " x " },
    { "k=\"1 # 2\"", "k", "1 # 2" },
    { "k=\"a=b,'c'[d]\"", "k", "a=b,'c'[d]" },
    { "k=\"x\\\"y\"", "k", "x\\\"y" },
    { "k=\"x\\\\\"", "k", "x\\\\" },
    { "k=\"x\\ny\"", "k", "x\\ny" },
    { "k=\"\tx\"", "k", "\tx" },
    /* Line endings and the byte order mark. */
    { "a=\"1\"\r\nb=\"2\"\r\n", "a", "1" },
    { "a=\"1\"\r\nb=\"2\"\r\n", "b", "2" },
    { "a=\"1\"\r", "a", NULL },
    { "a=\"1\"\r\r\n", "a", NULL },
    { "a=\"x\ry\"\n", "a", "x\ry" },
    { "\xEF\xBB\xBF" "a=\"1\"\n", "a", "1" },
    { "\xEF\xBB\xBF" "a=\"1\"\n", "\xEF\xBB\xBF" "a", NULL },
    { "#\n\xEF\xBB\xBF" "a=\"1\"\n", "\xEF\xBB\xBF" "a", "1" },
    /* A later line loads whatever is wrong with an earlier one. */
    { "junk\na=\"1\"", "a", "1" },
    { "a=\"open\nb=\"1\"", "b", "1" },
    { "a=[\nb=\"1\"", "b", "1" },
    /* Comments. */
    { "\t#a=\"1\"\n", "#a", NULL },
    { " \t #a=\"1\"\n", "#a", NULL },
};

static void test_scalars(void)
{
    size_t i;

    for (i = 0; i < sizeof scalars / sizeof scalars[0]; i++) {
        const lookup_row *row = &scalars[i];
        k2v_doc *doc = load_text(row->file);
        const char *text = "untouched";
        size_t length = 77;

        CONTEXT(row->file);
        if (row->value != NULL) {
            CHECK_STATUS(k2v_get_string(doc, row->key, &text, &length), K2V_OK);
            CHECK_TEXT(text, row->value);
            CHECK_SIZE(length, strlen(row->value));
            CHECK(k2v_has(doc, row->key));
        } else {
            CHECK_STATUS(k2v_get_string(doc, row->key, &text, &length), K2V_ERR_NO_KEY);
            CHECK_TEXT(text, "untouched");
            CHECK_SIZE(length, 77);
            CHECK(!k2v_has(doc, row->key));
        }
        CHECK_WRITTEN(doc, row->file);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

typedef struct array_row {
    const char *file;
    size_t count;
    const char *items[5];
} array_row;

static const array_row arrays[] = {
    { "k=[]", 0, { 0 } },
    { "k=[ ]", 0, { 0 } },
    { "k=[   ]", 0, { 0 } },
    { "k=[\"\"]", 0, { 0 } },
    { "k=[ \"\" ]", 0, { 0 } },
    { "k=[\"1\"]", 1, { "1" } },
    { "k=[\"a,b\",\"c\"]", 2, { "a,b", "c" } },
    { "k=[\" a\",\"b \"]", 2, { " a", "b " } },
    { "k=[\"[1]\",\"]\",\"[\"]", 3, { "[1]", "]", "[" } },
    /* Spaces around items never make or lose any. */
    { "k=[\"1\", \"2\", \"3\"]", 3, { "1", "2", "3" } },
    { "k=[\"1\", \"2\", \"3\", \"4\", \"5\"]", 5, { "1", "2", "3", "4", "5" } },
    { "k=[\"1\",\"2\" ]", 2, { "1", "2" } },
    { "k=[ \"1\" ]", 1, { "1" } },
    { "k=[ \"1\",\"2\"]", 2, { "1", "2" } },
    { "  k  =  [  \"1\"  ,  \"2\"  ]  ", 2, { "1", "2" } },
    /* A backslash keeps the character after it. */
    { "k=[\"x\\\"y\",\"z\"]", 2, { "x\\\"y", "z" } },
    { "k=[\"\\\\\",\"\\\\\\\"\"]", 2, { "\\\\", "\\\\\\\"" } },
    { "k=[\"\\,\",\"\\]\"]", 2, { "\\,", "\\]" } },
};

static void test_arrays(void)
{
    size_t i, j;

    for (i = 0; i < sizeof arrays / sizeof arrays[0]; i++) {
        const array_row *row = &arrays[i];
        k2v_doc *doc = load_text(row->file);
        k2v_kind kind = K2V_SCALAR;
        size_t count = 99;

        CONTEXT(row->file);
        CHECK_SIZE(k2v_diagnostic_count(doc), 0);
        CHECK_STATUS(k2v_get_kind(doc, "k", &kind), K2V_OK);
        CHECK(kind == K2V_ARRAY);
        CHECK_STATUS(k2v_get_count(doc, "k", &count), K2V_OK);
        CHECK_SIZE(count, row->count);
        for (j = 0; j < row->count; j++) {
            const char *item = NULL;
            size_t length = 0;

            CHECK_STATUS(k2v_get_item(doc, "k", j, &item, &length), K2V_OK);
            CHECK_TEXT(item, row->items[j]);
            CHECK_SIZE(length, strlen(row->items[j]));
        }
        CHECK_STATUS(k2v_get_item(doc, "k", row->count, &(const char *){ NULL }, NULL),
                     K2V_ERR_INDEX);
        CHECK_WRITTEN(doc, row->file);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

/* ---- Diagnostics ---- */

typedef struct issue_row {
    const char *line;
    k2v_issue issue;
    size_t column;
} issue_row;

static const issue_row issues[] = {
    { "junk", K2V_ISSUE_NO_EQUALS, 1 },
    { "  junk", K2V_ISSUE_NO_EQUALS, 3 },
    { "[s]", K2V_ISSUE_NO_EQUALS, 1 },
    { "a\\=\"1\"", K2V_ISSUE_NO_EQUALS, 1 },
    { "junk\\", K2V_ISSUE_NO_EQUALS, 1 },
    { "\"junk\"", K2V_ISSUE_NO_EQUALS, 1 },
    { "=\"x\"", K2V_ISSUE_EMPTY_KEY, 1 },
    { "  =\"\"", K2V_ISSUE_EMPTY_KEY, 3 },
    { "a\"b=\"1\"", K2V_ISSUE_QUOTE_IN_KEY, 2 },
    { "\"a\"=\"1\"", K2V_ISSUE_QUOTE_IN_KEY, 1 },
    { "a\\ =\"1\"", K2V_ISSUE_ESCAPED_SPACE, 2 },
    { " a\\\\\\   =\"1\"", K2V_ISSUE_ESCAPED_SPACE, 5 },
    { "\\ =\"1\"", K2V_ISSUE_ESCAPED_SPACE, 1 },
    { "a=", K2V_ISSUE_NO_VALUE, 3 },
    { "a=  ", K2V_ISSUE_NO_VALUE, 5 },
    { "a=1", K2V_ISSUE_UNQUOTED_VALUE, 3 },
    { "a='1'", K2V_ISSUE_UNQUOTED_VALUE, 3 },
    { "a=b=\"x\"", K2V_ISSUE_UNQUOTED_VALUE, 3 },
    { "a= \t\"x\"", K2V_ISSUE_UNQUOTED_VALUE, 4 },
    { "a=\"x", K2V_ISSUE_OPEN_STRING, 3 },
    { "a=\"x\\\"", K2V_ISSUE_OPEN_STRING, 3 },
    { "a=\"", K2V_ISSUE_OPEN_STRING, 3 },
    { "a=\"\\", K2V_ISSUE_OPEN_STRING, 3 },
    { "a=[\"x", K2V_ISSUE_OPEN_STRING, 4 },
    { "a=\"1\" # c", K2V_ISSUE_TRAILING_TEXT, 7 },
    { "a=\"1\",", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=\"1\";", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=\"b\"c\"", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=\"b\"c\\\"", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=[\"1\"]]", K2V_ISSUE_TRAILING_TEXT, 8 },
    { "a=[] x", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=\"1\"\t", K2V_ISSUE_TRAILING_TEXT, 6 },
    { "a=[\"1\"", K2V_ISSUE_OPEN_ARRAY, 7 },
    { "a=[\"1\",\"2\"", K2V_ISSUE_OPEN_ARRAY, 11 },
    { "a=[", K2V_ISSUE_OPEN_ARRAY, 4 },
    { "a=[\"1\", ", K2V_ISSUE_OPEN_ARRAY, 9 },
    { "a=[1]", K2V_ISSUE_UNQUOTED_ITEM, 4 },
    { "a=[\"1\"x]", K2V_ISSUE_UNQUOTED_ITEM, 7 },
    { "a=[abc]", K2V_ISSUE_UNQUOTED_ITEM, 4 },
    { "a=[\"1\"x,y\"2\"]", K2V_ISSUE_UNQUOTED_ITEM, 7 },
    { "a=[\"a\" \"b\"]", K2V_ISSUE_NO_COMMA, 8 },
    { "a=[\"a\" \"b\",]", K2V_ISSUE_NO_COMMA, 8 },
    { "a=[\"a\",\"\",\"b\"]", K2V_ISSUE_EMPTY_ITEM, 8 },
    { "a=[\"\",\"b\"]", K2V_ISSUE_EMPTY_ITEM, 4 },
    { "a=[\"a\",\"\"]", K2V_ISSUE_EMPTY_ITEM, 8 },
    { "a=[\"a\",]", K2V_ISSUE_EXTRA_COMMA, 7 },
    { "a=[\"a\" , ]", K2V_ISSUE_EXTRA_COMMA, 8 },
    { "a=[\"a\",,\"b\"]", K2V_ISSUE_EXTRA_COMMA, 8 },
    { "a=[,\"a\"]", K2V_ISSUE_EXTRA_COMMA, 4 },
    { "a=[[\"1\"]]", K2V_ISSUE_NESTED_ARRAY, 4 },
    { "a=[\"1\",[\"1\"]]", K2V_ISSUE_NESTED_ARRAY, 8 },
};

/* Puts the line between good ones and looks at the only diagnostic. */
static void check_issue(const char *line, size_t length, k2v_issue issue, size_t column)
{
    static const char before[] = "first=\"1\"\n\n", after[] = "\nlast=\"2\"\n";
    k2v_options strict = { .strict = true };
    k2v_diagnostic diagnostic = { 0, K2V_ISSUE_NONE, 0, 0, 0 };
    k2v_error error;
    k2v_doc *doc;
    char *file = check_memory(malloc(sizeof before + length + sizeof after));
    size_t size = 0;

    memcpy(file, before, sizeof before - 1);
    size += sizeof before - 1;
    memcpy(file + size, line, length);
    size += length;
    memcpy(file + size, after, sizeof after - 1);
    size += sizeof after - 1;

    doc = load_bytes(file, size);
    CHECK_SIZE(k2v_diagnostic_count(doc), 1);
    CHECK_STATUS(k2v_diagnostic_at(doc, 0, &diagnostic), K2V_OK);
    CHECK_SIZE(diagnostic.issue, issue);
    CHECK(diagnostic.severity == K2V_ERROR);
    CHECK_SIZE(diagnostic.line, 3);
    CHECK_SIZE(diagnostic.column, column);
    CHECK_TEXT(k2v_string_or(doc, "first", "?"), "1");
    CHECK_TEXT(k2v_string_or(doc, "last", "?"), "2");
    CHECK_SIZE(k2v_key_count(doc), 2);
    check_written(doc, file, size);
    k2v_doc_free(doc);

    /* The same problem ends a strict load. */
    doc = (k2v_doc *)&error;
    CHECK_STATUS(k2v_load(file, size, &strict, &doc, &error), K2V_ERR_SYNTAX);
    CHECK(doc == NULL);
    CHECK_STATUS(error.status, K2V_ERR_SYNTAX);
    CHECK_SIZE(error.diagnostic.issue, issue);
    CHECK_SIZE(error.diagnostic.line, 3);
    CHECK_SIZE(error.diagnostic.column, column);
    free(file);
}

static void test_issues(void)
{
    size_t i;

    for (i = 0; i < sizeof issues / sizeof issues[0]; i++) {
        CONTEXT(issues[i].line);
        check_issue(issues[i].line, strlen(issues[i].line), issues[i].issue, issues[i].column);
    }
    CONTEXT("NUL bytes");
    check_issue("a=\"x\0y\"", 7, K2V_ISSUE_NUL_BYTE, 5);
    check_issue("\0", 1, K2V_ISSUE_NUL_BYTE, 1);
    check_issue("# c\0", 4, K2V_ISSUE_NUL_BYTE, 4);
    check_issue("junk\0", 5, K2V_ISSUE_NUL_BYTE, 5);
    CONTEXT("");
}

static void test_warnings(void)
{
    static const char file[] = "a=\"1\"\r\n  a =\"2\"\r\n\tb=\"1\"\r\nc\t =\"1\"\r\na=[]\r\n";
    k2v_doc *doc = load_text(file);
    k2v_options strict = { .strict = true };
    k2v_diagnostic d;
    char text[100], small[5];

    CHECK_SIZE(k2v_diagnostic_count(doc), 4);
    CHECK_STATUS(k2v_diagnostic_at(doc, 0, &d), K2V_OK);
    CHECK(d.severity == K2V_WARNING && d.issue == K2V_ISSUE_REPEATED_KEY);
    CHECK_SIZE(d.line, 2);
    CHECK_SIZE(d.column, 3);
    CHECK_SIZE(d.first_line, 1);
    CHECK_SIZE(k2v_diagnostic_text(&d, text, sizeof text), strlen(text));
    CHECK_TEXT(text, "repeated key, the entry in line 1 is used");
    CHECK_SIZE(k2v_diagnostic_text(&d, small, sizeof small), strlen(text));
    CHECK_TEXT(small, "repe");
    CHECK_STATUS(k2v_diagnostic_at(doc, 1, &d), K2V_OK);
    CHECK(d.severity == K2V_WARNING && d.issue == K2V_ISSUE_TAB_AT_KEY_EDGE);
    CHECK_SIZE(d.line, 3);
    CHECK_SIZE(d.column, 1);
    CHECK_STATUS(k2v_diagnostic_at(doc, 2, &d), K2V_OK);
    CHECK_SIZE(d.issue, K2V_ISSUE_TAB_AT_KEY_EDGE);
    CHECK_SIZE(d.line, 4);
    CHECK_SIZE(d.column, 2);
    CHECK_STATUS(k2v_diagnostic_at(doc, 3, &d), K2V_OK);
    CHECK_SIZE(d.issue, K2V_ISSUE_REPEATED_KEY);
    CHECK_SIZE(d.line, 5);
    CHECK_SIZE(d.first_line, 1);
    CHECK_STATUS(k2v_diagnostic_at(doc, 4, &d), K2V_ERR_INDEX);
    k2v_doc_free(doc);

    /* Warnings do not stop a strict load. */
    CHECK_STATUS(k2v_load(file, strlen(file), &strict, &doc, NULL), K2V_OK);
    CHECK_SIZE(k2v_diagnostic_count(doc), 4);
    k2v_doc_free(doc);
}

/* Looking things up adds no diagnostics; problems are reported once. */
static void test_reported_once(void)
{
    k2v_doc *doc = load_text("junk\na=\"1\"\n");
    int i;

    for (i = 0; i < 3; i++) {
        k2v_has(doc, "a");
        k2v_has(doc, "b");
    }
    CHECK_SIZE(k2v_diagnostic_count(doc), 1);
    k2v_doc_free(doc);
}

/* Every message is a single printable line, also for numbers unknown to us. */
static void test_message_text(void)
{
    int i;

    for (i = 0; i <= 17; i++) {
        k2v_diagnostic d = { K2V_ERROR, (k2v_issue)i, 1, 1, 1 };
        char text[200];
        size_t length = k2v_diagnostic_text(&d, text, sizeof text), j;

        CHECK(length > 0 && length < 100);
        for (j = 0; j < length; j++)
            CHECK((unsigned char)text[j] >= 0x20 && (unsigned char)text[j] < 0x7F);
    }
    for (i = 0; i <= 19; i++)
        CHECK(strlen(k2v_status_text((k2v_status)i)) > 0);
    CHECK_SIZE(k2v_diagnostic_text(NULL, NULL, 0), strlen("no problem"));
    CHECK_TEXT(k2v_version(), K2V_VERSION);
}

/* ---- Files without entries, whole files ---- */

static void test_no_entries(void)
{
    static const char *const files[] = { "", "\n", "# c", "# c\n", "\n\n", "  \n\t\n \t", "junk",
                                         "a=1\r\nb=2\r\n", "\xEF\xBB\xBF", "\xEF\xBB" };
    static const size_t errors[] = { 0, 0, 0, 0, 0, 0, 1, 2, 0, 1 };
    size_t i;

    for (i = 0; i < sizeof files / sizeof files[0]; i++) {
        k2v_doc *doc = load_text(files[i]);
        k2v_cursor cursor = K2V_CURSOR_INIT;
        k2v_entry entry;

        CONTEXT(files[i]);
        CHECK_SIZE(k2v_key_count(doc), 0);
        CHECK(!k2v_has(doc, ""));
        CHECK(!k2v_has(doc, "a"));
        CHECK(!k2v_next(doc, &cursor, &entry));
        CHECK(!k2v_next(doc, &cursor, &entry));
        CHECK_SIZE(k2v_diagnostic_count(doc), errors[i]);
        CHECK_WRITTEN(doc, files[i]);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

static void test_iteration(void)
{
    static const char file[] = "# head\n\nb=\"1\"\njunk\na = [\"x\",\"y\"]\nb=\"2\"\n\nc=\"\"";
    k2v_doc *doc = load_text(file);
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry e;
    size_t line = 0;

    CHECK_SIZE(k2v_key_count(doc), 3);
    CHECK(k2v_next(doc, &cursor, &e));
    CHECK_TEXT(e.key, "b");
    CHECK(e.kind == K2V_SCALAR && e.count == 0 && e.line == 3);
    CHECK_TEXT(e.value, "1");
    CHECK(k2v_next(doc, &cursor, &e));
    CHECK_TEXT(e.key, "a");
    CHECK(e.kind == K2V_ARRAY && e.count == 2 && e.line == 5 && e.value == NULL);
    CHECK(k2v_next(doc, &cursor, &e));
    CHECK_TEXT(e.key, "c");
    CHECK(e.line == 8);
    CHECK_TEXT(e.value, "");
    CHECK(!k2v_next(doc, &cursor, &e));
    CHECK(!k2v_next(doc, &cursor, &e));
    CHECK_STATUS(k2v_get_line(doc, "a", &line), K2V_OK);
    CHECK_SIZE(line, 5);

    /* Line numbers follow a removal. */
    CHECK_STATUS(k2v_remove(doc, "b", NULL), K2V_OK);
    CHECK_STATUS(k2v_get_line(doc, "a", &line), K2V_OK);
    CHECK_SIZE(line, 4);
    CHECK_STATUS(k2v_get_line(doc, "c", &line), K2V_OK);
    CHECK_SIZE(line, 6);
    CHECK_STATUS(k2v_set_string(doc, "d", "1"), K2V_OK);
    CHECK_STATUS(k2v_get_line(doc, "d", &line), K2V_OK);
    CHECK_SIZE(line, 7);
    k2v_doc_free(doc);
}

/* NUL bytes cannot come from string literals with strlen(). */
static void test_nul_lines(void)
{
    static const char file[] = "a=\"1\"\nb=\"\0\"\nc=\"3\"\n\0\0";
    size_t size = sizeof file - 1;
    k2v_doc *doc = load_bytes(file, size);

    CHECK_TEXT(k2v_string_or(doc, "a", "?"), "1");
    CHECK(!k2v_has(doc, "b"));
    CHECK_TEXT(k2v_string_or(doc, "c", "?"), "3");
    CHECK_SIZE(k2v_diagnostic_count(doc), 2);
    check_written(doc, file, size);
    k2v_doc_free(doc);
}

static void test_arguments(void)
{
    k2v_error error;
    k2v_doc *doc = (k2v_doc *)&error;

    CHECK_STATUS(k2v_load("a", 1, NULL, NULL, &error), K2V_ERR_ARGUMENT);
    CHECK_STATUS(error.status, K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_load(NULL, 1, NULL, &doc, NULL), K2V_ERR_ARGUMENT);
    CHECK(doc == NULL);
    CHECK_STATUS(k2v_load(NULL, 0, NULL, &doc, &error), K2V_OK);
    CHECK_STATUS(error.status, K2V_OK);
    k2v_doc_free(doc);
    k2v_doc_free(NULL);
    CHECK_STATUS(k2v_new(NULL, NULL), K2V_ERR_ARGUMENT);
    CHECK_SIZE(k2v_diagnostic_count(NULL), 0);
    CHECK_SIZE(k2v_key_count(NULL), 0);
    CHECK(!k2v_has(NULL, "a"));
    CHECK(!k2v_next(NULL, NULL, NULL));
}

static void test_max_size(void)
{
    k2v_options options = { .max_size = 6 };
    k2v_error error;
    k2v_doc *doc;

    CHECK_STATUS(k2v_load("a=\"1\"\n", 6, &options, &doc, &error), K2V_OK);
    k2v_doc_free(doc);
    CHECK_STATUS(k2v_load("a=\"12\"\n", 7, &options, &doc, &error), K2V_ERR_SIZE);
    CHECK(doc == NULL);
    CHECK_STATUS(error.status, K2V_ERR_SIZE);
}

int main(void)
{
    test_scalars();
    test_arrays();
    test_issues();
    test_warnings();
    test_reported_once();
    test_message_text();
    test_no_entries();
    test_iteration();
    test_nul_lines();
    test_arguments();
    test_max_size();
    return check_result();
}
