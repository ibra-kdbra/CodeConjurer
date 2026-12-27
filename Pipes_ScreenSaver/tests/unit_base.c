/* Tests of the parts that the pipes are built on. */
#include "unit.h"

#include "check.h"
#include "compare.h"

#include "arguments.h"
#include "colour.h"
#include "keys.h"
#include "number.h"
#include "painter.h"
#include "player.h"
#include "random.h"
#include "text.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void test_random(void)
{
    /* Published test values of SplitMix64 for two seeds. */
    struct random random = random_start(0);
    CHECK(random_next(&random) == UINT64_C(0xE220A8397B1DCDAF));
    CHECK(random_next(&random) == UINT64_C(0x6E789E6AA1B965F4));
    CHECK(random_next(&random) == UINT64_C(0x06C45D188009454F));
    random = random_start(1234567);
    CHECK(random_next(&random) == UINT64_C(6457827717110365317));
    CHECK(random_next(&random) == UINT64_C(3203168211198807973));
    CHECK(random_next(&random) == UINT64_C(9817491932198370423));

    struct random later = random_skip(random_start(1234567), 2);
    CHECK(random_next(&later) == UINT64_C(9817491932198370423));

    /* 100000 throws of a die with six sides. The sum follows a chi-square
     * distribution with 5 degrees of freedom; 20.5 is exceeded once in 1000. */
    int counts[6] = { 0 };
    random = random_start(1);
    for (int i = 0; i < 100000; ++i)
        ++counts[random_below(&random, 6)];
    double sum = 0;
    for (int i = 0; i < 6; ++i)
        sum += (counts[i] - 100000 / 6.0) * (counts[i] - 100000 / 6.0) / (100000 / 6.0);
    CHECK(sum < 20.5);

    /* A quarter of all numbers does not fit into this bound. If they were not
     * thrown away, small results would come up twice as often: in half of all
     * draws instead of a third. The limits are 7 standard deviations away. */
    int small = 0;
    for (int i = 0; i < 10000; ++i)
        small += random_below(&random, UINT64_C(3) << 62) < UINT64_C(1) << 62;
    CHECK(small > 3003 && small < 3663);

    /* The smallest range, and one for which every second number is thrown away. */
    CHECK_NUMBER(random_below(&random, 1), 0);
    for (int i = 0; i < 1000; ++i)
        CHECK(random_below(&random, (UINT64_C(1) << 63) + 1) <= UINT64_C(1) << 63);

    bool low = false, high = false;
    for (int i = 0; i < 1000; ++i) {
        int value = random_between(&random, -3, 3);
        CHECK(value >= -3 && value <= 3);
        low = low || value == -3;
        high = high || value == 3;
    }
    CHECK(low && high);
    CHECK_NUMBER(random_between(&random, 7, 7), 7);

    for (int i = 0; i < 1000; ++i) {
        CHECK(random_chance(&random, 5, 5));
        CHECK(!random_chance(&random, 0, 5));
    }

    struct random a = random_branch(1, 0), b = random_branch(1, 1), c = random_branch(2, 0);
    CHECK(a.state != b.state && a.state != c.state && b.state != c.state);
}

static void whole(const char *text, uint64_t least, uint64_t most, enum number_result expected,
                  uint64_t value)
{
    uint64_t number = 12345;
    check_case("whole number \"%s\"", text);
    CHECK_NUMBER(number_whole(text, least, most, &number), expected);
    CHECK(number == (expected == NUMBER_GOOD ? value : 12345));
}

static void decimal(const char *text, uint64_t least, uint64_t most, enum number_result expected,
                    uint64_t value)
{
    uint64_t number = 12345;
    check_case("decimal number \"%s\"", text);
    CHECK_NUMBER(number_decimal(text, least, most, &number), expected);
    CHECK(number == (expected == NUMBER_GOOD ? value : 12345));
}

