#include "platform.h"

#include "text.h"

#include <string.h>

#define REPLACEMENT "\xEF\xBF\xBD"

size_t text_decode(const char *bytes, size_t length, uint32_t *character)
{
    const unsigned char *s = (const unsigned char *)bytes;
    uint32_t value, smallest;
    size_t size, i;

    if (s[0] < 0x80) {
        *character = s[0];
        return 1;
    }
    if (s[0] >= 0xC2 && s[0] <= 0xDF) {
        size = 2;
        value = s[0] & 0x1FU;
        smallest = 0x80;
    } else if (s[0] >= 0xE0 && s[0] <= 0xEF) {
        size = 3;
        value = s[0] & 0x0FU;
        smallest = 0x800;
    } else if (s[0] >= 0xF0 && s[0] <= 0xF4) {
        size = 4;
        value = s[0] & 0x07U;
        smallest = 0x10000;
    } else {
        return 0;
    }
    if (size > length)
        return 0;
    for (i = 1; i < size; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return 0;
        value = value << 6 | (s[i] & 0x3FU);
    }
    if (value < smallest || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
        return 0;
    *character = value;
    return size;
}

void text_add_xml(struct buf *out, const char *bytes, size_t length)
{
    size_t at = 0;

    while (at < length) {
        uint32_t c = 0;
        size_t size = text_decode(bytes + at, length - at, &c);

        if (size == 0) {
            buf_str(out, REPLACEMENT);
            size = 1;
        } else if (c < 0x20 || c == 0xFFFE || c == 0xFFFF) {
            buf_str(out, REPLACEMENT);
        } else if (c == '&') {
            buf_str(out, "&amp;");
        } else if (c == '<') {
            buf_str(out, "&lt;");
        } else if (c == '>') {
            buf_str(out, "&gt;");
        } else if (c == '"') {
            buf_str(out, "&quot;");
        } else if (c == '\'') {
            buf_str(out, "&#39;");
        } else {
            buf_add(out, bytes + at, size);
        }
        at += size;
    }
}

static bool is_unreserved(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
           c == '_' || c == '~';
}

void text_add_url(struct buf *out, const char *bytes, size_t length)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t i;

    for (i = 0; i < length; i++) {
        unsigned char c = (unsigned char)bytes[i];

        if (is_unreserved(bytes[i])) {
            buf_byte(out, bytes[i]);
        } else {
            buf_byte(out, '%');
            buf_byte(out, hex[c >> 4]);
            buf_byte(out, hex[c & 15]);
        }
    }
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

bool text_decode_url(struct buf *out, const char *text, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++) {
        if (is_unreserved(text[i])) {
            buf_byte(out, text[i]);
        } else {
            int high, low;
            char byte;

            if (text[i] != '%' || length - i < 3)
                return false;
            high = hex_digit(text[i + 1]);
            low = hex_digit(text[i + 2]);
            if (high < 0 || low < 0)
                return false;
            byte = (char)(unsigned char)(high * 16 + low);
            if (is_unreserved(byte))
                return false;
            buf_byte(out, byte);
            i += 2;
        }
    }
    return true;
}

static bool breaks_line(char c)
{
    return c == '\t' || c == '\n' || c == '\r';
}

void text_add_menu(struct buf *out, const char *bytes, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++) {
        if (breaks_line(bytes[i])) {
            buf_str(out, REPLACEMENT);
        } else {
            if (bytes[i] == '|')
                buf_byte(out, '\\');
            buf_byte(out, bytes[i]);
        }
    }
}

bool text_fits_menu(const char *bytes, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++)
        if (breaks_line(bytes[i]))
            return false;
    return true;
}

static bool is_control(uint32_t c)
{
    return c < 0x20 || (c >= 0x7F && c <= 0x9F);
}

void text_add_visible(struct buf *out, const char *bytes, size_t length)
{
    static const char hex[] = "0123456789abcdef";
    size_t at = 0;

    while (at < length) {
        uint32_t c = 0;
        size_t size = text_decode(bytes + at, length - at, &c);

        if (size > 0 && !is_control(c) && c != '\\') {
            buf_add(out, bytes + at, size);
            at += size;
            continue;
        }
        if (size == 0)
            size = 1;
        for (; size > 0; size--, at++) {
            unsigned char byte = (unsigned char)bytes[at];

            buf_byte(out, '\\');
            if (byte == '\\') {
                buf_byte(out, '\\');
            } else if (byte == '\n') {
                buf_byte(out, 'n');
            } else if (byte == '\r') {
                buf_byte(out, 'r');
            } else if (byte == '\t') {
                buf_byte(out, 't');
            } else {
                buf_byte(out, 'x');
                buf_byte(out, hex[byte >> 4]);
                buf_byte(out, hex[byte & 15]);
            }
        }
    }
}

