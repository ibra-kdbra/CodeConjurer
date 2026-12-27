/* Reading, changing, writing and searching token lists. */
#include "check.h"

static tok_rules *c_rules;

static tok_list *c_list(const char *text)
{
    return tokenize_bytes(c_rules, text, strlen(text));
}

static void check_described(const tok_list *list, const char *expected)
{
    char *found = describe(list);

    CHECK_TEXT(found, expected);
    free(found);
}

/* ---- Building and changing ---- */

static void test_edits(void)
{
    tok_list *list = NULL;
    tok_token t;
    size_t size = 0, at = 42;
    char *text = NULL;

    CHECK_STATUS(tok_list_new(NULL, &list), TOK_OK);
    CHECK_SIZE(tok_count(list), 0);
    CHECK_STATUS(tok_get(list, 0, &t), TOK_ERR_INDEX);
    CHECK_STATUS(tok_delete(list, 0, 1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_delete(list, 0, 0), TOK_OK);
    CHECK_STATUS(tok_replace(list, 0, TOK_NUMBER, "1", 1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_insert(list, 1, TOK_NUMBER, "1", 1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_find(list, 0, TOK_ANY, NULL, 0, &at), TOK_NOT_FOUND);
    CHECK_STATUS(tok_list_renumber(list), TOK_OK);
    /* An empty list needs one byte. */
    CHECK_STATUS(tok_write_size(list, &size), TOK_OK);
    CHECK_SIZE(size, 1);
    CHECK_STATUS(tok_write_string(list, &text, &size), TOK_OK);
    CHECK_TEXT(text, "");
    CHECK_SIZE(size, 0);
    tok_free(text);
    tok_free(NULL);

    CHECK_STATUS(tok_insert(list, 0, TOK_VARIABLE, "b", 1), TOK_OK);
    CHECK_STATUS(tok_insert(list, 0, TOK_VARIABLE, "a", TOK_ZERO_TERMINATED), TOK_OK);
    CHECK_STATUS(tok_insert(list, 1, TOK_OPERATOR, "+-", 1), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, " \t\n", TOK_ZERO_TERMINATED), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, " ;", TOK_ZERO_TERMINATED), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_COMMENT, " ", 1), TOK_OK);
    check_described(list, "V:a O:+ V:b _ X:~; C:~");
    CHECK_STATUS(tok_replace(list, 1, TOK_OPERATOR, "-=", 2), TOK_OK);
    CHECK_STATUS(tok_delete(list, 3, 3), TOK_OK);
    check_described(list, "V:a O:-= V:b");
    CHECK_STATUS(tok_delete(list, 0, 1), TOK_OK);
    CHECK_STATUS(tok_delete(list, 1, 1), TOK_OK);
    check_described(list, "O:-=");
    /* Deleting the only token works, and the list goes on being usable. */
    CHECK_STATUS(tok_delete(list, 0, 1), TOK_OK);
    CHECK_SIZE(tok_count(list), 0);
    CHECK_STATUS(tok_append(list, TOK_NUMBER, "1", 1), TOK_OK);
    check_described(list, "N:1");

    /* What is refused changes nothing. */
    CHECK_STATUS(tok_append(list, (tok_type)10, "x", 1), TOK_ERR_TYPE);
    CHECK_STATUS(tok_append(list, (tok_type)-1, "x", 1), TOK_ERR_TYPE);
    CHECK_STATUS(tok_append(list, TOK_NUMBER, "", TOK_ZERO_TERMINATED), TOK_ERR_EMPTY);
    CHECK_STATUS(tok_append(list, TOK_NUMBER, "x", 0), TOK_ERR_EMPTY);
    CHECK_STATUS(tok_append(list, TOK_NUMBER, NULL, 0), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_append(NULL, TOK_NUMBER, "x", 1), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_insert(list, 2, TOK_NUMBER, "x", 1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_replace(list, 1, TOK_NUMBER, "x", 1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_replace(list, 0, (tok_type)10, "x", 1), TOK_ERR_TYPE);
    CHECK_STATUS(tok_replace(list, 0, TOK_NUMBER, "", 0), TOK_ERR_EMPTY);
    CHECK_STATUS(tok_delete(list, 0, 2), TOK_ERR_INDEX);
    CHECK_STATUS(tok_delete(list, 1, (size_t)-1), TOK_ERR_INDEX);
    CHECK_STATUS(tok_delete(list, 2, 0), TOK_ERR_INDEX);
    CHECK_STATUS(tok_delete(NULL, 0, 0), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_get(list, 0, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_get(NULL, 0, &t), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_list_new(NULL, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_list_renumber(NULL), TOK_ERR_ARGUMENT);
    CHECK_SIZE(tok_count(NULL), 0);
    CHECK_SIZE(at, 42);
    check_described(list, "N:1");
    tok_list_free(&list);
    CHECK(list == NULL);
    tok_list_free(&list);
}

/* A text may come from the token that is replaced or from a neighbour. */
static void test_own_text(void)
{
    tok_list *list = c_list("abc def");
    tok_token t;

    CHECK_STATUS(tok_get(list, 0, &t), TOK_OK);
    CHECK_STATUS(tok_replace(list, 0, TOK_VARIABLE, t.text + 1, 2), TOK_OK);
    CHECK_STATUS(tok_get(list, 0, &t), TOK_OK);
    CHECK_STATUS(tok_replace(list, 0, TOK_VARIABLE, t.text + 1, 1), TOK_OK);
    CHECK_STATUS(tok_get(list, 2, &t), TOK_OK);
    CHECK_STATUS(tok_insert(list, 0, TOK_VARIABLE, t.text, t.length), TOK_OK);
    check_described(list, "V:def V:c _ V:def");
    tok_list_free(&list);
}

/* Changes leave other positions alone, until the list is renumbered. */
static void test_positions(void)
{
    tok_list *list = c_list("a =\r\n  b;");
    tok_token t;

    CHECK_STATUS(tok_replace(list, 0, TOK_COMMENT, "/*\n*/", 5), TOK_OK);
    CHECK_STATUS(tok_insert(list, 1, TOK_SEPARATOR, " ", 1), TOK_OK);
    CHECK_STATUS(tok_get(list, 0, &t), TOK_OK);
    CHECK(!t.has_position && t.offset == 0 && t.line == 0 && t.column == 0);
    CHECK_STATUS(tok_get(list, 1, &t), TOK_OK);
    CHECK(!t.has_position && t.is_space);
    CHECK_STATUS(tok_get(list, 5, &t), TOK_OK);
    CHECK_TEXT(t.text, "b");
    CHECK(t.has_position && t.offset == 7 && t.line == 2 && t.column == 3);
    CHECK_STATUS(tok_list_renumber(list), TOK_OK);
    check_invariants(list, "/*\n*/  =\r\n  b;", 14);
    CHECK_STATUS(tok_get(list, 5, &t), TOK_OK);
    CHECK(t.has_position && t.offset == 12 && t.line == 3 && t.column == 3);
    tok_list_free(&list);

    /* A CR LF counts as one line end, even over two tokens. */
    CHECK_STATUS(tok_list_new(NULL, &list), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, "\r", 1), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, "\n", 1), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, "\r", 1), TOK_OK);
    CHECK_STATUS(tok_append(list, TOK_VARIABLE, "x", 1), TOK_OK);
    CHECK_STATUS(tok_list_renumber(list), TOK_OK);
    check_invariants(list, "\r\n\rx", 4);
    CHECK_STATUS(tok_get(list, 3, &t), TOK_OK);
    CHECK(t.line == 3 && t.column == 1);
    tok_list_free(&list);
}

/* ---- Writing back ---- */

static void test_writing(void)
{
    static const char source[] = "int a = \"x\"; // \0 end";
    tok_list *list = tokenize_bytes(c_rules, source, sizeof source - 1);
    char buffer[64], *text = NULL;
    size_t needed = 0, length = 0;

    CHECK_STATUS(tok_write_size(list, &needed), TOK_OK);
    CHECK_SIZE(needed, sizeof source);

    /* The zero byte is written, and nothing behind it. */
    memset(buffer, 'x', sizeof buffer);
    needed = 0;
    CHECK_STATUS(tok_write_buffer(list, buffer, sizeof source, &needed), TOK_OK);
    CHECK_SIZE(needed, sizeof source);
    CHECK(memcmp(buffer, source, sizeof source) == 0);
    CHECK(buffer[sizeof source] == 'x');

    /* One byte too little: nothing is written, the size is reported. */
    memset(buffer, 'x', sizeof buffer);
    needed = 0;
    CHECK_STATUS(tok_write_buffer(list, buffer, sizeof source - 1, &needed), TOK_ERR_BUFFER);
    CHECK_SIZE(needed, sizeof source);
    CHECK(buffer[0] == 'x');
    CHECK_STATUS(tok_write_buffer(list, NULL, 0, &needed), TOK_ERR_BUFFER);
    CHECK_STATUS(tok_write_buffer(list, buffer, sizeof buffer, NULL), TOK_OK);
    CHECK_STATUS(tok_write_buffer(list, NULL, 1, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_write_buffer(NULL, buffer, 1, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_write_size(list, NULL), TOK_ERR_ARGUMENT);

    CHECK_STATUS(tok_write_string(list, &text, &length), TOK_OK);
    CHECK_SIZE(length, sizeof source - 1);
    CHECK(memcmp(text, source, sizeof source) == 0);
    tok_free(text);
    CHECK_STATUS(tok_write_string(NULL, &text, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_write_string(list, NULL, NULL), TOK_ERR_ARGUMENT);
    tok_list_free(&list);
}

static void test_check(void)
{
    tok_list *list = c_list("a = f (1);");
    size_t index = 42;
    bool same = false;

    CHECK_STATUS(tok_list_check(list, c_rules, &same, &index), TOK_OK);
    CHECK(same && index == 42);
    /* "a" and "7" next to each other are the name "a7". */
    CHECK_STATUS(tok_insert(list, 1, TOK_NUMBER, "7", 1), TOK_OK);
    CHECK_STATUS(tok_list_check(list, c_rules, &same, &index), TOK_OK);
    CHECK(!same && index == 0);
    CHECK_STATUS(tok_replace(list, 1, TOK_OPERATOR, "+", 1), TOK_OK);
    CHECK_STATUS(tok_list_check(list, c_rules, &same, NULL), TOK_OK);
    CHECK(same);
    /* Without its "(", "f" is no function any more. */
    CHECK_STATUS(tok_delete(list, 7, 1), TOK_OK);
    CHECK_STATUS(tok_list_check(list, c_rules, &same, &index), TOK_OK);
    CHECK(!same && index == 5);
    tok_list_free(&list);

    /* One list is the beginning of the other. */
    list = c_list("a");
    CHECK_STATUS(tok_append(list, TOK_SEPARATOR, " ;", 2), TOK_OK);
    CHECK_STATUS(tok_list_check(list, c_rules, &same, &index), TOK_OK);
    CHECK(!same && index == 1);
    CHECK_STATUS(tok_list_check(list, NULL, &same, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_list_check(NULL, c_rules, &same, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_list_check(list, c_rules, NULL, NULL), TOK_ERR_ARGUMENT);
    tok_list_free(&list);
}

/* ---- Searching ---- */

enum { NOTHING = -1 };

static int find(const char *source, size_t start, int type, const char *text)
{
    tok_list *list = c_list(source);
    size_t index = 4242;
    tok_status status = tok_find(list, start, type, text, TOK_ZERO_TERMINATED, &index);

    CONTEXT(source);
    CHECK(status == TOK_OK || status == TOK_NOT_FOUND);
    CHECK((status == TOK_OK) == (index != 4242));
    tok_list_free(&list);
    CONTEXT("");
    return status == TOK_OK ? (int)index : NOTHING;
}

static int find_level(const char *source, size_t start, int type, const char *text)
{
    tok_list *list = c_list(source);
    size_t index = 4242;
    tok_status status = tok_find_level(list, start, type, text, TOK_ZERO_TERMINATED, &index);

    CHECK(status == TOK_OK || status == TOK_NOT_FOUND);
    CHECK((status == TOK_OK) == (index != 4242));
    tok_list_free(&list);
    return status == TOK_OK ? (int)index : NOTHING;
}

static int partner(const char *source, size_t index)
{
    tok_list *list = c_list(source);
    size_t found = 4242;
    tok_status status = tok_find_partner(list, index, &found);

    CHECK(status == TOK_OK || status == TOK_NOT_FOUND);
    tok_list_free(&list);
    return status == TOK_OK ? (int)found : NOTHING;
}

static void test_find(void)
{
    tok_list *list;
    size_t index = 42;

    /* a _ = _ f ( a , _ 1 ) */
    CHECK(find("a = f(a, 1)", 0, TOK_VARIABLE, NULL) == 0);
    CHECK(find("a = f(a, 1)", 1, TOK_VARIABLE, NULL) == 6);
    CHECK(find("a = f(a, 1)", 1, TOK_ANY, "a") == 6);
    CHECK(find("a = f(a, 1)", 0, TOK_NUMBER, "1") == 9);
    CHECK(find("a = f(a, 1)", 0, TOK_NUMBER, "a") == NOTHING);
    CHECK(find("a = f(a, 1)", 0, TOK_ANY, "") == NOTHING);
    CHECK(find("a = f(a, 1)", 3, TOK_ANY, NULL) == 3);
    CHECK(find("a = f(a, 1)", 11, TOK_ANY, NULL) == NOTHING);
    CHECK(find("a = f(a, 1)", 10, TOK_ANY, ")") == 10);
    /* A space behind the comma is a token of its own. */
    CHECK(find("a , b", 0, TOK_SEPARATOR, ",") == 2);

    list = c_list("a, b");
    CHECK_STATUS(tok_find(list, 0, TOK_ANY, "bcd", 1, &index), TOK_OK);
    CHECK_SIZE(index, 3);
    CHECK_STATUS(tok_find(list, 5, TOK_ANY, "a", 1, &index), TOK_ERR_INDEX);
    CHECK_STATUS(tok_find(list, 0, 10, "a", 1, &index), TOK_ERR_TYPE);
    CHECK_STATUS(tok_find(list, 0, -2, "a", 1, &index), TOK_ERR_TYPE);
    CHECK_STATUS(tok_find(NULL, 0, TOK_ANY, "a", 1, &index), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_find(list, 0, TOK_ANY, "a", 1, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_find_level(list, 5, TOK_ANY, "a", 1, &index), TOK_ERR_INDEX);
    CHECK_STATUS(tok_find_partner(list, 4, &index), TOK_ERR_INDEX);
    CHECK_STATUS(tok_find_partner(list, 0, NULL), TOK_ERR_ARGUMENT);
    CHECK_SIZE(index, 3);
    tok_list_free(&list);
}

static void test_find_level(void)
{
    /* f ( x , _ y ) , _ z */
    CHECK(find_level("f(x, y), z", 0, TOK_SEPARATOR, ",") == 7);
    CHECK(find_level("f(x, y), z", 2, TOK_SEPARATOR, ",") == 3);
    CHECK(find_level("f(x, y), z", 4, TOK_SEPARATOR, ",") == NOTHING);
    CHECK(find_level("f(x, y), z", 2, TOK_VARIABLE, "z") == NOTHING);
    CHECK(find_level("f(x, y), z", 0, TOK_VARIABLE, NULL) == 9);
    /* Both brackets belong to the level around them. */
    CHECK(find_level("f(x, y), z", 0, TOK_ANY, "(") == 1);
    CHECK(find_level("f(x, y), z", 0, TOK_ANY, ")") == 6);
    CHECK(find_level("f(x, y), z", 1, TOK_ANY, ")") == 6);
    CHECK(find_level("f(x, y), z", 1, TOK_ANY, ",") == 7);
    CHECK(find_level("f(x, y), z", 6, TOK_ANY, ")") == 6);
    CHECK(find_level("f(x, y), z", 6, TOK_ANY, ",") == 7);
    CHECK(find_level("f(x, y), z", 2, TOK_ANY, ")") == NOTHING);
    CHECK(find_level("f(x, y), z", 5, TOK_ANY, NULL) == 5);
    /* The search does not leave the pair of the start: a ) , ( b , c ) , d */
    CHECK(find_level("a),(b,c),d", 0, TOK_ANY, ",") == NOTHING);
    CHECK(find_level("a),(b,c),d", 2, TOK_ANY, ",") == 2);
    CHECK(find_level("a),(b,c),d", 3, TOK_ANY, ",") == 8);
    /* Brackets in comments, strings and directives do not count. */
    CHECK(find_level("a/*)*/,b", 0, TOK_ANY, ",") == 2);
    CHECK(find_level("a\"(\",b", 0, TOK_ANY, ",") == 2);
    CHECK(find_level("a')',b", 0, TOK_ANY, ",") == 2);
    CHECK(find_level("a\n#if (\n,b", 0, TOK_ANY, ",") == 4);
    /* All kinds of brackets, which must fit together. */
    CHECK(find_level("a[b{c(d,e),f},g],h", 0, TOK_ANY, ",") == 16);
    CHECK(find_level("a[b{c(d,e),f},g],h", 2, TOK_ANY, ",") == 13);
    CHECK(find_level("a(b],c),d", 0, TOK_ANY, ",") == NOTHING);
    CHECK(find_level("a(b,c", 0, TOK_ANY, ",") == NOTHING);
}

static void test_find_partner(void)
{
    /* f ( a [ 1 ] , { } ) */
    CHECK(partner("f(a[1],{})", 1) == 9);
    CHECK(partner("f(a[1],{})", 9) == 1);
    CHECK(partner("f(a[1],{})", 3) == 5);
    CHECK(partner("f(a[1],{})", 5) == 3);
    CHECK(partner("f(a[1],{})", 7) == 8);
    CHECK(partner("f(a[1],{})", 8) == 7);
    CHECK(partner("f(a[1],{})", 0) == NOTHING);
    CHECK(partner("f(a[1],{})", 6) == NOTHING);
    CHECK(partner("(a", 0) == NOTHING);
    CHECK(partner("a)", 1) == NOTHING);
    CHECK(partner("(a]", 0) == NOTHING);
    CHECK(partner("([)]", 0) == NOTHING);
    CHECK(partner("([)]", 3) == NOTHING);
    CHECK(partner("(/*)*/\")\")", 0) == 3);
    CHECK(partner("(/*)*/\")\")", 3) == 0);
}

/* Only separators of one character are brackets. A list built by hand can hold
 * other tokens with such texts. */
static void test_other_brackets(void)
{
    tok_list *list = c_list("(a,)");
    size_t index = 42;

    CHECK_STATUS(tok_insert(list, 2, TOK_OPERATOR, ")", 1), TOK_OK);
    CHECK_STATUS(tok_insert(list, 3, TOK_SEPARATOR, "))", 2), TOK_OK);
    CHECK_STATUS(tok_find_partner(list, 0, &index), TOK_OK);
    CHECK_SIZE(index, 5);
    CHECK_STATUS(tok_find_partner(list, 2, &index), TOK_NOT_FOUND);
    CHECK_STATUS(tok_find_partner(list, 3, &index), TOK_NOT_FOUND);
    CHECK_STATUS(tok_find_level(list, 1, TOK_ANY, ",", 1, &index), TOK_OK);
    CHECK_SIZE(index, 4);
    tok_list_free(&list);
}

static void test_match(void)
{
    /* a = f ( 1 ) ;  without white space: 7 tokens */
    static const tok_element all[] = { { TOK_VARIABLE, NULL }, { TOK_OPERATOR, NULL },
                                       { TOK_FUNCTION, NULL }, { TOK_SEPARATOR, NULL },
                                       { TOK_NUMBER, NULL },   { TOK_SEPARATOR, NULL },
                                       { TOK_SEPARATOR, NULL } };
    static const tok_element call[] = { { TOK_FUNCTION, NULL }, { TOK_ANY, "(" }, { TOK_ANY, ")" } };
    static const tok_element odd[] = { { 11, NULL } };
    tok_list *list = c_list("a=f(1);");
    size_t end = 42;

    CHECK_SIZE(tok_count(list), 7);
    CHECK_STATUS(tok_match(list, 0, all, 7, 0, &end), TOK_OK);
    CHECK_SIZE(end, 7);
    CHECK_STATUS(tok_match(list, 6, all + 6, 1, 0, &end), TOK_OK);
    CHECK_SIZE(end, 7);
    CHECK_STATUS(tok_match(list, 2, all + 2, 3, 0, &end), TOK_OK);
    CHECK_SIZE(end, 5);
    CHECK_STATUS(tok_match(list, 1, all, 7, 0, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 6, all + 5, 2, 0, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 7, all, 1, 0, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 2, call, 3, 0, &end), TOK_NOT_FOUND);
    CHECK_SIZE(end, 5);
    CHECK_STATUS(tok_match(list, 7, NULL, 0, 0, &end), TOK_OK);
    CHECK_SIZE(end, 7);
    CHECK_STATUS(tok_match(list, 8, NULL, 0, 0, &end), TOK_ERR_INDEX);
    CHECK_STATUS(tok_match(list, 0, odd, 1, 0, &end), TOK_ERR_TYPE);
    CHECK_STATUS(tok_match(list, 0, NULL, 1, 0, &end), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_match(NULL, 0, all, 1, 0, &end), TOK_ERR_ARGUMENT);
    tok_list_free(&list);

    /* f _ comment ( _ ) */
    list = c_list("f /*c*/( )");
    CHECK_STATUS(tok_match(list, 0, call, 3, 0, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 0, call, 3, TOK_SKIP_SPACE, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 0, call, 3, TOK_SKIP_COMMENTS, &end), TOK_NOT_FOUND);
    CHECK_STATUS(tok_match(list, 0, call, 3, TOK_SKIP_SPACE | TOK_SKIP_COMMENTS, &end), TOK_OK);
    CHECK_SIZE(end, 6);
    CHECK_STATUS(tok_match(list, 1, call + 1, 2, TOK_SKIP_SPACE | TOK_SKIP_COMMENTS, NULL), TOK_OK);
    tok_list_free(&list);
}

/* ---- Printing ---- */

static void test_dump(void)
{
    static const char source[] = "a\t\"\\n\"\n\x01/*\0\x7F*/@";
    tok_list *list = tokenize_bytes(c_rules, source, sizeof source - 1);
    char text[400] = "";
    FILE *file = tmpfile();
    size_t length;

    if (file == NULL) {
        perror("tmpfile");
        exit(1);
    }
    CHECK_STATUS(tok_insert(list, 1, TOK_OPERATOR, "+", 1), TOK_OK);
    CHECK_STATUS(tok_dump(list, 0, tok_count(list), file), TOK_OK);
    CHECK_STATUS(tok_dump(list, tok_count(list), 0, file), TOK_OK);
    rewind(file);
    length = fread(text, 1, sizeof text - 1, file);
    text[length] = '\0';
    fclose(file);
    CHECK_TEXT(text, "0 1:1 variable \"a\"\n"
                     "1 - operator \"+\"\n"
                     "2 1:2 separator \"\\t\"\n"
                     "3 1:3 string \"\\\"\\\\n\\\"\"\n"
                     "4 1:7 separator \"\\n\"\n"
                     "5 2:1 variable! \"\\x01\"\n"
                     "6 2:2 comment \"/*\\x00\\x7f*/\"\n"
                     "7 2:8 variable! \"@\"\n");
    CHECK_STATUS(tok_dump(list, 0, 9, stdout), TOK_ERR_INDEX);
    CHECK_STATUS(tok_dump(list, 9, 0, stdout), TOK_ERR_INDEX);
    CHECK_STATUS(tok_dump(list, 0, 1, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_dump(NULL, 0, 0, stdout), TOK_ERR_ARGUMENT);
    file = fopen("/dev/full", "w");
    if (file != NULL) {
        setvbuf(file, NULL, _IONBF, 0);
        CHECK_STATUS(tok_dump(list, 0, 1, file), TOK_ERR_OUTPUT);
        fclose(file);
    }
    tok_list_free(&list);
}

/* ---- Random changes against a plain array ---- */

typedef struct model_token {
    tok_type type;
    char text[8];
} model_token;

static void compare_with_model(const tok_list *list, const model_token *model, size_t count)
{
    size_t i;

    CHECK_SIZE(tok_count(list), count);
    for (i = 0; i < count; i++) {
        tok_token t = { 0 };

        CHECK_STATUS(tok_get(list, i, &t), TOK_OK);
        CHECK(t.type == model[i].type);
        CHECK_TEXT(t.text, model[i].text);
        CHECK_SIZE(t.length, strlen(model[i].text));
    }
}

static void test_random_edits(void)
{
    enum { MOST = 400 };
    static model_token model[MOST];
    uint64_t state = 4711;
    int round, step;

    for (round = 0; round < 60; round++) {
        tok_list *list = round % 2 ? c_list("a b c d e") : c_list("");
        size_t count = tok_count(list), i, last = 0;
        char *joined, *to;

        for (i = 0; i < count; i++) {
            tok_token t;

            tok_get(list, i, &t);
            model[i].type = t.type;
            strcpy(model[i].text, t.text);
        }
        for (step = 0; step < 600; step++) {
            model_token made;
            size_t at = random_below(&state, 3) != 0 && last <= count
                            ? last
                            : random_below(&state, (unsigned)count + 1);

            made.type = (tok_type)random_below(&state, TOK_TYPE_COUNT);
            snprintf(made.text, sizeof made.text, "%u", random_below(&state, 100000));
            switch (random_below(&state, 4)) {
            case 0:
            case 1:
                if (count == MOST)
                    break;
                CHECK_STATUS(tok_insert(list, at, made.type, made.text, strlen(made.text)), TOK_OK);
                memmove(model + at + 1, model + at, (count - at) * sizeof *model);
                model[at] = made;
                count++;
                last = at + 1;
                break;
            case 2:
                if (at == count)
                    break;
                CHECK_STATUS(tok_replace(list, at, made.type, made.text, strlen(made.text)), TOK_OK);
                model[at] = made;
                break;
            default: {
                size_t gone = random_below(&state, 4);

                if (gone > count - at)
                    gone = count - at;
                CHECK_STATUS(tok_delete(list, at, gone), TOK_OK);
                memmove(model + at, model + at + gone, (count - at - gone) * sizeof *model);
                count -= gone;
                last = at;
                break;
            }
            }
        }
        compare_with_model(list, model, count);
        joined = check_memory(malloc(count * sizeof model->text + 1));
        for (i = 0, to = joined; i < count; i++)
            to += sprintf(to, "%s", model[i].text);
        *to = '\0';
        CHECK_STATUS(tok_list_renumber(list), TOK_OK);
        for (i = 0, to = joined; i < count; i++) {
            tok_token t = { 0 };

            tok_get(list, i, &t);
            CHECK_SIZE(t.offset, to - joined);
            CHECK(t.line == 1 && t.column == t.offset + 1);
            to += t.length;
        }
        CHECK_STATUS(tok_write_string(list, &to, NULL), TOK_OK);
        CHECK_TEXT(to, joined);
        tok_free(to);
        free(joined);
        tok_list_free(&list);
    }
}

int main(void)
{
    c_rules = rules_of(tok_language_by_name("c"));
    test_edits();
    test_own_text();
    test_positions();
    test_writing();
    test_check();
    test_find();
    test_find_level();
    test_find_partner();
    test_other_brackets();
    test_match();
    test_dump();
    test_random_edits();
    tok_rules_free(&c_rules);
    return check_result();
}