void test_number(void)
{
    static const char *const wrong[] = { "", " ", "5x", "x5", "1e3", "-5", "+5", " 5", "5 ", "0x10",
                                         "nan", "inf", "-", "5,0", "--5", "5.0.0", "." };

    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        whole(wrong[i], 0, UINT64_MAX, NUMBER_WRONG, 0);
        decimal(wrong[i], 0, 100 * NUMBER_ONE, NUMBER_WRONG, 0);
    }
    whole("0", 0, 10, NUMBER_GOOD, 0);
    whole("007", 0, 10, NUMBER_GOOD, 7);
    whole("5.0", 0, 10, NUMBER_WRONG, 0);
    whole("9", 10, 20, NUMBER_TOO_SMALL, 0);
    whole("10", 10, 20, NUMBER_GOOD, 10);
    whole("20", 10, 20, NUMBER_GOOD, 20);
    whole("21", 10, 20, NUMBER_TOO_LARGE, 0);
    whole("18446744073709551615", 0, UINT64_MAX, NUMBER_GOOD, UINT64_MAX);
    whole("18446744073709551616", 0, UINT64_MAX, NUMBER_TOO_LARGE, 0);
    whole("18446744073709551617", 0, UINT64_MAX, NUMBER_TOO_LARGE, 0);
    whole("99999999999999999999999999999999", 0, UINT64_MAX, NUMBER_TOO_LARGE, 0);

    decimal("7", 0, 100 * NUMBER_ONE, NUMBER_GOOD, 7 * NUMBER_ONE);
    decimal("0.1", NUMBER_ONE / 10, 100 * NUMBER_ONE, NUMBER_GOOD, NUMBER_ONE / 10);
    decimal(".5", 0, 100 * NUMBER_ONE, NUMBER_GOOD, NUMBER_ONE / 2);
    decimal("5.", 0, 100 * NUMBER_ONE, NUMBER_WRONG, 0);
    decimal("0.0999999999999", NUMBER_ONE / 10, 100 * NUMBER_ONE, NUMBER_TOO_SMALL, 0);
    decimal("100", 0, 100 * NUMBER_ONE, NUMBER_GOOD, 100 * NUMBER_ONE);
    decimal("100.000000000000", 0, 100 * NUMBER_ONE, NUMBER_GOOD, 100 * NUMBER_ONE);
    decimal("100.000000000001", 0, 100 * NUMBER_ONE, NUMBER_TOO_LARGE, 0);
    decimal("0.0000000000001", 0, 100 * NUMBER_ONE, NUMBER_GOOD, 1);
    decimal("99999999999999999999999", 0, 100 * NUMBER_ONE, NUMBER_TOO_LARGE, 0);
    decimal("1.123456789", 0, 100 * NUMBER_ONE, NUMBER_GOOD, 1123456789);
}

static void printable(const char *text, const char *expected)
{
    char result[64];
    printable_text(text, result, sizeof result);
    CHECK_TEXT(result, expected);
}

