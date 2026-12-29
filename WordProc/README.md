# WordProc

WordProc is a small word processor for the desktop, written in C++17 with Qt. It is meant for letters, notes and short
reports: fonts, sizes, colours, styles, lists, tables, pictures and links, several documents in one window, search and
replace, a print preview, and PDF. Its own format is OpenDocument (`.odt`), which LibreOffice and other word processors
read and write too.

Two things matter more than anything else here: a text is never lost, and every entry of the menus does what it says.

## Build

On Ubuntu 24.04, for Qt 6:

```sh
sudo apt install g++ cmake qt6-base-dev zlib1g-dev
```

or for Qt 5.15:

```sh
sudo apt install g++ cmake qtbase5-dev zlib1g-dev
```

Then:

```sh
cmake -B build
cmake --build build
./build/WordProc
```

If both versions of Qt are installed, Qt 6 is used; `cmake -B build -DWORDPROC_QT=5` chooses the other one. Everything
that is generated stays in the directory `build`.

```sh
sudo cmake --install build
```

installs the program, an entry for the menu of the desktop with the file types and an icon. `--prefix DIR` and `DESTDIR`
work as usual. The translations are part of the program.

## Formats

| | OpenDocument `.odt` | Web page `.html` | Markdown `.md` | Text `.txt` | PDF |
|---|---|---|---|---|---|
| read | yes | yes | yes | yes | no |
| written | yes | yes | yes | yes | yes |
| bold, italic, struck through | yes | yes | yes | no | yes |
| underlined, colours, fonts, sizes, super- and subscript | yes | yes | no | no | yes |
| headings | yes | yes | yes | no | yes |
| the style "Title" | yes | yes | as heading 1 | no | yes |
| alignment, indentation, line spacing, page breaks | yes | yes | only of the columns of tables | no | yes |
| lists, tables, links | yes | yes | yes | only their text | yes |
| pictures | yes | yes, inside the page | only as names of files | no | yes |
| paper, margins, page numbers | yes | no | no | no | yes |

- **Saving** writes in the format that the file has. If this format cannot hold everything, the program names what would
  be lost and asks once, with OpenDocument as the way out. **Exporting** writes a copy and leaves the document alone.
- Text and HTML are written in UTF-8. They are read in UTF-8, UTF-16 with a byte order mark, or Windows-1252, and HTML in
  the encoding that it declares. Text and Markdown keep the line ends (LF, CR LF, CR) and the byte order mark they had.
  Control characters and bytes that are not valid cannot be kept, and the program says so.
- HTML code, footnotes and a block of data at the start (`---`) stay in a Markdown file as they are. A picture in it is the
  name of another file; pictures that are inserted cannot be saved in this format.
  A table in Markdown has one line in each cell and no merged cells; the texts of several paragraphs or of a table inside
  of a cell follow each other in this line.
- The content decides, not the name: an OpenDocument file called `letter.txt` is opened as what it is, and programs,
  pictures or old Word files are refused with a message.
- From other programs' OpenDocument files, footnotes, comments, headers and footers, text boxes, drawings, fields,
  columns, bookmarks, tab stops, borders of paragraphs and tracked changes are not read; from web pages, scripts, forms and
  comments are not. The program says so when it opens such a file, and again before it would replace it.
- Pictures that an HTML page names are read from the directory of the page and below it. Nothing is ever loaded from the
  network, also not when something is pasted.

## What happens to files

- The new content is written into a temporary file beside the old one and only replaces it when it is complete and on
  the disk. After an error (disk full, no permission) the old file is as it was, the document still counts as changed,
  and a message names the file and the reason. Permissions and symbolic links are kept.
- If another program has changed a file since it was opened, WordProc asks before it replaces it.
- Closing asks for all changed documents in one window. If one of them cannot be saved, none is closed.
- Every minute, changed documents are copied into `~/.local/share/WordProc/recovery`, which only the user can read. If
  the program or the computer stops, the next start offers these copies. They are deleted as soon as the document is
  saved or closed.

## Keys

| | |
|---|---|
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S | new, open, save, save as |
| Ctrl+P, Ctrl+Shift+P | print, print preview |
| Ctrl+W, Ctrl+Shift+W, Ctrl+Q | close, close all, quit |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+Shift+V | cut, copy, paste, paste without formatting |
| Ctrl+B, Ctrl+I, Ctrl+U, Ctrl+Shift+X | bold, italic, underlined, struck through |
| Ctrl+Shift+Up, Ctrl+Shift+Down, Ctrl+M | superscript, subscript, clear formatting |
| Ctrl+Alt+0, 9, 1, 2, 3 | styles Text, Title, Heading 1 to 3 |
| Ctrl+L, Ctrl+E, Ctrl+R, Ctrl+J | left, centred, right, justified |
| Ctrl+Shift+L, Ctrl+Shift+N | bullet list, numbered list |
| Ctrl+Alt+Right, Ctrl+Alt+Left | indent more, less; in a list also Tab and Shift+Tab at the start of an item |
| Ctrl+K, Ctrl+Return | link, page break |
| Ctrl+F, F3, Shift+F3, Ctrl+H, F5 | find, find next, find previous, replace, go to a paragraph or page |
| Ctrl+Tab, Ctrl+Shift+Tab | next, previous document |
| F1 | the list of all shortcuts, made from the menus of the running program |

