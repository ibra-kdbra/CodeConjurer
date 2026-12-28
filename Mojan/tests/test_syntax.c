/* Colours: examples with marks for every language, and complete lists of keywords. */
#include "support.h"

#include "highlight.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char letters[] = ".ktnsecphfd";

/* A file has pairs of lines that start with '|': the text, and one mark for each byte. A blank
 * among the marks means that the colour does not matter. */
static void check_marks(const char *dir, const struct language *lang)
{
    char path[1000], text[500], marks[500];
    uint8_t faces[500];
    struct syntax s;
    uint32_t state = 0;
    FILE *file;
    int number = 0;

    snprintf(path, sizeof path, "%s/%s.txt", dir, lang->name);
    file = fopen(path, "r");
    if (!file) {
        printf("%s: cannot be opened\n", path);
        failures++;
        return;
    }
    syntax_init(&s, lang);
    while (fgets(text, sizeof text, file) && fgets(marks, sizeof marks, file)) {
        size_t n = strcspn(text, "\n") - 1, i;
        bool wrong = strcspn(marks, "\n") - 1 != n;
        number += 2;
        syntax_line(&s, state, text + 1, n, faces);
        state = syntax_line(&s, state, text + 1, n, NULL);
        for (i = 0; i < n && !wrong; i++)
            wrong = marks[i + 1] != ' ' && marks[i + 1] != letters[faces[i]];
        if (wrong) {
            failures++;
            printf("%s:%d:\n  text   %.*s\n  got    ", path, number, (int)n, text + 1);
            for (i = 0; i < n; i++)
                putchar(letters[faces[i]]);
            printf("\n  wanted %s", marks + 1);
        }
    }
    CHECK(number > 0);
    fclose(file);
    syntax_free(&s);
}

static enum face face_of(const char *language, const char *line, size_t at)
{
    uint8_t faces[300];
    struct syntax s;

    syntax_init(&s, language_by_name(language));
    syntax_line(&s, 0, line, strlen(line), faces);
    syntax_free(&s);
    return (enum face)faces[at];
}

/* The words of the standards, in the order of their tables. */
static const char c23[] =
    "alignas alignof auto bool break case char const constexpr continue default do double else enum "
    "extern false float for goto if inline int long nullptr register restrict return short signed "
    "sizeof static static_assert struct switch thread_local true typedef typeof typeof_unqual union "
    "unsigned void volatile while _Atomic _BitInt _Complex _Decimal128 _Decimal32 _Decimal64 "
    "_Generic _Imaginary _Noreturn _Alignas _Alignof _Bool _Static_assert _Thread_local";
static const char cpp23[] =
    "alignas alignof asm auto bool break case catch char char8_t char16_t char32_t class concept "
    "const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype "
    "default delete do double dynamic_cast else enum explicit export extern false float for friend "
    "goto if inline int long mutable namespace new noexcept nullptr operator private protected "
    "public register reinterpret_cast requires return short signed sizeof static static_assert "
    "static_cast struct switch template this thread_local throw true try typedef typeid typename "
    "union unsigned using virtual void volatile wchar_t while and and_eq bitand bitor compl not "
    "not_eq or or_eq xor xor_eq final import module override";
static const char es2024[] =
    "await break case catch class const continue debugger default delete do else enum export extends "
    "false finally for function if import in instanceof new null return super switch this throw true "
    "try typeof var void while with yield let static implements interface package private protected "
    "public as async from get of set";
static const char python313[] =
    "False None True and as assert async await break class continue def del elif else except finally "
    "for from global if import in is lambda nonlocal not or pass raise return try while with yield";