void test_arguments(void)
{
    static const struct option_form forms[] = {
        { 'a', "all", NULL }, { 'n', "number", "1 to 5" }, { 0, "long", "words" }
    };
    char *values[] = { "program", "-an5", "-n", "-7", "--number=", "--long=a=b", "--long", "--all",
                       "--all", "-aa", "--", NULL };
    struct arguments walk;
    struct problem problem;
    const char *value;

    arguments_start(&walk, 11, values, forms, 3);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 0);
    CHECK(value == NULL);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 1);
    CHECK_TEXT(value, "5");
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 1);
    CHECK_TEXT(value, "-7");
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 1);
    CHECK_TEXT(value, "");
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 2);
    CHECK_TEXT(value, "a=b");
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 2);
    CHECK_TEXT(value, "--all");
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 0);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 0);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), 0);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), ARGUMENTS_END);

    static const struct {
        char *argument;
        const char *problem;
    } wrong[] = {
        { "-n", "--number: the value is missing (1 to 5)" },
        { "--long", "--long: the value is missing (words)" },
        { "--all=yes", "--all: takes no value" },
        { "--al", "unknown option --al" },
        { "--=x", "unknown option --=x" },
        { "-x", "unknown option -x" },
        { "-ax", "unknown option -x" },
        { "word", "surplus argument word; only options are allowed" },
        { "-", "surplus argument -; only options are allowed" },
        { "", "surplus argument ; only options are allowed" },
    };
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        char *list[] = { "program", wrong[i].argument, NULL };
        int result;
        check_case("argument \"%s\"", wrong[i].argument);
        arguments_start(&walk, 2, list, forms, 3);
        while ((result = arguments_next(&walk, &value, &problem)) >= 0)
            ;
        CHECK_NUMBER(result, ARGUMENTS_WRONG);
        CHECK_TEXT(problem.text, wrong[i].problem);
    }
    check_case("%s", "");

    char *surplus[] = { "program", "--", "--all", NULL };
    arguments_start(&walk, 3, surplus, forms, 3);
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), ARGUMENTS_WRONG);
    CHECK_TEXT(problem.text, "surplus argument --all; only options are allowed");
    arguments_start(&walk, 0, surplus, forms, 3); /* started without even a name */
    CHECK_NUMBER(arguments_next(&walk, &value, &problem), ARGUMENTS_END);

    /* The tests run in a UTF-8 locale where there is one. */
    printable("a\033[31mb\n\tc\x7F", "a[31mbc");
    printable("a\x9B" "b", "ab");
    printable("a\xE2\x80\xAE" "b\xE2\x81\xA9" "c\xD8\x9C" "d", "abcd"); /* they turn the text around */
    printable("", "");
    printable("0123456789012345678901234567890123456789012345678901234567890123456789",
              "012345678901234567890123456789012345678901234567890123456789...");
}

static void ink_text(const char *hexadecimal, enum palette palette, const char *expected)
{
    struct colour colour;
    struct text text = { 0 };

    check_case("colour %s in palette %d", hexadecimal, palette);
    if (!CHECK(colour_read(hexadecimal, &colour)))
        return;
    ink_select(colour_ink(colour, palette), &text);
    text_add(&text, "", 1);
    CHECK(text.size > 3 && text.bytes[0] == '\033');
    CHECK_TEXT(text.bytes + 1, expected);
    text_free(&text);
}

/* Relative luminance after WCAG 2. */
static double luminance(struct colour colour)
{
    const double channels[3] = { colour.red / 255.0, colour.green / 255.0, colour.blue / 255.0 };
    const double weights[3] = { 0.2126, 0.7152, 0.0722 };
    double sum = 0;

    for (int i = 0; i < 3; ++i)
        sum += weights[i] * (channels[i] <= 0.04045 ? channels[i] / 12.92
                                                    : pow((channels[i] + 0.055) / 1.055, 2.4));
    return sum;
}

/* Which of the six parts of the circle of hues, from the order of the channels. */
static int hue_part(struct colour c)
{
    return (c.red >= c.green) + 2 * (c.green >= c.blue) + 4 * (c.blue >= c.red);
}

void test_strong_colours(void)
{
    struct random random = random_start(8);
    int parts[8] = { 0 };

    for (int i = 0; i < 20000; ++i) {
        struct colour colour = colour_strong(&random);
        double light = luminance(colour);
        int most = colour.red > colour.green ? colour.red : colour.green;
        int least = colour.red < colour.green ? colour.red : colour.green;
        most = colour.blue > most ? colour.blue : most;
        least = colour.blue < least ? colour.blue : least;
        check_case("colour %d, %d, %d", colour.red, colour.green, colour.blue);
        CHECK((light + 0.05) / 0.05 >= 3 && 1.05 / (light + 0.05) >= 3);
        CHECK(most - least >= 90); /* no grey */
        ++parts[hue_part(colour)];
    }
    for (int i = 1; i < 7; ++i) {
        check_case("part %d of the hues", i);
        CHECK(parts[i] > 20000 / 6 * 9 / 10 && parts[i] < 20000 / 6 * 11 / 10);
    }
}