bool text_has_control(const char *text)
{
    size_t length = strlen(text), at = 0;

    while (at < length) {
        uint32_t c = 0;
        size_t size = text_decode(text + at, length - at, &c);

        if (size > 0 && is_control(c))
            return true;
        at += size > 0 ? size : 1;
    }
    return false;
}

/* True if the bytes are the beginning of a valid character that goes on behind the end. */
static bool is_cut_off(const char *bytes, size_t length)
{
    char padded[4];
    uint32_t c;
    int filler;

    if (length >= 4)
        return false;
    /* Some first bytes allow only a part of the continuation bytes, so both ends of the range are tried. */
    for (filler = 0x80; filler <= 0xBF; filler += 0x3F) {
        size_t total;

        memcpy(padded, bytes, length);
        memset(padded + length, (char)(unsigned char)filler, sizeof padded - length);
        for (total = length + 1; total <= sizeof padded; total++)
            if (text_decode(padded, total, &c) == total)
                return true;
    }
    return false;
}

bool text_is_binary(const char *bytes, size_t length, bool more)
{
    size_t at = 0;

    while (at < length) {
        uint32_t c = 0;
        size_t size = text_decode(bytes + at, length - at, &c);

        if (size == 0)
            return !(more && is_cut_off(bytes + at, length - at));
        if (c == 0)
            return true;
        at += size;
    }
    return false;
}

char text_item_type(const char *name)
{
    static const struct {
        char type;
        const char *extensions;
    } table[] = {
        {'g', " gif "},
        {'I', " apng avif bmp heic heif ico jfif jpe jpeg jpg jxl pbm pcx pgm png pnm ppm psd svg svgz tga tif tiff webp "
              "xbm xcf xpm "},
        {'h', " htm html shtml xht xhtml "},
        {'0', " adoc asc awk c cc cfg cmake conf cpp css csv cxx diff go h hh hpp ini java js json log lua md mdoc "
              "patch pl po py rb rs rst sh sql tcl tex toml ts tsv txt xml yaml yml "},
        {'9', " 7z a aac ai apk avi bin bz2 class cpio db deb dll dmg doc docx eot epub exe flac flv gz iso jar lz lz4 "
              "lzma m4a m4v mid mkv mobi mov mp2 mp3 mp4 mpeg mpg o odg odp ods odt ogg ogv opus otf pdf ppt pptx "
              "rar rpm so sqlite swf tar tbz tgz ttf txz wasm wav webm wma wmv woff woff2 xls xlsx xz z zip zst "},
    };
    const char *dot = strrchr(name, '.');
    char word[16];
    size_t length, i;

    /* A leading dot starts a hidden name and not an extension. */
    if (dot == NULL || dot == name)
        return '\0';
    length = strlen(dot + 1);
    if (length == 0 || length > sizeof word - 3)
        return '\0';
    word[0] = ' ';
    for (i = 0; i < length; i++) {
        char c = dot[1 + i];

        if (c == ' ')
            return '\0';
        word[1 + i] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    word[1 + length] = ' ';
    word[2 + length] = '\0';
    for (i = 0; i < sizeof table / sizeof table[0]; i++)
        if (strstr(table[i].extensions, word) != NULL)
            return table[i].type;
    return '\0';
}

static void add_padded(struct buf *out, int number, int width)
{
    int limit = 1;

    while (--width > 0)
        limit *= 10;
    for (; limit > 1 && number < limit; limit /= 10)
        buf_byte(out, '0');
    buf_num(out, number);
}

void text_add_time(struct buf *out, time_t when)
{
    struct tm parts;

    if (gmtime_r(&when, &parts) == NULL || parts.tm_year < -1900 || parts.tm_year > 1000000)
        return;
    add_padded(out, parts.tm_year + 1900, 4);
    buf_byte(out, '-');
    add_padded(out, parts.tm_mon + 1, 2);
    buf_byte(out, '-');
    add_padded(out, parts.tm_mday, 2);
    buf_byte(out, 'T');
    add_padded(out, parts.tm_hour, 2);
    buf_byte(out, ':');
    add_padded(out, parts.tm_min, 2);
    buf_byte(out, ':');
    add_padded(out, parts.tm_sec, 2);
    buf_byte(out, 'Z');
}

uint32_t text_checksum(const char *bytes, size_t length)
{
    uint32_t table[256], crc = 0xFFFFFFFFU;
    size_t i;

    for (i = 0; i < 256; i++) {
        uint32_t entry = (uint32_t)i;
        int bit;

        for (bit = 0; bit < 8; bit++)
            entry = (entry & 1U) != 0 ? entry >> 1 ^ 0xEDB88320U : entry >> 1;
        table[i] = entry;
    }
    for (i = 0; i < length; i++)
        crc = table[(crc ^ (unsigned char)bytes[i]) & 0xFFU] ^ crc >> 8;
    return crc ^ 0xFFFFFFFFU;
}
