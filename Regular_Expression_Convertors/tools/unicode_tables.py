#!/usr/bin/env python3
"""Writes src/unicode_tables.hpp from the character database that comes with Python.

usage: python3 tools/unicode_tables.py > src/unicode_tables.hpp
"""

import unicodedata

LAST = 0x10FFFF
category = [unicodedata.category(chr(code)) for code in range(LAST + 1)]

# Invisible although the general category does not say so: fillers and joining letters of Hangul, the empty braille
# pattern, and the skin tones, which change the emoji in front of them.
hidden = {0x3164, 0xFFA0, 0x2800, *range(0x115F, 0x1200), *range(0xD7B0, 0xD800), *range(0x1F3FB, 0x1F400)}


def invisible(code):
    return category[code] in ("Cc", "Cf", "Cs", "Co", "Zs", "Zl", "Zp", "Mn", "Me") or code in hidden


def wide(code):
    return unicodedata.east_asian_width(chr(code)) in ("W", "F")


def letter_or_digit(code):
    return code >= 0x80 and category[code][0] in "LMN"


def spans(member, longest_gap):
    """Ranges of members. A gap that consists of code points without a character is closed up to this length."""
    result = []
    for code in range(LAST + 1):
        if category[code] == "Cn" or not member(code):
            continue
        if result:
            gap = range(result[-1][1] + 1, code)
            if len(gap) <= longest_gap and all(category[c] == "Cn" for c in gap):
                result[-1][1] = code
                continue
        result.append([code, code])
    return result


def write(name, comment, table):
    print(f"\n// {comment}\ninline constexpr Span {name}[] = {{")
    for i in range(0, len(table), 5):
        print("    " + " ".join(f"{{0x{first:04X}, 0x{last:04X}}}," for first, last in table[i : i + 5]))
    print("};")


# Code points that will never be characters and large areas without any character count as invisible.
for code in range(LAST + 1):
    if 0xFDD0 <= code <= 0xFDEF or code & 0xFFFE == 0xFFFE:
        category[code] = "Cc"
unused = []
for code in range(LAST + 1):
    if category[code] == "Cn":
        if unused and unused[-1][1] == code - 1:
            unused[-1][1] = code
        else:
            unused.append([code, code])
for first, last in unused:
    if last - first >= 255:
        category[first : last + 1] = ["Cc"] * (last + 1 - first)

print("#pragma once")
print(f"\n// Made by tools/unicode_tables.py from version {unicodedata.unidata_version} of the Unicode character database.")
print("// Do not edit. Code points without a character are treated like their neighbours.")
print("\nnamespace regauto {\n\nstruct Span {\n    char32_t first;\n    char32_t last;\n};")
write("invisible_symbols", "Blank, control, formatting and private symbols, and marks that are drawn on their neighbour.",
      spans(invisible, LAST))
write("wide_symbols", "Symbols that take two columns in a terminal.", spans(lambda c: wide(c) and not invisible(c), LAST))
write("letters_and_digits", "Letters, their marks, digits and other numbers beyond ASCII.", spans(letter_or_digit, 255))
print("\n} // namespace regauto")