void test_colour(void)
{
    static const char *const wrong[] = { "", "pink", "GREEN", "green ", "#00ff00", "00ff0", "00ff000",
                                         "00fg00", "0x00ff", " 0ff00", "-0ff00", "random1" };
    struct colour colour;

    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        check_case("colour \"%s\"", wrong[i]);
        CHECK(!colour_read(wrong[i], &colour));
    }
    check_case("%s", "");
    CHECK(colour_read("aBcD0f", &colour) && colour.red == 0xAB && colour.green == 0xCD && colour.blue == 0x0F);
    CHECK(colour_read("green", &colour) && colour.red == 0x19 && colour.green == 0x99 && colour.blue == 0x19);
    CHECK(colour_read("magenta", &colour) && colour.red == 0x99 && colour.green == 0x19 && colour.blue == 0x99);
    for (int i = 0; i < COLOUR_NAMES; ++i) {
        struct text text = { 0 };
        CHECK(colour_read(colour_names[i], &colour));
        /* Each name is nearest to the colour with its number in the terminal. */
        ink_select(colour_ink(colour, PALETTE_16), &text);
        CHECK_NUMBER(text.size, 5);
        CHECK(text.size == 5 && text.bytes[2] == '3' && text.bytes[3] == '0' + i);
        text_free(&text);
    }

    ink_text("0c22ff", PALETTE_24BIT, "[38;2;12;34;255m");
    ink_text("000000", PALETTE_24BIT, "[38;2;0;0;0m");
    ink_text("ffffff", PALETTE_24BIT, "[38;2;255;255;255m");
    ink_text("000000", PALETTE_256, "[38;5;16m");
    ink_text("ffffff", PALETTE_256, "[38;5;231m");
    ink_text("ff0000", PALETTE_256, "[38;5;196m");
    ink_text("199919", PALETTE_256, "[38;5;28m");
    ink_text("808080", PALETTE_256, "[38;5;244m");
    ink_text("5f87af", PALETTE_256, "[38;5;67m");
    ink_text("000000", PALETTE_16, "[30m");
    ink_text("ffffff", PALETTE_16, "[97m");
    ink_text("ff5555", PALETTE_16, "[91m");
    ink_text("aaaaaa", PALETTE_16, "[37m");
    ink_text("0000aa", PALETTE_16, "[34m");
    check_case("%s", "");
    CHECK_NUMBER(colour_ink(colour, PALETTE_NONE), 0);

    /* Limits for channels at both ends: never beyond them, never around them. */
    static const int variances[] = { 0, 50, 255 };
    struct random random = random_start(5);
    for (int i = 0; i < 3; ++i) {
        int variance = variances[i];
        int least_green = 255, most_red = 0;
        const struct colour base = { 0, 255, 128 };
        int middle_least = 255, middle_most = 0;
        for (int k = 0; k < 20000; ++k) {
            colour = colour_vary(base, variance, &random);
            CHECK(colour.red <= variance && colour.green >= 255 - variance);
            least_green = colour.green < least_green ? colour.green : least_green;
            most_red = colour.red > most_red ? colour.red : most_red;
            middle_least = colour.blue < middle_least ? colour.blue : middle_least;
            middle_most = colour.blue > middle_most ? colour.blue : middle_most;
        }
        check_case("variance %d", variance);
        CHECK_NUMBER(least_green, 255 - variance);
        CHECK_NUMBER(most_red, variance);
        CHECK_NUMBER(middle_least, variance > 128 ? 0 : 128 - variance);
        CHECK_NUMBER(middle_most, variance > 127 ? 255 : 128 + variance);
    }
    check_case("%s", "");

    CHECK_NUMBER(palette_guess(NULL, NULL, NULL), PALETTE_16);
    CHECK_NUMBER(palette_guess("", "xterm", NULL), PALETTE_16);
    CHECK_NUMBER(palette_guess("1", "xterm-256color", "truecolor"), PALETTE_NONE);
    CHECK_NUMBER(palette_guess(NULL, "dumb", "truecolor"), PALETTE_NONE);
    CHECK_NUMBER(palette_guess(NULL, "vt100", NULL), PALETTE_NONE);
    CHECK_NUMBER(palette_guess(NULL, "xterm", "truecolor"), PALETTE_24BIT);
    CHECK_NUMBER(palette_guess(NULL, NULL, "24bit"), PALETTE_24BIT);
    CHECK_NUMBER(palette_guess(NULL, "screen-256color", ""), PALETTE_256);
    CHECK_NUMBER(palette_guess(NULL, "xterm", "yes"), PALETTE_16);
}

