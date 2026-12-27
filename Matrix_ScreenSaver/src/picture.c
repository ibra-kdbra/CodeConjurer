#include "picture.h"

#include <stdlib.h>
#include <string.h>

bool picture_resize(struct picture *picture, int columns, int rows)
{
    /* calloc() reports a product that does not fit instead of wrapping around. */
    struct cell *cells = calloc((size_t)columns, (size_t)rows * sizeof *cells);
    if (cells == NULL)
        return false;
    free(picture->cells);
    picture->cells = cells;
    picture->columns = columns;
    picture->rows = rows;
    return true;
}

void picture_clear(struct picture *picture)
{
    if (picture->cells != NULL)
        memset(picture->cells, 0, picture_places(picture) * sizeof *picture->cells);
}

void picture_free(struct picture *picture)
{
    free(picture->cells);
    *picture = (struct picture){ 0 };
}

void picture_text(const struct picture *picture, const struct glyph *glyphs, bool attributes,
                  bool bold, struct text *text)
{
    for (int row = 0; row < picture->rows; ++row) {
        ink pen = 0;

        if (attributes && bold)
            text_string(text, "\033[1m");
        for (int column = 0; column < picture->columns; ++column) {
            const struct cell *cell = picture_at(picture, column, row);
            if (attributes && cell->glyph != 0 && cell->ink != pen) {
                ink_select(cell->ink, text);
                pen = cell->ink;
            }
            text_add(text, glyphs[cell->glyph].bytes, glyphs[cell->glyph].size);
        }
        if (attributes)
            text_string(text, "\033[0m");
        text_string(text, "\n");
    }
}
