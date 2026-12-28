#!/usr/bin/env python3
"""Writes src/width_table.h: which characters take no column and which take two.

The ranges follow from the general category and the East Asian width that the Unicode standard
assigns to each character; Python's own unicodedata module knows both.

usage: python3 tools/make_width_table.py > src/width_table.h
"""
import unicodedata


def zero(c):
    if 0x1160 <= c <= 0x11FF or 0xD7B0 <= c <= 0xD7C6 or 0xD7CB <= c <= 0xD7FB:
        return True  # vowels and finals of Hangul, drawn into the syllable before them
    if c in (0x200C, 0x200D):
        return True  # joiners between letters or emoji
    return unicodedata.category(chr(c)) in ("Mn", "Me")


def wide(c):
    if zero(c):
        return False
    if 0x20000 <= c <= 0x2FFFD or 0x30000 <= c <= 0x3FFFD:
        return True
    return unicodedata.east_asian_width(chr(c)) in ("W", "F")


def ranges(test):
    out, start = [], None
    for c in range(0x300, 0x110001):
        hit = c < 0x110000 and not 0xD800 <= c <= 0xDFFF and test(c)
        if hit and start is None:
            start = c
        elif not hit and start is not None:
            out.append((start, c - 1))
            start = None
    return out


def table(name, items):
    print(f"static const struct cp_range {name}[] = {{")
    for i in range(0, len(items), 4):
        print("    " + " ".join(f"{{0x{a:x}, 0x{b:x}}}," for a, b in items[i:i + 4]))
    print("};")


print("/* Written by tools/make_width_table.py from the character properties of Unicode "
      f"{unicodedata.unidata_version}. */")
table("zero_ranges", ranges(zero))
print()
table("wide_ranges", ranges(wide))
