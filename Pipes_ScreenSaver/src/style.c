#include "style.h"

#include <langinfo.h>
#include <string.h>
#include <strings.h>

#define GLYPH(text) { text, sizeof text - 1 }

/* A pipe never ends inside of the window, so no place has a single open side. */
#define NONE GLYPH(" ")

/* In the order of the numbers of the sets. The names say which sides are open:
 * up is 1, right 2, down 4, left 8. */
static const struct glyph tables[][SIDE_SETS] = {
    [STYLE_HEAVY] = {
        /* none, up, right, up right */
        NONE, NONE, NONE, GLYPH("┗"),
        /* down, up down, right down, up right down */
        NONE, GLYPH("┃"), GLYPH("┏"), GLYPH("┣"),
        /* left, up left, right left, up right left */
        NONE, GLYPH("┛"), GLYPH("━"), GLYPH("┻"),
        /* down left, up down left, right down left, all */
        GLYPH("┓"), GLYPH("┫"), GLYPH("┳"), GLYPH("╋"),
    },
    [STYLE_LIGHT] = {
        NONE, NONE, NONE, GLYPH("└"),
        NONE, GLYPH("│"), GLYPH("┌"), GLYPH("├"),
        NONE, GLYPH("┘"), GLYPH("─"), GLYPH("┴"),
        GLYPH("┐"), GLYPH("┤"), GLYPH("┬"), GLYPH("┼"),
    },
    [STYLE_ROUND] = {
        NONE, NONE, NONE, GLYPH("╰"),
        NONE, GLYPH("│"), GLYPH("╭"), GLYPH("├"),
        NONE, GLYPH("╯"), GLYPH("─"), GLYPH("┴"),
        GLYPH("╮"), GLYPH("┤"), GLYPH("┬"), GLYPH("┼"),
    },
    [STYLE_DOUBLE] = {
        NONE, NONE, NONE, GLYPH("╚"),
        NONE, GLYPH("║"), GLYPH("╔"), GLYPH("╠"),
        NONE, GLYPH("╝"), GLYPH("═"), GLYPH("╩"),
        GLYPH("╗"), GLYPH("╣"), GLYPH("╦"), GLYPH("╬"),
    },
    [STYLE_ASCII] = {
        NONE, NONE, NONE, GLYPH("+"),
        NONE, GLYPH("|"), GLYPH("+"), GLYPH("+"),
        NONE, GLYPH("+"), GLYPH("-"), GLYPH("+"),
        GLYPH("+"), GLYPH("+"), GLYPH("+"), GLYPH("+"),
    },
};

bool style_name(const char *name, enum style *style)
{
    static const char *const names[] = { "heavy", "light", "round", "double", "ascii" };

    for (int i = 0; i < 5; ++i) {
        if (strcmp(name, names[i]) == 0) {
            *style = (enum style)i;
            return true;
        }
    }
    return false;
}

const struct glyph *style_glyphs(enum style style)
{
    return tables[style];
}

bool locale_is_utf8(void)
{
    const char *encoding = nl_langinfo(CODESET);
    return strcasecmp(encoding, "UTF-8") == 0 || strcasecmp(encoding, "UTF8") == 0;
}
