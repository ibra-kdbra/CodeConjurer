#include "characters.h"

#include <langinfo.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>

/* Half-width katakana letters, without the two marks that follow them. */
#define KATAKANA_FIRST 0xFF66
#define KATAKANA_LAST 0xFF9D

bool characters_name(const char *name, enum character_set *set)
{
    static const char *const names[] = { "ascii", "digits", "binary", "katakana" };

    for (int i = 0; i < 4; ++i) {
        if (strcmp(name, names[i]) == 0) {
            *set = (enum character_set)i;
            return true;
        }
    }
    return false;
}

static bool make_table(struct characters *characters, size_t count)
{
    characters->count = 0;
    characters->glyphs = calloc(count + 1, sizeof *characters->glyphs);
    if (characters->glyphs == NULL)
        return false;
    characters->glyphs[0] = (struct glyph){ " ", 1 };
    return true;
}

bool characters_make(struct characters *characters, enum character_set set)
{
    static const struct {
        unsigned first, last;
    } range[] = { { '!', '~' }, { '0', '9' }, { '0', '1' }, { KATAKANA_FIRST, KATAKANA_LAST } };

    if (!make_table(characters, range[set].last - range[set].first + 1))
        return false;
    for (unsigned code = range[set].first; code <= range[set].last; ++code) {
        struct glyph *glyph = &characters->glyphs[++characters->count];
        if (code < 0x80) {
            glyph->bytes[0] = (char)code;
            glyph->size = 1;
        } else { /* the form of UTF-8 for 0x800 to 0xFFFF */
            glyph->bytes[0] = (char)(0xE0 | code >> 12);
            glyph->bytes[1] = (char)(0x80 | (code >> 6 & 0x3F));
            glyph->bytes[2] = (char)(0x80 | (code & 0x3F));
            glyph->size = 3;
        }
    }
    return true;
}

static const char *fault(wchar_t character)
{
    /* iswspace() leaves out the spaces that do not allow a line break. */
    if (iswspace((wint_t)character) || character == 0xA0 || character == 0x2007 || character == 0x202F)
        return "contains a space";
    if (iswcntrl((wint_t)character))
        return "contains a control character";
    /* In the locale C, some systems take every single byte for a character. */
    if (!iswprint((wint_t)character))
        return "contains a character that cannot be shown";
    switch (wcwidth(character)) {
    case 1:
        return NULL;
    case 0:
        return "contains a character without a width of its own";
    case 2:
        return "contains a character that is two columns wide";
    default:
        return "contains a character that cannot be shown";
    }
}

enum own_characters characters_own(struct characters *characters, const char *text, const char **wrong)
{
    mbstate_t state = { 0 };
    size_t left = strlen(text);

    if (left == 0) {
        *wrong = "contains no character";
        return OWN_WRONG;
    }
    if (left > UINT32_MAX / 2 || !make_table(characters, left))
        return OWN_NO_MEMORY;
    while (left > 0) {
        struct glyph *glyph = &characters->glyphs[characters->count + 1];
        wchar_t character;
        size_t size = mbrtowc(&character, text, left, &state);

        *wrong = size == 0 || size > sizeof glyph->bytes
                     ? "contains bytes that are no characters in this locale"
                     : fault(character);
        if (*wrong != NULL) {
            characters_free(characters);
            return OWN_WRONG;
        }
        memcpy(glyph->bytes, text, size);
        glyph->size = (uint8_t)size;
        ++characters->count;
        text += size;
        left -= size;
    }
    return OWN_GOOD;
}

void characters_free(struct characters *characters)
{
    free(characters->glyphs);
    characters->glyphs = NULL;
    characters->count = 0;
}

bool locale_is_utf8(void)
{
    const char *encoding = nl_langinfo(CODESET);
    return strcasecmp(encoding, "UTF-8") == 0 || strcasecmp(encoding, "UTF8") == 0;
}