static const char sql2016[] =
    "ABS ACOS ALL ALLOCATE ALTER AND ANY ARE ARRAY ARRAY_AGG AS ASENSITIVE ASIN ASYMMETRIC AT ATAN "
    "ATOMIC AUTHORIZATION AVG BEGIN BETWEEN BIGINT BINARY BLOB BOOLEAN BOTH BY CALL CALLED "
    "CARDINALITY CASCADED CASE CAST CEIL CEILING CHAR CHAR_LENGTH CHARACTER CHARACTER_LENGTH CHECK "
    "CLOB CLOSE COALESCE COLLATE COLLECT COLUMN COMMIT CONDITION CONNECT CONSTRAINT CONTAINS CONVERT "
    "CORR CORRESPONDING COS COSH COUNT COVAR_POP COVAR_SAMP CREATE CROSS CUBE CUME_DIST CURRENT "
    "CURRENT_CATALOG CURRENT_DATE CURRENT_PATH CURRENT_ROLE CURRENT_ROW CURRENT_SCHEMA CURRENT_TIME "
    "CURRENT_TIMESTAMP CURRENT_USER CURSOR CYCLE DATE DAY DEALLOCATE DEC DECFLOAT DECIMAL DECLARE "
    "DEFAULT DEFINE DELETE DENSE_RANK DEREF DESCRIBE DETERMINISTIC DISCONNECT DISTINCT DOUBLE DROP "
    "DYNAMIC EACH ELEMENT ELSE EMPTY END EQUALS ESCAPE EVERY EXCEPT EXEC EXECUTE EXISTS EXP EXTERNAL "
    "EXTRACT FALSE FETCH FILTER FIRST_VALUE FLOAT FLOOR FOR FOREIGN FREE FROM FULL FUNCTION FUSION "
    "GET GLOBAL GRANT GROUP GROUPING GROUPS HAVING HOLD HOUR IDENTITY IN INDICATOR INITIAL INNER "
    "INOUT INSENSITIVE INSERT INT INTEGER INTERSECT INTERSECTION INTERVAL INTO IS JOIN JSON_ARRAY "
    "JSON_ARRAYAGG JSON_EXISTS JSON_OBJECT JSON_OBJECTAGG JSON_QUERY JSON_TABLE JSON_VALUE LAG "
    "LANGUAGE LARGE LAST_VALUE LATERAL LEAD LEADING LEFT LIKE LIKE_REGEX LISTAGG LN LOCAL LOCALTIME "
    "LOCALTIMESTAMP LOG LOG10 LOWER MATCH MATCH_RECOGNIZE MATCHES MAX MEMBER MERGE METHOD MIN MINUTE "
    "MOD MODIFIES MODULE MONTH MULTISET NATIONAL NATURAL NCHAR NCLOB NEW NO NONE NORMALIZE NOT "
    "NTH_VALUE NTILE NULL NULLIF NUMERIC OCTET_LENGTH OF OFFSET OLD OMIT ON ONE ONLY OPEN OR ORDER "
    "OUT OUTER OVER OVERLAPS OVERLAY PARAMETER PARTITION PATTERN PER PERCENT PERCENT_RANK "
    "PERCENTILE_CONT PERCENTILE_DISC PERIOD PORTION POSITION POWER PRECEDES PRECISION PREPARE "
    "PRIMARY PROCEDURE PTF RANGE RANK READS REAL RECURSIVE REF REFERENCES REFERENCING RELEASE RESULT "
    "RETURN RETURNS REVOKE RIGHT ROLLBACK ROLLUP ROW ROW_NUMBER ROWS RUNNING SAVEPOINT SCOPE SCROLL "
    "SEARCH SECOND SEEK SELECT SENSITIVE SESSION_USER SET SHOW SIMILAR SIN SINH SKIP SMALLINT SOME "
    "SPECIFIC SPECIFICTYPE SQL SQLEXCEPTION SQLSTATE SQLWARNING SQRT START STATIC STDDEV_POP "
    "STDDEV_SAMP SUBMULTISET SUBSET SUBSTRING SUCCEEDS SUM SYMMETRIC SYSTEM SYSTEM_TIME SYSTEM_USER "
    "TABLE TABLESAMPLE TAN TANH THEN TIME TIMESTAMP TIMEZONE_HOUR TIMEZONE_MINUTE TO TRAILING "
    "TRANSLATE TRANSLATION TREAT TRIGGER TRIM TRUE TRUNCATE UESCAPE UNION UNIQUE UNKNOWN UNNEST "
    "UPDATE UPPER USER USING VALUE VALUES VAR_POP VAR_SAMP VARBINARY VARCHAR VARYING VERSIONING WHEN "
    "WHENEVER WHERE WIDTH_BUCKET WINDOW WITH WITHIN WITHOUT YEAR";

static void check_words(const char *language, const char *list)
{
    char word[64], line[300];

    while (*list) {
        size_t n = strcspn(list, " ");
        memcpy(word, list, n);
        word[n] = '\0';
        list += n + (list[n] == ' ');
        snprintf(line, sizeof line, "( %s )", word);
        if (face_of(language, line, 2) == FACE_TEXT || face_of(language, line, 1 + n) == FACE_TEXT) {
            printf("%s: %s has no colour\n", language, word);
            failures++;
        }
        snprintf(line, sizeof line, "( q%s %s_ %s1 )", word, word, word);
        if (face_of(language, line, 3) != FACE_TEXT || face_of(language, line, 5 + n) != FACE_TEXT) {
            printf("%s: a part of a word is taken for %s\n", language, word);
            failures++;
        }
    }
}

static void check_detect(const char *path, const char *first, const char *wanted)
{
    const struct language *l = language_detect(path, first, strlen(first));

    CHECK_STRING(l ? l->name : "none", wanted);
}

