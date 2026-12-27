/* Typed access, conversions and escapes. */
#include "check.h"

#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>

typedef struct integer_row {
    const char *text;
    k2v_status status, int_status;
    int64_t value;
} integer_row;

static const integer_row integers[] = {
    { "0", K2V_OK, K2V_OK, 0 },
    { "010", K2V_OK, K2V_OK, 10 },
    { "+7", K2V_OK, K2V_OK, 7 },
    { "-0", K2V_OK, K2V_OK, 0 },
    { "  -12  ", K2V_OK, K2V_OK, -12 },
    { "2147483647", K2V_OK, K2V_OK, INT32_MAX },
    { "-2147483648", K2V_OK, K2V_OK, INT32_MIN },
    { "2147483648", K2V_OK, K2V_ERR_RANGE, 2147483648 },
    { "-2147483649", K2V_OK, K2V_ERR_RANGE, -2147483649 },
    { "99999999999", K2V_OK, K2V_ERR_RANGE, 99999999999 },
    { "9223372036854775807", K2V_OK, K2V_ERR_RANGE, INT64_MAX },
    { "-9223372036854775808", K2V_OK, K2V_ERR_RANGE, INT64_MIN },
    { "9223372036854775808", K2V_ERR_RANGE, K2V_ERR_RANGE, 0 },
    { "-9223372036854775809", K2V_ERR_RANGE, K2V_ERR_RANGE, 0 },
    { "18446744073709551616", K2V_ERR_RANGE, K2V_ERR_RANGE, 0 },
    { "100000000000000000000000000000", K2V_ERR_RANGE, K2V_ERR_RANGE, 0 },
    { "100000000000000000000000000000x", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "12abc", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "0x10", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "x", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "  ", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "-", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "- 5", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "--5", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "1 2", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "1.0", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
    { "\t1", K2V_ERR_NOT_NUMBER, K2V_ERR_NOT_NUMBER, 0 },
};

static k2v_doc *one_value(const char *text)
{
    k2v_doc *doc;

    CHECK_STATUS(k2v_new(NULL, &doc), K2V_OK);
    CHECK_STATUS(k2v_set_string(doc, "k", text), K2V_OK);
    return doc;
}

static void test_integers(void)
{
    size_t i;

    for (i = 0; i < sizeof integers / sizeof integers[0]; i++) {
        const integer_row *row = &integers[i];
        k2v_doc *doc = one_value(row->text);
        int64_t wide = 4242, expected = row->status == K2V_OK ? row->value : 4242;
        int narrow = 4242;

        CONTEXT(row->text);
        CHECK_STATUS(k2v_get_int64(doc, "k", &wide), row->status);
        CHECK(wide == expected);
        CHECK(k2v_int64_or(doc, "k", 4242) == expected);
        CHECK_STATUS(k2v_get_int(doc, "k", &narrow), row->int_status);
        CHECK(narrow == (row->int_status == K2V_OK ? (int)row->value : 4242));
        CHECK(k2v_int_or(doc, "k", 4242) == narrow);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

typedef struct double_row {
    const char *text;
    k2v_status status;
    double value;
} double_row;

static const double_row doubles[] = {
    { "0", K2V_OK, 0 },
    { "1.5", K2V_OK, 1.5 },
    { " -1.5e3 ", K2V_OK, -1500 },
    { "+2E-1", K2V_OK, 0.2 },
    { ".5", K2V_OK, 0.5 },
    { "5.", K2V_OK, 5 },
    { "0.1", K2V_OK, 0.1 },
    { "9007199254740993", K2V_OK, 9007199254740992 },
    { "1.7976931348623157e308", K2V_OK, DBL_MAX },
    { "4.9406564584124654e-324", K2V_OK, 0x1p-1074 },
    { "1e-999", K2V_OK, 0 },
    { "0x1.8p1", K2V_OK, 3 },
    { "0X10", K2V_OK, 16 },
    { "inf", K2V_OK, INFINITY },
    { "-Infinity", K2V_OK, -INFINITY },
    { "1e999", K2V_ERR_RANGE, 0 },
    { "-1e999", K2V_ERR_RANGE, 0 },
    { "1,5", K2V_ERR_NOT_NUMBER, 0 },
    { "", K2V_ERR_NOT_NUMBER, 0 },
    { " ", K2V_ERR_NOT_NUMBER, 0 },
    { ".", K2V_ERR_NOT_NUMBER, 0 },
    { "e5", K2V_ERR_NOT_NUMBER, 0 },
    { "1e", K2V_ERR_NOT_NUMBER, 0 },
    { "1e+", K2V_ERR_NOT_NUMBER, 0 },
    { "0x", K2V_ERR_NOT_NUMBER, 0 },
    { "0x1p", K2V_ERR_NOT_NUMBER, 0 },
    { "1.2.3", K2V_ERR_NOT_NUMBER, 0 },
    { "1 2", K2V_ERR_NOT_NUMBER, 0 },
    { "- 1", K2V_ERR_NOT_NUMBER, 0 },
    { "infinit", K2V_ERR_NOT_NUMBER, 0 },
    { "nan(", K2V_ERR_NOT_NUMBER, 0 },
    { "1f", K2V_ERR_NOT_NUMBER, 0 },
};

static void test_doubles(void)
{
    size_t i;
    double value;

    for (i = 0; i < sizeof doubles / sizeof doubles[0]; i++) {
        const double_row *row = &doubles[i];
        k2v_doc *doc = one_value(row->text);

        CONTEXT(row->text);
        value = 42;
        CHECK_STATUS(k2v_get_double(doc, "k", &value), row->status);
        CHECK(value == (row->status == K2V_OK ? row->value : 42));
        CHECK(k2v_double_or(doc, "k", 42) == value);
        k2v_doc_free(doc);
    }
    CONTEXT("nan");
    CHECK_STATUS(k2v_parse_double("nan", &value), K2V_OK);
    CHECK(isnan(value));
    CHECK_STATUS(k2v_parse_double("-NaN(7)", &value), K2V_OK);
    CHECK(isnan(value));
    CONTEXT("");
}

static void test_booleans(void)
{
    static const char *const rejected[] = { "True", "FALSE", "1", "0", "yes", "", "true ", " true",
                                            "tru" };
    k2v_doc *doc = load_text("t=\"true\"\nf=\"false\"\n");
    bool value = false;
    size_t i;

    CHECK_STATUS(k2v_get_bool(doc, "t", &value), K2V_OK);
    CHECK(value);
    CHECK_STATUS(k2v_get_bool(doc, "f", &value), K2V_OK);
    CHECK(!value);
    CHECK(k2v_bool_or(doc, "t", false));
    CHECK(!k2v_bool_or(doc, "f", true));
    CHECK(k2v_bool_or(doc, "missing", true));
    k2v_doc_free(doc);
    for (i = 0; i < sizeof rejected / sizeof rejected[0]; i++) {
        doc = one_value(rejected[i]);
        CONTEXT(rejected[i]);
        value = true;
        CHECK_STATUS(k2v_get_bool(doc, "k", &value), K2V_ERR_NOT_BOOL);
        CHECK(value);
        CHECK(k2v_bool_or(doc, "k", true));
        CHECK(!k2v_bool_or(doc, "k", false));
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

/* A scalar is never read as an array, nor the reverse. */
static void test_kinds(void)
{
    k2v_doc *doc = load_text("s=\"1\"\na=[\"1\",\"2\"]\ne=\"\"\n");
    const char *text = "untouched";
    const char *items[2] = { "untouched", "untouched" };
    size_t count = 42;
    int number = 42;
    char *copy = "old", *decoded = "old", **copies = &copy;

    CHECK_STATUS(k2v_get_strings(doc, "s", items, 2, &count), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_count(doc, "s", &count), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_item(doc, "s", 0, &text, NULL), K2V_ERR_KIND);
    CHECK_STATUS(k2v_copy_strings(doc, "s", &copies, &count), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_string(doc, "a", &text, NULL), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_int(doc, "a", &number), K2V_ERR_KIND);
    CHECK_STATUS(k2v_copy_string(doc, "a", &copy), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_decoded(doc, "a", &decoded, NULL), K2V_ERR_KIND);
    CHECK_STATUS(k2v_get_count(doc, "x", &count), K2V_ERR_NO_KEY);
    CHECK(count == 42 && number == 42);
    /* What would have to be released is NULL after a failure. */
    CHECK(copy == NULL && decoded == NULL && copies == NULL);
    CHECK_TEXT(text, "untouched");
    CHECK_TEXT(items[0], "untouched");

    /* An empty string is a value, not a missing key. */
    CHECK_STATUS(k2v_get_string(doc, "e", &text, NULL), K2V_OK);
    CHECK_TEXT(text, "");
    CHECK_TEXT(k2v_string_or(doc, "e", "default"), "");
    CHECK_TEXT(k2v_string_or(doc, "x", "default"), "default");
    CHECK(k2v_string_or(doc, "x", NULL) == NULL);

    CHECK_STATUS(k2v_get_string(NULL, "e", &text, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_get_string(doc, NULL, &text, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_get_string(doc, "e", NULL, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_get_int(doc, "s", NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_get_ints(doc, "a", NULL, 1, &count, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_get_ints(doc, "a", &number, 1, NULL, NULL), K2V_ERR_ARGUMENT);
    k2v_doc_free(doc);
}

static void test_arrays(void)
{
    k2v_doc *doc = load_text("n=[\"1\",\"-2\",\"3\"]\nbad=[\"2147483648\",\"x\",\"7\"]\n"
                             "f=[\"0.5\",\"1e3\"]\nw=[\"a\",\"b\",\"c\"]\ne=[]\n");
    static const char *const words[] = { "p", "q", "r" };
    static const int numbers[] = { 7, 8, 9 };
    static const int64_t wide_numbers[] = { 70, 80 };
    static const double real_numbers[] = { 0.25 };
    const char *text[4] = { "-", "-", "-", "-" };
    int ints[4] = { 9, 9, 9, 9 };
    int64_t wide[4] = { 9, 9, 9, 9 };
    double real[4] = { 9, 9, 9, 9 };
    size_t count = 0, bad = 42;
    char **copies;

    /* Capacity: never more than that is written, the full count is returned. */
    CHECK_STATUS(k2v_get_ints(doc, "n", ints, 2, &count, &bad), K2V_OK);
    CHECK_SIZE(count, 3);
    CHECK(ints[0] == 1 && ints[1] == -2 && ints[2] == 9 && bad == 42);
    CHECK_STATUS(k2v_get_ints(doc, "n", NULL, 0, &count, NULL), K2V_OK);
    CHECK_SIZE(count, 3);
    CHECK_STATUS(k2v_get_int64s(doc, "n", wide, 4, &count, NULL), K2V_OK);
    CHECK(count == 3 && wide[2] == 3 && wide[3] == 9);
    CHECK_STATUS(k2v_get_doubles(doc, "f", real, 4, &count, NULL), K2V_OK);
    CHECK(count == 2 && real[0] == 0.5 && real[1] == 1000 && real[2] == 9);
    CHECK_STATUS(k2v_get_strings(doc, "w", text, 2, &count), K2V_OK);
    CHECK_SIZE(count, 3);
    CHECK_TEXT(text[1], "b");
    CHECK_TEXT(text[2], "-");
    CHECK_STATUS(k2v_get_ints(doc, "e", ints, 4, &count, NULL), K2V_OK);
    CHECK_SIZE(count, 0);

    /* The item that does not convert is named, and nothing is written. */
    count = 42;
    CHECK_STATUS(k2v_get_ints(doc, "bad", ints, 4, &count, &bad), K2V_ERR_RANGE);
    CHECK_SIZE(bad, 0);
    CHECK_STATUS(k2v_get_int64s(doc, "bad", wide, 4, &count, &bad), K2V_ERR_NOT_NUMBER);
    CHECK_SIZE(bad, 1);
    CHECK_STATUS(k2v_get_doubles(doc, "bad", real, 4, &count, NULL), K2V_ERR_NOT_NUMBER);
    CHECK(count == 42 && ints[0] == 1 && wide[0] == 1 && real[0] == 0.5);
    CHECK_STATUS(k2v_get_int64s(doc, "bad", wide, 1, &count, NULL), K2V_OK);
    CHECK(count == 3 && wide[0] == 2147483648);

    /* Defaults. */
    CHECK_SIZE(k2v_ints_or(doc, "n", ints, 4, numbers, 3), 3);
    CHECK(ints[0] == 1);
    CHECK_SIZE(k2v_ints_or(doc, "n", ints, 2, numbers, 3), 2);
    CHECK_SIZE(k2v_ints_or(doc, "bad", ints, 4, numbers, 3), 3);
    CHECK(ints[0] == 7 && ints[2] == 9);
    CHECK_SIZE(k2v_ints_or(doc, "x", ints, 2, numbers, 3), 2);
    CHECK_SIZE(k2v_ints_or(doc, "x", ints, 2, NULL, 0), 0);
    CHECK_SIZE(k2v_ints_or(doc, "x", NULL, 0, numbers, 3), 0);
    CHECK_SIZE(k2v_int64s_or(doc, "x", wide, 4, wide_numbers, 2), 2);
    CHECK(wide[1] == 80);
    CHECK_SIZE(k2v_doubles_or(doc, "x", real, 4, real_numbers, 1), 1);
    CHECK(real[0] == 0.25);
    CHECK_SIZE(k2v_strings_or(doc, "x", text, 4, words, 3), 3);
    CHECK_TEXT(text[2], "r");
    CHECK_SIZE(k2v_strings_or(doc, "w", text, 4, words, 3), 3);
    CHECK_TEXT(text[2], "c");

    /* A copy lives longer than the document. */
    CHECK_STATUS(k2v_copy_strings(doc, "w", &copies, &count), K2V_OK);
    k2v_doc_free(doc);
    CHECK_SIZE(count, 3);
    CHECK_TEXT(copies[0], "a");
    CHECK_TEXT(copies[2], "c");
    k2v_free(copies);
}

static void check_double_text(double value, const char *expected)
{
    k2v_doc *doc;
    double again = 42;

    CONTEXT(expected);
    CHECK_STATUS(k2v_new(NULL, &doc), K2V_OK);
    CHECK_STATUS(k2v_set_double(doc, "k", value), K2V_OK);
    CHECK_TEXT(k2v_string_or(doc, "k", "?"), expected);
    CHECK_STATUS(k2v_get_double(doc, "k", &again), K2V_OK);
    CHECK(again == value);
    CHECK(!signbit(again) == !signbit(value));
    k2v_doc_free(doc);
    CONTEXT("");
}

static void test_double_text(void)
{
    uint64_t state = 7;
    int i;

    check_double_text(0, "0");
    check_double_text(-0.0, "-0");
    check_double_text(1, "1");
    check_double_text(-1.5, "-1.5");
    check_double_text(100, "100");
    check_double_text(0.1, "0.1");
    check_double_text(0.0000001, "1e-7");
    check_double_text(0.0001, "0.0001");
    check_double_text(0.00001, "1e-5");
    check_double_text(1.0 / 3, "0.3333333333333333");
    check_double_text(123456.789, "123456.789");
    check_double_text(1e15, "1000000000000000");
    check_double_text(1e16, "1e16");
    check_double_text(9007199254740993.0, "9007199254740992");
    check_double_text(1e23, "1e23");
    check_double_text(DBL_MAX, "1.7976931348623157e308");
    check_double_text(DBL_MIN, "2.2250738585072014e-308");
    check_double_text(0x1p-1074, "5e-324");
    check_double_text(INFINITY, "inf");
    check_double_text(-INFINITY, "-inf");
    /* The nearest decimal with 16 digits does not read back, the next does. */
    check_double_text(0x1p-44, "5.684341886080802e-14");

    /* Any bit pattern survives. */
    for (i = 0; i < 20000; i++) {
        uint64_t bits = (uint64_t)random_below(&state, 0xffffffffu) << 32 |
                        random_below(&state, 0xffffffffu);
        double value, again = 0;
        k2v_doc *doc;

        memcpy(&value, &bits, sizeof value);
        if (isnan(value))
            continue;
        k2v_new(NULL, &doc);
        CHECK_STATUS(k2v_set_double(doc, "k", value), K2V_OK);
        CHECK_STATUS(k2v_get_double(doc, "k", &again), K2V_OK);
        CHECK(again == value);
        k2v_doc_free(doc);
    }
}

/* The decimal point must not follow the locale of the process. */
static void test_locale(void)
{
    static const char *const names[] = { "de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8",
                                         "fr_FR.utf8", "es_ES.UTF-8", "ru_RU.UTF-8" };
    size_t i;
    double value;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (setlocale(LC_ALL, names[i]) == NULL)
            continue;
        if (strcmp(localeconv()->decimal_point, ",") != 0)
            continue;
        check_double_text(1.5, "1.5");
        CHECK_STATUS(k2v_parse_double("2.25", &value), K2V_OK);
        CHECK(value == 2.25);
        CHECK_STATUS(k2v_parse_double("2,25", &value), K2V_ERR_NOT_NUMBER);
        CHECK_TEXT(localeconv()->decimal_point, ",");
        setlocale(LC_ALL, "C");
        return;
    }
    puts("note: no locale with a decimal comma is installed, that check was skipped");
}

/* ---- Escapes ---- */

static void test_escapes(void)
{
    static const char *const rows[][2] = {
        /* raw, decoded */
        { "", "" },
        { "plain", "plain" },
        { "\\\\", "\\" },
        { "\\\"", "\"" },
        { "a\\nb\\rc\\td", "a\nb\rc\td" },
        { "\\\\n", "\\n" },
        { "\\x\\'", "\\x\\'" },
        { "\\u00e9", "\\u00e9" },
        { "end\\", "end\\" },
    };
    uint64_t state = 99;
    char small[4];
    size_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        char text[32];

        CONTEXT(rows[i][0]);
        CHECK_SIZE(k2v_decode(rows[i][0], strlen(rows[i][0]), text, sizeof text),
                   strlen(rows[i][1]));
        CHECK_TEXT(text, rows[i][1]);
    }
    CONTEXT("");
    CHECK_SIZE(k2v_decode("abcdef", 6, small, sizeof small), 6);
    CHECK_TEXT(small, "abc");
    CHECK_SIZE(k2v_encode("a\nb", 3, small, sizeof small), 4);
    CHECK_TEXT(small, "a\\n");
    CHECK_SIZE(k2v_encode("a\nb", 3, NULL, 0), 4);

    /* decode(encode(s)) == s, through a file. */
    for (i = 0; i < 3000; i++) {
        static const char letters[] = "\\\\\\\"\"\n\r\tnrt=[], #x\x01\x7F\xC3\xFF";
        size_t length = random_below(&state, 12), j, got = 0;
        char plain[16], *file = NULL, *decoded = NULL;
        k2v_doc *doc, *again;

        for (j = 0; j < length; j++)
            plain[j] = letters[random_below(&state, sizeof letters - 1)];
        plain[length] = '\0';
        k2v_new(NULL, &doc);
        CHECK_STATUS(k2v_set_encoded(doc, "k", plain), K2V_OK);
        CHECK_STATUS(k2v_write(doc, &file, NULL), K2V_OK);
        again = load_text(file);
        CHECK_STATUS(k2v_get_decoded(again, "k", &decoded, &got), K2V_OK);
        CHECK_SIZE(got, length);
        CHECK_TEXT(decoded, plain);
        k2v_free(decoded);
        k2v_free(file);
        k2v_doc_free(again);
        k2v_doc_free(doc);
    }
}

int main(void)
{
    test_integers();
    test_doubles();
    test_booleans();
    test_kinds();
    test_arrays();
    test_double_text();
    test_locale();
    test_escapes();
    return check_result();
}