/* Feeds bytes and lists the keys, as characters or as names in brackets. */
static const char *keys_of(const char *bytes, size_t size, bool give_up)
{
    static char list[400];
    struct keys keys = { 0 };
    size_t used = 0;

    list[0] = '\0';
    for (size_t i = 0; i <= size; ++i) {
        int key = i < size ? keys_byte(&keys, (unsigned char)bytes[i])
                  : give_up && keys_undecided(&keys) ? keys_give_up(&keys) : KEY_NOTHING;
        if (key == KEY_NOTHING)
            continue;
        if (key == KEY_OTHER)
            used += (size_t)snprintf(list + used, sizeof list - used, "<other>");
        else if (key == KEY_ESCAPE)
            used += (size_t)snprintf(list + used, sizeof list - used, "<escape>");
        else if (key < ' ' || key > '~')
            used += (size_t)snprintf(list + used, sizeof list - used, "<%d>", key);
        else
            used += (size_t)snprintf(list + used, sizeof list - used, "%c", key);
    }
    if (!give_up && keys_undecided(&keys))
        (void)snprintf(list + used, sizeof list - used, "<undecided>");
    return list;
}

#define KEYS(bytes, expected) CHECK_TEXT(keys_of(bytes, sizeof bytes - 1, true), expected)

void test_speed(void)
{
    CHECK_NUMBER(player_faster(10000), 8000);
    CHECK_NUMBER(player_faster(1), 1);
    CHECK_NUMBER(player_slower(100), 125);
    CHECK_NUMBER(player_slower(9000), 10000);
    CHECK_NUMBER(player_slower(10000), 10000);
    for (uint64_t delay = DELAY_LEAST; delay <= DELAY_MOST; ++delay) {
        uint64_t faster = player_faster(delay), slower = player_slower(delay);
        check_case("delay %d", (int)delay);
        CHECK(faster >= DELAY_LEAST && (faster < delay || delay == DELAY_LEAST));
        CHECK(slower <= DELAY_MOST && (slower > delay || delay == DELAY_MOST));
    }
}