static void test_detect(void)
{
    check_detect("a.c", "", "c");
    check_detect("dir.py/a.h", "", "c");
    check_detect("a.hpp", "", "c++");
    check_detect("a.cc", "", "c++");
    check_detect("a.C", "", "none");
    check_detect("a.SQL", "", "sql");
    check_detect("a.mjs", "", "javascript");
    check_detect("src/Makefile", "", "make");
    check_detect(".c", "", "c");
    check_detect(".py", "", "python");
    check_detect("c", "", "none");
    check_detect("a.c.txt", "", "none");
    check_detect("tool", "#!/usr/bin/env python3", "python");
    check_detect("tool", "#!/bin/bash -e", "shell");
    check_detect("tool", "#!/usr/bin/perl", "none");
    check_detect("tool", "python", "none");
    check_detect(NULL, "#!/usr/bin/python", "python");
}

static void test_words_in_text(void)
{
    CHECK_NUMBER(face_of("c", "print(1)", 2), FACE_TEXT);
    CHECK_NUMBER(face_of("c", "int_x", 0), FACE_TEXT);
    CHECK_NUMBER(face_of("c", "Zo\xc3\xab" "int", 5), FACE_TEXT);
    CHECK_NUMBER(face_of("javascript", "x.class", 2), FACE_TEXT);
    CHECK_NUMBER(face_of("c", "x1", 1), FACE_TEXT);
}

/* Thousands of marks that are opened and never closed must not take quadratic time. */
static void test_long_lines(void)
{
    static const struct {
        const char *open, *part;
    } lines[] = {{"", "=/["}, {"", "`${"}, {"", "R\"("}, {"", "/*"}, {"", "'"}, {"", "\"\\"},
                 {"", "<<A "}, {"", "$("}, {"", "`` ` "}, {"", "u\""}, {"", "\\"}, {"", "(("},
                 {"", "#"}, {"", "[/"}, {"", "@\""}, {"", "\"\"\""}, {"", "1e"}, {"", "0x"},
                 {"\"", "\\u{"}, {"`", "\\x{"}, {"$'", "\\u{"}, {"\"", "${a"}, {"\"", "\\u{a"}};
    size_t count, i, k, n = 250000;
    const struct language *l = language_list(&count);
    char *line = malloc(n);
    uint8_t *faces = malloc(n);

    for (i = 0; i < count; i++) {
        for (k = 0; k < sizeof lines / sizeof lines[0]; k++) {
            struct syntax s;
            size_t open = strlen(lines[k].open), len = strlen(lines[k].part), j;
            uint32_t state = 0;
            clock_t began = clock();
            memcpy(line, lines[k].open, open);
            for (j = open; j < n; j++)
                line[j] = lines[k].part[(j - open) % len];
            syntax_init(&s, &l[i]);
            for (j = 0; j < 3; j++)
                state = syntax_line(&s, state, line, n, NULL);
            syntax_line(&s, state, line, n, faces);
            syntax_free(&s);
            if ((clock() - began) / CLOCKS_PER_SEC >= 4)
                fail(__FILE__, __LINE__, lines[k].part);
        }
    }
    free(line);
    free(faces);
}

static char *repeat_lines(const char *line, size_t count, size_t *n)
{
    size_t len = strlen(line), i;
    char *s = malloc(len * count);

    for (i = 0; i < count; i++)
        memcpy(s + i * len, line, len);
    *n = len * count;
    return s;
}

/* Opening a comment at the top of a long text is done in pieces, and closing it finds the old
 * colours again without looking at every line. */
static void test_long_text(void)
{
    size_t n, pieces = 0;
    char *s = repeat_lines("let a = 1; // x\n", 300000, &n);
    struct editor *e = start_editor(s, n, "javascript");
    struct doc *d = &e->doc;

    while (!highlight_advance(&d->colours, &d->text, 299999, 1 << 20))
        pieces++;
    CHECK(pieces > 1 && pieces < 40);
    doc_type(d, '/');
    doc_type(d, '*');
    CHECK(highlight_advance(&d->colours, &d->text, 50, 1 << 20));
    CHECK(!highlight_advance(&d->colours, &d->text, 299999, 1 << 20));
    doc_undo(d);
    CHECK(highlight_advance(&d->colours, &d->text, 100, 1 << 20));
    press_keys(e, "/*<C-End>");
    CHECK_STRING(row_of(screen_colours(e), 0), "ccccccccccccccc"
                 ".................................................................");
    press_keys(e, "<C-Home>");
    CHECK_STRING(row_of(screen_colours(e), 1), "ccccccccccccccc"
                 ".................................................................");
    stop_editor(e);
    free(s);
}

int main(int argc, char **argv)
{
    size_t n, i;
    const struct language *l = language_list(&n);

    if (argc != 2)
        return 2;
    for (i = 0; i < n; i++)
        check_marks(argv[1], &l[i]);
    check_words("c", c23);
    check_words("c++", cpp23);
    check_words("javascript", es2024);
    check_words("python", python313);
    check_words("sql", sql2016);
    test_detect();
    test_words_in_text();
    test_long_lines();
    test_long_text();
    return finish("syntax");
}
