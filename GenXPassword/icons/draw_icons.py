#!/usr/bin/env python3
"""Draws the icons of GenXPassword as SVG files: python3 icons/draw_icons.py

Every icon is a line drawing on a field of 24 x 24, once in a dark colour for the light theme and once in a light
colour for the dark theme. genxpassword.svg is the logo; genxpassword.png and appIcon.ico are pictures of it.
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
COLOURS = {"dark": "#20262E", "light": "#F4F6F9"}


def line(d):
    return f'<path d="{d}"/>'


def ring(x, y, r):
    return f'<circle cx="{x}" cy="{y}" r="{r}"/>'


def dot(x, y, r, colour):
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{colour}" stroke="none"/>'


def box(x, y, width, height, corner):
    return f'<rect x="{x}" y="{y}" width="{width}" height="{height}" rx="{corner}"/>'


def icons(colour):
    return {
        # A key: the ring, the shaft and two teeth.
        "app": ring(7.6, 12, 3.6) + line("M11.2 12H20.5M16.4 12V15.4M20 12V14.6"),
        "check": box(4, 4, 16, 16, 5) + line("M8.4 12.4L11 15L15.7 9.6"),
        "close": line("M7 7L17 17M17 7L7 17"),
        "copy": box(9.2, 8.7, 10.3, 11.3, 2.6)
                + line("M6 15.6C5 15.1 4.5 14.3 4.5 13.2V6.6C4.5 5.1 5.5 4 7.1 4H12.6C13.7 4 14.5 4.5 15 5.4"),
        "credits": ring(12, 8.3, 3.8) + line("M4.8 19.8C5.6 16.2 8.4 14.8 12 14.8S18.4 16.2 19.2 19.8"),
        "cut": ring(7, 17.4, 2.7) + ring(17, 17.4, 2.7) + line("M8.5 15.1L16.2 4.2M15.5 15.1L7.8 4.2"),
        "done": line("M5 12.9L10 17.7L19 7.2"),
        "exit": line("M11 4.5H7.6C6 4.5 5 5.5 5 7.1V16.9C5 18.5 6 19.5 7.6 19.5H11M10.5 12H19.6M16 8.3L19.7 12L16 15.7"),
        "eye": line("M3.4 12C6 7.9 8.8 6 12 6S18 7.9 20.6 12C18 16.1 15.2 18 12 18S6 16.1 3.4 12Z") + ring(12, 12, 2.8),
        "eye_closed": line("M3.8 9.6C6.2 13.3 9 15 12 15S17.8 13.3 20.2 9.6M7 13.8L5.4 16.6M12 15.2V18.6M17 13.8L18.6 16.6"),
        "help": line("M8.4 8.8C8.4 6.6 10 5 12.1 5S15.8 6.5 15.8 8.6C15.8 11.5 12.1 11.4 12.1 14.6")
                + dot(12.1, 18.6, 1.3, colour),
        "info": line("M9.8 10.4H12.2V18.4M9.4 18.6H15") + dot(12, 6.2, 1.4, colour),
        "keyboard": box(3, 6.2, 18, 11.6, 2.8) + line("M8.6 14.3H15.4")
                    + "".join(dot(x, 10, 1.05, colour) for x in (6.9, 10.3, 13.7, 17.1)),
        "language": ring(12, 12, 8) + line("M4 12H20M12 4C9.4 6.4 8.2 9 8.2 12S9.4 17.6 12 20C14.6 17.6 15.8 15 15.8 12S14.6 6.4 12 4Z"),
        "menu": line("M5 7.2H19M5 12H19M5 16.8H14"),
        "minimize": line("M6.5 16.5H17.5"),
        "refresh": line("M18.3 8.2C17 6 14.7 4.7 12 4.7C8 4.7 4.7 8 4.7 12S8 19.3 12 19.3C15.4 19.3 18.2 17 19 13.9M18.9 4.4V8.6H14.7"),
        "theme": line("M12 4C8.4 8 6.2 11 6.2 14.1C6.2 17.3 8.8 19.8 12 19.8S17.8 17.3 17.8 14.1C17.8 11 15.6 8 12 4ZM9.4 14.4C9.5 15.8 10.4 16.8 11.8 17"),
        "toolkit": line("M12 4.2L20 8.4L12 12.6L4 8.4ZM4 12.2L12 16.4L20 12.2M4 15.8L12 20L20 15.8"),
    }


def logo():
    key = ('<g fill="none" stroke="#FFFFFF" stroke-width="34" stroke-linecap="round" stroke-linejoin="round">'
           '<circle cx="172" cy="206" r="62"/><path d="M234 206H402M332 206V262M394 206V248"/></g>')
    dots = "".join(f'<circle cx="{x}" cy="366" r="21" fill="{c}"/>'
                   for x, c in ((130, "#7BE0C3"), (214, "#7BE0C3"), (298, "#7BE0C3"), (382, "#FFD166")))
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">'
            f'<rect x="16" y="16" width="480" height="480" rx="112" fill="#22577A"/>{key}{dots}</svg>\n')


def main():
    for theme, colour in COLOURS.items():
        folder = HERE / theme
        folder.mkdir(exist_ok=True)
        for name, shapes in icons(colour).items():
            (folder / f"{name}.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" '
                f'stroke="{colour}" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">{shapes}</svg>\n',
                encoding="utf-8")
    (HERE / "genxpassword.svg").write_text(logo(), encoding="utf-8")


if __name__ == "__main__":
    main()