void test_keys(void)
{
    KEYS("aq +", "aq +");
    KEYS("\x03\x1A\0\x7F", "<3><26><other><127>");
    KEYS("\xC3\xA9", "<other><other>");

    KEYS("\033", "<escape>");
    KEYS("\033\033", "<escape>");
    KEYS("\033\x03", "<3>");
    KEYS("\033q", "<other>"); /* Alt and q */
    KEYS("\033\r", "<other>"); /* Alt and Enter */
    KEYS("\033\x01\033\x1A\033\0", "<other><other><other>"); /* Ctrl, Alt and a letter */
    CHECK_TEXT(keys_of("\033", 1, false), "<undecided>");
    CHECK_TEXT(keys_of("\033[", 2, false), "<undecided>");
    CHECK_TEXT(keys_of("\033[1;5", 5, false), "<undecided>");

    KEYS("\033[A", "<other>");
    KEYS("\033OA", "<other>");
    KEYS("\033\033[A", "<other>"); /* an arrow with Alt on some terminals */
    KEYS("\033[1;5C", "<other>");
    KEYS("\033[15~q", "<other>q");
    KEYS("\033[3~", "<other>");
    KEYS("\033OP\033[24~x", "<other><other>x");
    KEYS("\033[", "<other>"); /* Alt and [ */
    KEYS("\033O", "<other>");
    KEYS("\033[1;5", "");
    KEYS("\033[1\x03", "<3>");
    KEYS("\033O\x03", "<3>");
    KEYS("\033[99999999999999999999~", "<other>");

    /* F2 with Shift and with Ctrl, as some terminals send it, and a key of the
     * number pad: not the letters Q and q */
    KEYS("\033O2Qx", "<other>x");
    KEYS("\033O5Q\033O1;5Q\033O5q", "<other><other><other>");
    KEYS("\033O2", "<other>");
    KEYS("\033O5\x03", "<3>");
    KEYS("\033[[Bx", "<other>x"); /* F2 of the Linux console */
    KEYS("\033[23$q", "<other>q"); /* F11 with Shift on rxvt */
    /* Alt and the characters that begin a longer answer of the terminal */
    KEYS("\033]", "<other>");
    KEYS("\033P", "<other>");
    KEYS("\033X", "<other>");
    KEYS("\033^", "<other>");
    KEYS("\033_", "<other>");

    /* pasted text, also with things in it that look like keys */
    KEYS("\033[200~q \033[A\x1A p\033\033[201~x", "x");
    KEYS("\033[200~q\033[201~\033[200~q\033[201~q", "q");
    KEYS("\033[200~abc\x03", "<3>"); /* Ctrl-C is never lost */

    /* mouse reports: the old form, that of urxvt, and the new one */
    KEYS("\033[M qqx", "x");
    KEYS("\033[M \x03", "<3>");
    KEYS("\033[32;10;12Mx", "x");
    KEYS("\033[<0;10;12M\033[<0;10;12mx", "x");

    /* focus, and answers to questions of another program */
    KEYS("\033[I\033[Ox", "x");
    KEYS("\033[?62;4c\033[>41;0cx", "x");
    KEYS("\033[?2026;2$yx", "x");
    KEYS("\033]11;rgb:0000/qq/00\033\\x", "x");
    KEYS("\033]11;rgb:0000/qq/00\x07x", "x");
    KEYS("\033P1+rqq\033\\x", "x");
    KEYS("\033]q\x03", "<3>");
    KEYS("\033]q\033[A", "<other>");
    KEYS("\033]11;q", "");
}

void test_text(void)
{
    struct text text = { 0 };

    text_number(&text, 0);
    text_string(&text, ",");
    text_number(&text, 4294967295u);
    text_add(&text, "", 0);
    CHECK_NUMBER(text.size, 12);
    CHECK(memcmp(text.bytes, "0,4294967295", 12) == 0);

    size_t room = text.room;
    text_clear(&text);
    CHECK_NUMBER(text.size, 0);
    CHECK_NUMBER(text.room, room);
    for (int i = 0; i < 100000; ++i)
        text_string(&text, "ab");
    CHECK_NUMBER(text.size, 200000);
    CHECK(memcmp(text.bytes + 199998, "ab", 2) == 0);

    /* More than any machine has: noted, and nothing is lost or written. */
    text_add(&text, "x", SIZE_MAX - text.size);
    CHECK(text.failed);
    text_string(&text, "more");
    CHECK_NUMBER(text.size, 200000);
    text_free(&text);
    CHECK(text.bytes == NULL && !text.failed);
}

/* Four characters of different sizes. */
static const struct glyph letters[] = { { " ", 1 }, { "a", 1 }, { "\xC3\xA9", 2 }, { "\xE2\x94\x81", 3 } };

/* The screen after the painter's bytes has to equal the picture, whatever the
 * picture before was. */
