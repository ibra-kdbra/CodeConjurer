#include "compare.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool same_place(const struct place *place, const struct cell *cell, const struct glyph *glyph,
                       bool bold)
{
    struct text colour = { 0 };
    bool same;

    if (strlen(place->text) != glyph->size || memcmp(place->text, glyph->bytes, glyph->size) != 0)
        return false;
    if (cell->glyph == 0)
        return place->colour[0] == '\0';
    if (cell->ink == 0)
        return place->colour[0] == '\0' && place->bold == bold;
    ink_select(cell->ink, &colour); /* ESC [ colour m */
    same = place->bold == bold && strlen(place->colour) == colour.size - 3
        && memcmp(place->colour, colour.bytes + 2, colour.size - 3) == 0;
    text_free(&colour);
    return same;
}

bool screen_shows(const struct screen *screen, const struct picture *picture, int columns,
                  const struct glyph *glyphs, bool bold, bool report)
{
    if (screen->rows != picture->rows || screen->columns != picture->columns) {
        if (report)
            printf("    the screen has %dx%d places, the picture %dx%d\n", screen->columns,
                   screen->rows, picture->columns, picture->rows);
        return false;
    }
    for (int row = 0; row < picture->rows; ++row) {
        for (int column = 0; column < columns && column < picture->columns; ++column) {
            const struct place *place = screen_at(screen, column, row);
            const struct cell *cell = picture_at(picture, column, row);
            const struct glyph *glyph = &glyphs[cell->glyph];
            if (same_place(place, cell, glyph, bold))
                continue;
            if (report)
                printf("    column %d, row %d: the screen shows \"%s\" in colour \"%s\", expected \"%.*s\"\n",
                       column + 1, row + 1, place->text, place->colour, glyph->size, glyph->bytes);
            return false;
        }
    }
    return true;
}

bool same_picture(const struct picture *a, const struct picture *b)
{
    return a->columns == b->columns && a->rows == b->rows
        && memcmp(a->cells, b->cells, picture_places(a) * sizeof *a->cells) == 0;
}

void copy_picture(struct picture *to, const struct picture *from)
{
    if ((to->columns != from->columns || to->rows != from->rows)
        && !picture_resize(to, from->columns, from->rows))
        abort();
    memcpy(to->cells, from->cells, picture_places(from) * sizeof *from->cells);
}