Desktops differ a little in their standard keys; F1 shows those that are valid.

In the row for searching, Enter goes forward, Shift+Enter backward and Esc closes. Upper and lower case do not matter
unless "Case sensitive" is chosen; `ß` only matches `ß`, not `ss`. With "Regular expression", `\1` to `\9` in the
replacement stand for the groups, `\0` for everything that was found, `\n` for a new line and `\t` for a tab. "Replace all" is one step to undo.

The menus are in English, German, French, Italian, Spanish and Dutch. Language, theme and light or dark colours are
chosen under *Preferences* and stored in `~/.config/WordProc/WordProc.ini`. The page stays white in dark mode, as on
paper.

## Command line

```console
$ WordProc --help
usage: WordProc [--language CODE] [FILE]...
       WordProc --convert-to FORMAT [--output FILE] [--force] FILE

A small word processor. A FILE that does not exist gives an empty document with this name.

  --convert-to FORMAT  converts FILE without a window: odt, html, txt, md or pdf
  --output FILE        where the result is written; otherwise beside the source
  --force              replaces a file that exists
  --language CODE      language for this run: en, de, fr, it, es or nl
  --help, --version    print this text or the version
```

`WordProc letter.odt notes.txt` opens both files. With `--convert-to` no window is opened, and no display is needed. The
result is written beside the source, or where `--output` says, and never replaces a file unless `--force` is given:

```console
$ cat letter.md
# Dear Ms Example,

thank you for the *quick* answer. We need:

1. two tables
2. **eight** chairs

See [our list](https://example.org/list).
$ WordProc --convert-to odt letter.md
$ WordProc --convert-to odt letter.md
WordProc: letter.odt: the file exists; --force replaces it
$ WordProc --convert-to pdf --output out.pdf letter.odt
$ WordProc --convert-to txt out.pdf
WordProc: out.pdf: this is a PDF document, which WordProc cannot open
$ ls
letter.md
letter.odt
out.pdf
```

If something of the source could not be read, a line on the standard error output names it (`not converted: ...`). The same line names what
the new format does not keep (`the new format does not keep: ...`), except for plain text, which never keeps formatting.

The exit status is 0 if everything went well, also with such a line, 1 if a file could not be read or written, and 2 for wrong options.

## How it works

`src/core` contains everything that needs no window: the document (a `QTextDocument` with its page, its pictures and what
is known about its file), reading and writing of the formats, editing, search, page layout, settings, recovery and
translations. OpenDocument files are written and read by code of this project on top of zlib and the XML classes of Qt;
only HTML and Markdown are read by Qt, and what it leaves out is added.

`src/gui` contains the windows. The main window reaches every question to the user through the interface `Dialogs`, so
that the tests can answer instead. Printer, preview and PDF draw the same pages of `src/core/pages.cpp`, which is why
lines and pages break at the same places in all three.

All texts are English in the source, marked with `i18n("...")`; `translations/*.ts` holds the other languages in the
format of Qt Linguist. The files are built into the program and read when it starts, so that neither a tool for
translations nor a separate step is needed.

## Tests

```sh
cd build
ctest --output-on-failure
```

The six test programs use Qt Test and need no display, no network and no files of the user:

| | |
|---|---|
| `text` | formatting, search and replace, names, pages, and that every text is translated into every language |
| `formats` | every format written and read again, encodings, files of other programs, damaged and hostile files |
| `markdown` | Markdown read and written again, with all signs that mean something in it |
| `files` | saving with errors at every step, permissions, links, changes by other programs, recovery, settings |
| `window` | the main window: files, closing, controls, menus and shortcuts in all languages, printing, dark mode |
| `program` | the command line without a display, and the installation |

If LibreOffice, `unzip`, `tidy`, `desktop-file-validate` or the tools of poppler (`pdftotext`, `pdfinfo`, `pdffonts`)
are installed, they check the files as well; otherwise these checks are skipped.

## Limits

- Headers and footers cannot be edited; only page numbers at the bottom are possible. There is no spelling check.
- A numbered list can go on behind other paragraphs, but it always begins with 1. The program says so when it opens a
  file with another number.
- Indentation and alignment are given up in Markdown, and so are blanks at the start of a paragraph. In HTML, lengths are
  whole pixels, so that a margin can change by a tenth of a millimetre.
- Files are opened up to 200 MB. From an OpenDocument file at most 200 MB of unpacked XML and 500 MB of pictures are read
  (100 MB each); pictures may have 50 million pixels, tables 100,000 cells and 500 columns, and elements may be nested 100
  deep (60 lists, tables and blocks in HTML). A document has at most a million paragraphs, a list about 20,000 items. What
  is larger is refused or cut with a message.
- Texts of several megabytes open quickly, but Qt becomes slow when they are edited: with 5 MB about a tenth of a second
  for each key. The number of pages is only shown for texts up to 300,000 characters.
- Saving needs permission to write into the directory, because the file is replaced as a whole. For the same reason a
  hard link keeps the old content under its other name.
- Which kinds of pictures can be inserted depends on the installed plugins of Qt; PNG, JPEG, GIF and BMP always work.