static void paint_pictures(int columns, int rows, enum palette palette, bool bold, struct random *random)
{
    struct painter painter = { .glyphs = letters, .bold = bold };
    struct picture picture = { 0 };
    struct screen screen;
    struct text text = { 0 };

    check_case("%dx%d, palette %d", columns, rows, palette);
    screen_start(&screen, columns, rows);
    if (!CHECK(picture_resize(&picture, columns, rows)))
        return;
    text_string(&text, "\033[?1049h\033[?25l\033[?7l");
    CHECK(painter_clear(&painter, columns, rows, &text));
    for (int round = 0; round < 30; ++round) {
        uint64_t part = round % 4 == 0 ? 100 : 1 + random_below(random, 20);
        long before = screen.pictures;
        struct picture old = { 0 };

        if (round != 21) /* after a new start the old picture is an empty one */
            copy_picture(&old, &picture);
        else if (!picture_resize(&old, columns, rows))
            abort();
        for (size_t i = 0; i < picture_places(&picture); ++i) {
            struct colour colour = { (uint8_t)random_below(random, 256), (uint8_t)random_below(random, 3), 7 };
            if (!random_chance(random, part, 100))
                continue;
            picture.cells[i].glyph = (uint32_t)random_below(random, 4);
            picture.cells[i].ink = picture.cells[i].glyph == 0 ? 0 : colour_ink(colour, palette);
        }
        painter_paint(&painter, &picture, &text);
        CHECK(!text.failed);
        screen_write(&screen, text.bytes, text.size);
        text_clear(&text);
        CHECK(screen_shows(&screen, &picture, columns, letters, bold, true));
        CHECK_NUMBER(screen.pictures, before + !same_picture(&old, &picture));
        picture_free(&old);

        if (round == 20) { /* start again: everything has to come once more */
            CHECK(painter_clear(&painter, columns, rows, &text));
            screen_write(&screen, text.bytes, text.size);
            text_clear(&text);
        }
    }
    painter_paint(&painter, &picture, &text);
    CHECK_NUMBER(text.size, 0); /* nothing new, nothing sent */
    if (palette == PALETTE_NONE)
        CHECK_NUMBER(screen.colour_sequences, 0);
    CHECK_TEXT(screen.first_fault, "");
    screen_free(&screen);
    text_free(&text);
    picture_free(&picture);
    painter_free(&painter);
}

void test_painter(void)
{
    static const int sizes[][2] = { { 1, 1 }, { 1, 9 }, { 9, 1 }, { 2, 2 }, { 80, 24 }, { 300, 7 }, { 3, 200 } };
    struct random random = random_start(3);

    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i)
        for (int palette = PALETTE_NONE; palette <= PALETTE_24BIT; ++palette)
            paint_pictures(sizes[i][0], sizes[i][1], (enum palette)palette, i % 2 == 0, &random);

    /* A new size without a new painter. */
    struct painter painter = { .glyphs = letters };
    struct picture picture = { 0 };
    struct text text = { 0 };
    CHECK(painter_clear(&painter, 5, 5, &text) && painter_clear(&painter, 9, 2, &text));
    CHECK(picture_resize(&picture, 9, 2));
    text_clear(&text);
    picture_at(&picture, 8, 1)->glyph = 1;
    painter_paint(&painter, &picture, &text);
    text_add(&text, "", 1);
    CHECK_TEXT(text.bytes, "\033[?2026h\033[2;9Ha\033[?2026l");
    text_free(&text);
    picture_free(&picture);
    painter_free(&painter);
}

void test_picture_text(void)
{
    struct picture picture = { 0 };
    struct text text = { 0 };
    const struct colour red = { 170, 0, 0 };

    CHECK(picture_resize(&picture, 4, 2));
    picture_at(&picture, 1, 0)->glyph = 1;
    picture_at(&picture, 1, 0)->ink = colour_ink(red, PALETTE_16);
    picture_at(&picture, 3, 0)->glyph = 3;
    picture_at(&picture, 3, 0)->ink = colour_ink(red, PALETTE_16);
    picture_text(&picture, letters, false, true, &text);
    text_add(&text, "", 1);
    CHECK_TEXT(text.bytes, " a \xE2\x94\x81\n    \n");
    text_clear(&text);
    picture_text(&picture, letters, true, true, &text);
    text_add(&text, "", 1);
    CHECK_TEXT(text.bytes, "\033[1m \033[31ma \xE2\x94\x81\033[0m\n\033[1m    \033[0m\n");
    text_clear(&text);
    picture_text(&picture, letters, true, false, &text);
    text_add(&text, "", 1);
    CHECK_TEXT(text.bytes, " \033[31ma \xE2\x94\x81\033[0m\n    \033[0m\n");
    text_free(&text);
    picture_free(&picture);
}
