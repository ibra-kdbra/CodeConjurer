/* Text: UTF-8, escaping for each place where a name is inserted, file types, time stamps. No files, no output. */
#ifndef TEXT_H
#define TEXT_H

#include "mem.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* Reads one character. Returns its length in bytes, or 0 if the bytes are not valid UTF-8. `length` is at least 1. */
size_t text_decode(const char *bytes, size_t length, uint32_t *character);

/* XML text and quoted attribute values. Whatever XML 1.0 or UTF-8 does not allow becomes U+FFFD, and so do line
 * feed, carriage return and tab, which would be changed by the parser. */
void text_add_xml(struct buf *out, const char *bytes, size_t length);

/* One component of a URL path: everything but the unreserved characters of RFC 3986 is percent-encoded. */
void text_add_url(struct buf *out, const char *bytes, size_t length);

/* Reverses text_add_url(). False if the text is not something text_add_url() writes. */
bool text_decode_url(struct buf *out, const char *text, size_t length);

/* One field of a Gopher menu line. A line cannot carry tab, line feed and carriage return; they become U+FFFD. */
void text_add_menu(struct buf *out, const char *bytes, size_t length);

/* True if text_add_menu() can write the bytes without changing them. */
bool text_fits_menu(const char *bytes, size_t length);

/* Text for a terminal: control characters, backslashes and invalid UTF-8 are shown as escape sequences. */
void text_add_visible(struct buf *out, const char *bytes, size_t length);

/* True if the text holds a control character (C0, DEL or C1). */
bool text_has_control(const char *text);

/* True for a NUL byte or invalid UTF-8. `more` says that the data goes on, so a character may be cut off. */
bool text_is_binary(const char *bytes, size_t length, bool more);

/* Gopher item type of a file name with a known extension, otherwise '\0'. */
char text_item_type(const char *name);

/* YYYY-MM-DDThh:mm:ssZ; nothing if the time cannot be expressed. */
void text_add_time(struct buf *out, time_t when);

/* CRC-32 as used by zip and PNG. */
uint32_t text_checksum(const char *bytes, size_t length);

#endif
