#include "colour.h"

#include <string.h>

const char *const colour_names[COLOUR_NAMES] = {
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"
};

/* The upper byte of an ink names the palette, the rest is the colour in it. */
#define INK_16 (UINT32_C(1) << 24)
#define INK_256 (UINT32_C(2) << 24)
#define INK_24BIT (UINT32_C(3) << 24)

/* Brightness of all strong colours, from 0 to 255. */
#define STRONG_BRIGHTNESS 100

struct colour colour_named(int number)
{
    /* Each bit of the number switches one channel. Neither fully dark nor fully
     * bright, so that a variance of 25 is not cut off at either end. */
    struct colour colour = {
        (number & 1) != 0 ? 0x99 : 0x19,
        (number & 2) != 0 ? 0x99 : 0x19,
        (number & 4) != 0 ? 0x99 : 0x19
    };
    return colour;
}

static int hexadecimal(char digit)
{
    static const char digits[] = "0123456789abcdef";
    if (digit >= 'A' && digit <= 'F')
        digit = (char)(digit - 'A' + 'a');
    const char *found = digit == '\0' ? NULL : strchr(digits, digit);
    return found == NULL ? -1 : (int)(found - digits);
}

bool colour_read(const char *text, struct colour *colour)
{
    for (int i = 0; i < COLOUR_NAMES; ++i) {
        if (strcmp(text, colour_names[i]) == 0) {
            *colour = colour_named(i);
            return true;
        }
    }

    if (strlen(text) != 6)
        return false;
    int channels[3];
    for (int i = 0; i < 3; ++i) {
        int high = hexadecimal(text[2 * i]);
        int low = hexadecimal(text[2 * i + 1]);
        if (high < 0 || low < 0)
            return false;
        channels[i] = 16 * high + low;
    }
    colour->red = (uint8_t)channels[0];
    colour->green = (uint8_t)channels[1];
    colour->blue = (uint8_t)channels[2];
    return true;
}

static uint8_t vary(uint8_t channel, int variance, struct random *random)
{
    int value = channel + random_between(random, -variance, variance);
    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

struct colour colour_vary(struct colour base, int variance, struct random *random)
{
    struct colour colour;
    colour.red = vary(base.red, variance, random);
    colour.green = vary(base.green, variance, random);
    colour.blue = vary(base.blue, variance, random);
    return colour;
}

/* Moves a channel towards black or white, by the same part for all channels. */
static uint8_t shade(int channel, int brightness)
{
    if (brightness > STRONG_BRIGHTNESS)
        return (uint8_t)(channel * STRONG_BRIGHTNESS / brightness);
    return (uint8_t)(channel + (255 - channel) * (STRONG_BRIGHTNESS - brightness) / (255 - brightness));
}

struct colour colour_strong(struct random *random)
{
    /* Around the circle of hues one channel is full, one is zero, and the third
     * one goes up or down between them. */
    int hue = (int)random_below(random, 6 * 256);
    int part = hue % 256;
    int red = 0, green = 0, blue = 0;

    switch (hue / 256) {
    case 0: red = 255; green = part; break;
    case 1: red = 255 - part; green = 255; break;
    case 2: green = 255; blue = part; break;
    case 3: green = 255 - part; blue = 255; break;
    case 4: red = part; blue = 255; break;
    default: red = 255; blue = 255 - part; break;
    }

    /* The eye sees green much brighter than blue: weights of ITU-R BT.709. */
    int brightness = (2126 * red + 7152 * green + 722 * blue) / 10000;
    struct colour colour = { shade(red, brightness), shade(green, brightness), shade(blue, brightness) };
    return colour;
}

enum palette palette_guess(const char *no_color, const char *term, const char *colorterm)
{
    if (no_color != NULL && no_color[0] != '\0')
        return PALETTE_NONE;
    if (term != NULL && (strcmp(term, "dumb") == 0 || strcmp(term, "vt100") == 0))
        return PALETTE_NONE;
    if (colorterm != NULL && (strcmp(colorterm, "truecolor") == 0 || strcmp(colorterm, "24bit") == 0))
        return PALETTE_24BIT;
    if (term != NULL && strstr(term, "256color") != NULL)
        return PALETTE_256;
    return PALETTE_16;
}

/* The 16 colours can be changed by the user of a terminal. Taken here are the
 * values of a VGA text screen: a channel is 0 or 170, bright forms add 85. */
static struct colour palette_16(int number)
{
    int bright = number >= 8 ? 85 : 0;
    struct colour colour = {
        (uint8_t)(bright + ((number & 1) != 0 ? 170 : 0)),
        (uint8_t)(bright + ((number & 2) != 0 ? 170 : 0)),
        (uint8_t)(bright + ((number & 4) != 0 ? 170 : 0))
    };
    return colour;
}

/* 16 to 231 are a cube with six levels per channel, 232 to 255 are greys. */
static struct colour palette_256(int number)
{
    static const uint8_t levels[6] = { 0, 95, 135, 175, 215, 255 };
    struct colour colour;

    if (number >= 232) {
        colour.red = colour.green = colour.blue = (uint8_t)(8 + 10 * (number - 232));
    } else {
        number -= 16;
        colour.red = levels[number / 36];
        colour.green = levels[number / 6 % 6];
        colour.blue = levels[number % 6];
    }
    return colour;
}

static int distance(struct colour a, struct colour b)
{
    int red = a.red - b.red, green = a.green - b.green, blue = a.blue - b.blue;
    return red * red + green * green + blue * blue;
}

static uint32_t nearest(struct colour colour, struct colour (*entry)(int), int first, int last)
{
    int best = first;
    for (int i = first + 1; i <= last; ++i)
        if (distance(colour, entry(i)) < distance(colour, entry(best)))
            best = i;
    return (uint32_t)best;
}

ink colour_ink(struct colour colour, enum palette palette)
{
    switch (palette) {
    case PALETTE_16:
        return INK_16 | nearest(colour, palette_16, 0, 15);
    case PALETTE_256:
        return INK_256 | nearest(colour, palette_256, 16, 255);
    case PALETTE_24BIT:
        return INK_24BIT | (uint32_t)colour.red << 16 | (uint32_t)colour.green << 8 | colour.blue;
    case PALETTE_NONE:
        break;
    }
    return 0;
}

void ink_select(ink wanted, struct text *text)
{
    unsigned value = wanted & UINT32_C(0xFFFFFF);

    text_string(text, "\033[");
    switch (wanted & ~UINT32_C(0xFFFFFF)) {
    case INK_16:
        text_number(text, value < 8 ? 30 + value : 90 + value - 8);
        break;
    case INK_256:
        text_string(text, "38;5;");
        text_number(text, value);
        break;
    case INK_24BIT:
        text_string(text, "38;2;");
        text_number(text, value >> 16);
        text_string(text, ";");
        text_number(text, value >> 8 & 255);
        text_string(text, ";");
        text_number(text, value & 255);
        break;
    default:
        text_string(text, "39");
        break;
    }
    text_string(text, "m");
}
